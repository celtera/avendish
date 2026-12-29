#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "Rhythm.hpp"
#include "RhythmView.hpp"

#include <halp/toggle_grid.hpp>

#include <array>

namespace ao
{
struct Gater
{
  halp_meta(name, "Gater")
  halp_meta(c_name, "avnd_gater")
  halp_meta(category, "Audio/Effects/Rhythm")
  halp_meta(author, "ossia score")
  halp_meta(
      description,
      "Rhythmic gain sequencer with 64 drawable steps, swing and independent opening "
      "and closing times")
  halp_meta(uuid, "ec91076a-2de6-4271-8465-3d01235dcd2e")

  struct ins
  {
    rhythm::Audio audio{};
    rhythm::Active active;
    halp::time_chooser<"Step Time", halp::range{0.001, 8., 0.125}, halp::bar_sync::pulse>
        time;
    halp::spinbox_i32<"Steps", halp::range{1., 64., 16.}> steps;
    struct : halp::time_chooser<"Smoothing", halp::range{0., 0.2, 0.002}>
    {
      halp_meta(
          description,
          "Fallback for Attack and Release when set to zero. Set all three to zero for "
          "hard edges.")
    } smoothing;
    struct Levels : rhythm::Pattern<"Levels", 64>
    {
      Levels()
      {
        for(int i = 0; i < 64; i += 2)
          value[i] = 1.f;
      }
    } levels;
    halp::time_chooser<"Attack", halp::range{0., 2., 0.}> attack;
    halp::time_chooser<"Release", halp::range{0., 2., 0.}> release;
    halp::hslider_f32<"Length", halp::range{0., 1., 1.}> length;
    halp::hslider_f32<"Swing", halp::range{-.95, .95, 0.}> swing;
    halp::hslider_f32<"Floor", halp::range{0., 1., 0.}> floor;
    struct : halp::hslider_f32<"Depth", halp::range{0., 1., 1.}>
    {
      halp_meta(
          description,
          "Scale the gate envelope before mixing. Dry/Wet also controls the output "
          "blend.")
    } depth;
    halp::spinbox_i32<"Rotate", halp::range{0., 63., 0.}> rotate;
    halp::toggle<"Invert"> invert;
    struct
    {
      halp__enum("Sync", Trigger, Trigger, Transport, Bar)
    } sync;
    rhythm::Mix mix;
    rhythm::Trigger trigger;
    rhythm::TriggerGrid<4> quantize;
    rhythm::Fade fade;
    rhythm::Scope scope;
    struct : halp::toggle_grid<"Tie", 64>
    {
      halp_meta(
          description,
          "Hold this step through its gate-length cutoff into the next step. "
          "Shift-click a level to reroll, right-click to erase.")
      static constexpr int items_per_line() { return 16; }
      static constexpr std::array<std::string_view, 64> labels()
      {
        return {"1",  "2",  "3",  "4",  "5",  "6",  "7",  "8",  "9",  "10", "11",
                "12", "13", "14", "15", "16", "17", "18", "19", "20", "21", "22",
                "23", "24", "25", "26", "27", "28", "29", "30", "31", "32", "33",
                "34", "35", "36", "37", "38", "39", "40", "41", "42", "43", "44",
                "45", "46", "47", "48", "49", "50", "51", "52", "53", "54", "55",
                "56", "57", "58", "59", "60", "61", "62", "63", "64"};
      }
    } ties;
  } inputs;
  struct
  {
    rhythm::Output audio{};
    halp::val_port<"Phase", float> phase;
    halp::val_port<"Index", int> index;
    halp::val_port<"Envelope", float> envelope;
    halp::timed_callback<"Repeat"> repeat;
  } outputs;
  std::function<void(rhythm::Preview)> send_message;
  struct ui
  {
    halp_meta(name, "Main")
    halp_meta(background, halp::colors::background_dark)
    halp_meta(layout, halp::layouts::vbox)
    using bus = rhythm::PreviewBus<ui>;
    halp::custom_control<rhythm::StepEdit<64>, &ins::levels> display;
    void stop() { display.show({}); }
    halp::custom_control<rhythm::Ties, &ins::ties> ties;
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      rhythm::PlaySection<ins> play;
      struct
      {
        halp_meta(layout, halp::layouts::section)
        halp_meta(background, halp::colors::background_mid)
        halp_meta(name, "Rhythm")
        struct
        {
          halp_meta(layout, halp::layouts::grid)
          halp_meta(columns, 3)
          halp_meta(alignment, halp::alignments::left)
          halp_meta(spacing, 6)
          halp::control<&ins::time> time;
          halp::control<&ins::steps> steps;
          halp::control<&ins::sync, rhythm::menu> sync;
          halp::control<&ins::rotate> rotate;
          halp::control<&ins::invert> invert;
          halp::control<&ins::swing, rhythm::compact> swing;
        } grid;
      } rhythm;
      struct
      {
        halp_meta(layout, halp::layouts::section)
        halp_meta(background, halp::colors::background_mid)
        halp_meta(name, "Gate")
        struct
        {
          halp_meta(layout, halp::layouts::grid)
          halp_meta(columns, 3)
          halp_meta(alignment, halp::alignments::left)
          halp_meta(spacing, 6)
          halp::control<&ins::attack> attack;
          halp::control<&ins::release> release;
          halp::control<&ins::smoothing, halp::label_as("Smoothing")> smoothing;
          halp::control<
              &ins::length,
              halp::look{
                  .label = "Gate Length",
                  .size = halp::control_size::compact,
                  .widget = halp::control_widget::knob}>
              length;
          halp::control<&ins::floor, rhythm::compact> floor;
          halp::control<&ins::depth, rhythm::compact> depth;
        } grid;
      } gate;
      rhythm::OutputSection<ins> output;
    } controls;
    void on_control_update()
    {
      display.length = std::clamp(controls.gate.grid.length.value, 0.f, 1.f);
      ties.steps = display.steps
          = std::clamp(controls.rhythm.grid.steps.value, 1, int(display.value.size()));
      if(display.update)
        display.update();
      if(ties.update)
        ties.update();
    }
  };

