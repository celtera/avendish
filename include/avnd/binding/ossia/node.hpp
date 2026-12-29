#pragma once
namespace oscr
{
template <typename T>
class safe_node;
}
#include <avnd/binding/ossia/builtin_ports.hpp>
#include <avnd/binding/ossia/callbacks.hpp>
#include <avnd/binding/ossia/configure.hpp>
#include <avnd/binding/ossia/controls.hpp>
#include <avnd/binding/ossia/current_buffer_midi.hpp>
#include <avnd/binding/ossia/dynamic_ports.hpp>
#include <avnd/binding/ossia/ffts.hpp>
#include <avnd/binding/ossia/message_process.hpp>
#include <avnd/binding/ossia/midi_input_assembly.hpp>
#include <avnd/binding/ossia/port_reload.hpp>
#include <avnd/binding/ossia/port_run_postprocess.hpp>
#include <avnd/binding/ossia/port_run_preprocess.hpp>
#include <avnd/binding/ossia/port_setup.hpp>
#include <avnd/binding/ossia/soundfiles.hpp>
#include <avnd/binding/ossia/time_controls.hpp>
#include <avnd/concepts/audio_port.hpp>
#include <avnd/concepts/gfx.hpp>
#include <avnd/concepts/midi_port.hpp>
#include <avnd/introspection/channels.hpp>
#include <avnd/introspection/messages.hpp>
#include <avnd/introspection/midi.hpp>
#include <avnd/wrappers/audio_channel_manager.hpp>
#include <avnd/wrappers/bus_host_process_adapter.hpp>
#include <avnd/wrappers/callbacks_adapter.hpp>
#include <avnd/wrappers/control_display.hpp>
#include <avnd/wrappers/controls.hpp>
#include <avnd/wrappers/controls_double.hpp>
#include <avnd/wrappers/controls_storage.hpp>
#include <avnd/wrappers/metadatas.hpp>
#include <avnd/wrappers/process_adapter.hpp>
#include <avnd/wrappers/smooth.hpp>
#include <avnd/wrappers/widgets.hpp>
#include <ossia/dataflow/audio_port.hpp>
#include <ossia/dataflow/graph_node.hpp>
#include <ossia/dataflow/node_process.hpp>
#include <ossia/dataflow/port.hpp>
#include <ossia/detail/for_each_in_tuple.hpp>
namespace oscr
{

/*
template <typename T>
class safe_node final
    : public ossia::nonowning_graph_node
    , public inlet_storage<T>
    , public outlet_storage<T>
{
  public:
    static constexpr int total_input_ports = avnd::total_input_count<T>();
    static constexpr int total_output_ports = avnd::total_input_count<T>();

    AVND_NO_UNIQUE_ADDRESS
    T impl;

    safe_node(ossia::exec_state_facade st) noexcept
    {
      m_inlets.reserve(total_input_ports);
      m_outlets.reserve(total_output_ports);

      // Initialize our own buffers
      // FIXME

      // Initialize internal effects buffer
      avnd::process_setup setup;
      setup.rate = st.sampleRate();
      setup.frames_per_buffer = st.bufferSize();
      // FIXME
      setup.input_channels = 2;
      setup.output_channels = 2;
      avnd::prepare(impl, setup);
    }
};

template <typename T>
static void do_prepare(T& impl, ossia::exec_state_facade st, int new_ins, int new_outs)
{
  avnd::process_setup setup;
  setup.rate = st.sampleRate();
  setup.frames_per_buffer = st.bufferSize();
  // FIXME
  setup.input_channels = new_ins;
  setup.output_channels = new_outs;
  avnd::prepare(impl, setup);
}

static void safety_checks(const ossia::token_request& tk, ossia::exec_state_facade st)
{
  auto [start, frames] = st.timings(tk);
  qDebug() <<" want: " << avnd::input_channels<T>(-1) << avnd::output_channels<T>(-1);
  qDebug() <<" have: " << actual_input_channels << actual_output_channels;
  qDebug() <<" port: " << audio_in.data.channels() << audio_out.data.channels();

  qDebug( ) << start << frames;

  for(auto& chan : audio_in.data) {
    qDebug() << "input: " << chan.size();
  }
  for(auto& chan : audio_out.data) {
    qDebug() << "output: " << chan.size();
  }
}
*/

// void process(double** in, double** out, int N)

// Span and linear ports borrow their storage until all voices have run.
// Keep voice zero in the regular host buffers and prepare independent rows
// for the other voices when the audio layout is negotiated.
template <typename T>
struct node_control_buffers : avnd::control_storage<T>
{
};

template <independent_voice_inputs T>
struct node_control_buffers<T> : avnd::control_storage<T>
{
  using spans = avnd::span_timed_parameter_input_introspection<T>;
  using linear = avnd::linear_timed_parameter_input_introspection<T>;
  struct row
      : avnd::span_timed_param_input_storage<T>
      , avnd::linear_timed_param_input_storage<T>
  {
    std::bitset<avnd::control_input_introspection<T>::size> presses;
  };
  std::vector<row> extra;
  auto& timed_spans(std::size_t voice) noexcept
  {
    return voice ? extra[voice - 1].span_timed_inputs : this->span_timed_inputs;
  }
  void reserve_space(avnd::effect_container<T>& t, int size)
  {
    avnd::control_storage<T>::reserve_space(t, size);
    extra.resize(t.effect.empty() ? 0 : t.effect.size() - 1);
    for(std::size_t i = 0; i < extra.size(); ++i)
    {
      auto& in = t.full_state(i + 1).inputs;
      if constexpr(spans::size > 0)
        spans::for_all_n(in, [&]<auto N>(auto& port, avnd::predicate_index<N>) {
          auto& buf = tpl::get<N>(extra[i].span_timed_inputs);
          buf.reserve(avnd::span_timed_capacity(size));
          port.values = {buf.data(), std::size_t(0)};
        });
      if constexpr(linear::size > 0)
        linear::for_all_n(in, [&]<auto N>(auto& port, avnd::predicate_index<N>) {
          auto& buf = tpl::get<N>(extra[i].linear_inputs);
          buf.resize(size);
          port.values = buf.data();
        });
    }
  }
  void clear_inputs(avnd::effect_container<T>& t)
  {
    avnd::control_storage<T>::clear_inputs(t);
    for(auto& row : extra)
    {
      if constexpr(linear::size > 0)
        tpl::apply([](auto&... v) {
          (std::fill(
               v.begin(), v.end(), typename std::decay_t<decltype(v)>::value_type{}),
           ...);
        }, row.linear_inputs);
      if constexpr(spans::size > 0)
        tpl::apply([](auto&... v) { (v.clear(), ...); }, row.span_timed_inputs);
    }
  }
};

template <typename T>
class safe_node_base_base : public ossia::nonowning_graph_node
{
public:
  using processor_type = T;
  safe_node_base_base(int buffer_size, double sample_rate)
      : channels{this->impl}
  {
  }

