// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/renderer.hpp"
#include <atomic>
namespace rv {
struct RenderKey {
    reamier::RenderBackend backend{};
    bool allow_software=false,software_only=false,automatic=false;
    std::uint64_t bytes=0;
    int rows=0;
    unsigned workers=0;
    std::uint64_t parallel_bytes=0;
    explicit RenderKey(const reamier::RendererOptions& o):
        backend(o.backend),allow_software(o.allow_software_vulkan),software_only(o.software_only),
        automatic(o.auto_gpu_budget),bytes(o.auto_gpu_budget?0:o.buffer_limit),rows(o.tile_rows),
        workers(o.workers),parallel_bytes(o.parallel_bytes) {}
    bool operator==(const RenderKey& b) const {
        return backend==b.backend && allow_software==b.allow_software && software_only==b.software_only &&
            automatic==b.automatic && bytes==b.bytes && rows==b.rows &&
            workers==b.workers && parallel_bytes==b.parallel_bytes;
    }
};
class RenderAdmission {
public:
    std::uint64_t ticket() const {return generation.load(std::memory_order_acquire);}
    void invalidate(){generation.fetch_add(1,std::memory_order_acq_rel);}
    bool current(std::uint64_t issued) const {return ticket()==issued;}
private:
    std::atomic<std::uint64_t> generation{0};
};
}
