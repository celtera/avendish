/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <avnd/wrappers/effect_container.hpp>
#include <avnd/wrappers/colors.hpp>
#include <avnd/wrappers/prepare.hpp>
#include <avnd/wrappers/process_adapter.hpp>
#include <catch2/catch_all.hpp>
#include <examples/Advanced/Audio/BeatJuggler.hpp>
#include <examples/Advanced/Audio/BeatStretch.hpp>
#include <examples/Advanced/Audio/BufferFreeze.hpp>
#include <examples/Advanced/Audio/Gater.hpp>
#include <examples/Advanced/Audio/HalfTime.hpp>
#include <examples/Advanced/Audio/Modulator.hpp>
#include <examples/Advanced/Audio/PitchRepeat.hpp>
#include <examples/Advanced/Audio/Retrigger.hpp>
#include <examples/Advanced/Audio/Reverser.hpp>
#include <examples/Advanced/Audio/Scatter.hpp>
#include <examples/Advanced/Audio/Scratch.hpp>
#include <examples/Advanced/Audio/Shuffler.hpp>
#include <examples/Advanced/Audio/TapeRewind.hpp>
#include <examples/Advanced/Audio/TapeStop.hpp>
#include <examples/Advanced/Audio/TimeShaper.hpp>
#include <examples/Advanced/Audio/VinylBrake.hpp>

#include <cstdint>
#include <cstring>
#include <type_traits>
#include <vector>

namespace
{
// A finite low-pass suppresses the upper harmonics of short test loops.
// Compare at 1e-4 amplitude; exact identities are still tested at unison.
void filtered(const std::vector<double>& actual, const std::vector<double>& expected)
{
  REQUIRE(actual.size() == expected.size());
  for(std::size_t i = 0; i < actual.size(); ++i)
    CHECK(actual[i] == Catch::Approx(expected[i]).margin(.0001));
}

// An increasing ramp gives each incoming sample an identity across callbacks.
template <typename Effect>
struct Host
{
  avnd::effect_container<Effect> instance;
  avnd::process_adapter<Effect> adapter;
  static_assert(avnd::monophonic_audio_processor<Effect>);
  Effect& fx;
  int clock{}, channels{};
  double tone{};

  Host(int n = 1, double rate = 1024.) : fx{[this]() -> Effect& {
    // Keep references held across the layout changes in these tests stable.
    instance.effect.reserve(8);
    instance.init_channels(1,1);
    return instance.effect.front();
  }()} { prepare(n, rate); }

  void prepare(int n, double rate)
  {
    channels = n;
    avnd::process_setup setup{
        .input_channels = n,
        .output_channels = n,
        .frames_per_buffer = 512,
        .rate = rate};
    instance.init_channels(n, n);
    adapter.allocate_buffers(setup, double{});
    avnd::prepare(instance, setup);
    fx.inputs.fade.value = 0.; // Sample identity tests use hard cuts.
  }

  std::vector<double> run(int frames, int channel = 0, bool constant = false)
  {
    std::vector<std::vector<double>> in(channels, std::vector<double>(frames));
    auto out = in;
    std::vector<double*> src(channels), dst(channels);
    for(int c = 0; c < channels; ++c)
    {
      for(int i = 0; i < frames; ++i)
        in[c][i] = tone ? std::sin(.1 + (clock + i) * tone * 2. * std::numbers::pi)
                        : constant ? 1. : 1000. * c + 1 + clock + i;
      src[c] = in[c].data();
      dst[c] = out[c].data();
    }
    for(int c = 1; c < channels; ++c)
      instance.effect[c].inputs = fx.inputs;
    adapter.process(
        instance, avnd::span<double*>{src.data(), src.size()},
        avnd::span<double*>{dst.data(), dst.size()}, frames);
    clock += frames;
    fx.inputs.active.values.clear();
    fx.inputs.trigger.values.clear();
    if constexpr(requires { fx.inputs.slice.values.clear(); })
      fx.inputs.slice.values.clear();
    if constexpr(requires { fx.inputs.position.values.clear(); })
      fx.inputs.position.values.clear();
    return out[channel];
  }
};
}

TEST_CASE("Reverser starts forwards and does not duplicate turnarounds", "[rhythm]")
{
  Host<ao::Reverser> h;
  auto& p = h.fx.inputs;
  p.time.value = 8.f / 1024;
  p.a.value = .25f;
  p.b.value = .75f;
  REQUIRE(h.run(1) == std::vector<double>{1});
  REQUIRE(h.run(13) == std::vector<double>{2, 3, 4, 5, 6, 5, 4, 3, 4, 5, 6, 5, 4});
  p.a.value = p.b.value = 1.f;
  REQUIRE(h.run(6).back() == 8.);
  p.a.value = 1.f;
  p.b.value = 0.f;
  p.active.value = false;
  REQUIRE(h.run(1)[0] == 21.);
  p.active.value = true;
  REQUIRE(h.run(10) == std::vector<double>{22, 23, 24, 25, 26, 27, 28, 29, 28, 27});
}

TEST_CASE(
    "Retrigger starts at a timestamp, not the beginning of the audio block", "[rhythm]")
{
  Host<ao::Retrigger> h(2, 48000.);
  auto& p = h.fx.inputs;
  p.initial.value = p.final.value = .001f;
  p.active.values[0] = false;
  p.active.values[488] = true;
  auto first = h.run(512, 1);
  REQUIRE(first[487] == 1488.);
  REQUIRE(first[488] == 1489.);
  REQUIRE(first[511] == 1512.);
  auto next = h.run(32, 1);
  REQUIRE(next[23] == 1536.);
  REQUIRE(next[24] == 1489.);
  REQUIRE(next[31] == 1496.);
}

TEST_CASE("Retrigger varies the repeat frequency, not sample playback speed", "[rhythm]")
{
  Host<ao::Retrigger> h;
  auto& p = h.fx.inputs;
  p.initial.value = 4.f / 1024;
  p.final.value = 2.f / 1024;
  p.transition.value = 4.f / 1024;
  p.decay.value = .5f;
  REQUIRE(h.run(9) == std::vector<double>{1, 2, 3, 4, .5, 1, .25, .5, .125});
  p.initial.value = 2.f / 1024;
  p.final.value = 4.f / 1024;
  p.decay.value = 0.f;
  h.prepare(4, 1024.);
  REQUIRE(
      h.run(10, 3)
      == std::vector<double>{
          3010, 3011, 3012, 3010, 3011, 3012, 3010, 3011, 3012, 3013});
}

TEST_CASE(
    "Gater follows the live input, wraps short patterns and smooths changes", "[rhythm]")
{
  Host<ao::Gater> h;
  auto& p = h.fx.inputs;
  p.time.value = 2.f / 1024;
  p.steps.value = 3;
  p.levels.value[2] = .5f;
  p.smoothing.value = 0.f;
  REQUIRE(h.run(8) == std::vector<double>{1, 2, 0, 0, 2.5, 3, 7, 8});
  p.smoothing.value = 2.f / 1024;
  auto fade = h.run(2, 0, true);
  REQUIRE(fade[0] == Catch::Approx(std::exp(-.5)));
  REQUIRE(fade[1] == Catch::Approx(std::exp(-1.)));
  p.steps.value = 1;
  p.levels.value[0] = 0.f;
  p.smoothing.value = 0.f;
  p.mix.value = .25f;
  REQUIRE(h.run(1)[0] == 8.25);
}

TEST_CASE(
    "Modulator applies stereo phase, direct sine and input-dependent FM", "[rhythm]")
{
  Host<ao::Modulator> h(2);
  auto& p = h.fx.inputs;
  p.frequency.value = 256.f;
  p.spread.value = 90.f;
  REQUIRE(h.run(1, 1)[0] == Catch::Approx(1001.));
  REQUIRE(h.run(1)[0] == Catch::Approx(2.));
  REQUIRE(h.run(1, 1)[0] == Catch::Approx(-1003.));
  p.depth.value = 0.f;
  p.volume.value = .5f;
  REQUIRE(h.run(1)[0] == Catch::Approx(3.5));
  h.prepare(2, 1024.);
  p.frequency.value = 128.f;
  p.fm.value = 128.f;
  p.attack.value = 0.f;
  REQUIRE(h.run(2, 0, true)[1] == Catch::Approx(1.5));
}

TEST_CASE(
    "Shuffler uses only recorded slices and retains a repeat across wraps", "[rhythm]")
{
  Host<ao::Shuffler> h(2);
  auto& p = h.fx.inputs;
  p.minimum.value = p.maximum.value = p.range.value = 4.f / 1024;
  p.shuffle.value = p.repeat.value = p.reverse.value = 1.f;
  REQUIRE(
      h.run(12, 1)
      == std::vector<double>{
          1001, 1002, 1003, 1004, 1004, 1003, 1002, 1001, 1004, 1003, 1002, 1001});
  for(int n = 0; n < 33; ++n)
    h.run(512);
  REQUIRE(h.run(4) == std::vector<double>{4, 3, 2, 1});
  p.repeat.value = p.reverse.value = 0.f;
  const int t = h.clock;
  REQUIRE(h.run(4)[0] == t - 3.);
  p.shuffle.value = 0.f;
  REQUIRE(h.run(4)[0] == t + 5.);
}

TEST_CASE(
    "Shuffling is repeatable across callback boundaries and varies by seed", "[rhythm]")
{
  auto render = [](int seed, int block) {
    Host<ao::Shuffler> h;
    auto& p = h.fx.inputs;
    p.minimum.value = .015625f;
    p.maximum.value = .0078125f;
    p.seed.value = seed;
    std::vector<double> result;
    result.reserve(512);
    for(int i = 0; i < 512; i += block)
    {
      const auto buffer = h.run(block);
      result.insert(result.end(), buffer.begin(), buffer.end());
    }
    return result;
  };
  REQUIRE(render(82, 1) == render(82, 512));
  REQUIRE(render(82, 64) != render(83, 64));
}

