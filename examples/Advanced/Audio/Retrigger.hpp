#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "LiveTape.hpp"

namespace ao
{
struct Retrigger
{
  halp_meta(name, "Retrigger")
  halp_meta(c_name, "avnd_retrigger")
  halp_meta(category, "Audio/Effects/Rhythm")
  halp_meta(author, "ossia score")
  halp_meta(
      description,
      "Repeat a short slice of audio. Turn Active on to start, press Trigger to capture "
      "a new slice, or switch Freeze on to restart the same slice instead.")
  halp_meta(uuid, "cf54464a-6c2c-4255-8a72-f2691463119a")

  struct ins
  {
    rhythm::Audio audio;
    rhythm::Active active;
    halp::time_chooser<"Initial", halp::range{0.001, 8., 0.125}, halp::bar_sync::pulse>
        initial;
    halp::time_chooser<"Final", halp::range{0.001, 8., 0.125}, halp::bar_sync::pulse>
        final;
    halp::time_chooser<"Transition", halp::range{0.001, 8., 0.5}, halp::bar_sync::pulse>
        transition;
    struct : halp::hslider_f32<"Decay", halp::range{0., 1., 0.}>
    {
      halp_meta(
          description,
          "Fraction of the gain lost at each repeat. Zero keeps every repeat at full "
          "volume.")
    } decay;
    rhythm::Mix mix;
    struct : rhythm::Trigger
    {
      halp_meta(
          description,
          "While Active, press once to restart the roll. Capture selects the new audio. "
          "With Freeze on, restart the held slice instead.")
    } trigger;
    rhythm::TriggerGrid<8> quantize;
    rhythm::Fade fade;
    rhythm::Capture capture;
    struct : rhythm::Freeze
    {
      halp_meta(
          description,
          "Keep this slice across triggers and bypass. To replace it, turn Freeze off "
          "and press Trigger. To hear live input, turn Active off.")
    } freeze;
    rhythm::Curve curve;
    struct : rhythm::Repeats
    {
      halp_meta(
          description, "Number of repeats after capture. Zero repeats indefinitely.")
    } repeats;
    halp::hslider_f32<"Pitch", halp::range{-24., 24., 0.}> pitch;
    struct : halp::hslider_f32<"Pitch Step", halp::range{-12., 12., 0.}>
    {
      halp_meta(description, "Add this many semitones to each successive repeat.")
    } pitchStep;
    struct
    {
      halp__enum("Direction", Forward, Forward, Backward, Alternate)
    } direction;
    struct
    {
      halp__enum("Output", Insert, Insert, Add, Wet)
      halp_meta(
          description,
          "Insert replaces the input. Add layers repeats over it. Wet outputs only the "
          "repeats, with silence during capture and after the last repeat.")
    } routing;
    rhythm::Scope scope;
    rhythm::Scale scale;
    struct
    {
      halp__enum("Ramp", Continuous, Continuous, Stepped)
      halp_meta(
          description,
          "Stepped changes by powers of two at repeat boundaries, always ending at End "
          "Period.")
    } ramp;
    struct : halp::time_chooser<"Source Time", halp::range{0., 8., 0.}>
    {
      halp_meta(
          description,
          "Zero follows Start Period. A shorter source loops inside each repeat.")
    } sourceTime;
    halp::time_chooser<"Attack", halp::range{0., .5, 0.}> attack;
    halp::time_chooser<"Release", halp::range{0., .5, 0.}> release;
  } inputs;
  struct
  {
    halp::mimic_audio_bus<"Output", &ins::audio> audio;
    halp::val_port<"Phase", float> phase;
    halp::timed_callback<"Repeat"> repeat;
    halp::val_port<"Index", int> index;
    halp::timed_callback<"Finished"> finished;
    halp::val_port<"Capacity", float> capacity;
    halp::val_port<"Frozen", bool> frozen;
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
      halp::control<&ins::freeze> freeze;
      halp::control<&ins::mix> mix;
    } row0;
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      halp::control<&ins::capture> capture;
      halp::control<&ins::direction> direction;
      halp::control<&ins::routing> routing;
    } row1;
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      halp::control<&ins::initial, halp::label_as("Start Period")> initial;
      halp::control<&ins::final, halp::label_as("End Period")> final;
      halp::control<&ins::transition> transition;
      halp::control<&ins::curve, halp::label_as("Rate Curve")> curve;
    } row2;
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      halp::control<&ins::ramp> ramp;
      halp::control<&ins::sourceTime> sourceTime;
      halp::control<&ins::attack> attack;
      halp::control<&ins::release> release;
    } envelope;
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      halp::control<&ins::repeats> repeats;
      halp::control<&ins::decay> decay;
      halp::control<&ins::pitch, halp::label_as("Pitch (st)")> pitch;
      halp::control<&ins::pitchStep, halp::label_as("Step (st)")> pitchStep;
    } row3;
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      halp::control<&ins::scale> pitchScale;
      halp::control<&ins::quantize> quantize;
      halp::control<&ins::scope> scope;
      halp::control<&ins::fade> fade;
    } row4;
  };

  rhythm::LiveTape tape;
  rhythm::Slice slice;
  int elapsed{}, position{}, index{};
  double period{};
  double phase{}, gain{1.}, rate{1.};
  static constexpr bool independent_loop = true;
  bool done{}, previous{}, complete{};
  void prepare(halp::setup setup) { tape.prepare(setup); }
  void reset() noexcept
  {
    if(!tape.playback.frozen || tape.playback.discontinuity || tape.available < 0)
    {
      slice = {};
      previous = complete = false;
    }
    elapsed = position = 0;
    index = previous ? 1 : 0;
    phase = 0.;
    gain = 1.;
    done = false;
    rate = 1.;
  }
  bool freeze_ready() const noexcept { return previous || complete; }
  using tick = halp::tick_musical;
  void operator()(const tick& t) noexcept
  {
    const auto& p = inputs;
    auto& history = tape.history;
    const double from = rhythm::frames(p.initial, history.rate);
    const double to = rhythm::frames(p.final, history.rate);
    const double transition = rhythm::frames(p.transition, history.rate);
    const int requested = int(std::round(
        rhythm::frames(
            p.sourceTime.value > 0. ? p.sourceTime.value : p.initial.value,
            history.rate)));
    const double attack = history.rate * rhythm::bounded(p.attack, 0., .5);
    const double release = history.rate * rhythm::bounded(p.release, 0., .5);
    const double curve = rhythm::bounded(p.curve, .25, 4., 1.);
    tape.render(*this, t, [&](int i, int channels, auto emit) {
      const int captureSize = std::min(history.capacity, requested);
      if(!slice.size)
      {
        const int size = captureSize;
        if(p.capture.value == p.capture.Previous && tape.available >= size)
        {
          slice = tape.previous(size);
          previous = true;
          index = 1;
        }
        else
          slice = {tape.write, 1};
      }
      // A slowing roll may need a longer prefix than the initial repeat.
      if(!previous && !(tape.playback.frozen && freeze_ready())
         && slice.size < history.capacity)
        slice.size = std::min(slice.size + int(elapsed != 0), history.capacity);
      if(!complete && slice.size >= captureSize)
        complete = true;
      outputs.frozen.value = tape.playback.frozen && freeze_ready();
      if(!position && !done)
      {
        if(p.repeats.value > 0 && index > p.repeats.value)
        {
          done = true;
          outputs.finished(i);
          tape.playback.jump();
        }
        else if(index)
        {
          outputs.repeat(i);
          tape.playback.jump();
          rate = rhythm::pitch_ratio(
              p.scale.snap(p.pitch.value + (index - 1) * p.pitchStep.value));
        }
      }
      const int window = std::min(
          slice.size,
          p.sourceTime.value > 0. ? captureSize : std::max(position + 1, captureSize));
      double progress = std::min(1., elapsed / transition);
      if(curve != 1.)
        progress = std::pow(progress, curve);
      if(p.ramp.value == p.ramp.Stepped)
      {
        if(!position || period <= 0.)
          period
              = progress >= 1.
                    ? to
                    : std::ldexp(from, int(std::trunc(std::log2(to / from) * progress)));
      }
      else
        period = 1. / std::lerp(1. / from, 1. / to, progress);
      period = std::clamp(period, 1., double(history.capacity));
      tape.playback.limit_fade(int(period));
      double volume = gain;
      if(index && attack > 0.)
        volume *= std::min(1., position / attack);
      if(index && release > 0.)
        volume *= std::min(1., (1. - phase) * period / release);
      const bool reverse
          = index
            && (p.direction.value == p.direction.Backward
                || (p.direction.value == p.direction.Alternate && (index % 2)));
      double read = index ? rhythm::wrap(position * rate, window)
                          : std::min(position, slice.size - 1) * 1.;
      if(reverse)
        read = rhythm::wrap(window - 1. - read, window);
      outputs.phase.value = phase;
      outputs.index.value = index;
      for(int c = 0; c < channels; ++c)
      {
        const double dry = p.audio[c][i];
        double wet = done ? dry
                          : tape.read(
                                {slice.start, window}, read, c, reverse ? -rate : rate,
                                volume, p.routing.value == p.routing.Add && index)
                                * volume;
        if(p.routing.value == p.routing.Add && index && !done)
          wet += dry;
        if(p.routing.value == p.routing.Wet && (!index || done))
          wet = 0.;
        emit(c, wet);
      }
      if(done)
        return;
      phase += 1. / period;
      if(elapsed < 8 * history.rate)
        ++elapsed;
      if(++position >= history.capacity || phase >= 1. - 1e-10)
      {
        phase = std::max(0., phase - 1.);
        position = 0;
        if(index < 1000000000)
          ++index;
        gain *= 1. - p.decay.value;
      }
    });
  }
};
}