  int start_frame_for_this_tick = 0;
  int frame_count_for_this_tick = 0;

  //! Frames the node is prepared for: grows with the largest tick seen.
  int buffer_size{};
  //! Frames of the engine buffer for the current tick, which the audio
  //! channels span; can be smaller than buffer_size.
  int tick_buffer_size{};
  //! Once it has ticked, it is set up again on the audio thread
  bool ticking{false};
  bool audio_channels_changed{false};
  double sample_rate{};
  double tempo{ossia::root_tempo};

  AVND_NO_UNIQUE_ADDRESS oscr::soundfile_storage<T> soundfiles;

  AVND_NO_UNIQUE_ADDRESS oscr::midifile_storage<T> midifiles;

#if defined(OSCR_HAS_MMAP_FILE_STORAGE)
  AVND_NO_UNIQUE_ADDRESS oscr::raw_file_storage<T> rawfiles;
#endif

  AVND_NO_UNIQUE_ADDRESS avnd::effect_container<T> impl;

  AVND_NO_UNIQUE_ADDRESS oscr::builtin_arg_audio_ports<T> audio_ports;

  AVND_NO_UNIQUE_ADDRESS oscr::builtin_arg_value_ports<T> arg_value_ports;

  AVND_NO_UNIQUE_ADDRESS oscr::builtin_message_value_ports<T> message_ports;

  AVND_NO_UNIQUE_ADDRESS oscr::inlet_storage<T> ossia_inlets;

  AVND_NO_UNIQUE_ADDRESS oscr::outlet_storage<T> ossia_outlets;

  AVND_NO_UNIQUE_ADDRESS avnd::audio_channel_manager<T> channels;

  AVND_NO_UNIQUE_ADDRESS avnd::midi_storage<T> midi_buffers;
  AVND_NO_UNIQUE_ADDRESS oscr::current_buffer_midi<T> midi_tick_batch;
  AVND_NO_UNIQUE_ADDRESS oscr::midi_input_assembly<T> midi_input_assembly;

  void begin_execution() noexcept override
  {
    this->midi_tick_batch.clear();
  }

