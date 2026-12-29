#pragma once
#include <avnd/binding/ossia/from_value.hpp>
#include <avnd/binding/ossia/geometry.hpp>
#include <avnd/binding/ossia/port_base.hpp>
#include <avnd/binding/ossia/time_controls.hpp>
#include <avnd/binding/ossia/window_functions.hpp>
#include <avnd/common/struct_reflection.hpp>
#include <avnd/concepts/fft.hpp>
#include <avnd/concepts/soundfile.hpp>
#include <avnd/introspection/input.hpp>
#include <avnd/introspection/output.hpp>
#include <avnd/introspection/midi.hpp>
#include <avnd/wrappers/controls.hpp>
#include <avnd/wrappers/metadatas.hpp>
#include <avnd/wrappers/widgets.hpp>
#include <fmt/printf.h>
#include <libremidi/detail/conversion.hpp>
#include <ossia/audio/fft.hpp>
#include <ossia/dataflow/dataflow.hpp>
#include <ossia/dataflow/graph_node.hpp>
#include <ossia/dataflow/port.hpp>
#include <ossia/detail/math.hpp>
#include <ossia/editor/curve/curve_segment/easing.hpp>
#include <ossia/network/base/node.hpp>
#include <ossia/network/base/parameter.hpp>
#include <ossia/network/value/format_value.hpp>

#include <algorithm>
#include <cstdint>
#include <vector>

namespace oscr
{
template <typename Field, std::size_t Idx>
inline void update_value(
    auto& node, auto& obj, Field& field, const ossia::value& src, auto& dst,
    avnd::field_index<Idx> idx)
{
  if(node.from_ossia_value(field, src, dst, idx))
  {
    if_possible(field.update(obj));
  }
}

struct node_from_destination
{
  ossia::net::node_base* operator()(ossia::net::parameter_base* p)
  {
    if(p)
      return &p->get_node();
  }
  // ossia::traversal::path, ossia::net::node_base*
};

template <typename Exec_T, typename Obj_T>
struct set_ossia_node_in_port
{
  Exec_T& self;
  Obj_T& impl;

  inline void operator()(auto& ctrl, auto& port, auto) const noexcept
  {
    if constexpr(requires { ctrl.ossia_node = nullptr; })
    {
      ctrl.ossia_node = impl.ossia_state.get_first_destination(port.address);
    }
  }
};

//! A bool control: a toggle, or a maintained button that is true while held.
//! An impulse is no boolean: it is taken as a press lasting one tick, so that
//! a bang or a button can drive it.
template <typename T>
concept momentary_bool_port = requires {
  requires std::is_same_v<std::decay_t<decltype(T::value)>, bool>;
};

//! Releases the bool controls an impulse pressed during this tick.
template <typename Exec_T, typename Obj_T>
struct release_momentary_buttons
{
  Exec_T& self;
  Obj_T& impl;
  std::size_t voice{};

