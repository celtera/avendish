#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "Rhythm.hpp"
#include "RhythmView.hpp"

#include <numbers>

namespace ao::rhythm
{
inline double wrap(double position, int length) noexcept
{
  return position - std::floor(position / length) * length;
}

// A slice points into the recording, not a copy. A second bank lets a complete
// slice play in either direction while the next one is being recorded.
struct Slice
{
  int start{}, size{};
};

// The outgoing head reflects back into the completed slice during the
// overlap. Both heads stay inside the recording, even on the first loop;
// neither the loop clock nor the live path has to wait for future samples.
struct LoopFade
{
  Slice tail{};
  int duration{}, age{};
  double previous{}, velocity{};
  void begin(Playback& playback, Slice loop, double last, double speed) noexcept
  {
    tail = loop;
    age = 0;
    duration
        = std::min(playback.fade, int(.5 * loop.size / std::max(1., std::abs(speed))));
    previous = last;
    velocity = speed;
    if(!duration)
      playback.jump();
  }
  double blend(auto& tape, double sample) const noexcept
  {
    if(age >= duration)
      return sample;
    const double position
        = std::clamp(previous - age * velocity, 0., double(tail.size - 1));
    return std::lerp(
        tape.sample({tail, position, velocity, 1., tape.saved}), sample,
        double(age) / duration);
  }
  void advance() noexcept
  {
    if(age < duration)
      ++age;
  }
};

struct Motor
{
  double phase{}, lag{};
  bool braking{true}, stopped{};
  void advance(double speed, double down, double up, int capacity) noexcept
  {
    lag = std::min(lag + 1. - speed, double(capacity));
    phase = std::clamp(phase + (braking ? down : -up), 0., 1.);
    if(phase <= 0. || (phase >= 1. && speed <= 0.))
      lag = 0.;
  }
  void report(auto& outputs, int i, double speed) noexcept
  {
    outputs.speed.value = speed;
    if(!stopped && phase >= 1.)
      outputs.finished(i);
    stopped = phase >= 1.;
  }
};

// Streaming converters cannot seek inside a short, possibly reversed loop.
// A Blackman-windowed sinc covers twelve zero crossings on each side. The
// cutoff scales with playback speed. Only recorded frames are addressed.
struct Sinc
{
  static constexpr int radius = 12, resolution = 256;
  std::array<double, radius * resolution + 2> coefficients{};
  Sinc() noexcept
  {
    coefficients[0] = 1.;
    for(int i = 1; i < radius * resolution; ++i)
    {
      const double x = std::numbers::pi * i / resolution;
      coefficients[i]
          = std::sin(x) / x
            * (.42 + .5 * std::cos(x / radius) + .08 * std::cos(2. * x / radius));
    }
  }
  static const Sinc& table() noexcept
  {
    static const Sinc instance;
    return instance;
  }
  double sample(double position, double speed, auto at) const noexcept
  {
    const double scale = std::clamp(std::abs(speed), 1., 8.) / .94;
    const double step = resolution / scale;
    double sum = 0., norm = 0.;
    const int first = int(std::ceil(position - radius * scale));
    const int last = int(std::floor(position + radius * scale));
    for(int i = first; i <= last; ++i)
    {
      const double x = std::abs(i - position) * step;
      const int j = int(x);
      const double weight = std::lerp(coefficients[j], coefficients[j + 1], x - j);
      sum += weight * at(i);
      norm += weight;
    }
    return sum / norm;
  }
};

// Audio-thread-only summaries. Each recording head dirties one 16-frame block.
// Closing it replaces the previous extrema (including on overdub and wrap),
// then reduces at most two groups of 16. The UI only receives the final bins.
struct TapePeaks
{
  struct Peak
  {
    float low{1.f}, high{-1.f};
    void add(Peak p) noexcept
    {
      low = std::min(low, p.low);
      high = std::max(high, p.high);
    }
    void sample(double v) noexcept
    {
      const float s = bounded(v, -1., 1.);
      add({s, s});
    }
  };
  std::array<std::vector<Peak>, 3> levels;
  int recording{-1}, copying{-1};

  void prepare(std::size_t count)
  {
    recording = copying = -1;
    for(auto& level : levels)
    {
      count = (count + 15) / 16;
      level.assign(count, {});
    }
  }

