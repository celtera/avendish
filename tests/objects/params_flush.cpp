/* SPDX-License-Identifier: GPL-3.0-or-later OR BSL-1.0 OR CC0-1.0 OR CC-PDCC OR 0BSD */

// clap_plugin_params::flush must apply the input parameter events even when
// the plug-in is deactivated (main-thread case): values change and are
// visible through get_value afterwards.

#include <avnd/binding/clap/audio_effect.hpp>

#include <catch2/catch_all.hpp>

namespace
{
struct FlushFx
{
  static consteval auto name() { return "FlushFx"; }
  static consteval auto c_name() { return "flush_fx"; }
  static consteval auto uuid() { return "b3a5df20-6c1f-45e2-9f6e-2b8c92f0a5d3"; }

  struct
  {
    struct
    {
      static consteval auto name() { return "Gain"; }
      struct range
      {
        float min = 0.f, max = 1.f, init = 0.25f;
      };
      float value = 0.25f;
    } gain;
  } inputs;
  struct
  {
  } outputs;
  void operator()(int) { }
};

const clap_host fake_host{
    .clap_version = CLAP_VERSION,
    .host_data = nullptr,
    .name = "test-host",
    .vendor = "avnd",
    .url = "",
    .version = "1.0",
    .get_extension = [](const clap_host*, const char*) -> const void* {
      return nullptr;
    },
    .request_restart = [](const clap_host*) {},
    .request_process = [](const clap_host*) {},
    .request_callback = [](const clap_host*) {},
};

struct event_list
{
  clap_event_param_value_t ev{};
  clap_input_events_t in{
      .ctx = this,
      .size = [](const clap_input_events_t*) -> uint32_t { return 1; },
      .get = [](const clap_input_events_t* list,
                uint32_t) -> const clap_event_header_t* {
        return &static_cast<event_list*>(list->ctx)->ev.header;
      }};
  clap_output_events_t out{
      .ctx = nullptr,
      .try_push = [](const clap_output_events_t*,
                     const clap_event_header_t*) -> bool { return true; }};

  explicit event_list(clap_id id, double value)
  {
    ev.header.size = sizeof(ev);
    ev.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
    ev.header.type = CLAP_EVENT_PARAM_VALUE;
    ev.param_id = id;
    ev.note_id = -1;
    ev.port_index = -1;
    ev.channel = -1;
    ev.key = -1;
    ev.value = value;
  }
};
}

TEST_CASE("clap params: flush applies events on a deactivated plug-in", "[params]")
{
  // Never activated: flush must still apply the values (main-thread case).
  auto fx = std::make_unique<avnd_clap::SimpleAudioEffect<FlushFx>>(&fake_host);
  auto* params = fx->get_params();
  REQUIRE(params != nullptr);

  event_list events{0, 0.75};
  params->flush(fx.get(), &events.in, &events.out);

  REQUIRE(fx->effect.effect.inputs.gain.value == Catch::Approx(0.75f));
  double reported = 0.;
  REQUIRE(params->get_value(fx.get(), 0, &reported));
  REQUIRE(reported == Catch::Approx(0.75));

  // Null lists are tolerated.
  params->flush(fx.get(), nullptr, nullptr);
  REQUIRE(fx->effect.effect.inputs.gain.value == Catch::Approx(0.75f));
}

namespace
{
// Non-trivial plain-value range: catches any normalized/plain confusion.
struct HzFx
{
  static consteval auto name() { return "HzFx"; }
  static consteval auto c_name() { return "hz_fx"; }
  static consteval auto uuid() { return "0d3f7a92-5b6e-4f1c-8d2a-b91e6c4a7f01"; }

  struct
  {
    struct
    {
      static consteval auto name() { return "Freq"; }
      struct range
      {
        float min = 20.f, max = 20000.f, init = 440.f;
      };
      float value = 440.f;
    } freq;
  } inputs;
  struct
  {
  } outputs;
  void operator()(int) { }
};
}

TEST_CASE("clap params: ids and values are consistent across the vtable",
          "[params]")
{
  auto fx = std::make_unique<avnd_clap::SimpleAudioEffect<HzFx>>(&fake_host);
  auto* params = fx->get_params();

  clap_param_info_t info{};
  REQUIRE(params->get_info(fx.get(), 0, &info));
  REQUIRE(info.min_value == Catch::Approx(20.));
  REQUIRE(info.max_value == Catch::Approx(20000.));

  // Write a PLAIN value through flush at the advertised id; read it back.
  event_list events{info.id, 12345.};
  params->flush(fx.get(), &events.in, &events.out);
  REQUIRE(fx->effect.effect.inputs.freq.value == Catch::Approx(12345.f));
  double reported = 0.;
  REQUIRE(params->get_value(fx.get(), info.id, &reported));
  REQUIRE(reported == Catch::Approx(12345.));
}

