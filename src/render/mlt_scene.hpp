#pragma once
#include "reamier/model.hpp"
extern "C" {
#include <framework/mlt_tractor.h>
#include <framework/mlt_filter.h>
#include <framework/mlt_transition.h>
#include <framework/mlt_frame.h>
#include <framework/mlt_profile.h>
}
#include <algorithm>
#include <list>
#include <unordered_set>
#include <exception>
#include <functional>
#include <memory>
#include <stdexcept>

namespace reamier::detail {
// A and B carry either CPU float buffers or GL texture handles. The MLT
// transition mutates A in place; the graph never owns the backing storage.
template<class Buffer, class Blend>
void transition(Buffer& a, Buffer& b, float amount, Blend blend) {
    struct Context {
        Blend& kernel;
        std::exception_ptr failure;
        static mlt_frame process(mlt_transition service, mlt_frame left, mlt_frame right) noexcept {
            auto& context=*static_cast<Context*>(service->child);
            auto payload=[](mlt_frame f) {
                return static_cast<Buffer*>(mlt_properties_get_data(MLT_FRAME_PROPERTIES(f),"reamier.surface",nullptr));
            };
            try {
                auto* dst=payload(left);
                auto* src=payload(right);
                if (!dst || !src) throw std::runtime_error("Missing MLT transition input");
                const auto progress=mlt_properties_get_double(MLT_TRANSITION_PROPERTIES(service),"progress");
                context.kernel(*dst,*src,static_cast<float>(progress));
            } catch (...) { context.failure=std::current_exception(); }
            return left;
        }
    } context{blend,{}};
    using FramePtr=std::unique_ptr<mlt_frame_s,decltype(&mlt_frame_close)>;
    FramePtr left(mlt_frame_init(nullptr),mlt_frame_close),right(mlt_frame_init(nullptr),mlt_frame_close);
    std::unique_ptr<mlt_transition_s,decltype(&mlt_transition_close)> service(mlt_transition_new(),mlt_transition_close);
    if (!service || !left || !right) throw std::bad_alloc();
    service->process=Context::process;
    service->child=&context;
    mlt_properties_set_double(MLT_TRANSITION_PROPERTIES(service.get()),"progress",amount);
    mlt_properties_set_data(MLT_FRAME_PROPERTIES(left.get()),"reamier.surface",&a,0,nullptr,nullptr);
    mlt_properties_set_data(MLT_FRAME_PROPERTIES(right.get()),"reamier.surface",&b,0,nullptr,nullptr);
    mlt_transition_process(service.get(),left.get(),right.get());
    if (context.failure) std::rethrow_exception(context.failure);
}

// A pull represents one exact project instant. The tractor works at position
// zero so different instances can request independent fractional child times.
// Frame payloads are the caller's float surfaces or GL texture slots. Keeping
// them in their original format avoids an RGBA8 round trip between services.
struct MltTrack {
    mlt_producer_s producer_storage{};
    const VideoTrack* track=nullptr;
    std::vector<Layer> layers;
    std::function<void()> begin;
    std::function<void(const Layer&)> draw;
    std::function<void()> finish;
    std::exception_ptr* failure;
    std::size_t ordinal=0,cursor=0;
    bool started=false, complete=false;

