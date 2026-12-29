// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "viewer_display_cache.hpp"

namespace rv::ram {
// Lazy, one pending retirement. The codec and temporary file live off the
// renderer. A busy archive always yields to interactive work.
class Archive {
    struct Impl;
    std::unique_ptr<Impl> worker;
    std::shared_ptr<const reamier::Frame> load(Index index,bool allow_disk,bool canvas) noexcept;
public:
    Archive();
    Archive(Archive&&) noexcept;
    ~Archive();
    void configure(Bytes epoch,Budget budget,Bytes disk,bool compress) noexcept;
    bool offer(Index index,Saved image) noexcept;
    std::shared_ptr<const reamier::Frame> find(Index index,bool allow_disk) noexcept;
    bool restore_canvas(Index index,bool allow_disk,Entry& target) noexcept;
    bool enabled() const noexcept;
};
}