  template <typename Field, std::size_t Idx>
  void operator()(Field& ctrl, auto& port, avnd::field_index<Idx> idx) const noexcept
  {
    if constexpr(momentary_bool_port<Field> && avnd::control_port<Field>)
    {
      using type = typename Exec_T::processor_type;
      using controls = avnd::control_input_introspection<type>;
      constexpr int control_index = controls::field_index_to_index(idx);
      if(self.momentary_presses(voice).test(control_index))
      {
        ctrl.value = false;
        if_possible(ctrl.update(impl));
        self.control.inputs_set.set(control_index);
      }
    }
  }
};

//! Windows N samples into the FFT input. The FFT is planned for the samples it
//! gets: one planned for another block size would be overrun by a larger
//! input, and would transform stale frames past the end of a smaller one.
template <typename Field>
inline void load_fft(Field& ctrl, ossia::fft& fft, const double* samples, int N) noexcept
{
  if(fft.size() != std::size_t(N))
    fft.reset(N);
  apply_window{}(ctrl, samples, fft.input(), N);
  std::fill(fft.input() + N, fft.input() + fft.storage_size(), ossia::fft_real{});
}

// Like score's mono CLAP and LV2 nodes, extend short vectors with the last
// component. Borrow list elements; only the inline vector component needs a
// temporary. An empty list means no event, not zero.
inline const ossia::value* voice_component(
    const ossia::value& src, std::size_t voice, ossia::value& scalar,
    bool extend = true) noexcept
{
  if(auto* list = src.target<std::vector<ossia::value>>())
    return list->empty() || (!extend && voice >= list->size())
               ? nullptr : &(*list)[std::min(voice, list->size() - 1)];
  const auto component = [&](const auto& v) -> const ossia::value* {
    if(!extend && voice >= v.size())
      return nullptr;
    scalar = v[std::min(voice, v.size() - 1)];
    return &scalar;
  };
  if(auto* v = src.target<ossia::vec2f>())
    return component(*v);
  if(auto* v = src.target<ossia::vec3f>())
    return component(*v);
  if(auto* v = src.target<ossia::vec4f>())
    return component(*v);
  return &src;
}

template <typename Exec_T, typename Obj_T>
struct process_before_run
{
  Exec_T& self;
  Obj_T& impl;
  int start{};
  int frames{};
  std::size_t voice{};

  // Spans clamp events outside the entire buffer, not outside a slice.
  // Use the same timestamp for the scalar mirror and the timed rows.
  int64_t span_frame(int64_t ts) const noexcept
  {
    const auto end = std::max<int64_t>(self.tick_buffer_size, int64_t(start) + frames);
    return std::clamp<int64_t>(ts, 0, std::max<int64_t>(end - 1, 0));
  }

  template <typename Field>
  const ossia::value*
  select(const ossia::value& src, ossia::value& scalar) const noexcept
  {
    if constexpr(voice_chooser<Obj_T, Field>)
    {
      // A vector or flat list is one value. A list of these is polyphonic.
      if(const auto* list = src.target<std::vector<ossia::value>>())
      {
        if(list->empty())
          return nullptr;
        const auto& first = list->front();
        if(first.target<std::vector<ossia::value>>() || first.target<ossia::vec2f>()
           || first.target<ossia::vec3f>())
          return voice_component(src, voice, scalar);
      }
      return &src;
    }
    else if constexpr(voice_scalar<Obj_T, Field> || voice_event<Obj_T, Field>)
    {
      // Events address only the named voices, unlike persistent controls.
      // An empty slot in a sparse list is absence, not numeric zero.
      auto* v = voice_component(src, voice, scalar, !voice_event<Obj_T, Field>);
      if(!v || !v->valid())
        return nullptr;
      if(const auto* slot = v->target<std::vector<ossia::value>>(); slot && slot->empty())
        return nullptr;
      if constexpr(voice_event<Obj_T, Field>)
      {
        if constexpr(std::is_empty_v<typename decltype(Field::value)::value_type>)
        {
          // Any scalar is still a bang. Within a mask only impulses and
          // non-zero numbers are hits; never invent hits for absent slots.
          if(v != &src && !v->target<ossia::impulse>())
          {
            bool hit{};
            if(!oscr::from_ossia_value(*v, hit) || !hit)
              return nullptr;
          }
        }
      }
      if constexpr(momentary_bool_port<Field> && !avnd::enum_ish_parameter<Field>)
      {
        if(!v->target<bool>() && !v->target<int>() && !v->target<float>()
           && !v->target<ossia::impulse>())
          return nullptr;
      }
      return v;
    }
    else
      return &src;
  }

  template <avnd::parameter_port Field, std::size_t Idx>
    requires ossia_port<Field>
  void init_value(Field& ctrl, auto& port, avnd::field_index<Idx> idx) const noexcept
  {
  }
  template <avnd::parameter_port Field, std::size_t Idx>
    requires ossia_port<Field>
  void operator()(Field& ctrl, auto& port, avnd::field_index<Idx>) const noexcept
  {
  }