    static int produce(mlt_producer producer, mlt_frame_ptr out, int) noexcept {
        auto& node=*static_cast<MltTrack*>(producer->child);
        *out=mlt_frame_init(MLT_PRODUCER_SERVICE(producer));
        if (!*out) return 1;
        if (!*node.failure) try {
            if (node.started) throw std::runtime_error("Repeated MLT track request");
            node.started=true;
            mlt_properties_set_data(MLT_FRAME_PROPERTIES(*out),"reamier.track",&node,0,nullptr,nullptr);
            node.begin();
        } catch (...) { *node.failure=std::current_exception(); }
        return 0;
    }
    static mlt_frame process(mlt_filter filter, mlt_frame frame) noexcept {
        auto& node=*static_cast<MltTrack*>(filter->child);
        if (!*node.failure) try {
            if (mlt_properties_get_data(MLT_FRAME_PROPERTIES(frame),"reamier.track",nullptr)!=&node || node.complete)
                throw std::runtime_error("Invalid MLT frame routing");
            while (node.cursor<node.layers.size()) node.draw(node.layers[node.cursor++]);
            node.finish(); node.complete=true;
        } catch (...) { *node.failure=std::current_exception(); }
        return frame;
    }
};

struct Graph {
    bool busy=false;
    std::exception_ptr failure;
    std::vector<std::unique_ptr<MltTrack>> nodes;
    std::unique_ptr<mlt_profile_s,decltype(&mlt_profile_close)> profile{mlt_profile_init(nullptr),mlt_profile_close};
    std::unique_ptr<mlt_tractor_s,decltype(&mlt_tractor_close)> tractor{mlt_tractor_new(),mlt_tractor_close};
    bool matches(const Scene& scene,std::size_t count) const {
        return !busy && reuse_graph(nodes.size(),count,profile->width==scene.width &&
            profile->height==scene.height && profile->frame_rate_num==scene.frame_rate.numerator() &&
            profile->frame_rate_den==scene.frame_rate.denominator());
    }
    Graph(const Scene& scene,std::size_t count) {
        if (!profile || !tractor) throw std::runtime_error("Cannot create MLT composition");
        profile->width=scene.width;
        profile->height=scene.height;
        profile->frame_rate_num=static_cast<int>(scene.frame_rate.numerator());
        profile->frame_rate_den=static_cast<int>(scene.frame_rate.denominator());
        mlt_service_set_profile(mlt_tractor_service(tractor.get()),profile.get());
        while (nodes.size()<count) {
            nodes.emplace_back(std::make_unique<MltTrack>());
            auto& node=*nodes.back();
            node.failure=&failure;
            std::unique_ptr<mlt_producer_s,decltype(&mlt_producer_close)> source(&node.producer_storage,mlt_producer_close);
            if (mlt_producer_init(source.get(),&node)) { source.release(); throw std::runtime_error("Cannot create MLT track"); }
            mlt_service_set_profile(MLT_PRODUCER_SERVICE(source.get()),profile.get());
            source->child=&node;
            source->get_frame=MltTrack::produce;
            mlt_producer_set_in_and_out(source.get(),0,0);
            {
                std::unique_ptr<mlt_filter_s,decltype(&mlt_filter_close)> fx(mlt_filter_new(),mlt_filter_close);
                if (!fx) throw std::runtime_error("Cannot create MLT layer filter");
                fx->child=&node;
                fx->process=MltTrack::process;
                if (mlt_producer_attach(source.get(),fx.get()))
                    throw std::runtime_error("Cannot attach MLT layer filter");
            }
            if (mlt_tractor_set_track(tractor.get(),source.get(),static_cast<int>(nodes.size()-1)))
                throw std::runtime_error("Cannot connect MLT track");
        }
    }
};
struct GraphPool {
    std::list<Graph> entries;
    std::size_t builds=0;
    std::unordered_set<std::string> parents;
    std::map<std::string,std::vector<std::size_t>> orders;
    void begin_frame(const Scene& scene) {
        parents.clear();
        orders.clear();
        for (const auto& t:scene.tracks) if (!t.folder.empty()) parents.insert(t.folder);
    }
    Graph& acquire(const Scene& scene,std::size_t count) {
        auto it=std::find_if(entries.begin(),entries.end(),[&](auto& g){return g.matches(scene,count);});
        if (it==entries.end()) {
            entries.emplace_front(scene,count);
            ++builds;
        } else entries.splice(entries.begin(),entries,it);
        return entries.front();
    }
};
struct Binding {
    GraphPool& pool;
    Graph& graph;
    ~Binding() {
        for (auto& n:graph.nodes) {
            n->begin={}; n->draw={}; n->finish={};
            n->layers.clear();
            n->track=nullptr;
        }
        graph.failure=nullptr;
        graph.busy=false;
        if (pool.entries.size()>16) {
            auto it=pool.entries.end();
            do {
                --it;
                if (!it->busy) { pool.entries.erase(it); break; }
            } while (it!=pool.entries.begin());
        }
    }
};
template<class Setup>
void pull_scene(GraphPool& pool,const Scene& scene, Time time, const std::string& owner,
                const std::string& folder, Setup setup,std::size_t skip=0) {
    auto entry=pool.orders.try_emplace(folder);
    if (entry.second) entry.first->second=render_stack(scene,folder);
    const auto& order=entry.first->second;
    // Restored tracks are already in the working-space accumulator. Omit
    // their producers entirely, including source and effect prefetch.
    if (skip>order.size()) throw std::logic_error("Static prefix exceeds render stack");
    if (skip==order.size()) return;
    auto& graph=pool.acquire(scene,order.size()-skip);
    Binding binding{pool,graph};
    graph.busy=true;
    auto& tractor=graph.tractor;
    auto& failure=graph.failure;
    auto& nodes=graph.nodes;

    for (std::size_t i=0;i<nodes.size();++i) {
        auto& node=*nodes[i];
        node.ordinal=i+skip;
        node.cursor=0;
        node.started=node.complete=false;
        node.track=&scene.tracks[order[node.ordinal]];
        node.layers=layers_at(*node.track,time,&owner);
        setup(node,pool.parents.count(node.track->id)!=0);
    }
    mlt_producer_seek(mlt_tractor_producer(tractor.get()),0);
    mlt_frame frame=nullptr;
    const int error=mlt_service_get_frame(mlt_tractor_service(tractor.get()),&frame,0);
    if (frame) mlt_frame_close(frame);
    if (failure) std::rethrow_exception(failure);
    if (error || !frame || std::any_of(nodes.begin(),nodes.end(),[](const auto& n){return !n->complete;}))
        throw std::runtime_error("Incomplete MLT composition");
}
}
