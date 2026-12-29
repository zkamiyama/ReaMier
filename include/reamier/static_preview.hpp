// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "model.hpp"
#include <algorithm>
#include <cstddef>

namespace reamier::static_preview {
using Index=std::int64_t;
// Integer frame grid. Each dependency supplies a strict upper bound > first.
// A non-constant input limits this evaluation to the current frame.
constexpr Index bound(Index first,Index after,Index boundary,bool stable) noexcept {
    return stable?std::min(after,boundary):first+1;
}
constexpr bool contains(Index first,Index after,Index frame,bool same,bool live) noexcept {
    return same && live && first<=frame && frame<after;
}
constexpr std::size_t extend(std::size_t prefix,std::size_t position,bool stable) noexcept {
    return prefix==position && stable?prefix+1:prefix;
}
constexpr bool reopen(bool hadSources,bool verified,bool identical) noexcept {
    return hadSources && (!verified || !identical);
}
constexpr bool group_match(bool sameOwner,bool sameFolder,bool fullPull) noexcept {
    return sameOwner && sameFolder && fullPull;
}
// Equality of the shared token, not of these fields, certifies identical
// inputs. A new snapshot, source stamp or output contract needs a new token.
struct Prefix {
    Index first,after;
    std::size_t tracks;
    std::string folder{};
    bool covers(Time time,Time fps) const {
        const auto frame=time*fps;
        return contains(first,after,frame.floor(),true,frame.denominator()==1);
    }
};
}
