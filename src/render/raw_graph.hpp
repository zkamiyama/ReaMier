// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/model.hpp"
#include "reamier/point_registry.hpp"
#include "reamier/raw_policy.hpp"
#include "reamier/scrub_policy.hpp"
#include "kernel_plan.hpp"
#include <cmath>
#include "reamier/raw_inputs.hpp"
#include <type_traits>

namespace reamier::raw {
struct Node {
    std::string key;
    std::size_t cut=0;
    explicit operator bool() const noexcept { return !key.empty(); }
};

namespace dependency {
// Binary, process-local and length delimited. Never compare digests alone.
// If traversal or key storage exceeds its bound, render the node normally.
struct Ineligible {};
struct Key {
    std::string bytes;
    void append(const char* p,std::size_t n) {
        if(!n)return;
        if(!raw_policy::admit(bytes.size(),n,256u<<10))throw Ineligible{};
        bytes.append(p,n);
    }
    template<class T,std::enable_if_t<std::is_arithmetic_v<T> || std::is_enum_v<T>,int> = 0>
    void put(T v) {append(reinterpret_cast<const char*>(&v),sizeof(v));}
    void put(Time t) {put(t.numerator());put(t.denominator());}
    void put(const std::string& s) {put(s.size());append(s.data(),s.size());}
    template<class T> void put(const std::optional<T>& x) {put(bool(x));if(x)put(*x);}
    void put(const TimeRange& t) {put(t.start);put(t.end);}
    template<class... T> void add(const T&... v) {(put(v),...);}
    void effect(const Effect& fx) {
        add(fx.id,fx.service,fx.enabled,fx.parameters.size());
        for(const auto& pair:fx.parameters)add(pair.first,pair.second);
        put(fx.properties.size());
        for(const auto& pair:fx.properties)add(pair.first,pair.second);
        for(auto x:fx.affine)put(x);
    }
};
inline bool local(const Effect& fx) {
    if(fx.frames || fx.caption)return false;
    if(const auto* spec=point_effect(fx.service))
        return int(spec->id)<1024 && !detail::temporal_effect(spec->id) &&
            (!spec->spatial || spec->id==PointId::box_blur || spec->id==PointId::gaussian_blur ||
             spec->id==PointId::directional_blur || spec->id==PointId::vignette);
    return fx.service=="reamier.brightness" || fx.service=="reamier.opacity" ||
           fx.service=="reamier.transform";
}
inline bool enabled(const Scene& s) {
    return s.raw_graph && !s.preview_overlay_mode && s.preview_overlay_id.empty() &&
           s.ocio_config.empty() && !s.placebo_finish && s.width>0 && s.height>0;
}
struct Walk {
    const Scene& scene;
    int visits=0;
    void contract(Key& k,char kind,const std::string& owner) const {
        const auto profile=scene.profile(owner);
        k.add(kind,scene.width,scene.height,scene.frame_rate,scene.preview_history,
              scene.working.empty(),owner,profile.depth,profile.space,scene.viewed_source);
    }
    bool effects(Key& k,const std::vector<Effect>& list,Time t) const {
        for(const auto& fx:list)if(fx.service!="reamier.time_remap") {
            // The first transform may act on an adjustment mask. A
            // disabled preceding effect still occupies its stack position.
            if(!fx.enabled){k.add('d',fx.id,fx.service);continue;}
            if(!raw_policy::stable(local(fx),true,!scene.raw_graph->animated.count(fx.id),true))return false;
            k.put('e');k.effect(evaluate_effect(fx,t,scene.animation));
        }
        k.put('E');
        return true;
    }
    bool source(Key& k,const Clip& c,Time t,bool exact,unsigned depth) {
        k.add(c.kind,c.id,c.source_id,c.fit,c.boundary);
        if(c.kind==LayerKind::solid) {k.put(c.rgb);return true;}
        if(c.kind==LayerKind::graphics)return true;
        if(c.kind==LayerKind::composition) {
            if(scene.baked || scene.float_baked || c.boundary==display_view || c.source_id.empty())return false;
            // Repeated instances may consume an intra-frame packed copy.
            // Retain only their shared child fold, never elide the first
            // caller and change which instance observes that rounding.
            unsigned references=0;
            for(const auto& tr:scene.tracks)for(const auto& other:tr.clips)
                if(other.kind==LayerKind::composition && other.source_id==c.source_id &&
                   ++references>1)return false;
            auto child=fold(c.source_id,{},c.composition_start+video_source_time(scene,c,t),depth+1,true);
            if(!child)return false;
            k.put(child.key);
            return true;
        }
        if(c.kind!=LayerKind::media)return false;
        const auto it=scene.raw_graph->media.find(c.source_id);
        const auto& m=find_media(scene,c.source_id);
        if(m.state!=MediaState::ready || !m.exr_path.empty())return false;
        // A paused edit keeps the decoded input and unchanged lower tracks
        // eligible. Key the same rational source timestamp as decode_clip,
        // including trims and remaps, never the project frame number.
        // During playback the ordinary moving source advances with the
        // clock. Do not allocate a full paused RAW plane for every frame.
        // Still, remapped and temporal inputs keep their own rules.
        const bool interactive=scrub_policy::hold_source(scene.raw_graph->interactive,scene.playback_epoch!=0);
        std::optional<Time> sample;
        if(!m.is_still_image && (exact || interactive))sample=video_source_time(scene,c,t);
        if(!raw_policy::exact_source(it!=scene.raw_graph->media.end(),m.is_still_image,
                                     sample.has_value(),interactive,exact))return false;
        k.add(it->second,m.path,m.content_hash,m.video_stream_index,m.width,m.height,m.frame_rate,
              m.normalization_start,m.logical_extent,m.is_still_image,m.hold_first_frame_before_start,
              m.hold_last_frame_until,m.normalized_frame_count,m.direct_original,m.original_epoch,
              m.original_pts_base,m.original_rotation,m.original_file_identity);
        if(sample)k.put(*sample);
        return true;
    }
    Node fold(const std::string& owner,const std::string& folder,Time t,unsigned depth,bool requireAll) {
        if(depth>=48 || ++visits>4096)throw Ineligible{};
        Key k;contract(k,'g',owner);k.put(folder);
        const auto stack=render_stack(scene,folder);
        std::size_t cut=0;
        bool pixels=false;
        for(const auto i:stack) {
            if(++visits>4096)throw Ineligible{};
            const auto& tr=scene.tracks[i];
            Key branch;branch.add(tr.id,tr.opacity);
            bool contributed=false;
            if(std::any_of(scene.tracks.begin(),scene.tracks.end(),[&](const VideoTrack& child){return child.folder==tr.id;})) {
                auto children=fold(owner,tr.id,t,depth+1,true);
                if(!children)break;
                branch.put(children.key);contributed=true;
            } else branch.put(std::string{});
            bool ok=true;
            for(const auto& layer:layers_at(tr,t,&owner)) {
                if(layer.dissolve){ok=false;break;}
                const Clip& c=*(layer.outgoing?layer.outgoing:layer.incoming);
                if(!c.parent.empty() || !c.parent_keys.empty() ||
                   (c.fade_in && c.fade_in->contains(t)) || (c.fade_out && c.fade_out->contains(t))) {
                    ok=false;break;
                }
                branch.add('c',c.bypass,c.mask_transform,c.merge,clip_opacity_at(c,t));
                if(c.kind==LayerKind::adjustment)branch.add(c.kind,c.id);
                else if(!source(branch,c,t,false,depth)){ok=false;break;}
                if(!effects(branch,c.effects,t)){ok=false;break;}
                contributed=true;
            }
            if(!ok || !effects(branch,tr.effects,t))break;
            k.put(branch.bytes);
            pixels|=contributed;
            ++cut;
        }
        if(!pixels || !cut || (requireAll && cut!=stack.size()))return {};
        return {std::move(k.bytes),cut};
    }
};
}
inline Node group(const Scene& scene,const std::string& owner,const std::string& folder,Time time) noexcept {
    if(!dependency::enabled(scene))return {};
    try {return dependency::Walk{scene}.fold(owner,folder,time,0,false);}
    catch(...) {return {};}
}
inline Node clip(const Scene& scene,const Clip& c,Time time,std::size_t count) noexcept {
    if(!dependency::enabled(scene) || c.kind==LayerKind::adjustment)return {};
    try {
        dependency::Walk walk{scene};
        dependency::Key k;walk.contract(k,'c',c.owner);
        bool temporal=false,mapped=bool(c.mapping.loop_range);
        for(const auto& fx:c.effects)if(fx.enabled) {
            if(auto* spec=point_effect(fx.service))temporal|=detail::temporal_effect(spec->id);
            mapped|=fx.service=="reamier.time_remap";
        }
        if(!walk.source(k,c,time,temporal || mapped,0))return {};
        // Preserve existing kernel fusion. A standalone point/spatial pass
        // flushes the entire chain. A temporal pull also starts a new pass.
        std::size_t n=0,cut=0,end=k.bytes.size();
        for(const auto& fx:c.effects) {
            if(fx.service=="reamier.time_remap")continue;
            const auto* spec=fx.enabled?point_effect(fx.service):nullptr;
            if(spec && detail::temporal_effect(spec->id)) {cut=n;end=k.bytes.size();break;}
            if(!raw_policy::prefix(n,count,true))break;
            if(fx.enabled && (!dependency::local(fx) || scene.raw_graph->animated.count(fx.id)))break;
            auto evaluated=evaluate_effect(fx,time,scene.animation);
            k.effect(evaluated);++n;
            if(spec && detail::standalone_point(evaluated,*spec).operation){cut=n;end=k.bytes.size();}
        }
        // The last chain can also be retained when no terminal opacity
        // would be fused into it. Prefer an earlier materialized prefix
        // before an editable transform (e.g. a blur followed by a pan).
        if(!cut && n==count && n && clip_opacity_at(c,time)==1 && !temporal) {
            cut=n;end=k.bytes.size();
        }
        if(!cut && c.kind==LayerKind::composition)return {};
        if(!cut && !temporal && !mapped && c.kind!=LayerKind::media)return {};
        k.bytes.resize(end);k.put(cut);
        return {std::move(k.bytes),cut};
    } catch(...) {return {};}
}
// The first dirty-region contract is a stack of translated planes with
// pointwise gains. A transform reads a one-pixel bilinear halo. Other
// samplers need their own footprint contracts before they can use this path.
inline bool tiles(const Scene& s,Time t) noexcept {
    if(!dependency::enabled(s))return false;
    double halo=0;
    for(const auto& tr:s.tracks) {
        if(!tr.folder.empty() || !tr.dissolves.empty())return false;
        for(const auto& fx:tr.effects)
            if(fx.enabled && (fx.frames || fx.caption ||
               (fx.service!="reamier.brightness" && fx.service!="reamier.opacity")))return false;
        for(const auto& c:tr.clips) {
            if(!c.parent.empty() || !c.parent_keys.empty())return false;
            if(c.kind==LayerKind::media) {
                if(!s.raw_graph->media.count(c.source_id))return false;
                auto asset=std::find_if(s.media.begin(),s.media.end(),[&](const auto& m){return m.id==c.source_id;});
                if(asset==s.media.end() || !asset->is_still_image)return false;
            } else if(c.kind!=LayerKind::solid)return false;
            int transforms=0;
            for(const auto& fx:c.effects)if(fx.enabled) {
                if(fx.frames || fx.caption)return false;
                if(fx.service=="reamier.transform") {
                    if(++transforms>1)return false;
                    if(c.enabled && c.owner==s.bake_owner && c.range.contains(t)) {
                        try {
                            const auto evaluated=evaluate_effect(fx,t,s.animation);
                            const auto& params=evaluated.parameters;
                            const auto get=[&](const char* name,double def){
                                auto i=params.find(name);
                                return i==params.end()?def:i->second;
                            };
                            if(get("rotation_degrees",0)!=0 || get("scale_x",1)!=1 ||
                               get("scale_y",1)!=1)return false;
                            halo+=std::abs(get("translate_y",0));
                        } catch(...) {return false;}
                    }
                } else if(fx.service!="reamier.brightness" && fx.service!="reamier.opacity")return false;
            }
        }
    }
    // Do not turn a large displacement into repeated full-canvas passes.
    return halo>0 && halo<=256;
}
inline Node tile(const Scene& s,Time t,int top,int rows) noexcept {
    if(!tiles(s,t) || top<0 || rows<=0 || top>s.height-rows)return {};
    try {
        dependency::Key k;
        dependency::Walk{s}.contract(k,'t',s.bake_owner);
        k.add(top,rows);
        for(auto i:render_stack(s,{})) {
            const auto& tr=s.tracks[i];
            k.add('t',tr.id,tr.opacity);
            for(const auto& l:layers_at(tr,t,&s.bake_owner)) {
                const auto& c=*(l.outgoing?l.outgoing:l.incoming);
                k.add('c',c.merge,clip_opacity_at(c,t));
                if(!dependency::Walk{s}.source(k,c,t,false,0))return {};
                for(const auto& fx:c.effects)if(fx.enabled) {
                    auto e=evaluate_effect(fx,t,s.animation);
                    if(e.service=="reamier.transform") {
                        const auto val=[&](const char* name,double def){
                            auto it=e.parameters.find(name);
                            return it==e.parameters.end()?def:it->second;
                        };
                        const double y=val("translate_y",0);
                        if(val("scale_x",1)!=1 || val("scale_y",1)!=1 ||
                           val("rotation_degrees",0)!=0 || !(std::abs(y)<=16384))return {};
                        const auto lo=std::clamp(int(std::floor(float(y))),0,s.height);
                        const auto hi=std::clamp(s.height+int(std::ceil(float(y))),0,s.height);
                        // Even a plane shifted just outside the canvas has a
                        // one-pixel fringe. Do not discard it on subpixels.
                        const bool outside=raw_policy::covered(top,top+rows,lo,hi,1) &&
                            (hi!=lo || std::abs(y)>=s.height+1.);
                        k.put(outside);
                        if(outside) {
                            if(!(std::abs(val("translate_x",0))<=16384))return {};
                            e.parameters.erase("translate_x");
                            e.parameters.erase("translate_y");
                        }
                    }
                    k.put('e');k.effect(e);
                }
                k.put('E');
            }
            k.put('T');
            for(const auto& fx:tr.effects)if(fx.enabled) {
                k.put('e');k.effect(evaluate_effect(fx,t,s.animation));
            }
            k.put('E');
        }
        return {std::move(k.bytes),0};
    } catch(...) {return {};}
}
}
