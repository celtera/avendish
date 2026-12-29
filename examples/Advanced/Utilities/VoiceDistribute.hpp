#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "../MidiScaler/MidiCommon/Rhythm.hpp"
#include "VoiceControls.hpp"

#include <numeric>

namespace ao
{
struct VoiceDistribute
{
  halp_meta(name, "Voice Distribute")
  halp_meta(c_name, "avnd_voice_distribute")
  halp_meta(category, "Control/Polyphony")
  halp_meta(author, "ossia score")
  halp_meta(
      description,
      "Route each message to a voice. Events holds the latest values by default. "
      "Mask identifies only the destinations of the current message.")
  halp_meta(uuid, "5ad78581-6694-40d6-ad41-2b9c9b8cb566")

  enum class Mode
  {
    RoundRobin,
    Random,
    Shuffle,
    PingPong,
    Weighted,
    Manual,
    Euclidean,
    All
  };
  struct ins
  {
    struct Input : halp::accurate_span<halp::val_port<"Input", ossia::value>>
    {
      static constexpr bool event = true;
      halp_meta(
          description,
          "One dispatch per message, including repeated values and impulses.")
    } input;
    voice::Count count;
    struct : halp::combobox_t<"Mode", Mode>
    {
      struct range
      {
        std::string_view values[8]{"Round robin", "Random", "Shuffle",   "Ping pong",
                                   "Weighted",    "Manual", "Euclidean", "All"};
        Mode init{};
      };
      halp_meta(
          description,
          "Shuffle visits each voice once per round. Euclidean distributes Hits across "
          "Count steps; rests emit only a zero mask.")
    } mode;
    struct : halp::spinbox_i32<"Voice", halp::range{1, voice::capacity, 1}>
    {
      halp_meta(description, "Manual destination, numbered from 1. Limited to Count.")
    } channel;
    halp::spinbox_i32<"Hits", halp::range{0, voice::capacity, 1}> hits;
    halp::spinbox_i32<"Rotate", halp::range{-255, 255, 0}> rotate;
    struct : voice::Sliders<"Weights", 2>
    {
      halp_meta(
          description,
          "Relative chances in Weighted mode. Zero excludes a voice; all zero mutes all "
          "voices.")
    } weights;
    voice::Seed seed;
    struct : halp::accurate_span<halp::impulse_button<"Reset">>
    {
      halp_meta(
          description,
          "Clear held values to zero and restart the seeded routing sequence.")
    } reset;
    struct : halp::toggle<"Hold", halp::default_on_toggle>
    {
      halp_meta(
          description,
          "Keep the last value of each voice, starting at zero. Turn off to leave "
          "unselected slots empty. Impulses are never held.")
    } hold;
  } inputs;
  struct
  {
    halp::timed_callback<"Events", const voice::List&> events;
    halp::timed_callback<"Mask", const voice::List&> mask;
  } outputs;

