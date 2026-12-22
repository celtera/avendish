#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later OR BSL-1.0 OR CC0-1.0 OR CC-PDCC OR 0BSD */

#include <tuple>

//! What the input gets comes out of each of the outputs when the processor is
//! bypassed: halp_bypass(&ins::audio, &outs::audio, &outs::copy). For several
//! inputs, an std::tuple of this kind for each. For a processor with nothing to
//! pass: halp_flag(no_bypass)
#define halp_bypass(...)                \
  static constexpr auto bypass_routes() \
  {                                     \
    return std::tuple{__VA_ARGS__};     \
  }