TEMPLATE_TEST_CASE(
    "Capture restarts cleanly on a repatch or a new activation", "[rhythm]",
    ao::Reverser, ao::Retrigger, ao::Shuffler)
{
  Host<TestType> h;
  auto& p = h.fx.inputs;
  const auto* pool = h.fx.tape.history.data.data();
  if constexpr(std::is_same_v<TestType, ao::Shuffler>)
  {
    p.shuffle.value = 1.f;
    p.repeat.value = 1.f;
  }
  // Default capture and slice lengths are 128 frames at this rate.
  REQUIRE(h.run(256).back() != 256.);
  h.prepare(6, 1024.);
  REQUIRE(h.fx.tape.history.data.data() == pool);
  REQUIRE(h.run(1, 5)[0] == 5257.);
  REQUIRE(h.run(255, 5).back() != 5512.);
  p.active.values[2] = false;
  p.active.values[6] = true;
  const auto block = h.run(135, 5);
  REQUIRE(block[2] == 5515.);
  REQUIRE(block[6] == 5519.);
  REQUIRE(block[133] == 5646.);
  REQUIRE(block[134] != 5647.);
}

TEST_CASE("Fractional gate periods carry across callbacks", "[rhythm]")
{
  Host<ao::Gater> h(1, 44100.);
  auto& p = h.fx.inputs;
  p.smoothing.value = 0.f;
  p.time.value = 1.f / 128; // 344.53125 frames
  for(int n = 0; n < 21; ++n)
    h.run(512);
  const auto edge = h.run(512);
  // Exactly 32 steps have elapsed after 11025 frames.
  REQUIRE(edge[11024 - 21 * 512] == 0.);
  REQUIRE(edge[11025 - 21 * 512] == 11026.);
}

TEST_CASE("Tape stop decelerates, stops and spins up to live sound", "[rhythm]")
{
  Host<ao::TapeStop> h;
  auto& p = h.fx.inputs;
  p.down.value = p.up.value = 4.f / 1024;
  REQUIRE(h.run(6) == std::vector<double>{1, 2, 2.75, 3.25, 0, 0});
  p.brake.value = false;
  auto release = h.run(6);
  REQUIRE(release[0] == 0.);
  REQUIRE(release[1] > 7.);
  REQUIRE(release[1] < 8.);
  REQUIRE(release[4] == 11.);
  REQUIRE(release[5] == 12.);
}

TEST_CASE("Vinyl brake inertia retains speed early in the stop", "[rhythm]")
{
  Host<ao::VinylBrake> h;
  h.fx.inputs.brake.value = 4.f / 1024;
  h.fx.inputs.inertia.value = 1.f;
  auto brake = h.run(6);
  REQUIRE(brake[0] == 1.);
  REQUIRE(brake[1] == 2. * (1. - 1. / 64));
  REQUIRE(brake[2] == (3. - 1. / 64) * .875);
  REQUIRE(brake[4] == 0.);
  REQUIRE(brake[5] == 0.);
}

TEST_CASE(
    "Half Time reads half frames from the trigger, not the block boundary", "[rhythm]")
{
  Host<ao::HalfTime> h(2, 48000.);
  auto& p = h.fx.inputs;
  p.time.value = .001f;
  p.active.values[0] = false;
  p.active.values[488] = true;
  const auto a = h.run(512, 1);
  REQUIRE(a[487] == 1488.);
  REQUIRE(a[488] == 1489.);
  REQUIRE(a[511] == 1500.5);
  const auto b = h.run(26, 1);
  REQUIRE(b[0] == 1501.);
  REQUIRE(b[23] == 1512.5);
  REQUIRE(b[24] == 1537.);
  REQUIRE(b[25] == 1537.5);
}

TEST_CASE("Beat Stretch overlaps unpitched grains and resets on the beat", "[rhythm]")
{
  Host<ao::BeatStretch> h;
  auto& p = h.fx.inputs;
  p.grain.value = 8.f / 1024;
  p.beat.value = 16.f / 1024;
  const auto a = h.run(20);
  REQUIRE(a[4] == 5.);
  REQUIRE(a[6] == 6.);
  REQUIRE(a[8] == 7.);
  REQUIRE(a[12] == 9.);
  REQUIRE(a[16] == 17.);
  // The preceding ramp is still present in the overlapping grain until the next beat.
  const auto tail = h.run(12, 0, true);
  REQUIRE(tail[1] == 3.96875);
  REQUIRE(h.run(128, 0, true) == std::vector<double>(128, 1.));
  p.stretch.value = 1.f;
  auto unity = h.run(32);
  REQUIRE(unity[31] == h.clock);
}

TEST_CASE("Time Shaper plays a drawn curve from the preceding cycle", "[rhythm]")
{
  Host<ao::TimeShaper> h;
  auto& p = h.fx.inputs;
  p.cycle.value = 5.f / 1024;
  REQUIRE(h.run(5) == std::vector<double>{1, 2, 3, 4, 5});
  p.shape.value.push_back({0.f, .5f, [](float x) { return x; }});
  p.shape.value.push_back({.5f, 1.f, [](float x) { return 1.f - x; }});
  filtered(h.run(5), {1, 3, 3.97779, 3, 2.02221});
  p.shape.value.clear();
  p.reverse.value = true;
  REQUIRE(h.run(5) == std::vector<double>{10, 9, 8, 7, 6});
  p.reverse.value = false;
  REQUIRE(h.run(5) == std::vector<double>{11, 12, 13, 14, 15});
}

TEST_CASE("Beat Juggler holds one beat but keeps new pad choices live", "[rhythm]")
{
  Host<ao::BeatJuggler> h;
  auto& p = h.fx.inputs;
  p.grid.value = 4.f / 1024;
  REQUIRE(h.run(12) == std::vector<double>{1, 2, 3, 4, 1, 2, 3, 4, 1, 2, 3, 4});
  p.slice.values[2] = 2;
  p.slice.values[5] = 1;
  REQUIRE(h.run(10) == std::vector<double>{1, 2, 7, 8, 9, 14, 15, 16, 17, 14});
  for(int n = 0; n < 34; ++n)
    h.run(512);
  REQUIRE(h.run(4) == std::vector<double>{15, 16, 17, 14});
  p.slice.value = 2;
  const auto clock = h.clock;
  REQUIRE(h.run(1)[0] == clock - 7.);
}

TEST_CASE(
    "Scratch follows hand movement at the event and mutes a stationary needle",
    "[rhythm]")
{
  Host<ao::Scratch> h;
  auto& p = h.fx.inputs;
  p.touch.value = true;
  p.time.value = 5.f / 1024;
  p.glide.value = 4.f / 1024;
  p.active.values[0] = false;
  p.active.values[5] = true;
  p.position.values[6] = 1.f;
  p.position.values[10] = 0.f;
  REQUIRE(h.run(15) == std::vector<double>{1, 2, 3, 4, 5, 0, 3.5, 4, 4.5, 5, 4, 3, 2, 1, 0});
}

TEST_CASE(
    "Rewind accelerates backwards to the beginning of recorded history", "[rhythm]")
{
  Host<ao::TapeRewind> h;
  auto& p = h.fx.inputs;
  p.range.value = 8.f / 1024;
  p.end.value = p.end.Silence;
  p.ramp.value = 3.f / 1024;
  p.speed.value = 4.f;
  filtered(h.run(14), {1, 2, 3, 4, 5, 6, 7, 8, 8, 7.12175, 5.49841, 3.99890, 0, 0});
}

TEST_CASE(
    "Buffer Freeze grabs the preceding slice and recaptures after release", "[rhythm]")
{
  Host<ao::BufferFreeze> h(2);
  auto& p = h.fx.inputs;
  p.time.value = 4.f / 1024;
  p.speed.value = -.5f;
  p.active.values[0] = false;
  p.active.values[8] = true;
  const auto block = h.run(9, 1);
  REQUIRE(block[8] == 1008.);
  REQUIRE(h.run(8) == std::vector<double>{7.5, 7, 6.5, 6, 5.5, 5, 6.5, 8});
  p.speed.value = 1.f;
  p.hold.values[0] = false;
  p.hold.values[4] = true;
  p.active.values[0] = false;
  p.active.values[4] = true;
  REQUIRE(h.run(10) == std::vector<double>{18, 19, 20, 21, 18, 19, 20, 21, 18, 19});
}

TEST_CASE("Pitch Repeat transposes in semitones, not by changing the grid", "[rhythm]")
{
  Host<ao::PitchRepeat> h;
  auto& p = h.fx.inputs;
  p.time.value = 4.f / 1024;
  p.semitones.value = 12.f;
  p.steps.value = 3;
  filtered(
      h.run(16),
      {1, 2, 3, 4, 2.29244, 2.70756, 2.29244, 2.70756, 2.5, 2.5, 2.5, 2.5, 1, 2, 3, 4});
  p.semitones.value = -12.f;
  REQUIRE(h.run(4) == std::vector<double>{1, 1.5, 2, 2.5});
}

TEST_CASE(
    "Scatter combines repeat, reverse and transposition on a single grid", "[rhythm]")
{
  Host<ao::Scatter> h;
  auto& p = h.fx.inputs;
  p.grid.value = 8.f / 1024;
  p.chance.value = p.reverse.value = p.pitch.value = p.repeat.value = 1.f;
  p.semitones.value = 12.f;
  REQUIRE(h.run(8) == std::vector<double>{1, 2, 3, 4, 5, 6, 7, 8});
  filtered(
      h.run(8),
      {2.70756, 2.29244, 2.70756, 2.29244, 2.70756, 2.29244, 2.70756, 2.29244});
  p.chance.value = 0.f;
  REQUIRE(h.run(8) == std::vector<double>{17, 18, 19, 20, 21, 22, 23, 24});
}