  void flush(const History& history, int& dirty) noexcept
  {
    if(dirty < 0)
      return;
    int block = std::exchange(dirty, -1);
    Peak p;
    const int end = std::min(16 * (block + 1), int(history.data.size()));
    for(int i = block * 16; i < end; ++i)
      p.sample(history.data[i]);
    levels[0][block] = p;
    for(int l = 1; l < int(levels.size()); ++l)
    {
      block /= 16;
      const auto& children = levels[l - 1];
      const int last = std::min(16 * (block + 1), int(children.size()));
      Peak parent;
      for(int i = block * 16; i < last; ++i)
        parent.add(children[i]);
      levels[l][block] = parent;
    }
  }

  void write(History& history, int frame, double value, int& dirty) noexcept
  {
    if(dirty != frame / 16)
    {
      flush(history, dirty);
      dirty = frame / 16;
    }
    history[frame] = value;
  }

  void range(const History& history, int first, int end, Peak& result) const noexcept
  {
    // Reduce only complete buckets. Partial buckets at either edge must
    // never expose samples from a neighbouring slice or an earlier take.
    for(int l = 0; first < end; ++l)
    {
      const auto take = [&](int i) {
        if(l == 0)
          result.sample(history.data[i]);
        else
          result.add(levels[l - 1][i]);
      };
      if(l == int(levels.size()))
      {
        while(first < end)
          take(first++);
        break;
      }
      while(first < end && first % 16)
        take(first++);
      while(first < end && end % 16)
        take(--end);
      first /= 16;
      end /= 16;
    }
  }
};

struct LiveTape
{
  struct Head
  {
    Slice slice{};
    double position{}, speed{}, gain{1.};
    int saved{};
    bool liveDelay{}, add{};
  };
  Head head, previousHead, outgoing;
  const Sinc* filter{};
  History history;
  TapePeaks peaks;
  void cache(int offset, double value) noexcept
  {
    peaks.write(history, ring + offset, value, peaks.copying);
  }
  void record(int pos, double value) noexcept
  {
    peaks.write(history, pos, value, peaks.recording);
  }
  Playback playback;
  int write{}, available{}, ring{};
  bool held{}, paused{};
  int banks{};
  // One independent recording and one playback bank for indefinitely
  // repeating slices. The previous window can be as long as the history:
  // save one frame before every write, oldest first, including during bypass.
  int saved{};
  void preserve(Slice slice) noexcept
  {
    if(saved < slice.size)
    {
      cache(saved, history[(slice.start + saved) % ring]);
      ++saved;
    }
  }
  int address(Slice slice, int offset) const noexcept
  {
    if(offset < saved)
      return ring + offset;
    const int pos = slice.start + offset;
    return pos >= ring ? pos - ring : pos;
  }
  Clock clock;
  int duration(double seconds) noexcept
  {
    return clock.next(frames(seconds, history.rate), history.capacity);
  }
  void release() noexcept
  {
    held = paused = false;
    available = -1;
  }

  void prepare(halp::setup setup, int banks = 2, int historySeconds = 8)
  {
    filter = &Sinc::table();
    this->banks = banks;
    history.prepare(setup, banks, historySeconds);
    peaks.prepare(history.data.size());
    preview_in = 0;
    ring = 0;
    playback.prepare(setup.rate);
  }

  int length(double seconds) const noexcept { return history.length(seconds); }

  // Index zero is the frame currently arriving, one is the preceding frame.
  int behind(int distance) const noexcept
  {
    const int frame = write - distance;
    return frame < 0 ? frame + ring : frame;
  }

  Slice previous(int size, int number = 1) const noexcept
  {
    return {behind(size * number), size};
  }

  // Select a complete preceding window. With no preroll, monitor live input
  // until that window exists, instead of reading into unrecorded storage.
  bool capture(Slice& slice, double seconds, const Audio& in, int i, auto emit) noexcept
  {
    const int size = length(seconds);
    if(available < size)
    {
      emit(in[i]);
      return false;
    }
    slice = previous(size);
    return true;
  }

  double sample(const Head& h) noexcept
  {
    auto fetch = [&](int index) {
      if(h.liveDelay)
        return history[behind(std::clamp(index, 0, std::max(0, available)))];
      if(index < 0 || index >= h.slice.size)
      {
        index %= h.slice.size;
        if(index < 0)
          index += h.slice.size;
      }
      if(h.slice.start == ring || index < h.saved)
        return history[ring + index];
      int frame = h.slice.start + index;
      return history[frame >= ring ? frame - ring : frame];
    };
    if(!h.liveDelay && h.slice.size == 1)
      return fetch(0);
    if(std::abs(h.speed) > 1.00001)
      return filter->sample(h.position, h.speed, fetch);
    const int index = int(h.position);
    if(h.position == index)
      return fetch(index);
    return std::lerp(fetch(index), fetch(index + 1), h.position - index);
  }

