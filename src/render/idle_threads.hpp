// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace reamier::idle_policy {
// Only dedicated idle threads opt in, for their entire lifetime. Do not
// change the shared row pool or the process-wide FFmpeg thread settings.
inline thread_local bool dedicated_worker=false;
constexpr unsigned threads(bool background,unsigned ordinary) noexcept {
    return background?1u:ordinary;
}
inline unsigned worker_threads(unsigned ordinary) noexcept {
    return threads(dedicated_worker,ordinary);
}
}
