#pragma once
#include <avnd/binding/ossia/port_base.hpp>
#include <avnd/introspection/input.hpp>

#include <ossia/detail/small_vector.hpp>

#include <array>
#include <optional>
#include <type_traits>
namespace oscr
{
//! A time chooser that lets the user choose what its synced steps do at a bar
//! line (halp::bar_sync): `offers_bar_sync` a constant expression that is
//! true. Any other field, one with a non-constant member of that name too, is
//! not one.
template <typename Field>
concept offers_bar_sync = requires {
  typename std::bool_constant<bool(Field::offers_bar_sync)>;
} && bool(Field::offers_bar_sync);

//! One whose new controls keep one pulse across the bar lines.
template <typename Field>
concept starts_as_pulse = offers_bar_sync<Field> && requires {
  typename std::bool_constant<bool(Field::bar_sync_default)>;
} && !bool(Field::bar_sync_default);

struct time_control_state
{
  float value{};
  bool sync{};
};

template <typename T>
struct time_control_input_storage
{
  void init(avnd::effect_container<T>&) { }
};

template <typename T>
  requires(avnd::time_control_input_introspection<T>::size > 0)
struct time_control_input_storage<T>
{
  using row = std::array<time_control_state, avnd::time_control_input_introspection<T>::size>;
  static constexpr bool replicated = independent_voice_inputs<T>;
  std::conditional_t<replicated, ossia::small_vector<row, 2>, std::array<row, 1>> rows{};

  void init(avnd::effect_container<T>& t)
  {
    if constexpr(replicated)
    {
      // effect_container copies the first voice's inputs on channel growth.
      // Copy their unscaled ratios too, not the last tempo's seconds.
      const auto count = t.effect.size();
      if(count > rows.size())
      {
        const row first = rows.empty() ? row{} : rows.front();
        rows.resize(count, first);
      }
      else
        rows.resize(count);
    }
  }
};

//! A synced time chooser's mode, the second component of its {value, mode}:
//! 3 keeps one pulse across the bar lines, anything else restarts the steps
//! at each of them. 1 is what a value carries when it was saved before the
//! choice existed, when the steps always restarted, so it keeps doing so;
//! 2 is the restart chosen.
static constexpr bool bar_sync_of(float mode) noexcept
{
  return !(mode > 2.5f && mode < 3.5f);
}

static constexpr float to_seconds(float ratio, float tempo) noexcept
{
  const float q_ratio = 4. * ratio; // e.g 1. for a quarter note, 4. for a whole
  const float beat_dur = 60. / tempo;
  return q_ratio * beat_dur;
}

template <typename T>
struct time_control_storage : time_control_input_storage<T>
{
  template <std::size_t N, std::size_t NField>
  void set_tempo(
      avnd::effect_container<T>& t, avnd::predicate_index<N>, avnd::field_index<NField>,
      double new_tempo)
  {
    if(new_tempo <= 0.)
      return;

    std::size_t voice = 0;
    for(auto state : t.full_state())
    {
      const auto& g = this->rows[voice][N];
      if(g.sync)
      {
        auto& port = avnd::pfr::get<NField>(state.inputs);
        port.value = to_seconds(g.value, new_tempo);
        if_possible(port.update(state.effect));
      }
      if constexpr(time_control_input_storage<T>::replicated)
        ++voice;
    }
  }

  template <std::size_t NField>
  void update_control(
      avnd::effect_container<T>& t, avnd::field_index<NField>, float value, bool sync,
      std::optional<std::size_t> voice = {})
  {
    static constexpr std::size_t NPred
        = avnd::time_control_input_introspection<T>::field_index_to_index(
            avnd::field_index<NField>{});

    if constexpr(time_control_input_storage<T>::replicated)
    {
      if(voice)
      {
        this->rows[*voice][NPred] = {value, sync};
        return;
      }
    }
    for(auto& row : this->rows)
      row[NPred] = {value, sync};
  }
};
}
