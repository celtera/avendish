#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <cmath>
#include <halp/audio.hpp>
#include <halp/callback.hpp>
#include <halp/controls.hpp>
#include <halp/grid.hpp>
#include <halp/meta.hpp>
#include <halp/safe_math.hpp>
#include <halp/sample_accurate_controls.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <type_traits>
#include <utility>
#include <vector>

namespace ao::rhythm
{
using Audio = halp::audio_channel<"Audio", double>;
using Output = halp::audio_channel<"Output", double>;
struct ChannelSetup : halp::setup
{
  int subinstance{};
};
struct Active : halp::accurate<halp::toggle<"Active", halp::default_on_toggle>>
{
  halp_meta(description, "On: start the effect. Off: bypass it and hear the live input.")
};
using Mix = halp::hslider_f32<"Dry/Wet", halp::range{0., 1., 1.}>;
template <halp::static_string Name>
struct Hit : halp::accurate<halp::impulse_button<Name>>
{
  bool ui_impulse{};
};
struct Trigger : Hit<"Trigger">
{
  halp_meta(
      description,
      "Restart the effect while Active is on. Trigger Grid sets when the restart "
      "happens.")
};
template <int Denominator>
struct TriggerGrid
    : halp::grid_chooser<
          "Trigger Grid",
          halp::grid_setup{.init = halp::grid_value::note(1. / Denominator)}>
{
  halp_meta(
      description,
      "Wait until the next grid line to restart. None launches immediately. This does "
      "not change the repeat period.")
};
struct Scope
{
  halp_meta(name, "Quantize")
  halp_meta(
      description,
      "GUI only snaps button and pad presses. All input also snaps external impulses. "
      "Active and Freeze are always immediate.")
  enum enum_type
  {
    GUI,
    All
  } value = GUI;
  enum widget
  {
    enumeration,
    list,
    combobox
  };
  struct range
  {
    std::string_view values[2]{"GUI only", "All input"};
    enum_type init = GUI;
  };
};
using Fade = halp::time_chooser<"Fade", halp::range{0., .05, .0025}>;
struct Freeze : halp::accurate<halp::toggle<"Freeze">>
{
  halp_meta(
      description,
      "Keep the recorded audio instead of replacing it with new input. Playback "
      "continues.")
};
struct Capture
{
  halp__enum("Capture", Attack, Attack, Previous)
  halp_meta(
      description,
      "Attack records from the trigger. Previous uses the audio just before it, if "
      "available.")
};
struct Repeats : halp::spinbox_i32<"Repeats", halp::range{0., 128., 0.}>
{
  halp_meta(description, "Number of repeats. Zero is unlimited.")
};
using Curve = halp::hslider_f32<"Curve", halp::range{.25, 4., 1.}>;
inline bool switched(const auto& port, int i, bool old) noexcept
{
  if(port.values.empty())
    return port.value;
  if(auto it = port.values.find(i); it != port.values.end())
    return it->second;
  return old;
}

template <halp::static_string Name, int N>
struct Pattern
{
  static consteval auto name() { return std::string_view{Name.value}; }
  enum widget
  {
    multi_slider
  };
  struct range
  {
    float min = 0.f, max = 1.f, init = 0.f;
  };
  std::array<float, N> value{};
};

inline double bounded(double x, double lo, double hi, double fallback = 0.) noexcept
{
  return halp::safe_isfinite(x) ? std::clamp(x, lo, hi) : fallback;
}
struct Scale
{
  halp__enum("Scale", Free, Free, Chromatic, Major, Minor, Pentatonic, WholeTone)
  halp_meta(
      description,
      "Quantize transposition relative to the captured pitch. Free preserves fractional "
      "semitones.")
  double snap(double semitones) const noexcept
  {
    if(!halp::safe_isfinite(semitones))
      return 0.;
    if(value == Free)
      return semitones;
    const int n = int(std::round(std::clamp(semitones, -36., 36.)));
    constexpr int masks[]{0, 0xfff, 0xab5, 0x5ad, 0x295, 0x555};
    const int mask = masks[std::clamp(int(value), 1, 5)];
    auto in = [=](int pitch) { return mask & (1 << ((pitch + 48) % 12)); };
    if(in(n))
      return n;
    return in(n - 1) ? n - 1 : n + 1;
  }
};
inline double pitch_ratio(double semitones) noexcept
{
  return std::exp2(bounded(semitones, -36., 36.) / 12.);
}
inline double frames(double seconds, double rate) noexcept
{
  const double n = bounded(seconds * rate, 1., 8. * rate, 1.);
  const double nearest = std::round(n);
  return float(nearest / rate) == float(seconds) ? nearest : n;
}

// Distribute fractional frames across consecutive slices instead of shifting
// each downbeat by the same rounding error.
struct Clock
{
  double fraction{};
  int next(double duration, int capacity) noexcept
  {
    const double n = std::min(duration, double(capacity)) + fraction;
    int size = std::clamp(int(std::round(n)), 1, capacity);
    fraction = n - size;
    return size;
  }
};

inline int gridFrame(
    const halp::grid_value& grid, halp::tick_musical t, double rate, int i) noexcept
{
  if(grid.unit != halp::grid_unit::free
     && !(t.end_position_in_quarters > t.start_position_in_quarters))
    return i;
  const int count = t.frames;
  t.frames -= i;
  t.position_in_frames += i;
  t.start_position_in_quarters = std::lerp(
      t.start_position_in_quarters, t.end_position_in_quarters, double(i) / count);
  return i + halp::next_grid_point(grid, t, rate).value_or(count - i);
}

struct Playback
{
  bool discontinuity{}, active{true}, pending{}, frozen{}, triggered{}, cut{}, playing{};
  int fade{}, duration{}, limit{}, remaining{};
  double end{}, rate{};
  // Reflect the actual wet signal at a cut, not a reconstruction from a
  // single read head. It includes envelopes, grain blends, velocity, and
  // any unfinished crossfade. The two cursors move in opposite directions,
  // so two maximum fades suffice even when cuts interrupt one another.
  std::vector<double> tailBuffer;
  int write{}, read{}, history{};
  bool fromLive{}, started{}, interrupted{};

