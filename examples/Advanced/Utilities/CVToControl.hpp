#pragma once

#include <halp/audio.hpp>
#include <halp/controls.hpp>
#include <halp/meta.hpp>
#include <halp/sample_accurate_controls.hpp>
#include <ossia/network/value/value.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace ao
{
/**
 * Turns audio-rate signals into control values.
 *
 * Each channel is measured over a window (its last sample, mean, RMS, peak,
 * minimum or maximum) and the measures go out as one value: a float for one
 * channel, a vec2, vec3 or vec4 for two to four, a list beyond. A window is a
 * buffer, or a fixed interval, in which case the value is stamped with the
 * sample that ends the window.
 *
 * Far fewer values go out than samples come in, so what happens faster than
 * the interval has to be dealt with before a value is taken:
 * - Smoothing low-passes the signal first, so that a value stands for what is
 *   around it and not for the one sample it falls on.
 * - Envelope follows the level: it rises with the attack time, stays for the
 *   hold time, and falls with the release time, so that a short peak between
 *   two values is still seen by the next one.
 */
struct CVToControl
{
public:
  halp_meta(name, "CV to control")
  halp_meta(c_name, "cv_to_control")
  halp_meta(author, "Jean-Michaël Celerier")
  halp_meta(
      description,
      "Convert audio signals to control values: one number for each channel, "
      "measured over a buffer or a fixed interval")
  halp_meta(category, "Audio/Utilities")
  halp_meta(uuid, "6a0c1c9e-0b7d-4a51-9d6f-3e5d2f0a8c41")

  static constexpr int max_channels = 1024;

  enum Mode
  {
    Last,
    Mean,
    RMS,
    Peak,
    Min,
    Max,
    Envelope
  };

  struct
  {
    halp::dynamic_audio_bus<"Input", double> audio;
    struct : halp::enum_t<Mode, "Mode">
    {
      halp_meta(
          description,
          "What is kept of each window: its last sample, mean, RMS, highest "
          "absolute value, minimum or maximum; Envelope follows the level "
          "with the attack, hold and release times")
    } mode;
    struct : halp::knob_f32<"Interval", halp::range{0., 1000., 0.}>
    {
      halp_meta(
          description,
          "Milliseconds between two values; 0 sends one for each buffer")
    } interval;
    struct : halp::knob_f32<"Smoothing", halp::range{0., 1000., 0.}>
    {
      halp_meta(
          description,
          "Milliseconds of low-pass applied to the signal before it is "
          "measured; 0 for none")
    } smoothing;
    struct : halp::knob_f32<"Attack", halp::range{0., 1000., 5.}>
    {
      halp_meta(description, "Envelope: milliseconds to rise to a higher level")
    } attack;
    struct : halp::knob_f32<"Hold", halp::range{0., 1000., 0.}>
    {
      halp_meta(
          description, "Envelope: milliseconds a level is kept before it falls")
    } hold;
    struct : halp::knob_f32<"Release", halp::range{0., 5000., 100.}>
    {
      halp_meta(description, "Envelope: milliseconds to fall to a lower level")
    } release;
    struct : halp::toggle<"Decibels">
    {
      halp_meta(
          description,
          "Send the level of the measure in dB, 0 dB for 1, no lower than "
          "-120 dB")
    } decibels;
    struct : halp::spinbox_f32<"Scale", halp::range{-1000., 1000., 1.}>
    {
      halp_meta(description, "The value is the measure times Scale, plus Offset")
    } scale;
    halp::spinbox_f32<"Offset", halp::range{-1000., 1000., 0.}> offset;
    struct : halp::spinbox_i32<"Channels", halp::range{0, max_channels, 0}>
    {
      halp_meta(description, "Count of channels read; 0 reads all of them")
    } channels;
    struct : halp::toggle<"Only changes">
    {
      halp_meta(description, "Send a value only when it differs from the last one sent")
    } changes;
    struct : halp::knob_f32<"Threshold", halp::range{0., 1., 0.}>
    {
      halp_meta(
          description, "With Only changes: how far a number has to move to be sent")
    } threshold;
    struct : halp::toggle<"Relative threshold">
    {
      halp_meta(
          description,
          "The threshold is a fraction of the last value sent: 0.1 sends a "
          "change of more than 10%")
    } relative;
  } inputs;

  struct
  {
    halp::accurate<halp::val_port<"Output", ossia::value>> value;
  } outputs;

  using setup = halp::setup;
  void prepare(halp::setup s)
  {
    m_rate = s.rate > 0. ? s.rate : 44100.;
    m_acc.reserve(max_channels);
    m_state.reserve(max_channels);
    m_out.reserve(max_channels);
    m_sent.reserve(max_channels);
    reset(0);
  }

  void operator()(int frames)
  {
    int channels = std::min(inputs.audio.channels, max_channels);
    if(inputs.channels.value > 0)
      channels = std::min(channels, int(inputs.channels.value));
    if(channels <= 0 || frames <= 0)
      return;
    if(int(m_acc.size()) != channels)
      reset(channels);

    const double interval = double(inputs.interval.value) * 1e-3 * m_rate;
    const int window = interval >= 1. ? int(std::lround(interval)) : 0;

    // 99% of the way in each of the times
    const auto pole = [&](double ms) {
      const double samples = ms * 1e-3 * m_rate;
      return samples >= 1. ? 1. - std::exp(-4.6 / samples) : 1.;
    };
    const double smooth = pole(inputs.smoothing.value);
    const bool envelope = inputs.mode.value == Envelope;
    const double attack = pole(inputs.attack.value), release = pole(inputs.release.value);
    const int hold
        = std::max(0, int(std::lround(double(inputs.hold.value) * 1e-3 * m_rate)));

    int frame = 0;
    while(frame < frames)
    {
      // Up to the end of the window, or of the buffer
      const int until = window > 0 ? std::min(frames, frame + window - m_count) : frames;
      for(int c = 0; c < channels; c++)
      {
        const double* in = inputs.audio.samples[c];
        auto& a = m_acc[c];
        auto& st = m_state[c];
        double low = st.low;
        if(envelope)
        {
          double env = st.envelope;
          int held = st.held;
          for(int i = frame; i < until; i++)
          {
            low += (in[i] - low) * smooth;
            const double level = std::abs(low);
            if(level >= env)
            {
              env += (level - env) * attack;
              held = hold;
            }
            else if(held > 0)
              held--;
            else
              env += (level - env) * release;
          }
          st.envelope = env;
          st.held = held;
        }
        else
        {
          for(int i = frame; i < until; i++)
          {
            low += (in[i] - low) * smooth;
            const double v = low;
            a.sum += v;
            a.squares += v * v;
            a.peak = std::max(a.peak, std::abs(v));
            a.min = std::min(a.min, v);
            a.max = std::max(a.max, v);
          }
          a.last = low;
        }
        st.low = low;
      }
      m_count += until - frame;
      frame = until;

      if(window == 0 || m_count >= window)
      {
        send(frame - 1);
        for(auto& a : m_acc)
          a = {};
        m_count = 0;
      }
    }
  }

private:
  struct Window
  {
    double sum{}, squares{}, peak{}, last{};
    double min{std::numeric_limits<double>::max()};
    double max{std::numeric_limits<double>::lowest()};
  };

  //! What goes on from one window to the next, for each channel
  struct State
  {
    //! The signal after Smoothing
    double low{};
    double envelope{};
    //! Samples left before the envelope falls
    int held{};
  };

  void reset(int channels)
  {
    m_acc.assign(channels, Window{});
    m_state.assign(channels, State{});
    m_count = 0;
    m_sent.clear();
    m_has_sent = false;
  }

  double measure(const Window& a, const State& st) const noexcept
  {
    switch(inputs.mode.value)
    {
      case Envelope:
        return st.envelope;
      case Mean:
        return a.sum / m_count;
      case RMS:
        return std::sqrt(a.squares / m_count);
      case Peak:
        return a.peak;
      case Min:
        return a.min;
      case Max:
        return a.max;
      case Last:
      default:
        return a.last;
    }
  }

  void send(int timestamp)
  {
    if(m_count <= 0)
      return;
    const double scale = inputs.scale.value, offset = inputs.offset.value;
    m_out.clear();
    const bool decibels = inputs.decibels.value;
    for(std::size_t c = 0; c < m_acc.size(); c++)
    {
      double v = measure(m_acc[c], m_state[c]);
      if(decibels)
        v = 20. * std::log10(std::max(std::abs(v), 1e-6));
      v = v * scale + offset;
      m_out.push_back(std::isfinite(v) ? float(v) : 0.f);
    }

    if(inputs.changes.value && m_has_sent && m_sent.size() == m_out.size())
    {
      const float threshold = std::max(0.f, float(inputs.threshold.value));
      const bool relative = inputs.relative.value;
      bool moved = false;
      for(std::size_t c = 0; c < m_out.size() && !moved; c++)
      {
        const float limit = relative ? threshold * std::abs(m_sent[c]) : threshold;
        moved = std::abs(m_out[c] - m_sent[c]) > limit;
      }
      if(!moved)
        return;
    }
    m_sent = m_out;
    m_has_sent = true;

    auto& out = outputs.value.values[timestamp];
    switch(m_out.size())
    {
      case 1:
        out = m_out[0];
        break;
      case 2:
        out = ossia::vec2f{m_out[0], m_out[1]};
        break;
      case 3:
        out = ossia::vec3f{m_out[0], m_out[1], m_out[2]};
        break;
      case 4:
        out = ossia::vec4f{m_out[0], m_out[1], m_out[2], m_out[3]};
        break;
      default:
      {
        std::vector<ossia::value> list;
        list.reserve(m_out.size());
        for(float f : m_out)
          list.emplace_back(f);
        out = std::move(list);
        break;
      }
    }
  }

  double m_rate{44100.};
  std::vector<Window> m_acc;
  std::vector<State> m_state;
  //! Samples in the current window
  int m_count{};
  std::vector<float> m_out, m_sent;
  bool m_has_sent{};
};

}
