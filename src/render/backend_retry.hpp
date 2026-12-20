// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
namespace reamier::detail {
constexpr bool private_ready(bool found,bool complete) noexcept {
    return found && complete;
}
constexpr bool retry_software(bool automatic,bool attempted_software) noexcept {
    return automatic && !attempted_software;
}
}
