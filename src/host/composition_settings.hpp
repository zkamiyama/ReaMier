// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "inline_settings.hpp"
#include "reamier/working.hpp"

namespace reamier::host::composition_settings {
constexpr bool restore(bool undo,bool valid,bool current) noexcept {
    return undo && valid && current;
}
constexpr bool should_write(bool valid,bool target,bool overrideSet,bool changed) noexcept {
    return valid && (target || !overrideSet) && changed;
}

// "default" is a UI sentinel. Absent Root metadata preserves legacy rendering
// even when the user changes dimensions or the OCIO display alone.
inline std::string profile(const std::string& depth,const std::string& space,bool root) {
    if(root && depth=="default" && space=="default")return {};
    Working value;
    const auto wire=depth+","+space;
    if(!parse_working(wire,value,root))
        throw std::runtime_error("Choose a valid bit depth and working color space.");
    return value.depth || value.space?wire:std::string{};
}
struct Settings {
    int width=0,height=0;
    std::string project,config,display,view,composition;
    bool operator==(const Settings& b) const {
        return width==b.width && height==b.height && project==b.project && config==b.config &&
               display==b.display && view==b.view && composition==b.composition;
    }
    bool resize(const Settings& b) const {return width!=b.width || height!=b.height;}
};
inline bool changed(const Settings& old,const Settings& next,bool target,bool canvasValid) {
    if(!canvasValid)throw std::runtime_error("Canvas exceeds the renderer limit.");
    if(!target && !next.composition.empty())throw std::runtime_error("Choose a composition first.");
    return should_write(canvasValid,target,!next.composition.empty(),!(old==next));
}
}