  AVND_NO_UNIQUE_ADDRESS node_control_buffers<T> control_buffers;

  AVND_NO_UNIQUE_ADDRESS oscr::time_control_storage<T> time_controls;

  AVND_NO_UNIQUE_ADDRESS avnd::callback_storage<T> callbacks;

  AVND_NO_UNIQUE_ADDRESS avnd::smooth_storage<T> smooth;

  AVND_NO_UNIQUE_ADDRESS oscr::spectrum_storage<T> spectrums;

  AVND_NO_UNIQUE_ADDRESS controls_queue<T> control;

  AVND_NO_UNIQUE_ADDRESS oscr::dynamic_ports_storage<T> dynamic_ports;

  AVND_NO_UNIQUE_ADDRESS oscr::message_processor<T> messages;

  using control_input_values_type
      = avnd::filter_and_apply<controls_type_t, avnd::control_input_introspection, T>;
  using control_output_values_type
      = avnd::filter_and_apply<controls_type_t, avnd::control_output_introspection, T>;
};

template <std::size_t Index, typename F>
AVND_INLINE_FLATTEN static constexpr void
invoke_helper(F& f, auto& avnd_ports, auto& ossia_ports)
{
  f(avnd::pfr::get<Index>(avnd_ports), tuplet::get<Index>(ossia_ports),
    avnd::field_index<Index>{});
}

template <typename T, typename AudioCount>
class safe_node_base : public safe_node_base_base<T>
{
public:
  using inputs_t = typename avnd::inputs_type<T>::type;
  using outputs_t = typename avnd::outputs_type<T>::type;
  using param_in_info = avnd::parameter_input_introspection<T>;
  using midi_in_info = avnd::midi_input_introspection<T>;
  using midi_out_info = avnd::midi_output_introspection<T>;

  uint64_t instance{};

  safe_node_base(int buffer_size, double sample_rate, uint64_t uid)
      : safe_node_base_base<T>{buffer_size, sample_rate}
      , instance{uid}
  {
    this->buffer_size = buffer_size;
    this->tick_buffer_size = buffer_size;
    this->sample_rate = sample_rate;

    reinit();

    if constexpr(avnd::sample_arg_processor<T> || avnd::sample_port_processor<T>)
    {
      this->smooth.init(this->impl, sample_rate);
    }
    else
    {
      // FIXME buffer_size can be variable: to be precise, we have to compute the ratio on each frame
      this->smooth.init(this->impl, sample_rate / buffer_size);
    }

    // constexpr const int total_input_channels = avnd::input_channels<T>(-1);
    // constexpr const int total_output_channels = avnd::output_channels<T>(-1);

    this->channels.set_input_channels(this->impl, 0, 2);
    this->channels.set_output_channels(this->impl, 0, 2);

    // TODO
    this->impl.init_channels(2, 2);
    this->time_controls.init(this->impl);
  }

  void reinit()
  {
    this->audio_ports.init(this->m_inlets, this->m_outlets);
    this->arg_value_ports.init(this->m_inlets, this->m_outlets);
    this->message_ports.init(this->m_inlets);
    this->soundfiles.init(this->impl);
  }

  template <typename Functor>
  AVND_INLINE_FLATTEN void process_inputs_impl(Functor& f, auto& in)
  {
    using info = avnd::input_introspection<T>;
    [&]<typename K, K... Index>(std::integer_sequence<K, Index...>) {
      using namespace tpl;
      (invoke_helper<Index>(f, in, this->ossia_inlets.ports), ...);
        }(typename info::indices_n{});
  }

  template <typename Functor>
  AVND_INLINE_FLATTEN void process_outputs_impl(Functor& f, auto& out)
  {
    using info = avnd::output_introspection<T>;
    [&]<typename K, K... Index>(std::integer_sequence<K, Index...>) {
      (invoke_helper<Index>(f, out, this->ossia_outlets.ports), ...);
        }(typename info::indices_n{});
  }

  template <typename Functor, typename... Args>
  AVND_INLINE_FLATTEN void process_all_ports(Args&&... args)
  {
    std::size_t voice = 0;
    for(auto [impl, i, o] : this->impl.full_state())
    {
      static_assert(std::is_reference_v<decltype(impl)>);
      Functor f{*this, impl, args...};
      if constexpr(requires { f.voice = voice; })
        f.voice = voice++;
      if constexpr(avnd::inputs_type<T>::size > 0)
        process_inputs_impl(f, i);
      if constexpr(avnd::outputs_type<T>::size > 0)
        process_outputs_impl(f, o);
    }
  }

