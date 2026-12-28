#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "LiveTape.hpp"

namespace ao
{
struct Reverser
{
  halp_meta(name, "Reverser")
  halp_meta(c_name, "avnd_reverser")
  halp_meta(category, "Audio/Effects/Rhythm")
  halp_meta(author, "ossia score")
  halp_meta(
      description, "Capture the attack forwards, then ping-pong between two loop points")
  halp_meta(uuid, "1d02b186-a09b-4dd2-9012-a7f3b3eda303")

  struct ins
  {
    rhythm::Audio audio;
    rhythm::Active active;
    halp::time_chooser<"Time", halp::range{0.001, 8., 0.125}, halp::bar_sync::pulse>
        time;
    halp::hslider_f32<"Point A", halp::range{0., 1., 0.}> a;
    halp::hslider_f32<"Point B", halp::range{0., 1., 1.}> b;
    rhythm::Mix mix;
    rhythm::Trigger trigger;
    rhythm::TriggerGrid<8> quantize;
    rhythm::Fade fade;
    rhythm::Freeze freeze;
    struct
    {
      halp__enum("Mode", PingPong, PingPong, Chunks, Loop, Instant, Delay)
      halp_meta(
          description,
          "PingPong bounces. Chunks reverses successive windows. Loop records now; "
          "Instant uses history. Delay feeds reversed chunks back.")
    } mode;
    halp::hslider_f32<"Speed", halp::range{.125, 4., 1.}> speed;
    halp::hslider_f32<"Feedback", halp::range{0., .98, .4}> feedback;
    rhythm::Scope scope;
  } inputs;
  struct
  {
    halp::mimic_audio_bus<"Output", &ins::audio> audio;
    halp::val_port<"Position", float> position;
    halp::val_port<"Direction", int> direction;
    halp::timed_callback<"Repeat"> repeat;
    halp::val_port<"Capacity", float> capacity;
    halp::val_port<"Frozen", bool> frozen;
  } outputs;
  std::function<void(rhythm::Preview)> send_message;
  struct ui
  {
    halp_meta(name, "Main")
    halp_meta(layout, halp::layouts::vbox)
    using bus = rhythm::PreviewBus<ui>;
    halp::custom_multi_control<rhythm::WindowEdit, &ins::a, &ins::b> display;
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
      halp::control<&ins::mode> mode;
      halp::control<&ins::time> time;
      halp::control<&ins::speed> speed;
    } row1;
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      halp::control<&ins::a> a;
      halp::control<&ins::b> b;
      struct
      {
        halp_meta(layout, halp::layouts::hbox)
        static constexpr auto condition() { return halp::enabled_when<&ins::mode, 4>{}; }
        halp::control<&ins::feedback, halp::label_as("Feedback")> feedback;
      } feedbackGroup;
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
  rhythm::Slice slice;
  double position{};
  bool complete{}, newChunk{};
  int direction{1}, age{}, mode{-1}, recorded{};
  void prepare(halp::setup setup) { tape.prepare(setup); }
  void reset() noexcept
  {
    if(!tape.playback.frozen || tape.playback.discontinuity || tape.available < 0)
    {
      slice = {};
      complete = false;
      tape.saved = 0;
    }
    age = recorded = 0;
    direction = inputs.mode.value == inputs.mode.PingPong ? 1 : -1;
    position = direction == 1 ? 0. : slice.size - 1.;
  }
  bool freeze_ready() const noexcept { return complete; }

  using tick = halp::tick_musical;
  void operator()(const tick& t) noexcept
  {
    const auto& p = inputs;
    const double speed = rhythm::bounded(p.speed, .125, 4., 1.);
    const bool rolling = p.mode.value == p.mode.Chunks || p.mode.value == p.mode.Delay;
    const bool ping = p.mode.value == p.mode.PingPong;
    tape.render(*this, t, [&](int i, int channels, auto emit) {
      if(mode != p.mode.value)
      {
        tape.playback.jump();
        reset();
        // Switching to Chunks starts a fresh chunk at the mode change.
        newChunk = mode >= 0 && p.mode.value == p.mode.Chunks;
        mode = p.mode.value;
      }
      if(!slice.size || (rolling && !tape.playback.frozen && age >= slice.size))
      {
        const int length = tape.length(p.time);
        // Loop captures the attack; Instant, Chunks and Delay can start in preroll.
        const bool recording = (p.mode.value == p.mode.Loop || newChunk)
                               && !tape.playback.frozen && recorded < length;
        if(recording)
          ++recorded;
        if(recording || (!ping && tape.available < length))
        {
          for(int c = 0; c < channels; ++c)
            emit(c, p.audio[c][i]);
          return;
        }
        tape.saved = 0;
        newChunk = false;
        if(ping)
        {
          if(tape.playback.frozen && tape.available >= length)
          {
            slice = tape.previous(length);
            complete = true;
          }
          else
            slice = {tape.write, 1};
        }
        else
        {
          const int n
              = rolling && !tape.playback.frozen ? tape.duration(p.time) : length;
          if(tape.available < n)
          {
            for(int c = 0; c < channels; ++c)
              emit(c, p.audio[c][i]);
            return;
          }
          slice = tape.previous(n);
          position = slice.size - 1.;
          direction = -1;
          complete = true;
          tape.playback.jump();
          outputs.repeat(i);
        }
        age = 0;
      }
      if(ping && !complete)
      {
        slice.size = std::min(std::max(slice.size, age + 1), tape.history.capacity);
        complete = slice.size >= tape.length(p.time);
      }
      outputs.frozen.value = tape.playback.frozen && complete;
      const int size = !ping      ? slice.size
                       : complete ? std::min(slice.size, tape.length(p.time))
                                  : tape.length(p.time);
      const auto point
          = [&](double v) { return int(std::round(rhythm::bounded(v, 0., 1.) * size)); };
      const int a = point(p.a), b = point(p.b);
      const int first = std::min({a, b, size - 1});
      const int last = std::max(first, std::max(a, b) - 1);
      if(ping)
      {
        if(position >= last)
        {
          position = last;
          direction = -1;
        }
        if(direction < 0 && position <= first)
        {
          direction = 1;
          outputs.repeat(i);
        }
      }
      else if(position < first || position > last)
      {
        position = last;
        if(age)
        {
          tape.playback.jump();
          outputs.repeat(i);
        }
      }
      position = std::clamp(position, 0., double(slice.size - 1));
      outputs.position.value = position / std::max(1, size - 1);
      outputs.direction.value = direction;
      for(int c = 0; c < channels; ++c)
      {
        const auto wet = tape.read(slice, position, c, direction * speed);
        if(p.mode.value == p.mode.Delay && !tape.playback.frozen)
          tape.history[tape.write][c] += wet * p.feedback.value;
        emit(c, wet);
      }
      if(first != last || position < first)
        position += direction * speed;
      if(age < tape.history.capacity)
        ++age;
    });
  }
};
}
