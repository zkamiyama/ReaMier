// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/renderer.hpp"
#include "playback_policy.hpp"
#include <algorithm>

namespace reamier::original {
// Only an isolated original whose compositing graph is the identity may
// supply a display frame. Unknown effects or profiles always run the graph.
inline const Clip* packed_clip(const Scene& scene,Time time,bool retained) {
    const bool playing=scene.playback_epoch && scene.playback_clock && scene.snapshot &&
        scene.playback_epoch==scene.playback_clock->load() && !scene.speculative;
    const bool isolated=!retained && !scene.capture && scene.bake_owner.empty() &&
        scene.viewed_source.empty() && scene.tracks.size()==1;
    const bool neutral=!scene.placebo_finish && scene.working.empty() && scene.ocio_config.empty() &&
        scene.preview_overlay_id.empty() && !scene.preview_overlay_mode;
    if(!playing || !isolated || !neutral)return nullptr;
    const auto& tr=scene.tracks.front();
    if(!tr.enabled || tr.opacity!=1 || !tr.effects.empty() || !tr.folder.empty() ||
       !tr.dissolves.empty() || tr.clips.size()!=1)return nullptr;
    const auto& c=tr.clips.front();
    if(!c.enabled || !c.range.contains(time) || c.kind!=LayerKind::media || !c.effects.empty() ||
       c.merge!=Merge::over || c.opacity!=1 || c.fade_in || c.fade_out || !c.parent.empty() || !c.parent_keys.empty() ||
       !c.owner.empty() || c.mask_transform || c.bypass || c.boundary!=automatic_view)return nullptr;
    const auto it=std::find_if(scene.media.begin(),scene.media.end(),[&](const MediaAsset& a){return a.id==c.source_id;});
    if(it==scene.media.end() || !it->direct_original || it->is_still_image || !it->exr_path.empty() ||
       it->state!=MediaState::ready || it->original_file_identity.empty())return nullptr;
    const bool sized=it->width==scene.width && it->height==scene.height;
    return packed_preview(playing,isolated,neutral,sized,true)?&c:nullptr;
}
// Straight source and premultiplied display bytes coincide only for
// opaque pixels. Check the actual decoded image, never infer from metadata.
inline bool packed_pixels(const DecodedFrame& image,int width,int height) noexcept {
    if(width<=0 || height<=0 || image.width!=width || image.height!=height ||
       !image.linear_premultiplied.empty() || image.rgba.size()!=std::size_t(width)*height*4)return false;
    std::uint8_t alpha=255;
    for(std::size_t i=3;i<image.rgba.size();i+=4)alpha&=image.rgba[i];
    return packed_preview(true,true,true,true,alpha==255);
}
}
