#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "LiveTape.hpp"

#include <halp/toggle_grid.hpp>

#include <random>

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
    rhythm::Audio audio;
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
  } inputs;
  struct
  {
    halp::mimic_audio_bus<"Output", &ins::audio> audio;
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
    halp_meta(layout, halp::layouts::vbox)
    using bus = rhythm::PreviewBus<ui>;
    halp::custom_actions_item<rhythm::Display> display;
    void stop() { display.show({}); }
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      halp::control<&ins::active> active;
      halp::control<&ins::trigger> trigger;
      halp::control<&ins::freeze> freeze;
      halp::control<&ins::mix> mix;
    } row0;
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      halp::control<&ins::capture> capture;
      halp::control<&ins::minimum> minimum;
      halp::control<&ins::maximum> maximum;
      halp::control<&ins::range> range;
    } row1;
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      halp::control<&ins::timing> timing;
      halp::control<&ins::mode> mode;
      struct
      {
        halp_meta(layout, halp::layouts::hbox)
        static constexpr auto condition() { return halp::enabled_when<&ins::mode, 2>{}; }
        halp::control<&ins::slice, halp::label_as("Slice")> slice;
      } sliceGroup;
      halp::control<&ins::steps> steps;
    } row2;
    halp::custom_control<rhythm::StepEdit<8, rhythm::Steps::Weights>, &ins::weights>
        weights;
    halp::custom_control<rhythm::StepEdit<16, rhythm::Steps::Order>, &ins::order> order;
    void on_control_update()
    {
      weights.enabled = row2.timing.value != decltype(ins::timing)::Free;
      order.enabled = row2.mode.value == decltype(ins::mode)::Pattern;
      order.steps = std::clamp(row2.steps.value, 1, 16);
      if(weights.update)
        weights.update();
      if(order.update)
        order.update();
    }
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      halp::control<&ins::protect> protect;
      struct
      {
        halp_meta(layout, halp::layouts::hbox)
        static constexpr auto condition() { return halp::enabled_when<&ins::mode, 1>{}; }
        halp::control<&ins::mutation, halp::label_as("Mutation")> mutation;
      } mutationGroup;
    } row3;
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      struct
      {
        halp_meta(layout, halp::layouts::hbox)
        static constexpr auto condition() { return halp::enabled_when<&ins::mode, 0>{}; }
        halp::control<&ins::shuffle, halp::label_as("Shuffle")> shuffle;
      } shuffleGroup;
      struct
      {
        halp_meta(layout, halp::layouts::hbox)
        static constexpr auto condition() { return halp::enabled_when<&ins::mode, 0>{}; }
        halp::control<&ins::repeat, halp::label_as("Repeat")> repeat;
      } repeatGroup;
      struct
      {
        halp_meta(layout, halp::layouts::hbox)
        static constexpr auto condition() { return halp::enabled_when<&ins::mode, 0>{}; }
        halp::control<&ins::maxRepeats, halp::label_as("Max Repeats")> maxRepeats;
      } maxRepeatsGroup;
      halp::control<&ins::distance> distance;
    } row4;
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      halp::control<&ins::reverse> reverse;
      halp::control<&ins::pitch> pitch;
      halp::control<&ins::pitchRange> pitchRange;
      halp::control<&ins::seed> seed;
    } row5;
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      halp::control<&ins::quantize> quantize;
      halp::control<&ins::scope> scope;
      halp::control<&ins::fade> fade;
    } row6;
  };

  rhythm::LiveTape tape;
  std::minstd_rand random;
  int seed{}, position{}, length{}, step{}, repeats{}, number{}, sinceTrigger{};
  double speed{};
  rhythm::Slice source;
  bool replay{};
  std::array<int, 16> bag{};
  int left{}, bankCount{};
  rhythm::Slice bank{};
  void prepare(halp::setup setup) { tape.prepare(setup, 3); }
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
  double draw() noexcept
  {
    return (random() - random.min()) / double(random.max() - random.min() + 1);
  }
  int duration() noexcept
  {
    const auto& p = inputs;
    const double a = rhythm::frames(p.minimum, tape.history.rate),
                 b = rhythm::frames(p.maximum, tape.history.rate);
    const double lo = std::min(a, b), hi = std::max(a, b);
    const auto quantized = p.timing.value == p.timing.Musical
                           || (p.timing.value == p.timing.Automatic
                               && (p.minimum.sync || p.maximum.sync));
    if(!quantized)
      return tape.clock.next(std::lerp(lo, hi, draw()), tape.history.capacity);
    const auto& weights = p.weights.value;
    double sum = 0.;
    for(int k = 0; k < 8 && lo * (1 << k) <= hi + 1e-6; ++k)
      sum += rhythm::bounded(weights[k], 0., 1.);
    double ticket = draw() * sum;
    for(int k = 0; k < 8 && lo * (1 << k) <= hi + 1e-6; ++k)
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
    const bool shuffle = !p.protect.value[index]
                         && (p.mode.value != p.mode.Random || draw() < p.shuffle.value);
    if(shuffle && p.mode.value == p.mode.Random && source.size
       && (!p.maxRepeats.value || repeats < p.maxRepeats.value)
       && draw() < p.repeat.value)
    {
      ++repeats;
      replay = true;
      return;
    }
    replay = false;
    repeats = 0;
    number = 0;
    source = {};
    if(p.mode.value != p.mode.Permutation)
      left = 0;
    if(!left)
      length = duration();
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
      const int pick = int(draw() * left);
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
    else if(p.mode.value == p.mode.Pattern && draw() >= p.mutation.value)
      number = std::min(
          count,
          1 + int(std::round(15. * rhythm::bounded(p.order.value[index], 0., 1.))));
    else
    {
      const double x = draw();
      const double bias = rhythm::bounded(p.distance.value, -1., 1.);
      number = std::min(count, 1 + int(count * (x + bias * x * (1. - x))));
    }
    if(p.mode.value != p.mode.Permutation)
      source = tape.previous(length, number);
    speed = draw() < p.reverse.value ? -1. : 1.;
    if(draw() < p.pitch.value)
      speed *= rhythm::pitch_ratio(std::round((2. * draw() - 1.) * p.pitchRange.value));
  }
  using tick = halp::tick_musical;
  void operator()(const tick& t) noexcept
  {
    if(seed != inputs.seed.value)
      reset();
    tape.render(*this, t, [&](int i, int channels, auto emit) {
      if(position == length)
      {
        choose();
        tape.playback.jump();
        outputs.repeat(i);
      }
      const double cursor
          = rhythm::wrap((speed < 0. ? length - 1. : 0.) + position * speed, length);
      outputs.index.value = number;
      outputs.position.value = source.size ? cursor / length : double(position) / length;
      for(int c = 0; c < channels; ++c)
      {
        double sample = inputs.audio[c][i];
        if(source.size)
        {
          // Cache the rendered slice incrementally, before its source expires.
          auto& cached = tape.history[tape.ring + position][c];
          if(!replay)
            cached = tape.read(source, cursor, c, speed);
          if(replay && !c)
            tape.head = {{tape.ring, length}, double(position), 1.};
          sample = cached;
        }
        emit(c, sample);
      }
      ++position;
      if(sinceTrigger < tape.history.capacity)
        ++sinceTrigger;
    });
  }
};
}