  double read(
      Slice slice, double offset, double speed = 1., double gain = 1.,
      bool add = false) noexcept
  {
    const Head next{slice, offset, speed, gain, saved, false, add};
    head = next;
    return sample(next);
  }

  double delay(double distance, double speed = 1.) noexcept
  {
    distance = bounded(distance, 0., double(std::max(0, available)));
    const Head next{{}, distance, speed, 1., 0, true};
    head = next;
    return sample(next);
  }

  // Continue the old trajectory, including through bypass. Reflect at an
  // exhausted edge: wrapping there would add another discontinuity to the fade.
  double tail(double dry) noexcept
  {
    if(playback.cut)
      outgoing = previousHead;
    auto& h = outgoing;
    if(h.liveDelay)
    {
      h.position
          = std::clamp(h.position + 1. - h.speed, 0., double(std::max(0, available)));
    }
    else if(!h.slice.size)
      return dry;
    else
    {
      const double next = h.position + h.speed;
      if(next < 0. || next > h.slice.size - 1.)
        h.speed = -h.speed;
      h.position = std::clamp(h.position + h.speed, 0., h.slice.size - 1.);
    }
    return sample(h) * h.gain + (h.add ? dry : 0.);
  }

  void envelope(Slice s, Preview& p) noexcept
  {
    peaks.flush(history, peaks.recording);
    peaks.flush(history, peaks.copying);
    p.recorded = true;
    constexpr int bins = Preview::bins;
    for(int j = 0; j < bins; ++j)
    {
      int offset = int(int64_t(j) * s.size / bins);
      const int end = std::max(offset + 1, int(int64_t(j + 1) * s.size / bins));
      TapePeaks::Peak result;
      // A slice may straddle both the rolling ring and the growing copy.
      if(s.start == ring || offset < saved)
      {
        const int to = s.start == ring ? end : std::min(end, saved);
        peaks.range(history, ring + offset, ring + to, result);
        offset = to;
      }
      if(offset < end)
      {
        const int start = address(s, offset);
        const int stop = start + end - offset;
        peaks.range(history, start, std::min(stop, ring), result);
        if(stop > ring)
          peaks.range(history, 0, stop - ring, result);
      }
      p.minimum[j] = result.low;
      p.waveform[j] = result.high;
    }
  }

  int preview_in{};
  void preview(auto& fx, int frames) noexcept
  {
    if(!fx.send_message || (preview_in -= frames) > 0)
      return;
    preview_in = std::max(1, int(history.rate / 30));
    Preview p;
    if constexpr(requires { fx.duration_choices(); })
      p.durationChoices = fx.duration_choices();
    p.active = playback.active;
    p.bypassed = !p.active;
    p.pending = playback.pending;
    if constexpr(requires { fx.outputs.frozen; })
      p.held = fx.outputs.frozen.value;
    if constexpr(requires { fx.outputs.position; })
      p.cursor = bounded(fx.outputs.position.value, 0., 1.);
    else if constexpr(requires { fx.motor; })
      p.cursor = bounded(fx.outputs.speed.value, 0., 1.);
    else
      p.cursor = bounded(fx.outputs.phase.value, 0., 1.);
    if constexpr(requires { fx.outputs.phase; })
      p.phase = bounded(fx.outputs.phase.value, 0., 1.);
    if constexpr(requires { fx.outputs.index; })
      p.index = fx.outputs.index.value;
    if constexpr(requires { fx.queued; })
    {
      p.pending |= fx.queued != 0;
      p.available = fx.outputs.available.value;
      if(fx.number > p.available)
        p.state = Preview::Waiting;
    }
    if constexpr(requires { fx.done; })
    {
      if(fx.done)
        p.state = Preview::Finished;
      else if constexpr(requires { fx.index; })
        p.state = fx.index ? Preview::Repeating : Preview::Recording;
    }
    if constexpr(requires { fx.slice; } || requires { fx.source; })
    {
      auto s = [&] {
        if constexpr(requires { fx.source; })
          return fx.source;
        else
          return fx.slice;
      }();
      if constexpr(requires { fx.inputs.mapping; })
      {
        if(fx.inputs.mapping.value == fx.inputs.mapping.Delay && !paused)
        {
          s = previous(std::clamp(available, 0, length(fx.window())));
          p.cursor = 1.f - p.cursor;
        }
      }
      if constexpr(requires { fx.grabbed; })
      {
        if(!s.size && !fx.grabbed && !fx.touching)
        {
          s = previous(std::clamp(available, 0, length(fx.inputs.time)));
          p.state = Preview::Ready;
        }
        else if(s.size)
          p.state = Preview::Scrubbing;
      }
      if constexpr(requires { fx.inputs.hold; })
        if(!playback.frozen)
          p.state = Preview::Live;
      if(!s.size && p.state == Preview::None)
      {
        if constexpr(requires {
                       fx.inputs.capture;
                       fx.frame;
                       fx.done;
                     })
          p.state = Preview::Recording;
        else if constexpr(requires { fx.inputs.hold; })
          p.state = Preview::Recording;
        else if constexpr(!requires { fx.inputs.shuffle; } && !requires {
                            fx.inputs.chance;
                          })
          p.state = Preview::Waiting;
      }
      if constexpr(requires { fx.queued; })
      {
        if(!fx.copying && fx.selected)
          s = {ring, fx.length};
      }
      if(s.size && (p.active || p.held) && available >= 0)
        envelope(s, p);
    }
    fx.send_message(p);
  }

