#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <avnd/common/for_nth.hpp>
#include <avnd/concepts/init.hpp>
#include <avnd/wrappers/avnd.hpp>
#include <avnd/wrappers/ranges.hpp>
#include <avnd/wrappers/widgets.hpp>
#include <cmath>
#include <halp/polyfill.hpp>

#include <string>

namespace avnd
{
// Was a lambda but turned into a function
// because MSVC:
// error C2039: 'effect': is not a member of 'examples::helpers::SpriteReader'

//! A port whose value is an optional: it may hold no value at all.
template <typename T>
concept optional_value_field = requires(T& t) { t.value; }
                               && optional_ish<std::decay_t<decltype(std::declval<T&>().value)>>;

//! Calls ctl.update(state.effect), except for a port whose optional value holds
//! nothing: that is no value to report, and an impulse button's update() is
//! its press, which must not happen at init. Decided at compile time for every
//! other port.
template <typename State, typename T>
static constexpr void update_if_holding_value(State& state, T& ctl)
{
  if constexpr(optional_value_field<T>)
  {
    if(ctl.value)
      if_possible(ctl.update(state.effect));
  }
  else
  {
    if_possible(ctl.update(state.effect));
  }
}

template <typename F, typename T>
static constexpr inline void init_controls_impl(F& state, T& ctl)
{
  if constexpr(avnd::has_range<T>)
  {
    static_constexpr auto c = avnd::get_range<T>();
    if constexpr(string_choice_parameter<T>)
    {
      // A name is already the stored value, even if not in the static list.
      if constexpr(parameter_with_values_range<T>)
      {
        using choices = string_choices<T>;
        ctl.value = choices::value(choices::index(c.init));
      }
      else
        if_possible(ctl.value = c.init);
    }
    else
    {
      if constexpr(requires { ctl.value = c.values[c.init].second; })
        ctl.value = c.values[c.init].second;
      else if constexpr(requires { ctl.value = c.values[c.init]; })
        ctl.value = c.values[c.init];
      else
        if_possible(ctl.value = c.init);
    }
  }

  update_if_holding_value(state, ctl);
}

template <typename F>
static constexpr void init_controls(F& state)
{
  if constexpr(avnd::tag_skip_init<F>)
  {
    avnd::for_each_field_ref(state.inputs, [&]<typename T>(T& ctl) {
      update_if_holding_value(state, ctl);
    });
  }
  else
  {
    avnd::for_each_field_ref(
        state.inputs, [&]<typename T>(T& ctl) { init_controls_impl(state, ctl); });
  }
}

/**
 * @brief Used to set the initial value for controls when
 * the plug-in is first loaded.
 */
template <typename F>
static constexpr void init_controls(avnd::effect_container<F>& effect)
{
  for(auto state : effect.full_state())
  {
    init_controls(state);
  }
}

/**
 * @brief Used for the case where the "host" can handle any
 * range of value: the plug-in will report the range,
 * and then we just have to clip to be safe
 */
template <typename T, typename V>
  requires(std::floating_point<V> || std::integral<V>)
static constexpr void apply_control(T& ctl, V v)
{
  if constexpr(string_choice_parameter<T>)
  {
    using choices = string_choices<T>;
    ctl.value = choices::value(choices::plain_index(v));
  }
  else
  {
    // Apply the value
    ctl.value = static_cast<decltype(T::value)>(v);

    // Clamp
    if constexpr(avnd::parameter_with_minmax_range<T>)
    {
      static_constexpr auto c = avnd::get_range<T>();
      if(ctl.value < c.min)
        ctl.value = c.min;
      else if(ctl.value > c.max)
        ctl.value = c.max;
    }
    else if constexpr(avnd::parameter_with_values_range<T>)
    {
      ctl.value = range_value<T>(closest_value_index<T>(ctl.value));
    }
  }
}

template <typename T>
static void apply_control(T& ctl, avnd::string_ish auto&& v)
{
  // Clamp in range if there's one
  if constexpr(avnd::parameter_with_values_range<T>)
  {
    static_constexpr auto range = avnd::get_range<T>();
    static_assert(std::ssize(range.values) > 0);
    int k = 0;
    for(const auto& range_v : range.values)
    {
      if(range_v == v)
      {
        if constexpr(requires { ctl.value = v; })
        {
          ctl.value = std::move(v);
        }
        else if constexpr(avnd::enum_parameter<T>)
        {
          // The enum type is the type of the .value member, matching the
          // enum_parameter concept (std::is_enum_v<decltype(T::value)>).
          // T::enum_type does not exist on halp::enum_t.
          using type = std::decay_t<decltype(ctl.value)>;
          ctl.value = static_cast<type>(k);
        }
        break;
      }
      k++;
    }
  }
  else
  {
    // Apply the value
    ctl.value = std::move(v);
  }
}

template <typename T>
static void apply_control(T& ctl, const char* v)
{
  return apply_control(ctl, std::string_view(v));
}

/**
 * @brief Used for the case where the "host" works in a fixed [0. ; 1.] range
 */
template <avnd::float_parameter T>
static constexpr auto map_control_from_01(std::floating_point auto v)
{
  if constexpr(avnd::parameter_with_minmax_range<T>)
  {
    static_constexpr auto c = avnd::get_range<T>();
    return c.min + v * (c.max - c.min);
  }
  else if constexpr(avnd::parameter_with_values_range<T>)
  {
    // Here we just map from / to the index of the value

    // [0;1] -> [0;N[
    const auto mapped = map_index_from_01<avnd::get_enum_choices_count<T>()>(v);

    // [0;N[ -> actual value
    return range_value<T>(mapped);
  }
  else
  {
    return v;
  }
}

template <avnd::int_parameter T>
static constexpr auto map_control_from_01(std::floating_point auto v)
{
  if constexpr(avnd::parameter_with_minmax_range<T>)
  {
    static_constexpr auto c = avnd::get_range<T>();
    return c.min + v * (c.max - c.min);
  }
  else if constexpr(avnd::parameter_with_values_range<T>)
  {
    // Here we just map from / to the index of the value

    // [0;1] -> [0;N[
    const auto mapped = map_index_from_01<avnd::get_enum_choices_count<T>()>(v);

    // [0;N[ -> actual value
    return range_value<T>(mapped);
  }
  else
  {
    return v;
  }
}

template <avnd::string_parameter T>
static constexpr auto map_control_from_01(std::floating_point auto v)
{
  if constexpr(string_choice_parameter<T>)
  {
    using choices = string_choices<T>;
    return decltype(T::value)(choices::value(choices::normalized_index(v)));
  }
  else
    return decltype(T::value){};
}

template <avnd::bool_parameter T>
static constexpr auto map_control_from_01(std::floating_point auto v)
{
  return v < 0.5 ? false : true;
}

template <avnd::enum_parameter T>
static constexpr auto map_control_from_01(std::floating_point auto v)
{
  return static_cast<decltype(T::value)>(
      map_index_from_01<avnd::get_enum_choices_count<T>()>(v));
}

template <typename T>
static constexpr auto map_control_from_01(std::floating_point auto v) = delete;
// {
//   static_assert(std::is_void_v<T>, "Error: unhandled control type");
// }

template <avnd::float_parameter T>
static constexpr auto map_control_to_01(const auto& value)
{
  // Apply the value
  double v{};
  if constexpr(avnd::parameter_with_minmax_range<T>)
  {
    static_constexpr auto c = avnd::get_range<T>();

    v = (value - c.min) / double(c.max - c.min);
  }
  else if constexpr(avnd::parameter_with_values_range<T>)
  {
    const int idx = closest_value_index<T>(value);
    v = map_index_to_01<avnd::get_enum_choices_count<T>()>(idx);
  }
  else
  {
    v = value;
  }
  return v;
}

template <avnd::int_parameter T>
static constexpr auto map_control_to_01(const auto& value)
{
  // Apply the value
  double v{};
  if constexpr(avnd::parameter_with_minmax_range<T>)
  {
    // TODO generalize
    static_assert(avnd::get_range<T>().max != avnd::get_range<T>().min);
    static_constexpr auto c = avnd::get_range<T>();

    v = (value - c.min) / double(c.max - c.min);
  }
  else if constexpr(avnd::parameter_with_values_range<T>)
  {
    const int idx = closest_value_index<T>(value);
    v = map_index_to_01<avnd::get_enum_choices_count<T>()>(idx);
  }
  else
  {
    v = value;
  }
  return v;
}

template <avnd::string_parameter T>
static constexpr auto map_control_to_01(const auto& value)
{
  if constexpr(string_choice_parameter<T>)
  {
    using choices = string_choices<T>;
    return map_index_to_01<choices::count>(choices::index(value));
  }
  else
    return 0.;
}

template <avnd::bool_parameter T>
static constexpr auto map_control_to_01(const auto& value)
{
  return value ? 1. : 0.;
}

template <avnd::enum_parameter T>
static constexpr auto map_control_to_01(const auto& value)
{
  return map_index_to_01<avnd::get_enum_choices_count<T>()>(static_cast<int>(value));
}

template <typename T>
static constexpr auto map_control_to_01(const auto& value) = delete;
// {
//   static_assert(std::is_void_v<T>, "Error: unhandled control type");
// }

// Note: the value-level overloads above cannot deduce T, so the constraint
// must pass it explicitly -- with the unqualified form this overload was
// unsatisfiable and every caller's `requires { map_control_to_01(ctl); }`
// silently evaluated to false.
template <avnd::parameter_port T>
  requires requires(T t) { map_control_to_01<T>(t.value); }
static constexpr auto map_control_to_01(const T& ctl)
{
  return map_control_to_01<T>(ctl.value);
}
}
