// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
namespace reamier::detail {
constexpr bool retry_software(bool automatic,bool attempted_software) noexcept {
    return automatic && !attempted_software;
}
}