  template <typename Effect, typename Process, typename Select = std::nullptr_t>
  void render(
      Effect& fx, const halp::tick_musical& tick, Process process,
      Select select = {}) noexcept
  {
    auto& p = fx.inputs;
    constexpr bool separate = requires { Effect::independent_loop; };
    if(!ring)
    {
      head = previousHead = outgoing = {};
      write = 0;
      available = -1;
      ring = history.capacity + (banks > 1 ? int(8 * history.rate) : 0);
      saved = 0;
      if constexpr(separate)
        ring = history.capacity;
      if(banks == 1 || separate)
        --history.capacity;
      fx.outputs.capacity.value = history.capacity / history.rate;
      held = paused = false;
      clock = {};
      fx.reset();
    }
    if(!history.capacity)
      return;

    playback.render(p, fx.outputs, tick, [&] {
      if(playback.discontinuity || (held && !playback.frozen))
        release();
      clock = {};
      fx.reset();
      if constexpr(separate)
        if(!fx.slice.size)
          saved = 0;
    }, process, [&](int i, bool active) {
      previousHead = head;
      head = {};
      // Resolve pad and slice events before deciding whether the requested
      // history is complete, including on the Freeze edge itself.
      if constexpr(!std::is_same_v<Select, std::nullptr_t>)
        select(i, active);
      if constexpr(requires { fx.clearing; })
      {
        if(fx.clearing)
        {
          release();
          playback.remaining = 0;
          playback.cut = false;
          fx.outputs.frozen.value = false;
          return;
        }
      }
      if constexpr(separate)
        preserve(fx.slice);
      if constexpr(requires { fx.inputs.hold; })
      {
        if(held && !playback.frozen)
        {
          release();
          fx.reset();
          playback.jump();
        }
      }
      if(held && !active && !playback.frozen)
      {
        // Audio on either side of a frozen interval is not contiguous.
        held = false;
        available = -1;
      }
      bool pause = !separate && playback.frozen && available >= 0;
      if constexpr(requires { fx.inputs.hold; })
        pause = false;
      if constexpr(requires { fx.freeze_ready(); })
        pause = pause && (paused || fx.freeze_ready());
      if constexpr(requires { fx.lock_bank(); })
        pause = fx.lock_bank() || (pause && !fx.inputs.fixed.value);
      // write denotes the slot AFTER the preceding slice. Advance once on
      // the freeze edge so that previous() includes the last recorded sample.
      if(!held && !(pause && paused))
      {
        if(++write == ring)
          write = 0;
        if(available < history.capacity)
          ++available;
        record(write, p.audio[i]);
      }
      paused = pause;
      if constexpr(requires { fx.outputs.frozen; })
      {
        bool ready = held || paused;
        if constexpr(separate)
          ready = fx.freeze_ready();
        fx.outputs.frozen.value = playback.frozen && ready;
        if constexpr(requires { fx.lock_bank(); })
          fx.outputs.frozen.value |= fx.lock_bank();
      }
    }, [&](double dry) { return tail(dry); });
    if constexpr(requires { fx.send_message; })
      preview(fx, tick.frames);
  }
};
}