TEST_CASE("Scatter seed is independent of buffer partitioning", "[rhythm]")
{
  const auto play = [](int seed, int block) {
    Host<ao::Scatter> h;
    h.fx.inputs.seed.value = seed;
    h.fx.inputs.grid.value = 8.f / 1024;
    std::vector<double> samples;
    samples.reserve(512);
    for(int i = 0; i < 512; i += block)
    {
      auto b = h.run(block);
      samples.insert(samples.end(), b.begin(), b.end());
    }
    return samples;
  };
  REQUIRE(play(1, 1) == play(1, 512));
  REQUIRE(play(1, 64) != play(2, 64));
}

TEMPLATE_TEST_CASE(
    "Live tape bypass, reactivation and repatching never leak old channels", "[rhythm]",
    ao::BeatJuggler, ao::TapeStop, ao::TimeShaper, ao::BeatStretch, ao::HalfTime,
    ao::Scratch, ao::Scatter, ao::PitchRepeat, ao::TapeRewind, ao::VinylBrake,
    ao::BufferFreeze)
{
  Host<TestType> h;
  auto& p = h.fx.inputs;
  const auto* pool = h.fx.tape.history.data.data();
  for(int i = 0; i < 4; i++)
    h.run(512);
  p.active.value = false;
  REQUIRE(h.run(1)[0] == 2049.);
  h.prepare(6, 1024.);
  REQUIRE(h.fx.tape.history.data.data() == pool);
  p.active.value = true;
  REQUIRE(h.run(1, 5)[0] == 7050.);
  p.mix.value = 0.f;
  REQUIRE(h.run(512, 5).back() == 7562.);
}

TEST_CASE(
    "A one-frame slice wraps safely even when pitch skips multiple cycles", "[rhythm]")
{
  Host<ao::Scatter> h(2, 1000.);
  auto& p = h.fx.inputs;
  p.grid.value = .001f;
  p.chance.value = p.reverse.value = p.pitch.value = p.repeat.value = 1.f;
  p.semitones.value = 24.f;
  REQUIRE(h.run(6, 1) == std::vector<double>{1001, 1001, 1002, 1003, 1004, 1005});
}

TEST_CASE("A reverse window crossing the ring boundary stays in order", "[rhythm]")
{
  Host<ao::TimeShaper> h(2);
  auto& p = h.fx.inputs;
  p.cycle.value = 5.f / 1024;
  p.reverse.value = true;
  p.active.value = false;
  for(int n = 0; n < 32; ++n)
    h.run(512);
  h.run(2);
  p.active.value = true;
  REQUIRE(h.run(5, 1) == std::vector<double>{17386, 17385, 17384, 17383, 17382});
}

TEST_CASE("A nonfinite platter setting cannot poison the delay line", "[rhythm]")
{
  Host<ao::VinylBrake> h;
  // Clang can drop a floating NaN assignment under -ffast-math.
  const std::uint32_t nan = 0x7fc00000;
  std::memcpy(&h.fx.inputs.inertia.value, &nan, sizeof(nan));
  REQUIRE(halp::safe_isnan(h.fx.inputs.inertia.value));
  h.fx.inputs.brake.value = 4.f / 1024;
  REQUIRE(h.run(5) == std::vector<double>{1, 1.5, 1.375, .8125, 0});
}

TEST_CASE(
    "Trigger restarts an already active half-time step at the cable timestamp",
    "[rhythm]")
{
  Host<ao::HalfTime> h;
  h.fx.inputs.trigger.values[3].emplace();
  h.fx.inputs.trigger.values[6].emplace();
  REQUIRE(h.run(9) == std::vector<double>{1, 1.5, 2, 4, 4.5, 5, 7, 7.5, 8});
}

TEST_CASE("Freeze armed at startup records a full attack", "[rhythm]")
{
  Host<ao::Retrigger> h;
  auto& p = h.fx.inputs;
  p.initial.value = p.final.value = 4.f / 1024;
  p.freeze.value = true;
  REQUIRE(h.run(9) == std::vector<double>{1, 2, 3, 4, 1, 2, 3, 4, 1});
}

TEST_CASE("A previous beat can reverse on the trigger sample", "[rhythm]")
{
  Host<ao::Reverser> h;
  auto& p = h.fx.inputs;
  p.time.value = 4.f / 1024;
  p.mode.value = p.mode.Instant;
  p.active.value = false;
  h.run(6);
  p.active.value = true;
  REQUIRE(h.run(6) == std::vector<double>{6, 5, 4, 3, 6, 5});
  p.mode.value = p.mode.Chunks;
  p.trigger.values[0].emplace();
  REQUIRE(h.run(8) == std::vector<double>{13, 14, 15, 16, 16, 15, 14, 13});
}

TEST_CASE(
    "Finite repeats have separate pitch, envelope and return-to-live boundaries",
    "[rhythm]")
{
  Host<ao::Retrigger> h;
  auto& p = h.fx.inputs;
  p.initial.value = p.final.value = 4.f / 1024;
  p.repeats.value = 1;
  p.pitch.value = 12;
  p.decay.value = .5;
  filtered(h.run(10), {1, 2, 3, 4, 1.14622, 1.35378, 1.14622, 1.35378, 9, 10});
}

TEST_CASE(
    "Manual shuffling respects protected downbeats and relative slice indices",
    "[rhythm]")
{
  Host<ao::Shuffler> h;
  auto& p = h.fx.inputs;
  p.mode.value = p.mode.Manual;
  p.slice.value = 2;
  p.steps.value = 2;
  p.minimum.value = p.maximum.value = 2.f / 1024;
  p.reverse.value = 0;
  p.protect.value[0] = true;
  REQUIRE(h.run(10) == std::vector<double>{1, 2, 1, 2, 5, 6, 3, 4, 9, 10});
}

TEST_CASE(
    "Musical shuffling chooses weighted divisions not arbitrary sample lengths",
    "[rhythm]")
{
  Host<ao::Shuffler> h;
  auto& p = h.fx.inputs;
  p.minimum.value = 3.f / 1024;
  p.maximum.value = 12.f / 1024;
  p.timing.value = p.timing.Musical;
  p.weights.value.fill(0);
  p.weights.value[1] = 1;
  h.run(1);
  CHECK(h.fx.length == 6);
  h.run(24);
  CHECK(h.fx.length == 6);
}

TEST_CASE(
    "Juggler pads restart the frozen bank, including the same pad twice", "[rhythm]")
{
  Host<ao::BeatJuggler> h;
  auto& p = h.fx.inputs;
  p.grid.value = 4.f / 1024;
  p.active.value = false;
  h.run(9);
  p.active.value = true;
  p.freeze.value = true;
  p.pad.values[1] = 2.f;
  p.pad.values[3] = 2.f;
  REQUIRE(h.run(7) == std::vector<double>{6, 5, 6, 5, 6, 7, 8});
}

TEST_CASE("Gater closes after the swung duty period", "[rhythm]")
{
  Host<ao::Gater> h;
  auto& p = h.fx.inputs;
  p.time.value = 4.f / 1024;
  p.length.value = .5;
  p.swing.value = .5;
  p.smoothing.value = 0;
  p.levels.value.fill(1);
  REQUIRE(h.run(8, 0, true) == std::vector<double>{1, 1, 1, 0, 0, 0, 1, 0});
}

TEST_CASE("Zero-delay mapping is transparent on the first frame", "[rhythm]")
{
  Host<ao::TimeShaper> h;
  auto& p = h.fx.inputs;
  p.cycle.value = 4.f / 1024;
  p.mapping.value = p.mapping.Delay;
  p.manual.value = true;
  p.position.value = 0;
  REQUIRE(h.run(8) == std::vector<double>{1, 2, 3, 4, 5, 6, 7, 8});
}

TEST_CASE(
    "Pitch pattern and repetition period are independent of capture length", "[rhythm]")
{
  Host<ao::PitchRepeat> h;
  auto& p = h.fx.inputs;
  p.time.value = 4.f / 1024;
  p.period.value = 2.f / 1024;
  p.pattern.value = true;
  p.notes.value[1] = .75;
  p.repeats.value = 2;
  filtered(h.run(9), {1, 2, 3, 4, 1, 2, 2.29244, 2.70756, 9});
}

TEST_CASE("Fractional clock carries over a thousand subdivisions", "[rhythm]")
{
  ao::rhythm::Clock clock;
  int total = 0;
  for(int i = 0; i < 1000; ++i)
    total += clock.next(44100. / 128, 44100);
  CHECK(total == 344531);
}

TEST_CASE(
    "A transport seek invalidates captured material and pending grid events", "[rhythm]")
{
  Host<ao::BeatJuggler> h;
  auto& fx = h.fx;
  fx.inputs.grid.value = 2.f / 1024;
  double src[]{1, 2, 3, 4}, dst[4]{};
  double *a = src, *b = dst;
  fx.inputs.audio.channel = a;
  fx.outputs.audio.channel = b;
  halp::tick_musical t{};
  t.frames = 4;
  t.end_position_in_quarters = 1.;
  fx(t);
  REQUIRE(dst[3] == 2);
  src[0] = 20;
  src[1] = 30;
  t.start_position_in_quarters = 4.;
  t.end_position_in_quarters = 5.;
  fx(t);
  CHECK(dst[0] == 20);
  CHECK(dst[1] == 30);
  CHECK(dst[2] == 20);
}

TEST_CASE("Quantized impulse waits for its grid across callbacks", "[rhythm]")
{
  Host<ao::HalfTime> h;
  auto& fx = h.fx;
  fx.inputs.scope.value = ao::rhythm::Scope::All;
  fx.inputs.quantize.value = halp::grid_value::note(.25);
  double src[]{1, 2, 3}, dst[3]{};
  double *a = src, *b = dst;
  fx.inputs.audio.channel = a;
  fx.outputs.audio.channel = b;
  halp::tick_musical t{};
  t.frames = 3;
  t.end_position_in_quarters = .75;
  fx.inputs.trigger.values[2].emplace();
  fx(t);
  CHECK(dst[2] == 2);
  fx.inputs.trigger.values.clear();
  src[0] = 4;
  src[1] = 5;
  src[2] = 6;
  t.start_position_in_quarters = .75;
  t.end_position_in_quarters = 1.5;
  fx(t);
  CHECK(dst[0] == 2.5);
  CHECK(dst[1] == 5);
  CHECK(dst[2] == 5.5);
}

