// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "viewer_resident_sources.hpp"
#include "reamier/static_preview.hpp"
#include "reamier/raw_inputs.hpp"
#include <cstdlib>
#include <string_view>

namespace reamier::host::spans {
using namespace static_preview;
struct Plan {
    Index after; // exclusive bound on the root output
    std::shared_ptr<const Prefix> raw;
    bool reopen=false;
    std::shared_ptr<const raw::Graph> graph{};
};
inline bool enabled() {
    const auto* option=std::getenv("REAMIER_RAW_CACHE");
    return !option || std::string_view(option)!="0";
}
inline std::shared_ptr<const raw::Graph> graph(const PreparedProject& p,
        const std::optional<std::vector<rv::resident::Source>>& stamps) {
    if(!enabled() || p.scene.animation || !p.scene.ocio_config.empty() || p.scene.placebo_finish)return {};
    auto graph=std::make_shared<raw::Graph>();
    if(stamps && p.proxies.empty() && stamps->size()==p.scene.media.size()) {
        for(std::size_t i=0;i<stamps->size();++i) {
            const auto& file=(*stamps)[i];
            const std::uint64_t values[]={file.volume,file.index,file.bytes,std::uint64_t(file.changed),
                std::uint64_t(file.subseconds),std::uint64_t(file.verified)};
            graph->media.emplace(p.scene.media[i].id,
                std::string(reinterpret_cast<const char*>(values),sizeof(values)));
        }
    }
    for(const auto& curve:p.automation)graph->animated.insert(curve.effect_id);
    return graph;
}

// Walk the same visible bottom-to-top stack as the MLT pull. Opacity, masks
// and working-profile conversions are part of that fold. Never regroup
// blends across a moving input: associativity would change rounded pixels.
class Analysis {
    const PreparedProject& project;
    const Scene& scene;
    Index first,limit;
    Time time;
    mutable unsigned visits=0;
    Index boundary(Time t,Time offset) const {
        const auto n=(t-offset)*scene.frame_rate;
        return n.floor()+(n.denominator()!=1);
    }
    Index effects(const std::vector<Effect>& list,Index end) const {
        for(const auto& fx:list)if(fx.enabled) {
            if(fx.frames || fx.caption)return first+1;
            // Spatial packages may read the frame clock, audio or a sibling
            // raw source. Only kernels with known local inputs are certified.
            if(const auto* spec=point_effect(fx.service)) {
                if(int(spec->id)>=1024 || detail::temporal_effect(spec->id) ||
                   (spec->spatial && spec->id!=PointId::box_blur &&
                    spec->id!=PointId::gaussian_blur && spec->id!=PointId::directional_blur &&
                    spec->id!=PointId::vignette))return first+1;
            } else if(fx.service!="reamier.brightness" && fx.service!="reamier.opacity" &&
                      fx.service!="reamier.transform" && fx.service!="reamier.time_remap")return first+1;
            for(const auto& curve:project.automation)if(curve.effect_id==fx.id) {
                // Check the actual evaluator coordinates as well as the
                // integer host sample. Endpoints alone miss excursions.
                const auto sample=[&](Index i) {
                    const auto x=frame_time(i,scene.frame_rate).to_double()*scene.frame_rate.to_double();
                    return std::make_pair(curve.sample(double(i)),curve.sample(x));
                };
                const auto initial=sample(first);
                // Bound scanning on the render worker even for an enormous
                // constant curve. At the limit re-evaluate instead of guessing.
                end=std::min(end,first+4096);
                for(auto i=first+1;i<end;++i)if(sample(i)!=initial){end=i;break;}
            }
        }
        return end;
    }
    Index track(const VideoTrack& tr,unsigned depth,const std::string& owner,Time offset) const {
        if(depth>=48 || ++visits>4096)return first+1;
        auto end=limit;
        const Time at=time+offset;
        for(const auto& c:tr.clips) {
            if(!c.enabled || c.owner!=owner || c.kind==LayerKind::controller || c.range.end<=at)continue;
            if(at<c.range.start) {
                end=bound(first,end,boundary(c.range.start,offset),true);
                continue;
            }
            if(!c.parent.empty() || !c.parent_keys.empty())return first+1;
            const auto remap=std::any_of(c.effects.begin(),c.effects.end(),[](const Effect& fx) {
                return fx.enabled && fx.service=="reamier.time_remap";
            });
            if(c.kind==LayerKind::composition) {
                // An exact unit-rate offset maps all child boundaries back
                // onto the parent grid. Other mappings use per-sample keys.
                if(remap || c.reverse_composition || c.mapping.rate!=1 || c.mapping.loop_range ||
                   !c.mapping.markers.empty() || c.source_id.empty() || !project.automation.empty() ||
                   project.preview_bake || project.preview_float || project.export_bake || project.export_float ||
                   scene.baked || scene.float_baked)return first+1;
                auto start=offset+c.composition_start+c.mapping.source_origin-c.mapping.timeline_origin;
                for(auto index:render_stack(scene,{})) {
                    end=std::min(end,track(scene.tracks[index],depth+1,c.source_id,start));
                    if(end<=first+1)return first+1;
                }
            } else if(c.kind!=LayerKind::solid && c.kind!=LayerKind::graphics && c.kind!=LayerKind::adjustment &&
                (c.kind!=LayerKind::media || (!remap && !find_media(scene,c.source_id).is_still_image)))return first+1;
            end=bound(first,end,boundary(c.range.end,offset),true);
            for(const auto* fade:{&c.fade_in,&c.fade_out})if(*fade) {
                if((*fade)->contains(at))return first+1;
                if(at<(*fade)->start)end=bound(first,end,boundary((*fade)->start,offset),true);
            }
            end=effects(c.effects,end);
        }
        for(const auto& d:tr.dissolves)if(d.enabled && at<d.range.end) {
            if(d.range.contains(at))return first+1;
            end=bound(first,end,boundary(d.range.start,offset),true);
        }
        for(auto child:render_stack(scene,tr.id))
            end=bound(first,end,track(scene.tracks[child],depth+1,owner,offset),true);
        return effects(tr.effects,end);
    }
public:
    Analysis(const PreparedProject& p,Index i,Index after)
        :project(p),scene(p.scene),first(i),limit(after),time(frame_time(i,scene.frame_rate)){}
    Prefix inspect(Index& after,const Prefix* previous=nullptr) const {
        const auto order=render_stack(scene,{});
        Prefix result{first,limit,0};
        if(previous && previous->folder.empty()) {
            result.tracks=previous->tracks;
            result.after=previous->after;
            // New layers can join only from this instant, even when the
            // existing background has been constant for much longer.
        }
        for(std::size_t i=result.tracks;i<order.size();++i) {
            const auto stop=track(scene.tracks[order[i]],0,scene.bake_owner,{});
            const auto count=extend(result.tracks,i,stop>first+1);
            if(count==result.tracks)break;
            result.tracks=count;
            result.after=bound(first,result.after,stop,true);
        }
        after=bound(first,limit,result.after,result.tracks==order.size());
        if(result.tracks)return result;
        // A foreground folder has its own transparent accumulator. Its
        // children can be static even when the backdrop or parent moves.
        if(previous)return *previous;
        for(const auto& tr:scene.tracks) {
            if(tr.folder.empty() || !visible_track(scene,tr))continue;
            const auto children=render_stack(scene,tr.folder);
            if(children.empty() || &scene.tracks[children.front()]!=&tr)continue;
            Prefix candidate{first,limit,0,tr.folder};
            for(std::size_t i=0;i<children.size();++i) {
                const auto stop=track(scene.tracks[children[i]],0,scene.bake_owner,{});
                if(stop<=first+1)break;
                candidate.tracks=extend(candidate.tracks,i,true);
                candidate.after=bound(first,candidate.after,stop,true);
            }
            if(candidate.tracks>result.tracks)result=std::move(candidate);
        }
        return result;
    }
};

// The legacy span token certifies one whole interval. Independent RAW nodes
// can cross snapshot boundaries only by matching every dependency byte.
// Validate source identity on the worker; callbacks and timeline reads never
// wait for file I/O. Display aliases additionally pass the Viewer commit gate.
class Context {
    std::weak_ptr<const PreparedProject> owner;
    std::uint64_t revision=0,generation=0;
    int width=0,height=0;
    bool preview=false;
    std::optional<std::vector<rv::resident::Source>> stamps;
    std::shared_ptr<const Prefix> token;
public:
    Plan plan(const std::shared_ptr<const PreparedProject>& project,Index first,
              int w,int h,bool is_preview,std::uint64_t scope,
              const std::optional<std::vector<rv::resident::Source>>* checked=nullptr,bool interactive=false) noexcept {
        Plan fallback{first+1,{}};
        try {
            if(first<0 || first>=1000000000000LL || !project || project->scene.animation)return fallback;
            auto current=checked?*checked:rv::resident::sources(*project);
            fallback.graph=graph(*project,current);
            const bool known=owner.lock()==project && revision==project->revision;
            const bool changed=known && stamps && current!=stamps;
            fallback.reopen=changed;
            // The static span token describes the unedited project. A drag can
            // reuse only independently keyed RAW nodes, never this prefix.
            const bool safe=!interactive && rv::resident::predictable(*project,true);
            if(!safe) {
                token.reset();stamps=std::move(current);owner=project;revision=project->revision;
                return fallback;
            }
            const bool same=known && scope==generation && w==width && h==height && is_preview==preview;
            const bool held=token && contains(token->first,token->after,first,same,true);
            Index after;
            Analysis analysis(*project,first,1000000000001LL);
            auto group=analysis.inspect(after,held?token.get():nullptr);
            if(!token && !group.tracks && after<=first+1) {
                stamps=std::move(current);owner=project;revision=project->revision;
                return fallback;
            }
            if(!current){token.reset();stamps.reset();fallback.reopen=changed;return fallback;}
            if(changed)group=analysis.inspect(after);
            if(!held || changed || token->tracks!=group.tracks || token->folder!=group.folder) {
                token.reset();
                owner=project;revision=project->revision;generation=scope;
                width=w;height=h;preview=is_preview;stamps=std::move(current);
                if(group.tracks)token=std::make_shared<const Prefix>(std::move(group));
            }
            return {after,enabled()?token:nullptr,changed,std::move(fallback.graph)};
        } catch(...) {token.reset();return {first+1,{}};}
    }
    std::shared_ptr<const std::vector<rv::resident::Source>> verified_sources() const {
        if(!stamps || stamps->empty())return {};
        return std::make_shared<const std::vector<rv::resident::Source>>(*stamps);
    }
    bool valid(const PreparedProject& project) const noexcept {
        try {return stamps && stamps==rv::resident::sources(project);}
        catch(...) {return false;}
    }
};
}
