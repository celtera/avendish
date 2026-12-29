#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "LiveTape.hpp"
#include "SliceRandom.hpp"

namespace ao
{
struct Scatter
{
  halp_meta(name, "Scatter")
  halp_meta(c_name, "avnd_scatter")
  halp_meta(category, "Audio/Effects/Rhythm")
  halp_meta(author, "ossia score")
  halp_meta(
      description,
      "Scatter the preceding beat into pitched, reversed or repeating fragments")
  halp_meta(uuid, "e80a3d7c-817c-4ba1-9340-85a1688dc64d")

  struct ins
  {
    rhythm::Audio audio{};
    rhythm::Active active;
    halp::time_chooser<"Grid", halp::range{0.001, 4., 0.125}, halp::bar_sync::pulse>
        grid;
    halp::hslider_f32<"Chance", halp::range{0., 1., 0.75}> chance;
    halp::hslider_f32<"Repeat", halp::range{0., 1., 0.5}> repeat;
    halp::hslider_f32<"Reverse", halp::range{0., 1., 0.5}> reverse;
    halp::hslider_f32<"Pitch", halp::range{0., 1., 0.5}> pitch;
    halp::hslider_f32<"Semitones", halp::range{-24., 24., 7.}> semitones;
    halp::spinbox_i32<"Seed", halp::range{1., 65535., 1.}> seed;
    rhythm::Mix mix;
    rhythm::Trigger trigger;
    rhythm::TriggerGrid<8> quantize;
    rhythm::Fade fade;
    rhythm::Freeze freeze;
    halp::spinbox_i32<"Ratchets", halp::range{2., 16., 2.}> ratchets;
    halp::toggle<"Random Count"> randomCount;
    struct : halp::toggle<"Random Pitch">
    {
      halp_meta(
          description,
          "Use Semitones as the maximum random shift in either direction instead of a "
          "fixed shift.")
    } randomPitch;
    halp::spinbox_i32<"Pitch Grid", halp::range{1., 12., 1.}> pitchGrid;
    struct : halp::spinbox_i32<"Protect Every", halp::range{0., 16., 0.}>
    {
      halp_meta(
          description,
          "Leave every Nth step untouched, starting with the first. Zero disables "
          "protection.")
    } protect;
    rhythm::Scope scope;
    rhythm::Scale scale;
    halp::spinbox_i32<"Look Back", halp::range{1., 16., 1.}> lookBack;
    halp::hslider_f32<"Length Jitter", halp::range{0., 1., 0.}> jitter;
    rhythm::StereoSpread spread;
  } inputs;
  struct
  {
    rhythm::Output audio{};
    halp::val_port<"Position", float> position;
    halp::timed_callback<"Repeat"> repeat;
    halp::val_port<"Frozen", bool> frozen;
    halp::val_port<"Index", int> index;
    halp::val_port<"Capacity", float> capacity;
  } outputs;
  std::function<void(rhythm::Preview)> send_message;
  struct ui
  {
    halp_meta(name, "Main")
    halp_meta(background, halp::colors::background_dark)
    halp_meta(layout, halp::layouts::vbox)
    using bus = rhythm::PreviewBus<ui>;
    halp::custom_actions_item<rhythm::Display> display;
    void stop() { display.show({}); }
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      rhythm::PlaySection<ins> play;
      struct
      {
        halp_meta(layout, halp::layouts::section)
        halp_meta(background, halp::colors::background_mid)
        halp_meta(name, "Source")
        struct
        {
          halp_meta(layout, halp::layouts::grid)
          halp_meta(columns, 2)
          halp_meta(alignment, halp::alignments::left)
          halp_meta(spacing, 6)
          halp::control<&ins::freeze> freeze;
          halp::control<&ins::grid> grid;
          halp::control<&ins::lookBack> lookBack;
          halp::control<&ins::jitter, rhythm::compact> jitter;
          halp::control<&ins::protect, halp::label_as("Protect Every N")> protect;
        } grid;
      } source;
      struct
      {
        halp_meta(layout, halp::layouts::section)
        halp_meta(background, halp::colors::background_mid)
        halp_meta(name, "Chance")
        struct
        {
          halp_meta(layout, halp::layouts::grid)
          halp_meta(columns, 2)
          halp_meta(alignment, halp::alignments::left)
          halp_meta(spacing, 6)
          halp::control<
              &ins::chance,
              halp::look{
                  .label = "Scatter Chance",
                  .size = halp::control_size::compact,
                  .widget = halp::control_widget::knob}>
              chance;
          halp::control<
              &ins::repeat,
              halp::look{
                  .label = "Ratchet Chance",
                  .size = halp::control_size::compact,
                  .widget = halp::control_widget::knob}>
              repeat;
          halp::control<
              &ins::reverse,
              halp::look{
                  .label = "Reverse Chance",
                  .size = halp::control_size::compact,
                  .widget = halp::control_widget::knob}>
              reverse;
          halp::control<
              &ins::pitch,
              halp::look{
                  .label = "Pitch Chance",
                  .size = halp::control_size::compact,
                  .widget = halp::control_widget::knob}>
              pitch;
          halp::control<&ins::seed> seed;
          halp::control<&ins::spread, rhythm::compact> spread;
        } grid;
      } chance;
      struct
      {
        halp_meta(layout, halp::layouts::section)
        halp_meta(background, halp::colors::background_mid)
        halp_meta(name, "Ratchets")
        struct
        {
          halp_meta(layout, halp::layouts::grid)
          halp_meta(columns, 1)
          halp_meta(alignment, halp::alignments::left)
          halp_meta(spacing, 6)
          halp::control<&ins::ratchets> ratchets;
          halp::control<&ins::randomCount> randomCount;
        } grid;
      } ratchets;
      struct
      {
        halp_meta(layout, halp::layouts::section)
        halp_meta(background, halp::colors::background_mid)
        halp_meta(name, "Pitch")
        struct
        {
          halp_meta(layout, halp::layouts::grid)
          halp_meta(columns, 2)
          halp_meta(alignment, halp::alignments::left)
          halp_meta(spacing, 6)
          halp::control<
              &ins::semitones,
              halp::look{
                  .label = "Pitch (st)",
                  .size = halp::control_size::compact,
                  .widget = halp::control_widget::knob}>
              semitones;
          halp::control<&ins::pitchGrid, halp::label_as("Pitch Interval")> pitchGrid;
          halp::control<&ins::randomPitch> randomPitch;
          halp::control<&ins::scale, rhythm::menu> pitchScale;
        } grid;
      } pitch;
      rhythm::OutputSection<ins> output;
    } controls;
  };