TEST_CASE("Reverse loop records a fresh attack instead of the previous beat", "[rhythm]")
{
  Host<ao::Reverser> h;
  auto& p = h.fx.inputs;
  p.time.value = 4.f / 1024;
  p.active.value = false;
  h.run(8);
  p.mode.value = p.mode.Loop;
  p.active.value = true;
  REQUIRE(h.run(12) == std::vector<double>{9, 10, 11, 12, 12, 11, 10, 9, 12, 11, 10, 9});
}

TEST_CASE("Frozen selection cannot reach one frame before the bank", "[rhythm]")
{
  Host<ao::BeatJuggler> h;
  auto& p = h.fx.inputs;
  p.grid.value = 4.f / 1024;
  p.active.value = false;
  h.run(7);
  p.active.value = true;
  p.freeze.value = true;
  p.slice.value = 2;
  h.run(1);
  CHECK(h.fx.outputs.available.value == 1);
}

TEST_CASE("Retrigger shows a held slice even when bypassed", "[rhythm]")
{
  Host<ao::Retrigger> h;
  ao::rhythm::Preview view;
  h.fx.send_message = [&](auto p) { view = p; };
  auto& p = h.fx.inputs;
  p.initial.value = p.final.value = 4.f / 1024;
  p.freeze.value = true;
  CHECK(h.run(64).back() == 4.);
  REQUIRE(view.status());
  CHECK(std::string_view{view.status()} == "Source held");
  p.active.value = false;
  CHECK(h.run(64).back() == 128.);
  REQUIRE(view.status());
  CHECK(std::string_view{view.status()} == "Bypassed - source held");
  CHECK(view.waveform.front() > 0.f);
  p.active.value = true;
  CHECK(h.run(64).front() == 1.);
  p.freeze.value = false;
  p.trigger.values[0].emplace();
  CHECK(h.run(64).front() == 193.);
  REQUIRE(view.status());
  CHECK(std::string_view{view.status()} == "Repeating");
}

TEST_CASE("Retrigger restarts the held attack without recording over it", "[rhythm]")
{
  Host<ao::Retrigger> h;
  auto& p = h.fx.inputs;
  p.initial.value = p.final.value = 4.f / 1024;
  p.freeze.value = true;
  h.run(6);
  p.trigger.values[0].emplace();
  REQUIRE(h.run(4) == std::vector<double>{1, 2, 3, 4});
}

TEST_CASE(
    "Trigger events saturate every frame without a lost or stale restart", "[rhythm]")
{
  Host<ao::HalfTime> h(2, 48000);
  h.fx.inputs.trigger.values.reserve(512);
  for(int i = 0; i < 512; ++i)
    h.fx.inputs.trigger.values[i].emplace();
  auto out = h.run(512, 1);
  for(int i = 0; i < 512; ++i)
    REQUIRE(out[i] == 1001 + i);
  CHECK(h.run(1, 1)[0] == 1512.5);
}

TEST_CASE(
    "Freeze overlaps the reflected tail without changing the loop period", "[rhythm]")
{
  Host<ao::BufferFreeze> h;
  auto& p = h.fx.inputs;
  p.time.value = 6.f / 1024;
  p.fade.value = 2.f / 1024;
  h.run(12);
  REQUIRE(h.run(7) == std::vector<double>{6, 3.5, 3, 4, 5, 6, 6});
}

TEMPLATE_TEST_CASE(
    "Previous always reads the immediately preceding beat", "[rhythm][review]",
    ao::PitchRepeat, ao::Retrigger)
{
  Host<TestType> h;
  auto& p = h.fx.inputs;
  if constexpr(std::is_same_v<TestType, ao::Retrigger>)
    p.initial.value = p.final.value = 4.f / 1024;
  else
  {
    p.time.value = 4.f / 1024;
    p.semitones.value = 0;
  }
  p.capture.value = p.capture.Previous;
  p.active.value = false;
  h.run(8);
  p.active.value = true;
  for(int n = 0; n < 4; ++n)
  {
    p.trigger.values[0].emplace();
    CHECK(h.run(8).front() == 5 + n * 8);
  }
  for(int n = 0; n < 34; ++n)
    h.run(512);
  CHECK(h.run(4) == std::vector<double>{29, 30, 31, 32});
  p.trigger.values[0].emplace();
  auto start = h.clock - 3;
  CHECK(h.run(4).front() == start);
}

TEST_CASE(
    "Freeze and trigger together restart the selected recording", "[rhythm][review]")
{
  Host<ao::Retrigger> h;
  auto& p = h.fx.inputs;
  p.initial.value = p.final.value = 4.f / 1024;
  h.run(10);
  p.freeze.values[2] = true;
  p.trigger.values[2].emplace();
  CHECK(h.run(6) == std::vector<double>{3, 4, 1, 2, 3, 4});
  p.freeze.values.clear();
  p.freeze.value = false;
  p.capture.value = p.capture.Previous;
  p.direction.value = p.direction.Backward;
  p.trigger.values[0].emplace();
  CHECK(h.run(4) == std::vector<double>{16, 15, 14, 13});
  p.freeze.value = true;
  p.trigger.values[0].emplace();
  CHECK(h.run(4) == std::vector<double>{16, 15, 14, 13});
}

TEMPLATE_TEST_CASE(
    "Frozen loops survive trigger and bypass", "[rhythm][review]", ao::BufferFreeze,
    ao::Reverser)
{
  Host<TestType> h;
  auto& p = h.fx.inputs;
  p.time.value = 4.f / 1024;
  h.run(12);
  if constexpr(std::is_same_v<TestType, ao::Reverser>)
    p.freeze.value = true;
  h.run(4);
  p.trigger.values[0].emplace();
  CHECK(h.run(4) == std::vector<double>{1, 2, 3, 4});
  p.active.value = false;
  CHECK(h.run(4) == std::vector<double>{21, 22, 23, 24});
  CHECK(h.fx.outputs.frozen.value);
  p.active.value = true;
  CHECK(h.run(4) == std::vector<double>{1, 2, 3, 4});
}

TEST_CASE("Juggler waits for requested pad before freezing", "[rhythm][review]")
{
  Host<ao::BeatJuggler> h;
  auto& p = h.fx.inputs;
  p.grid.value = 4.f / 1024;
  p.slice.value = 3;
  p.freeze.value = true;
  h.run(12);
  CHECK(h.run(8) == std::vector<double>{1, 2, 3, 4, 1, 2, 3, 4});
  CHECK(h.fx.outputs.available.value == 3);
}

TEST_CASE("Frozen zero delay loops history rather than emitting DC", "[rhythm][review]")
{
  Host<ao::TimeShaper> h;
  auto& p = h.fx.inputs;
  p.cycle.value = 4.f / 1024;
  p.mapping.value = p.mapping.Delay;
  p.manual.value = true;
  h.run(8);
  p.freeze.value = true;
  CHECK(h.run(8) == std::vector<double>{5, 6, 7, 8, 5, 6, 7, 8});
}

TEST_CASE(
    "Swing uses pairs and leaves the final unpaired step straight", "[rhythm][review]")
{
  Host<ao::Gater> h;
  auto& p = h.fx.inputs;
  p.time.value = 4.f / 1024;
  p.length.value = .5f;
  p.swing.value = .5f;
  p.steps.value = 3;
  p.smoothing.value = 0;
  p.levels.value.fill(1);
  const std::vector<double> expected{1, 1, 1, 0, 0, 0, 1, 0, 1, 1, 0, 0};
  CHECK(h.run(12, 0, true) == expected);
  p.sync.value = p.sync.Transport;
  double in[12], out[12];
  std::fill_n(in, 12, 1.);
  p.audio.channel = in;
  h.fx.outputs.audio.channel = out;
  ao::Gater::tick tick{12};
  tick.end_position_in_quarters = 12. / 512;
  tick.tempo = 120;
  h.fx(tick);
  CHECK(std::vector<double>(out, out + 12) == expected);
}

TEST_CASE("Scratch plays live until held, then resumes on release", "[rhythm][review]")
{
  Host<ao::Scratch> h;
  h.fx.inputs.time.value = 5.f / 1024;
  h.fx.inputs.glide.value = 4.f / 1024;
  ao::Scratch::ui ui;
  ao::Scratch::ui::bus bus;
  bus.send_message = [&](bool on) { h.fx.process_message(on); };
  bus.init(ui);
  auto& hand = ui.display;
  hand.transaction.start = [] { };
  hand.transaction.update = [&](float v) { h.fx.inputs.position.value = v; };
  hand.transaction.commit = [] { };
  CHECK(h.run(5) == std::vector<double>{1, 2, 3, 4, 5});
  hand.mouse_press(320, 35);
  CHECK(h.run(4) == std::vector<double>{3.5, 4, 4.5, 5});
  hand.mouse_move(0, 35);
  CHECK(h.run(4) == std::vector<double>{4, 3, 2, 1});
  hand.mouse_release(0, 35);
  CHECK(h.run(3) == std::vector<double>{14, 15, 16});
}

