#pragma once
#include <avnd/binding/ossia/node.hpp>

namespace oscr
{
template <real_good_mono_processor T>
class safe_node<T> : public safe_node_base<T, safe_node<T>>
{
public:
  AVND_NO_UNIQUE_ADDRESS avnd::process_adapter<T> processor;

  using safe_node_base<T, safe_node<T>>::safe_node_base;

  template <int Index = 0>
  ossia::audio_inlet& audio_inlet()
  {
    if constexpr(requires { this->audio_ports.in; })
    {
      return this->audio_ports.in;
    }
    else
    {
      using audio_ins
          = avnd::audio_port_introspection<typename avnd::inputs_type<T>::type>;
      static_assert(Index < audio_ins::size);
      constexpr int index_of_audio_input = audio_ins::template map<Index>();
      return tuplet::get<index_of_audio_input>(this->ossia_inlets.ports);
    }
  }
  ossia::audio_outlet& audio_outlet()
  {
    if constexpr(requires { this->audio_ports.out; })
    {
      return this->audio_ports.out;
    }
    else
    {
      using audio_outs
          = avnd::audio_port_introspection<typename avnd::outputs_type<T>::type>;
      static_assert(audio_outs::size == 1);
      constexpr int index_of_audio_output = audio_outs::template map<0>();
      return tuplet::get<index_of_audio_output>(this->ossia_outlets.ports);
    }
  }

  bool scan_audio_input_channels()
  {
    const int current_input_channels = this->channels.actual_runtime_inputs;
    // An inlet left empty by libossia keeps its channels, silent.
    if(audio_inlet()->channels() == 0 && current_input_channels > 0)
    {
      audio_inlet()->set_channels(current_input_channels);
      for(auto& chan : *audio_inlet())
        chan.assign(this->tick_buffer_size, 0.);
    }
    for(auto& chan : *audio_inlet())
    {
      if(chan.size() != std::size_t(this->tick_buffer_size))
        chan.resize(this->tick_buffer_size);
    }

    int port_input_channels = audio_inlet()->channels();
    if(port_input_channels != current_input_channels)
    {
      this->channels.set_input_channels(this->impl, 0, port_input_channels);
      this->channels.set_output_channels(this->impl, 0, port_input_channels);
      this->channels.actual_runtime_inputs = port_input_channels;
      this->channels.actual_runtime_outputs = port_input_channels;

      this->set_channels(*audio_outlet(), port_input_channels);
      return true;
    }
    this->set_channels(*audio_outlet(), port_input_channels);
    return false;
  }

  OSSIA_MAXIMUM_INLINE
  void run(const ossia::token_request& tk, ossia::exec_state_facade st) noexcept override
  {
    auto [start, frames] = st.timings(tk);

    if(!this->prepare_run(tk, st, start, frames))
    {
      this->finish_run();
      return;
    }

    ossia::audio_port& audio_in = *this->audio_inlet();
    ossia::audio_port& audio_out = *this->audio_outlet();

    // Initialize audio ports
    const int current_input_channels = this->channels.actual_runtime_inputs;
    const int current_output_channels = this->channels.actual_runtime_outputs;
    int side_channels = 0;
    if constexpr(avnd::mono_sidechain<T>)
      side_channels = std::min(current_input_channels, int(audio_inlet<1>()->channels()));
    const int rows = current_input_channels + side_channels;
    double** audio_ins = (double**)alloca(sizeof(double*) * (1 + rows));
    double** audio_outs
        = (double**)alloca(sizeof(double*) * (1 + current_output_channels));

    std::fill_n(audio_ins, 1 + rows, nullptr);
    std::fill_n(audio_outs, 1 + current_output_channels, nullptr);
    // The ports span the whole engine buffer; this tick is [start, start + frames).
    for(int i = 0; i < current_input_channels; i++)
    {
      audio_ins[i] = audio_in.channel(i).data() + start;
      audio_outs[i] = audio_out.channel(i).data() + start;
    }

    if constexpr(avnd::mono_sidechain<T>)
    {
      auto& side = *audio_inlet<1>();
      for(int c = 0; c < side_channels; ++c)
        if(side.channel(c).size() >= std::size_t(start + frames))
          audio_ins[current_input_channels + c] = side.channel(c).data() + start;
    }

    // Run
    this->processor.process(
        this->impl,
        avnd::span<double*>{audio_ins, std::size_t(rows)},
        avnd::span<double*>{audio_outs, std::size_t(current_output_channels)},
        tick_info{*this, tk, st, frames}, this->smooth);

    this->finish_run();
  }
};

template <mono_generator T>
class safe_node<T> : public safe_node_base<T, safe_node<T>>
{
public:
  AVND_NO_UNIQUE_ADDRESS avnd::process_adapter<T> processor;

  using safe_node_base<T, safe_node<T>>::safe_node_base;

  static constexpr bool scan_audio_input_channels() { return false; }

  ossia::audio_outlet& audio_outlet()
  {
    if constexpr(requires { this->audio_ports.out; })
    {
      return this->audio_ports.out;
    }
    else
    {
      using audio_outs
          = avnd::audio_port_introspection<typename avnd::outputs_type<T>::type>;
      static_assert(audio_outs::size == 1);
      constexpr int index_of_audio_output = audio_outs::template map<0>();
      return tuplet::get<index_of_audio_output>(this->ossia_outlets.ports);
    }
  }

  OSSIA_MAXIMUM_INLINE
  void run(const ossia::token_request& tk, ossia::exec_state_facade st) noexcept override
  {
    auto [start, frames] = st.timings(tk);

    if(!this->prepare_run(tk, st, start, frames))
    {
      this->finish_run();
      return;
    }

    ossia::audio_port& audio_out = *this->audio_outlet();
    this->set_channels(audio_out, 1);

    // Initialize audio ports
    double* audio_outs[1] = {audio_out.channel(0).data() + start};

    // Run
    this->processor.process(
        this->impl, avnd::span<double*>{}, avnd::span<double*>{audio_outs, 1},
        tick_info{*this, tk, st, frames}, this->smooth);

    this->finish_run();
  }
};
}
