#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later OR BSL-1.0 OR CC0-1.0 OR CC-PDCC OR 0BSD */

#include <avnd/concepts/bypass.hpp>
#include <avnd/introspection/input.hpp>
#include <avnd/introspection/output.hpp>

#include <array>
#include <cstddef>
#include <type_traits>

namespace avnd
{
enum class bypass_kind : unsigned char
{
  unspecified, //!< The host picks the ports
  none,        //!< Nothing goes through
  routes       //!< What bypass_info::routes says
};

//! Positions in the inputs and the outputs
struct bypass_route
{
  int input{-1};
  int output{-1};

  friend constexpr bool operator==(const bypass_route&, const bypass_route&) = default;
};

template <std::size_t N>
struct bypass_info
{
  bypass_kind kind{bypass_kind::unspecified};
  std::array<bypass_route, N> routes{};
};

namespace detail
{
template <typename Class, typename Member>
std::type_identity<Class> class_of_member(Member Class::*);

//! The position among `Introspection`'s ports of the one that `Port` points to
template <typename Introspection, auto Port>
constexpr int bypass_port_index() noexcept
{
  using ports = typename Introspection::type;
  static_assert(
      std::is_same_v<typename decltype(class_of_member(Port))::type, ports>,
      "A bypass route goes from a member of the inputs to a member of the outputs");
  static_assert(
      fake_object_member_ptrs<ports>.size() == std::size_t(Introspection::size),
      "Bypass routes do not support groups of ports");
  return index_in_struct_static<Port>();
}

template <typename T>
using bypass_routes_t = decltype(T::bypass_routes());

template <typename Routes>
inline constexpr bool is_single_route = false;
template <typename Routes>
  requires(std::tuple_size_v<Routes> > 0)
inline constexpr bool is_single_route<Routes>
    = std::is_member_pointer_v<std::tuple_element_t<0, Routes>>;

template <typename T>
inline constexpr std::size_t bypass_route_count
    = is_single_route<bypass_routes_t<T>> ? 1 : std::tuple_size_v<bypass_routes_t<T>>;

template <typename T, std::size_t N>
constexpr auto bypass_route_at() noexcept
{
  if constexpr(is_single_route<bypass_routes_t<T>>)
    return T::bypass_routes();
  else
    return std::get<N>(T::bypass_routes());
}

template <typename T, std::size_t N>
inline constexpr std::size_t bypass_output_count
    = std::tuple_size_v<decltype(bypass_route_at<T, N>())> - 1;

template <typename T, std::size_t N, std::size_t Output>
constexpr bypass_route bypass_ports_at() noexcept
{
  constexpr auto in = std::get<0>(bypass_route_at<T, N>());
  constexpr auto out = std::get<Output + 1>(bypass_route_at<T, N>());
  return {
      bypass_port_index<input_introspection<T>, in>(),
      bypass_port_index<output_introspection<T>, out>()};
}

template <typename T, std::size_t N, std::size_t... Output>
constexpr void add_bypass_route(bypass_route*& to, std::index_sequence<Output...>) noexcept
{
  static_assert(sizeof...(Output) > 0, "A bypass route has an input and its outputs");
  ((*to++ = bypass_ports_at<T, N, Output>()), ...);
}

template <typename T, std::size_t... N>
constexpr auto all_bypass_routes(std::index_sequence<N...>) noexcept
{
  std::array<bypass_route, (bypass_output_count<T, N> + ... + 0)> res{};
  auto* to = res.data();
  (add_bypass_route<T, N>(to, std::make_index_sequence<bypass_output_count<T, N>>{}), ...);
  return res;
}

template <std::size_t N>
constexpr bool has_one_input_per_output(const std::array<bypass_route, N>& routes) noexcept
{
  for(std::size_t i = 0; i < N; i++)
    for(std::size_t j = i + 1; j < N; j++)
      if(routes[i].output == routes[j].output)
        return false;
  return true;
}
}

template <typename T>
constexpr auto get_bypass() noexcept
{
  static_assert(
      !(tag_no_bypass<T> && has_bypass_routes<T>),
      "A processor either has bypass routes or none");
  if constexpr(tag_no_bypass<T>)
  {
    return bypass_info<0>{.kind = bypass_kind::none};
  }
  else if constexpr(has_bypass_routes<T>)
  {
    constexpr std::size_t count = detail::bypass_route_count<T>;
    static_assert(count > 0, "A processor that passes nothing has the no_bypass flag");
    constexpr auto routes
        = detail::all_bypass_routes<T>(std::make_index_sequence<count>{});
    static_assert(
        detail::has_one_input_per_output(routes), "Two bypass routes have the same output");
    return bypass_info<routes.size()>{.kind = bypass_kind::routes, .routes = routes};
  }
  else
  {
    return bypass_info<0>{};
  }
}
}
