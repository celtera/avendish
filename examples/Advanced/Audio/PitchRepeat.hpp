#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "LiveTape.hpp"

namespace ao
{
struct PitchRepeat
{
  halp_meta(name, "Pitch Repeat")
  halp_meta(c_name, "avnd_pitchrepeat")
  halp_meta(category, "Audio/Effects/Rhythm")
  halp_meta(author, "ossia score")
  halp_meta(description, "Repeat a fresh attack with successive semitone transpositions")
  halp_meta(uuid, "04afc469-8965-4bd9-8d33-fbab780dad76")

  struct ins
  {
    rhythm::Audio audio;
    rhythm::Active active;
    halp::time_chooser<"Time", halp::range{0.001, 4., 0.125}, halp::bar_sync::pulse>
        time;
    halp::hslider_f32<"Semitones", halp::range{-24., 24., 3.}> semitones;
    halp::spinbox_i32<"Steps", halp::range{1., 16., 4.}> steps;
    rhythm::Mix mix;
    rhythm::Trigger trigger;
    rhythm::TriggerGrid<8> quantize;
    rhythm::Fade fade;
    rhythm::Capture capture;
    rhythm::Repeats repeats;
    struct : halp::time_chooser<"Period", halp::range{0., 4., 0.}>
    {
      halp_meta(
          description,
          "Zero follows Time. Otherwise the interval between repeats is independent of "
          "the capture duration.")
    } period;
    halp::hslider_f32<"Decay", halp::range{0., 1., 0.}> decay;
    halp::toggle<"Pattern"> pattern;
    struct Notes : rhythm::Pattern<"Notes", 16>
    {
      halp_meta(
          description,
          "One transposition per repeat: centre is unison, edges are two octaves down "
          "and up")
      constexpr Notes() { value.fill(.5f); }
    } notes;
    rhythm::Scope scope;
    rhythm::Scale scale;
  } inputs;
  struct
  {
    halp::mimic_audio_bus<"Output", &ins::audio> audio;
    halp::val_port<"Position", float> position;
    halp::val_port<"Index", int> index;
    halp::timed_callback<"Repeat"> repeat;
    halp::timed_callback<"Capture"> capture;
    halp::timed_callback<"Finished"> finished;
    halp::val_port<"Capacity", float> capacity;
  } outputs;
  std::function<void(rhythm::Preview)> send_message;
  struct ui
  {
    halp_meta(name, "Main")
    halp_meta(layout, halp::layouts::vbox)
    using bus = rhythm::PreviewBus<ui>;
    halp::custom_control<rhythm::StepEdit<16, rhythm::Steps::Pitch>, &ins::notes>
        display;
    void stop() { display.show({}); }
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      halp::control<&ins::active> active;
      halp::control<&ins::trigger> trigger;
      halp::control<&ins::time> time;
      halp::control<&ins::steps> steps;
      halp::control<&ins::mix> mix;
    } row0;
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      halp::control<&ins::capture> capture;
      halp::control<&ins::pattern> pattern;
      struct
      {
        halp_meta(layout, halp::layouts::hbox)
        static constexpr auto condition()
        {
          return halp::enabled_when<&ins::pattern, false>{};
        }
        halp::control<&ins::semitones, halp::label_as("Step (st)")> semitones;
      } relative;
      halp::control<&ins::repeats> repeats;
      halp::control<&ins::decay> decay;
    } row1;
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      halp::control<&ins::period> period;
      halp::control<&ins::scale> pitchScale;
      halp::control<&ins::quantize> quantize;
      halp::control<&ins::scope> scope;
      halp::control<&ins::fade> fade;
    } row2;
    void on_control_update()
    {
      display.enabled = row1.pattern.value;
      display.steps = std::clamp(row0.steps.value, 1, int(display.value.size()));
      if(display.update)
        display.update();
    }
  };

  static constexpr bool independent_loop = true;
  rhythm::LiveTape tape;
  void prepare(halp::setup setup) { tape.prepare(setup); }

  int frame{}, step{}, length{}, index{};
  double gain{1.};
  bool done{};
  rhythm::LoopFade seam;
  double position{}, previous{}, speed{};
  rhythm::Slice slice;
  void reset() noexcept
  {
    slice = {};
    seam = {};
    frame = step = length = index = 0;
    gain = 1.;
    done = false;
  }

  using tick = halp::tick_musical;
  void operator()(const tick& t) noexcept
  {
    tape.render(*this, t, [&](int i, int channels, auto emit) {
      if(!slice.size)
      {
        const int length = tape.length(inputs.time);
        if((inputs.capture.value == inputs.capture.Attack && frame < length)
           || tape.available < length)
        {
          ++frame;
          for(int c = 0; c < channels; ++c)
            emit(c, inputs.audio[c][i]);
          return;
        }
        slice = tape.previous(length);
        outputs.capture(i);
        frame = 0;
      }
      if(frame == 0 && !done)
      {
        if(inputs.repeats.value > 0 && index >= inputs.repeats.value)
        {
          done = true;
          tape.playback.jump();
          outputs.finished(i);
        }
        else
        {
          if(index)
            seam.begin(tape.playback, slice, previous, speed);
          else
            tape.playback.jump();
          const int count = std::clamp(inputs.steps.value, 1, 16);
          const int note = index % count;
          step = (step + 1) % count;
          const double pitch = inputs.pattern.value
                                   ? std::round(48. * (inputs.notes.value[note] - .5))
                                   : step * inputs.semitones.value;
          speed = rhythm::pitch_ratio(inputs.scale.snap(pitch));
          if(index < 1000000000)
            ++index;
          length = tape.duration(
              inputs.period.value > 0. ? inputs.period.value : inputs.time.value);
          outputs.repeat(i);
          outputs.index.value = note + 1;
          position = 0.;
          gain *= 1. - inputs.decay.value;
        }
      }
      outputs.position.value = position / slice.size;
      for(int c = 0; c < channels; ++c)
        emit(
            c, done ? inputs.audio[c][i]
                    : gain
                          * seam.blend(
                              tape, c, tape.read(slice, position, c, speed, gain)));
      if(!done)
      {
        previous = position;
        seam.advance();
        position = rhythm::wrap(position + speed, slice.size);
        if(++frame == length)
          frame = 0;
      }
    });
  }
};
}