  template <avnd::parameter_port Field, std::size_t Idx>
    requires(!ossia_port<Field>)
  void init_value(
      Field& ctrl, ossia::value_inlet& port, avnd::field_index<Idx> idx) const noexcept
  {
    const auto& data = port.data.get_data();
    // Mirror the last accepted event. Invalid components do not cancel a
    // previous event for this voice, nor does a later slice affect this one.
    for(auto it = data.rbegin(); it != data.rend(); ++it)
    {
      if constexpr(avnd::span_sample_accurate_parameter_port<Field>)
      {
        const auto t = span_frame(it->timestamp);
        if(t < start || t >= int64_t(start) + frames)
          continue;
      }
      else if constexpr((voice_scalar<Obj_T, Field> || voice_event<Obj_T, Field>
                         || voice_chooser<Obj_T, Field> || avnd::enum_ish_parameter<Field>)
                        && avnd::sample_accurate_parameter_port<Field>)
      {
        if(it->timestamp < start || it->timestamp >= int64_t(start) + frames)
          continue;
      }
      ossia::value scalar;
      const auto* v = select<Field>(it->value, scalar);
      if(!v)
        continue;
      if constexpr(momentary_bool_port<Field> && avnd::control_port<Field>)
      {
        if(v->template target<ossia::impulse>())
        {
          using controls = avnd::control_input_introspection<Obj_T>;
          constexpr int control_index = controls::field_index_to_index(idx);
          // A press for this tick; a control already on stays on.
          if(!ctrl.value)
          {
            ctrl.value = true;
            if_possible(ctrl.update(impl));
            self.momentary_presses(voice).set(control_index);
          }
          self.control.inputs_set.set(control_index);
          return;
        }
      }

      if constexpr(voice_chooser<Obj_T, Field> && avnd::time_control_port<Field>)
      {
        if(!self.set_duration(ctrl, *v, ctrl.value, idx, voice))
          continue;
        if_possible(ctrl.update(impl));
      }
      else if constexpr(avnd::enum_ish_parameter<Field> || avnd::grid_parameter<Field>)
      {
        if(!self.from_ossia_value(ctrl, *v, ctrl.value, idx))
          continue;
        if_possible(ctrl.update(impl));
      }
      else
        update_value(self, impl, ctrl, *v, ctrl.value, idx);

      if constexpr(avnd::control_port<Field>)
      {
        using controls = avnd::control_input_introspection<Obj_T>;
        self.control.inputs_set.set(controls::field_index_to_index(idx));
      }
      return;
    }
  }

  // Validate choices before creating an event, including when overwriting a
  // previous event at the same sample or the last slot of a full span.
  template <typename Field, std::size_t Idx>
  void timed_value(Field& ctrl, const ossia::value& v, avnd::field_index<Idx> idx,
                   auto&& destination) const noexcept
  {
    if constexpr(avnd::enum_ish_parameter<Field> || avnd::grid_parameter<Field>
                 || avnd::time_control_port<Field>)
    {
      decltype(ctrl.value) value{};
      if constexpr(avnd::time_control_port<Field>)
      {
        const auto time = chooser_value(v, false);
        if(!time)
          return;
        // init_value owns the persistent sync state, not the event array.
        value = (*time)[1] ? to_seconds((*time)[0], self.tempo) : (*time)[0];
      }
      else if(!self.from_ossia_value(ctrl, v, value, idx))
        return;
      destination() = std::move(value);
      if_possible(ctrl.update(impl));
    }
    else
      update_value(self, impl, ctrl, v, destination(), idx);
  }

