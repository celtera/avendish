#pragma once

#include <halp/audio.hpp>
#include <halp/controls.hpp>
#include <halp/meta.hpp>
#include <halp/sample_accurate_controls.hpp>
#include <ossia/network/value/value.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

namespace ao
{
/**
 * Turns control values into audio-rate signals.
 *
 * A number gives one channel; a vec2, vec3, vec4 or a list gives one channel
 * for each of its numbers. A value takes effect on the sample it is stamped
 * with and is held until the next one. An impulse gives a gate on the first
 * channel: 1 for the trigger length, then 0.
 */
struct ControlToCV
{
public:
  halp_meta(name, "Control to CV")
  halp_meta(c_name, "control_to_cv")
  halp_meta(author, "Jean-Michaël Celerier")
  halp_meta(
      description,
      "Convert control values to audio signals: one channel for each number of "
      "the value, sample-accurate, with optional smoothing, scale and offset")
  halp_meta(category, "Audio/Utilities")
  halp_meta(uuid, "22076692-8ac2-43e4-bfca-0bf7945a748b")

  static constexpr int max_channels = 1024;

  enum Smoothing
  {
    None,
    Linear,
    Exponential
  };

  struct
  {
    halp::accurate<halp::val_port<"Input", ossia::value>> value;
    struct : halp::enum_t<Smoothing, "Smoothing">
    {
      halp_meta(
          description,
          "None: steps. Linear: a ramp to each new value. Exponential: a slew "
          "that slows down as it gets there.")
    } smoothing;
    struct : halp::knob_f32<"Smoothing time", halp::range{0., 2000., 10.}>
    {
      halp_meta(description, "Time to reach a new value, in milliseconds")
    } time;
    struct : halp::spinbox_f32<"Scale", halp::range{-1000., 1000., 1.}>
    {
      halp_meta(description, "The signal is the value times Scale, plus Offset")
    } scale;
    halp::spinbox_f32<"Offset", halp::range{-1000., 1000., 0.}> offset;
    struct : halp::spinbox_i32<"Channels", halp::range{0, max_channels, 0}>
    {
      halp_meta(
          description,
          "Count of output channels; 0 follows the value: one for each of its "
          "numbers")
    } channels;
    struct : halp::knob_f32<"Trigger length", halp::range{0., 1000., 1.}>
    {
      halp_meta(
          description,
          "How long the gate of an impulse lasts, in milliseconds; at least one "
          "sample")
    } trigger;
  } inputs;

  struct
  {
    halp::variable_audio_bus<"Output", double> audio;
  } outputs;

  using setup = halp::setup;
  void prepare(halp::setup s)
  {
    m_rate = s.rate > 0. ? s.rate : 44100.;
    m_raw.reserve(max_channels);
    m_scratch.reserve(max_channels);
    m_target.reserve(max_channels);
    m_current.reserve(max_channels);
    m_step.reserve(max_channels);
    m_ramp.reserve(max_channels);
    resize(wantedChannels());
    outputs.audio.request_channels(int(m_target.size()));
  }

