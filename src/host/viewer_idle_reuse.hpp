// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "runtime.hpp"
#include "reamier/idle_policy.hpp"
#include "reamier/point_registry.hpp"
#include "../render/spatial_footprint.hpp"
#include <algorithm>
#include <cstring>
#include <set>
#include <string_view>
#include <tuple>

namespace rv::idle {
// This certificate covers only the immutable scene inputs. The caller also
// owns the project, display contract, source stamps and cancellation checks.
// Never validate an alias by comparing just its first or last frame.
struct Reuse {
    using Index=std::int64_t;
    bool valid=false;
    std::vector<std::pair<Index,Index>> dirty;
    bool keep(Index first,Index after) const noexcept {
        if(!valid || first<0 || after<=first)return false;
        const auto next=std::lower_bound(dirty.begin(),dirty.end(),first,
            [](auto range,Index index){return range.second<=index;});
        return next==dirty.end() || reamier::idle_policy::untouched(first,after,next->first,next->second);
    }
};

namespace edits {
using namespace reamier;
inline bool bits(double a,double b) {return std::memcmp(&a,&b,sizeof(a))==0;}
inline bool same(const MediaAsset& a,const MediaAsset& b) {
    const auto fields=[](const MediaAsset& m) {
        return std::tie(m.id,m.path,m.content_hash,m.video_stream_index,m.width,m.height,m.frame_rate,
            m.normalization_start,m.logical_extent,m.state,m.is_still_image,m.hold_first_frame_before_start,
            m.hold_last_frame_until,m.normalized_frame_count,m.verified_mtime,m.exr_path,m.direct_original,
            m.original_epoch,m.original_pts_base,m.original_rotation,m.verified_size,m.original_file_identity);
    };
    return fields(a)==fields(b);
}
// Never trust the automation digest alone. Group curves by owner, preserving
// parameter order within each owner. Changed curves invalidate the full
// layer support, including any samples reached through interpolation.
using Changed=std::set<std::string_view>;
inline Changed curves(const host::PreparedProject& a,const host::PreparedProject& b) {
    using Curve=host::SampledParameter;
    using List=std::vector<const Curve*>;
    std::map<std::string_view,std::pair<List,List>> owners;
    for(const auto& c:a.automation)owners[c.effect_id].first.push_back(&c);
    for(const auto& c:b.automation)owners[c.effect_id].second.push_back(&c);
    std::size_t remaining=262144;
    const auto equal=[&](const Curve* x,const Curve* y) {
        if(x->parameter_id!=y->parameter_id || x->first_frame!=y->first_frame)return false;
        if(x->values==y->values)return true;
        if(!x->values || !y->values || x->values->size()!=y->values->size())return false;
        const auto n=x->values->size();
        if(n>remaining)return false;
        remaining-=n;
        return !n || std::memcmp(x->values->data(),y->values->data(),n*sizeof(double))==0;
    };
    Changed changes;
    for(const auto& [id,lists]:owners)
        if(!std::equal(lists.first.begin(),lists.first.end(),lists.second.begin(),lists.second.end(),equal))
            changes.insert(id);
    return changes;
}
inline bool same(const std::vector<Effect>& a,const std::vector<Effect>& b,const Changed& changed) {
    return std::equal(a.begin(),a.end(),b.begin(),b.end(),[&](const auto& l,const auto& r) {
        return l.id==r.id && !changed.count(l.id) && l.enabled==r.enabled && l.service==r.service && l.properties==r.properties &&
            std::equal(l.affine.begin(),l.affine.end(),r.affine.begin(),bits) &&
            std::equal(l.parameters.begin(),l.parameters.end(),r.parameters.begin(),r.parameters.end(),
                [](const auto& x,const auto& y){return x.first==y.first && bits(x.second,y.second);});
    });
}
inline bool same(const Clip& a,const Clip& b,const Changed& changed) {
    const auto fields=[](const Clip& c) {
        return std::tie(c.id,c.take_id,c.participant_id,c.source_id,c.range,c.mapping.timeline_origin,
            c.mapping.source_origin,c.mapping.rate,c.mapping.loop_range,c.fade_in,c.fade_out,c.stack_order,
            c.enabled,c.fit,c.kind,c.merge,c.rgb,c.mask_transform,c.bypass,c.boundary);
    };
    return fields(a)==fields(b) && bits(a.opacity,b.opacity) && bits(a.in_curve.s,b.in_curve.s) &&
        bits(a.in_curve.direction,b.in_curve.direction) && bits(a.out_curve.s,b.out_curve.s) &&
        bits(a.out_curve.direction,b.out_curve.direction) && same(a.effects,b.effects,changed) &&
        std::equal(a.mapping.markers.begin(),a.mapping.markers.end(),b.mapping.markers.begin(),
            b.mapping.markers.end(),[](const auto& x,const auto& y) {
                return x.timeline==y.timeline && x.source==y.source && bits(x.slope,y.slope);
            });
}

// Limit work before considering a migration. Other graphs can still use the
// normal per-node RAW cache, but don't carry final images across an edit.
inline bool local(const host::PreparedProject& p) {
    const auto& s=p.scene;
    if(!p.ready() || p.automation.size()>8192 || !p.proxies.empty() || p.preview_bake || p.preview_float ||
       s.frame_rate<=0 || s.animation || s.baked || s.float_baked || s.placebo_finish || !s.ocio_config.empty() ||
       !s.viewed_source.empty() || !s.bake_owner.empty() || !s.preview_overlay_id.empty() || s.preview_overlay_mode ||
       s.tracks.size()>512 || s.media.size()>4096 || s.working.size()>512)return false;
    std::size_t left=8192;
    const auto fits=[&](std::size_t n){if(n>left)return false;left-=n;return true;};
    const auto closed=[&](const auto& list) {
        if(!fits(list.size()))return false;
        for(const auto& fx:list) {
            if(!fits(fx.parameters.size()) || !fits(fx.properties.size()) || fx.frames || fx.caption)return false;
            if(!fx.enabled)continue;
            if(auto spec=point_effect(fx.service)) {
                if(int(spec->id)>=1024 || detail::temporal_effect(spec->id) ||
                   (spec->spatial && spec->id!=PointId::box_blur && spec->id!=PointId::gaussian_blur &&
                    spec->id!=PointId::directional_blur && spec->id!=PointId::vignette))return false;
            } else if(fx.service!="reamier.brightness" && fx.service!="reamier.opacity" &&
                      fx.service!="reamier.transform" && fx.service!="reamier.time_remap")return false;
        }
        return true;
    };
    for(const auto& t:s.tracks) {
        if(!t.folder.empty() || !fits(t.clips.size()) || !fits(t.dissolves.size()) || !closed(t.effects))return false;
        for(const auto& c:t.clips) {
            if(!c.owner.empty() || !c.parent.empty() || !c.parent_keys.empty() || c.boundary==display_view ||
               (c.kind!=LayerKind::solid && c.kind!=LayerKind::graphics && c.kind!=LayerKind::media && c.kind!=LayerKind::adjustment) ||
               !closed(c.effects) || !fits(c.mapping.markers.size()))return false;
        }
    }
    return true;
}
} // namespace edits

inline Reuse compare(const reamier::host::PreparedProject& before,
                     const reamier::host::PreparedProject& after) noexcept {
    using namespace reamier;
    const auto& a=before.scene;
    const auto& b=after.scene;
    try {
        if(!edits::local(before) || !edits::local(after) || a.width!=b.width || a.height!=b.height ||
           a.frame_rate!=b.frame_rate || a.ocio_display!=b.ocio_display || a.ocio_view!=b.ocio_view ||
           before.native_background!=after.native_background ||
           !std::equal(a.working.begin(),a.working.end(),b.working.begin(),b.working.end(),[](const auto& x,const auto& y){
               return x.first==y.first && x.second.depth==y.second.depth && x.second.space==y.second.space;}) ||
           !std::equal(a.media.begin(),a.media.end(),b.media.begin(),b.media.end(),[](const auto& x,const auto& y){
               return edits::same(x,y);}))return {};
        const auto curves=edits::curves(before,after);
        if(curves.empty() && a.automation_key!=b.automation_key)return {};
        Reuse result;
        const auto boundary=[&](Time t) {
            const auto f=t*a.frame_rate;
            return f<=0 ? std::int64_t(0) : f.floor()+(f.denominator()!=1);
        };
        const auto exclude=[&](const TimeRange& range) {
            const auto l=boundary(range.start),r=boundary(range.end);
            if(l<r)result.dirty.emplace_back(l,r);
        };
        // For a flat local stack, only active clips can contribute. Allow
        // overlap: exclude every changed layer's full old AND new support.
        std::map<std::string_view,std::size_t> tracks;
        std::size_t ordinal=0;
        const auto oldOrder=render_stack(a,{}),newOrder=render_stack(b,{});
        for(auto i:oldOrder)if(!tracks.emplace(a.tracks[i].id,i).second)return {};
        for(auto i:newOrder) {
            const auto& tr=b.tracks[i];
            auto at=tracks.find(tr.id);
            if(at==tracks.end()) {
                for(const auto& c:tr.clips)exclude(c.range);
                continue;
            }
            while(ordinal<oldOrder.size() && oldOrder[ordinal]!=at->second)++ordinal;
            if(ordinal==oldOrder.size())return {}; // common layers were reordered
            ++ordinal;
            const auto& old=a.tracks[at->second];
            tracks.erase(at);
            const bool changed=!edits::bits(tr.opacity,old.opacity) || !edits::same(tr.effects,old.effects,curves);
            std::map<std::string_view,const Clip*> previous;
            for(const auto& c:old.clips)if(!previous.emplace(c.id,&c).second)return {};
            for(const auto& c:tr.clips) {
                auto it=previous.find(c.id);
                if(it==previous.end())exclude(c.range);
                else {
                    if(changed || !edits::same(c,*it->second,curves)) {
                        exclude(c.range);
                        exclude(it->second->range);
                    }
                    previous.erase(it);
                }
            }
            for(const auto& removed:previous)exclude(removed.second->range);
            // A dissolve can change participants even when an old item's
            // support doesn't overlap the transition. Exclude both phases.
            for(const auto& d:old.dissolves)exclude(d.range);
            for(const auto& d:tr.dissolves)exclude(d.range);
        }
        for(const auto& removed:tracks)for(const auto& c:a.tracks[removed.second].clips)exclude(c.range);
        auto& ranges=result.dirty;
        std::sort(ranges.begin(),ranges.end());
        std::size_t n=0;
        for(const auto& range:ranges) {
            if(n && ranges[n-1].second>=range.first)
                ranges[n-1].second=std::max(ranges[n-1].second,range.second);
            else ranges[n++]=range;
        }
        ranges.resize(n);
        result.valid=true;
        return result;
    } catch(...) {return {};}
}
}