  template <avnd::dynamic_ports_port Field, std::size_t Idx>
  void init_value(
      Field& ctrl, std::vector<ossia::value_inlet*>& ports,
      avnd::field_index<Idx> idx) const noexcept
  {
    bool written = ports.size() != ctrl.ports.size();
    ctrl.ports.resize(ports.size());
    int p = 0;
    for(auto pport : ports)
    {
      auto& port = *pport;
      if constexpr(ossia_port<avnd::dynamic_port_type<Field>>)
        ctrl.ports[p].value = &port.data;
      if(!port.data.get_data().empty())
      {
        auto& last = port.data.get_data().back().value;

        // FIXME check optional ports case
        if constexpr(!ossia_port<avnd::dynamic_port_type<Field>>)
        {
          using element = avnd::dynamic_port_type<Field>;
          if constexpr(avnd::enum_ish_parameter<element> || avnd::grid_parameter<element>)
          {
            ossia::value scalar;
            if(auto* v = select<element>(last, scalar))
              written |= self.from_ossia_value(ctrl.ports[p], *v, ctrl.ports[p].value, idx);
          }
          else
            written |= self.from_ossia_value(ctrl.ports[p], last, ctrl.ports[p].value, idx);
        }

        // FIXME
        // if constexpr(avnd::control_port<Field>)
        // {
        //   // Get the index of the control in [0; N[
        //   using type = typename Exec_T::processor_type;
        //   using controls = avnd::control_input_introspection<type>;
        //   constexpr int control_index = controls::field_index_to_index(idx);

        //   // Mark the control as changed
        //   self.control.inputs_set.set(control_index);
        // }
      }
      ++p;
    }

    if(written)
    {
      if_possible(ctrl.update(impl));
    }
  }

  template <avnd::parameter_port Field, std::size_t Idx>
    requires(
        !avnd::sample_accurate_parameter_port<Field> && !avnd::span_parameter_port<Field>
        && !avnd::tensor_port<Field> && !ossia_port<Field>)
  void operator()(
      Field& ctrl, ossia::value_inlet& port, avnd::field_index<Idx> idx) const noexcept
  {
    init_value(ctrl, port, avnd::field_index<Idx>{});
  }

  template <avnd::tensor_port Field, std::size_t Idx>
    requires(!ossia_port<Field>)
  void operator()(
      Field& ctrl, ossia::value_inlet& port, avnd::field_index<Idx> idx) const noexcept
  {
    if(port.data.get_data().empty())
      return;
    auto& last = port.data.get_data().back().value;
    if(self.from_ossia_value(ctrl, last, ctrl.value, idx))
      if_possible(ctrl.update(impl));
  }

  template <avnd::dynamic_ports_port Field, std::size_t Idx>
  void operator()(
      Field& ctrl, std::vector<ossia::value_inlet*>& port,
      avnd::field_index<Idx> idx) const noexcept
  {
    init_value(ctrl, port, avnd::field_index<Idx>{});
  }

  template <avnd::linear_sample_accurate_parameter_port Field, std::size_t Idx>
  void operator()(
      Field& ctrl, ossia::value_inlet& port, avnd::field_index<Idx>) const noexcept
  {
    // FIXME we need to know about the buffer size !
    init_value(ctrl, port, avnd::field_index<Idx>{});

    for(auto& [val, ts] : port->get_data())
    {
      if(ts >= start && ts < start + frames)
      {
        ossia::value scalar;
        if(auto* v = select<Field>(val, scalar))
          timed_value(ctrl, *v, avnd::field_index<Idx>{}, [&]() -> auto& {
            return ctrl.values[ts - start].emplace();
          });
      }
    }
  }