  struct ui
  {
    halp_meta(name, "Main")
    halp_meta(layout, halp::layouts::vbox)
    halp_meta(background, halp::colors::background_dark)
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      halp::item<&decltype(outputs)::events> events;
      halp::item<&decltype(outputs)::mask> mask;
    } ports;
    struct
    {
      halp_meta(layout, halp::layouts::section)
      halp_meta(background, halp::colors::background_mid)
      halp_meta(name, "Routing")
      halp::custom_actions_item<voice::Strip> strip;
    } routing;
    struct Probability
    {
      halp_meta(layout, halp::layouts::tabs)
      halp_flag(hide_tabs);
      halp_flag(fit_current_page);
      static constexpr auto model = &ins::mode;
      struct
      {
        halp_meta(name, "Route")
        halp_meta(layout, halp::layouts::vbox)
        static constexpr auto when()
        {
          return std::array{Mode::RoundRobin, Mode::Random, Mode::Shuffle, Mode::PingPong,
                            Mode::Manual, Mode::Euclidean, Mode::All};
        }
      } normal;
      struct
      {
        halp_meta(name, "Probability")
        halp_meta(layout, halp::layouts::vbox)
        static constexpr auto when() { return std::array{Mode::Weighted}; }
        halp::custom_control<voice::Bars, &ins::weights> weights;
      } weighted;
    } probability;
    struct
    {
      halp_meta(layout, halp::layouts::section)
      halp_meta(background, halp::colors::background_mid)
      halp_meta(name, "Values")
      halp::custom_actions_item<voice::Graph<108>> display;
    } output;
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      struct
      {
        halp_meta(layout, halp::layouts::section)
        halp_meta(background, halp::colors::background_mid)
        halp_meta(name, "Dispatch")
        halp::control<&ins::mode> mode;
        struct
        {
          halp_meta(layout, halp::layouts::hbox)
          halp::control<&ins::count> count;
          halp::control<&ins::hold> hold;
        } bank;
      } route;
      struct
      {
        halp_meta(layout, halp::layouts::section)
        halp_meta(background, halp::colors::background_mid)
        halp_meta(name, "Sequence")
        struct
        {
          halp_meta(layout, halp::layouts::hbox)
          struct
          {
            halp_meta(layout, halp::layouts::hbox)
            static constexpr auto condition()
            {
              return halp::enabled_when<
                  &ins::mode, Mode::Random, Mode::Shuffle, Mode::Weighted>{};
            }
            halp::control<&ins::seed> seed;
          } random;
          halp::control<&ins::reset> reset;
        } state;
        struct
        {
          halp_meta(layout, halp::layouts::hbox)
          struct
          {
            halp_meta(layout, halp::layouts::hbox)
            static constexpr auto condition()
            {
              return halp::enabled_when<&ins::mode, Mode::Manual>{};
            }
            halp::control<&ins::channel> channel;
          } manual;
          struct
          {
            halp_meta(layout, halp::layouts::hbox)
            static constexpr auto condition()
            {
              return halp::enabled_when<&ins::mode, Mode::Euclidean>{};
            }
            halp::control<&ins::hits> hits;
            halp::control<&ins::rotate> rotate;
          } euclidean;
        } pattern;
      } sequence;
    } controls;
    void on_control_update()
    {
      auto& weights = probability.weighted.weights;
      auto& display = output.display;
      const auto& route = controls.route;
      const auto& pattern = controls.sequence.pattern;
      weights.editable = route.mode.value == Mode::Weighted;
      weights.routing = true;
      voice::Preview p;
      p.count = std::clamp(route.bank.count.value, 1, voice::capacity);
      auto values = display.preview;
      if(values.count != p.count)
      {
        std::fill(
            values.values.begin() + std::min(p.count, values.count), values.values.end(),
            0.f);
        values.count = p.count;
      }
      if(!route.bank.hold.value)
        values.values = {};
      display.show(values);
      for(int i = 0; i < p.count; ++i)
      {
        if(weights.editable)
          p.values[i] = float(voice::finite(weights.value[i]));
        else if(route.mode.value == Mode::Euclidean)
          p.values[i] = mtk::euclid_hit(
              i, p.count, pattern.euclidean.hits.value,
              pattern.euclidean.rotate.value % p.count);
        else if(route.mode.value == Mode::Manual)
          p.values[i] = i == std::clamp(pattern.manual.channel.value, 1, p.count) - 1;
        else
          p.values[i] = 1.f;
      }
      weights.show(p);
      p.destination = values.destination;
      routing.strip.routing = true;
      routing.strip.show(p);
    }
    void stop()
    {
      output.display.preview = {};
      on_control_update();
    }
    struct bus
    {
      static void process_message(ui& view, const voice::Preview& p)
      {
        auto& weights = view.routing.strip;
        weights.preview.destination = p.destination;
        if(weights.update)
          weights.update();
        view.output.display.show(p);
      }
    };
  };
  std::function<void(voice::Preview)> send_message;
  voice::List events, mask, held;
  std::array<int, voice::capacity> bag{};
  std::minstd_rand random;
  Mode mode{};
  int count{}, seed{}, next{}, last{-1};

  void prepare()
  {
    held.clear();
    held.reserve(voice::capacity);
    events.reserve(voice::capacity);
    mask.reserve(voice::capacity);
    count = 0;
  }

  int select() noexcept
  {
    using enum Mode;
    switch(mode)
    {
      case RoundRobin:
        return std::exchange(next, (next + 1) % count);
      case PingPong: {
        const int i = next;
        next = (next + 1) % std::max(1, 2 * count - 2);
        return i < count ? i : 2 * count - 2 - i;
      }
      case Random:
        return (random() - random.min()) % count;
      case Shuffle: {
        if(!next)
        {
          std::iota(bag.begin(), bag.begin() + count, 0);
          voice::shuffle({bag.data(), std::size_t(count)}, random);
          if(count > 1 && bag[0] == last)
            std::swap(bag[0], bag[1]);
        }
        return last = bag[std::exchange(next, (next + 1) % count)];
      }
      case Weighted: {
        const auto weight = [&](int i) {
          return std::max(0., voice::finite(inputs.weights.value[i]));
        };
        double sum = 0.;
        for(int i = 0; i < count; ++i)
          sum += weight(i);
        double target
            = sum * (random() - random.min()) / (random.max() - random.min() + 1.);
        for(int i = 0; i < count; ++i)
          if((target -= weight(i)) < 0.)
            return i;
        return -1;
      }
      case Manual:
        return std::clamp(inputs.channel.value, 1, count) - 1;
      case Euclidean: {
        const int i = std::exchange(next, (next + 1) % count);
        return mtk::euclid_hit(i, count, inputs.hits.value, inputs.rotate.value % count)
                   ? i
                   : -1;
      }
      case All:
        return 0;
    }
    return -1;
  }

  void operator()()
  {
    const int n = std::clamp(inputs.count.value, 1, voice::capacity);
    auto resets = inputs.reset.values;
    const auto restart = [&] {
      random.seed(unsigned(seed) + 1u);
      next = 0;
      last = -1;
    };
    if(n != count || mode != inputs.mode.value || seed != inputs.seed.value)
    {
      count = n;
      mode = inputs.mode.value;
      seed = inputs.seed.value;
      events.resize(n);
      mask.resize(n);
      restart();
    }

    const bool hold = inputs.hold.value;
    // Coalesce only the display. Each outlet snapshot keeps its own frame.
    bool refresh = false;
    int destination = -1;
    const auto publish = [&](int frame, const voice::List& values) {
      outputs.events(frame, values);
      refresh = true;
    };
    const auto reset = [&](int frame) {
      restart();
      refresh = true;
      destination = -1;
      if(hold)
      {
        held.assign(count, 0.f);
        publish(frame, held);
      }
    };
    if(!hold)
      held.clear();
    if(resets.empty() && inputs.reset.value)
      reset(0);
    else if(hold && held.size() != std::size_t(count))
    {
      // Preserve surviving slots across a live resize, but never resurrect
      // a removed voice. Initialisation is not a routing event.
      held.resize(count, 0.f);
      if(resets.empty() || resets.front().frame != 0)
        publish(0, held);
    }

    for(const auto& [message, frame] : inputs.input.values)
    {
      if(!message.valid())
        continue;
      while(!resets.empty() && resets.front().frame <= frame)
      {
        reset(resets.front().frame);
        resets = resets.subspan(1);
      }
      const int selected = select();
      // A held impulse would retrigger its voice on every subsequent message.
      const bool retain = hold && !message.target<ossia::impulse>();
      auto& values = retain ? held : events;
      for(int i = 0; i < count; ++i)
      {
        const bool hit = mode == Mode::All || selected == i;
        if(hit)
          values[i] = message;
        else if(!retain)
          values[i] = voice::List{};
        mask[i] = int(hit);
      }
      if(selected >= 0)
        publish(frame, values);
      outputs.mask(frame, mask);
      destination = mode == Mode::All ? voice::Preview::all : selected;
      refresh = true;
    }
    for(const auto& command : resets)
      reset(command.frame);
    if(refresh && send_message)
    {
      voice::Preview p;
      p.count = count;
      p.destination = destination;
      for(int i = 0; i < count; ++i)
      {
        if(!hold)
          p.values[i] = destination == voice::Preview::all || destination == i;
        else if(const auto* f = held[i].target<float>())
          p.values[i] = float(voice::finite(*f));
        else if(const auto* v = held[i].target<int>())
          p.values[i] = float(*v);
        else if(const auto* b = held[i].target<bool>())
          p.values[i] = *b;
        else
          p.values[i] = 1.f;
      }
      send_message(p);
    }
  }
};
}
