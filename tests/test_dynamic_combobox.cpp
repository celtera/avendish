// Runtime-populated ports still look like ordinary comboboxes to bindings
// without runtime item support. Other bindings distinguish the item source
// and whether the value is a name or an index.

#include <avnd/concepts/dynamic_items.hpp>
#include <avnd/concepts/folder_items.hpp>
#include <avnd/concepts/parameter.hpp>
#include <avnd/introspection/widgets.hpp>
#include <avnd/wrappers/controls.hpp>
#include <avnd/wrappers/controls_double.hpp>
#include <avnd/wrappers/controls_fp.hpp>
#include <halp/controls.enums.hpp>
#include <halp/dynamic_combobox.hpp>
#include <halp/folder_combobox.hpp>

#include <array>
#include <functional>
#include <limits>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace
{
using dyn = halp::dynamic_combobox<"File">;
using named = halp::dynamic_string_combobox<"Space", "sRGB - Texture">;
using empty = halp::dynamic_string_combobox<"View">;
using folder = halp::folder_combobox<"File", "Folder", "wav aif">;

enum class Choice
{
  a,
  b
};
using fixed = halp::combobox_t<"Plain", Choice>;

// A plain port with distinct display labels and stored strings.
struct plain
{
  enum widget
  {
    combobox
  };
  struct range
  {
    std::array<std::pair<std::string_view, std::string_view>, 2> values{
        {{"Linear", "lin"}, {"Logarithmic", "log"}}};
    std::string_view init{"log"};
  };
  std::string value;
  std::function<void(std::vector<std::string>)> update_items;
};

struct indexed_choice
{
  struct range
  {
    const char* values[3]{"zero", "one", "two"};
    Choice init{Choice::b};
  };
  std::string value;
};

struct processor
{
  struct
  {
    named space;
    empty view;
    plain transfer;
    indexed_choice indexed;
  } inputs;
};

// 1. All look like ordinary comboboxes to every existing binding, which is
//    what makes the addition backwards compatible.
static_assert(avnd::enum_ish_parameter<dyn>);
static_assert(avnd::enum_ish_parameter<named>);
static_assert(avnd::enum_ish_parameter<folder>);
static_assert(avnd::enum_ish_parameter<fixed>);
static_assert(avnd::enum_ish_parameter<plain>);

// 2. A binding that knows the concepts can pick each one out...
static_assert(avnd::dynamic_items_parameter<dyn>);
static_assert(avnd::dynamic_items_parameter<named>);
static_assert(avnd::dynamic_items_parameter<plain>);
static_assert(avnd::string_parameter<named>);
static_assert(avnd::folder_items_parameter<folder>);

// 3. ... without confusing them with each other, or with a plain combobox.
static_assert(!avnd::folder_items_parameter<dyn>);
static_assert(!avnd::folder_items_parameter<named>);
static_assert(!avnd::dynamic_items_parameter<folder>);
static_assert(!avnd::dynamic_items_parameter<fixed>);
static_assert(!avnd::folder_items_parameter<fixed>);
static_assert(!avnd::folder_items_parameter<plain>);

// 4. The value each port carries is the one its host is expected to write:
//    an index, a stable item name or a file name.
static_assert(std::is_same_v<decltype(dyn::value), int>);
static_assert(std::is_same_v<decltype(named::value), std::string>);
static_assert(std::is_same_v<decltype(folder::value), std::string>);

// 5. update_items takes the item list by value, so a processor may hand over a
//    vector built on any thread.
static_assert(std::is_invocable_v<decltype(dyn::update_items), std::vector<std::string>>);

static_assert(std::is_same_v<decltype(named::update_items), decltype(dyn::update_items)>);

// 6. The folder port advertises which sibling to list and what to keep.
static_assert(folder::folder_port() == std::string_view{"Folder"});
static_assert(folder::extensions() == std::string_view{"wav aif"});

// 7. All keep a usable static fallback, so a binding that never fills
//    update_items still renders a combobox with one item rather than none.
static_assert(avnd::get_range<dyn>().values.size() == 1);
static_assert(avnd::get_range<folder>().values.size() == 1);
static_assert(avnd::get_range<named>().values.size() == 1);
static_assert(avnd::get_range<named>().init == std::string_view{"sRGB - Texture"});
static_assert(avnd::get_range<named>().values[0].second == std::string_view{"sRGB - Texture"});
static_assert(avnd::get_range<empty>().init == std::string_view{});
static_assert(avnd::get_enum_choices<named>()
              == std::array{std::string_view{"sRGB - Texture"}});
static_assert(avnd::get_enum_choices<empty>() == std::array{std::string_view{}});
static_assert(avnd::get_enum_choices<plain>()
              == std::array{std::string_view{"Linear"}, std::string_view{"Logarithmic"}});

static_assert(avnd::string_choices<plain>::index(avnd::get_range<plain>().init) == 1);
static_assert(avnd::string_choices<indexed_choice>::index(Choice::b) == 1);

// 8. The defaults name a folder port and accept every extension.
using folder_default = halp::folder_combobox<"F">;
static_assert(folder_default::folder_port() == std::string_view{"Folder"});
static_assert(folder_default::extensions() == std::string_view{""});
}

int main()
{
  if(halp::folder_index("inf") != std::numeric_limits<int>::max())
    return 1;
  if(halp::folder_index("2.5e1") != 25 || halp::folder_index("3.5") != 3)
    return 1;
  for(auto s : {"", "kick.wav", "+1", "-1", " 1", "1,5", "3.wav", "nan", "1e-999"})
    if(halp::folder_index(s))
      return 1;

  avnd::effect_container<processor> effect;
  auto& inputs = effect.inputs();
  inputs.space.value = inputs.view.value = "changed";
  avnd::init_controls(effect);
  if(inputs.space.value != "sRGB - Texture" || !inputs.view.value.empty()
     || inputs.transfer.value != "log" || inputs.indexed.value != "one")
    return 1;

  if(avnd::map_control_from_double<named>(0.) != "sRGB - Texture"
     || avnd::map_control_from_01<named>(0.) != "sRGB - Texture"
     || !avnd::map_control_from_01<empty>(1.).empty())
    return 1;
  if(avnd::map_control_to_double(inputs.transfer) != 1.
     || avnd::map_control_from_double<plain>(-1.) != "lin"
     || avnd::map_control_from_double<plain>(2.) != "log"
     || avnd::map_control_from_01<plain>(0.) != "lin"
     || avnd::map_control_from_01<plain>(avnd::map_control_to_01(inputs.transfer)) != "log")
    return 1;

  const auto normalized = avnd::map_control_from_fp_to_01<plain>(1.);
  if(avnd::map_control_from_01_to_fp<plain>(normalized) != 1.)
    return 1;
  avnd::apply_control(inputs.transfer, 0.);
  if(inputs.transfer.value != "lin")
    return 1;

  // Assigning through the port's conversion operators is how objects use them.
  named n;
  if(n.value != "sRGB - Texture" || n.update_items || !empty{}.value.empty())
    return 1;
  n = "ACEScg";
  const std::string& selected = n;
  if(selected != "ACEScg")
    return 1;
  dyn d;
  d = 3;
  folder f;
  f = std::string{"kick.wav"};
  return (d.value == 3 && f.value == "kick.wav") ? 0 : 1;
}
