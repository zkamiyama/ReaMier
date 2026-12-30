// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace rv::composition_view {
// Root and unavailable snapshots pass through unchanged. A revision number
// alone cannot identify an RPP after a reload or undo.
constexpr int decision(bool present,bool root,bool sameSnapshot,bool sameOwner) {
    return !present || root ? 0 : sameSnapshot && sameOwner ? 1 : 2;
}
}
