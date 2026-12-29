#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "LiveTape.hpp"

#include <numbers>
#include <random>

namespace ao
{
struct BeatStretch
{
  halp_meta(name, "Beat Stretch")
  halp_meta(c_name, "avnd_beatstretch")
  halp_meta(category, "Audio/Effects/Rhythm")
  halp_meta(author, "ossia score")
  halp_meta(
      description, "Stretch the start of each beat using two overlapping pitched grains")
  halp_meta(uuid, "6dec7dd8-a974-4ba0-aeea-6ba30ed5f78d")

  struct ins
  {
    rhythm::Audio audio{};
    rhythm::Active active;
    halp::time_chooser<"Beat", halp::range{0.001, 8., 0.5}, halp::bar_sync::pulse> beat;
    halp::time_chooser<"Grain", halp::range{0.001, 0.5, 0.04}> grain;
    halp::hslider_f32<"Stretch", halp::range{.25, 8., 2.}> stretch;
    rhythm::Mix mix;
    rhythm::Trigger trigger;
    rhythm::TriggerGrid<4> quantize;
    rhythm::Fade fade;
    halp::hslider_f32<"Pitch", halp::range{-12., 12., 0.}> pitch;
    struct : halp::hslider_f32<"Overlap", halp::range{.25, .875, .5}>
    {
      halp_meta(
          description,
          "Overlap between the two grain windows. Higher settings start grains more "
          "often.")
    } overlap;
    struct
    {
      halp__enum("Window", Smooth, Smooth, Linear, Cosine)
    } window;
    struct : halp::hslider_f32<"Transient", halp::range{0., 1., 0.}>
    {
      halp_meta(
          description,
          "Keep this fraction of the start of each beat at its original timing before "
          "stretching.")
    } transient;
    rhythm::Scope scope;
    struct : halp::time_chooser<"Source Time", halp::range{0., 8., 0.}>
    {
      halp_meta(
          description,
          "Fit this much preceding audio into each Beat. Zero uses Stretch. Ratios "
          "below one also use recorded history.")
    } sourceTime;
    halp::hslider_f32<"Jitter", halp::range{0., 1., 0.}> jitter;
    halp::hslider_f32<"Spread", halp::range{0., 1., 0.}> spread;
    halp::spinbox_i32<"Seed", halp::range{1., 65535., 1.}> seed;
  } inputs;
  struct
  {
    rhythm::Output audio{};
    halp::val_port<"Phase", float> phase;
    halp::val_port<"Capacity", float> capacity;
  } outputs;

  struct ui
  {
    halp_meta(name, "Main")
    halp_meta(background, halp::colors::background_dark)
    halp_meta(layout, halp::layouts::vbox)
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      rhythm::PlaySection<ins> play;
      struct
      {
        halp_meta(layout, halp::layouts::section)
        halp_meta(background, halp::colors::background_mid)
        halp_meta(name, "Timing")
        struct
        {
          halp_meta(layout, halp::layouts::grid)
          halp_meta(columns, 2)
          halp_meta(alignment, halp::alignments::left)
          halp_meta(spacing, 6)
          halp::control<&ins::beat> beat;
          halp::control<&ins::sourceTime> sourceTime;
          halp::control<&ins::stretch, rhythm::compact> stretch;
          halp::control<&ins::pitch, rhythm::compact> pitch;
        } grid;
      } timing;
      struct
      {
        halp_meta(layout, halp::layouts::section)
        halp_meta(background, halp::colors::background_mid)
        halp_meta(name, "Grain")
        struct
        {
          halp_meta(layout, halp::layouts::grid)
          halp_meta(columns, 3)
          halp_meta(alignment, halp::alignments::left)
          halp_meta(spacing, 6)
          halp::control<&ins::grain, halp::label_as("Grain Size")> grain;
          halp::control<&ins::window, rhythm::menu> window;
          halp::control<&ins::overlap, rhythm::compact> overlap;
          halp::control<&ins::jitter, rhythm::compact> jitter;
          halp::control<&ins::spread, rhythm::compact> spread;
          halp::control<&ins::seed> seed;
          halp::control<
              &ins::transient,
              halp::look{
                  .label = "Keep Attack",
                  .size = halp::control_size::compact,
                  .widget = halp::control_widget::knob}>
              transient;
        } grid;
      } grain;
      rhythm::OutputSection<ins> output;
    } controls;
  };
  rhythm::LiveTape tape;
  bool alternate{};
  void prepare(rhythm::ChannelSetup setup)
  {
    alternate = setup.subinstance % 2;
    tape.prepare(setup, 2);
  }

