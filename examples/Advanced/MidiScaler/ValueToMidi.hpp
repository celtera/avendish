#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <halp/controls.hpp>
#include <halp/meta.hpp>
#include <halp/midi.hpp>
#include <halp/sample_accurate_controls.hpp>
#include <libremidi/message.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace mtk
{
/**
 * A value between 0 and 1 becomes a MIDI controller (7 or 14 bits), a pitch
 * bend, a channel or polyphonic pressure, or a program change. Pitch bend is
 * centred at 0.5.
 */
struct ValueToMidi
{
  halp_meta(name, "Value to MIDI")
  halp_meta(c_name, "value_to_midi")
  halp_meta(category, "Midi/Control")
  halp_meta(author, "ossia score")
  halp_meta(
      description,
      "Turns a value between 0 and 1 into a controller, pitch bend, pressure or "
      "program change")
  halp_meta(
      manual_url, "https://ossia.io/score-docs/processes/midi-utilities.html#value-to-midi")
  halp_meta(uuid, "cf24551c-8633-4020-a4f5-dae6ef3718e0")

  enum class Kind
  {
    CC,
    CC14,
    PitchBend,
    Pressure,
    PolyPressure,
    Program
  };

  struct ins
  {
    struct : halp::accurate<halp::val_port<"Value", float>>
    {
      halp_meta(description, "Between 0 and 1. Pitch bend is centred at 0.5")
    } value;

    struct : halp::combobox_t<"Kind", Kind>
    {
      halp_meta(description, "The MIDI message the value is sent as")
      struct range
      {
        std::string_view values[6]{"CC",           "CC (14 bits)",  "Pitch bend",
                                   "Channel pressure", "Poly pressure", "Program change"};
        Kind init{Kind::CC};
      };
    } kind;

    struct : halp::spinbox_i32<"CC or note", halp::range{0, 127, 1}>
    {
      halp_meta(
          description,
          "Controller number for CC, note for poly pressure. CC (14 bits) sends its "
          "fine part on this number + 32, so it takes 0 to 31")
    } number;

    struct : halp::spinbox_i32<"Channel", halp::range{1, 16, 1}>
    {
      halp_meta(description, "MIDI channel")
    } channel;

    struct : halp::toggle<"Only changes", halp::default_on_toggle>
    {
      halp_meta(description, "Sends nothing when the MIDI value would not change")
    } only_changes;
  } inputs;

  struct
  {
    halp::midi_bus<"MIDI", libremidi::message> midi;
  } outputs;

  static int to_7bit(float v) noexcept
  {
    return std::clamp(int(std::lround(double(v) * 127.)), 0, 127);
  }

  static int to_14bit(float v) noexcept
  {
    return std::clamp(int(std::lround(double(v) * 16383.)), 0, 16383);
  }

  void operator()() noexcept
  {
    const int ch = std::clamp(inputs.channel.value, 1, 16) - 1;
    const int number = std::clamp(inputs.number.value, 0, 127);
    const auto kind = inputs.kind.value;
    const int key = (int(kind) << 12) | (ch << 8) | number;
    if(key != m_key)
    {
      m_key = key;
      m_last = -1;
    }

    for(const auto& [frame, value] : inputs.value.values)
    {
      if(!std::isfinite(value))
        continue;
      const float v = std::clamp(value, 0.f, 1.f);
      const bool wide = kind == Kind::CC14 || kind == Kind::PitchBend;
      const int out = wide ? to_14bit(v) : to_7bit(v);
      if(inputs.only_changes.value && out == m_last)
        continue;
      if(kind == Kind::CC14 && number > 31)
        continue;
      m_last = out;
      emit(kind, ch, number, out, frame);
    }
  }

private:
  void push(int64_t frame, std::initializer_list<unsigned char> bytes)
  {
    libremidi::message m;
    m.bytes.assign(bytes);
    m.timestamp = frame;
    outputs.midi.push_back(std::move(m));
  }

  void emit(Kind kind, int ch, int number, int out, int64_t frame)
  {
    const auto c = static_cast<unsigned char>(ch);
    const auto n = static_cast<unsigned char>(number);
    switch(kind)
    {
      case Kind::CC:
        push(frame, {static_cast<unsigned char>(0xB0 | c), n, static_cast<unsigned char>(out)});
        break;
      case Kind::CC14:
        push(
            frame, {static_cast<unsigned char>(0xB0 | c), n,
                    static_cast<unsigned char>(out >> 7)});
        push(
            frame, {static_cast<unsigned char>(0xB0 | c), static_cast<unsigned char>(n + 32),
                    static_cast<unsigned char>(out & 0x7F)});
        break;
      case Kind::PitchBend:
        push(
            frame, {static_cast<unsigned char>(0xE0 | c), static_cast<unsigned char>(out & 0x7F),
                    static_cast<unsigned char>(out >> 7)});
        break;
      case Kind::Pressure:
        push(frame, {static_cast<unsigned char>(0xD0 | c), static_cast<unsigned char>(out)});
        break;
      case Kind::PolyPressure:
        push(frame, {static_cast<unsigned char>(0xA0 | c), n, static_cast<unsigned char>(out)});
        break;
      case Kind::Program:
        push(frame, {static_cast<unsigned char>(0xC0 | c), static_cast<unsigned char>(out)});
        break;
    }
  }

  int m_key{-1};
  int m_last{-1};
};
}
