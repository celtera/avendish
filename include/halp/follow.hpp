#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later OR BSL-1.0 OR CC0-1.0 OR CC-PDCC OR 0BSD */

#include <halp/controls.hpp>
#include <halp/meta.hpp>

#include <string_view>

namespace halp
{
//! How a host makes its timeline follow a processor's clock_out
struct follow_settings
{
  enum mode_t : int
  {
    position_and_speed,
    speed_only,
    position_only
  };
  enum no_clock_t : int
  {
    stall,
    zero,
    keep_speed
  };
  bool drive{true};
  mode_t mode{position_and_speed};
  no_clock_t if_no_clock{stall};
  double jump_threshold{1.};
  double max_correction{0.1};
  double time_constant{1.};
  double smoothing{0.95};
  double dead_reckoning{2.};
  double estimation_window{0.1};
  double filter_strength{0.8};
  bool jam_sync{};

  bool operator==(const follow_settings&) const noexcept = default;
};

/**
 * The controls of follow_settings, as a group of inputs: a processor with a
 * clock_out declares `halp::follow_controls interval_drive;` last in its inputs.
 * A document saved before them loads with Drive interval off.
 */
struct follow_controls
{
  halp_flag(recursive_group);

  struct : halp::toggle<"Drive interval", halp::toggle_setup{.init = true}>
  {
    static constexpr bool missing_value() noexcept { return false; }
  } drive;

  struct : halp::combobox_t<"Drive mode", follow_settings::mode_t>
  {
    struct range
    {
      std::string_view values[3]{"Position and speed", "Speed", "Position"};
      follow_settings::mode_t init{follow_settings::position_and_speed};
    };
  } mode;

  struct : halp::combobox_t<"If no clock", follow_settings::no_clock_t>
  {
    struct range
    {
      std::string_view values[3]{"Stall", "Zero", "Keep speed"};
      follow_settings::no_clock_t init{follow_settings::stall};
    };
  } if_no_clock;

  halp::knob_f32<"Jump threshold", halp::range{0.001, 10., 1.}> jump_threshold;
  halp::knob_f32<"Max correction", halp::range{0., 10., 0.1}> max_correction;
  halp::knob_f32<"Time constant", halp::range{0.001, 100., 1.}> time_constant;
  halp::knob_f32<"Smoothing", halp::range{0., 1., 0.95}> smoothing;
  halp::knob_f32<"Dead reckoning", halp::range{0., 10., 2.}> dead_reckoning;
  halp::knob_f32<"Estimation window", halp::range{0.01, 2., 0.1}> estimation_window;
  halp::knob_f32<"Filter strength", halp::range{0., 1., 0.8}> filter_strength;
  halp::toggle<"Jam sync"> jam_sync;

  follow_settings settings() const noexcept
  {
    return {
        .drive = drive.value,
        .mode = mode.value,
        .if_no_clock = if_no_clock.value,
        .jump_threshold = jump_threshold.value,
        .max_correction = max_correction.value,
        .time_constant = time_constant.value,
        .smoothing = smoothing.value,
        .dead_reckoning = dead_reckoning.value,
        .estimation_window = estimation_window.value,
        .filter_strength = filter_strength.value,
        .jam_sync = jam_sync.value};
  }
};
}