TEST_CASE(
    "Juggler pad hits use the same quarter-note grid as Trigger", "[rhythm][review]")
{
  Host<ao::BeatJuggler> h;
  auto& fx = h.fx;
  fx.inputs.grid.value = 2.f / 1024;
  fx.inputs.scope.value = ao::rhythm::Scope::All;
  fx.inputs.quantize.value = halp::grid_value::note(.25);
  h.run(10);
  double src[]{11, 12, 13, 14, 15, 16}, dst[6]{};
  double *a = src, *b = dst;
  fx.inputs.audio.channel = a;
  fx.outputs.audio.channel = b;
  halp::tick_musical t{};
  t.frames = 6;
  t.end_position_in_quarters = 1.5;
  fx.inputs.pad.values[1] = 2.f;
  fx(t);
  CHECK(std::vector<double>(dst, dst + 6) == std::vector<double>{1, 2, 1, 2, 3, 4});
  ao::BeatJuggler::ui ui;
  ao::BeatJuggler::ui::bus bus;
  bus.send_message = [&](auto hit) { fx.process_message(hit); };
  bus.init(ui);
  ui.pads.mouse_press(260, 17);
  fx.inputs.pad.values.clear();
  t.start_position_in_quarters = 1.5;
  t.end_position_in_quarters = 3.;
  fx(t);
  CHECK(dst[0] == 3);
  CHECK(dst[2] == Catch::Approx(13. * 64 / 127));
  CHECK(fx.outputs.index.value == 7);
}

TEST_CASE("Held ping pong never sticks when Time grows", "[rhythm][review]")
{
  Host<ao::Reverser> h;
  auto& p = h.fx.inputs;
  p.time.value = 4.f / 1024;
  h.run(12);
  p.freeze.value = true;
  p.time.value = 8.f / 1024;
  p.trigger.values[0].emplace();
  CHECK(h.run(8) == std::vector<double>{1, 2, 3, 4, 3, 2, 1, 2});
}

TEST_CASE(
    "A pad hit on the first frame selects the frozen bank depth", "[rhythm][review]")
{
  Host<ao::BeatJuggler> h;
  auto& p = h.fx.inputs;
  p.grid.value = 4.f / 1024;
  p.active.value = false;
  h.run(4);
  p.active.value = true;
  p.freeze.value = true;
  p.pad.values[0] = 3.f;
  h.run(8);
  CHECK(h.run(4) == std::vector<double>{9, 10, 11, 12});
}

TEST_CASE(
    "Frozen delay from empty history uses the first complete window", "[rhythm][review]")
{
  Host<ao::TimeShaper> h;
  auto& p = h.fx.inputs;
  p.cycle.value = 4.f / 1024;
  p.mapping.value = p.mapping.Delay;
  p.manual.value = true;
  p.freeze.value = true;
  h.run(4);
  CHECK(h.run(8) == std::vector<double>{1, 2, 3, 4, 1, 2, 3, 4});
}

TEMPLATE_TEST_CASE(
    "Successive reverse hits use the latest complete history", "[rhythm][review]",
    ao::Reverser, ao::TapeRewind)
{
  Host<TestType> h;
  auto& p = h.fx.inputs;
  if constexpr(std::is_same_v<TestType, ao::Reverser>)
  {
    p.time.value = 4.f / 1024;
    p.mode.value = p.mode.Instant;
  }
  else
  {
    p.range.value = 4.f / 1024;
    p.speed.value = 1.f;
  }
  p.active.value = false;
  h.run(8);
  p.active.value = true;
  CHECK(h.run(4) == std::vector<double>{8, 7, 6, 5});
  p.trigger.values[0].emplace();
  CHECK(h.run(4) == std::vector<double>{12, 11, 10, 9});
}

TEST_CASE("Scratch can grab again immediately after release", "[rhythm][review]")
{
  Host<ao::Scratch> h;
  h.fx.inputs.time.value = 4.f / 1024;
  h.fx.inputs.glide.value = 3.f / 1024;
  h.fx.inputs.position.value = 1.f;
  h.run(4);
  h.fx.process_message(true);
  CHECK(h.run(3) == std::vector<double>{3, 3.5, 4});
  h.fx.process_message(false);
  CHECK(h.run(1).front() == 8.);
  h.fx.inputs.position.value = 0.f;
  h.fx.process_message(true);
  CHECK(h.run(3) == std::vector<double>{7, 6, 5});
}

TEST_CASE(
    "Manual launch is quantized independently from a timestamped hit", "[rhythm][grid]")
{
  const bool all = GENERATE(false, true);
  Host<ao::HalfTime> h;
  auto& fx = h.fx;
  auto& p = fx.inputs;
  REQUIRE(p.scope.value == p.scope.GUI);
  REQUIRE(p.quantize.value == halp::grid_value::note(.25));
  if(all)
    p.scope.value = p.scope.All;
  double src[]{1, 2, 3, 4, 5, 6, 7, 8}, dst[8]{};
  double *a = src, *b = dst;
  p.audio.channel = a;
  fx.outputs.audio.channel = b;
  halp::tick_musical t{};
  t.frames = 2;
  t.end_position_in_quarters = .5;
  fx(t);
  p.audio.channel += 2;
  fx.outputs.audio.channel += 2;
  t.frames = 6;
  t.start_position_in_quarters = .5;
  t.end_position_in_quarters = 2.;
  p.trigger.ui_impulse = true;
  p.trigger.values[0].emplace();
  p.trigger.values[3].emplace();
  fx(t);
  CHECK(dst[2] == (all ? 2. : 3.));
  CHECK(dst[4] == 5.);
  CHECK(dst[5] == (all ? 5.5 : 6.));
}

TEST_CASE(
    "Fixed pad bank survives pad changes and Clear removes old history",
    "[rhythm][bank]")
{
  Host<ao::BeatJuggler> h;
  auto& p = h.fx.inputs;
  REQUIRE(p.quantize.value == halp::grid_value::note(.125));
  p.grid.value = 2. / 1024;
  p.fixed.value = true;
  p.bankSize.value = 2;
  h.run(12);
  p.pad.values[0] = 2.f;
  REQUIRE(h.run(2) == std::vector<double>{1, 2});
  p.pad.values.clear();
  p.clear.value = true;
  REQUIRE(h.run(3) == std::vector<double>{15, 16, 17});
  CHECK(h.fx.outputs.available.value == 0);
  CHECK_FALSE(h.fx.outputs.frozen.value);
  p.clear.value = false;
  h.run(8);
  p.pad.values[0] = 2.f;
  CHECK(h.run(2) == std::vector<double>{18, 19});
}

TEST_CASE(
    "A moving crossfade continues the old half-speed read across a block split",
    "[rhythm][fade]")
{
  Host<ao::HalfTime> h;
  h.fx.inputs.fade.value = 4. / 1024;
  h.run(10);
  h.fx.inputs.active.value = false;
  CHECK(h.run(2) == std::vector<double>{6., 7.875});
  CHECK(h.run(3) == std::vector<double>{10., 12.375, 15.});
}

TEST_CASE(
    "Variable-rate sinc rejects folded tones in either direction", "[rhythm][filter]")
{
  const int speed = GENERATE(-8, -4, -2, 2, 4, 8);
  auto tone = [&](double relative) {
    const double omega = std::numbers::pi * relative / std::abs(speed);
    double peak{};
    for(int i = 0; i < 64; ++i)
    {
      const double x = 1000.25 + i * speed;
      double y = ao::rhythm::Sinc::table().sample(
          x, speed, [&](int j) { return std::sin(omega * j); });
      peak = std::max(peak, std::abs(y - (relative < 1. ? std::sin(omega * x) : 0.)));
    }
    return peak;
  };
  CHECK(tone(.5) < .001);
  CHECK(tone(1.5) < .001);
}

TEST_CASE("Gater ties keep the gate open until the next level", "[rhythm][pattern]")
{
  Host<ao::Gater> h;
  auto& p = h.fx.inputs;
  p.steps.value = 2;
  p.length.value = .5;
  p.time.value = 4. / 1024;
  p.smoothing.value = 0.;
  p.levels.value[1] = .5;
  p.ties.value[0] = true;
  CHECK(h.run(8, 0, true) == std::vector<double>{1, 1, 1, 1, .5, .5, 0, 0});
}

TEST_CASE("Permutation uses each slice of a single bank once", "[rhythm][pattern]")
{
  Host<ao::Shuffler> h;
  auto& p = h.fx.inputs;
  p.active.value = false;
  p.minimum.value = p.maximum.value = 2. / 1024;
  p.capture.value = p.capture.Previous;
  p.steps.value = 4;
  p.mode.value = p.mode.Permutation;
  p.pitch.value = p.reverse.value = 0.;
  h.run(8);
  p.active.value = true;
  auto out = h.run(8);
  for(int i = 0; i < 8; i += 2)
    CHECK(out[i + 1] == out[i] + 1.);
  std::sort(out.begin(), out.end());
  CHECK(out == std::vector<double>{1, 2, 3, 4, 5, 6, 7, 8});
}

TEST_CASE("Stepped rolls latch a power-of-two period at each repeat", "[rhythm][music]")
{
  Host<ao::Retrigger> h;
  auto& p = h.fx.inputs;
  p.ramp.value = p.ramp.Stepped;
  p.initial.value = 8. / 1024;
  p.final.value = 2. / 1024;
  p.transition.value = 16. / 1024;
  CHECK(h.run(20) == std::vector<double>{1, 2, 3, 4, 5, 6, 7, 8, 1, 2,
                                         3, 4, 1, 2, 3, 4, 1, 2, 1, 2});
}

TEST_CASE("A previous phrase can be compressed with unpitched grains", "[rhythm][music]")
{
  Host<ao::BeatStretch> h;
  auto& p = h.fx.inputs;
  p.stretch.value = .5;
  p.beat.value = 8. / 1024;
  p.grain.value = 2. / 1024;
  h.run(16);
  CHECK(h.run(8) == std::vector<double>{1, 2, 4, 6, 8, 10, 12, 14});
}

TEST_CASE("Pitch quantization is relative to the captured note", "[rhythm][music]")
{
  ao::rhythm::Scale s;
  s.value = s.Major;
  CHECK(s.snap(6.) == 5.);
  CHECK(s.snap(-1.) == -1.);
  s.value = s.Minor;
  CHECK(s.snap(4.) == 3.);
  CHECK(s.snap(-1.) == -2.);
}