  void clear_all_ports()
  {
    this->m_inlets.clear();
    this->m_outlets.clear();
    this->dynamic_ports = {};
  }

  void initialize_all_ports()
  {
    // Setup inputs
    if constexpr(avnd::inputs_type<T>::size > 0)
    {
      using in_info = avnd::input_introspection<T>;
      using in_type = typename avnd::inputs_type<T>::type;
      auto& port_tuple = this->ossia_inlets.ports;

      [&]<typename K, K... Index>(std::integer_sequence<K, Index...>) {
        setup_inlets<safe_node_base_base<T>> init{*this, this->m_inlets};
        (init(
             avnd::field_reflection<Index, avnd::pfr::tuple_element_t<Index, in_type>>{},
             tuplet::get<Index>(port_tuple)),
         ...);
          }(typename in_info::indices_n{});
    }

    // Setup outputs
    if constexpr(avnd::outputs_type<T>::size > 0)
    {
      using out_info = avnd::output_introspection<T>;
      using out_type = typename avnd::outputs_type<T>::type;
      auto& port_tuple = this->ossia_outlets.ports;

      [&]<typename K, K... Index>(std::integer_sequence<K, Index...>) {
        setup_outlets<safe_node_base_base<T>> init{*this, this->m_outlets};
        (init(
             avnd::field_reflection<
                 Index, avnd::pfr::tuple_element_t<Index, out_type>>{},
             tuplet::get<Index>(port_tuple)),
         ...);
          }(typename out_info::indices_n{});
    }

    // Small setup step for the variable channel counts
    this->process_all_ports<setup_variable_audio_ports<safe_node_base, T>>();
    this->process_all_ports<setup_raw_ossia_ports<safe_node_base, T>>();
  }

  void reload_all_ports(auto& inputs_ptr_tuple, auto& outputs_ptr_tuple)
  {
    if constexpr(avnd::inputs_type<T>::size > 0)
    {
      using in_info = avnd::input_introspection<T>;
      using in_type = typename avnd::inputs_type<T>::type;
      auto& port_tuple = this->ossia_inlets.ports;

      [&]<typename K, K... Index>(std::integer_sequence<K, Index...>) {
        apply_inlets<safe_node_base_base<T>> init{*this, this->m_inlets};
        (init(
             avnd::field_reflection<Index, avnd::pfr::tuple_element_t<Index, in_type>>{},
             tuplet::get<Index>(port_tuple), tuplet::get<Index>(inputs_ptr_tuple.ports)),
         ...);
      }(typename in_info::indices_n{});
    }

    // Setup outputs
    if constexpr(avnd::outputs_type<T>::size > 0)
    {
      using out_info = avnd::output_introspection<T>;
      using out_type = typename avnd::outputs_type<T>::type;
      auto& port_tuple = this->ossia_outlets.ports;

      [&]<typename K, K... Index>(std::integer_sequence<K, Index...>) {
        apply_outlets<safe_node_base_base<T>> init{*this, this->m_outlets};
        (init(
             avnd::field_reflection<
                 Index, avnd::pfr::tuple_element_t<Index, out_type>>{},
             tuplet::get<Index>(port_tuple),
             tuplet::get<Index>(outputs_ptr_tuple.ports)),
         ...);
      }(typename out_info::indices_n{});
    }

    // Small setup step for the variable channel counts
    this->process_all_ports<setup_variable_audio_ports<safe_node_base, T>>();
    this->process_all_ports<setup_raw_ossia_ports<safe_node_base, T>>();
  }

  void finish_init()
  {
    // Initialize the callbacks
    if constexpr(avnd::callback_introspection<outputs_t>::size > 0)
    {
      auto callbacks_initializer = [this]<
                                       typename Field, template <typename...> typename L,
                                       typename Ret, typename... Args, std::size_t Idx>(
                                       Field& field, L<Ret, Args...>, avnd::num<Idx>) {
        return do_callback<safe_node_base, Idx, Field, Ret, Args...>{*this};
      };
      this->callbacks.wrap_callbacks(this->impl, callbacks_initializer);
    }

    // Initialize the other ports
    this->initialize_all_ports();

    // Initialize the controls with their default values
    avnd::init_controls(this->impl);

    static_cast<AudioCount&>(*this).scan_audio_input_channels();
  }