  rhythm::LiveTape tape;
  void prepare(rhythm::ChannelSetup setup)
  {
    random.channel = setup.subinstance;
    tape.prepare(setup);
  }

  rhythm::SliceRandom random;
  rhythm::Slice slice;
  int seed{}, frame{}, length{}, count{}, step{};
  bool freeze_ready() const noexcept
  {
    return tape.available >= tape.length(inputs.grid) - 1;
  }
  double speed{}, position{};
  void reset() noexcept
  {
    seed = inputs.seed.value;
    random.seed(seed);
    frame = length = step = 0;
  }

  using tick = halp::tick_musical;
  void operator()(const tick& t) noexcept
  {
    if(seed != inputs.seed.value)
      reset();
    tape.render(*this, t, [&](int i, auto emit) {
      if(frame == length)
      {
        length = tape.duration(inputs.grid);
        count = 1;
        if(slice.size)
          tape.playback.jump();
        frame = 0;
        slice = {};
        const auto [chance, source, repeat, ratchets, jitter, pitchChance, shift, reverse]
            = random.step<8>(inputs.spread.value);
        const bool protect
            = inputs.protect.value > 0 && step % inputs.protect.value == 0;
        step = inputs.protect.value > 0 ? (step + 1) % inputs.protect.value : 0;
        if(!protect && tape.available >= length && chance < inputs.chance.value)
        {
          const int choices = std::min(
              tape.available / length, std::clamp(inputs.lookBack.value, 1, 16));
          slice = tape.previous(length, 1 + int(source * choices));
          if(repeat < inputs.repeat.value)
          {
            count = std::clamp(inputs.ratchets.value, 2, 16);
            if(inputs.randomCount.value)
              count = 2 + int(ratchets * (count - 1));
            count = std::min(count, length);
            slice.size = std::max(1, length / count);
          }
          if(inputs.jitter.value > 0.)
            slice.size = std::max(
                1, int(slice.size
                       * (1.
                          - rhythm::bounded(inputs.jitter, 0., 1.) * jitter)));
          double pitch = pitchChance < inputs.pitch.value ? inputs.semitones.value : 0.;
          const int grid = std::clamp(inputs.pitchGrid.value, 1, 12);
          if(inputs.randomPitch.value)
            pitch *= 2. * shift - 1.;
          pitch = inputs.scale.snap(grid * std::round(pitch / grid));
          speed = halp::safe_isfinite(pitch)
                      ? std::exp2(std::clamp(pitch, -24., 24.) / 12.)
                      : 1.;
          if(reverse < inputs.reverse.value)
            speed = -speed;
          position = speed < 0. ? slice.size - 1 : 0.;
        }
      }
      const int part = frame * count / length;
      if(!frame || (frame - 1) * count / length != part)
      {
        outputs.repeat(i);
        outputs.index.value = part + 1;
        if(slice.size)
        {
          position = speed < 0. ? slice.size - 1. : 0.;
          tape.playback.jump();
        }
      }
      if(slice.size)
        position = tape.loop_position(position, slice.size, speed);
      outputs.position.value = slice.size ? position / slice.size : double(frame) / length;
      tape.playback.limit_fade(length / count);
      emit(slice.size ? tape.read(slice, position, speed) : inputs.audio[i]);
      if(slice.size)
        position += speed;
      ++frame;
    });
  }
};
}
