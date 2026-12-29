#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "LiveTape.hpp"

#include <halp/curve.hpp>

#include <span>

namespace ao
{
struct TimeShaper
{
  halp_meta(name, "Time Shaper")
  halp_meta(c_name, "avnd_timeshaper")
  halp_meta(category, "Audio/Effects/Rhythm")
  halp_meta(author, "ossia score")
  halp_meta(
      description, "Draw the playback position across the preceding cycle of audio")
  halp_meta(uuid, "9b738ffb-22e5-4031-b490-e731faec6136")

  struct ins
  {
    rhythm::Audio audio{};
    rhythm::Active active;
    halp::time_chooser<"Cycle", halp::range{0.001, 8., 0.5}, halp::bar_sync::pulse>
        cycle;
    halp::curve_port<"Curve"> shape;
    halp::toggle<"Reverse"> reverse;
    rhythm::Mix mix;
    rhythm::Trigger trigger;
    rhythm::TriggerGrid<4> quantize;
    rhythm::Fade fade;
    rhythm::Freeze freeze;
    struct
    {
      halp__enum("Mapping", Position, Position, Delay, Speed)
    } mapping;
    struct : halp::time_chooser<"History", halp::range{0., 8., 0.}>
    {
      halp_meta(
          description,
          "Zero follows Cycle. Delay at zero plays live audio, or runs the frozen loop "
          "at normal speed.")
    } history;
    halp::hslider_f32<"Offset", halp::range{0., 1., 0.}> offset;
    struct : halp::toggle<"Override">
    {
      halp_meta(
          description,
          "Use the Position inlet instead of the drawn curve. Reverse still flips the "
          "value.")
    } manual;
    halp::accurate<halp::hslider_f32<"Position", halp::range{0., 1., 0.}>> position;
    rhythm::Scope scope;
    struct : halp::spinbox_i32<"Snap", halp::range{0., 64., 0.}>
    {
      halp_meta(
          description,
          "Snap dragged curve points to this many divisions per cycle. Zero is free.")
    } snap;
  } inputs;
  struct
  {
    rhythm::Output audio{};
    halp::val_port<"Position", float> position;
    halp::val_port<"Phase", float> phase;
    halp::timed_callback<"Repeat"> repeat;
    halp::val_port<"Frozen", bool> frozen;
    halp::val_port<"Capacity", float> capacity;
  } outputs;

  std::function<void(rhythm::Preview)> send_message;
  struct ui
  {
    halp_meta(name, "Main")
    halp_meta(background, halp::colors::background_dark)
    halp_meta(layout, halp::layouts::vbox)
    struct Curve : halp::control<&ins::shape>
    {
      halp_meta(curve_width, 400.)
      halp_meta(curve_height, 172.)
      rhythm::Preview peaks;
      std::function<void(
          std::span<const float>, std::span<const float>, float, float, int)>
          preview;
    } shape;
    struct bus
    {
      static void process_message(ui& view, rhythm::Preview p)
      {
        view.shape.peaks = p;
        view.on_control_update();
      }
    };
    void stop()
    {
      shape.peaks = {};
      on_control_update();
    }
    void on_control_update()
    {
      const auto& peaks = shape.peaks;
      if(shape.preview)
        shape.preview(
            peaks.view().minimum, peaks.view().maximum, peaks.active ? peaks.phase : -1.f,
            peaks.active ? peaks.cursor : -1.f, controls.timing.grid.snap.value);
    }
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      rhythm::PlaySection<ins> play;
      struct
      {
        halp_meta(layout, halp::layouts::section)
        halp_meta(background, halp::colors::background_mid)
        halp_meta(name, "Mapping")
        struct
        {
          halp_meta(layout, halp::layouts::grid)
          halp_meta(columns, 2)
          halp_meta(alignment, halp::alignments::left)
          halp_meta(spacing, 6)
          halp::control<&ins::mapping, rhythm::menu> mapping;
          halp::control<&ins::reverse> reverse;
          halp::control<&ins::manual> manual;
          struct
          {
            halp_meta(layout, halp::layouts::hbox)
            static constexpr auto condition()
            {
              return halp::enabled_when<&ins::manual, true>{};
            }
            halp::control<
                &ins::position,
                halp::look{
                    .label = "Override Value",
                    .size = halp::control_size::compact,
                    .widget = halp::control_widget::knob}>
                position;
          } positionGroup;
        } grid;
      } mapping;
      struct
      {
        halp_meta(layout, halp::layouts::section)
        halp_meta(background, halp::colors::background_mid)
        halp_meta(name, "Timing")
        struct
        {
          halp_meta(layout, halp::layouts::grid)
          halp_meta(columns, 2)
          halp_meta(alignment, halp::alignments::left)
          halp_meta(spacing, 6)
          halp::control<&ins::cycle> cycle;
          halp::control<&ins::history> history;
          halp::control<&ins::offset, rhythm::compact> offset;
          halp::control<&ins::snap> snap;
          halp::control<&ins::freeze> freeze;
        } grid;
      } timing;
      rhythm::OutputSection<ins> output;
    } controls;
  };
  rhythm::LiveTape tape;
  void prepare(halp::setup setup) { tape.prepare(setup); }