  // Handling controls
  template <typename Val, std::size_t N>
  void control_updated_from_ui(Val&& new_value)
  {
    if constexpr(requires { avnd::effect_container<T>::multi_instance; })
    {
      for(const auto& state : this->impl.full_state())
      {
        // Replace the value in the field
        auto& field
            = avnd::control_input_introspection<T>::template field<N>(state.inputs);

        // OPTIMIZEME we're loosing a few allocations here that should be gc'd
        field.value = new_value;

        if_possible(field.update(state.effect));
      }
    }
    else
    {
      // Replace the value in the field
      auto& field
          = avnd::control_input_introspection<T>::template field<N>(this->impl.inputs());

      std::swap(field.value, new_value);

      if_possible(field.update(this->impl.effect));
    }

    // Mark the control as changed
    this->control.inputs_set.set(N);
  }

  // N is the index of the port in dynamic_ports_input_introspection<T>.
  // The value is dropped if dynamic_port is out of range: the UI may send an
  // update for a port that has just been removed, or before the port vector
  // was resized here.
  template <typename Val, std::size_t N>
  void control_updated_from_ui(Val&& new_value, int dynamic_port)
  {
    if(dynamic_port < 0)
      return;
    const auto k = static_cast<std::size_t>(dynamic_port);

    if constexpr(requires { avnd::effect_container<T>::multi_instance; })
    {
      for(const auto& state : this->impl.full_state())
      {
        // Replace the value in the field
        auto& field = avnd::dynamic_ports_input_introspection<T>::template field<N>(
            state.inputs);
        if(k >= field.ports.size())
          continue;
        auto& port = field.ports[k];

        // OPTIMIZEME we're loosing a few allocations here that should be gc'd
        port.value = new_value;

        if_possible(port.update(state.effect));
      }
    }
    else
    {
      // Replace the value in the field
      auto& field = avnd::dynamic_ports_input_introspection<T>::template field<N>(
          this->impl.inputs());
      if(k >= field.ports.size())
        return;
      auto& port = field.ports[k];

      std::swap(port.value, new_value);

      if_possible(port.update(this->impl.effect));
    }

    // Not marked in control.inputs_set: that bitset is indexed by control input
    // (control_input_introspection), not by dynamic port, and with more dynamic
    // ports than controls the index would fall outside the bitset.
  }
  void audio_configuration_changed(ossia::exec_state_facade st)
  {
    // qDebug() << "New Audio configuration: "
    //          << this->channels.actual_runtime_inputs
    //          << this->channels.actual_runtime_outputs;
    // Allocate buffers, setup everything
    avnd::process_setup setup_info{
        .input_channels = this->channels.actual_runtime_inputs,
        .output_channels = this->channels.actual_runtime_outputs,
        .frames_per_buffer = this->buffer_size,
        .rate = this->sample_rate,
        .instance = this->instance,
        .samples_to_model = st.samplesToModel(),
        .model_to_samples = st.modelToSamples(),
    };

    // This allocates the buffers that may be used for conversion
    // if e.g. we have an API that works with doubles,
    // and a plug-in that expects floats.
    // Here for instance we allocate buffers for an host that may invoke "process" with either floats or doubles.
    if constexpr(requires(AudioCount t) { t.processor; })
    {
      auto& self = static_cast<AudioCount&>(*this);
      self.processor.allocate_buffers(setup_info, float{});
      self.processor.allocate_buffers(setup_info, double{});
    }

    // Initialize the channels for the effect duplicator
    this->impl.init_channels(setup_info.input_channels, setup_info.output_channels);
    this->time_controls.init(this->impl);

    // Setup buffers for storing MIDI messages, FFTs, etc.

    {
      this->midi_buffers.reserve_space(this->impl, this->buffer_size);
      if constexpr(
          oscr::use_local_midi_tick_batch<T>
          && avnd::midi_output_introspection<T>::size > 0)
      {
        const auto reserve
            = oscr::local_midi_tick_batch_reserve<T>(std::size_t(this->buffer_size));
        this->midi_tick_batch.reserve(reserve);
        // Each run copies the whole batch to the outlet
        for(auto* outlet : this->m_outlets)
          if(auto* port = outlet->template target<ossia::midi_port>())
            port->messages.reserve(reserve);
      }
      this->control_buffers.reserve_space(this->impl, this->buffer_size);
      this->spectrums.reserve_space(this->impl, this->buffer_size, !this->ticking);
    }

    // Effect-specific preparation
    avnd::prepare(this->impl, setup_info);
  }

  void set_channels(ossia::audio_port& port, int channels)
  {
    const int cur = port.channels();
    if(cur != channels)
    {
      // qDebug() << "Setting port channels: " << channels;
      port.set_channels(channels);
    }

    // Exactly the tick: a channel sized for another block size would carry
    // stale frames past the end of the tick to the downstream nodes.
    for(auto& chan : port)
    {
      if(chan.size() != std::size_t(this->tick_buffer_size))
        chan.resize(this->tick_buffer_size);
    }
  }

