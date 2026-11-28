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