TEST_CASE(
    "Pitch Repeat applies the selected scale to played intervals", "[rhythm][music]")
{
  Host<ao::PitchRepeat> h;
  auto& p = h.fx.inputs;
  p.time.value = 8. / 1024;
  p.semitones.value = -3;
  p.scale.value = p.scale.Minor;
  const auto samples = h.run(12);
  CHECK(samples[8] == 1.);
  CHECK(samples[9] == Catch::Approx(1. + std::exp2(-4. / 12.)));
}

TEST_CASE(
    "Switching away from Delay waits for the first complete window", "[rhythm][shaper]")
{
  Host<ao::TimeShaper> h;
  auto& p = h.fx.inputs;
  p.cycle.value = 8. / 1024;
  p.mapping.value = p.mapping.Delay;
  h.run(2);
  p.mapping.value = p.mapping.Speed;
  p.manual.value = true;
  p.position.value = .75;
  CHECK(h.run(10) == std::vector<double>{3, 4, 5, 6, 7, 8, 1, 2, 3, 4});
}

TEST_CASE(
    "A repeat shorter than Fade still reaches its captured level", "[rhythm][fade]")
{
  Host<ao::Retrigger> h;
  auto& p = h.fx.inputs;
  p.initial.value = p.final.value = 4. / 1024;
  p.fade.value = 10. / 1024;
  h.run(8);
  p.trigger.values[0].emplace();
  const auto samples = h.run(12, 0, true);
  CHECK(samples[3] == 1.);
  CHECK(samples[7] == 1.);
}

TEST_CASE("Rhythm window handles follow the inset waveform after resize", "[rhythm][ui]")
{
  ao::rhythm::WindowEdit edit;
  edit.values = {.75, .25};
  int handle = -1;
  double value = -1.;
  edit.transaction.start = [] {};
  edit.transaction.commit = [] {};
  edit.transaction.update = [&](int i, double v) { handle = i; value = v; };
  for(double w : {240., 460., 800.})
  {
    edit.set_width(w);
    CHECK(edit.width() == std::max(320., w));
    edit.mouse_press(edit.x_of(.25), edit.top);
    CHECK(handle == 1);
    CHECK(value == Catch::Approx(.25));
    edit.mouse_move(-1., edit.top);
    CHECK(value == 0.);
    edit.mouse_release(0., edit.top);
    edit.mouse_press(edit.width(), edit.top);
    CHECK(handle == 0);
    CHECK(value == 1.);
    edit.mouse_release(edit.width(), edit.top);
  }
}

TEST_CASE("Rhythm editors use distinct theme shades", "[rhythm][ui]")
{
  enum class Color { EditableValueMid, EditableValueDark };
  CHECK(avnd::get_color(halp::colors::editable_value_mid) == avnd::color_type::editable_value_mid);
  CHECK(avnd::get_color(halp::colors::editable_value_dark) == avnd::color_type::editable_value_dark);
  CHECK(avnd::get_color(Color::EditableValueMid) == avnd::color_type::editable_value_mid);
  CHECK(avnd::get_color(Color::EditableValueDark) == avnd::color_type::editable_value_dark);
}

TEST_CASE("Tape peaks include every frame across wrap, partial copies and replacement", "[rhythm][preview]")
{
  ao::rhythm::LiveTape tape;
  tape.prepare({.rate = 48000.});
  tape.ring = 24013;
  for(int i = 0; i < tape.ring; ++i)
    tape.record(i, i % 613 == 0 ? 1. : i % 197 == 1 ? -.75 : .125);
  ao::rhythm::Slice slice{20003, 24000};
  auto compare = [&] {
    ao::rhythm::Preview p;
    tape.envelope(slice, p);
    REQUIRE(p.recorded);
    for(int j = 0; j < p.bins; ++j)
    {
      double lo = 1., hi = -1.;
      for(int k = j * slice.size / p.bins; k < (j + 1) * slice.size / p.bins; ++k)
      {
        double sample = tape.history[tape.address(slice, k)];
        lo = std::min(lo, sample);
        hi = std::max(hi, sample);
      }
      REQUIRE(p.minimum[j] == lo);
      REQUIRE(p.waveform[j] == hi);
    }
  };
  compare();
  for(int i = 0; i < 1357; ++i)
    tape.preserve(slice);
  for(int i = 0; i < tape.ring; ++i)
    tape.record(i, 0.);
  compare();
  for(int i = 0; i < tape.saved; ++i)
    tape.cache(i, -.25);
  compare();
}

TEST_CASE("MIDI velocity follows quantized pad launches, Clear wins", "[rhythm][midi]")
{
  Host<ao::BeatJuggler> h;
  auto& fx = h.fx;
  auto& p = fx.inputs;
  p.grid.value = 2. / 1024;
  p.fixed.value = true;
  p.bankSize.value = 2;
  p.velocity.value = 1.;
  p.firstNote.value = 60;
  p.scope.value = ao::rhythm::Scope::All;
  p.quantize.value = halp::grid_value::note(.25);
  h.run(12);
  double src[8]{}, dst[8]{};
  p.audio.channel = src;
  fx.outputs.audio.channel = dst;
  halp::tick_musical t{};
  t.frames = 8;
  t.end_position_in_quarters = 2.;
  p.midi.push_back({{0x90, 61, 64}, 2});
  fx(t);
  CHECK(dst[2] == 3.);
  CHECK(dst[4] == Catch::Approx(64. / 127));
  CHECK(dst[5] == Catch::Approx(128. / 127));
  p.clear.value = true;
  fx(t);
  CHECK(fx.queued == 0);
  CHECK(fx.outputs.available.value == 0);
  CHECK(fx.outputs.index.value == 0);
  p.clear.value = false;
  p.midiEnabled.value = false;
  fx(t);
  CHECK(fx.number == 1);
}

TEST_CASE("Beat Juggler can hold 64 eighth notes at 120 BPM", "[rhythm][bank64]")
{
  Host<ao::BeatJuggler> h;
  auto& p = h.fx.inputs;
  p.grid.value = .25;
  p.fixed.value = true;
  p.bankSize.value = 64;
  for(int n = 0; n < 32; ++n)
    h.run(512);
  h.fx.process_message({64});
  CHECK(h.run(3) == std::vector<double>{1., 2., 3.});
  CHECK(h.fx.outputs.available.value == 64);
  CHECK(h.fx.outputs.index.value == 64);
  p.midi.push_back({{0x9f, 98, 127}, 1});
  CHECK(h.run(3) == std::vector<double>{4., 257., 258.});
  p.midi.midi_messages.clear();
  p.midi.push_back({{0x90, 99, 127}, 2});
  CHECK(h.run(4) == std::vector<double>{259., 260., 1., 2.});
}

TEST_CASE("Beat Juggler 8x8 pad hit targets and resizable rolling bank", "[rhythm][bank64]")
{
  ao::rhythm::Pads pads;
  pads.set_width(587.);
  int hit{};
  pads.hit = [&](auto press) { hit = press.number; };
  CHECK(pads.preferred_height() == 68.);
  for(int size = 1; size <= 64; ++size)
  {
    CAPTURE(size);
    pads.bankSize = size;
    const int rows = (size + 7) / 8;
    REQUIRE(pads.preferred_height() == 34. * rows);
    for(int n = 0; n < rows * 8; ++n)
    {
      hit = 0;
      pads.mouse_press((n % 8 + .5) * pads.width() / 8., (n / 8 + .5) * 34.);
      CHECK(hit == (n < size ? n + 1 : 0));
    }
    hit = 0;
    pads.mouse_press(10., pads.preferred_height());
    CHECK(hit == 0);
  }
  Host<ao::BeatJuggler> h;
  auto& p = h.fx.inputs;
  p.grid.value = .5;
  p.bankSize.value = 64;
  for(int n = 0; n < 81; ++n)
    h.run(512);
  p.pad.values[3] = 64.f;
  auto audio = h.run(8);
  CHECK(h.fx.outputs.available.value == 64);
  // Pad 64 still holds its first take. Base Slice below counts back instead.
  CHECK(audio[3] == 63 * 512 + 1);
  p.pad.values.clear();
  p.bankSize.value = 8;
  h.run(4);
  CHECK(h.fx.outputs.available.value == 8);
  CHECK(h.fx.outputs.index.value == 1);
  p.bankSize.value = 64;
  p.slice.value = 64;
  CHECK(h.run(1).front() == (81 - 64) * 512 + 13);
}

TEST_CASE("Scratch: release preserves the reached position, not the target", "[rhythm][scratch]")
{
  Host<ao::Scratch> h;
  auto& p = h.fx.inputs;
  p.time.value = 9.f / 1024;
  p.glide.value = 4.f / 1024;
  ao::Scratch::ui ui;
  ao::Scratch::ui::bus bus;
  bus.send_message = [&](bool b) { h.fx.process_message(b); };
  bus.init(ui);
  auto& hand = ui.display;
  hand.transaction.start = [] {};
  hand.transaction.update = [&](float v) { p.position.value = v; };
  hand.transaction.commit = [] {};
  CHECK(p.position.value == .5f);
  CHECK(hand.value == .5f);
  CHECK(h.run(9).front() == 1.);
  hand.mouse_press(320, 30);
  CHECK(h.run(2) == std::vector<double>{6., 7.});
  hand.mouse_release(320, 30);
  CHECK(h.run(1).front() == 12.);
  CHECK(h.fx.outputs.position.value == .75f);
  // A new 5-frame slice has values 8..12. Resume from .75, i.e. 11,
  // and start moving left immediately, without restarting at sample 8.
  p.time.value = 5.f / 1024;
  hand.mouse_press(0, 30);
  CHECK(h.run(1).front() == 10.25);
  CHECK(h.run(3) == std::vector<double>{9.5, 8.75, 8.});
  hand.mouse_release(0, 30);
  CHECK(h.run(1).front() == 17.);
}