  void update_tempo(double new_tempo)
  {
    using time_controls = avnd::time_control_input_introspection<T>;
    if constexpr(time_controls::size > 0)
    {
      if(!ossia::safe_isfinite(new_tempo) || new_tempo <= 0.)
        return;
      this->tempo = new_tempo;
      [this, new_tempo]<std::size_t... I>(std::index_sequence<I...>) {
        (this->time_controls.set_tempo(
             this->impl, avnd::predicate_index<I>{},
             time_controls::index_to_field_index(avnd::predicate_index<I>{}), new_tempo),
         ...);
      }(std::make_index_sequence<time_controls::size>{});
    }
  }

  bool prepare_run(
      const ossia::token_request& tk, ossia::exec_state_facade st, int start, int frames)
  {
    // Update metadatas
    this->update_tempo(tk.tempo);

    // The engine buffer can change size at runtime (another client of the
    // audio server imposing its block size): the channel scan below sizes the
    // audio channels to this tick's buffer, and the processor reads and writes
    // its samples [start, start + frames). Buffers prepared for fewer frames
    // are reallocated; larger ones are kept, a smaller tick fits in them.
    this->tick_buffer_size = std::max(st.bufferSize(), start + frames);
    this->ticking = true;
    bool changed = false;
    if(this->tick_buffer_size > this->buffer_size)
    {
      this->buffer_size = this->tick_buffer_size;
      changed = true;
    }

    // Check all the audio channels
    changed |= static_cast<AudioCount&>(*this).scan_audio_input_channels();

    changed |= std::exchange(this->audio_channels_changed, false);

    if(changed)
    {
      audio_configuration_changed(st);
    }

    // Clean up MIDI output ports
    this->midi_buffers.clear_outputs(this->impl);

    // Clean up sample-accurate control output ports
    this->control_buffers.clear_outputs(this->impl);

    // Save the current start and frames
    this->start_frame_for_this_tick = start;
    this->frame_count_for_this_tick = frames;

    // Process inputs of all sorts
    this->process_all_ports<set_ossia_node_in_port<safe_node_base, T>>();
    this->process_all_ports<process_before_run<safe_node_base, T>>(start, frames);

    // Process messages
    if constexpr(avnd::messages_type<T>::size > 0)
    {
      avnd::messages_introspection<T>::for_all(
          [&](auto m) { this->messages(*this, m); });
    }

    return true;
  }

  void process_smooth() { this->smooth.smooth_all(this->impl); }

  // Copies the control values field by field into a buffer that was written
  // before, so that the values that hold memory reuse it. Done whether or not
  // the host listens: there may be no later tick to hand them over in.
  template <typename Controls>
  static void publish_controls(auto& ports, auto& buffer, auto& unread)
  {
    // An optional value is there for a single tick: the ticks that replace this
    // one before the host reads it keep the value.
    const bool keep = buffer.has_new_data();
    auto& buf = buffer.write_buffer();
    Controls::for_all_n(
        ports, [&]<std::size_t N>(auto& field, avnd::predicate_index<N>) {
      using namespace std;
      if constexpr(avnd::optional_ish<std::decay_t<decltype(field.value)>>)
      {
        auto& last = get<N>(unread);
        if(field.value || !keep)
          last = field.value;
        get<N>(buf) = last;
      }
      else
      {
        get<N>(buf) = field.value;
      }
    });
    buffer.publish();
  }

  void publish_controls_in()
  {
    // The single editor displays the first voice.
    for(auto state : this->impl.full_state())
    {
      publish_controls<avnd::control_input_introspection<T>>(
          state.inputs, this->control.ins_buffer, this->control.ins_unread);
      break;
    }
  }

  void publish_controls_out()
  {
    // Note that this does not yet make a lot of sens for polyphonic effects
    for(auto state : this->impl.full_state())
    {
      publish_controls<avnd::control_output_introspection<T>>(
          state.outputs, this->control.outs_buffer, this->control.outs_unread);
      break;
    }
  }

  auto& momentary_presses(std::size_t voice) noexcept
  {
    if constexpr(independent_voice_inputs<T>)
      if(voice)
        return this->control_buffers.extra[voice - 1].presses;
    return this->control.momentary_presses;
  }

