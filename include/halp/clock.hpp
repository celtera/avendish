#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later OR BSL-1.0 OR CC0-1.0 OR CC-PDCC OR 0BSD */

#include <cstdint>

namespace halp
{
/**
 * Where a clock was at a moment of the host clock. A processor that reads a
 * clock (a timecode, a beat) declares one as a member named `clock_out` and
 * fills it in operator(); a host can make the timeline follow it.
 */
struct clock_sample
{
  //! Seconds, or quarter notes if `musical`
  double position{};
  //! Position units per second while running; negative in reverse
  double speed{1.};
  //! Quarter notes per minute, for a musical clock
  double tempo{120.};
  //! When positions this far apart are the same (a bar, a beat): only the phase counts
  double wrap{};
  //! Host clock (steady_clock nanoseconds) when `position` was true: see tick_musical::host_time_ns
  int64_t host_ns{};
  bool valid{};
  bool running{};
  bool musical{};
};
}