  void prepare(halp::setup setup) noexcept
  {
    rate = setup.rate;
    playback.prepare(setup.rate);
    reset();
  }

  void reset() noexcept
  {
    step = 0;
    phase = 0.;
    gain = inputs.attack.value > 0. ? 0. : inputs.levels.value[0];
    edge = true;
  }
  using tick = halp::tick_musical;
  void operator()(const tick& t) noexcept
  {
    const auto& p = inputs;
    const int steps = std::clamp(p.steps.value, 1, 64);
    step %= steps;
    const double duration = rhythm::frames(p.time, rate);
    const double swing = rhythm::bounded(p.swing.value, -.95, .95);
    const auto slew = [&](double seconds) {
      if(seconds <= 0.)
        seconds = p.smoothing.value;
      return seconds > 0. ? -std::expm1(-1. / (seconds * rate)) : 1.;
    };
    const double rise = slew(p.attack), fall = slew(p.release);
    const double q = duration * t.tempo / (60. * rate);
    const double start = t.start_position_in_quarters, end = t.end_position_in_quarters;
    const bool running = end > start && q > 0.;
    const bool bar = p.sync.value == p.sync.Bar || (p.time.sync && p.time.bar_sync);
    int line = -1;
    if(bar && running && t.bar_at_end > t.bar_at_start)
      line = halp::musical_to_frame(t.bar_at_end, start, end, t.frames);
    playback.render(inputs, outputs, t, [this] { reset(); }, [&](int i, auto emit) {
      if(running && (p.sync.value != p.sync.Trigger || bar))
      {
        double origin
            = bar ? (line >= 0 && i >= line ? t.bar_at_end : t.bar_at_start) : 0.;
        double pos = (std::lerp(start, end, double(i) / t.frames) - origin) / q;
        // Pair within a pattern. An unpaired last step stays straight so
        // pattern boundaries never move when the swing amount changes.
        const double local = pos - steps * std::floor(pos / steps);
        if(local < steps - steps % 2)
        {
          double tail = local - 2. * std::floor(local * .5), pair = pos - tail;
          pos = pair
                + (tail < 1. + swing ? tail / (1. + swing)
                                     : 1. + (tail - 1. - swing) / (1. - swing));
        }
        const double whole = std::floor(pos + 1e-10);
        int index = int(std::fmod(whole, steps));
        if(index < 0)
          index += steps;
        edge |= index != step;
        step = index;
        phase = std::max(0., pos - whole);
      }
      if(edge)
      {
        outputs.repeat(i);
        edge = false;
      }
      int index = (step + std::clamp(p.rotate.value, 0, 63)) % steps;
      const double level = p.ties.value[index] || phase + 1e-10 < p.length.value
                               ? rhythm::bounded(p.levels.value[index], 0., 1.)
                               : 0.;
      const double target = std::lerp(
          1., std::lerp(double(p.floor.value), 1., p.invert.value ? 1. - level : level),
          double(p.depth.value));
      gain += (target - gain) * (target > gain ? rise : fall);
      outputs.index.value = index + 1;
      outputs.phase.value = phase;
      outputs.envelope.value = gain;
      emit(inputs.audio[i] * gain);
      if(!running || (p.sync.value == p.sync.Trigger && !bar))
      {
        auto stepLength = [&] {
          if(steps % 2 && step == steps - 1)
            return duration;
          return std::max(1., duration * (1. + (step % 2 ? -swing : swing)));
        };
        const double currentLength = stepLength();
        phase += 1. / currentLength;
        if(phase >= 1. - 1e-10)
        {
          const double carry = std::max(0., phase - 1.) * currentLength;
          step = (step + 1) % steps;
          phase = carry / stepLength();
          edge = true;
        }
      }
    });
    const int current = playback.active ? outputs.index.value : 0;
    if(send_message && current != shown)
    {
      shown = current;
      send_message({.index = current});
    }
  }
  int shown{-1};
  bool edge{true};
  rhythm::Playback playback;
  double rate{}, phase{}, gain{};
  int step{};
};
}
