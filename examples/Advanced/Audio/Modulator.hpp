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
      "Internal or external stereo ring modulation with envelope-controlled frequency")
  halp_meta(uuid, "c95b3854-bce4-4386-827f-ce3afef6f115")

  struct ins
  {
    rhythm::Audio audio;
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
    halp::dynamic_audio_bus<"Carrier", double> carrier;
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
    halp::mimic_audio_bus<"Output", &ins::audio> audio;
    halp::val_port<"Phase", float> phase;
    halp::val_port<"Envelope", float> envelope;
  } outputs;

  std::function<void(rhythm::Preview)> send_message;
  int preview_in{};
  bool signal{};
  struct ui
  {
    halp_meta(name, "Main")
    halp_meta(layout, halp::layouts::vbox)
    using bus = rhythm::PreviewBus<ui>;
    halp::custom_actions_item<rhythm::Readout> display;
    void stop() { display.show({}); }
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      halp::control<&ins::active> active;
      halp::control<&ins::trigger> trigger;
      halp::control<&ins::mix> mix;
    } row0;
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      halp::control<&ins::source> source;
      struct
      {
        halp_meta(layout, halp::layouts::hbox)
        static constexpr auto condition()
        {
          return halp::enabled_when<&ins::source, 0>{};
        }
        halp::control<&ins::frequency, halp::label_as("Hz")> frequency;
      } frequencyGroup;
      struct
      {
        halp_meta(layout, halp::layouts::hbox)
        static constexpr auto condition()
        {
          return halp::enabled_when<&ins::source, 1>{};
        }
        halp::control<&ins::note, halp::label_as("Note")> note;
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
    } row1;
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      halp::control<&ins::depth> depth;
      halp::control<&ins::bias, halp::label_as("Ring to AM")> bias;
      halp::control<&ins::volume, halp::label_as("Carrier Vol")> volume;
    } row2;
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      struct
      {
        halp_meta(layout, halp::layouts::hbox)
        static constexpr auto condition()
        {
          return halp::enabled_when<&ins::source, 0, 1, 2>{};
        }
        halp::control<&ins::wave, halp::label_as("Wave")> wave;
      } waveGroup;
      struct
      {
        halp_meta(layout, halp::layouts::hbox)
        static constexpr auto condition()
        {
          return halp::enabled_when<&ins::source, 0, 1, 2>{};
        }
        halp::control<&ins::spread, halp::label_as("Spread")> spread;
      } spreadGroup;
      struct
      {
        halp_meta(layout, halp::layouts::hbox)
        static constexpr auto condition()
        {
          return halp::enabled_when<&ins::source, 0, 1, 2>{};
        }
        halp::control<&ins::start, halp::label_as("Phase")> start;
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
    } row3;
    struct
    {
      halp_meta(layout, halp::layouts::hbox)
      struct
      {
        halp_meta(layout, halp::layouts::hbox)
        static constexpr auto condition()
        {
          return halp::enabled_when<&ins::source, 0, 1, 2>{};
        }
        halp::control<&ins::fm, halp::label_as("FM Depth")> fm;
      } fmGroup;
      halp::control<&ins::attack> attack;
      halp::control<&ins::release> release;
      halp::control<&ins::quantize> quantize;
      halp::control<&ins::scope> scope;
      halp::control<&ins::fade> fade;
    } row4;
  };
  void prepare(halp::setup setup) noexcept
  {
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
    playback.render(
        inputs, outputs, t, [this] { reset(); }, [&](int i, int channels, auto emit) {
      // A linked detector keeps both carriers at the same frequency.
      double peak = 0.;
      for(int c = 0; c < channels; ++c)
        peak = std::max(peak, std::abs(inputs.audio[c][i]));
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
      const double left = oscillator(phase);
      const double right = offset == 0. ? left : oscillator(phase + offset);
      const auto& ext = inputs.carrier;
      for(int c = 0; c < channels; ++c)
      {
        const double carrier
            = inputs.source.value == inputs.source.External
                  ? (ext.samples && ext.channels > 0 ? ext.samples[c % ext.channels][i]
                                                     : 0.)
                  : (c % 2 ? right : left);
        if(inputs.source.value == inputs.source.External && carrier != 0.)
          signal = true;
        const double mod
            = std::lerp(carrier, .5 + .5 * carrier, double(inputs.bias.value));
        emit(
            c, inputs.audio[c][i] * std::lerp(1., mod, depth)
                   + inputs.volume.value * carrier);
      }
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
        p.state = (!inputs.carrier.samples || inputs.carrier.channels <= 0)
                      ? rhythm::Preview::NoCarrier
                      : rhythm::Preview::SilentCarrier;
      send_message(p);
      signal = false;
    }
  }
  double rate{}, phase{}, envelope{}, hz{-1.};
  rhythm::Playback playback;
};
}
