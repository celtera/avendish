#pragma once
#include <ossia/network/value/value.hpp>
#include <avnd/introspection/widgets.hpp>

#include <QString>

#include <iterator>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace oscr
{
inline std::vector<std::pair<QString, ossia::value>> to_combobox_range(const auto& in)
{
  std::vector<std::pair<QString, ossia::value>> vec;
  vec.reserve(std::size(in));
  const auto label = [](std::string_view s) {
    return QString::fromUtf8(s.data(), int(s.size()));
  };
  for(const auto& entry : in)
  {
    if constexpr(requires { entry.second; })
    {
      using element = std::decay_t<decltype(entry.second)>;
      if constexpr(std::is_enum_v<element>)
        vec.emplace_back(label(entry.first), static_cast<int>(entry.second));
      else if constexpr(std::is_convertible_v<element, std::string_view>)
        vec.emplace_back(label(entry.first), std::string{entry.second});
      else
        vec.emplace_back(label(entry.first), entry.second);
    }
    else
      vec.emplace_back(label(entry), int(vec.size()));
  }
  return vec;
}
}
