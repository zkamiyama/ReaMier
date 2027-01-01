#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#include <clap/clap.h>
#include <wdltypes.h>
#include <reaper_plugin.h>
#include <video_processor.h>
#include "reamier/bridge_api.h"

namespace {
#define CHECK(expression) do { if (!(expression)) throw std::runtime_error( \
    std::string(__FILE__) + ":" + std::to_string(__LINE__) + ": " #expression); } while (false)
constexpr int rgba = 0x52474241;

struct Backend {
  int32_t status = REAMIER_FRAME_OK;
  uint32_t width = 1, height = 1, stride = 8;
  uint32_t flags = REAMIER_FRAME_NATIVE_BACKGROUND;
  std::vector<uint8_t> pixels{255, 0, 0, 255, 33, 44, 55, 66};
  ReaMierFrameRequestV1 last_request{};
  unsigned acquired = 0, released = 0, leases = 0;
  bool invalid_release = false;
  std::vector<uint32_t> errors;
  ReaMierBridgeApiV1 api{};

  Backend() {
    api = {sizeof(api), REAMIER_BRIDGE_ABI_VERSION, this, acquire, release, report};
  }
  static int32_t acquire(void *data, const ReaMierFrameRequestV1 *request,
                         ReaMierFrameV1 *frame) {
    auto &s = *static_cast<Backend *>(data);
    ++s.acquired; s.last_request = *request;
    frame->width = s.width; frame->height = s.height;
    frame->stride_bytes = s.stride; frame->flags = s.flags;
    frame->revision = 42;
    if (s.status == REAMIER_FRAME_OK) {
      ++s.leases; frame->rgba = s.pixels.data(); frame->lease = &s;
    }
    return s.status;
  }
  static void release(void *data, ReaMierFrameV1 *frame) {
    auto &s = *static_cast<Backend *>(data);
    if (frame->lease != &s || !s.leases) s.invalid_release = true;
    else --s.leases;
    ++s.released;
  }
  static void report(void *data, void *, uint32_t code, const char *) {
    static_cast<Backend *>(data)->errors.push_back(code);
  }
};

struct Frame final : IVideoFrame {
  int refs = 1;
  int width, height, format, stride;
  std::vector<uint8_t> pixels;
  static int alive;
  Frame(int w, int h, int fmt) : width(w), height(h), format(fmt), stride(w * 4 + 8),
                                 pixels(static_cast<size_t>(stride) * h, 0xcc) {
    ++alive; time_start = 0; time_end = 0;
  }
  ~Frame() override { --alive; }
  void AddRef() override { ++refs; }
  void Release() override { if (--refs == 0) delete this; }
  char *get_bits() override { return reinterpret_cast<char *>(pixels.data()); }
  int get_w() override { return width; }
  int get_h() override { return height; }
  int get_fmt() override { return format; }
  int get_rowspan() override { return stride; }
  void resize_img(int, int, int) override { throw std::runtime_error("unexpected resize"); }
};
int Frame::alive = 0;

struct Host;
struct Processor final : IREAPERVideoProcessor {
  Host &owner;
  explicit Processor(Host &host) : owner(host) {}
  ~Processor() override;
  IVideoFrame *newVideoFrame(int, int, int) override;
  int getNumInputs() override;
  int getInputInfo(int, void **) override { return 0; }
  IVideoFrame *renderInputVideoFrame(int, int) override;
};

struct Host {
  clap_host_t clap{};
  reaper_plugin_info_t reaper{};
  Backend backend;
  Processor *processor = nullptr;
  Frame *native = nullptr;
  bool reaper_available = true, api_available = true, allocation_failure = false;
  bool wrong_dimensions = false;
  int project_token = 0;
  unsigned processors_created = 0, processors_destroyed = 0, native_reads = 0, rescans = 0;
  int last_create_version = 0;
  int last_native_format = -1;
  std::vector<int> context_queries;
  static Host *api_owner;