  void finish_run()
  {
    // Bool controls pressed by an impulse were on for this tick only
    if constexpr(avnd::control_input_introspection<T>::size > 0)
    {
      std::size_t voice = 0;
      for(auto [impl, i, o] : this->impl.full_state())
      {
        auto& pressed = momentary_presses(voice);
        if(pressed.any())
        {
          release_momentary_buttons<safe_node_base, T> f{*this, impl, voice};
          this->process_inputs_impl(f, i);
          pressed.reset();
        }
        ++voice;
      }
    }

    // Clear control bitsets for UI
    if constexpr(avnd::control_input_introspection<T>::size > 0)
    {
      if(this->control.inputs_set.any())
      {
        // Notify the UI
        publish_controls_in();
        this->control.inputs_set.reset();
      }
    }

    // Copy output events
    this->process_all_ports<process_after_run<safe_node_base, T>>();

    // Clean up MIDI inputs
    this->midi_buffers.clear_inputs(this->impl);

    // Clean up sample-accurate control input ports
    this->control_buffers.clear_inputs(this->impl);

    if constexpr(avnd::control_output_introspection<T>::size > 0)
    {
      if(this->control.outputs_set.any())
      {
        // Notify the UI
        publish_controls_out();
        this->control.outputs_set.reset();
      }
    }
  }

  std::string label() const noexcept override
  {
    return std::string{avnd::get_name<T>()};
  }

  template <typename Field, typename Val, std::size_t NField>
  OSSIA_INLINE constexpr bool from_ossia_value(
      Field& field, const ossia::value& src, Val& dst, avnd::field_index<NField>)
  {
    if constexpr(avnd::grid_parameter<Field>)
      return oscr::from_ossia_value(src, dst);
    else if constexpr(avnd::enum_ish_parameter<Field>)
      return oscr::from_ossia_value(field, src, dst);
    else
    {
      oscr::from_ossia_value(field, src, dst);
      return true;
    }
  }

  template <avnd::smooth_parameter_port Field, typename Val, std::size_t NField>
  inline bool from_ossia_value(
      Field& field, const ossia::value& src, Val& dst, avnd::field_index<NField> idx)
  {
    Val next;
    oscr::from_ossia_value(src, next);
    this->smooth.update_target(field, next, idx);
    return false;
  }

  template <avnd::time_control_port Field, typename Val>
  void apply_duration(Field& field, Val& dst, const ossia::vec3f& v) const
  {
    const bool sync = v[1] != 0.f;
    dst = sync ? to_seconds(v[0], this->tempo) : v[0];
    if_possible(field.sync = sync);
    if constexpr(requires { field.bar_sync = true; })
      if(sync)
        field.bar_sync = bar_sync_of(v[1]);
  }

  template <avnd::time_control_port Field, typename Val, std::size_t NField>
  inline bool from_ossia_value(
      Field& field, const ossia::value& src, Val& dst, avnd::field_index<NField> idx)
  {
    return set_duration(field, src, dst, idx, std::nullopt);
  }

  template <avnd::time_control_port Field, typename Val, std::size_t NField>
  bool set_duration(
      Field& field, const ossia::value& src, Val& dst, avnd::field_index<NField> idx,
      std::optional<std::size_t> voice)
  {
    const auto v = chooser_value(src, false);
    if(!v)
      return false;
    this->time_controls.update_control(this->impl, idx, (*v)[0], (*v)[1] != 0.f, voice);
    apply_duration(field, dst, *v);
    return true;
  }

  // Apply the entire edit on the execution thread, at its current tempo.
  template <std::size_t NField>
  void duration_updated_from_ui(const ossia::vec3f& v, avnd::field_index<NField> idx)
  {
    this->time_controls.update_control(this->impl, idx, v[0], v[1] != 0.f);
    for(auto state : this->impl.full_state())
    {
      auto& field = avnd::pfr::get<NField>(state.inputs);
      apply_duration(field, field.value, v);
      if_possible(field.update(state.effect));
    }
    this->control.inputs_set.set(
        avnd::control_input_introspection<T>::field_index_to_index(idx));
  }

  void midifile_load_request(std::string& str, int idx)
  {
    fprintf(stderr, "midifile_load_request %s:%d\n", str.c_str(), idx);
  }
  void raw_file_load_request(std::string& str, int idx)
  {
    fprintf(stderr, "raw_file_load_request %s:%d\n", str.c_str(), idx);
  }

  template <std::size_t N, std::size_t NField>
  ossia::audio_handle soundfile_loaded(
      ossia::audio_handle& hdl, avnd::predicate_index<N>, avnd::field_index<NField>)
  {
    return this->soundfiles.load(
        this->impl, hdl, avnd::predicate_index<N>{}, avnd::field_index<NField>{});
  }