#include <examples/Advanced/Audio/HalfTime.hpp>
#include <examples/Advanced/Audio/Modulator.hpp>

TEST_CASE("CLAP: a timed bypass preserves the earlier samples", "[params]")
{
  auto fx = std::make_unique<avnd_clap::SimpleAudioEffect<ao::HalfTime>>(&fake_host);
  const clap_plugin* plugin = fx.get();
  REQUIRE(plugin->activate(plugin, 48000, 1, 64));
  REQUIRE(plugin->start_processing(plugin));
  fx->effect.effect.front().inputs.fade.value = 0.;
  double ramp[]{1,2,3,4,5,6}, out[6]{};
  double* src[]{ramp};
  double* dst[]{out};
  clap_audio_buffer in{.data64=src,.channel_count=1}, result{.data64=dst,.channel_count=1};
  event_list events(1,0.);
  events.ev.header.time=3;
  clap_process block{.frames_count=6,.audio_inputs=&in,.audio_outputs=&result,.audio_inputs_count=1,.audio_outputs_count=1,.in_events=&events.in,.out_events=&events.out};
  plugin->process(plugin,&block);
  CHECK(out[2]==2.);
  CHECK(out[3]==4.);
  events.ev.header.time=4;
  events.ev.value=1.;
  plugin->process(plugin,&block);
  CHECK(out[2]==3.);
  CHECK(out[5]==5.5);
  plugin->stop_processing(plugin);
  plugin->deactivate(plugin);
}

TEST_CASE("CLAP: independent mono main and carrier inputs", "[params]")
{
  auto fx = std::make_unique<avnd_clap::SimpleAudioEffect<ao::Modulator>>(&fake_host);
  const clap_plugin* plugin=fx.get();
  REQUIRE(plugin->activate(plugin,48000,1,64));
  REQUIRE(plugin->start_processing(plugin));
  double ramp[]{1,2,3}, mod[]{-1,.25,.5}, left[3]{};
  double* main[]{ramp};
  double* carrier[]{mod};
  double* dst[]{left};
  clap_audio_buffer in[]{{.data64=main,.channel_count=1},{.data64=carrier,.channel_count=1}}, result{.data64=dst,.channel_count=1};
  event_list events(14,3.);
  clap_process block{.frames_count=3,.audio_inputs=in,.audio_outputs=&result,.audio_inputs_count=2,.audio_outputs_count=1,.in_events=&events.in,.out_events=&events.out};
  plugin->process(plugin,&block);
  CHECK(left[0]==-1.);
  CHECK(left[1]==.5);
  CHECK(left[2]==1.5);
  plugin->stop_processing(plugin);
  plugin->deactivate(plugin);
}

TEST_CASE("CLAP: a full block of impulse events restarts at every sample", "[params]")
{
  auto fx = std::make_unique<avnd_clap::SimpleAudioEffect<ao::HalfTime>>(&fake_host);
  const clap_plugin* plugin = fx.get();
  REQUIRE(plugin->activate(plugin, 48000, 1, 64));
  REQUIRE(plugin->start_processing(plugin));
  fx->effect.effect.front().inputs.fade.value = 0.;
  double ramp[64]{}, left[64]{};
  std::array<clap_event_param_value, 64> events{};
  event_list trigger(4, 1.);
  for(int i = 0; i < 64; i++)
  {
    ramp[i] = i + 1;
    events[i] = trigger.ev;
    events[i].header.time = i;
  }
  clap_input_events input{.ctx = events.data(), .size = [](const clap_input_events*) {
    return 64u;
  }, .get = [](const clap_input_events* in, uint32_t i) -> const clap_event_header* {
    return &static_cast<clap_event_param_value*>(in->ctx)[i].header;
  }};
  double* src[]{ramp};
  double* dst[]{left};
  clap_audio_buffer in{.data64 = src, .channel_count = 1},
      out{.data64 = dst, .channel_count = 1};
  clap_process block{
      .frames_count = 64,
      .audio_inputs = &in,
      .audio_outputs = &out,
      .audio_inputs_count = 1,
      .audio_outputs_count = 1,
      .in_events = &input,
      .out_events = &trigger.out};
  const auto capacity = fx->effect.effect.front().inputs.trigger.values.capacity();
  REQUIRE(capacity >= 64);
  plugin->process(plugin, &block);
  CHECK(fx->effect.effect.front().inputs.trigger.values.capacity() == capacity);
  for(int i = 0; i < 64; i++)
    CHECK(left[i] == ramp[i]);
  input.size = [](const clap_input_events*) { return 0u; };
  plugin->process(plugin, &block);
  CHECK(left[0] == (ramp[63] + ramp[0]) * .5);
  plugin->stop_processing(plugin);
  plugin->deactivate(plugin);
}

