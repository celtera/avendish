#include <avnd/wrappers/bypass.hpp>
#include <halp/audio.hpp>
#include <halp/bypass.hpp>
#include <halp/controls.hpp>
#include <halp/meta.hpp>

namespace
{
// Plain C++
struct plain_port
{
  static consteval auto name() { return "x"; }
  float value;
};

struct plain
{
  struct ins
  {
    plain_port gain, signal;
  } inputs;
  struct outs
  {
    plain_port signal;
  } outputs;
  static constexpr auto bypass_routes()
  {
    return std::pair{&ins::signal, &outs::signal};
  }
  void operator()() { }
};

struct plain_several
{
  struct
  {
    plain_port a;
    int b;
  } inputs;
  struct
  {
    plain_port a, copy;
    int b;
  } outputs;
  static constexpr auto bypass_routes()
  {
    using ins = decltype(inputs);
    using outs = decltype(outputs);
    return std::tuple{
        std::pair{&ins::b, &outs::b}, std::tuple{&ins::a, &outs::a, &outs::copy}};
  }
  void operator()() { }
};

struct plain_none
{
  enum
  {
    no_bypass
  };
  struct
  {
    plain_port a;
  } inputs;
  struct
  {
    plain_port a;
  } outputs;
  void operator()() { }
};

struct plain_silent_about_it
{
  struct
  {
    plain_port a;
  } inputs;
  struct
  {
    plain_port a;
  } outputs;
  void operator()() { }
};

// With the helpers
struct helped
{
  halp_meta(name, "Helped")
  struct ins
  {
    halp::knob_f32<"Gain"> gain;
    halp::dynamic_audio_bus<"Side", double> side;
    halp::dynamic_audio_bus<"In", double> audio;
  } inputs;
  struct outs
  {
    halp::val_port<"Level", float> level;
    halp::dynamic_audio_bus<"Out", double> audio;
    halp::dynamic_audio_bus<"Copy", double> copy;
  } outputs;
  halp_bypass(&ins::audio, &outs::audio, &outs::copy)
  void operator()(int) { }
};

struct helped_none
{
  halp_meta(name, "Helped none")
  halp_flag(no_bypass);
  struct
  {
    halp::dynamic_audio_bus<"In", double> audio;
  } inputs;
  struct
  {
    halp::dynamic_audio_bus<"Out", double> audio;
  } outputs;
  void operator()(int) { }
};
}

template <typename T>
constexpr auto bypass = avnd::get_bypass<T>();
using routes = avnd::bypass_route;

static_assert(bypass<plain>.kind == avnd::bypass_kind::routes);
static_assert(bypass<plain>.routes == std::array{routes{1, 0}});
static_assert(
    bypass<plain_several>.routes
    == std::array{routes{1, 2}, routes{0, 0}, routes{0, 1}});
static_assert(bypass<plain_none>.kind == avnd::bypass_kind::none);
static_assert(bypass<plain_none>.routes.empty());
static_assert(bypass<plain_silent_about_it>.kind == avnd::bypass_kind::unspecified);
static_assert(bypass<helped>.kind == avnd::bypass_kind::routes);
static_assert(bypass<helped>.routes == std::array{routes{2, 1}, routes{2, 2}});
static_assert(bypass<helped_none>.kind == avnd::bypass_kind::none);
