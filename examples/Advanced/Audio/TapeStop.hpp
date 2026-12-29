#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "LiveTape.hpp"

namespace ao
{
struct TapeStop
{
  halp_meta(name, "Tape Stop")
  halp_meta(c_name, "avnd_tapestop")
  halp_meta(category, "Audio/Effects/Rhythm")
  halp_meta(author, "ossia score")
  halp_meta(description, "Brake a tape reel and release the brake to spin back up")
  halp_meta(uuid, "f96bb2bb-8e06-4dae-aad7-9ffdf4b87116")

  struct ins
  {
    rhythm::Audio audio{};
    rhythm::Active active;
    struct : halp::accurate<halp::toggle<"Brake", halp::default_on_toggle>>
    {
      halp_meta(
          description,
          "On: slow down. Off: spin back up to live audio. Trigger restarts the motion.")
    } brake;
    halp::time_chooser<"Down", halp::range{0.001, 4., 0.5}> down;
    halp::time_chooser<"Up", halp::range{0.001, 4., 0.25}> up;
    rhythm::Mix mix;
    rhythm::Trigger trigger;
    rhythm::TriggerGrid<4> quantize;
    rhythm::Fade fade;
    rhythm::Curve curve;
    halp::hslider_f32<"Minimum", halp::range{0., 1., 0.}> minimum;
    rhythm::Scope scope;
  } inputs;
  struct
  {
    rhythm::Output audio{};
    halp::val_port<"Speed", float> speed;
    halp::timed_callback<"Finished"> finished;
    halp::val_port<"Capacity", float> capacity;
  } outputs;

  std::function<void(rhythm::Preview)> send_message;
  struct ui
  {
    halp_meta(name, "Main")
    halp_meta(background, halp::colors::background_dark)
    halp_meta(layout, halp::layouts::vbox)
    using bus = rhythm::PreviewBus<ui>;
    halp::custom_actions_item<rhythm::MotorMeter> display;
    void stop() { display.show({}); }
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      rhythm::PlaySection<ins> play;
      struct
      {
        halp_meta(layout, halp::layouts::section)
        halp_meta(background, halp::colors::background_mid)
        halp_meta(name, "Motor")
        struct
        {
          halp_meta(layout, halp::layouts::grid)
          halp_meta(columns, 2)
          halp_meta(alignment, halp::alignments::left)
          halp_meta(spacing, 6)
          halp::control<&ins::down, halp::label_as("Stop Time")> down;
          halp::control<&ins::up, halp::label_as("Start Time")> up;
          halp::control<&ins::brake, halp::label_as("Brake")> brake;
          halp::control<
              &ins::minimum,
              halp::look{
                  .label = "Minimum Speed",
                  .size = halp::control_size::compact,
                  .widget = halp::control_widget::knob}>
              minimum;
          halp::control<&ins::curve, rhythm::compact> curve;
        } grid;
      } motor;
      rhythm::OutputSection<ins> output;
    } controls;
  };
  rhythm::LiveTape tape;
  void prepare(halp::setup setup) { tape.prepare(setup, 1); }

  rhythm::Motor motor;
  void reset() noexcept { motor = {}; }
  using tick = halp::tick_musical;
  void operator()(const tick& t) noexcept
  {
    const double down = 1. / rhythm::frames(inputs.down, tape.history.rate);
    const double up = 1. / rhythm::frames(inputs.up, tape.history.rate);
    const double curve = rhythm::bounded(inputs.curve, .25, 4., 1.);
    const double minimum = rhythm::bounded(inputs.minimum, 0., 1.);
    tape.render(*this, t, [&](int i, auto emit) {
      motor.braking = rhythm::switched(inputs.brake, i, motor.braking);
      const double speed = std::lerp(
          1., minimum, curve == 1. ? motor.phase : std::pow(motor.phase, curve));
      motor.report(outputs, i, speed);
      {
        double reel = tape.delay(motor.lag);
        if(!motor.braking)
          reel = std::lerp(reel, inputs.audio[i], speed * speed);
        emit(reel * std::min(1., speed * 8.));
      }
      motor.advance(speed, down, up, tape.history.capacity);
    });
  }
};
}