  template <avnd::span_sample_accurate_parameter_port Field, std::size_t Idx>
  void operator()(
      Field& ctrl, ossia::value_inlet& port, avnd::field_index<Idx>) const noexcept
  {
    init_value(ctrl, port, avnd::field_index<Idx>{});

    using span_in = avnd::span_timed_parameter_input_introspection<Obj_T>;
    static constexpr auto storage_index
        = span_in::field_index_to_index(avnd::field_index<Idx>{});
    auto& spans = [&]() -> auto& {
      if constexpr(independent_voice_inputs<Obj_T>)
        return self.control_buffers.timed_spans(voice);
      else
        return self.control_buffers.span_timed_inputs;
    }();
    auto& buf = get<storage_index>(spans);
    using timed_type = typename std::decay_t<decltype(buf)>::value_type;

    buf.clear();

    const auto add = [&](const ossia::value& val, int64_t t, bool replace = false) {
      ossia::value scalar;
      auto* v = select<Field>(val, scalar);
      if(!v)
        return;
      timed_value(ctrl, *v, avnd::field_index<Idx>{}, [&]() -> auto& {
        if(replace)
          buf.pop_back();
        return buf.emplace_back(timed_type{.value = {}, .frame = int(t - start)}).value;
      });
    };

    int dropped = 0;
    const ossia::value* latest{};
    int64_t latest_frame{};
    for(const auto& [val, ts] : port->get_data())
    {
      const int64_t t = span_frame(ts);
      if(t < start || t >= int64_t(start) + frames)
        continue;

      // The capacity is reserved in prepare: never grow on the audio thread.
      // Once it is full, the last place is for the latest message, the only
      // one of the others to be converted.
      if(buf.size() == buf.capacity())
      {
        dropped++;
        latest = &val;
        latest_frame = t;
        continue;
      }
      add(val, t);
    }

    if(latest && !buf.empty())
      add(*latest, latest_frame, true);

    if constexpr(requires { ctrl.dropped = dropped; })
      ctrl.dropped = dropped;
    ctrl.values = {buf.data(), buf.size()};
  }

  template <avnd::dynamic_sample_accurate_parameter_port Field, std::size_t Idx>
  void operator()(
      Field& ctrl, ossia::value_inlet& port, avnd::field_index<Idx>) const noexcept
  {
    // Inspector presses arrive in the scalar field without a timestamp. Deliver
    // them at the start of this tick, before init_value mirrors the last cable
    // event into that field. A cable alone must not create an extra hit at zero.
    if constexpr(avnd::control_port<Field> && avnd::optional_ish<decltype(ctrl.value)>)
    {
      if constexpr(avnd::get_widget<Field>().widget == avnd::widget_type::bang)
      {
        // Ports with launch quantization can request the untimed press
        // separately. A cable event at frame zero is still a timed event.
        if constexpr(requires { ctrl.ui_impulse = bool{}; })
          ctrl.ui_impulse = ctrl.value.has_value() && frames > 0;
        else if(ctrl.value && frames > 0)
          ctrl.values[0] = ctrl.value;
      }
    }
    init_value(ctrl, port, avnd::field_index<Idx>{});
    for(auto& [val, ts] : port->get_data())
    {
      if(ts >= start && ts < start + frames)
      {
        // Do not insert a default false event on a failed conversion.
        ossia::value scalar;
        if(auto* v = select<Field>(val, scalar))
        {
          if constexpr(momentary_bool_port<Field> && !avnd::enum_ish_parameter<Field>)
          {
            bool on{};
            if(oscr::from_ossia_value(*v, on))
            {
              ctrl.values[ts - start] = on;
              if_possible(ctrl.update(impl));
            }
          }
          else
            timed_value(ctrl, *v, avnd::field_index<Idx>{}, [&]() -> auto& {
              return ctrl.values[ts - start];
            });
        }
      }
    }
  }

  template <avnd::spectrum_split_channel_port Field, std::size_t Idx>
  void operator()(
      Field& ctrl, ossia::audio_inlet& port, avnd::field_index<Idx> idx) const noexcept
  {
    if(port.data.channels() >= 1)
    {
      using sc_in = avnd::spectrum_split_channel_input_introspection<
          typename Exec_T::processor_type>;
      static constexpr auto fft_idx = sc_in::field_index_to_index(idx);
      ossia::fft& fft = get<fft_idx>(self.spectrums.split_channel.ffts);

      auto& samples = port.data.channel(0);
      const int N = samples.size();
      if(N > 0)
      {
        load_fft(ctrl, fft, samples.data(), N);

        auto fftOut = reinterpret_cast<ossia::fft_real*>(fft.execute());
        deinterleave(fftOut, N);

        ctrl.spectrum.amplitude = fftOut;
        ctrl.spectrum.phase = fftOut + N / 2;
      }
    }
  }

