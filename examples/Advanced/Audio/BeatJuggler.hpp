#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "LiveTape.hpp"

namespace ao
{
struct BeatJuggler
{
  halp_meta(name, "Beat Juggler")
  halp_meta(c_name, "avnd_beatjuggler")
  halp_meta(category, "Audio/Effects/Rhythm")
  halp_meta(author, "ossia score")
  halp_meta(
      description,
      "Loop a beat from the rolling history, with slice one the most recent")
  halp_meta(uuid, "0c078a3c-5a02-4085-8343-3b28c1e9c557")

  struct ins
  {
    rhythm::Audio audio;
    rhythm::Active active;
    halp::time_chooser<"Grid", halp::range{0.001, 2., 0.125}, halp::bar_sync::pulse>
        grid;
    halp::accurate<halp::spinbox_i32<"Slice", halp::range{1., 16., 1.}>> slice;
    rhythm::Mix mix;
    rhythm::Trigger trigger;
    rhythm::TriggerGrid<8> quantize;
    rhythm::Fade fade;
    rhythm::Freeze freeze;
    halp::toggle<"Reverse"> reverse;
    halp::hslider_f32<"Speed", halp::range{.25, 4., 1.}> speed;
    rhythm::Hit<"Pad 1"> pad1;
    rhythm::Hit<"Pad 2"> pad2;
    rhythm::Hit<"Pad 3"> pad3;
    rhythm::Hit<"Pad 4"> pad4;
    rhythm::Hit<"Pad 5"> pad5;
    rhythm::Hit<"Pad 6"> pad6;
    rhythm::Hit<"Pad 7"> pad7;
    rhythm::Hit<"Pad 8"> pad8;
    rhythm::Hit<"Pad 9"> pad9;
    rhythm::Hit<"Pad 10"> pad10;
    rhythm::Hit<"Pad 11"> pad11;
    rhythm::Hit<"Pad 12"> pad12;
    rhythm::Hit<"Pad 13"> pad13;
    rhythm::Hit<"Pad 14"> pad14;
    rhythm::Hit<"Pad 15"> pad15;
    rhythm::Hit<"Pad 16"> pad16;
    rhythm::Scope scope;
    struct : halp::accurate<halp::toggle<"Clear">>
    {
      halp_meta(
          description,
          "Empty the bank and pass live audio until released. Clear overrides Freeze.")
    } clear;
    halp::spinbox_i32<"Bank Size", halp::range{1., 16., 16.}> bankSize;
    struct : halp::toggle<"Fixed Bank">
    {
      halp_meta(
          description,
          "Fill one bank, then keep the pads fixed. Use Clear to start a new recording.")
    } fixed;
  } inputs;
  struct
  {
    halp::mimic_audio_bus<"Output", &ins::audio> audio;
    halp::val_port<"Position", float> position;
    halp::val_port<"Index", int> index;
    halp::timed_callback<"Repeat"> repeat;
    halp::val_port<"Frozen", bool> frozen;
    halp::val_port<"Capacity", float> capacity;
    halp::val_port<"Available", int> available;
  } outputs;
  std::function<void(rhythm::Preview)> send_message;
  struct ui
  {
    halp_meta(name, "Main")
    halp_meta(layout, halp::layouts::vbox)
    struct bus
    {
      std::function<void(int)> send_message;
      void init(ui& u)
      {
        u.pads.hit = [this](int n) { send_message(n); };
      }
      static void process_message(ui& u, rhythm::Preview p)
      {
        u.display.show(p);
        u.pads.show(p);
      }
    };
    halp::custom_actions_item<rhythm::Display> display;
    void stop()
    {
      display.show({});
      pads.show({});
    }
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      halp::control<&ins::active> active;
      halp::control<&ins::trigger> trigger;
      halp::control<&ins::freeze> freeze;
      halp::control<&ins::mix> mix;
    } row0;
    halp::custom_actions_item<rhythm::Pads> pads;
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      halp::control<&ins::clear> clear;
      halp::control<&ins::fixed> fixed;
      halp::control<&ins::bankSize> bankSize;
    } bank;
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      halp::control<&ins::grid> grid;
      halp::control<&ins::slice, halp::label_as("Base Slice")> slice;
      halp::control<&ins::reverse> reverse;
      halp::control<&ins::speed> speed;
      halp::control<&ins::quantize> quantize;
      halp::control<&ins::scope> scope;
      halp::control<&ins::fade> fade;
    } row5;
  };

  rhythm::LiveTape tape;
  void prepare(halp::setup setup)
  {
    pressed = queued = 0;
    clearing = locked = latched = false;
    tape.prepare(setup, 3);
  }

  int number{1}, frame{}, length{}, selected{};
  rhythm::Slice source;
  bool copying{}, latched{};
  double cursor{};
  int last{}, pressed{}, queued{}, bankGrid{}, depth{};
  bool clearing{}, locked{};
  int grid_length() const noexcept
  {
    return locked ? bankGrid : tape.length(inputs.grid);
  }
  bool lock_bank() const noexcept { return locked; }
  void process_message(int pad) noexcept { pressed = std::clamp(pad, 1, 16); }
  bool freeze_ready() const noexcept
  {
    const int grid = tape.length(inputs.grid);
    const int depth = std::clamp(number, 1, std::min(16, tape.history.capacity / grid));
    return tape.available >= depth * grid - 1;
  }
  void reset() noexcept
  {
    source = {};
    frame = length = selected = 0;
  }

  using tick = halp::tick_musical;
  void operator()(const tick& t) noexcept
  {
    const auto& events = inputs.slice.values;
    auto event = events.begin();
    if(events.empty() && (!latched || last != inputs.slice.value))
      number = inputs.slice.value;
    last = inputs.slice.value;
    int nextPad = t.frames;
    int immediate{};
    int due = t.frames;
    auto schedule = [&](int n, int i) {
      queued = n;
      due = rhythm::gridFrame(inputs.quantize.value, t, tape.history.rate, i);
    };
    if(pressed)
    {
      schedule(pressed, 0);
      pressed = 0;
    }
    else if(queued)
      schedule(queued, 0);
    auto pads = [&](int i) {
      nextPad = t.frames;
      auto visit = [&](int n, const auto& pad) {
        if(i < 0 && pad.ui_impulse)
          schedule(n, 0);
        auto it = pad.values.lower_bound(i);
        if(it != pad.values.end() && it->first == i)
        {
          if(inputs.scope.value == rhythm::Scope::All)
            schedule(n, i);
          else
            immediate = n;
          ++it;
        }
        if(it != pad.values.end())
          nextPad = std::min(nextPad, int(it->first));
      };
      visit(1, inputs.pad1);
      visit(2, inputs.pad2);
      visit(3, inputs.pad3);
      visit(4, inputs.pad4);
      visit(5, inputs.pad5);
      visit(6, inputs.pad6);
      visit(7, inputs.pad7);
      visit(8, inputs.pad8);
      visit(9, inputs.pad9);
      visit(10, inputs.pad10);
      visit(11, inputs.pad11);
      visit(12, inputs.pad12);
      visit(13, inputs.pad13);
      visit(14, inputs.pad14);
      visit(15, inputs.pad15);
      visit(16, inputs.pad16);
    };
    pads(-1);
    const double speed = rhythm::bounded(inputs.speed.value, .25, 4., 1.)
                         * (inputs.reverse.value ? -1. : 1.);
    tape.render(*this, t, [&](int i, int channels, auto emit) {
      if(clearing)
      {
        for(int c = 0; c < channels; ++c)
          emit(c, inputs.audio[c][i]);
        return;
      }
      const int grid = grid_length();
      outputs.available.value = std::min(locked ? depth : 16, tape.available / grid);
      const int next = std::clamp(number, 1, 16);
      if(length != grid || selected != next)
      {
        if(outputs.available.value < next)
        {
          outputs.index.value = 0;
          for(int c = 0; c < channels; ++c)
            emit(c, inputs.audio[c][i]);
          return;
        }
        selected = next;
        length = grid;
        frame = 0;
        cursor = speed < 0. ? length - 1. : 0.;
        tape.playback.jump();
        source = tape.previous(grid, next);
        copying = true;
      }
      outputs.index.value = selected;
      outputs.position.value = cursor / length;
      if(frame == 0)
      {
        outputs.repeat(i);
        if(!copying)
          tape.playback.jump();
      }
      // Cache one frame per tick of the first pass. The live recording keeps
      // advancing so even after a long hold another pad can pick a fresh beat.
      for(int c = 0; c < channels; ++c)
      {
        auto& sample = tape.history[tape.ring + frame][c];
        if(copying)
          sample = tape.read(source, frame, c);
        // The first pass can address the source directly while the cache
        // fills. Afterward read only the cache, even when crossing a wrap.
        emit(
            c,
            tape.read(
                copying ? source : rhythm::Slice{tape.ring, length}, cursor, c, speed));
      }
      cursor = rhythm::wrap(cursor + speed, length);
      if(++frame == length)
      {
        frame = 0;
        copying = false;
      }
    }, [&](int i, bool active) {
      while(event != events.end() && event->first <= i)
      {
        number = event->second;
        selected = 0;
        latched = false;
        ++event;
      }
      if(!active || tape.playback.discontinuity)
        queued = 0;
      if(nextPad <= i)
        pads(i);
      clearing = rhythm::switched(inputs.clear, i, clearing);
      if(clearing)
      {
        locked = latched = false;
        number = inputs.slice.value;
        queued = immediate = 0;
        tape.playback.pending = false;
        reset();
        outputs.index.value = outputs.available.value = 0;
        outputs.position.value = 0.f;
        return;
      }
      if(!inputs.fixed.value || tape.playback.discontinuity || tape.available < 0)
        locked = false;
      if(inputs.fixed.value && !locked)
      {
        bankGrid = tape.length(inputs.grid);
        depth = std::clamp(
            inputs.bankSize.value, 1, std::min(16, tape.history.capacity / bankGrid));
        if(tape.available >= bankGrid * depth - 1)
        {
          locked = true;
          selected = 0;
        }
      }
      if(!active)
        queued = immediate = 0;
      if(immediate)
      {
        number = immediate;
        immediate = selected = 0;
        latched = true;
      }
      if(queued && due == i)
      {
        number = queued;
        queued = selected = 0;
        latched = true;
      }
    });
  }
};
}