TEST_CASE("Scratch: one-frame cable events survive Fade and carry across callbacks", "[rhythm][scratch]")
{
  Host<ao::Scratch> h;
  auto& p = h.fx.inputs;
  p.time.value = 9.f / 1024;
  p.fade.value = .0025;
  p.glide.value = 0.;
  CHECK(h.run(9).front() == 1.);
  p.position.value = p.position.values[0] = .625f;
  CHECK(h.run(1).front() == 6.);
  p.glide.value = 4.f / 1024;
  p.position.value = p.position.values[0] = .125f;
  CHECK(h.run(1).front() == 5.);
  CHECK(h.run(3) == std::vector<double>{4., 3., 2.});
  CHECK(h.fx.outputs.position.value == .125f);
  CHECK(h.run(4).back() == 18.);
}

TEST_CASE("Shuffler spread preserves variable step boundaries through repeats", "[rhythm][spread]")
{
  Host<ao::Shuffler> h{2};
  auto& p = h.fx.inputs;
  p.minimum.value = 4.f / 1024;
  p.maximum.value = 16.f / 1024;
  p.minimum.sync = p.maximum.sync = true;
  p.spread.value = p.shuffle.value = 1.f;
  p.repeat.value = .5f;
  int different{};
  for(int n = 0; n < 128; ++n)
  {
    h.run(13);
    const auto& right = h.instance.effect[1];
    REQUIRE(h.fx.position == right.position);
    REQUIRE(h.fx.length == right.length);
    different += (h.fx.replay != right.replay);
  }
  CHECK(different > 0);
}

TEMPLATE_TEST_CASE("Stereo spread is reproducible and leaves the first voice alone",
                   "[rhythm][spread]", ao::Scatter, ao::Shuffler)
{
  auto render = [](int channel, int size, float spread, int seed) {
    Host<TestType> h{channel + 1};
    auto& p = h.fx.inputs;
    p.spread.value = spread;
    p.seed.value = seed;
    if constexpr(std::is_same_v<TestType, ao::Scatter>)
    {
      p.grid.value = 8.f / 1024;
      p.randomCount.value = p.randomPitch.value = true;
      p.ratchets.value = 5;
      p.jitter.value = .5f;
    }
    else
    {
      p.minimum.value = p.maximum.value = 8.f / 1024;
    }
    std::vector<double> out;
    out.reserve(512);
    for(int i = 0; i < 512; i += size)
    {
      auto b = h.run(size, channel);
      out.insert(out.end(), b.begin(), b.end());
    }
    return out;
  };
  CHECK(render(0, 64, 0.f, 42) == render(0, 64, 1.f, 42));
  CHECK(render(1, 1, .6f, 42) == render(1, 512, .6f, 42));
  CHECK(render(1, 64, 0.f, 42) != render(1, 64, 1.f, 42));
  CHECK(render(1, 64, 1.f, 42) != render(1, 64, 1.f, 43));
}

TEST_CASE("Shuffler repeats wrap the original cache across changing step sizes", "[rhythm][spread]")
{
  Host<ao::Shuffler> h;
  auto& p = h.fx.inputs;
  p.minimum.value = p.maximum.value = p.range.value = 4.f / 1024;
  p.shuffle.value = p.repeat.value = 1.f;
  p.reverse.value = 0.f;
  REQUIRE(h.run(8) == std::vector<double>{1, 2, 3, 4, 1, 2, 3, 4});
  p.minimum.value = p.maximum.value = 10.f / 1024;
  CHECK(h.run(10) == std::vector<double>{1, 2, 3, 4, 1, 2, 3, 4, 1, 2});
  p.minimum.value = p.maximum.value = 2.f / 1024;
  CHECK(h.run(4) == std::vector<double>{1, 2, 1, 2});
}

TEST_CASE("Beat Juggler pad press height sets the launched gain", "[rhythm][pad-y]")
{
  Host<ao::BeatJuggler> h;
  auto& fx = h.fx;
  fx.inputs.grid.value = 4.f / 1024;
  fx.inputs.fixed.value = true;
  h.run(65);
  ao::BeatJuggler::ui ui;
  ao::BeatJuggler::ui::bus bus;
  bus.send_message = [&](auto hit) { fx.process_message(hit); };
  bus.init(ui);
  auto play = [&](double y) {
    REQUIRE(ui.pads.mouse_press(20., y));
    return h.run(1).front();
  };
  // Pad 1 starts at frame 61, pad 9 at frame 29 in the fixed bank.
  CHECK(play(1.) == Catch::Approx(61. / 127));
  CHECK(play(17.) == Catch::Approx(61. * 64 / 127));
  CHECK(play(33.) == 61.);
  CHECK(play(51.) == Catch::Approx(29. * 64 / 127));
  CHECK_FALSE(ui.pads.mouse_press(20., 34.));
}

TEST_CASE("Beat Juggler shows the recording destination separately from playback",
          "[rhythm][write-pad]")
{
  Host<ao::BeatJuggler> h;
  auto& fx = h.fx;
  auto& p = fx.inputs;
  p.grid.value = 64.f / 1024;
  p.bankSize.value = 3;
  ao::BeatJuggler::ui ui;
  fx.send_message = [&](auto preview) { ao::BeatJuggler::ui::bus::process_message(ui, preview); };
  auto record = [&](int frames) {
    h.run(frames);
    return ui.pads.preview.writing;
  };
  SECTION("Rolling slots advance, retain their takes, and wrap")
  {
    CHECK(record(64) == 1);
    CHECK(record(64) == 2);
    CHECK(record(64) == 3);
    fx.process_message({1});
    CHECK(h.run(64).front() == 1.);
    CHECK(ui.pads.preview.writing == 1);
    fx.process_message({2});
    CHECK(h.run(64).front() == 65.);
    CHECK(ui.pads.preview.writing == 2);
    fx.process_message({1});
    CHECK(h.run(64).front() == 193.);
    CHECK(ui.pads.preview.index == 1);
    CHECK(ui.pads.preview.writing == 3);
    p.freeze.value = true;
    CHECK(record(64) == 0);
    p.freeze.value = false;
    CHECK(record(64) == 1);
    CHECK(record(64) == 2);
    fx.process_message({1});
    CHECK(h.run(1).front() == 449.);
    p.clear.value = true;
    CHECK(record(64) == 0);
    p.clear.value = false;
    CHECK(record(64) == 1);
    ui.stop();
    CHECK(ui.pads.preview.writing == 0);
  }
  SECTION("A fixed bank fills oldest first, then stops")
  {
    p.fixed.value = true;
    CHECK(record(64) == 3);
    CHECK(record(64) == 2);
    CHECK(record(64) == 1);
    CHECK(record(64) == 0);
    fx.process_message({3});
    CHECK(h.run(1).front() == 1.);
    fx.process_message({1});
    CHECK(h.run(1).front() == 129.);
  }
  SECTION("Fixed recording only uses pads that fit in history")
  {
    p.fixed.value = true;
    p.bankSize.value = 64;
    p.grid.value = 2.;
    CHECK(record(64) == 16);
  }
}

TEMPLATE_TEST_CASE(
    "A 50 ms fade protects internal wraps and transitions on a sine", "[rhythm][fade]",
    ao::BeatJuggler, ao::BufferFreeze, ao::Retrigger, ao::PitchRepeat, ao::Shuffler,
    ao::Scatter, ao::TimeShaper, ao::Reverser, ao::HalfTime, ao::TapeRewind,
    ao::TapeStop, ao::VinylBrake, ao::BeatStretch, ao::Scratch, ao::Modulator, ao::Gater)
{
  Host<TestType> h(1, 48000.);
  auto& p = h.fx.inputs;
  p.fade.value = .05f;
  // 110.25 cycles per slice. The endpoints differ even at unity gain.
  h.tone = 441. / 48000.;
  if constexpr(std::is_same_v<TestType, ao::BeatJuggler>)
  {
    p.grid.value = .25;
    p.speed.value = GENERATE(1.f, .5f, 1.5f, 2.f);
    p.reverse.value = GENERATE(false, true);
  }
  else if constexpr(std::is_same_v<TestType, ao::BufferFreeze>)
  {
    p.time.value = .25;
    p.speed.value = GENERATE(-.5f, 1.5f);
  }
  else if constexpr(std::is_same_v<TestType, ao::PitchRepeat>)
  {
    p.time.value = .25;
    p.semitones.value = 12.f;
    p.steps.value = 2;
    p.decay.value = .2f;
  }
  else if constexpr(std::is_same_v<TestType, ao::Retrigger>)
  {
    p.initial.value = p.final.value = .25;
    p.pitch.value = 12.f;
  }
  else if constexpr(std::is_same_v<TestType, ao::Scatter>)
  {
    p.grid.value = .25;
    p.pitch.value = p.chance.value = 1.f;
    p.reverse.value = p.repeat.value = 0.f;
    p.semitones.value = 12.f;
  }
  else if constexpr(std::is_same_v<TestType, ao::Shuffler>)
  {
    p.minimum.value = p.maximum.value = .25;
    p.shuffle.value = p.pitch.value = 1.f;
    p.pitchRange.value = 12.f;
    p.reverse.value = 0.f;
  }
  else if constexpr(std::is_same_v<TestType, ao::TimeShaper>)
  {
    p.mapping.value = p.mapping.Delay;
    p.cycle.value = .25;
    p.freeze.value = true;
    p.manual.value = true;
    p.position.value = 0.f;
  }
  else if constexpr(std::is_same_v<TestType, ao::TapeRewind>)
    p.speed.value = 2.f;
  else if constexpr(std::is_same_v<TestType, ao::Scratch>)
  {
    p.touch.value = true;
    p.time.value = .125;
    p.glide.value = .125;
  }
  double previous{}, peak{}, energy{};
  int at{};
  for(int n = 0; n < 400; ++n)
  {
    if constexpr(std::is_same_v<TestType, ao::BeatJuggler>)
    {
      if(n == 125 || n == 226 || n == 227)
        h.fx.process_message({2, n == 226 ? 127 : 64});
    }
    if constexpr(std::is_same_v<TestType, ao::Scratch>)
      if(n == 125)
        p.position.values[0] = .75f;
    if(n == 325 || n == 350)
      p.active.value = n == 350;
    auto samples = h.run(256);
    for(int i = 0; i < 256; ++i)
    {
      const double v = samples[i];
      if((n || i) && std::abs(v - previous) > peak)
      {
        peak = std::abs(v - previous);
        at = n * 256 + i;
      }
      energy += v * v;
      previous = v;
    }
  }
  CAPTURE(at);
  CHECK(energy > 100.);
  // The maximum step for the input at 2x is 0.116, plus interpolation margin.
  CHECK(peak < .14);
}

