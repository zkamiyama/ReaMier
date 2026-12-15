// SPDX-License-Identifier: Unlicense
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>

#include <clap/clap.h>
#include "reamier/bridge_api.h"
#include "video_bridge.hpp"

namespace reamier::bridge {
namespace {

// Scalar video parameters live in versioned native JSFX files. This CLAP binary
// only owns the video callback and the final native audio gate; it does not rely
// on inactive Take FX receiving audio-thread events to persist a slider value.
constexpr const char *features[]{CLAP_PLUGIN_FEATURE_AUDIO_EFFECT,
                                CLAP_PLUGIN_FEATURE_UTILITY, nullptr};
constexpr clap_plugin_descriptor_t descriptors[]{
    {CLAP_VERSION, REAMIER_PLUGIN_VIDEO, "ReaMier Video Bridge", "ReaMier",
     "", "", "", REAMIER_CLAP_VERSION, "Master video output from ReaMier", features},
    {CLAP_VERSION, REAMIER_PLUGIN_AUDIO_GATE, "ReaMier Native Audio Gate", "ReaMier",
     "", "", "", REAMIER_CLAP_VERSION, "Internal 64-channel Video track audio suppression", features}};

class Plugin final {
public:
  Plugin(const clap_host_t *host, bool gate) noexcept : host_(host), gate_(gate) {
    plugin_ = {&descriptors[gate ? 1 : 0], this, init, destroy,
               activate, deactivate, start, stop, reset, process, extension, main_thread};
  }
  const clap_plugin_t *handle() const noexcept { return &plugin_; }

private:
  static Plugin &self(const clap_plugin_t *p) noexcept {
    return *static_cast<Plugin *>(p->plugin_data);
  }
  static bool CLAP_ABI init(const clap_plugin_t *p) noexcept {
    auto &s = self(p);
    if (!s.gate_) {
      s.video_.reset(new (std::nothrow) VideoBridge(s.host_, s.offline_));
      if (!s.video_) return false;
      s.video_->attach();
    }
    return true;
  }
  static void CLAP_ABI destroy(const clap_plugin_t *p) noexcept { delete &self(p); }
  static bool CLAP_ABI activate(const clap_plugin_t *p, double sample_rate,
                               uint32_t minimum, uint32_t maximum) noexcept {
    if (!std::isfinite(sample_rate) || sample_rate <= 0 || minimum == 0 ||
        maximum < minimum || maximum > INT32_MAX) return false;
    if (self(p).video_) self(p).video_->attach();
    return true;
  }
  static void CLAP_ABI deactivate(const clap_plugin_t *) noexcept {}
  static bool CLAP_ABI start(const clap_plugin_t *) noexcept { return true; }
  static void CLAP_ABI stop(const clap_plugin_t *) noexcept {}
  static void CLAP_ABI reset(const clap_plugin_t *) noexcept {}
  static void CLAP_ABI main_thread(const clap_plugin_t *) noexcept {}

