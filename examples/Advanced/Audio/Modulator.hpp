#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "Rhythm.hpp"
#include "RhythmView.hpp"

#include <numbers>

namespace ao
{
struct Modulator
{
  halp_meta(name, "Modulator")
  halp_meta(c_name, "avnd_modulator")
  halp_meta(category, "Audio/Effects/Rhythm")
  halp_meta(author, "ossia score")
  halp_meta(
      description,
      "Internal or external ring modulation with envelope-controlled frequency")
  halp_meta(uuid, "c95b3854-bce4-4386-827f-ce3afef6f115")

  enum
  {
    mono_sidechain
  };
  struct ins
  {
    rhythm::Audio audio{};
    rhythm::Active active;
    halp::log_hslider_f32<"Frequency", halp::range{0.01, 20000., 100.}> frequency;
    halp::hslider_f32<"Depth", halp::range{0., 1., 1.}> depth;
    halp::hslider_f32<"Osc Vol", halp::range{0., 1., 0.}> volume;
    halp::hslider_f32<"Spread", halp::range{-180., 180., 0.}> spread;
    halp::hslider_f32<"FM Depth", halp::range{0., 10000., 0.}> fm;
    halp::time_chooser<"Attack", halp::range{0., 1., 0.005}> attack;
    halp::time_chooser<"Release", halp::range{0., 2., 0.1}> release;
    rhythm::Mix mix;
    rhythm::Trigger trigger;
    rhythm::TriggerGrid<8> quantize;
    rhythm::Fade fade;
    halp::audio_channel<"Carrier", double> carrier{};
    struct
    {
      halp__enum("Source", Hz, Hz, Note, Sync, External)
    } source;
    struct
    {
      halp__enum("Wave", Sine, Sine, Triangle, Square, Saw)
    } wave;
    halp::hslider_f32<"Note", halp::range{0., 127., 69.}> note;
    halp::time_chooser<"Period", halp::range{.001, 8., .25}, halp::bar_sync::pulse>
        period;
    struct : halp::hslider_f32<"Bias", halp::range{0., 1., 0.}>
    {
      halp_meta(
          description,
          "Zero: bipolar ring modulation. One: unipolar amplitude modulation.")
    } bias;
    halp::hslider_f32<"Phase", halp::range{0., 1., 0.}> start;
    halp::time_chooser<"Glide", halp::range{0., 1., 0.}> glide;
    rhythm::Scope scope;
  } inputs;
  struct
  {
    rhythm::Output audio{};
    halp::val_port<"Phase", float> phase;
    halp::val_port<"Envelope", float> envelope;
  } outputs;

  std::function<void(rhythm::Preview)> send_message;
  int preview_in{};
  bool signal{};
  struct ui
  {
    halp_meta(name, "Main")
    halp_meta(background, halp::colors::background_dark)
    halp_meta(layout, halp::layouts::vbox)
    using bus = rhythm::PreviewBus<ui>;
    halp::custom_actions_item<rhythm::Readout> display;
    void stop() { display.show({}); }
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      rhythm::PlaySection<ins> play;
      struct
      {
        halp_meta(layout, halp::layouts::section)
        halp_meta(background, halp::colors::background_mid)
        halp_meta(name, "Carrier")
        struct
        {
          halp_meta(layout, halp::layouts::grid)
          halp_meta(columns, 2)
          halp_meta(alignment, halp::alignments::left)
          halp_meta(spacing, 6)
          halp::control<&ins::source, rhythm::menu> source;
          struct
          {
            halp_meta(layout, halp::layouts::hbox)
            static constexpr auto condition()
            {
              return halp::enabled_when<&ins::source, 0, 1, 2>{};
            }
            halp::control<&ins::wave, rhythm::menu> wave;
          } waveGroup;
          struct
          {
            halp_meta(layout, halp::layouts::hbox)
            static constexpr auto condition()
            {
              return halp::enabled_when<&ins::source, 0>{};
            }
            halp::control<
                &ins::frequency,
                halp::look{
                    .label = "Hz",
                    .size = halp::control_size::compact,
                    .widget = halp::control_widget::knob}>
                frequency;
          } frequencyGroup;
          struct
          {
            halp_meta(layout, halp::layouts::hbox)
            static constexpr auto condition()
            {
              return halp::enabled_when<&ins::source, 1>{};
            }
            halp::control<
                &ins::note,
                halp::look{
                    .label = "Note",
                    .size = halp::control_size::compact,
                    .widget = halp::control_widget::knob}>
                note;
          } noteGroup;
          struct
          {
            halp_meta(layout, halp::layouts::hbox)
            static constexpr auto condition()
            {
              return halp::enabled_when<&ins::source, 2>{};
            }
            halp::control<&ins::period, halp::label_as("Period")> period;
          } periodGroup;
          halp::control<
              &ins::volume,
              halp::look{
                  .label = "Carrier Vol",
                  .size = halp::control_size::compact,
                  .widget = halp::control_widget::knob}>
              volume;
        } grid;
      } carrier;
      struct
      {
        halp_meta(layout, halp::layouts::section)
        halp_meta(background, halp::colors::background_mid)
        halp_meta(name, "Modulation")
        struct
        {
          halp_meta(layout, halp::layouts::grid)
          halp_meta(columns, 3)
          halp_meta(alignment, halp::alignments::left)
          halp_meta(spacing, 6)
          halp::control<&ins::depth, rhythm::compact> depth;
          halp::control<
              &ins::bias,
              halp::look{
                  .label = "Ring to AM",
                  .size = halp::control_size::compact,
                  .widget = halp::control_widget::knob}>
              bias;
          struct
          {
            halp_meta(layout, halp::layouts::hbox)
            static constexpr auto condition()
            {
              return halp::enabled_when<&ins::source, 0, 1, 2>{};
            }
            halp::control<
                &ins::fm,
                halp::look{
                    .label = "FM Depth",
                    .size = halp::control_size::compact,
                    .widget = halp::control_widget::knob}>
                fm;
          } fmGroup;
          struct
          {
            halp_meta(layout, halp::layouts::hbox)
            static constexpr auto condition()
            {
              return halp::enabled_when<&ins::source, 0, 1, 2>{};
            }
            halp::control<
                &ins::spread,
                halp::look{
                    .label = "Spread",
                    .size = halp::control_size::compact,
                    .widget = halp::control_widget::knob}>
                spread;
          } spreadGroup;
          struct
          {
            halp_meta(layout, halp::layouts::hbox)
            static constexpr auto condition()
            {
              return halp::enabled_when<&ins::source, 0, 1, 2>{};
            }
            halp::control<
                &ins::start,
                halp::look{
                    .label = "Phase",
                    .size = halp::control_size::compact,
                    .widget = halp::control_widget::knob}>
                start;
          } startGroup;
          struct
          {
            halp_meta(layout, halp::layouts::hbox)
            static constexpr auto condition()
            {
              return halp::enabled_when<&ins::source, 0, 1, 2>{};
            }
            halp::control<&ins::glide, halp::label_as("Glide")> glide;
          } glideGroup;
        } grid;
      } modulation;
      struct
      {
        halp_meta(layout, halp::layouts::section)
        halp_meta(background, halp::colors::background_mid)
        halp_meta(name, "Envelope")
        struct
        {
          halp_meta(layout, halp::layouts::grid)
          halp_meta(columns, 1)
          halp_meta(alignment, halp::alignments::left)
          halp_meta(spacing, 6)
          halp::control<&ins::attack> attack;
          halp::control<&ins::release> release;
        } grid;
      } envelope;
      rhythm::OutputSection<ins> output;
    } controls;
  };
  bool alternate{};
  void prepare(rhythm::ChannelSetup setup) noexcept
  {
    alternate = setup.subinstance % 2;
    rate = setup.rate;
    preview_in = 0;
    signal = false;
    playback.prepare(setup.rate);
    reset();
  }

