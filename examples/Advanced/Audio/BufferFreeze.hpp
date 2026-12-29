#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "LiveTape.hpp"

namespace ao
{
struct BufferFreeze
{
  halp_meta(name, "Buffer Freeze")
  halp_meta(c_name, "avnd_bufferfreeze")
  halp_meta(category, "Audio/Effects/Rhythm")
  halp_meta(author, "ossia score")
  halp_meta(
      description,
      "Hold a recent loop and play it forwards or backwards at a variable rate")
  halp_meta(uuid, "ac24e9db-4078-4fed-b414-24850dbf4146")

  struct ins
  {
    rhythm::Audio audio{};
    rhythm::Active active;
    halp::time_chooser<"Time", halp::range{0.001, 8., 0.5}, halp::bar_sync::pulse> time;
    halp::hslider_f32<"Speed", halp::range{-4., 4., 1.}> speed;
    rhythm::Mix mix;
    rhythm::Trigger trigger;
    rhythm::TriggerGrid<4> quantize;
    rhythm::Fade fade;
    struct : halp::accurate<halp::toggle<"Freeze", halp::default_on_toggle>>
    {
      halp_meta(
          description,
          "Capture and loop audio while Active. Turn Freeze off to release the loop "
          "and listen to the live input. Trigger restarts this loop. Bypass keeps the "
          "source.")
    } hold;
    struct
    {
      halp__enum("Source", Previous, Previous, Attack)
    } capture;
    halp::hslider_f32<"Start", halp::range{0., 1., 0.}> start;
    halp::hslider_f32<"End", halp::range{0., 1., 1.}> end;
    halp::hslider_f32<"Overdub", halp::range{0., 1., 0.}> overdub;
    halp::hslider_f32<"Feedback", halp::range{0., 1., 1.}> feedback;
    rhythm::Scope scope;
  } inputs;
  struct
  {
    rhythm::Output audio{};
    halp::val_port<"Position", float> position;
    halp::val_port<"Speed", float> speed;
    halp::timed_callback<"Repeat"> repeat;
    halp::timed_callback<"Capture"> capture;
    halp::val_port<"Frozen", bool> frozen;
    halp::val_port<"Capacity", float> capacity;
  } outputs;
  std::function<void(rhythm::Preview)> send_message;
  struct ui
  {
    halp_meta(name, "Main")
    halp_meta(background, halp::colors::background_dark)
    halp_meta(layout, halp::layouts::vbox)
    using bus = rhythm::PreviewBus<ui>;
    halp::custom_multi_control<rhythm::WindowEdit, &ins::start, &ins::end> display;
    void stop() { display.show({}); }
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      rhythm::PlaySection<ins> play;
      struct
      {
        halp_meta(layout, halp::layouts::section)
        halp_meta(background, halp::colors::background_mid)
        halp_meta(name, "Capture")
        struct
        {
          halp_meta(layout, halp::layouts::grid)
          halp_meta(columns, 1)
          halp_meta(alignment, halp::alignments::left)
          halp_meta(spacing, 6)
          halp::control<&ins::hold> hold;
          halp::control<&ins::capture, rhythm::menu> capture;
          halp::control<&ins::time> time;
        } grid;
      } capture;
      struct
      {
        halp_meta(layout, halp::layouts::section)
        halp_meta(background, halp::colors::background_mid)
        halp_meta(name, "Loop")
        struct
        {
          halp_meta(layout, halp::layouts::grid)
          halp_meta(columns, 2)
          halp_meta(alignment, halp::alignments::left)
          halp_meta(spacing, 6)
          halp::control<&ins::start, rhythm::compact> start;
          halp::control<&ins::end, rhythm::compact> end;
          halp::control<&ins::speed, rhythm::compact> speed;
        } grid;
      } loop;
      struct
      {
        halp_meta(layout, halp::layouts::section)
        halp_meta(background, halp::colors::background_mid)
        halp_meta(name, "Record")
        struct
        {
          halp_meta(layout, halp::layouts::grid)
          halp_meta(columns, 1)
          halp_meta(alignment, halp::alignments::left)
          halp_meta(spacing, 6)
          halp::control<&ins::overdub, rhythm::compact> overdub;
          halp::control<&ins::feedback, rhythm::compact> feedback;
        } grid;
      } record;
      rhythm::OutputSection<ins> output;
    } controls;
  };

  rhythm::LiveTape tape;
  void prepare(halp::setup setup) { tape.prepare(setup, 1); }

  rhythm::LoopFade seam;
  double position{}, previous{}, velocity{};
  bool wrapped{};
  int age{}, first{}, last{};
  rhythm::Slice slice;
  void reset() noexcept
  {
    if(!tape.held || !tape.playback.frozen || tape.playback.discontinuity)
      slice = {};
    first = last = -1;
    age = 0;
    wrapped = false;
    seam = {};
  }

  using tick = halp::tick_musical;
  void operator()(const tick& t) noexcept
  {
    const double speed = halp::safe_isfinite(inputs.speed.value)
                             ? std::clamp(inputs.speed.value, -4.f, 4.f)
                             : 0.;
    tape.render(*this, t, [&](int i, auto emit) {
      const bool hold = tape.playback.frozen;
      outputs.frozen.value = hold && tape.held;
      if(!hold
         || (inputs.capture.value == inputs.capture.Attack
             && age < tape.length(inputs.time) && !slice.size))
      {
        outputs.frozen.value = false;
        if(hold)
          ++age;
        else
          age = 0;
        emit(inputs.audio[i]);
        return;
      }
      const bool fresh = !slice.size;
      if(fresh)
      {
        if(!tape.capture(slice, inputs.time, inputs.audio, i, emit))
          return;
        tape.held = true;
        outputs.capture(i);
        outputs.frozen.value = true;
      }
      const int a = int(rhythm::bounded(inputs.start, 0., 1.) * slice.size);
      const int b = int(rhythm::bounded(inputs.end, 0., 1., 1.) * slice.size);
      const int lo = std::min({a, b, slice.size - 1}),
                hi = std::max(lo + 1, std::max(a, b));
      const int size = hi - lo;
      const bool changed = fresh || lo != first || hi != last;
      if(changed)
      {
        first = lo;
        last = hi;
        position = speed < 0. ? size - 1. : 0.;
        wrapped = true;
      }
      const rhythm::Slice loop{(slice.start + lo) % tape.ring, size};
      if(wrapped)
      {
        outputs.repeat(i);
        if(changed)
        {
          seam = {};
          tape.playback.jump();
        }
        else
          seam.begin(tape.playback, loop, previous, velocity);
      }
      outputs.position.value = (lo + position) / slice.size;
      outputs.speed.value = speed;
      {
        const double dry = inputs.audio[i];
        emit(speed == 0. ? 0. : seam.blend(tape, tape.read(loop, position, speed)));
        if(speed != 0. && (inputs.overdub.value || inputs.feedback.value != 1.f))
        {
          const int frame = (loop.start + int(position)) % tape.ring;
          tape.record(frame, tape.history[frame] * inputs.feedback.value + dry * inputs.overdub.value);
        }
      }
      seam.advance();
      previous = position;
      velocity = speed;
      wrapped = position + speed >= size || position + speed < 0.;
      position = rhythm::wrap(position + speed, size);
    });
  }
};
}
