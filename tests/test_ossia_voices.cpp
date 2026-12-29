#include "../examples/Advanced/Utilities/VoiceDistribute.hpp"
#include "../examples/Advanced/Utilities/VoiceSpread.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <numeric>

namespace
{
using namespace ao::voice;

struct SpreadRig
{
  Settings s{.count = 5};
  Bank manual{};
  Distribution d;
  float x{.5f};
  std::vector<float> run(Mode m, unsigned roll = 0)
  {
    s.mode = m;
    d.configure(s, manual, [](float u) { return 1.f - u; }, roll);
    std::vector<float> v(d.count);
    for(int i = 0; i < d.count; ++i)
      v[i] = d.at(x, i);
    return v;
  }
  void check(Mode m, std::initializer_list<float> expected)
  {
    CAPTURE(int(m));
    const auto v = run(m);
    REQUIRE(v.size() == expected.size());
    int i = 0;
    for(float f : expected)
      CHECK(v[i++] == Catch::Approx(f).margin(1.e-6));
  }
};

struct Routes
{
  ao::VoiceDistribute route;
  using Mode = ao::VoiceDistribute::Mode;
  std::vector<int> selected;
  Routes()
  {
    route.prepare();
    route.outputs.mask.call.context = this;
    route.outputs.mask.call.function = [](void* ctx, int64_t frame, const List& mask) {
      int channel = 0;
      for(std::size_t i = 0; i < mask.size(); ++i)
        if(mask[i].get<int>())
          channel = channel ? -1 : int(i + 1);
      static_cast<Routes*>(ctx)->selected.push_back(channel);
    };
  }
  std::vector<int> run(Mode mode, int n, int ticks = 8, bool reset = false)
  {
    selected.clear();
    route.inputs.mode.value = mode;
    route.inputs.count.value = n;
    if(reset)
      route.inputs.reset.value.emplace();
    std::vector<halp::timed_value<ossia::value>> events(ticks);
    for(int i = 0; i < ticks; ++i)
      events[i] = {ossia::impulse{}, i};
    route.inputs.input.values = events;
    route();
    route.inputs.input.values = {};
    route.inputs.reset.value.reset();
    return selected;
  }
};
}

TEST_CASE("Stack coordinates and musical steps", "[voices][spread]")
{
  using enum ao::voice::Mode;
  SpreadRig r;
  r.check(Above, {.5, .625, .75, .875, 1});
  r.check(Below, {.5, .375, .25, .125, 0});
  r.check(Centered, {0, .25, .5, .75, 1});
  r.check(Uniform, {.5, .5, .5, .5, .5});
  r.check(Alternating, {.5, .75, .25, 1, 0});
  r.check(Edges, {1, .75, .5, .75, 1});
  r.check(Center, {.5, .75, 1, .75, .5});
  r.check(Curve, {1, .75, .5, .25, 0});
  r.manual = {.5, 1, 0, .75, .25};
  r.check(Manual, {.5, 1, 0, .75, .25});
  r.x = .25;
  r.check(Centered, {0, .125, .25, .375, .5});
  r.check(FullRange, {0, .125, .25, .625, 1});
  r.s.amount = .5;
  r.check(Below, {.25, .21875, .1875, .15625, .125});
  r.x = 60;
  r.s.amount = 1;
  r.s.step = 7;
  r.check(Increment, {60, 67, 74, 81, 88});
  r.check(CenteredStep, {46, 53, 60, 67, 74});
  r.check(AlternatingStep, {60, 67, 53, 74, 46});
  r.s.scale = Scale::Absolute;
  r.s.amount = 12;
  r.check(Centered, {48, 54, 60, 66, 72});
  r.s.scale = Scale::Multiply;
  r.s.amount = 1;
  r.x = 1;
  r.check(Above, {1, 1.1892071f, 1.41421356f, 1.68179283f, 2});
  r.check(Harmonic, {1, 2, 3, 4, 5});
  r.check(Subharmonic, {1, .5, 1.f / 3, .25, .2});
  r.check(OctavesUp, {1, 2, 4, 8, 16});
  r.check(OctavesDown, {1, .5, .25, .125, .0625});
  r.check(Prime, {1, .5, 1.f / 3, .2, 1.f / 7});
  r.check(Fibonacci, {1, .5, 1.f / 3, .2, .125});
  r.s.ratio = 3;
  r.check(Geometric, {1, 3, 9, 27, 81});
}

TEST_CASE(
    "A stack is repeatable, finite and bounded even at extreme counts",
    "[voices][spread]")
{
  SpreadRig r;
  r.s.count = 1024;
  for(int m = 0; m <= int(Mode::Curve); ++m)
  {
    const auto v = r.run(Mode(m));
    REQUIRE(v.size() == capacity);
    CHECK(std::ranges::all_of(v, halp::safe_isfinite));
  }
  auto a = r.run(Mode::Random);
  CHECK(a == r.run(Mode::Random));
  CHECK(a != r.run(Mode::Random, 1));
  const auto b = r.run(Mode::Balanced);
  CHECK(std::accumulate(b.begin(), b.end(), 0.) == Catch::Approx(128.));
  CHECK(std::ranges::all_of(b, [](float x) { return x >= 0. && x <= 1.; }));
  r.s.count = 0;
  for(int m = 0; m <= int(Mode::Curve); ++m)
    r.check(Mode(m), {.5});
  r.s.count = 5;
  r.s.shape = 1;
  CHECK(r.run(Mode::Above)[2] < .51);
  r.s.shape = 0;
  r.s.snap = .5;
  r.check(Mode::Above, {.5, .5, 1, 1, 1});
  r.s.snap = 0;
  r.s.bounds = Bounds::Clamp;
  r.s.step = .375;
  r.check(Mode::Increment, {.5, .875, 1, 1, 1});
  r.s.bounds = Bounds::Wrap;
  r.check(Mode::Increment, {.5, .875, .25, .625, 0});
  r.s.bounds = Bounds::Fold;
  r.check(Mode::Increment, {.5, .875, .75, .375, 0});
  r.s.lo = r.s.hi = .25;
  r.check(Mode::Increment, {.25, .25, .25, .25, .25});
}