  int age{}, hop{}, offset{};
  rhythm::Slice phrase;
  std::minstd_rand rng;
  double previousSpread{}, spread{};
  double older{}, newer{}, phase{};
  void reset() noexcept
  {
    rng.seed(inputs.seed.value);
    phrase = {};
    previousSpread = spread = 0.;
    age = offset = hop = 0;
    older = newer = phase = 0.;
  }

  using tick = halp::tick_musical;
  void operator()(const tick& t) noexcept
  {
    const double beat = rhythm::frames(inputs.beat, tape.history.rate);
    const double grain = rhythm::frames(inputs.grain, tape.history.rate);
    const double stretch = halp::safe_isfinite(inputs.stretch.value)
                               ? std::clamp(inputs.stretch.value, .25f, 8.f)
                               : 1.;
    const double pitch = rhythm::pitch_ratio(inputs.pitch);
    const double overlap = rhythm::bounded(inputs.overlap, .25, .875, .5);
    const double attack = beat * rhythm::bounded(inputs.transient, 0., 1.);
    tape.render(*this, t, [&](int i, auto emit) {
      const bool capture = stretch < 1. || inputs.sourceTime.value > 0.;
      if(capture && !phrase.size)
      {
        const int n
            = inputs.sourceTime.value > 0.
                  ? tape.length(inputs.sourceTime)
                  : int(std::clamp(beat / stretch, 1., double(tape.history.capacity)));
        if(tape.available < n)
        {
          emit(inputs.audio[i]);
          return;
        }
        phrase = tape.previous(n);
        age = offset = hop = 0;
        older = newer = phase = 0.;
      }
      outputs.phase.value = phase;
      if(!age)
        tape.playback.jump();
      if(offset == hop)
      {
        offset = 0;
        hop = std::max(1, int(std::min(grain, beat * 0.5) * (1. - overlap)));
        older = newer;
        previousSpread = spread;
        spread = hop * rhythm::bounded(inputs.spread, 0., 1.);
        const double jitter = hop * rhythm::bounded(inputs.jitter, 0., 1.)
                              * (2. * rng() / rng.max() - 1.);
        const double sourceLength = phrase.size ? phrase.size : beat / stretch;
        const double ratio
            = std::max(0., sourceLength - attack) / std::max(1., beat - attack);
        newer = std::max(0., age - attack) * (1. - ratio) + jitter;
        if(!phrase.size)
          newer += 2. * hop * std::max(0., pitch - 1.);
      }
      // Delays are constant at unison. The two complementary
      // windows sum to unity even if the grain length changes at a hop.
      const double t = double(offset++) / hop;
      const double weight = inputs.window.value == inputs.window.Linear ? t
                            : inputs.window.value == inputs.window.Cosine
                                ? .5 - .5 * std::cos(std::numbers::pi * t)
                                : t * t * (3. - 2. * t);
      {
        auto play = [&](double lag, double separation) {
          if(age < attack)
            lag = 0.;
          else if(alternate)
            lag += separation;
          if(phrase.size)
            return tape.read(phrase, std::clamp(age - lag, 0., phrase.size - 1.), pitch);
          return tape.delay(lag, pitch);
        };
        double first = play(older, previousSpread);
        emit(std::lerp(first, play(newer, spread), weight));
      }
      older += 1. - pitch;
      newer += 1. - pitch;
      phase += 1. / beat;
      if(++age >= tape.history.capacity || phase >= 1. - 1e-10)
      {
        phrase = {};
        previousSpread = spread = 0.;
        phase = std::max(0., phase - 1.);
        age = offset = hop = 0;
        older = newer = 0.;
      }
    });
  }
};
}
