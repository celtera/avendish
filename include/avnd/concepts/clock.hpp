#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later OR BSL-1.0 OR CC0-1.0 OR CC-PDCC OR 0BSD */

namespace avnd
{
/**
 * The processor publishes a clock: a member `clock_out` with a position, a
 * speed, the host time the position was true at, and whether it is valid and
 * running (see halp::clock_sample).
 */
template <typename T>
concept has_clock_output = requires(T& t) {
  t.clock_out.position;
  t.clock_out.speed;
  t.clock_out.host_ns;
  t.clock_out.valid;
  t.clock_out.running;
};
}

namespace avnd
{
//! How the host follows its clock: its own follow_settings(), or a
//! halp::follow_controls group named `interval_drive` in its inputs
template <typename T>
concept has_follow_settings
    = requires(const T& t) { t.follow_settings(); } || requires(const T& t) {
        t.inputs.interval_drive.settings();
      };

template <typename T>
auto follow_settings(const T& t) noexcept
{
  if constexpr(requires { t.follow_settings(); })
    return t.follow_settings();
  else
    return t.inputs.interval_drive.settings();
}
}
