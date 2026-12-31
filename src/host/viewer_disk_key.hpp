// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "viewer_resident_sources.hpp"
#include "../render/checkpoints.hpp"

namespace rv::disk {
namespace identity {
// Use the same length-delimited scalar encoding as the checkpoint cache.
// The ordered scene and display namespace is independent of frame index,
// project handles, revision counters, LRU capacity and window identifiers.
class Key {
    reamier::detail::HistoryKey a,b;
    const std::function<bool()>& current;
    std::size_t left=0;
    struct Cancelled {};
    void consume(std::size_t n) {
        if(n>left) {
            if(current && !current())throw Cancelled{};
            left=16384;
        }
        left-=n;
    }
    void bytes(const void* address,std::size_t size) {
        auto p=static_cast<const unsigned char*>(address);
        while(size) {
            const auto chunk=std::min<std::size_t>(size,16384);
            consume(chunk);
            a.bytes(p,chunk);b.bytes(p,chunk);
            p+=chunk;size-=chunk;
        }
    }
    template<class T> void add(const T& value) {
        consume(sizeof(value));
        a.add(value);b.add(value);
    }
    void add(const std::string& s) {
        add(std::uint64_t(s.size()));
        bytes(s.data(),s.size());
    }
    template<class T> void add(const std::optional<T>& value) {
        add(bool(value));if(value)add(*value);
    }
public:
    explicit Key(const std::function<bool()>& live):current(live) {
        a.add(std::string("ReaMier Viewer 1A"));
        b.add(std::string("ReaMier Viewer 1B"));
#ifdef REAMIER_VERSION
        add(std::string(REAMIER_VERSION));
#endif
#ifdef REAMIER_RENDER_BUILD
        add(std::string(REAMIER_RENDER_BUILD));
#endif
#ifdef _WIN32
        add(std::string("win32"));
#else
        add(std::string("swell"));
#endif
#ifdef REAMIER_VIEWER_VK
        add(std::string("vulkan"));
#endif
#ifdef REAMIER_VIEWER_OCIO
        add(std::string("ocio"));
#endif
    }
    template<class... T> void fields(const T&... values) { (add(values),...); }
    std::string finish() const {return a.str()+b.str();}
    bool effects(const std::vector<reamier::Effect>& list) {
        add(list.size());
        for(const auto& e:list) {
            // Externally installed point packages may change independently
            // of a saved project or the version of the renderer.
            const auto spec=reamier::point_effect(e.service);
            if(spec && int(spec->id)>=1024)return false;
            fields(e.id,e.service,e.enabled,e.parameters.size(),e.properties.size());
            for(const auto& kv:e.parameters)fields(kv.first,kv.second);
            for(const auto& kv:e.properties)fields(kv.first,kv.second);
            for(double x:e.affine)add(x);
            fields(bool(e.frames),bool(e.caption));
            if(e.frames) {
                add(e.frames->size());
                for(const auto& pair:*e.frames) {
                    const auto& frame=pair.second;
                    fields(pair.first,frame.columns,frame.rows,frame.ids.size(),frame.values.size());
                    for(const auto& id:frame.ids)add(id);
                    for(const auto& kv:frame.values)fields(kv.first,kv.second);
                }
            }
            if(e.caption) {
                fields(e.caption->width,e.caption->height,e.caption->alpha.size());
                bytes(e.caption->alpha.data(),e.caption->alpha.size());
            }
        }
        return true;
    }
    bool scene(const reamier::host::PreparedProject& p,const std::vector<resident::Source>& stamps) {
        using namespace reamier;
        const auto& s=p.scene;
        if(!p.ready() || p.preview_bake || p.preview_float || !p.media_errors.empty() ||
           s.baked || s.float_baked || s.animation || s.preview_overlay_mode ||
           !s.preview_overlay_id.empty() || s.media.size()!=stamps.size() ||
           !resident::predictable(p,true))return false;
        fields(s.width,s.height,s.frame_rate,s.viewed_source,s.bake_owner,s.ocio_display,
               s.ocio_view,p.native_background,s.working.size());
        for(const auto& pair:s.working)fields(pair.first,pair.second.depth,pair.second.space);
        // Hash captured values directly. An in-process automation tag is
        // insufficient evidence for replaying an image from a prior run.
        add(p.automation.size());
        for(const auto& c:p.automation) {
            fields(c.effect_id,c.parameter_id,c.first_frame,bool(c.values));
            if(c.values) {
                add(c.values->size());
                bytes(c.values->data(),c.values->size()*sizeof(double));
            }
        }
        add(s.media.size());
        for(std::size_t i=0;i<s.media.size();++i) {
            const auto& m=s.media[i];
            const auto& f=stamps[i];
            if(m.state!=MediaState::ready || !m.exr_path.empty() || m.path.empty() ||
               (m.verified_size && *m.verified_size!=f.bytes) ||
               (m.verified_mtime && *m.verified_mtime!=f.verified) ||
               (m.direct_original ? m.original_file_identity.empty() :
                (!m.verified_mtime || m.content_hash.size()!=64)))return false;
            fields(m.id,m.path,m.content_hash,m.video_stream_index,m.width,m.height,m.frame_rate,
                   m.normalization_start,m.logical_extent,m.is_still_image,m.hold_first_frame_before_start,
                   m.hold_last_frame_until,m.normalized_frame_count,m.direct_original,m.original_epoch,
                   m.original_pts_base,m.original_rotation,m.original_file_identity,
                   f.volume,f.index,f.bytes,f.changed,f.subseconds,f.verified);
        }
        add(s.tracks.size());
        for(const auto& t:s.tracks) {
            fields(t.id,t.folder,t.opacity,t.enabled,t.solo,t.clips.size(),t.dissolves.size());
            if(!effects(t.effects))return false;
            for(const auto& c:t.clips) {
                const auto& m=c.mapping;
                fields(c.id,c.take_id,c.participant_id,c.source_id,c.range,c.merge,c.opacity,c.fade_in,c.fade_out,
                       c.stack_order,c.enabled,c.fit,c.in_curve.direction,c.in_curve.s,c.out_curve.direction,
                       c.out_curve.s,c.kind,c.rgb,c.parent,c.owner,c.mask_transform,c.bypass,c.boundary,
                       c.reverse_composition,c.composition_start,c.composition_length,c.parent_keys.size(),
                       m.timeline_origin,m.source_origin,m.rate,m.loop_range,m.markers.size());
                for(const auto& kv:c.parent_keys) {
                    add(kv.first);
                    for(double x:kv.second)add(x);
                }
                for(const auto& marker:m.markers)fields(marker.timeline,marker.source,marker.slope);
                if(!effects(c.effects))return false;
            }
            for(const auto& d:t.dissolves)
                fields(d.id,d.outgoing_participant_id,d.incoming_participant_id,d.range,d.phase_range,
                       d.stack_order,d.enabled,d.automatic);
        }
        return true;
    }
};
} // namespace identity

// The idle worker supplies the same checked file stamps used for RAM hits
// and verifies them again before publication. Never open a source here.
template<class W>
std::string key(const W& w,const std::vector<resident::Source>& stamps,bool surface,int width,int height,
                const std::function<bool()>& current={}) noexcept {
    try {
        const auto& s=w.settings;
        const auto& o=w.options;
        if(!w.snap || width<=0 || height<=0 || s.mode || s.inspect || !s.path.empty() ||
           s.overlayMode || !s.overlayId.empty() || !w.target.guide.points.empty())return {};
        identity::Key h(current);
        h.fields(surface,width,height,w.idle_cpu,o.backend,o.allow_software_vulkan,o.software_only,
                 o.preview_divisor,o.tile_rows,o.buffer_limit,s.display,s.view,s.look,s.exposure,s.gamma,
                 s.channel,s.checker,s.resolution,s.step,s.renderStep,s.zoom,s.overscan,s.panX,s.panY,s.roi,s.raw,s.x0,s.y0,s.x1,s.y1);
        if(!h.scene(*w.snap,stamps) || (current && !current()))return {};
        return h.finish();
    } catch(...) {return {};}
}
} // namespace rv::disk
