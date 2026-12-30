// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "runtime.hpp"
#include "viewer_scope_policy.hpp"
#include <algorithm>

namespace rv {
// REAPER UI thread only. Keep a single immutable view across clock ticks,
// native scrub samples and RAM-preview requests, never one per open tab.
// The bridge, export jobs and project persistence keep using the original.
inline std::shared_ptr<const reamier::host::PreparedProject> scoped_view(
        const std::shared_ptr<const reamier::host::PreparedProject>& source,
        const std::string& owner) {
    using Project=reamier::host::PreparedProject;
    static std::weak_ptr<const Project> original;
    static std::shared_ptr<const Project> view;
    const int action=composition_view::decision(bool(source),owner.empty(),
        view && original.lock()==source,view && view->scene.bake_owner==owner);
    if(action==1)return view;
    view.reset();
    original.reset();
    if(action==0)return source;
    auto next=std::make_shared<Project>(*source);
    // Both renderers enter a group at bake_owner. Keep the full graph for
    // nested compositions. The sampled curves and masks remain shared.
    next->scene.bake_owner=owner;
    next->scene.viewed_source=owner;
    next->timeline_end=0;
    for(const auto& track:next->scene.tracks)for(const auto& clip:track.clips)
        if(clip.owner==owner)next->timeline_end=std::max(next->timeline_end,clip.range.end.to_double());
    original=source;
    view=std::move(next);
    return view;
}
}
