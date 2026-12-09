#pragma once

// This is free and unencumbered software released into the public domain.

#include "reamier/model.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace reamier {

// Owned, tightly packed, premultiplied RGBA8. Fully transparent pixels are
// canonical (0,0,0,0). Color arithmetic is in the SDR encoded RGB domain.
struct Frame {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba;
    std::size_t stride() const noexcept { return static_cast<std::size_t>(width) * 4; }
};

enum class RenderErrorCode {
    invalid_scene,
    media_not_ready,
    missing_media,
    media_changed,
    decode_failed,
    unsupported_effect,
};

class RenderError : public std::runtime_error {
public:
    RenderError(RenderErrorCode code, std::string message);
    RenderErrorCode code() const noexcept { return code_; }
private:
    RenderErrorCode code_;
};

// Hard limits for the reference CPU path. Portrait canvases use the same pixel
// budget. Decoder-internal allocations and frames retained by callers are not
// included in the compositor's per-call working-buffer budget.
struct RendererLimits {
    static constexpr int max_canvas_dimension = 4096;
    static constexpr std::uint64_t max_canvas_pixels = 4096ULL * 2304;
    static constexpr int max_source_dimension = 16384;
    static constexpr std::uint64_t max_source_pixels = 64ULL * 1024 * 1024;
    static constexpr std::size_t max_cached_decoders = 16;
    static constexpr std::uint64_t max_cached_source_pixels = max_source_pixels;
    static constexpr std::uint64_t max_working_buffer_bytes = 1024ULL * 1024 * 1024;
};

struct DecoderCacheStats {
    std::size_t resident_decoders = 0;
    std::uint64_t resident_source_pixels = 0;
    std::uint64_t opened_decoders = 0;
    std::uint64_t evicted_decoders = 0;
};

// MLT performs silent source decoding. The reference CPU compositor implements
// fit, transform, brightness, opacity, premultiplied dissolves and source-over.
// MLT access (including destruction and lazy get_image) is globally serialized.
// No preview/export fallback is performed: a failed frame throws RenderError.
class Renderer {
public:
    explicit Renderer(std::string mlt_repository_path = {});
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;
    Renderer(Renderer&&) = delete;
    Renderer& operator=(Renderer&&) = delete;

    Frame render(const Scene& scene, Time absolute_project_time);
    Frame render_frame(const Scene& scene, std::int64_t frame_index);
    void clear_cache();
    DecoderCacheStats decoder_cache_stats() const;

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace reamier
