// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>

namespace reamier::pipeline {
// One foreground Viewer owns this mailbox. The two callbacks are installed
// before publication and run only on the optional compiler thread.
class Activity {
    using Clock=std::chrono::steady_clock;
    std::atomic<std::int64_t> until{0};
    static std::int64_t now() noexcept {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
            Clock::now().time_since_epoch()).count();
    }
public:
    std::atomic<int> effect{0};
    std::atomic<std::uint64_t> started_ns{0};
    std::atomic<unsigned> demanded{0},prepared{0},restored{0};
    void (*lower_priority)() noexcept=nullptr;
    std::function<bool()> spare;
    // A blocked or suspended host cannot keep granting speculative work.
    void allow(bool enabled) noexcept {
        until.store(enabled?now()+250:0,std::memory_order_release);
    }
    bool allowed() const noexcept {
        auto expiry=until.load(std::memory_order_acquire);
        return expiry && now()<expiry;
    }
};
}
