// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "kernel_plan.hpp"
namespace reamier::detail {
// Pointers borrow one immutable scene for the duration of a synchronous pull.
struct TimeInput {
    const VideoTrack* track=nullptr;
    const Clip* clip=nullptr;
    std::string owner;
    std::size_t cut=0,consumer=0;
    bool adjustment() const {return clip && clip->kind==LayerKind::adjustment;}
    bool take() const {return clip && !adjustment();}
    bool includes(const Scene& s,const VideoTrack* candidate) const {
        return replay_layer(track-s.tracks.data(),candidate-s.tracks.data(),adjustment());
    }
    Time sample(const Scene& s,Time now,PointId id,int offset) const {
        Time start=clip?clip->range.start:Time{};
        auto n=((now-start)*s.frame_rate).floor();
        Time t=id==PointId::frame_hold ? frame_time(offset,s.frame_rate,start) :
            now+frame_time(offset<0?earlier_frame(n,-offset)-n:offset,s.frame_rate);
        return clip && !clip->range.contains(t)?now:t;
    }
    void truncate(std::vector<Effect>& fx) const {
        if(cut>fx.size()) throw RenderError(RenderErrorCode::invalid_scene,"Temporal prefix changed");
        fx.resize(cut);
    }
};
inline TimeInput time_input(const Scene& scene,const Effect& fx,const Clip* clip,
                            const VideoTrack* track,const std::string& owner) {
    if(!track && clip) for(const auto& t:scene.tracks)
        for(const auto& c:t.clips) if(&c==clip) track=&t;
    if(!track) throw RenderError(RenderErrorCode::invalid_scene,"Unknown temporal owner");
    const auto& stages=clip?clip->effects:track->effects;
    const auto selection=fx.properties.find("upstream");
    std::optional<std::size_t> source;
    std::size_t n=0;
    for(const auto& stage:stages) {
        if(stage.service=="reamier.time_remap") continue;
        if(stage.id==fx.id && stage.service==fx.service) {
            if(selection==fx.properties.end()) return {track,clip,owner,n,n};
            if(selection->second.rfind("@node:",0)==0) {
                auto wanted=selection->second.substr(6);
                std::optional<TimeInput> selected;
                const auto consumer=std::size_t(track-scene.tracks.data());
                for(std::size_t i=0;i<scene.tracks.size();++i) {
                    const auto& other=scene.tracks[i];
                    if(!other.enabled || !sibling_stage(other.folder==track->folder,consumer,i)) continue;
                    auto find=[&](const std::vector<Effect>& effects,const Clip* sourceClip) {
                        std::size_t cut=0;
                        for(const auto& e:effects) {
                            if(e.service=="reamier.time_remap") continue;
                            ++cut;
                            if(e.id!=wanted) continue;
                            if(selected) throw RenderError(RenderErrorCode::invalid_scene,"Ambiguous temporal source "+wanted);
                            selected=TimeInput{&other,sourceClip,owner,cut,n};
                        }
                    };
                    find(other.effects,nullptr);
                    for(const auto& c:other.clips)
                        if(c.enabled && c.owner==owner) find(c.effects,&c);
                }
                if(!selected) throw RenderError(RenderErrorCode::invalid_scene,"Missing or non-upstream temporal source "+wanted);
                return *selected;
            }
            if(selection->second=="@input") return {track,clip,owner,0,n};
            if(source) if(auto cut=upstream_cut(n,*source)) return {track,clip,owner,*cut,n};
            throw RenderError(RenderErrorCode::invalid_scene,"Temporal input must precede its consumer");
        }
        if(selection!=fx.properties.end() && stage.id==selection->second) {
            if(source) throw RenderError(RenderErrorCode::invalid_scene,"Ambiguous temporal input");
            source=n;
        }
        ++n;
    }
    throw RenderError(RenderErrorCode::invalid_scene,"Missing temporal stage");
}
// Binding 2 is an image on operation 7. Put the four scalar controls into
// push constants, preserving the same three-input ABI on CPU and Vulkan.
template<class Fetch,class Emit>
void run_time(const Scene& scene,Time now,const TimeInput& node,const Effect& fx,
              Fetch fetch,Emit emit) {
    const auto& spec=*point_effect(fx.service);
    const auto id=spec.id;
    auto controls=fx;
    controls.properties.erase("upstream");
    auto args=standalone_point(controls,spec);
    if(!args.scalar(1)) return;
    auto k=canvas(scene.width,scene.height);
    k.operation=7;
    k.bounds[3]=int(id);
    for(int i=0;i<4;++i) k.color[i]=args.scalar(i);
    int step=int(k.color[0]);
    auto get=[&](int offset,int slot){fetch(node.sample(scene,now,id,offset),slot);};
    int count=1;
    if(id==PointId::echo) count=int(k.color[3]);
    if(id==PointId::motion_trail || id==PointId::accumulation ||
       id==PointId::time_displacement || id==PointId::rolling_shutter) count=int(k.color[2]);
    const bool custom=(id==PointId::echo || id==PointId::accumulation || id==PointId::motion_trail)
                      && int(args.values.size())>spec.count;
    if(custom) count=int(args.values.size())-spec.count;
    bool motion=id==PointId::adaptive_motion_blur || id==PointId::flow_interpolation ||
                id==PointId::stabilization || id==PointId::motion_smear || id==PointId::optical_distortion;
    float weight=1,total=1;
    for(int j=1;j<=count;++j) {
        get(id==PointId::frame_hold?int(k.color[2]):id==PointId::flow_interpolation?step:-j*step,0);
        if(id==PointId::temporal_median || id==PointId::temporal_denoise) get(step,1);
        if(motion) {
            k.bounds[2]=1; emit(k,false);
            if(id==PointId::stabilization) {
                const int blocks=((scene.width+7)/8)*((scene.height+7)/8);
                k.bounds[2]=stabilization_pass(args.scalar(4)!=0,blocks);
                emit(k,false);
            }
            k.bounds[2]=0;
        }
        k.bounds[0]=j; k.bounds[1]=count;
        if(custom) weight=args.scalar(spec.count+j-1);
        else if(id==PointId::echo) weight*=k.color[2];
        total+=weight;
        k.amount=id==PointId::motion_trail ? (custom ? weight : 1.f-float(j)/float(count+1)) : weight/total;
        emit(k,j==count);
    }
}
}
