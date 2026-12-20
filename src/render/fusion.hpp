// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

namespace reamier::detail {
// Low nibble = source operation. Four nibbles in evaluation order follow.
// Scalars live in the parameter stream, never in a specialization key.
constexpr unsigned chain_source=12, terminal_over=1u<<20, max_points=4;
constexpr bool uses_parameter_stream(unsigned code) {
    const auto op=code&15u;
    return op==3 || op==chain_source || op==15;
}
constexpr bool fuse_output(bool managed,bool view,bool finish) {
    return managed && !view && !finish;
}
constexpr bool kernel_append(unsigned slots,unsigned op) {
    return slots<max_points && (op==1 || op==2);
}
constexpr unsigned kernel_code(unsigned base,unsigned slots,unsigned op) {
    return kernel_append(slots,op) ? base+(op<<(4*(slots+1))) : base;
}
constexpr unsigned specialized_key(unsigned request,unsigned ready,bool ok) {
    return ok && request==ready ? ready : 0;
}
}
