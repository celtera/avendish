#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later OR BSL-1.0 OR CC0-1.0 OR CC-PDCC OR 0BSD */

//! The input at position `in` comes out of the output at position `out` when
//! the processor is bypassed. For one with nothing to pass: halp_flag(no_bypass)
#define halp_bypass(in, out) \
  struct bypass              \
  {                          \
    enum : int               \
    {                        \
      input = in,            \
      output = out           \
    };                       \
  }