  void reset() noexcept
  {
    phase = envelope = 0.;
    hz = -1.;
  }

  static double blep(double x, double step) noexcept
  {
    if(x < step)
    {
      x /= step;
      return 2. * x - x * x - 1.;
    }
    if(x > 1. - step)
    {
      x = (x - 1.) / step;
      return x * x + 2. * x + 1.;
    }
    return 0.;
  }

  using tick = halp::tick_musical;
  void operator()(const tick& t) noexcept
  {
    constexpr double turn = 2. * std::numbers::pi;
    const auto coefficient
        = [&](double time) { return time > 0. ? -std::expm1(-1. / (time * rate)) : 1.; };
    const double attack = coefficient(inputs.attack);
    const double release = coefficient(inputs.release);
    const double offset = inputs.spread.value * (turn / 360.);
    const double depth = inputs.depth.value;
    double base = inputs.frequency.value;
    if(inputs.source.value == inputs.source.Note)
      base = 440. * std::exp2((inputs.note.value - 69.) / 12.);
    if(inputs.source.value == inputs.source.Sync)
      base = rate / rhythm::frames(inputs.period, rate);
    const double glide = coefficient(inputs.glide);
    playback.render(inputs, outputs, t, [this] { reset(); }, [&](int i, auto emit) {
      const double peak = std::abs(inputs.audio[i]);
      if(halp::safe_isfinite(peak))
        envelope += (peak - envelope) * (peak > envelope ? attack : release);
      if(hz < 0.)
        hz = base;
      hz += glide * (base - hz);
      const double step
          = rhythm::bounded((hz + envelope * inputs.fm.value) / rate, 0., .5);
      auto oscillator = [&](double x) {
        x = x / turn + inputs.start.value;
        x -= std::floor(x);
        switch(inputs.wave.value)
        {
          case decltype(inputs.wave)::Sine:
            return std::sin(turn * x);
          case decltype(inputs.wave)::Triangle:
            return 1. - 4. * std::abs(x - .5);
          case decltype(inputs.wave)::Square:
            return (x < .5 ? 1. : -1.) + blep(x, step)
                   - blep(x < .5 ? x + .5 : x - .5, step);
          case decltype(inputs.wave)::Saw:
            return 2. * x - 1. - blep(x, step);
        }
        return 0.;
      };
      const auto& ext = inputs.carrier;
      const double carrier = inputs.source.value == inputs.source.External
                                 ? (ext.channel ? ext[i] : 0.)
                                 : oscillator(phase + (alternate ? offset : 0.));
      if(inputs.source.value == inputs.source.External && carrier != 0.)
        signal = true;
      const double mod
          = std::lerp(carrier, .5 + .5 * carrier, double(inputs.bias.value));
      emit(inputs.audio[i] * std::lerp(1., mod, depth) + inputs.volume.value * carrier);
      outputs.phase.value = phase / turn;
      outputs.envelope.value = envelope;
      phase += turn * step;
      if(phase >= turn)
        phase -= turn;
    });
    if(send_message && (preview_in -= t.frames) <= 0)
    {
      preview_in = std::max(1, int(rate / 20));
      rhythm::Preview p;
      p.bypassed = !playback.active;
      if(inputs.source.value == inputs.source.External && !signal)
        p.state = (!inputs.carrier.channel) ? rhythm::Preview::NoCarrier
                                            : rhythm::Preview::SilentCarrier;
      send_message(p);
      signal = false;
    }
  }
  double rate{}, phase{}, envelope{}, hz{-1.};
  rhythm::Playback playback;
};
}