  template <avnd::spectrum_complex_channel_port Field, std::size_t Idx>
  void operator()(
      Field& ctrl, ossia::audio_inlet& port, avnd::field_index<Idx> idx) const noexcept
  {
    if(port.data.channels() >= 1)
    {
      using sc_in = avnd::spectrum_complex_channel_input_introspection<
          typename Exec_T::processor_type>;
      static constexpr auto fft_idx = sc_in::field_index_to_index(idx);
      ossia::fft& fft = get<fft_idx>(self.spectrums.complex_channel.ffts);

      auto& samples = port.data.channel(0);
      const int N = samples.size();
      if(N > 0)
      {
        load_fft(ctrl, fft, samples.data(), N);

        ctrl.spectrum.bin = reinterpret_cast<decltype(ctrl.spectrum.bin)>(fft.execute());
      }
    }
  }

  template <avnd::spectrum_split_bus_port Field, std::size_t Idx>
  void operator()(
      Field& ctrl, ossia::audio_inlet& port, avnd::field_index<Idx> idx) const noexcept
  {
    if(port.data.channels() >= 1)
    {
      using sc_in = avnd::spectrum_split_bus_input_introspection<
          typename Exec_T::processor_type>;
      static constexpr auto fft_idx = sc_in::field_index_to_index(idx);
      auto& ffts = get<fft_idx>(self.spectrums.split_bus.ffts);

      for(std::size_t c = 0; c < port.data.channels(); c++)
      {
        auto& samples = port.data.channel(c);
        auto& fft = ffts.ffts[c];
        const int N = samples.size();
        if(N > 0)
        {
          load_fft(ctrl, fft, samples.data(), N);

          auto fftOut = reinterpret_cast<ossia::fft_real*>(fft.execute());
          deinterleave(fftOut, N);

          ctrl.spectrum.amplitude[c] = fftOut;
          ctrl.spectrum.phase[c] = fftOut + N / 2;
        }
      }
    }
  }

  template <avnd::spectrum_complex_bus_port Field, std::size_t Idx>
  void operator()(
      Field& ctrl, ossia::audio_inlet& port, avnd::field_index<Idx> idx) const noexcept
  {
    if(port.data.channels() >= 1)
    {
      using sc_in = avnd::spectrum_split_bus_input_introspection<
          typename Exec_T::processor_type>;
      static constexpr auto fft_idx = sc_in::field_index_to_index(idx);
      auto& ffts = get<fft_idx>(self.spectrums.complex_bus.ffts);

      for(std::size_t c = 0; c < port.data.channels(); c++)
      {
        auto& samples = port.data.channel(c);
        auto& fft = ffts.ffts[c];
        const int N = samples.size();
        if(N > 0)
        {
          load_fft(ctrl, fft, samples.data(), N);

          ctrl.spectrum.bin[c]
              = reinterpret_cast<decltype(ctrl.spectrum.bin[c])>(fft.execute());
        }
      }
    }
  }

  template <typename Field, std::size_t Idx>
  void operator()(
      Field& ctrl, ossia::audio_inlet& port, avnd::field_index<Idx>) const noexcept
  {
  }
  template <typename Field, std::size_t Idx>
  void operator()(
      Field& ctrl, std::vector<ossia::audio_inlet*>& ports,
      avnd::field_index<Idx>) const noexcept
  {
    ctrl.ports.resize(ports.size());
  }

  // An object taking UMP gets the packets as they are. One taking MIDI 1 gets
  // a message when a packet completes one: a system-exclusive message once
  // its last SysEx7 packet arrives, stamped with that packet's time.
  template <typename Message>
  bool copy_midi_input(
      Message& dst, const libremidi::ump& src, auto& midi1_stream) const noexcept
  {
    if constexpr(std::is_same_v<Message, libremidi::ump>)
    {
      dst = src;
    }
    else
    {
      const auto converted = midi1_stream.feed(src);
      if(converted.empty())
        return false;
      if constexpr(requires { dst.bytes.resize(converted.size()); })
      {
        if(converted.size() > dst.bytes.max_size())
          return false;
        dst.bytes.resize(converted.size());
      }
      else if(converted.size() > std::size(dst.bytes))
        return false;
      std::copy(converted.begin(), converted.end(), std::begin(dst.bytes));
    }
    dst.timestamp = src.timestamp - start;
    return true;
  }

