#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later OR BSL-1.0 OR CC0-1.0 OR CC-PDCC OR 0BSD */

#include <avnd/concepts/bypass.hpp>
#include <avnd/introspection/input.hpp>
#include <avnd/introspection/output.hpp>

namespace avnd
{
enum class bypass_kind : unsigned char
{
  unspecified, //!< The host picks the ports
  none,        //!< Nothing goes through
  ports        //!< From bypass_info::input to bypass_info::output
};

struct bypass_info
{
  //! Positions in the inputs and the outputs, when there are any
  int input{-1};
  int output{-1};
  bypass_kind kind{bypass_kind::unspecified};
};

template <typename T>
constexpr bypass_info get_bypass() noexcept
{
  static_assert(
      !(tag_no_bypass<T> && has_bypass_ports<T>),
      "A processor either has bypass ports or none");
  if constexpr(tag_no_bypass<T>)
  {
    return {.kind = bypass_kind::none};
  }
  else if constexpr(has_bypass_ports<T>)
  {
    constexpr int in = int(T::bypass::input);
    constexpr int out = int(T::bypass::output);
    static_assert(in >= 0 && in < int(input_introspection<T>::size), "No such input");
    static_assert(out >= 0 && out < int(output_introspection<T>::size), "No such output");
    return {in, out, bypass_kind::ports};
  }
  else
  {
    return {};
  }
}
}
