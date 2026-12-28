#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "LiveTape.hpp"

namespace ao
{
struct TapeRewind
{
  halp_meta(name, "Tape Rewind")
  halp_meta(c_name, "avnd_taperewind")
  halp_meta(category, "Audio/Effects/Rhythm")
  halp_meta(author, "ossia score")
  halp_meta(
      description, "Accelerate backwards through recent audio until the tape runs out")
  halp_meta(uuid, "02e8f1d8-66f1-4e22-bbb6-f0c1b6c179ca")

  struct ins
  {
    rhythm::Audio audio;
    rhythm::Active active;
    halp::time_chooser<"Range", halp::range{0.001, 8., 1.}, halp::bar_sync::pulse> range;
    halp::time_chooser<"Ramp", halp::range{0.001, 4., 0.5}> ramp;
    halp::hslider_f32<"Speed", halp::range{1., 8., 4.}> speed;
    rhythm::Mix mix;
    rhythm::Trigger trigger;
    rhythm::TriggerGrid<8> quantize;
    rhythm::Fade fade;
    halp::hslider_f32<"Initial", halp::range{.125, 4., 1.}> initial;
    rhythm::Curve curve;
    struct
    {
      halp__enum("End", Live, Silence, Live, Repeat, PingPong)
    } end;
    rhythm::Scope scope;
  } inputs;
  struct
  {
    halp::mimic_audio_bus<"Output", &ins::audio> audio;
    halp::val_port<"Position", float> position;
    halp::val_port<"Speed", float> speed;
    halp::timed_callback<"Finished"> finished;
    halp::timed_callback<"Capture"> capture;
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
      halp::control<&ins::mix> mix;
    } row0;
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      halp::control<&ins::range, halp::label_as("History")> range;
      halp::control<&ins::ramp> ramp;
      halp::control<&ins::end> end;
    } row1;
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      halp::control<&ins::initial, halp::label_as("Start Speed")> initial;
      halp::control<&ins::speed, halp::label_as("End Speed")> speed;
      halp::control<&ins::curve> curve;
    } row2;
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      halp::control<&ins::quantize> quantize;
      halp::control<&ins::scope> scope;
      halp::control<&ins::fade> fade;
    } row3;
  };

  static constexpr bool independent_loop = true;
  rhythm::LiveTape tape;
  void prepare(halp::setup setup) { tape.prepare(setup); }

  double distance{}, phase{};
  bool done{}, returning{};
  rhythm::Slice slice;
  void reset() noexcept
  {
    slice = {};
    distance = phase = 0.;
    done = returning = false;
  }

  using tick = halp::tick_musical;
  void operator()(const tick& t) noexcept
  {
    const double increment = 1. / rhythm::frames(inputs.ramp, tape.history.rate);
    const double speed = halp::safe_isfinite(inputs.speed.value)
                             ? std::clamp(inputs.speed.value, 1.f, 8.f)
                             : 1.;
    tape.render(*this, t, [&](int i, int channels, auto emit) {
      if(!slice.size)
      {
        if(!tape.capture(slice, inputs.range, inputs.audio, i, channels, emit))
          return;
        outputs.capture(i);
        tape.playback.jump();
      }
      if(!done && distance > slice.size - 1.)
      {
        tape.playback.jump();
        outputs.finished(i);
        if(inputs.end.value == inputs.end.Repeat
           || inputs.end.value == inputs.end.PingPong)
        {
          returning = inputs.end.value == inputs.end.PingPong && !returning;
          distance = phase = 0.;
        }
        else
          done = true;
      }
      const double cursor = returning ? distance : slice.size - 1. - distance;
      const double velocity = std::lerp(
          rhythm::bounded(inputs.initial, .125, 4., 1.), speed,
          std::pow(phase, rhythm::bounded(inputs.curve, .25, 4., 1.)));
      outputs.speed.value = done ? 0. : returning ? velocity : -velocity;
      outputs.position.value = done ? 0. : cursor / std::max(1, slice.size - 1);
      for(int c = 0; c < channels; ++c)
        emit(
            c, done ? (inputs.end.value == inputs.end.Live ? inputs.audio[c][i] : 0.)
                    : tape.read(slice, cursor, c, outputs.speed.value));
      if(!done)
        distance += velocity;
      phase = std::min(1., phase + increment);
    });
  }
};
}