  template <avnd::raw_container_midi_port Field, std::size_t Idx>
  void
  operator()(Field& ctrl, ossia::midi_inlet& port, avnd::field_index<Idx>) const noexcept
  {
    constexpr auto index
        = avnd::raw_container_midi_input_introspection<Obj_T>::field_index_to_index(
            avnd::field_index<Idx>{});
    auto& storage = tpl::get<std::size_t(index)>(self.midi_buffers.inputs_storage);
    if(storage.size() < port.data.messages.size())
      storage.resize(port.data.messages.size());
    ctrl.midi_messages = storage.data();
    ctrl.size = 0;
    auto& midi1_stream = self.midi_input_assembly.input(avnd::field_index<Idx>{});
    for(const auto& msg : port.data.messages)
    {
      if(msg.timestamp >= start && msg.timestamp < start + frames
         && copy_midi_input(storage[ctrl.size], msg, midi1_stream))
        ++ctrl.size;
    }
  }

  template <typename Field, std::size_t Idx>
  void operator()(
      Field& ctrl, ossia::texture_inlet& port, avnd::field_index<Idx>) const noexcept
  {
  }

  template <avnd::span_parameter_port Field, std::size_t Idx>
  void operator()(
      Field& ctrl, ossia::value_inlet& port, avnd::field_index<Idx> idx) const noexcept
  {
    auto& dat = port.data.get_data();
    if(dat.empty())
      return;

    auto& back = dat.back();
    auto src_vec = back.value.template target<std::vector<ossia::value>>();
    if(!src_vec)
      return;

    using span_in = avnd::span_parameter_input_introspection<Obj_T>;
    using T = typename decltype(Field::value)::value_type;
    static constexpr auto field_idx
        = span_in::field_index_to_index(avnd::field_index<Idx>{});
    auto& dest_vec = get<field_idx>(self.control_buffers.span_inputs);
    dest_vec.resize(src_vec->size());

    for(std::size_t i = 0; i < src_vec->size(); i++)
    {
      self.from_ossia_value(ctrl, (*src_vec)[i], dest_vec[i], idx);
    }

    ctrl.value = dest_vec;

    if_possible(ctrl.update(impl));
  }

  template <typename Field, std::size_t Idx>
  void operator()(
      Field& ctrl, ossia::geometry_inlet& port, avnd::field_index<Idx>) const noexcept
      = delete;

  template <avnd::soundfile_port Field, std::size_t Idx>
  void operator()(
      Field& ctrl, ossia::value_inlet& port, avnd::field_index<Idx>) const noexcept
  {
    auto& dat = port.data.get_data();
    if(dat.empty())
      return;

    auto& back = dat.back();
    auto str = back.value.template target<std::string>();
    if(!str)
      return;

    self.soundfiles.load_request(*str, Idx);
  }

  template <avnd::midifile_port Field, std::size_t Idx>
  void operator()(
      Field& ctrl, ossia::value_inlet& port, avnd::field_index<Idx>) const noexcept
  {
    auto& dat = port.data.get_data();
    if(dat.empty())
      return;

    auto& back = dat.back();
    auto str = back.value.template target<std::string>();
    if(!str)
      return;

    self.midifile_load_request(*str, Idx);
  }

  template <avnd::raw_file_port Field, std::size_t Idx>
  void operator()(
      Field& ctrl, ossia::value_inlet& port, avnd::field_index<Idx>) const noexcept
  {
    auto& dat = port.data.get_data();
    if(dat.empty())
      return;

    auto& back = dat.back();
    auto str = back.value.template target<std::string>();
    if(!str)
      return;

    self.raw_file_load_request(*str, Idx);
  }

