#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "VoiceControls.hpp"

#include <halp/curve.hpp>

namespace ao
{
struct VoiceSpread
{
  halp_meta(name, "Voice Spread")
  halp_meta(c_name, "avnd_voice_spread")
  halp_meta(category, "Control/Polyphony")
  halp_meta(author, "ossia score")
  halp_meta(
      description,
      "Spread a value across a list of voices. Use Relative for bounded controls, "
      "Absolute for offsets or Multiply for ratios. Count does not create audio "
      "channels.")
  halp_meta(uuid, "0d65c299-08a6-42f3-956e-9963d0cafa1f")

  using Mode = voice::Mode;
  struct ins
  {
    struct : halp::accurate_span<halp::spinbox_f32<"Value", halp::range{-1e6, 1e6, .5}>>
    {
      halp_flag(visible_when_folded);
      halp_meta(
          description,
          "Reference value. Every incoming message produces a new list at its sample "
          "position.")
    } base;
    voice::Count count;
    struct : halp::combobox_t<"Mode", Mode>
    {
      struct range
      {
        std::string_view values[22]{
            "Above",
            "Below",
            "Centered",
            "Full range",
            "Alternating",
            "Uniform",
            "Edges",
            "Center",
            "Increment",
            "Centered step",
            "Alternating step",
            "Harmonic",
            "Subharmonic",
            "Octaves up",
            "Octaves down",
            "Prime",
            "Fibonacci",
            "Geometric",
            "Random",
            "Balanced",
            "Manual",
            "Curve"};
        Mode init{};
      };
      halp_meta(
          description,
          "Centered keeps the reference at the midpoint. Full range reaches both "
          "limits. In Manual, draw offsets in the graph; the middle is zero.")
    } mode;
    halp::combobox_t<"Scale", voice::Scale> scaling;
    struct : halp::spinbox_f32<"Amount", halp::range{0., 1e6, 1.}>
    {
      halp_meta(
          description,
          "1 gives full spread. In Absolute scale, enter the distance in input units. "
          "Step and harmonic modes use 0 to 1 as depth.")
    } amount;
    halp::knob_f32<"Shape", halp::range{-1., 1., 0.}> shape;
    halp::spinbox_f32<"Min", halp::range{-1e6, 1e6, 0.}> lo;
    halp::spinbox_f32<"Max", halp::range{-1e6, 1e6, 1.}> hi;
    halp::combobox_t<"Bounds", voice::Bounds> bounds;
    struct : halp::spinbox_f32<"Snap", halp::range{0., 1e6, 0.}>
    {
      halp_meta(
          description,
          "Round to a multiple of this value before applying Bounds. Zero disables "
          "rounding.")
    } snap;
    halp::spinbox_f32<"Step", halp::range{-1e6, 1e6, 1.}> step;
    halp::spinbox_f32<"Ratio", halp::range{.001, 16., 2.}> ratio;
    halp::combobox_t<"Order", voice::Order> order;
    halp::spinbox_i32<"Rotate", halp::range{-255, 255, 1}> rotation;
    voice::Seed seed;
    struct : halp::accurate_span<halp::impulse_button<"Reroll">>
    {
      halp_meta(
          description,
          "Regenerate Random, Balanced and Shuffle. Moving Value alone preserves the "
          "distribution.")
    } reroll;
    struct : voice::Sliders<"Manual", 1>
    {
      void update(VoiceSpread& self) { self.dirty = true; }
    } manual;
    struct : halp::curve_port<"Curve">
    {
      halp_meta(
          description,
          "Horizontal position selects the voice. The midpoint is the reference value.")
      void update(VoiceSpread& self) { self.dirty = true; }
    } curve;
  } inputs;
  struct
  {
    halp::timed_callback<"Values", const voice::List&> values;
  } outputs;

  static auto
  settings(const auto& main, const auto& range, const auto& variation, const auto& order)
  {
    return voice::Settings{
        main.mode.value,      main.scaling.value,   range.bounds.value,
        order.order.value,    main.count.value,     order.rotation.value,
        order.seed.value,     main.amount.value,    variation.shape.value,
        range.lo.value,       range.hi.value,       range.snap.value,
        variation.step.value, variation.ratio.value};
  }
  static void configure(
      voice::Distribution& d, const voice::Settings& s, const voice::Bank& manual,
      auto& curve, unsigned roll)
  {
    d.configure(
        s, manual, [&](float u) { return curve.empty() ? u : curve.value_at(u); }, roll);
  }
  static void render(voice::Preview& p, const voice::Distribution& d, float x)
  {
    p.count = d.count;
    p.reference = x;
    for(int i = 0; i < d.count; ++i)
      p.values[i] = d.at(x, i);
  }