  template <typename Sample>
  static void copy_audio(Sample **outputs, Sample *const *inputs,
                         uint32_t output_channels, uint32_t input_channels,
                         uint32_t frames, bool silence) noexcept {
    if (!outputs) return;
    for (uint32_t c = 0; c < output_channels; ++c) {
      if (!outputs[c]) continue;
      if (!silence && inputs && c < input_channels && inputs[c])
        std::memmove(outputs[c], inputs[c], static_cast<size_t>(frames) * sizeof(Sample));
      else std::fill_n(outputs[c], frames, Sample{});
    }
  }
  static clap_process_status CLAP_ABI process(const clap_plugin_t *p,
                                             const clap_process_t *process) noexcept {
    if (!process || (process->audio_outputs_count && !process->audio_outputs))
      return CLAP_PROCESS_ERROR;
    const bool silence = self(p).gate_;
    // No allocation, locks, disk I/O or video rendering in the audio callback.
    for (uint32_t bus = 0; bus < process->audio_outputs_count; ++bus) {
      auto &out = process->audio_outputs[bus];
      const auto *in = process->audio_inputs && bus < process->audio_inputs_count
                           ? &process->audio_inputs[bus] : nullptr;
      copy_audio(out.data32, in ? in->data32 : nullptr, out.channel_count,
                 in ? in->channel_count : 0, process->frames_count, silence);
      copy_audio(out.data64, in ? in->data64 : nullptr, out.channel_count,
                 in ? in->channel_count : 0, process->frames_count, silence);
      out.constant_mask = silence ? UINT64_MAX : (in ? in->constant_mask : UINT64_MAX);
    }
    return CLAP_PROCESS_CONTINUE;
  }
  static uint32_t CLAP_ABI port_count(const clap_plugin_t *, bool) noexcept { return 1; }
  static bool CLAP_ABI port_info(const clap_plugin_t *p, uint32_t i, bool,
                                 clap_audio_port_info_t *info) noexcept {
    if (i != 0 || !info) return false;
    *info = {};
    info->id = 0;
    std::strncpy(info->name, "Audio", sizeof(info->name) - 1);
    // A Master passthrough must not force REAPER's mix through float32. Merely
    // advertising support leaves that conversion up to the host's preference.
    info->flags = CLAP_AUDIO_PORT_IS_MAIN | CLAP_AUDIO_PORT_SUPPORTS_64BITS |
                  CLAP_AUDIO_PORT_PREFERS_64BITS |
                  CLAP_AUDIO_PORT_REQUIRES_COMMON_SAMPLE_SIZE;
    info->channel_count = self(p).gate_ ? 64 : 2;
    info->port_type = self(p).gate_ ? nullptr : CLAP_PORT_STEREO;
    info->in_place_pair = 0;
    return true;
  }
  static bool CLAP_ABI realtime_required(const clap_plugin_t *) noexcept { return false; }
  static bool CLAP_ABI render_mode(const clap_plugin_t *p,
                                   clap_plugin_render_mode mode) noexcept {
    if (mode != CLAP_RENDER_REALTIME && mode != CLAP_RENDER_OFFLINE) return false;
    self(p).offline_.store(mode == CLAP_RENDER_OFFLINE, std::memory_order_relaxed);
    return true;
  }
  static const void *CLAP_ABI extension(const clap_plugin_t *, const char *id) noexcept {
    static const clap_plugin_audio_ports_t ports{port_count, port_info};
    static const clap_plugin_render_t render{realtime_required, render_mode};
    if (!id) return nullptr;
    if (!std::strcmp(id, CLAP_EXT_AUDIO_PORTS)) return &ports;
    if (!std::strcmp(id, CLAP_EXT_RENDER)) return &render;
    return nullptr;
  }

  clap_plugin_t plugin_{};
  const clap_host_t *host_;
  bool gate_;
  std::atomic<bool> offline_{false};
  std::unique_ptr<VideoBridge> video_;
};

uint32_t CLAP_ABI factory_count(const clap_plugin_factory_t *) noexcept { return 2; }
const clap_plugin_descriptor_t *CLAP_ABI factory_descriptor(
    const clap_plugin_factory_t *, uint32_t index) noexcept {
  return index < 2 ? &descriptors[index] : nullptr;
}
const clap_plugin_t *CLAP_ABI factory_create(const clap_plugin_factory_t *,
                                            const clap_host_t *host,
                                            const char *id) noexcept {
  if (!host || !id || !clap_version_is_compatible(host->clap_version)) return nullptr;
  for (uint32_t i = 0; i < 2; ++i) {
    if (std::strcmp(descriptors[i].id, id)) continue;
    auto *plugin = new (std::nothrow) Plugin(host, i == 1);
    return plugin ? plugin->handle() : nullptr;
  }
  return nullptr;
}
bool CLAP_ABI entry_init(const char *) noexcept { return true; }
void CLAP_ABI entry_deinit() noexcept {}
const void *CLAP_ABI entry_factory(const char *id) noexcept {
  static const clap_plugin_factory_t factory{factory_count, factory_descriptor, factory_create};
  return id && !std::strcmp(id, CLAP_PLUGIN_FACTORY_ID) ? &factory : nullptr;
}
} // namespace
} // namespace reamier::bridge

extern "C" CLAP_EXPORT const clap_plugin_entry_t clap_entry = {
    CLAP_VERSION, reamier::bridge::entry_init, reamier::bridge::entry_deinit,
    reamier::bridge::entry_factory};
