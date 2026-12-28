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
    rhythm::Audio audio;
    rhythm::Active active;
    halp::time_chooser<"Time", halp::range{0.001, 4., 0.25}, halp::bar_sync::pulse> time;
    halp::accurate<halp::hslider_f32<"Position", halp::range{0., 1., 0.}>> position;
    halp::time_chooser<"Glide", halp::range{0., 1., 0.02}> glide;
    rhythm::Mix mix;
    rhythm::Trigger trigger;
    rhythm::TriggerGrid<8> quantize;
    rhythm::Fade fade;
    struct : halp::accurate<halp::toggle<"Touch">>
    {
      halp_meta(
          description,
          "Hold the needle for Position automation. Otherwise drag the waveform to "
          "scratch and release to hear live audio.")
    } touch;
    struct : halp::hslider_f32<"Limit", halp::range{0., 16., 0.}>
    {
      halp_meta(description, "Maximum scrub speed. Zero is unlimited.")
    } limit;
    rhythm::Scope scope;
  } inputs;
  struct
  {
    halp::mimic_audio_bus<"Output", &ins::audio> audio;
    halp::val_port<"Position", float> position;
    halp::val_port<"Speed", float> speed;
    halp::timed_callback<"Capture"> capture;
    halp::val_port<"Capacity", float> capacity;
  } outputs;

  std::function<void(rhythm::Preview)> send_message;
  struct ui
  {
    halp_meta(name, "Main")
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
      halp::control<&ins::active> active;
      halp::control<&ins::trigger> trigger;
      halp::control<&ins::touch, halp::label_as("Hold")> touch;
      halp::control<&ins::mix> mix;
    } row0;
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      halp::control<&ins::time> time;
      halp::control<&ins::glide> glide;
      halp::control<&ins::limit> limit;
    } row1;
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      halp::control<&ins::quantize> quantize;
      halp::control<&ins::scope> scope;
      halp::control<&ins::fade> fade;
    } row2;
  };

  static constexpr bool independent_loop = true;
  rhythm::LiveTape tape;
  void prepare(halp::setup setup)
  {
    grabbed = touching = false;
    tape.prepare(setup);
  }

  double hand{}, playhead{}, target{}, velocity{};
  int remaining{};
  bool touching{}, grabbed{};
  void process_message(bool on) noexcept { grabbed = on; }
  rhythm::Slice slice;
  void reset() noexcept
  {
    slice = {};
    playhead = target = velocity = 0.;
    remaining = 0;
  }

  using tick = halp::tick_musical;
  void operator()(const tick& t) noexcept
  {
    const auto& events = inputs.position.values;
    auto event = events.begin();
    if(events.empty())
      hand = inputs.position.value;
    const int glide = int(std::round(rhythm::frames(inputs.glide, tape.history.rate)));
    tape.render(*this, t, [&](int i, int channels, auto emit) {
      while(event != events.end() && event->first <= i)
      {
        hand = event->second;
        ++event;
      }
      touching = rhythm::switched(inputs.touch, i, touching);
      if(!touching && !grabbed)
      {
        if(slice.size)
        {
          reset();
          tape.saved = 0;
          tape.playback.jump();
        }
        outputs.speed.value = 1.;
        for(int c = 0; c < channels; ++c)
          emit(c, inputs.audio[c][i]);
        return;
      }
      if(!slice.size)
      {
        if(!tape.capture(slice, inputs.time, inputs.audio, i, channels, emit))
          return;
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
      }
      if(remaining > 0)
      {
        playhead = --remaining
                       ? std::clamp(playhead + velocity, 0., double(slice.size - 1))
                       : target;
        outputs.position.value = playhead / std::max(1, slice.size - 1);
        outputs.speed.value = velocity;
        for(int c = 0; c < channels; ++c)
          emit(c, tape.read(slice, playhead, c, velocity));
      }
      else
      {
        outputs.speed.value = 0.;
        // A stopped hand produces silence, not a held DC sample.
        for(int c = 0; c < channels; ++c)
          emit(c, 0.);
      }
    });
  }
};
}
