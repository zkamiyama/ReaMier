// SPDX-License-Identifier: Unlicense
#pragma once

#include <atomic>
#include <cstdint>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <clap/host.h>
#include <wdltypes.h>
#include <reaper_plugin.h>
#include <video_processor.h>

#include "reamier/bridge_api.h"

namespace reamier::bridge {

// Canonical integration entry points:
// https://github.com/justinfrankel/reaper-sdk/blob/main/sdk/reaper_plugin.h
// https://github.com/justinfrankel/reaper-sdk/blob/main/sdk/video_processor.h
// Header availability proves the interface, not the host's Master/input ordering.
class VideoBridge final {
public:
  VideoBridge(const clap_host_t *host, const std::atomic<bool> &offline) noexcept;
  ~VideoBridge();
  VideoBridge(const VideoBridge &) = delete;
  VideoBridge &operator=(const VideoBridge &) = delete;

  // Main thread only, retryable if host context was not ready during init.
  void attach() noexcept;

private:
  static IVideoFrame *process(IREAPERVideoProcessor *, const double *, int,
                              double, double, int) noexcept;
  static bool parameter(IREAPERVideoProcessor *, int, double *) noexcept;
  IVideoFrame *render(const double *, int, double, double, int);
  IVideoFrame *diagnostic(uint32_t code, const char *message, double time,
                          double rate, uint32_t width = 640,
                          uint32_t height = 360);
  void report(uint32_t code, const char *message) noexcept;

  const clap_host_t *host_;
  const std::atomic<bool> &offline_;
  IREAPERVideoProcessor *processor_ = nullptr;
  const ReaMierBridgeApiV1 *api_ = nullptr;
  bool incompatible_api_ = false;
  void *project_ = nullptr;
};

} // namespace reamier::bridge
