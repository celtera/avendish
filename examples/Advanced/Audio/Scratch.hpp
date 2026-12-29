#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "LiveTape.hpp"

namespace ao
{
struct Scratch
{
  halp_meta(name, "Scratch")
  halp_meta(c_name, "avnd_scratch")
  halp_meta(category, "Audio/Effects/Rhythm")
  halp_meta(author, "ossia score")
  halp_meta(
      description,
      "Grab a recent slice and move the playhead with Position in either direction")
  halp_meta(uuid, "29fef554-cd27-4513-947b-0147f6ed1773")

  struct ins
  {
    rhythm::Audio audio{};
    rhythm::Active active;
    halp::time_chooser<"Time", halp::range{0.001, 4., 0.25}, halp::bar_sync::pulse> time;
    halp::accurate<halp::hslider_f32<"Position", halp::range{0., 1., 0.5}>> position;
    halp::time_chooser<"Glide", halp::range{0., 1., 0.02}> glide;
    rhythm::Mix mix;
    struct : rhythm::Trigger
    {
      halp_flag(custom_launch);
      halp_meta(
          description,
          "Scrub from the centre to Position. Hold reuses the captured audio; "
          "otherwise grab a fresh slice and return to live audio after Glide.")
    } trigger;
    rhythm::TriggerGrid<8> quantize;
    rhythm::Fade fade;
    struct : halp::accurate<halp::toggle<"Touch">>
    {
      halp_meta(
          description,
          "Keep the slice between Position events. Otherwise each event scrubs for "
          "the glide duration, and releasing the waveform returns to live audio.")
    } touch;
    struct : halp::hslider_f32<"Limit", halp::range{0., 16., 0.}>
    {
      halp_meta(description, "Maximum scrub speed. Zero is unlimited.")
    } limit;
    rhythm::Scope scope;
  } inputs;
  struct
  {
    rhythm::Output audio{};
    halp::val_port<"Position", float> position;
    halp::val_port<"Speed", float> speed;
    halp::timed_callback<"Capture"> capture;
    halp::val_port<"Capacity", float> capacity;
  } outputs;

  std::function<void(rhythm::Preview)> send_message;
  struct ui
  {
    halp_meta(name, "Main")
    halp_meta(background, halp::colors::background_dark)
    halp_meta(layout, halp::layouts::vbox)
    struct bus : rhythm::PreviewBus<ui>
    {
      std::function<void(bool)> send_message;
      void init(ui& u)
      {
        u.display.grab = [this](bool on) { send_message(on); };
      }
    };
    halp::custom_control<rhythm::ScrubEdit, &ins::position> display;
    void stop() { display.show({}); }
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      rhythm::PlaySection<ins> play;
      struct
      {
        halp_meta(layout, halp::layouts::section)
        halp_meta(background, halp::colors::background_mid)
        halp_meta(name, "Scrub")
        struct
        {
          halp_meta(layout, halp::layouts::grid)
          halp_meta(columns, 2)
          halp_meta(alignment, halp::alignments::left)
          halp_meta(spacing, 6)
          halp::control<&ins::touch, halp::label_as("Hold")> touch;
          halp::control<&ins::time> time;
          halp::control<&ins::glide> glide;
          halp::control<&ins::limit, rhythm::compact> limit;
        } grid;
      } scrub;
      rhythm::OutputSection<ins> output;
    } controls;
  };

  static constexpr bool independent_loop = true;
  rhythm::LiveTape tape;
  void prepare(halp::setup setup)
  {
    grabbed = touching = false;
    hand = .5;
    reset();
    tape.prepare(setup);
  }

  double hand{.5}, parked{.5}, playhead{}, target{}, velocity{};
  int remaining{};
  bool touching{}, grabbed{}, automated{};
  void process_message(bool on) noexcept { grabbed = on; }
  rhythm::Slice slice;
  void release() noexcept
  {
    // Keep the reached position (not the requested endpoint) when a gesture
    // interrupts Glide. The next capture need not have the same duration.
    if(slice.size > 1)
      parked = playhead / (slice.size - 1);
    slice = {};
    remaining = 0;
    automated = false;
    tape.saved = 0;
  }
  void reset() noexcept
  {
    release();
    parked = outputs.position.value = .5;
  }

  using tick = halp::tick_musical;
  void operator()(const tick& t) noexcept
  {
    const auto& events = inputs.position.values;
    auto event = events.begin();
    if(events.empty())
      hand = inputs.position.value;
    const int glide = int(std::round(rhythm::frames(inputs.glide, tape.history.rate)));
    tape.render(*this, t, [&](int i, auto emit) {
      bool moved{};
      while(event != events.end() && event->first <= i)
      {
        if(halp::safe_isfinite(event->second))
        {
          hand = std::clamp<double>(event->second, 0., 1.);
          moved = true;
        }
        ++event;
      }
      touching = rhythm::switched(inputs.touch, i, touching);
      const bool held = touching || grabbed;
      if(tape.playback.triggered)
      {
        if(slice.size)
          tape.playback.jump();
        if(!held)
          release();
        parked = outputs.position.value = .5;
        if(slice.size)
          playhead = target = parked * (slice.size - 1);
        remaining = 0;
        automated = !held && hand != parked;
      }
      else if(held)
        automated = false;
      else if(moved)
        automated = hand != (slice.size > 1 ? playhead / (slice.size - 1) : parked);
      if(!held && !automated)
      {
        if(slice.size)
        {
          release();
          tape.playback.jump();
        }
        outputs.speed.value = 1.;
        emit(inputs.audio[i]);
        return;
      }
      if(!slice.size)
      {
        if(!tape.capture(slice, inputs.time, inputs.audio, i, emit))
          return;
        playhead = target = parked * (slice.size - 1);
        outputs.capture(i);
        tape.playback.jump();
      }
      const double next = std::clamp(hand, 0., 1.) * (slice.size - 1);
      if(halp::safe_isfinite(next) && next != target)
      {
        target = next;
        remaining = glide;
        if(inputs.limit.value > 0.)
          remaining = std::max(
              glide,
              int(std::ceil(
                  std::abs(target - playhead) / std::max(.01f, inputs.limit.value))));
        velocity = (target - playhead) / remaining;
        tape.playback.limit_fade(remaining);
      }
      if(remaining > 0)
      {
        if(outputs.speed.value == 0. && !tape.playback.cut && remaining > 1)
        {
          tape.playback.jump();
          tape.playback.limit_fade(remaining);
        }
        playhead = --remaining
                       ? std::clamp(playhead + velocity, 0., double(slice.size - 1))
                       : target;
        outputs.position.value = playhead / std::max(1, slice.size - 1);
        outputs.speed.value = velocity;
        emit(tape.read(slice, playhead, velocity));
        if(!remaining)
          automated = false;
      }
      else
      {
        automated = false;
        if(outputs.speed.value != 0.)
          tape.playback.jump();
        outputs.speed.value = 0.;
        // A stopped hand produces silence, not a held DC sample.
        emit(0.);
      }
    });
  }
};
}