  struct Feedback
  {
    voice::Preview output;
    static_assert(voice::capacity <= 256);
    std::array<unsigned char, voice::capacity> order{};
  };

  struct ui
  {
    halp_meta(name, "Main")
    halp_meta(layout, halp::layouts::vbox)
    halp_meta(background, halp::colors::background_dark)
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      halp::control<&ins::base> base;
      halp::control<&ins::count> count;
      halp::item<&decltype(outputs)::values> values;
    } ports;
    struct
    {
      halp_meta(layout, halp::layouts::section)
      halp_meta(background, halp::colors::background_mid)
      halp_meta(name, "Output")
      halp::custom_actions_item<voice::Graph<108>> display;
    } output;
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      struct
      {
        halp_meta(layout, halp::layouts::section)
        halp_meta(name, "Distribution")
        halp_meta(background, halp::colors::background_mid)
        halp::control<&ins::mode> mode;
        struct
        {
          halp_meta(layout, halp::layouts::grid)
          halp_meta(columns, 2)
          halp::control<&ins::amount> amount;
          halp::control<&ins::shape> shape;
        } params;
      } distribution;
      struct
      {
        halp_meta(layout, halp::layouts::section)
        halp_meta(name, "Range")
        halp_meta(background, halp::colors::background_mid)
        struct
        {
          halp_meta(layout, halp::layouts::grid)
          halp_meta(columns, 2)
          struct
          {
            halp_meta(layout, halp::layouts::hbox)
            static constexpr auto condition()
            {
              return halp::enabled_when<
                  &ins::mode, Mode::Above, Mode::Below, Mode::Centered, Mode::FullRange,
                  Mode::Alternating, Mode::Edges, Mode::Center, Mode::Random,
                  Mode::Balanced, Mode::Manual, Mode::Curve>{};
            }
            halp::control<&ins::scaling> scaling;
          } scalingGroup;
          halp::control<&ins::bounds> bounds;
          halp::control<&ins::lo> lo;
          halp::control<&ins::hi> hi;
          halp::control<&ins::snap> snap;
          halp::control<&ins::ratio> ratio;
        } limits;
      } range;
      struct
      {
        halp_meta(layout, halp::layouts::section)
        halp_meta(name, "Voices")
        halp_meta(background, halp::colors::background_mid)
        halp::control<&ins::order> order;
        struct
        {
          halp_meta(layout, halp::layouts::grid)
          halp_meta(columns, 2)
          struct
          {
            halp_meta(layout, halp::layouts::hbox)
            static constexpr auto condition()
            {
              return halp::enabled_when<&ins::order, voice::Order::Rotate>{};
            }
            halp::control<&ins::rotation> rotation;
          } rotate;
          struct
          {
            halp_meta(layout, halp::layouts::hbox)
            static constexpr auto condition()
            {
              return halp::enabled_when<
                  &ins::mode, Mode::Increment, Mode::CenteredStep,
                  Mode::AlternatingStep>{};
            }
            halp::control<&ins::step> step;
          } interval;
          halp::control<&ins::seed> seed;
          halp::control<&ins::reroll> reroll;
        } params;
      } sequence;
    } controls;
    struct Source
    {
      halp_meta(layout, halp::layouts::tabs)
      halp_flag(hide_tabs);
      halp_flag(fit_current_page);
      static constexpr auto model = &ins::mode;
      struct
      {
        halp_meta(name, "Source order")
        halp_meta(layout, halp::layouts::section)
        halp_meta(background, halp::colors::background_mid)
        static constexpr auto when()
        {
          return std::array{Mode::Above,        Mode::Below,           Mode::Centered,
                            Mode::FullRange,    Mode::Alternating,     Mode::Uniform,
                            Mode::Edges,        Mode::Center,          Mode::Increment,
                            Mode::CenteredStep, Mode::AlternatingStep, Mode::Harmonic,
                            Mode::Subharmonic,  Mode::OctavesUp,       Mode::OctavesDown,
                            Mode::Prime,        Mode::Fibonacci,       Mode::Geometric,
                            Mode::Random,       Mode::Balanced};
        }
        halp::custom_actions_item<voice::Strip> graph;
      } order;
      struct
      {
        halp_meta(name, "Manual offsets")
        halp_meta(layout, halp::layouts::section)
        halp_meta(background, halp::colors::background_mid)
        static constexpr auto when() { return std::array{Mode::Manual}; }
        halp::custom_control<voice::Bars, &ins::manual> offsets;
      } manual;
      struct
      {
        halp_meta(name, "Transfer")
        halp_meta(layout, halp::layouts::vbox)
        static constexpr auto when() { return std::array{Mode::Curve}; }
        struct : halp::control<&ins::curve>
        {
          halp_meta(curve_width, 340.)
          halp_meta(curve_height, 110.)
        } curve;
      } mapping;
    } source;
    void on_control_update()
    {
      auto& main = controls.distribution;
      auto& manual = source.manual.offsets;
      const auto& limits = controls.range.limits;
      const auto& order = controls.sequence;
      const voice::Settings s{
          main.mode.value,
          limits.scalingGroup.scaling.value,
          limits.bounds.value,
          order.order.value,
          ports.count.value,
          order.params.rotate.rotation.value,
          order.params.seed.value,
          main.params.amount.value,
          main.params.shape.value,
          limits.lo.value,
          limits.hi.value,
          limits.snap.value,
          order.params.interval.step.value,
          limits.ratio.value};
      voice::Distribution d;
      configure(d, s, manual.value, source.mapping.curve.value, 0);
      voice::Preview p;
      render(p, d, float(voice::finite(ports.base.value)));
      output.display.show(p);
      manual.editable = main.mode.value == Mode::Manual;
      p.reference = .5f;
      p.values = manual.value;
      manual.show(p);
      show_order(d.count, d.order);
    }
    void show_order(int count, const auto& indices)
    {
      voice::Preview p;
      p.count = count;
      for(int i = 0; i < count; ++i)
        p.values[i] = indices[i] + 1;
      source.order.graph.show(p);
    }
    void stop() { on_control_update(); }
    struct bus
    {
      static void process_message(ui& view, const Feedback& p)
      {
        view.output.display.show(p.output);
        view.show_order(p.output.count, p.order);
      }
    };
  };

  std::function<void(Feedback)> send_message;
  voice::List list;
  voice::Distribution distribution;
  voice::Settings previous;
  voice::Preview preview;
  unsigned roll{};
  bool dirty{true};

  void prepare()
  {
    list.reserve(voice::capacity);
    roll = 0;
    dirty = true;
  }
  void operator()()
  {
    const auto s = settings(inputs, inputs, inputs, inputs);
    if(s.seed != previous.seed)
      roll = 0;
    auto bangs = inputs.reroll.values;
    const bool manualRoll = bangs.empty() && inputs.reroll.value;
    if(manualRoll)
      ++roll;
    const bool changed = dirty || s != previous || manualRoll;
    if(changed)
    {
      configure(distribution, s, inputs.manual.value, inputs.curve.value, roll);
      list.resize(distribution.count);
      previous = s;
      dirty = false;
    }
    bool sent = false;
    const auto send = [&](float x, int frame) {
      if(!halp::safe_isfinite(x))
        return;
      render(preview, distribution, x);
      for(int i = 0; i < preview.count; ++i)
        list[i] = preview.values[i];
      outputs.values(frame, list);
      sent = true;
    };
    // A reroll at the same sample as a new value uses the new distribution
    // for that value without also emitting the previous reference.
    auto values = inputs.base.values;
    float x = values.empty() ? inputs.base.value : preview.reference;
    if(values.empty() && (changed || preview.reference != x)
       && (bangs.empty() || bangs.front().frame != 0))
      send(x, 0);
    while(!values.empty() || !bangs.empty())
    {
      if(!bangs.empty()
         && (values.empty() || bangs.front().frame <= values.front().frame))
      {
        const int frame = bangs.front().frame;
        ++roll;
        configure(distribution, s, inputs.manual.value, inputs.curve.value, roll);
        bangs = bangs.subspan(1);
        if(values.empty() || frame != values.front().frame)
          send(x, frame);
      }
      else
      {
        x = values.front().value;
        send(x, values.front().frame);
        values = values.subspan(1);
      }
    }
    if(sent && send_message)
    {
      Feedback feedback{preview};
      std::copy_n(distribution.order.begin(), preview.count, feedback.order.begin());
      send_message(feedback);
    }
  }
};
}
