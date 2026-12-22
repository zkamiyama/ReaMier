// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/renderer.hpp"
#include <functional>

namespace reamier::original {
using ResolveSymbol=std::function<void*(const char* library,const char* name)>;
// Windows host sets this to its already-loaded, ABI-verified DLLs before any
// playback and clears it only after every media/renderer worker has joined.
void set_resolver(ResolveSymbol resolver);

struct Inspection {
    MediaAsset asset;
    bool audio_only=false;
};
using Cancel=std::function<bool()>;
Inspection inspect(const std::string& local_path,int video_ordinal=0,Cancel cancelled={});

enum class PixelRoute { rgba, viewer_yuv };
using SourceStamp = std::optional<std::string>;
SourceStamp file_identity(const std::string& absolute_path);

// One selected, seekable original, owned by the renderer's bounded producer
// cache. No disk file, audio routing, subprocess or whole-file frame index.
class Reader {
public:
    explicit Reader(const MediaAsset&,Cancel cancelled={},bool measure_demux=false);
    ~Reader();
    Reader(const Reader&)=delete;
    Reader& operator=(const Reader&)=delete;
    std::shared_ptr<const DecodedFrame> sample(Time source,Cancel cancelled={},PixelRoute route=PixelRoute::rgba);
    std::uint64_t decoded() const;
    std::uint64_t reused() const;
    std::uint64_t swscaled() const;
    std::uint64_t demuxed() const;
    std::uint64_t demux_wall_ns() const;
    std::uint64_t seeks() const;
private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

struct CursorOptions { bool distant=false,measure_demux=false; };
struct SourceWork {
    std::uint64_t decoded=0,demuxed=0,demux_wall_ns=0,seeks=0,secondary_created=0,lease_waits=0;
    std::size_t resident=0,peak=0;
};
class Pool {
public:
    Pool(); // Process opt-in: REAMIER_ORIGINAL_DISTANT_CURSORS=1.
    explicit Pool(CursorOptions);
    ~Pool();
    Pool(const Pool&)=delete;
    Pool& operator=(const Pool&)=delete;
    std::shared_ptr<const DecodedFrame> sample(const MediaAsset&,Time,Cancel={},PixelRoute route=PixelRoute::rgba);
    std::uint64_t decoded() const;
    std::uint64_t swscaled() const;
    SourceWork work() const;
private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};
bool allows_persistent_feedback(const Scene& scene);
}
