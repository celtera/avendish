#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <halp/controls.hpp>
#include <halp/meta.hpp>
#include <halp/midi.hpp>
#include <halp/sample_accurate_controls.hpp>
#include <libremidi/message.hpp>

#include <cstdint>
#include <span>
#include <vector>

namespace mtk
{
/**
 * Lists of raw MIDI bytes become MIDI messages. A list can hold several
 * messages, with running status, system exclusive messages from F0 to F7, and
 * system common and real-time messages. A message missing data bytes, data
 * bytes with no status, and a system exclusive message with no end are
 * dropped; a list with a value outside 0 - 255 is dropped whole.
 *
 * When more lists come in one tick than can be kept, every note is ended before
 * the latest list.
 */
struct ArrayToMidi
{
  halp_meta(name, "Array to MIDI")
  halp_meta(c_name, "array_to_midi")
  halp_meta(category, "Midi/Control")
  halp_meta(author, "ossia score")
  halp_meta(description, "Turns lists of raw MIDI bytes into MIDI messages")
  halp_meta(
      manual_url, "https://ossia.io/score-docs/processes/midi-utilities.html#array-to-midi")
  halp_meta(uuid, "c678b894-aea0-42b1-91e4-55bf564152ce")

  struct ins
  {
    struct : halp::accurate_span<halp::val_port<"Bytes", std::vector<int>>>
    {
      halp_meta(
          description,
          "Byte values between 0 and 255, e.g. [144, 60, 100] for a note on. "
          "Several messages can follow each other in one list")
    } bytes;
  } inputs;

  struct
  {
    halp::midi_bus<"MIDI", libremidi::message> midi;
  } outputs;

  //! Data bytes a channel or system common status takes; -1 for SysEx.
  static constexpr int data_length(int status) noexcept
  {
    if(status < 0xF0)
      return (status & 0xE0) == 0xC0 ? 1 : 2;
    switch(status)
    {
      case 0xF0:
        return -1;
      case 0xF1:
      case 0xF3:
        return 1;
      case 0xF2:
        return 2;
      default:
        return 0;
    }
  }

  void operator()() noexcept
  {
    const auto& lists = inputs.bytes.values;
    if(inputs.bytes.dropped > 0 && !lists.empty())
    {
      // The lists missing are those before the latest one: they may have had
      // the end of a note
      for(const auto& v : lists.first(lists.size() - 1))
        parse(v.value, v.frame);
      all_notes_off(lists.back().frame);
      parse(lists.back().value, lists.back().frame);
      return;
    }
    for(const auto& v : lists)
      parse(v.value, v.frame);
  }

  void all_notes_off(int64_t frame)
  {
    // The pedals first, sustain and sostenuto: they would hold the notes
    for(int channel = 0; channel < 16; channel++)
      for(unsigned char controller : {64, 66, 123})
        push({static_cast<unsigned char>(0xB0 | channel), controller, 0}, frame);
  }

  void parse(std::span<const int> list, int64_t frame)
  {
    for(int b : list)
      if(b < 0 || b > 255)
        return;

    int running = -1;
    std::size_t i = 0;
    const std::size_t n = list.size();
    while(i < n)
    {
      int status = list[i];
      if(status < 0x80)
      {
        if(running < 0)
        {
          i++;
          continue;
        }
        status = running;
      }
      else
      {
        i++;
        if(status >= 0xF8)
        {
          push({static_cast<unsigned char>(status)}, frame);
          continue;
        }
        running = status < 0xF0 ? status : -1;
      }

      const int len = data_length(status);
      if(len < 0)
      {
        std::size_t end = i;
        while(end < n && list[end] < 0x80)
          end++;
        if(end < n && list[end] == 0xF7)
        {
          std::vector<unsigned char> sysex;
          sysex.reserve(end - i + 2);
          sysex.push_back(0xF0);
          for(std::size_t k = i; k < end; k++)
            sysex.push_back(static_cast<unsigned char>(list[k]));
          sysex.push_back(0xF7);
          push_bytes(sysex, frame);
          i = end + 1;
        }
        else
        {
          i = end;
        }
        continue;
      }

      std::size_t k = 0;
      unsigned char data[2]{};
      while(k < std::size_t(len) && i + k < n && list[i + k] < 0x80)
      {
        data[k] = static_cast<unsigned char>(list[i + k]);
        k++;
      }
      i += k;
      if(k < std::size_t(len))
      {
        running = -1;
        continue;
      }
      if(len == 0)
        push({static_cast<unsigned char>(status)}, frame);
      else if(len == 1)
        push({static_cast<unsigned char>(status), data[0]}, frame);
      else
        push({static_cast<unsigned char>(status), data[0], data[1]}, frame);
    }
  }

private:
  void push(std::initializer_list<unsigned char> bytes, int64_t frame)
  {
    libremidi::message m;
    m.bytes.assign(bytes);
    m.timestamp = frame;
    outputs.midi.push_back(std::move(m));
  }

  void push_bytes(const std::vector<unsigned char>& bytes, int64_t frame)
  {
    libremidi::message m;
    m.bytes.assign(bytes.begin(), bytes.end());
    m.timestamp = frame;
    outputs.midi.push_back(std::move(m));
  }
};
}
