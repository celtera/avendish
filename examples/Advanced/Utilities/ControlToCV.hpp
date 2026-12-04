#pragma once

#include <halp/audio.hpp>
#include <halp/controls.hpp>
#include <halp/meta.hpp>
#include <halp/sample_accurate_controls.hpp>
#include <ossia/network/value/value.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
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
 *
 * Values come far apart compared to samples: the smoothing modes are ways of
 * getting from one to the next.
 * - Linear: a ramp that takes the rise or fall time.
 * - Exponential: a one-pole slew, 99% of the way in that time.
 * - Smooth: two of those in a row, which starts and ends without a corner.
 * - Slew: a constant slope; the time is the one a change of 1 takes.
 * - OneEuro: the 1 euro filter (Casiez, Roussel, Vogel). A one-pole whose
 *   cutoff rises with the speed of the values: a value that barely moves is
 *   smoothed a lot, which removes its jitter, a fast one little, which keeps
 *   the lag low.
 * With Auto time the rise and fall times are the interval between the last
 * two values, so that a source sending at any rate is joined up exactly.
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
      "the value, sample-accurate, with smoothing, scale and offset")
  halp_meta(category, "Audio/Utilities")
  halp_meta(uuid, "22076692-8ac2-43e4-bfca-0bf7945a748b")

  static constexpr int max_channels = 1024;

  enum Smoothing
  {
    None,
    Linear,
    Exponential,
    Smooth,
    Slew,
    OneEuro
  };

  struct
  {
    halp::accurate<halp::val_port<"Input", ossia::value>> value;
    struct : halp::enum_t<Smoothing, "Smoothing">
    {
      halp_meta(
          description,
          "None: steps. Linear: a ramp. Exponential: a slew that slows down as "
          "it gets there. Smooth: no corner at either end. Slew: a constant "
          "slope. OneEuro: more smoothing the slower the value moves.")
    } smoothing;
    struct : halp::knob_f32<"Rise time", halp::range{0., 2000., 10.}>
    {
      halp_meta(
          description,
          "Milliseconds to reach a higher value; with Slew, to rise by 1")
    } rise;
    struct : halp::knob_f32<"Fall time", halp::range{0., 2000., 10.}>
    {
      halp_meta(
          description,
          "Milliseconds to reach a lower value; with Slew, to fall by 1")
    } fall;
    struct : halp::toggle<"Auto time">
    {
      halp_meta(
          description,
          "The rise and fall times follow the interval between the last two "
          "values")
    } auto_time;
    struct : halp::knob_f32<"Cutoff", halp::range{0.01, 100., 1.}>
    {
      halp_meta(
          description,
          "OneEuro: the cutoff in Hz for a value that does not move; lower "
          "removes more jitter")
    } cutoff;
    struct : halp::knob_f32<"Beta", halp::range{0., 100., 1.}>
    {
      halp_meta(
          description,
          "OneEuro: how much the cutoff rises with the speed of the value; "
          "higher lags less on fast moves")
    } beta;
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
    m_mid.reserve(max_channels);
    m_step.reserve(max_channels);
    m_speed.reserve(max_channels);
    m_ramp.reserve(max_channels);
    resize(wantedChannels());
    outputs.audio.request_channels(int(m_target.size()));
  }

  void operator()(int frames)
  {
    auto& events = inputs.value.values;
    const Smoothing smoothing = inputs.smoothing.value;

    // A value that came without a usable timestamp: taken at the start
    if(events.empty() && numbers(inputs.value.value, m_scratch) && m_scratch != m_raw)
    {
      apply(m_scratch, 0);
      retarget(smoothing);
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
        take(v, ts);
      resize(wantedChannels());
      settle();
      events.clear();
      m_clock += frames;
      return;
    }

    const double scale = inputs.scale.value, offset = inputs.offset.value;

    auto next = events.begin();
    int frame = 0;
    while(frame < frames)
    {
      while(next != events.end() && next->first <= frame)
      {
        take(next->second, next->first);
        if(int(m_target.size()) == channels)
          retarget(smoothing);
        ++next;
      }
      // A change of count is followed from the next buffer on
      if(int(m_target.size()) != channels)
        resize(channels);

      const auto [rise, fall] = times();
      const int until = next != events.end() ? std::min(frames, next->first) : frames;
      for(int c = 0; c < channels; c++)
      {
        double* out = outputs.audio.samples[c];
        double cur = m_current[c];
        const double target = m_target[c];
        const double time = target > cur ? rise : fall;
        switch(time >= 1. || smoothing == OneEuro ? smoothing : None)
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
          {
            // 99% of the way in the time
            const double k = 1. - std::exp(-4.6 / time);
            for(int i = frame; i < until; i++)
            {
              cur += (target - cur) * k;
              out[i] = cur * scale + offset;
            }
            break;
          }
          case Smooth:
          {
            // Two poles in a row get 99% of the way in 6.64 time constants
            const double k = 1. - std::exp(-6.64 / time);
            double mid = m_mid[c];
            for(int i = frame; i < until; i++)
            {
              mid += (target - mid) * k;
              cur += (mid - cur) * k;
              out[i] = cur * scale + offset;
            }
            m_mid[c] = mid;
            break;
          }
          case Slew:
          {
            const double up = rise >= 1. ? 1. / rise : 1e30;
            const double down = fall >= 1. ? 1. / fall : 1e30;
            for(int i = frame; i < until; i++)
            {
              const double d = target - cur;
              cur += d > 0. ? std::min(d, up) : std::max(d, -down);
              out[i] = cur * scale + offset;
            }
            break;
          }
          case OneEuro:
          {
            const double hz = std::max(0.001, double(inputs.cutoff.value))
                              + std::max(0., double(inputs.beta.value))
                                    * std::abs(m_speed[c]);
            const double k = 1. - std::exp(-2. * std::numbers::pi * hz / m_rate);
            for(int i = frame; i < until; i++)
            {
              cur += (target - cur) * k;
              out[i] = cur * scale + offset;
            }
            break;
          }
        }
        m_current[c] = cur;
        // The second pole follows, so that going to Smooth has no jump
        if(smoothing != Smooth || time < 1.)
          m_mid[c] = cur;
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
          m_target[0] = m_current[0] = m_mid[0] = 0.;
          m_ramp[0] = 0;
          for(int i = end; i < until; i++)
            out[i] = offset;
        }
      }
      frame = until;
    }

    events.clear();
    m_clock += frames;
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

  //! The rise and fall times, in samples
  std::pair<double, double> times() const noexcept
  {
    if(inputs.auto_time.value && m_interval > 0)
      return {double(m_interval), double(m_interval)};
    return {
        std::max(0., double(inputs.rise.value) * 1e-3 * m_rate),
        std::max(0., double(inputs.fall.value) * 1e-3 * m_rate)};
  }

  //! Channels that appear start on the number the last value has for them
  void resize(int channels)
  {
    const std::size_t before = m_target.size();
    m_target.resize(channels, 0.);
    m_current.resize(channels, 0.);
    m_mid.resize(channels, 0.);
    m_step.resize(channels, 0.);
    m_speed.resize(channels, 0.);
    m_ramp.resize(channels, 0);
    for(std::size_t c = before; c < m_target.size() && c < m_raw.size(); c++)
      m_target[c] = m_current[c] = m_mid[c] = m_raw[c];
  }

  //! A value received on a sample of the buffer: an impulse opens the gate,
  //! numbers become the targets
  void take(const ossia::value& v, int frame)
  {
    if(v.target<ossia::impulse>())
    {
      const double samples = double(inputs.trigger.value) * 1e-3 * m_rate;
      m_gate = std::max(1, int(std::lround(samples)));
      return;
    }
    if(numbers(v, m_scratch))
      apply(m_scratch, frame);
  }

  void apply(const std::vector<double>& raw, int frame)
  {
    // How far apart the values come: ten seconds without one starts over
    const int64_t now = m_clock + frame;
    const int64_t interval = m_last >= 0 ? now - m_last : 0;
    if(interval > 0 && interval < int64_t(10. * m_rate))
      m_interval = interval;
    m_last = now;

    m_raw = raw;
    m_gate = 0;
    if(inputs.channels.value <= 0)
      resize(int(m_raw.size()));
    const int n = std::min(m_raw.size(), m_target.size());

    // The speed of each number, low-passed at 1 Hz as the 1 euro filter does
    const double dt = (m_interval > 0 ? double(m_interval) : m_rate / 60.) / m_rate;
    const double k = 1. / (1. + 1. / (2. * std::numbers::pi * dt));
    for(int c = 0; c < n; c++)
    {
      const double speed = (m_raw[c] - m_target[c]) / dt;
      m_speed[c] += (speed - m_speed[c]) * k;
      m_target[c] = m_raw[c];
    }
  }

  //! Where each channel goes from where it is
  void retarget(Smoothing smoothing)
  {
    if(smoothing != Linear)
      return;
    const auto [rise, fall] = times();
    for(std::size_t c = 0; c < m_target.size(); c++)
    {
      const double time = m_target[c] > m_current[c] ? rise : fall;
      const int ramp = time >= 1. ? int(std::lround(time)) : 0;
      m_ramp[c] = ramp;
      m_step[c] = ramp > 0 ? (m_target[c] - m_current[c]) / ramp : 0.;
    }
  }

  void settle()
  {
    m_current = m_target;
    m_mid = m_target;
    std::fill(m_ramp.begin(), m_ramp.end(), 0);
  }

  double m_rate{44100.};
  //! The numbers of the last value, before scale and offset
  std::vector<double> m_raw, m_scratch;
  //! For each channel: where it goes, where it is, the first of the two
  //! poles of Smooth, the step of a ramp, the speed for OneEuro
  std::vector<double> m_target, m_current, m_mid, m_step, m_speed;
  //! Samples left in the ramp of each channel
  std::vector<int> m_ramp;
  //! Samples left in the gate of an impulse
  int m_gate{};
  //! Samples run, the sample of the last value, and those between the last two
  int64_t m_clock{}, m_last{-1}, m_interval{};
};

}