TEST_CASE("CLAP: launch at the host beat only in All input mode", "[params][grid]")
{
  const bool all = GENERATE(false, true);
  const bool playing = GENERATE(false, true);
  const bool delayed = all && playing;
  auto fx = std::make_unique<avnd_clap::SimpleAudioEffect<ao::HalfTime>>(&fake_host);
  const clap_plugin* plugin = fx.get();
  REQUIRE(plugin->activate(plugin, 32768, 1, 16));
  REQUIRE(plugin->start_processing(plugin));
  auto& inputs = fx->effect.effect.front().inputs;
  inputs.fade.value = 0.;
  fx->process_param(event_list(9, all ? 1. : 0.).ev);
  CHECK(inputs.scope.value == (all ? inputs.scope.All : inputs.scope.GUI));
  double ramp[16], left[16]{};
  for(int i = 0; i < 16; ++i)
    ramp[i] = i + 1;
  double* src[]{ramp};
  double* dst[]{left};
  clap_audio_buffer in{.data64 = src, .channel_count = 1};
  clap_audio_buffer out{.data64 = dst, .channel_count = 1};
  event_list events(4, 1.);
  events.ev.header.time = 2;
  clap_event_transport transport{};
  transport.flags = CLAP_TRANSPORT_IS_PLAYING | CLAP_TRANSPORT_HAS_TEMPO
                    | CLAP_TRANSPORT_HAS_BEATS_TIMELINE;
  if(!playing)
    transport.flags &= ~CLAP_TRANSPORT_IS_PLAYING;
  transport.tempo = 120.;
  transport.song_pos_beats = CLAP_BEATTIME_FACTOR - 8 * (CLAP_BEATTIME_FACTOR / 16384);
  clap_process block{
      .frames_count = 16,
      .transport = &transport,
      .audio_inputs = &in,
      .audio_outputs = &out,
      .audio_inputs_count = 1,
      .audio_outputs_count = 1,
      .in_events = &events.in,
      .out_events = &events.out};
  plugin->process(plugin, &block);
  CHECK(left[2] == (delayed ? 2. : 3.));
  CHECK(left[8] == (delayed ? 9. : 6.));
  plugin->stop_processing(plugin);
  plugin->deactivate(plugin);
}

#include <examples/Advanced/Audio/BeatJuggler.hpp>

TEST_CASE("Beat Juggler: CLAP notes launch the next pad at the event frame", "[midi]")
{
  auto fx = std::make_unique<avnd_clap::SimpleAudioEffect<ao::BeatJuggler>>(&fake_host);
  const clap_plugin* plugin = fx.get();
  auto* notes = static_cast<const clap_plugin_note_ports*>(
      plugin->get_extension(plugin, CLAP_EXT_NOTE_PORTS));
  REQUIRE(notes);
  REQUIRE(notes->count(plugin, true) == 1);
  REQUIRE(plugin->activate(plugin, 48000, 1, 64));
  REQUIRE(plugin->start_processing(plugin));
  auto& proc = fx->effect.effect.front();
  proc.inputs.grid.value = .001;
  proc.inputs.grid.sync = false;
  proc.inputs.fade.value = 0.;
  double ramp[64]{}, result[64]{};
  double* src[]{ramp};
  double* dst[]{result};
  clap_audio_buffer in{.data64 = src, .channel_count = 1};
  clap_audio_buffer out{.data64 = dst, .channel_count = 1};
  clap_event_note note{};
  note.header = {sizeof(note), 15, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_NOTE_ON, 0};
  note.key = 37;
  note.velocity = 1.;
  clap_input_events events{
      .ctx = nullptr,
      .size = [](const clap_input_events* e) { return e->ctx ? 1u : 0u; },
      .get = [](const clap_input_events* e, uint32_t) -> const clap_event_header* {
        return &static_cast<clap_event_note*>(e->ctx)->header;
      }};
  event_list sink(0, 0.);
  clap_process block{
      .frames_count = 64,
      .audio_inputs = &in,
      .audio_outputs = &out,
      .audio_inputs_count = 1,
      .audio_outputs_count = 1,
      .in_events = &events,
      .out_events = &sink.out};
  for(int n = 0; n < 3; ++n)
  {
    for(int i = 0; i < 64; ++i)
      ramp[i] = 64 * n + i + 1;
    plugin->process(plugin, &block);
  }
  events.ctx = &note;
  plugin->process(plugin, &block);
  // Pad 1 repeats the original 48 frames. Pad 2 starts two slices back
  // from frame 192 + 15, not from the start of this block.
  CHECK(result[14] == 15.);
  CHECK(result[15] == 112.);
  CHECK(result[16] == 113.);
  plugin->stop_processing(plugin);
  plugin->deactivate(plugin);
}
