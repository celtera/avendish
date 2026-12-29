#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "LiveTape.hpp"

#include <halp/midi.hpp>

#include <cstdint>
#include <optional>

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
      "Record into successive pads. The orange dot marks the recording pad. "
      "Base Slice counts back from the newest. Press at the top for a soft hit "
      "or at the bottom for full velocity.")
  halp_meta(uuid, "0c078a3c-5a02-4085-8343-3b28c1e9c557")

  static constexpr int maxPads = rhythm::Pads::count;
  struct ins
  {
    rhythm::Audio audio{};
    rhythm::Active active;
    halp::time_chooser<"Grid", halp::range{0.001, 2., 0.125}, halp::bar_sync::pulse>
        grid;
    halp::accurate<halp::spinbox_i32<"Slice", halp::range{1., double(maxPads), 1.}>> slice;
    rhythm::Mix mix;
    rhythm::Trigger trigger;
    rhythm::TriggerGrid<8> quantize;
    rhythm::Fade fade;
    rhythm::Freeze freeze;
    halp::toggle<"Reverse"> reverse;
    halp::hslider_f32<"Speed", halp::range{.25, 4., 1.}> speed;
    struct Pad : halp::accurate<halp::val_port<"Pad", std::optional<float>>>
    {
      static constexpr bool event = true;
      halp_meta(
          description,
          "Launch a pad (1–64). Fractional parts are discarded. A list addresses "
          "successive audio channels; empty slots skip a channel.")
    } pad;
    rhythm::Scope scope;
    struct : halp::accurate<halp::toggle<"Clear">>
    {
      halp_meta(
          description,
          "Empty the bank and pass live audio until released. Clear overrides Freeze.")
    } clear;
    struct : halp::spinbox_i32<"Bank Size", halp::range{1., double(maxPads), 16.}>
    {
      halp_meta(description, "Number of slices in the rolling or fixed bank, up to 32 seconds of history.")
    } bankSize;
    struct : halp::toggle<"Fixed Bank">
    {
      halp_meta(
          description,
          "Fill one bank, then keep the pads fixed. Use Clear to start a new recording.")
    } fixed;
    halp::midi_bus<"MIDI In"> midi;
    halp::toggle<"MIDI", halp::default_on_toggle> midiEnabled;
    struct : halp::spinbox_i32<"First Note", halp::range{0, 127, 36}>
    {
      halp_meta(description, "First pad note, on any MIDI channel. Notes above 127 are unavailable.")
    } firstNote;
    struct : halp::knob_f32<"Velocity", halp::range{0., 1., 0.}>
    {
      halp_meta(description, "How much MIDI velocity controls the level of the selected slice.")
    } velocity;
  } inputs;
  struct
  {
    rhythm::Output audio{};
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
    halp_meta(background, halp::colors::background_dark)
    halp_meta(layout, halp::layouts::vbox)
    struct bus
    {
      std::function<void(rhythm::PadHit)> send_message;
      void init(ui& u)
      {
        u.pads.hit = [this](rhythm::PadHit hit) { send_message(hit); };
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
    halp::custom_actions_item<rhythm::Pads> pads;
    void on_control_update()
    {
      pads.bankSize = std::clamp(controls.bank.grid.bankSize.value, 1, maxPads);
      pads.firstNote = controls.midi.enabled.value ? controls.midi.firstNote.value : -1;
      if(pads.update)
        pads.update();
    }
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      rhythm::PlaySection<ins> play;
      struct
      {
        halp_meta(layout, halp::layouts::section)
        halp_meta(background, halp::colors::background_mid)
        halp_meta(name, "Bank")
        struct
        {
          halp_meta(layout, halp::layouts::grid)
          halp_meta(columns, 2)
          halp_meta(alignment, halp::alignments::left)
          halp_meta(spacing, 6)
          halp::item<&ins::pad> pad;
          halp::item<&ins::midi> midi;
          halp::control<&ins::freeze> freeze;
          halp::control<&ins::clear> clear;
          halp::control<&ins::fixed> fixed;
          halp::control<&ins::bankSize> bankSize;
        } grid;
      } bank;
      struct
      {
        halp_meta(layout, halp::layouts::section)
        halp_meta(background, halp::colors::background_mid)
        halp_meta(name, "Slice")
        struct
        {
          halp_meta(layout, halp::layouts::grid)
          halp_meta(columns, 2)
          halp_meta(alignment, halp::alignments::left)
          halp_meta(spacing, 6)
          halp::control<&ins::grid> grid;
          halp::control<&ins::slice, halp::label_as("Base Slice")> slice;
          halp::control<&ins::reverse> reverse;
          halp::control<&ins::speed, rhythm::compact> speed;
        } grid;
      } slice;
      struct
      {
        halp_meta(layout, halp::layouts::section)
        halp_meta(background, halp::colors::background_mid)
        halp_meta(name, "MIDI")
        halp::control<&ins::midiEnabled, halp::label_as("Enable")> enabled;
        halp::control<&ins::firstNote> firstNote;
        halp::control<&ins::velocity, rhythm::compact> velocity;
      } midi;
      rhythm::OutputSection<ins> output;
    } controls;
  };

  rhythm::LiveTape tape;
  void prepare(halp::setup setup)
  {
    pressed = {};
    queued = 0;
    gain = queuedGain = 1.;
    clearing = locked = latched = false;
    tape.prepare(setup, 3, 32);
  }

  int number{1}, frame{}, length{}, selected{};
  rhythm::Slice source;
  bool copying{}, latched{};
  double cursor{}, gain{1.}, queuedGain{1.};
  rhythm::PadHit pressed;
  int last{}, queued{}, bankGrid{}, depth{};
  std::int64_t recorded{};
  bool clearing{}, locked{};
  int bank_size() const noexcept
  {
    return std::clamp(inputs.bankSize.value, 1, maxPads);
  }
  int grid_length() const noexcept
  {
    return locked ? bankGrid : tape.length(inputs.grid);
  }
  bool lock_bank() const noexcept { return locked; }
  // The slot clock advances with recording, not playback or wall time. It
  // keeps going after available saturates and across physical ring wraps.
  void advance_bank() noexcept
  {
    recorded = tape.available < tape.history.capacity ? tape.available + 1 : recorded + 1;
  }
  int writing_pad() const noexcept
  {
    if(clearing || tape.paused || tape.available < 0)
      return 0;
    if(inputs.fixed.value)
      return depth - tape.available / bankGrid;
    const int grid = grid_length();
    const int slotCount = std::min(bank_size(), tape.history.capacity / grid);
    return 1 + (recorded / grid) % slotCount;
  }
  rhythm::Slice pad_source(int grid, int pad) const noexcept
  {
    // Base Slice is a relative look-back. An explicit pad instead addresses
    // its last *complete* take, even while the next take is being written.
    if(!latched || inputs.fixed.value)
      return tape.previous(grid, pad);
    const int slotCount = std::min(bank_size(), tape.history.capacity / grid);
    const int age = 1 + (recorded / grid + slotCount - pad) % slotCount;
    return {tape.behind(age * grid + int(recorded % grid)), grid};
  }
  void process_message(rhythm::PadHit pad) noexcept
  {
    if(pad.number > 0 && pad.number <= bank_size())
      pressed = pad;
  }
  bool freeze_ready() const noexcept
  {
    const int grid = tape.length(inputs.grid);
    const int depth = std::clamp(number, 1, std::min(bank_size(), tape.history.capacity / grid));
    return tape.available >= depth * grid - 1;
  }
  void reset() noexcept
  {
    source = {};
    tape.saved = 0;
    frame = length = selected = 0;
  }

  using tick = halp::tick_musical;
  void operator()(const tick& t) noexcept
  {
    const int limit = bank_size();
    if(queued > limit)
      queued = 0;
    if(pressed.number > limit)
      pressed = {};
    const auto& events = inputs.slice.values;
    auto event = events.begin();
    if(events.empty() && (!latched || last != inputs.slice.value))
    {
      if(latched)
        selected = 0;
      latched = false;
      number = std::clamp(inputs.slice.value, 1, limit);
      gain = 1.;
    }
    if(number > limit)
    {
      number = std::clamp(inputs.slice.value, 1, limit);
      latched = false;
      selected = 0;
      gain = 1.;
    }
    last = inputs.slice.value;
    const auto& hits = inputs.pad.values;
    auto pad = hits.begin();
    int immediate{};
    double immediateGain = 1.;
    auto note = inputs.midi.begin();
    int due = t.frames;
    auto schedule = [&](int n, int i, double level = 1.) {
      queuedGain = level;
      queued = n;
      due = rhythm::gridFrame(inputs.quantize.value, t, tape.history.rate, i);
    };
    if(pressed.number)
    {
      schedule(pressed.number, 0, pressed.velocity / 127.);
      pressed = {};
    }
    else if(queued)
      schedule(queued, 0, queuedGain);
    auto launch = [&](int n, int i, double level = 1.) {
      if(inputs.scope.value == rhythm::Scope::All)
        schedule(n, i, level);
      else
      {
        immediate = n;
        immediateGain = level;
      }
    };
    const double speed = rhythm::bounded(inputs.speed.value, .25, 4., 1.)
                         * (inputs.reverse.value ? -1. : 1.);
    tape.render(*this, t, [&](int i, auto emit) {
      if(clearing)
      {
        emit(inputs.audio[i]);
        return;
      }
      const int grid = grid_length();
      outputs.available.value = std::min(locked ? depth : limit, tape.available / grid);
      const int next = std::clamp(number, 1, limit);
      if(outputs.available.value < next)
      {
        if(outputs.index.value)
          tape.playback.jump();
        outputs.index.value = 0;
        emit(inputs.audio[i]);
        return;
      }
      if(length != grid || selected != next)
      {
        selected = next;
        length = grid;
        frame = 0;
        cursor = speed < 0. ? length - 1. : 0.;
        tape.playback.jump();
        source = pad_source(grid, next);
        tape.saved = 0;
        copying = true;
      }
      outputs.index.value = selected;
      const double position = tape.loop_position(cursor, length, speed);
      outputs.position.value = position / length;
      if(frame == 0)
        outputs.repeat(i);
      // Cache one frame per tick of the first pass. The live recording keeps
      // advancing so even after a long hold another pad can pick a fresh beat.
      {
        if(copying)
          tape.preserve(source);
        // The first pass can address the source directly while the cache
        // fills. Afterward read only the cache, even when crossing a wrap.
        emit(gain * tape.read(
            copying ? source : rhythm::Slice{tape.ring, length}, position, speed));
      }
      cursor = position + speed;
      if(++frame == length)
      {
        frame = 0;
        copying = false;
      }
    }, [&](int i, bool active) {
      while(event != events.end() && event->first <= i)
      {
        number = std::clamp(event->second, 1, limit);
        gain = 1.;
        selected = 0;
        latched = false;
        ++event;
      }
      if(!active || tape.playback.discontinuity)
        queued = 0;
      while(pad != hits.end() && pad->first <= i)
      {
        const float n = pad->second.value_or(0.f);
        if(pad->first == i && halp::safe_isfinite(n) && n >= 1.f && n < limit + 1)
          launch(int(n), i);
        ++pad;
      }
      while(note != inputs.midi.end() && note->timestamp <= i)
      {
        const auto& msg = *note++;
        const auto& bytes = msg.bytes;
        if(!inputs.midiEnabled.value || msg.timestamp != i || bytes.size() != 3
           || (bytes[0] & 0xf0) != 0x90 || bytes[1] > 127 || !bytes[2] || bytes[2] > 127)
          continue;
        const int offset = int(bytes[1]) - inputs.firstNote.value;
        if(offset >= 0 && offset < limit)
          launch(1 + offset, i, std::lerp(1., bytes[2] / 127., double(inputs.velocity.value)));
      }
      const bool clear = rhythm::switched(inputs.clear, i, clearing);
      if(clear && !clearing)
        tape.playback.jump();
      clearing = clear;
      if(clearing)
      {
        locked = latched = false;
        gain = 1.;
        number = std::clamp(inputs.slice.value, 1, limit);
        queued = immediate = 0;
        tape.playback.pending = false;
        reset();
        outputs.index.value = outputs.available.value = 0;
        outputs.position.value = 0.f;
        return;
      }
      if(!inputs.fixed.value || tape.playback.discontinuity || tape.available < 0
         || (locked && depth != std::min(limit, tape.history.capacity / bankGrid)))
        locked = false;
      if(inputs.fixed.value && !locked)
      {
        bankGrid = tape.length(inputs.grid);
        depth = std::min(limit, tape.history.capacity / bankGrid);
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
        gain = immediateGain;
        immediate = selected = 0;
        latched = true;
      }
      if(queued && due == i)
      {
        number = queued;
        gain = queuedGain;
        queued = selected = 0;
        latched = true;
      }
    });
  }
};
}