  template <std::size_t N, std::size_t NField>
  std::shared_ptr<oscr::midifile_data> midifile_loaded(
      const std::shared_ptr<oscr::midifile_data>& hdl, avnd::predicate_index<N>,
      avnd::field_index<NField>)
  {
    return this->midifiles.load(
        this->impl, hdl, avnd::predicate_index<N>{}, avnd::field_index<NField>{});
  }

#if OSCR_HAS_MMAP_FILE_STORAGE
  template <std::size_t N, std::size_t NField>
  std::shared_ptr<oscr::raw_file_data> file_loaded(
      const std::shared_ptr<oscr::raw_file_data>& hdl, avnd::predicate_index<N>,
      avnd::field_index<NField>)
  {
    return this->rawfiles.load(
        this->impl, hdl, avnd::predicate_index<N>{}, avnd::field_index<NField>{});
  }
#endif
};

// FIXME these concepts are super messy

template <typename FP, typename T>
concept real_mono_processor = !avnd::tag_cv<T>
                              && (avnd::mono_per_sample_arg_processor<FP, T>
                                  || avnd::mono_per_sample_port_processor<FP, T>
                                  || avnd::monophonic_single_port_audio_effect<FP, T>
                                  || avnd::mono_per_channel_arg_processor<FP, T>
                                  || avnd::mono_per_channel_port_processor<FP, T>)
                              && avnd::dynamic_ports_input_introspection<T>::size == 0
                              && avnd::dynamic_ports_output_introspection<T>::size == 0;
template <typename T>
concept real_good_mono_processor
    = real_mono_processor<float, T> || real_mono_processor<double, T>;

template <typename T>
concept mono_generator = !avnd::tag_cv<T>
                         && (avnd::monophonic_single_port_generator<float, T>
                             || avnd::monophonic_single_port_generator<double, T>);

template <typename T>
concept ossia_compatible_nonaudio_processor
    = avnd::tag_cv<T>
      || !(avnd::audio_argument_processor<T> || avnd::audio_port_processor<T>);

template <typename T>
concept ossia_compatible_audio_processor
    = !avnd::tag_cv<T>
      && (avnd::poly_sample_array_input_port_count<double, T> > 0
          || avnd::poly_sample_array_output_port_count<double, T> > 0)
      && avnd::dynamic_ports_input_introspection<T>::size == 0
      && avnd::dynamic_ports_output_introspection<T>::size == 0;

template <typename T>
concept ossia_compatible_dynamic_audio_processor
    = !avnd::tag_cv<T>
      && (avnd::poly_sample_array_input_port_count<double, T> > 0
          || avnd::poly_sample_array_output_port_count<double, T> > 0)
      && oscr::has_dynamic_ports<T>;

struct tick_info
{
  const ossia::graph_node& self;
  const ossia::token_request& tk;
  ossia::exec_state_facade st;
  int64_t m_frames{};

  int64_t frames() const noexcept { return m_frames; }
  int64_t start_in_flicks() const noexcept { return tk.prev_date.impl; }
  int64_t end_in_flicks() const noexcept { return tk.date.impl; }

  int64_t position_in_frames() const noexcept { return self.processed_frames(); }

  auto signature() const noexcept
  {
    struct sig
    {
      int num{}, denom{};
    };
    return sig{.num = tk.signature.upper, .denom = tk.signature.lower};
  }
  double speed() const noexcept { return tk.speed; }
  double tempo() const noexcept { return tk.tempo; }
  double relative_position() const noexcept { return tk.position(); }
  double parent_duration() const noexcept { return tk.parent_duration.impl; }
  double position_in_seconds() const noexcept { return position_in_nanoseconds() / 1e9; }
  double position_in_nanoseconds() const noexcept
  {
    return (st.currentDate() - st.startDate());
  }
  double last_signature_change() const noexcept
  {
    return tk.musical_start_last_signature;
  }
  double start_position_in_quarters() const noexcept
  {
    return tk.musical_start_position;
  }
  double end_position_in_quarters() const noexcept { return tk.musical_end_position; }
  double bar_at_start() const noexcept { return tk.musical_start_last_bar; }
  double bar_at_end() const noexcept { return tk.musical_end_last_bar; }
};
}

namespace avnd
{

template <typename T>
  requires(std::same_as<std::remove_cvref_t<typename T::tick>, ossia::token_request>)
inline constexpr const ossia::token_request&
get_tick_or_frames(avnd::effect_container<T>& implementation, const oscr::tick_info& v)
{
  return v.tk;
}

}