  void prepare(double sr)
  {
    auto storage = std::move(tailBuffer);
    *this = {};
    rate = sr;
    storage.resize(2 * std::max(1, int(std::round(sr * .05))));
    tailBuffer = std::move(storage);
  }
  void jump() noexcept { cut = true; }
  // Leave the second half of a short slice at full level. Otherwise the
  // next launch can interrupt the fade before the loop has ever been heard.
  void limit_fade(int frames) noexcept
  {
    if(cut)
      limit = std::min(limit, frames / 2);
  }

  template <
      typename Inputs, typename Outputs, typename Reset, typename Process,
      typename Observe = std::nullptr_t, typename Tail = std::nullptr_t>
  void render(
      const Inputs& in, Outputs& outputs, const halp::tick_musical& tick, Reset reset,
      Process process, Observe observe = {}, Tail tail = {}) noexcept
  {
    auto& out = outputs.audio;
    const int count = tick.frames;
    if(count <= 0 || !in.audio.channel || !out.channel)
      return;
    const double start = tick.start_position_in_quarters;
    const double stop = tick.end_position_in_quarters;
    bool seek = playing && stop > start && std::abs(start - end) > 1e-6;
    end = stop;
    playing = stop > start;
    if(seek || !started)
    {
      remaining = 0;
      pending = cut = fromLive = started = false;
      if constexpr(requires { in.hold; })
        frozen = true;
      else
        frozen = false;
      write = history = 0;
    }
    fade = int(std::round(rate * bounded(in.fade.value, 0., .05)));
    const double mix = bounded(in.mix.value, 0., 1.);
    const auto& events = in.active.values;
    auto event = events.begin();
    const auto& triggers = in.trigger.values;
    auto trigger = triggers.begin();
    const auto& grid = in.quantize.value;
    int due = count;
    auto schedule = [&](int i) { due = gridFrame(grid, tick, rate, i); };
    if(pending)
      schedule(0);
    // Only the primary musical period resets the cycle, never envelope times.
    int bar = -1;
    if(stop > start && tick.bar_at_end > tick.bar_at_start)
    {
      auto sync = [&](const auto& period) {
        if(period.sync && period.bar_sync)
          bar = halp::musical_to_frame(tick.bar_at_end, start, stop, count);
      };
      if constexpr(requires { in.time.sync; })
        sync(in.time);
      else if constexpr(requires { in.initial.sync; })
        sync(in.initial);
      else if constexpr(requires { in.grid.sync; })
        sync(in.grid);
      else if constexpr(requires { in.beat.sync; })
        sync(in.beat);
      else if constexpr(requires { in.cycle.sync; })
        sync(in.cycle);
      else if constexpr(requires { in.minimum.sync; })
        sync(in.minimum);
      else if constexpr(requires { in.period.sync; })
        sync(in.period);
      else if constexpr(requires { in.range.sync; })
        sync(in.range);
    }
    for(int i = 0; i < count; ++i)
    {

      limit = fade;
      discontinuity = seek && i == 0;
      bool jumped = discontinuity || i == bar;
      bool on = events.empty() ? in.active.value : active;
      if(event != events.end() && event->first == i)
        on = (event++)->second;
      if(on != active)
      {
        cut = true;
        active = on;
        fromLive = on;
        if(!on)
          pending = false;
        else
          jumped = true;
      }
      if constexpr(requires { in.freeze; })
      {
        frozen = switched(in.freeze, i, frozen);
      }
      else if constexpr(requires { in.hold; })
        frozen = switched(in.hold, i, frozen);
      const bool manual = !i && in.trigger.ui_impulse;
      const bool timed = trigger != triggers.end() && trigger->first == i;
      if(timed)
        ++trigger;
      triggered = active && timed && in.scope.value == Scope::GUI;
      if(manual || (timed && in.scope.value == Scope::All))
      {
        if(active && !pending)
        {
          pending = true;
          schedule(i);
        }
      }
      if(pending && i == due)
      {
        triggered = true;
        pending = false;
      }
      // A gesture can consume the scheduled impulse after its own controls
      // for this frame, without discarding a held slice or fading idle audio.
      if constexpr(!requires { in.trigger.custom_launch; })
        jumped |= triggered;
      if(jumped)
      {
        reset();
        cut = true;
      }
      if constexpr(!std::is_same_v<Observe, std::nullptr_t>)
        observe(i, active);
      auto emit = [&](double wet) {
        const double dry = in.audio[i];
        if(cut && started)
        {
          interrupted = remaining != 0;
          if(interrupted)
            fromLive = false;
          remaining = duration = std::min(limit, history);
          read = write;
        }
        if(remaining)
        {
          if(!read)
            read = int(tailBuffer.size());
          double previous = tailBuffer[--read];
          if(fromLive)
            previous = dry;
          else if constexpr(!std::is_same_v<Tail, std::nullptr_t>)
          {
            if(!interrupted)
              previous = tail(previous);
          }
          wet = std::lerp(wet, previous, double(remaining) / duration);
        }
        tailBuffer[write] = wet;
        if(++write == int(tailBuffer.size()))
          write = 0;
        history = std::min(history + 1, int(tailBuffer.size()) / 2);
        out[i] = std::lerp(dry, wet, mix);
      };
      if(active)
        process(i, emit);
      else
        emit(in.audio[i]);
      if(remaining)
        --remaining;
      if(!remaining)
        fromLive = false;
      started = true;
      cut = false;
    }
  }
};

struct History
{
  std::vector<double> data;
  double rate{};
  int capacity{};
  void prepare(halp::setup setup, int banks, int historySeconds = 8)
  {
    rate = setup.rate;
    capacity = int(historySeconds * rate);
    // Extra history is only needed before the read head. The look-back guard
    // and the independent loop copy each hold at most one eight-second slice.
    data.resize(capacity + std::size_t(8 * rate) * (banks - 1));
  }
  int length(double seconds) const noexcept
  {
    return std::min(capacity, int(std::round(frames(seconds, rate))));
  }
  double& operator[](int frame) noexcept { return data[frame]; }
};
}