  Host() {
    clap = {CLAP_VERSION, this, "Bridge mock", "ReaMier", "", "0.1",
            extension, no_op, no_op, no_op};
    reaper.caller_version = REAPER_PLUGIN_VERSION;
    reaper.GetFunc = get_function;
  }
  ~Host() { if (native) native->Release(); }
  static void CLAP_ABI no_op(const clap_host_t *) {}
  static void CLAP_ABI rescan(const clap_host_t *host, uint32_t) {
    ++static_cast<Host *>(host->host_data)->rescans;
  }
  static void CLAP_ABI clear(const clap_host_t *, clap_id, uint32_t) {}
  static const void *CLAP_ABI extension(const clap_host_t *host, const char *id) {
    auto &s = *static_cast<Host *>(host->host_data);
    static const clap_host_params_t params{rescan, clear, no_op};
    if (!std::strcmp(id, "cockos.reaper_extension")) {
      api_owner = &s;
      return s.reaper_available ? &s.reaper : nullptr;
    }
    return !std::strcmp(id, CLAP_EXT_PARAMS) ? &params : nullptr;
  }
  static void *context(const clap_host_t *host, int selector) {
    auto &s = *static_cast<Host *>(host->host_data);
    s.context_queries.push_back(selector);
    if (selector == 4) return &s;
    if (selector == 3) return &s.project_token;
    return nullptr;
  }
  static IREAPERVideoProcessor *create(void *fx, int version) {
    auto &s = *static_cast<Host *>(fx);
    s.last_create_version = version;
    ++s.processors_created;
    s.processor = new Processor(s);
    return s.processor;
  }
  static const ReaMierBridgeApiV1 *api(uint32_t version) {
    return version == 1 && api_owner->api_available ? &api_owner->backend.api : nullptr;
  }
  static void *get_function(const char *name) {
    if (!std::strcmp(name, "clap_get_reaper_context")) return reinterpret_cast<void *>(context);
    if (!std::strcmp(name, "video_CreateVideoProcessor")) return reinterpret_cast<void *>(create);
    if (!std::strcmp(name, REAMIER_BRIDGE_API_NAME))
      return api_owner->api_available ? reinterpret_cast<void *>(api) : nullptr;
    return nullptr;
  }
};
Host *Host::api_owner = nullptr;
Processor::~Processor() { ++owner.processors_destroyed; owner.processor = nullptr; }
IVideoFrame *Processor::newVideoFrame(int w, int h, int fmt) {
  if (owner.wrong_dimensions) return new Frame(1, 1, fmt);
  return owner.allocation_failure ? nullptr : new Frame(w, h, fmt);
}
int Processor::getNumInputs() { return owner.native ? 1 : 0; }
IVideoFrame *Processor::renderInputVideoFrame(int index, int format) {
  ++owner.native_reads;
  owner.last_native_format = format;
  if (!owner.native || index != 0) return nullptr;
  owner.native->AddRef();
  return owner.native;
}

const clap_plugin_factory_t *factory() {
  return static_cast<const clap_plugin_factory_t *>(clap_entry.get_factory(CLAP_PLUGIN_FACTORY_ID));
}
struct Instance {
  const clap_plugin_t *plugin;
  explicit Instance(Host &host, const char *id) {
    plugin = factory()->create_plugin(factory(), &host.clap, id);
    CHECK(plugin); CHECK(plugin->init(plugin));
    CHECK(plugin->activate(plugin, 48000, 1, 512));
  }
  ~Instance() { plugin->deactivate(plugin); plugin->destroy(plugin); }

};

void descriptor_tests() {
  CHECK(factory()); CHECK(factory()->get_plugin_count(factory()) == 2);
  CHECK(!std::strcmp(factory()->get_plugin_descriptor(factory(), 0)->id, REAMIER_PLUGIN_VIDEO));
  CHECK(!std::strcmp(factory()->get_plugin_descriptor(factory(), 1)->id, REAMIER_PLUGIN_AUDIO_GATE));
  CHECK(!factory()->get_plugin_descriptor(factory(), 2));
  Host host;
  CHECK(!factory()->create_plugin(factory(), &host.clap, "missing"));
  CHECK(!factory()->create_plugin(factory(), &host.clap, "org.reamier.opacity.v1"));
  Instance gate(host, REAMIER_PLUGIN_AUDIO_GATE);
  CHECK(host.processors_created == 0);
  CHECK(!gate.plugin->get_extension(gate.plugin, CLAP_EXT_PARAMS));
}

template <typename Sample>
void audio_test(bool gate, uint32_t channels) {
  Host host;
  Instance plugin(host, gate ? REAMIER_PLUGIN_AUDIO_GATE : REAMIER_PLUGIN_VIDEO);
  const auto *ports = static_cast<const clap_plugin_audio_ports_t *>(
      plugin.plugin->get_extension(plugin.plugin, CLAP_EXT_AUDIO_PORTS));
  clap_audio_port_info_t info{};
  CHECK(ports->get(plugin.plugin, 0, false, &info));
  CHECK(info.channel_count == (gate ? 64u : 2u));
  CHECK((info.flags & CLAP_AUDIO_PORT_PREFERS_64BITS) != 0);
  constexpr uint32_t frames = 7;
  std::vector<std::array<Sample, frames>> input(channels), output(channels);
  std::vector<Sample *> in(channels), out(channels);
  for (uint32_t c = 0; c < channels; ++c) {
    for (uint32_t f = 0; f < frames; ++f) input[c][f] = static_cast<Sample>(c * 10 + f + .25);
    output[c].fill(static_cast<Sample>(-1)); in[c] = input[c].data(); out[c] = output[c].data();
  }
  clap_audio_buffer_t input_buffer{}, output_buffers[2]{};
  input_buffer.channel_count = channels; output_buffers[0].channel_count = channels;
  std::array<Sample, frames> extra{}; extra.fill(static_cast<Sample>(1));
  Sample *extra_ptr = extra.data(); output_buffers[1].channel_count = 1;
  if constexpr (sizeof(Sample) == sizeof(float)) {
    input_buffer.data32 = in.data(); output_buffers[0].data32 = out.data();
    output_buffers[1].data32 = &extra_ptr;
  } else {
    input_buffer.data64 = in.data(); output_buffers[0].data64 = out.data();
    output_buffers[1].data64 = &extra_ptr;
  }
  clap_process_t process{};
  process.frames_count = frames; process.audio_inputs = &input_buffer; process.audio_inputs_count = 1;
  process.audio_outputs = output_buffers; process.audio_outputs_count = 2;
  CHECK(plugin.plugin->process(plugin.plugin, &process) == CLAP_PROCESS_CONTINUE);
  for (uint32_t c = 0; c < channels; ++c)
    for (uint32_t f = 0; f < frames; ++f)
      CHECK(output[c][f] == (gate ? Sample{} : input[c][f]));
  for (Sample sample : extra) CHECK(sample == 0);
  if (gate) CHECK(output_buffers[0].constant_mask == UINT64_MAX);
  // Host in-place buffers are supported as well.
  if constexpr (sizeof(Sample) == sizeof(float)) output_buffers[0].data32 = in.data();
  else output_buffers[0].data64 = in.data();
  CHECK(plugin.plugin->process(plugin.plugin, &process) == CLAP_PROCESS_CONTINUE);
  if (gate) for (const auto &channel : input) for (Sample sample : channel) CHECK(sample == 0);
}

Frame *render(Host &host, double wet = 1, double time = 2.5, int format = rgba) {
  CHECK(host.processor && host.processor->process_frame);
  return static_cast<Frame *>(host.processor->process_frame(host.processor, &wet, 1, time, 25, format));
}
void pixel(Frame *frame, std::array<uint8_t, 4> expected) {
  CHECK(frame);
  for (size_t i = 0; i < 4; ++i) CHECK(frame->pixels[i] == expected[i]);
}

void video_tests() {
  Host host;
  {
    Instance plugin(host, REAMIER_PLUGIN_VIDEO);
    CHECK(host.processors_created == 1 && host.last_create_version == 0x100);
    CHECK(host.context_queries == std::vector<int>({4, 3}));
    CHECK(!plugin.plugin->get_extension(plugin.plugin, CLAP_EXT_PARAMS));
    // The mock drives a callback with no native input. Actual host scheduling is
    // a separate integration test; this proves only the bridge implementation.
    Frame *frame = render(host);
    pixel(frame, {0, 0, 255, 255});
    CHECK(frame->time_start == 2.5 && std::abs(frame->time_end - 2.54) < 1e-12);
    CHECK(frame->pixels[4] == 0xcc); // Do not overwrite row padding.
    frame->Release();
    CHECK(host.backend.last_request.project_context == &host.project_token);
    CHECK(host.backend.last_request.project_time == 2.5);
    CHECK(host.backend.last_request.frame_rate == 25);
    CHECK(host.backend.last_request.flags == 0);
    CHECK(host.backend.released == 1 && host.backend.leases == 0);

    const auto *mode = static_cast<const clap_plugin_render_t *>(
        plugin.plugin->get_extension(plugin.plugin, CLAP_EXT_RENDER));
    CHECK(!mode->has_hard_realtime_requirement(plugin.plugin));
    CHECK(mode->set(plugin.plugin, CLAP_RENDER_OFFLINE));
    frame = render(host); frame->Release();
    CHECK(host.backend.last_request.flags == REAMIER_REQUEST_OFFLINE);
    CHECK(!mode->set(plugin.plugin, 99));

    host.native = new Frame(1, 1, rgba);
    host.native->pixels[0] = 255; host.native->pixels[1] = 0;
    host.native->pixels[2] = 0; host.native->pixels[3] = 255;
    const auto original = host.native->pixels;
    host.backend.pixels = {128, 0, 0, 128, 88, 88, 88, 88};
    frame = render(host); pixel(frame, {127, 0, 128, 255}); frame->Release();
    CHECK(host.native->pixels == original && host.native->refs == 1);
    frame = render(host, .5); pixel(frame, {191, 0, 64, 255}); frame->Release();
    // Different native source sizes fit the project canvas, preserving aspect
    // and exposing black padding instead of stretching the background.
    host.backend.width = 4; host.backend.height = 2; host.backend.stride = 16;
    host.backend.pixels.resize(32);
    for (size_t i = 0; i < 32; i += 4) {
      host.backend.pixels[i] = 128; host.backend.pixels[i + 1] = 0;
      host.backend.pixels[i + 2] = 0; host.backend.pixels[i + 3] = 128;
    }
    frame = render(host);
    pixel(frame, {0, 0, 128, 255});
    CHECK(frame->pixels[4] == 127 && frame->pixels[6] == 128);
    CHECK(frame->pixels[8] == 127 && frame->pixels[10] == 128);
    CHECK(frame->pixels[12] == 0 && frame->pixels[14] == 128);
    frame->Release();
    // Bilinear sampling must premultiply the native source before interpolation:
    // invisible red next to opaque blue must not create a red edge.
    auto *saved_native = host.native;
    host.native = new Frame(2, 1, rgba);
    const uint8_t edge[]{255, 0, 0, 255, 0, 0, 255, 0};
    std::copy(std::begin(edge), std::end(edge), host.native->pixels.begin());
    for (size_t i = 0; i < 32; i += 4) {
      host.backend.pixels[i] = 0; host.backend.pixels[i + 1] = 128;
    }
    frame = render(host);
    pixel(frame, {127, 128, 0, 255});
    CHECK(frame->pixels[4] == 95 && frame->pixels[5] == 128 && frame->pixels[6] == 0);
    CHECK(frame->pixels[8] == 32 && frame->pixels[9] == 128 && frame->pixels[10] == 0);
    CHECK(frame->pixels[12] == 0 && frame->pixels[13] == 128 && frame->pixels[14] == 0);
    frame->Release();
    host.native->Release(); host.native = saved_native;
    std::fill(host.backend.pixels.begin(), host.backend.pixels.end(), 0);
    frame = render(host, 1, 2.5, 0); CHECK(frame == host.native); frame->Release();
    CHECK(host.last_native_format == 0); // Preserve native format on transparent pass-through.
    host.backend.width = 1; host.backend.height = 1; host.backend.stride = 8;
    host.backend.pixels = {128, 0, 0, 128, 88, 88, 88, 88};
    host.backend.flags = 0;
    const auto reads = host.native_reads;
    frame = render(host); pixel(frame, {0, 0, 128, 255}); frame->Release();
    CHECK(host.native_reads == reads);
    const auto acquisitions = host.backend.acquired;
    frame = render(host, 0); CHECK(frame == host.native); frame->Release();
    CHECK(host.backend.acquired == acquisitions);

    host.backend.status = REAMIER_FRAME_EMPTY;
    frame = render(host); pixel(frame, {0, 0, 0, 255}); frame->Release();
    host.backend.flags = REAMIER_FRAME_SKIP;
    frame = render(host); pixel(frame, {0, 0, 0, 255}); frame->Release(); // Offline ignores SKIP.
    CHECK(mode->set(plugin.plugin, CLAP_RENDER_REALTIME));
    const auto missed = host.backend.released;
    CHECK(!render(host) && host.backend.released == missed && host.backend.leases == 0);
    CHECK(host.native_reads == reads + 1 && host.backend.errors.empty());
    host.backend.flags |= REAMIER_FRAME_NATIVE_BACKGROUND;
    frame = render(host); CHECK(frame == host.native); frame->Release();
    saved_native = host.native;
    host.native = nullptr;
    CHECK(!render(host) && host.backend.released == missed);
    host.native = saved_native;
    CHECK(mode->set(plugin.plugin, CLAP_RENDER_OFFLINE));
    host.backend.flags = REAMIER_FRAME_NATIVE_BACKGROUND;
    frame = render(host); CHECK(frame == host.native); frame->Release();

    const auto releases = host.backend.released;
    host.backend.status = REAMIER_FRAME_NOT_READY;
    frame = render(host); pixel(frame, {255, 0, 255, 255}); frame->Release();
    CHECK(host.backend.errors.back() == REAMIER_ERROR_FRAME_NOT_READY);
    CHECK(host.backend.released == releases); // Failed acquisitions own no lease.
    host.backend.status = REAMIER_FRAME_ERROR;
    frame = render(host); pixel(frame, {255, 0, 255, 255}); frame->Release();
    CHECK(host.backend.errors.back() == REAMIER_ERROR_FRAME_RENDER);
    host.backend.status = REAMIER_FRAME_OK;
    host.backend.stride = 1;
    frame = render(host); pixel(frame, {255, 0, 255, 255}); frame->Release();
    CHECK(host.backend.errors.back() == REAMIER_ERROR_FRAME_LAYOUT);
    CHECK(host.backend.released == releases + 1 && host.backend.leases == 0);
    host.backend.stride = 8;
    frame = render(host, 1, 2.5, 0x59563132); // YV12 requires explicit implementation.
    pixel(frame, {255, 0, 255, 255}); frame->Release();
    CHECK(host.backend.errors.back() == REAMIER_ERROR_HOST_FORMAT);
    frame = render(host, 1, std::numeric_limits<double>::quiet_NaN());
    pixel(frame, {255, 0, 255, 255}); frame->Release();
    CHECK(host.backend.errors.back() == REAMIER_ERROR_BAD_REQUEST);
    host.wrong_dimensions = true;
    CHECK(!render(host, 1, std::numeric_limits<double>::quiet_NaN()));
    CHECK(host.backend.errors.back() == REAMIER_ERROR_BAD_REQUEST);
    host.wrong_dimensions = false;
    host.allocation_failure = true;
    CHECK(!render(host));
    CHECK(host.backend.errors.back() == REAMIER_ERROR_HOST_FRAME);
    host.allocation_failure = false;
    frame = render(host); pixel(frame, {127, 0, 128, 255}); frame->Release();
    CHECK(!host.backend.invalid_release && host.backend.leases == 0);
  }
  CHECK(host.processors_destroyed == 1 && !host.processor);
}

void missing_host_tests() {
  Host host;
  host.api_available = false;
  host.native = new Frame(1, 1, rgba);
  {
    Instance plugin(host, REAMIER_PLUGIN_VIDEO);
    auto *frame = render(host);
    CHECK(frame == host.native); frame->Release();
    CHECK(host.backend.acquired == 0 && host.native->refs == 1);
  }
  host.reaper_available = false;
  Instance plugin(host, REAMIER_PLUGIN_VIDEO);
  CHECK(!host.processor); // No invented REAPER support in a generic CLAP host.
}

} // namespace

int main() {
  try {
    CHECK(clap_entry.init("mock")); CHECK(clap_entry.init("mock"));
    descriptor_tests();
    audio_test<float>(false, 2); audio_test<double>(false, 2);
    audio_test<float>(true, 64); audio_test<double>(true, 64);
    video_tests(); missing_host_tests();
    CHECK(Frame::alive == 0);
    clap_entry.deinit(); clap_entry.deinit();
    std::cout << "Bridge contract tests passed (mock host; REAPER integration requires separate tests).\n";
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