TEMPLATE_TEST_CASE("Unprocessed steps stay sample-identical with Fade enabled",
                   "[rhythm][fade]", ao::Scatter, ao::Shuffler)
{
  Host<TestType> h;
  auto& p = h.fx.inputs;
  p.fade.value = .05f;
  if constexpr(std::is_same_v<TestType, ao::Scatter>)
    p.chance.value = 0.f;
  else
    p.shuffle.value = 0.f;
  const auto samples = h.run(512);
  for(int i = 0; i < 512; ++i)
    REQUIRE(samples[i] == i + 1.);
}

TEST_CASE("Beat Juggler: a soft hit stays soft across repeated and interrupted fades",
          "[rhythm][fade]")
{
  Host<ao::BeatJuggler> h;
  auto& p = h.fx.inputs;
  p.fade.value = .05f;
  p.grid.value = .125f;
  h.run(512, 0, true);
  h.fx.process_message({2, 32});
  h.run(91, 0, true);
  const auto loop = h.run(512, 0, true);
  for(double v : loop)
    REQUIRE(v == Catch::Approx(32. / 127));
  h.fx.process_message({1, 127});
  auto end = h.run(13, 0, true).back();
  h.fx.process_message({2, 1});
  const auto retrigger = h.run(64, 0, true);
  CHECK(retrigger.front() == end);
  CHECK(retrigger.back() == Catch::Approx(1. / 127));
}

TEST_CASE("Reverser Fade softens both PingPong turns without retiming them",
          "[rhythm][fade][reverser]")
{
  const float speed = GENERATE(.5f, 1.f, 2.f);
  Host<ao::Reverser> h;
  auto& p = h.fx.inputs;
  p.time.value = 128.f / 1024;
  p.a.value = .25f;
  p.b.value = .75f;
  p.speed.value = speed;
  p.fade.value = 16.f / 1024;
  // Use preroll so the forward pass can run faster than the write head.
  p.active.value = false;
  h.run(128, 0, true);
  p.active.value = true;
  p.freeze.value = true;
  // The initial forward pass crosses A without turning. Only the return
  // from B should fade at A. Split the callback just before each endpoint.
  const int b = int(std::ceil(95. / speed));
  const int leg = int(std::ceil(63. / speed));
  const auto forward = h.run(b, 0, true);
  CHECK(forward[int(32 / speed)] == 1.);
  CHECK(forward[b - 9] == 1.);
  CHECK(forward[b - 4] < 1.);
  const auto reverse = h.run(leg, 0, true);
  CHECK(h.fx.direction == -1);
  CHECK(reverse.front() == 0.);
  CHECK(reverse[4] == Catch::Approx(.5));
  CHECK(reverse[8] == 1.);
  CHECK(reverse[leg - 4] < 1.);
  const auto returning = h.run(10, 0, true);
  CHECK(h.fx.direction == 1);
  CHECK(returning.front() == 0.);
  CHECK(returning[4] > 0.);
  CHECK(returning[4] < 1.);
  CHECK(returning[9] == 1.);
}

TEST_CASE("Reverser Fade changes the default PingPong sine at both endpoints",
          "[rhythm][fade][reverser]")
{
  auto render = [](float fade) {
    Host<ao::Reverser> h{1, 48000.};
    h.tone = 441. / 48000.;
    h.fx.inputs.fade.value = fade;
    std::vector<double> samples;
    for(int i = 0; i < 50; ++i)
    {
      auto block = h.run(256);
      samples.insert(samples.end(), block.begin(), block.end());
    }
    return samples;
  };
  const auto dry = render(0.f);
  const auto shortFade = render(.0025f);
  const auto longFade = render(.05f);
  for(int turn : {5999, 11998})
  {
    CAPTURE(turn);
    CHECK(std::abs(dry[turn]) > .01);
    CHECK(std::abs(longFade[turn]) < 1e-8);
    CHECK(std::abs(shortFade[turn - 30]) < std::abs(dry[turn - 30]));
    CHECK(shortFade[turn - 600] == dry[turn - 600]);
    CHECK(longFade[turn - 600] == Catch::Approx(.5 * dry[turn - 600]));
    CHECK(longFade[turn + 600] == Catch::Approx(.5 * dry[turn + 600]));
    CHECK(longFade[turn - 1200] == dry[turn - 1200]);
  }
}

TEST_CASE("Reverser Fade follows a fast first pass limited by live capture",
          "[rhythm][fade][reverser]")
{
  Host<ao::Reverser> h;
  auto& p = h.fx.inputs;
  p.time.value = 128.f / 1024;
  p.speed.value = 2.f;
  p.fade.value = 16.f / 1024;
  const auto forward = h.run(126, 0, true);
  CHECK(forward[118] == 1.);
  CHECK(forward[122] == Catch::Approx(.5));
  CHECK(h.run(1, 0, true).front() == 0.);
  CHECK(h.fx.direction == -1);
  CHECK(h.run(8, 0, true).back() == 1.);
}

TEST_CASE("Scratch: Trigger at centre leaves idle live audio untouched",
          "[rhythm][scratch][scratch-trigger]")
{
  Host<ao::Scratch> h(1, 44100.);
  h.tone = 441. / 44100.;
  auto& p = h.fx.inputs;
  p.fade.value = GENERATE(.0025f, .05f);
  p.time.value = .125f;
  for(int n = 0; n < 20; ++n)
    h.run(512);
  p.trigger.values[16].emplace();
  const int start = h.clock;
  const auto samples = h.run(256);
  CHECK_FALSE(h.fx.slice.size);
  double error{};
  for(int i = 0; i < 256; ++i)
    error = std::max(error, std::abs(samples[i] - std::sin(.1 + (start + i) * h.tone * 2. * std::numbers::pi)));
  CHECK(error < 1e-12);
}

TEST_CASE("Scratch: Trigger launches from centre and Hold reuses the captured take",
          "[rhythm][scratch][scratch-trigger]")
{
  Host<ao::Scratch> h;
  auto& p = h.fx.inputs;
  p.time.value = 9.f / 1024;
  p.glide.value = 4.f / 1024;
  h.run(9);
  p.position.value = 1.f;
  SECTION("An unheld launch waits for the impulse and then returns live")
  {
    p.trigger.values[2].emplace();
    CHECK(h.run(8) == std::vector<double>{10, 11, 8, 9, 10, 11, 16, 17});
    CHECK_FALSE(h.fx.slice.size);
    p.trigger.values[0].emplace();
    CHECK(h.run(5) == std::vector<double>{14, 15, 16, 17, 22});
  }
  SECTION("Hold keeps the same take and parks after movement")
  {
    p.touch.value = true;
    CHECK(h.run(6) == std::vector<double>{6, 7, 8, 9, 0, 0});
    p.trigger.values[1].emplace();
    CHECK(h.run(6) == std::vector<double>{0, 6, 7, 8, 9, 0});
    p.touch.value = false;
    CHECK(h.run(1).front() == 22.);
  }
  SECTION("Same-frame Position and Hold select the launch target and source")
  {
    p.touch.value = true;
    h.run(6);
    p.touch.values[1] = false;
    p.position.values[1] = 0.f;
    p.trigger.values[1].emplace();
    CHECK(h.run(6) == std::vector<double>{0, 11, 10, 9, 8, 21});
  }
  SECTION("An activation is not a Trigger")
  {
    p.active.values[0] = false;
    p.active.values[2] = true;
    CHECK(h.run(6) == std::vector<double>{10, 11, 12, 13, 14, 15});
    CHECK_FALSE(h.fx.slice.size);
  }
}

TEST_CASE("Scratch: Hold brakes the live tape without delaying capture", "[rhythm][scratch][brake]")
{
  Host<ao::Scratch> h;
  auto& fx = h.fx;
  auto& p = fx.inputs;
  REQUIRE(p.brake.value == 0.);
  p.brake.value = 9.f / 1024;
  p.time.value = 9.f / 1024;
  p.glide.value = 4.f / 1024;
  h.run(12);
  p.touch.values[2] = true;
  CHECK(h.run(4) == std::vector<double>{13., 14., 15., 16.});
  p.touch.values.clear();
  p.touch.value = true;
  REQUIRE(fx.slice.size == 9);
  const int start = fx.slice.start;
  CHECK(fx.outputs.speed.value == .875f);
  SECTION("Brake length and speed survive callback splits and a held control")
  {
    CHECK(h.run(3) == std::vector<double>{16.875, 17.625, 18.25});
    CHECK(fx.outputs.speed.value == .5f);
    CHECK(h.run(4) == std::vector<double>{18.75, 19.125, 19.375, 0.});
    CHECK(fx.outputs.speed.value == 0.f);
    CHECK(h.run(8) == std::vector<double>(8, 0.));
    CHECK(fx.slice.start == start);
  }
  SECTION("Releasing early returns to live immediately")
  {
    p.touch.value = false;
    CHECK(h.run(2) == std::vector<double>{17., 18.});
    CHECK_FALSE(fx.slice.size);
  }
  SECTION("Position and Trigger can take over during braking")
  {
    p.position.value = 1.f;
    if(GENERATE(false, true))
      p.trigger.values[0].emplace();
    CHECK(h.run(5) == std::vector<double>{11., 12., 13., 14., 0.});
    CHECK(fx.slice.start == start);
  }
}
