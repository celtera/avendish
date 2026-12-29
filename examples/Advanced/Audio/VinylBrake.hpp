#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "LiveTape.hpp"

namespace ao
{
struct VinylBrake
{
  halp_meta(name, "Vinyl Brake")
  halp_meta(c_name, "avnd_vinylbrake")
  halp_meta(category, "Audio/Effects/Rhythm")
  halp_meta(author, "ossia score")
  halp_meta(description, "Slow a turntable to a stop with adjustable platter inertia")
  halp_meta(uuid, "36c07e6d-9053-4c42-9648-4c06ab5379f6")

  struct ins
  {
    rhythm::Audio audio{};
    rhythm::Active active;
    halp::time_chooser<"Brake", halp::range{0.001, 4., 0.8}> brake;
    halp::hslider_f32<"Inertia", halp::range{0., 1., 0.6}> inertia;
    rhythm::Mix mix;
    rhythm::Trigger trigger;
    rhythm::TriggerGrid<4> quantize;
    rhythm::Fade fade;
    struct : halp::accurate<halp::toggle<"Stop", halp::default_on_toggle>>
    {
      halp_meta(
          description,
          "On: slow down. Off: spin back up to live audio. Trigger restarts the motion.")
    } stop;
    halp::time_chooser<"Restart", halp::range{.001, 4., .25}> restart;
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
          halp::control<&ins::brake, halp::label_as("Stop Time")> brake;
          halp::control<&ins::restart, halp::label_as("Start Time")> restart;
          halp::control<&ins::stop, halp::label_as("Brake")> stop;
          halp::control<&ins::inertia, rhythm::compact> inertia;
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
    const double increment = 1. / rhythm::frames(inputs.brake, tape.history.rate);
    const double inertia = halp::safe_isfinite(inputs.inertia.value)
                               ? std::clamp(inputs.inertia.value, 0.f, 1.f)
                               : 0.;
    const double up = 1. / rhythm::frames(inputs.restart, tape.history.rate);
    tape.render(*this, t, [&](int i, auto emit) {
      motor.braking = rhythm::switched(inputs.stop, i, motor.braking);
      const double phase = motor.phase;
      // A heavy platter retains more of its angular velocity early in the stop.
      const double speed = 1. - std::lerp(phase, phase * phase * phase, inertia);
      motor.report(outputs, i, speed);
      {
        const double wet = tape.delay(motor.lag);
        emit(
            speed
            * (motor.braking ? wet : std::lerp(wet, inputs.audio[i], speed * speed)));
      }
      motor.advance(speed, increment, up, tape.history.capacity);
    });
  }
};
}