TEST_CASE("Stack order is a permutation for odd and even counts", "[voices][spread]")
{
  SpreadRig r;
  r.x = 0;
  r.s.order = Order::CenterOut;
  r.check(Mode::Increment, {2, 3, 1, 4, 0});
  r.s.order = Order::OutsideIn;
  r.check(Mode::Increment, {0, 4, 1, 3, 2});
  r.s.order = Order::Rotate;
  r.s.rotation = 1;
  r.check(Mode::Increment, {4, 0, 1, 2, 3});
  for(int n : {1, 2, 3, 4, 5, 255, 256})
  {
    r.s.count = n;
    for(int i = 0; i <= int(Order::Rotate); ++i)
    {
      r.s.order = Order(i);
      auto v = r.run(Mode::Increment);
      std::ranges::sort(v);
      for(int j = 0; j < n; ++j)
        REQUIRE(v[j] == j);
    }
  }
}

TEST_CASE("Live source order follows the shuffled outlet on reroll", "[voices][spread]")
{
  ao::VoiceSpread spread;
  ao::VoiceSpread::ui view;
  spread.prepare();
  auto& in = spread.inputs;
  in.mode.value = Mode::Increment;
  in.base.value = 1.f;
  in.step.value = in.amount.value = 1.f;
  in.order.value = Order::Shuffle;
  in.count.value = 5;
  in.seed.value = 1;
  in.bounds.value = Bounds::Free;
  spread.send_message = [&](const auto& p) {
    ao::VoiceSpread::ui::bus::process_message(view, p);
  };
  auto check = [&] {
    spread();
    const auto& order = view.source.order.graph.preview;
    REQUIRE(order.count == 5);
    for(int i = 0; i < order.count; ++i)
      CHECK(order.values[i] == spread.list[i].get<float>());
    return order.values;
  };
  const auto before = check();
  in.reroll.value.emplace();
  CHECK(check() != before);
}

TEST_CASE(
    "Voice Distribute routes, resets and changes live count", "[voices][distribute]")
{
  using enum Routes::Mode;
  Routes r;
  CHECK(r.run(RoundRobin, 3) == std::vector{1, 2, 3, 1, 2, 3, 1, 2});
  CHECK(r.run(RoundRobin, 3, 1) == std::vector{3});
  CHECK(r.run(RoundRobin, 2, 3) == std::vector{1, 2, 1});
  CHECK(r.run(PingPong, 3) == std::vector{1, 2, 3, 2, 1, 2, 3, 2});
  CHECK(r.run(PingPong, 1, 3) == std::vector{1, 1, 1});
  CHECK(r.run(All, 3, 3) == std::vector{-1, -1, -1});
  auto& p = r.route.inputs;
  p.channel.value = 256;
  CHECK(r.run(Manual, 256, 2) == std::vector{256, 256});
  p.hits.value = 3;
  CHECK(r.run(Euclidean, 8) == std::vector{1, 0, 0, 4, 0, 0, 7, 0});
  p.rotate.value = 1;
  CHECK(r.run(Euclidean, 8) == std::vector{0, 2, 0, 0, 5, 0, 0, 8});
  p.weights.value.fill(0);
  CHECK(r.run(Weighted, 4, 2) == std::vector{0, 0});
  p.weights.value[2] = .5;
  CHECK(r.run(Weighted, 4, 3) == std::vector{3, 3, 3});
  const auto a = r.run(Random, 5, 32);
  CHECK(a == r.run(Random, 5, 32, true));
  auto b = r.run(Shuffle, 4, 32);
  CHECK(std::adjacent_find(b.begin(), b.end()) == b.end());
  for(int i = 0; i < 32; i += 4)
  {
    std::sort(b.begin() + i, b.begin() + i + 4);
    CHECK(std::vector<int>(b.begin() + i, b.begin() + i + 4) == std::vector{1, 2, 3, 4});
  }
}

TEST_CASE(
    "Held preview follows the complete output bank, not the last mask",
    "[voices][distribute]")
{
  ao::VoiceDistribute route;
  route.prepare();
  route.inputs.count.value = 4;
  route.inputs.mode.value = ao::VoiceDistribute::Mode::Random;
  route.inputs.seed.value = 69;
  ao::voice::Preview shown;
  int previews = 0;
  route.send_message = [&](auto p) {
    shown = p;
    ++previews;
  };
  route();
  CHECK(shown.count == 4);
  CHECK(shown.values == ao::voice::Bank{});
  halp::timed_value<ossia::value> source[]{{.36f, 0}, {.5f, 1}, {.1f, 1}, {.8f, 2}};
  route.inputs.input.values = source;
  route();
  CHECK(shown.values == ao::voice::Bank{.5f, .1f, 0.f, .8f});
  CHECK(previews == 2);
  route.inputs.input.values = {};
  route();
  CHECK(previews == 2);
  route.inputs.reset.value.emplace();
  route();
  CHECK(shown.values == ao::voice::Bank{});
  CHECK(previews == 3);
}
