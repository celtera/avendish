#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "LiveTape.hpp"

namespace ao
{
struct HalfTime
{
  halp_meta(name, "Half Time")
  halp_meta(c_name, "avnd_halftime")
  halp_meta(category, "Audio/Effects/Rhythm")
  halp_meta(author, "ossia score")
  halp_meta(
      description, "Read each incoming beat at half speed, then catch the next downbeat")
  halp_meta(uuid, "8f0148ca-dba0-4bbd-bf9f-9e64b19153dd")

  struct ins
  {
    rhythm::Audio audio{};
    rhythm::Active active;
    halp::time_chooser<"Time", halp::range{0.001, 8., 0.5}, halp::bar_sync::pulse> time;
    rhythm::Mix mix;
    rhythm::Trigger trigger;
    rhythm::TriggerGrid<4> quantize;
    rhythm::Fade fade;
    halp::hslider_f32<"Ratio", halp::range{.125, 1., .5}> ratio;
    halp::hslider_f32<"Offset", halp::range{0., 1., 0.}> offset;
    rhythm::Scope scope;
  } inputs;
  struct
  {
    rhythm::Output audio{};
    halp::val_port<"Phase", float> phase;
    halp::timed_callback<"Repeat"> repeat;
    halp::val_port<"Capacity", float> capacity;
  } outputs;

  struct ui
  {
    halp_meta(name, "Main")
    halp_meta(background, halp::colors::background_dark)
    halp_meta(layout, halp::layouts::vbox)
    halp::custom_control<rhythm::RatioEdit, &ins::ratio> divisions;
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      rhythm::PlaySection<ins> play;
      struct
      {
        halp_meta(layout, halp::layouts::section)
        halp_meta(background, halp::colors::background_mid)
        halp_meta(name, "Playback")
        struct
        {
          halp_meta(layout, halp::layouts::grid)
          halp_meta(columns, 2)
          halp_meta(alignment, halp::alignments::left)
          halp_meta(spacing, 6)
          halp::control<&ins::time> time;
          halp::control<&ins::ratio, rhythm::primary> ratio;
          halp::control<&ins::offset, rhythm::compact> offset;
        } grid;
      } playback;
      rhythm::OutputSection<ins> output;
    } controls;
  };
  rhythm::LiveTape tape;
  void prepare(halp::setup setup) { tape.prepare(setup, 1); }

  int age{};
  double phase{};
  void reset() noexcept
  {
    age = 0;
    phase = 0.;
  }

  using tick = halp::tick_musical;
  void operator()(const tick& t) noexcept
  {
    const double duration = rhythm::frames(inputs.time, tape.history.rate);
    const double increment = 1. / duration;
    const double ratio = rhythm::bounded(inputs.ratio.value, .125, 1., .5);
    const double offset = rhythm::bounded(inputs.offset.value, 0., 1.) * duration;
    tape.render(*this, t, [&](int i, auto emit) {
      if(!age)
      {
        outputs.repeat(i);
        tape.playback.jump();
      }
      outputs.phase.value = phase;
      emit(tape.moving_delay(age * (1. - ratio) + offset, ratio));
      phase += increment;
      if(++age >= tape.history.capacity || phase >= 1. - 1e-10)
      {
        phase = std::max(0., phase - 1.);
        age = 0;
      }
    });
  }
};
}
