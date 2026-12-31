// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace reamier::fonts {
constexpr bool start_scan(bool cached,bool busy,bool refresh) noexcept {
    return !busy && (!cached || refresh);
}
constexpr bool replace(bool cached,bool nonempty) noexcept {
    return !cached || nonempty;
}
}
