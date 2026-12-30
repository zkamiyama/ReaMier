// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <map>
#include <set>
#include <string>

namespace reamier::raw {
// Only the render worker certifies file identities and curve ownership. The
// actual node keys are derived at the requested (possibly fractional) time.
struct Graph {
    std::map<std::string,std::string> media;
    std::set<std::string> animated;
    // A paused parameter edit may reuse the same certified video sample.
    // The changing effect belongs in animated, even without keyframes.
    bool interactive=false;
};
}
