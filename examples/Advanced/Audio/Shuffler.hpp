#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "LiveTape.hpp"
#include "SliceRandom.hpp"

#include <halp/toggle_grid.hpp>

namespace ao
{
struct Shuffler
{
  halp_meta(name, "Shuffler")
  halp_meta(c_name, "avnd_shuffler")
  halp_meta(category, "Audio/Effects/Rhythm")
  halp_meta(author, "ossia score")
  halp_meta(
      description,
      "Shuffle, repeat and reverse slices of recent audio with a repeatable seed")
  halp_meta(uuid, "0047d05d-d8ff-485f-9fcc-7ff34060a94a")

  struct ins
  {
    rhythm::Audio audio{};
    rhythm::Active active;
    halp::time_chooser<"Min Time", halp::range{0.001, 8., 0.125}, halp::bar_sync::pulse>
        minimum;
    halp::time_chooser<"Max Time", halp::range{0.001, 8., 0.125}, halp::bar_sync::pulse>
        maximum;
    halp::time_chooser<"Range", halp::range{0.001, 8., 1.}, halp::bar_sync::pulse> range;
    halp::hslider_f32<"Shuffle", halp::range{0., 1., 0.75}> shuffle;
    halp::hslider_f32<"Repeat", halp::range{0., 1., 0.25}> repeat;
    halp::hslider_f32<"Reverse", halp::range{0., 1., 0.25}> reverse;
    halp::spinbox_i32<"Seed", halp::range{1., 65535., 1.}> seed;
    rhythm::Mix mix;
    rhythm::Trigger trigger;
    rhythm::TriggerGrid<8> quantize;
    rhythm::Fade fade;
    rhythm::Freeze freeze;
    rhythm::Capture capture;
    struct
    {
      halp__enum("Timing", Automatic, Automatic, Free, Musical)
    } timing;
    struct Weights : rhythm::Pattern<"Weights", 8>
    {
      halp_meta(
          description, "Weights of Min Time and successive doublings up to Max Time")
      constexpr Weights() { value.fill(1.f); }
    } weights;
    struct
    {
      halp__enum("Mode", Random, Random, Pattern, Manual, Permutation)
    } mode;
    halp::spinbox_i32<"Slice", halp::range{1., 16., 1.}> slice;
    halp::spinbox_i32<"Steps", halp::range{1., 16., 16.}> steps;
    struct Order : rhythm::Pattern<"Order", 16>
    {
      halp_meta(
          description,
          "Columns are steps, rows are slices, newest at top. Shift-click to reroll a "
          "step. Right-click restores the diagonal.")
      constexpr Order()
      {
        for(int i = 0; i < 16; ++i)
          value[i] = i / 15.f;
      }
    } order;
    struct : halp::toggle_grid<"Protect", 16>
    {
      static constexpr int items_per_line() { return 8; }
      static constexpr std::array<std::string_view, 16> labels()
      {
        return {"1", "2",  "3",  "4",  "5",  "6",  "7",  "8",
                "9", "10", "11", "12", "13", "14", "15", "16"};
      }
    } protect;
    struct : halp::spinbox_i32<"Max Repeats", halp::range{0., 32., 0.}>
    {
      halp_meta(
          description,
          "Maximum consecutive repetitions in Random mode. Zero allows unlimited "
          "repeats.")
    } maxRepeats;
    struct : halp::hslider_f32<"Distance", halp::range{-1., 1., 0.}>
    {
      halp_meta(
          description,
          "Random slice bias. Negative favours newer sounds; positive favours older "
          "material.")
    } distance;
    halp::hslider_f32<"Mutation", halp::range{0., 1., 0.}> mutation;
    halp::hslider_f32<"Pitch Chance", halp::range{0., 1., 0.}> pitch;
    halp::spinbox_i32<"Pitch Range", halp::range{0., 24., 12.}> pitchRange;
    rhythm::Scope scope;
    rhythm::StereoSpread spread;
  } inputs;
  struct
  {
    rhythm::Output audio{};
    halp::val_port<"Position", float> position;
    halp::val_port<"Index", int> index;
    halp::timed_callback<"Repeat"> repeat;
    halp::val_port<"Frozen", bool> frozen;
    halp::val_port<"Capacity", float> capacity;
  } outputs;
  std::function<void(rhythm::Preview)> send_message;
  struct ui
  {
    halp_meta(name, "Main")
    halp_meta(background, halp::colors::background_dark)
    halp_meta(layout, halp::layouts::vbox)
    struct bus
    {
      static void process_message(ui& view, rhythm::Preview p)
      {
        view.display.show(p);
        view.set_weights(p.durationChoices);
      }
    };
    struct : halp::custom_actions_item<rhythm::Display>
    {
      std::function<void(int)> durations;
    } display;
    void stop()
    {
      display.show({});
      on_control_update();
    }
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      rhythm::PlaySection<ins> play;
      struct
      {
        halp_meta(layout, halp::layouts::section)
        halp_meta(background, halp::colors::background_mid)
        halp_meta(name, "Source")
        struct
        {
          halp_meta(layout, halp::layouts::grid)
          halp_meta(columns, 2)
          halp_meta(alignment, halp::alignments::left)
          halp_meta(spacing, 6)
          halp::control<&ins::freeze> freeze;
          halp::control<&ins::capture, rhythm::menu> capture;
          halp::control<&ins::range> range;
          halp::control<&ins::mode, rhythm::menu> mode;
        } grid;
      } source;
      struct
      {
        halp_meta(layout, halp::layouts::section)
        halp_meta(background, halp::colors::background_mid)
        halp_meta(name, "Sequence")
        struct
        {
          halp_meta(layout, halp::layouts::grid)
          halp_meta(columns, 2)
          halp_meta(alignment, halp::alignments::left)
          halp_meta(spacing, 6)
          halp::control<&ins::steps> steps;
          halp::control<&ins::seed> seed;
          halp::control<&ins::spread, rhythm::compact> spread;
          struct
          {
            halp_meta(layout, halp::layouts::hbox)
            static constexpr auto condition()
            {
              using Mode = decltype(ins::mode);
              return halp::visible_when<&ins::mode, Mode::Random, Mode::Pattern>{};
            }
            halp::control<&ins::distance, rhythm::compact> distance;
          } bias;
        } grid;
      } sequence;
      rhythm::OutputSection<ins> output;
    } controls;
    struct Editors
    {
      halp_meta(layout, halp::layouts::tabs)
      halp_flag(hide_tabs);
      halp_flag(fit_current_page);
      static constexpr auto model = &ins::mode;
      struct
      {
        halp_meta(name, "Random")
        halp_meta(layout, halp::layouts::section)
        halp_meta(background, halp::colors::background_mid)
        struct
        {
          halp_meta(layout, halp::layouts::hbox)
          halp::control<&ins::shuffle, rhythm::compact> shuffle;
          halp::control<&ins::repeat, rhythm::compact> repeat;
          halp::control<&ins::maxRepeats> maxRepeats;
        } row;
      } random;
      struct
      {
        halp_meta(name, "Pattern")
        halp_meta(layout, halp::layouts::section)
        halp_meta(background, halp::colors::background_mid)
        halp::control<&ins::mutation, rhythm::compact> mutation;
        halp::custom_control<rhythm::StepEdit<16, rhythm::Steps::Order>, &ins::order>
            order;
      } pattern;
      struct
      {
        halp_meta(name, "Manual")
        halp_meta(layout, halp::layouts::section)
        halp_meta(background, halp::colors::background_mid)
        halp::control<&ins::slice> slice;
      } manual;
      struct
      {
        halp_meta(name, "Permutation")
        halp_meta(layout, halp::layouts::vbox)
      } permutation;
    } editors;
    struct
    {
      halp_meta(name, "Timing")
      halp_meta(layout, halp::layouts::section)
      halp_meta(background, halp::colors::background_mid)
      struct
      {
        halp_meta(layout, halp::layouts::hbox)
        halp::control<&ins::timing, rhythm::menu> timing;
        struct : halp::item<&ins::minimum>
        {
          struct { float amount{}, sync{}; } value;
        } minimum;
        struct : halp::item<&ins::maximum>
        {
          struct { float amount{}, sync{}; } value;
        } maximum;
        halp::control<&ins::reverse, rhythm::compact> reverse;
        halp::control<&ins::pitch, rhythm::compact> pitch;
        halp::control<&ins::pitchRange> pitchRange;
        halp::control<&ins::protect> protect;
      } grid;
      struct
      {
        halp_meta(layout, halp::layouts::tabs)
        halp_meta(selection, "durations")
        halp_flag(hide_tabs);
        halp_flag(fit_current_page);
        struct
        {
          halp_meta(name, "Single")
          halp_meta(layout, halp::layouts::vbox)
        } single;
        struct
        {
          halp_meta(name, "Weights")
          halp_meta(layout, halp::layouts::vbox)
          halp::custom_control<rhythm::StepEdit<8, rhythm::Steps::Weights>, &ins::weights>
              weights;
        } multiple;
      } durations;
    } timing;
    void bind_selection(std::string_view name, std::function<void(int)> select)
    {
      if(name == "durations")
        display.durations = std::move(select);
    }
    void set_weights(int count)
    {
      auto& w = timing.durations.multiple.weights;
      if(display.durations)
        display.durations(count > 1);
      w.enabled = count > 1;
      w.steps = std::max(1, count);
      if(w.update)
        w.update();
    }
    void on_control_update()
    {
      const auto& t = timing.grid;
      const auto a = t.minimum.value;
      const auto b = t.maximum.value;
      // Mixed units depend on transport tempo. The running engine supplies the exact count.
      const bool mixed = bool(a.sync) != bool(b.sync);
      set_weights(
          mixed && t.timing.value != decltype(ins::timing)::Free
              ? 8
              : duration_choices(t.timing.value, a.sync || b.sync, a.amount, b.amount));
      auto& order = editors.pattern.order;
      order.enabled = controls.source.grid.mode.value == decltype(ins::mode)::Pattern;
      order.steps = std::clamp(controls.sequence.grid.steps.value, 1, 16);
      if(order.update)
        order.update();
    }
  };