  template <avnd::dynamic_container_midi_port Field, std::size_t Idx>
  void
  operator()(Field& ctrl, ossia::midi_inlet& port, avnd::field_index<Idx>) const noexcept
  {
    using midi_msg_type =
        typename std::remove_cvref_t<decltype(Field::midi_messages)>::value_type;

    ctrl.midi_messages.clear();
    ctrl.midi_messages.reserve(port.data.messages.size());
    auto& midi1_stream = self.midi_input_assembly.input(avnd::field_index<Idx>{});
    for(const auto& msg_in : port.data.messages)
    {
      if(msg_in.timestamp >= start && msg_in.timestamp < start + frames)
      {
        midi_msg_type msg{};
        if(copy_midi_input(msg, msg_in, midi1_stream))
          ctrl.midi_messages.push_back(std::move(msg));
      }
    }
  }

  template <avnd::dynamic_ports_port Field, std::size_t Idx>
  void operator()(
      Field& ctrl, std::vector<ossia::value_outlet*>& ports,
      avnd::field_index<Idx>) const noexcept
  {
    ctrl.ports.resize(ports.size());
    for(std::size_t i = 0; i < ports.size(); ++i)
    {
      auto& port_value = ctrl.ports[i];
      if constexpr(ossia_port<avnd::dynamic_port_type<Field>>)
        port_value.value = &ports[i]->data;
      else
      {
        using type = std::remove_cvref_t<decltype(port_value.value)>;
        port_value.value = type{};
      }
    }
  }

  template <avnd::control_port Field, std::size_t Idx>
    requires(!avnd::sample_accurate_control_port<Field>)
  void operator()(
      Field& ctrl, ossia::value_outlet& port, avnd::field_index<Idx>) const noexcept
  {
    if constexpr(avnd::optional_ish<decltype(Field::value)>)
      ctrl.value = {};
  }

  template <avnd::value_port Field, std::size_t Idx>
    requires(!avnd::sample_accurate_value_port<Field>)
  void operator()(
      Field& ctrl, ossia::value_outlet& port, avnd::field_index<Idx>) const noexcept
  {
    if constexpr(avnd::optional_ish<decltype(Field::value)>)
      ctrl.value = {};
  }

  template <avnd::sample_accurate_control_port Field, std::size_t Idx>
  void operator()(
      Field& ctrl, ossia::value_outlet& port, avnd::field_index<Idx>) const noexcept
  {
    // FIXME clear
  }
  template <avnd::sample_accurate_value_port Field, std::size_t Idx>
  void operator()(
      Field& ctrl, ossia::value_outlet& port, avnd::field_index<Idx>) const noexcept
  {
    // FIXME clear
  }
  template <typename Field, std::size_t Idx>
  void operator()(
      Field& ctrl, ossia::audio_outlet& port, avnd::field_index<Idx>) const noexcept
  {
  }
  template <typename Field, std::size_t Idx>
  void operator()(
      Field& ctrl, std::vector<ossia::audio_outlet*>& ports,
      avnd::field_index<Idx>) const noexcept
  {
    ctrl.ports.resize(ports.size());
  }

  template <avnd::raw_container_midi_port Field, std::size_t Idx>
  void operator()(
      Field& ctrl, ossia::midi_outlet& port, avnd::field_index<Idx>) const noexcept
  {
  }

  template <avnd::dynamic_container_midi_port Field, std::size_t Idx>
  void operator()(
      Field& ctrl, ossia::midi_outlet& port, avnd::field_index<Idx>) const noexcept
  {
    ctrl.midi_messages.clear();
  }

  template <typename Field, std::size_t Idx>
  void operator()(
      Field& ctrl, ossia::texture_outlet& port, avnd::field_index<Idx>) const noexcept
  {
  }

  template <avnd::callback Field, std::size_t Idx>
  void operator()(
      Field& ctrl, ossia::value_outlet& port, avnd::field_index<Idx>) const noexcept
  {
  }

  template <typename Field, std::size_t Idx>
  void operator()(
      Field& ctrl, ossia::geometry_outlet& port, avnd::field_index<Idx>) const noexcept
      = delete;
};
}
