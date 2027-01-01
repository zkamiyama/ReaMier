#include "video_bridge.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <limits>
#include <memory>

namespace reamier::bridge {
namespace {

constexpr int rgba_format = 0x52474241; // REAPER's 'RGBA' FOURCC.
constexpr uint32_t maximum_dimension = 16384;

struct HostFrameRelease {
  void operator()(IVideoFrame *frame) const noexcept { if (frame) frame->Release(); }
};
using HostFrame = std::unique_ptr<IVideoFrame, HostFrameRelease>;

struct FrameLease {
  const ReaMierBridgeApiV1 *api;
  ReaMierFrameV1 *frame;
  bool owned;
  ~FrameLease() { if (owned) api->release_frame(api->userdata, frame); }
};

bool dimensions(uint32_t w, uint32_t h) noexcept {
  return w > 0 && h > 0 && w <= maximum_dimension && h <= maximum_dimension;
}

bool host_layout(IVideoFrame *frame) noexcept {
  return frame && frame->get_fmt() == rgba_format && frame->get_bits() &&
         frame->get_w() > 0 && frame->get_h() > 0 &&
         frame->get_w() <= static_cast<int>(maximum_dimension) &&
         frame->get_h() <= static_cast<int>(maximum_dimension) &&
         frame->get_rowspan() >= frame->get_w() * 4;
}

uint8_t rounded_byte(double value) noexcept {
  return static_cast<uint8_t>(std::clamp(value + .5, 0., 255.));
}

// Square-pixel SDR background fitting. Native sources can arrive at source
// resolution, while an upstream Video Processor can return a project-sized
// composite. Preserve the latter and contain-fit the former onto our canvas.
class NativeSampler {
public:
  NativeSampler(IVideoFrame *frame, uint32_t width, uint32_t height) noexcept {
    if (!frame) return;
    bits_ = reinterpret_cast<const uint8_t *>(frame->get_bits());
    width_ = frame->get_w(); height_ = frame->get_h(); stride_ = frame->get_rowspan();
    direct_ = width_ == static_cast<int>(width) && height_ == static_cast<int>(height);
    scale_ = std::min(static_cast<double>(width) / width_, static_cast<double>(height) / height_);
    left_ = (width - width_ * scale_) * .5;
    top_ = (height - height_ * scale_) * .5;
  }
  std::array<double, 3> pixel(uint32_t x, uint32_t y) const noexcept {
    if (!bits_) return {};
    if (direct_) return read(static_cast<int>(x), static_cast<int>(y));
    const double dx = x + .5 - left_, dy = y + .5 - top_;
    if (dx < 0 || dy < 0 || dx >= width_ * scale_ || dy >= height_ * scale_) return {};
    const double sx = std::clamp(dx / scale_ - .5, 0., static_cast<double>(width_ - 1));
    const double sy = std::clamp(dy / scale_ - .5, 0., static_cast<double>(height_ - 1));
    const int x0 = static_cast<int>(sx), y0 = static_cast<int>(sy);
    const int x1 = std::min(x0 + 1, width_ - 1), y1 = std::min(y0 + 1, height_ - 1);
    const double fx = sx - x0, fy = sy - y0;
    const auto a = read(x0, y0), b = read(x1, y0), c = read(x0, y1), d = read(x1, y1);
    std::array<double, 3> result{};
    for (unsigned rgb = 0; rgb < 3; ++rgb)
      result[rgb] = (a[rgb] * (1 - fx) + b[rgb] * fx) * (1 - fy) +
                    (c[rgb] * (1 - fx) + d[rgb] * fx) * fy;
    return result;
  }
private:
  std::array<double, 3> read(int x, int y) const noexcept {
    const auto *pixel = bits_ + static_cast<size_t>(y) * stride_ + x * 4;
    const double alpha = pixel[3] / 255.;
    return {pixel[2] * alpha, pixel[1] * alpha, pixel[0] * alpha};
  }
  const uint8_t *bits_ = nullptr;
  int width_ = 0, height_ = 0, stride_ = 0;
  bool direct_ = false;
  double scale_ = 1, left_ = 0, top_ = 0;
};

} // namespace

VideoBridge::VideoBridge(const clap_host_t *host,
                         const std::atomic<bool> &offline) noexcept
    : host_(host), offline_(offline) {}

VideoBridge::~VideoBridge() {
  // The host must stop callback use before plugin destroy. Deactivation alone
  // does not mean video preview has stopped, so keep the processor until destroy.
  delete processor_;
}

void VideoBridge::attach() noexcept {
  if (processor_ || !host_->get_extension) return;
  const auto *reaper = static_cast<const reaper_plugin_info_t *>(
      host_->get_extension(host_, "cockos.reaper_extension"));
  if (!reaper || !reaper->GetFunc) return;
  using GetContext = void *(*)(const clap_host_t *, int);
  using CreateProcessor = IREAPERVideoProcessor *(*)(void *, int);
  const auto get_context = reinterpret_cast<GetContext>(reaper->GetFunc("clap_get_reaper_context"));
  const auto create = reinterpret_cast<CreateProcessor>(reaper->GetFunc("video_CreateVideoProcessor"));
  const auto get_api = reinterpret_cast<ReaMierGetBridgeApiFn>(
      reaper->GetFunc(REAMIER_BRIDGE_API_NAME));
  if (!get_context || !create) return;
  void *context = get_context(host_, 4);
  project_ = get_context(host_, 3);
  if (!context || !project_) return;
  if (get_api) {
    const auto *api = get_api(REAMIER_BRIDGE_ABI_VERSION);
    if (api && api->abi_version == REAMIER_BRIDGE_ABI_VERSION &&
        api->struct_size >= offsetof(ReaMierBridgeApiV1, report_error) &&
        api->acquire_frame && api->release_frame) api_ = api;
    else incompatible_api_ = true;
  }
  processor_ = create(context, IREAPERVideoProcessor::REAPER_VIDEO_PROCESSOR_VERSION);
  if (processor_) {
    processor_->userdata = this;
    processor_->get_parameter_value = parameter;
    processor_->process_frame = process;
  }
}

bool VideoBridge::parameter(IREAPERVideoProcessor *, int, double *) noexcept {
  // Master has no plugin parameters. The host supplies its own wet value at [0].
  return false;
}

void VideoBridge::report(uint32_t code, const char *message) noexcept {
  if (api_ && api_->struct_size >= sizeof(ReaMierBridgeApiV1) && api_->report_error)
    api_->report_error(api_->userdata, project_, code, message);
}

IVideoFrame *VideoBridge::process(IREAPERVideoProcessor *processor, const double *params,
                                  int count, double time, double rate, int format) noexcept {
  if (!processor || !processor->userdata) return nullptr;
  auto &bridge = *static_cast<VideoBridge *>(processor->userdata);
  try {
    return bridge.render(params, count, time, rate, format);
  } catch (...) {
    // Never unwind through the REAPER callback ABI. No stale frame is returned.
    bridge.report(REAMIER_ERROR_FRAME_RENDER, "Exception while rendering video bridge frame");
    return nullptr;
  }
}

IVideoFrame *VideoBridge::diagnostic(uint32_t code, const char *message,
                                     double time, double rate, uint32_t width,
                                     uint32_t height) {
  report(code, message);
  if (!dimensions(width, height)) { width = 640; height = 360; }
  HostFrame result(processor_->newVideoFrame(static_cast<int>(width),
                                             static_cast<int>(height), rgba_format));
  if (!host_layout(result.get()) || result->get_w() != static_cast<int>(width) ||
      result->get_h() != static_cast<int>(height)) return nullptr;
  for (uint32_t y = 0; y < height; ++y) {
    auto *row = reinterpret_cast<uint8_t *>(result->get_bits()) +
                static_cast<size_t>(y) * result->get_rowspan();
    for (uint32_t x = 0; x < width; ++x) {
      const uint8_t on = ((x / 24 + y / 24) & 1u) ? 0 : 255;
      // The supported little-endian REAPER RGBA layout is B,G,R,A. A red/blue
      // host probe is required on each supported platform; FOURCC alone is not
      // evidence for the byte layout or native alpha behavior.
      row[x * 4] = on; row[x * 4 + 1] = 0;
      row[x * 4 + 2] = on; row[x * 4 + 3] = 255;
    }
  }
  result->time_start = std::isfinite(time) ? time : 0;
  result->time_end = result->time_start + (std::isfinite(rate) && rate > 0 ? 1 / rate : 0);
  return result.release();
}

IVideoFrame *VideoBridge::render(const double *params, int count, double time,
                                 double rate, int format) {
  // With no ReaMier extension, installing this utility is an audio/video
  // passthrough. With an extension, errors are visible rather than disguised as
  // successful native-only output.
  if (incompatible_api_)
    return diagnostic(REAMIER_ERROR_FRAME_RENDER, "Incompatible ReaMier extension ABI", time, rate);
  if (!api_) return processor_->getNumInputs() > 0
                        ? processor_->renderInputVideoFrame(0, format) : nullptr;
  if (!std::isfinite(time) || !std::isfinite(rate) || rate <= 0)
    return diagnostic(REAMIER_ERROR_BAD_REQUEST, "Invalid video frame time or rate", time, rate);
  double wet = params && count > 0 && std::isfinite(params[0]) ? params[0] : 1;
  wet = std::clamp(wet, 0., 1.);
  if (wet == 0) return processor_->getNumInputs() > 0
                          ? processor_->renderInputVideoFrame(0, format) : nullptr;

  ReaMierFrameRequestV1 request{};
  request.struct_size = sizeof(request);
  request.flags = offline_.load(std::memory_order_relaxed) ? REAMIER_REQUEST_OFFLINE : 0;
  request.project_context = project_;
  request.project_time = time;
  request.frame_rate = rate;
  ReaMierFrameV1 frame{};
  frame.struct_size = sizeof(frame);
  frame.flags = REAMIER_FRAME_NATIVE_BACKGROUND;
  const int32_t status = api_->acquire_frame(api_->userdata, &request, &frame);
  const FrameLease lease{api_, &frame, status == REAMIER_FRAME_OK};
  if (status != REAMIER_FRAME_OK && status != REAMIER_FRAME_EMPTY)
    return diagnostic(status == REAMIER_FRAME_NOT_READY ? REAMIER_ERROR_FRAME_NOT_READY
                                                       : REAMIER_ERROR_FRAME_RENDER,
                      status == REAMIER_FRAME_NOT_READY ? "Requested video frame is not ready"
                                                       : "Requested video frame failed",
                      time, rate, frame.width, frame.height);

  const bool native_background = (frame.flags & REAMIER_FRAME_NATIVE_BACKGROUND) != 0;
  if (status == REAMIER_FRAME_EMPTY && (frame.flags & REAMIER_FRAME_SKIP) &&
      !(request.flags & REAMIER_REQUEST_OFFLINE))
    return native_background && processor_->getNumInputs() > 0
        ? processor_->renderInputVideoFrame(0, format) : nullptr;
  // Input 0 is the candidate native background. Whether it contains the same
  // native composition as a bypassed Master is a REAPER integration acceptance
  // test, especially with multiple Sound tracks and upstream Video Processors.
  if (status == REAMIER_FRAME_OK &&
      (frame.struct_size < sizeof(frame) || !dimensions(frame.width, frame.height) ||
       !frame.rgba || frame.stride_bytes < frame.width * 4u))
    return diagnostic(REAMIER_ERROR_FRAME_LAYOUT, "Invalid premultiplied RGBA frame layout",
                      time, rate, frame.width, frame.height);

  // A completely transparent Video layer must preserve native output exactly,
  // including its dimensions and alpha representation. This also avoids a
  // needless conversion of a host-owned already-composited background.
  bool transparent = status == REAMIER_FRAME_EMPTY;
  if (status == REAMIER_FRAME_OK && native_background) {
    transparent = true;
    for (uint32_t y = 0; y < frame.height && transparent; ++y) {
      const auto *row = frame.rgba + static_cast<size_t>(y) * frame.stride_bytes;
      for (uint32_t byte = 0; byte < frame.width * 4u; ++byte)
        if (row[byte] != 0) { transparent = false; break; }
    }
  }
  HostFrame native;
  if (native_background && transparent) {
    // Do not force an otherwise untouched YUV native composition through RGB.
    // That extra conversion can change chroma around sharp edges on export.
    if (processor_->getNumInputs() > 0)
      if (auto *passthrough = processor_->renderInputVideoFrame(0, format)) return passthrough;
  } else if ((native_background || wet < 1) && processor_->getNumInputs() > 0) {
    native.reset(processor_->renderInputVideoFrame(0, rgba_format));
  }
  if (format != 0 && format != rgba_format)
    return diagnostic(REAMIER_ERROR_HOST_FORMAT,
                      "Video Bridge currently supports RGBA composition output only", time, rate);

  uint32_t width = frame.width, height = frame.height;
  if (!dimensions(width, height)) {
    if (native && host_layout(native.get())) {
      width = static_cast<uint32_t>(native->get_w());
      height = static_cast<uint32_t>(native->get_h());
    } else { width = 640; height = 360; }
  }
  if (native && !host_layout(native.get())) {
    char detail[180]{};
    std::snprintf(detail, sizeof(detail),
                  "Native background %dx%d format %08x stride %d is not a valid RGBA frame for project %ux%u",
                  native->get_w(), native->get_h(), native->get_fmt(), native->get_rowspan(), width, height);
    return diagnostic(REAMIER_ERROR_HOST_FRAME, detail, time, rate, width, height);
  }
  const NativeSampler background_sampler(native.get(), width, height);

  HostFrame output(processor_->newVideoFrame(static_cast<int>(width),
                                             static_cast<int>(height), rgba_format));
  if (!host_layout(output.get()) || output->get_w() != static_cast<int>(width) ||
      output->get_h() != static_cast<int>(height)) {
    report(REAMIER_ERROR_HOST_FRAME, "REAPER could not allocate the output video frame");
    return nullptr;
  }

  // Flatten onto black at the final Master boundary. MLT's intermediate frame
  // stays premultiplied RGBA; native input is interpreted as straight BGRA.
  // This 8-bit SDR calculation uses encoded RGB; it is not a linear-light or HDR
  // color-management implementation. Native alpha semantics require host tests.
  for (uint32_t y = 0; y < height; ++y) {
    const auto *foreground = status == REAMIER_FRAME_OK
        ? frame.rgba + static_cast<size_t>(y) * frame.stride_bytes : nullptr;
    auto *destination = reinterpret_cast<uint8_t *>(output->get_bits()) +
                        static_cast<size_t>(y) * output->get_rowspan();
    for (uint32_t x = 0; x < width; ++x) {
      const auto *fg = foreground ? foreground + x * 4 : nullptr;
      const auto bg = background_sampler.pixel(x, y);
      auto *out = destination + x * 4;
      const double alpha = fg ? fg[3] / 255. : 0;
      for (unsigned rgb = 0; rgb < 3; ++rgb) {
        const unsigned host_channel = 2 - rgb;
        const double dry = bg[rgb];
        const double base = native_background ? dry : 0;
        const double color = fg ? std::min(fg[rgb], fg[3]) : 0;
        out[host_channel] = rounded_byte(wet * (color + base * (1 - alpha)) +
                                          (1 - wet) * dry);
      }
      out[3] = 255;
    }
  }
  output->time_start = time;
  output->time_end = time + 1 / rate;
  return output.release();
}

} // namespace reamier::bridge