  void operator()(int frames)
  {
    auto& events = inputs.value.values;

    const double scale = inputs.scale.value, offset = inputs.offset.value;
    const double time_samples = std::max(0., double(inputs.time.value) * 1e-3 * m_rate);
    const Smoothing smoothing = time_samples >= 1. ? inputs.smoothing.value : None;
    // Reaches 99% of the way in the smoothing time
    const double coeff
        = smoothing == Exponential ? 1. - std::exp(-4.6 / time_samples) : 1.;

    // A value that came without a usable timestamp: taken at the start
    if(events.empty() && numbers(inputs.value.value, m_scratch) && m_scratch != m_raw)
    {
      apply(m_scratch);
      retarget(smoothing, time_samples);
    }

    const int channels = wantedChannels();
    if(int(m_target.size()) != channels)
      resize(channels);

    if(outputs.audio.channels != channels)
    {
      // The bus has the new count from the next buffer on: until then the
      // values are taken without their transitions
      outputs.audio.request_channels(channels);
      for(auto& [ts, v] : events)
        take(v);
      resize(wantedChannels());
      settle();
      events.clear();
      return;
    }

    auto next = events.begin();
    int frame = 0;
    while(frame < frames)
    {
      while(next != events.end() && next->first <= frame)
      {
        take(next->second);
        if(int(m_target.size()) == channels)
          retarget(smoothing, time_samples);
        ++next;
      }
      // A change of count is followed from the next buffer on
      if(int(m_target.size()) != channels)
        resize(channels);

      const int until = next != events.end() ? std::min(frames, next->first) : frames;
      for(int c = 0; c < channels; c++)
      {
        double* out = outputs.audio.samples[c];
        double cur = m_current[c];
        const double target = m_target[c];
        switch(smoothing)
        {
          case None:
            cur = target;
            for(int i = frame; i < until; i++)
              out[i] = cur * scale + offset;
            break;
          case Linear:
          {
            int ramp = m_ramp[c];
            const double step = m_step[c];
            for(int i = frame; i < until; i++)
            {
              if(ramp > 0)
              {
                cur += step;
                if(--ramp == 0)
                  cur = target;
              }
              else
                cur = target;
              out[i] = cur * scale + offset;
            }
            m_ramp[c] = ramp;
            break;
          }
          case Exponential:
            for(int i = frame; i < until; i++)
            {
              cur += (target - cur) * coeff;
              out[i] = cur * scale + offset;
            }
            break;
        }
        m_current[c] = cur;
      }

      // The gate of an impulse: on the first channel, over what was written
      if(m_gate > 0 && channels > 0)
      {
        double* out = outputs.audio.samples[0];
        const int end = std::min(until, frame + m_gate);
        for(int i = frame; i < end; i++)
          out[i] = scale + offset;
        m_gate -= end - frame;
        if(m_gate == 0)
        {
          m_target[0] = m_current[0] = 0.;
          m_ramp[0] = 0;
          for(int i = end; i < until; i++)
            out[i] = offset;
        }
      }
      frame = until;
    }

    events.clear();
  }

private:
  struct number_visitor
  {
    std::vector<double>& out;
    void operator()(float v) const { push(v); }
    void operator()(int v) const { push(v); }
    void operator()(bool v) const { push(v ? 1. : 0.); }
    void operator()(char v) const { push(v); }
    template <std::size_t N>
    void operator()(const std::array<float, N>& v) const
    {
      for(float f : v)
        push(f);
    }
    void operator()(const std::vector<ossia::value>& v) const
    {
      for(const auto& e : v)
        e.apply(*this);
    }
    void operator()(const ossia::value_map_type& v) const
    {
      for(const auto& [k, e] : v)
        e.apply(*this);
    }
    void operator()(const auto&) const { }
    void operator()() const { }

    void push(double v) const
    {
      if(int(out.size()) < max_channels && std::isfinite(v))
        out.push_back(v);
    }
  };

  //! The numbers of a value; false when it has none
  static bool numbers(const ossia::value& v, std::vector<double>& out)
  {
    out.clear();
    v.apply(number_visitor{out});
    return !out.empty();
  }

  int wantedChannels() const noexcept
  {
    const int fixed = std::clamp(int(inputs.channels.value), 0, max_channels);
    return fixed > 0 ? fixed : std::max(1, int(m_raw.size()));
  }

  //! Channels that appear start on the number the last value has for them
  void resize(int channels)
  {
    const std::size_t before = m_target.size();
    m_target.resize(channels, 0.);
    m_current.resize(channels, 0.);
    m_step.resize(channels, 0.);
    m_ramp.resize(channels, 0);
    for(std::size_t c = before; c < m_target.size() && c < m_raw.size(); c++)
      m_target[c] = m_current[c] = m_raw[c];
  }

  //! A value received: an impulse opens the gate, numbers become the targets
  void take(const ossia::value& v)
  {
    if(v.target<ossia::impulse>())
    {
      const double samples = double(inputs.trigger.value) * 1e-3 * m_rate;
      m_gate = std::max(1, int(std::lround(samples)));
      return;
    }
    if(numbers(v, m_scratch))
      apply(m_scratch);
  }

  void apply(const std::vector<double>& raw)
  {
    m_raw = raw;
    m_gate = 0;
    if(inputs.channels.value <= 0)
      resize(int(m_raw.size()));
    const int n = std::min(m_raw.size(), m_target.size());
    for(int c = 0; c < n; c++)
      m_target[c] = m_raw[c];
  }

  //! Where each channel goes from where it is
  void retarget(Smoothing smoothing, double time_samples)
  {
    if(smoothing != Linear)
      return;
    const int ramp = std::max(1, int(std::lround(time_samples)));
    for(std::size_t c = 0; c < m_target.size(); c++)
    {
      m_ramp[c] = ramp;
      m_step[c] = (m_target[c] - m_current[c]) / ramp;
    }
  }

  void settle()
  {
    m_current = m_target;
    std::fill(m_ramp.begin(), m_ramp.end(), 0);
  }

  double m_rate{44100.};
  //! The numbers of the last value, before scale and offset
  std::vector<double> m_raw, m_scratch;
  std::vector<double> m_target, m_current, m_step;
  std::vector<int> m_ramp;
  //! Samples left in the gate of an impulse
  int m_gate{};
};

}