  rhythm::Slice slice;
  int frame{}, period{}, heldHead{};
  bool looping{}, wasDelay{};
  double cursor{}, last{}, hand{}, heldPosition{};
  void reset() noexcept
  {
    frame = period = heldHead = 0;
    looping = false;
    cursor = last = 0.;
    slice = {};
  }
  double window() const noexcept
  {
    return inputs.history.value > 0. ? inputs.history.value : inputs.cycle.value;
  }
  bool freeze_ready() const noexcept
  {
    return tape.available >= tape.length(window()) - 1;
  }
  using tick = halp::tick_musical;
  void operator()(const tick& t) noexcept
  {
    auto& p = inputs;
    const bool delay = p.mapping.value == p.mapping.Delay;
    const auto& events = p.position.values;
    auto event = events.begin();
    if(events.empty())
      hand = p.position.value;
    tape.render(*this, t, [&](int i, auto emit) {
      while(event != events.end() && event->first <= i)
        hand = (event++)->second;
      if(wasDelay != delay || (delay && tape.paused) != looping)
      {
        wasDelay = delay;
        looping = delay && tape.paused;
        frame = period = heldHead = 0;
        tape.playback.jump();
      }
      if(frame == period)
      {
        const int length = tape.paused ? std::min(tape.available, tape.length(window()))
                                       : tape.length(window());
        if(!delay && tape.available < length)
        {
          emit(p.audio[i]);
          return;
        }
        period = tape.duration(p.cycle);
        slice = tape.previous(length);
        frame = 0;
        cursor = 0.;
        outputs.repeat(i);
        if(!delay)
          tape.playback.jump();
      }
      double phase = double(frame) / std::max(1, period - 1);
      if(p.offset.value != 0.)
        phase = rhythm::wrap(phase + rhythm::bounded(p.offset.value, 0., 1.), 1);
      auto& shape = p.shape.value;
      const double x = p.manual.value
                           ? hand
                           : (shape.empty() ? phase : shape.value_at(float(phase)));
      double mapped = rhythm::bounded(x, 0., 1., phase);
      if(p.reverse.value)
        mapped = 1. - mapped;
      double index = mapped * std::max(0, slice.size - 1);
      if(p.mapping.value == p.mapping.Speed)
      {
        index = cursor;
        cursor = rhythm::wrap(cursor + 4. * mapped - 2., slice.size);
      }
      double speed = frame || delay ? index - last : 1.;
      last = index;
      if(std::abs(speed) > 8.)
      {
        tape.playback.jump();
        speed = delay ? 0. : 1.;
      }
      outputs.phase.value = phase;
      outputs.position.value = index / std::max(1, slice.size - 1);
      if(!delay)
        emit(tape.read(slice, index, speed));
      else if(looping)
      {
        const double next = tape.playback.cut ? rhythm::wrap(heldHead - index, slice.size)
                                              : heldPosition + 1. - speed;
        heldPosition = tape.loop_position(next, slice.size, 1. - speed);
        emit(tape.read(slice, heldPosition, 1. - speed));
        if(++heldHead >= slice.size)
          heldHead = 0;
      }
      else
        emit(tape.moving_delay(index, 1. - speed));
      ++frame;
    });
  }
};
}
