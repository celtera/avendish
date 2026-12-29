#pragma once

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <avnd/introspection/input.hpp>
#include <avnd/wrappers/ranges.hpp>
#include <avnd/wrappers/widgets.hpp>
#include <fmt/format.h>

#include <QString>

namespace qml
{

struct enum_control
{
  template <typename Parent>
  void changed(Parent& parent, int idx, int value)
  {
    using T = typename Parent::type;
    avnd::parameter_input_introspection<T>::for_nth_raw(
        avnd::get_inputs(parent.implementation), idx,
        [&parent, value]<typename C>(C& ctl) {
      if constexpr(avnd::string_choice_parameter<C>)
      {
        using choices = avnd::string_choices<C>;
        if(value >= 0 && value < choices::count)
        {
          ctl.value = choices::value(value);
          if_possible(ctl.update(parent.implementation));
        }
      }
      else if constexpr(avnd::enum_parameter<C>)
      {
        ctl.value = static_cast<decltype(C::value)>(value);
        if_possible(ctl.update(parent.implementation));
      }
        });
  }

  template <typename Parent, avnd::enum_ish_parameter C>
  void create(Parent& parent, C& c, int control_k)
  {
    std::string_view name = value_if_possible(C::name(), else, "Control");
    constexpr int init = [] {
      constexpr auto initial = value_if_possible(avnd::get_range<C>().init, else, 0);
      if constexpr(avnd::string_choice_parameter<C>)
        return avnd::string_choices<C>::index(initial);
      else
        return static_cast<int>(initial);
    }();

    std::string enumerators;
    constexpr auto labels = avnd::get_enum_choices<C>();
    enumerators.reserve(16 * labels.size());
    for(std::string_view label : labels)
    {
      if(!enumerators.empty())
        enumerators += ", ";
      enumerators += '"';
      enumerators += label;
      enumerators += '"';
    }

    // Add the control
    fmt::format_to(
        std::back_inserter(parent.componentData),
#include <avnd/binding/ui/qml/enum_ui.hpp>
        , control_k, enumerators, init, name);
  }
};

}