  rhythm::LiveTape tape;
  rhythm::SliceRandom random;
  int seed{}, position{}, length{}, step{}, repeats{}, number{}, sinceTrigger{};
  double speed{};
  rhythm::Slice source;
  bool replay{};
  std::array<int, 16> bag{};
  int left{}, bankCount{};
  rhythm::Slice bank{};
  void prepare(rhythm::ChannelSetup setup)
  {
    random.channel = setup.subinstance;
    tape.prepare(setup, 3);
  }
  void reset() noexcept
  {
    seed = inputs.seed.value;
    random.seed(seed);
    step = position = length = repeats = number = sinceTrigger = 0;
    source = {};
    left = 0;
    replay = false;
  }
  bool freeze_ready() const noexcept
  {
    return tape.available
           >= std::max(tape.length(inputs.minimum), tape.length(inputs.maximum)) - 1;
  }
  static int duration_choices(
      decltype(ins::timing.value) timing, bool synced, double a, double b) noexcept
  {
    if(timing == decltype(ins::timing)::Free
       || (timing == decltype(ins::timing)::Automatic && !synced))
      return 0;
    const auto [lo, hi] = std::minmax(a, b);
    int n = 1;
    while(n < 8 && lo * (1 << n) <= hi + 1e-6)
      ++n;
    return n;
  }
  int duration_choices() const noexcept
  {
    return duration_choices(
        inputs.timing.value, inputs.minimum.sync || inputs.maximum.sync,
        rhythm::frames(inputs.minimum, tape.history.rate),
        rhythm::frames(inputs.maximum, tape.history.rate));
  }
  int duration(double choice) noexcept
  {
    const auto& p = inputs;
    const double a = rhythm::frames(p.minimum, tape.history.rate),
                 b = rhythm::frames(p.maximum, tape.history.rate);
    const double lo = std::min(a, b), hi = std::max(a, b);
    const int choices
        = duration_choices(p.timing.value, p.minimum.sync || p.maximum.sync, a, b);
    if(!choices)
      return tape.clock.next(std::lerp(lo, hi, choice), tape.history.capacity);
    const auto& weights = p.weights.value;
    double sum = 0.;
    for(int k = 0; k < choices; ++k)
      sum += rhythm::bounded(weights[k], 0., 1.);
    double ticket = choice * sum;
    for(int k = 0; k < choices; ++k)
    {
      ticket -= rhythm::bounded(weights[k], 0., 1.);
      if(ticket < 0.)
        return tape.clock.next(lo * (1 << k), tape.history.capacity);
    }
    return tape.clock.next(lo, tape.history.capacity);
  }
  void choose() noexcept
  {
    const auto& p = inputs;
    const int index = step;
    step = (step + 1) % std::clamp(p.steps.value, 1, 16);
    position = 0;
    const double timing = random.common();
    const auto [chance, repeat, pickSlice, mutate, reverse, transpose, pitch]
        = random.step<7>(p.spread.value);
    const bool shuffle = !p.protect.value[index]
                         && (p.mode.value != p.mode.Random || chance < p.shuffle.value);
    // A repeat may differ between channels. Advance the shared grid even
    // when this channel replays a cached slice of a different length.
    if(p.mode.value != p.mode.Permutation)
      left = 0;
    if(!left)
      length = duration(timing);
    if(shuffle && p.mode.value == p.mode.Random && source.size
       && (!p.maxRepeats.value || repeats < p.maxRepeats.value)
       && repeat < p.repeat.value)
    {
      ++repeats;
      replay = true;
      return;
    }
    replay = false;
    repeats = 0;
    number = 0;
    source = {};
    int available = tape.available;
    if(p.capture.value == p.capture.Attack && !tape.playback.frozen)
      available = std::min(available, sinceTrigger);
    const int count
        = std::min(available, std::max(length, tape.length(p.range))) / length;
    if(p.mode.value == p.mode.Permutation)
    {
      if(!left)
      {
        // Pin the position (not a moving age) for the full permutation.
        bankCount = std::min(count, std::clamp(p.steps.value, 1, 16));
        if(!bankCount)
          return;
        bank = tape.previous(bankCount * length);
        for(int j = 0; j < bankCount; ++j)
          bag[j] = j + 1;
        left = bankCount;
      }
      const int pick = int(pickSlice * left);
      number = bag[pick];
      bag[pick] = bag[--left];
      if(!shuffle)
      {
        number = 0;
        return;
      }
      source = {(bank.start + (bankCount - number) * length) % tape.ring, length};
    }
    else if(!shuffle || !count)
      return;
    else if(p.mode.value == p.mode.Manual)
      number = std::clamp(p.slice.value, 1, count);
    else if(p.mode.value == p.mode.Pattern && mutate >= p.mutation.value)
      number = std::min(
          count,
          1 + int(std::round(15. * rhythm::bounded(p.order.value[index], 0., 1.))));
    else
    {
      const double x = pickSlice;
      const double bias = rhythm::bounded(p.distance.value, -1., 1.);
      number = std::min(count, 1 + int(count * (x + bias * x * (1. - x))));
    }
    if(p.mode.value != p.mode.Permutation)
      source = tape.previous(length, number);
    speed = reverse < p.reverse.value ? -1. : 1.;
    if(transpose < p.pitch.value)
      speed *= rhythm::pitch_ratio(std::round((2. * pitch - 1.) * p.pitchRange.value));
  }
  using tick = halp::tick_musical;
  void operator()(const tick& t) noexcept
  {
    if(seed != inputs.seed.value)
      reset();
    tape.render(*this, t, [&](int i, auto emit) {
      if(position == length)
      {
        const bool wasPlaying = source.size != 0;
        choose();
        if(wasPlaying || source.size)
          tape.playback.jump();
        outputs.repeat(i);
      }
      outputs.index.value = number;
      if(!source.size)
      {
        outputs.position.value = double(position) / length;
        emit(inputs.audio[i]);
      }
      else
      {
        const int frame = position < source.size ? position : position % source.size;
        const double first = speed < 0. ? source.size - 1. : 0.;
        const double cursor = frame ? rhythm::wrap(first + (frame - 1) * speed, source.size) + speed
                                    : first;
        if(replay && frame == 0 && position != 0)
          tape.playback.jump();
        const double read = tape.loop_position(cursor, source.size, speed);
        outputs.position.value = read / source.size;
        // Cache before the crossfade. A replay has the same internal wraps.
        if(!replay)
          tape.cache(frame, tape.read(source, read, speed));
        emit(tape.history[tape.ring + frame]);
      }
      ++position;
      if(sinceTrigger < tape.history.capacity)
        ++sinceTrigger;
    });
  }
};
}
