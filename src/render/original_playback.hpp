// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/original_media.hpp"
#include "playback_policy.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <mutex>
#include <thread>

namespace reamier::original {
// Native playback only. The renderer plans a short window of exact source
// times. One producer owns speculation and reuses the normal libav Pool.
// Neither the REAPER timer nor the audio callback waits on this queue.
class Playback {
    using Image=std::shared_ptr<const DecodedFrame>;
    using Decode=std::function<Image(const MediaAsset&,Time,Cancel)>;
    using Clock=std::shared_ptr<const std::atomic<std::uint64_t>>;
    enum class State { queued, reading, ready, failed };
    struct Slot {
        MediaAsset asset;
        Time source;
        Clock clock;
        std::uint64_t epoch=0;
        std::weak_ptr<const void> snapshot;
        std::atomic<bool> retired{false},interrupt{false};
        preview_ram::Lease local,shared;
        State state=State::queued;
        Image image;
        bool cancelled() const {
            return interrupt.load(std::memory_order_acquire) || clock->load(std::memory_order_acquire)!=epoch ||
                   snapshot.expired();
        }
        bool live() const {return !retired.load(std::memory_order_acquire) && !cancelled();}
        bool matches(const Scene& scene,const MediaAsset& a) const {
            return epoch==scene.playback_epoch && clock==scene.playback_clock &&
                snapshot.lock()==scene.snapshot && asset.id==a.id && asset.path==a.path &&
                asset.video_stream_index==a.video_stream_index && asset.original_file_identity==a.original_file_identity;
        }
    };
    using Job=std::shared_ptr<Slot>;
    Decode decode;
    std::shared_ptr<preview_ram::Quota> shared,local;
    static constexpr auto tier=preview_ram::Tier::history;
    std::mutex mutex;
    std::condition_variable changed;
    std::vector<Job> jobs;
    std::thread worker;
    bool stopping=false;
    std::uint64_t hits=0,waits=0,produced=0;
    bool pressure() const {
        return shared && shared->used(tier)>shared->limit(tier);
    }
    void drop() {
        for(auto& job:jobs) job->interrupt=true;
        jobs.clear();
        changed.notify_all();
    }
    void run() {
        std::unique_lock<std::mutex> lock(mutex);
        while(!stopping) {
            if(jobs.empty()) {
                changed.wait(lock);
                continue;
            }
            if(pressure() || !jobs.front()->live()) {drop();continue;}
            auto next=std::find_if(jobs.begin(),jobs.end(),[](const Job& j){return j->state==State::queued;});
            if(next==jobs.end()) {
                // A stopped/hidden Viewer may never submit another draw.
                changed.wait_for(lock,std::chrono::milliseconds(50));
                continue;
            }
            auto job=*next;
            job->state=State::reading;
            lock.unlock();
            Image image;
            try {
                image=decode(job->asset,job->source,[weak=std::weak_ptr<Slot>(job)] {
                    auto j=weak.lock();
                    return !j || j->cancelled();
                });
            } catch(...) {
                // A speculative failure cannot become a successful frame.
                // The regular foreground path owns diagnostics and retry.
            }
            lock.lock();
            if(image && job->live() && !pressure() && image->width==job->asset.width &&
               image->height==job->asset.height && image->rgba.size()==std::size_t(image->width)*image->height*4 &&
               image->rgba.capacity()<=job->local.bytes()) {
                job->image=std::move(image);
                job->state=State::ready;
                ++produced;
            } else job->state=State::failed;
            changed.notify_all();
        }
    }
    void update(const Scene& scene,const MediaAsset& asset,const std::vector<Time>& times,std::uint64_t cost) {
        std::unique_lock<std::mutex> lock(mutex);
        if(pressure()) {drop();return;}
        // Keep only exact overlaps. Old in-flight jobs remain charged until
        // the decoder lets go, and displayed frames until the last reader.
        jobs.erase(std::remove_if(jobs.begin(),jobs.end(),[&](const Job& job) {
            const bool same=job->matches(scene,asset) && job->live();
            if(same && std::find(times.begin(),times.end(),job->source)!=times.end()) return false;
            // A skipped tick on the same continuous stream still needs
            // decoder preroll. Discard the pixels without flushing the GOP.
            if(!same || job->source>=times.front() || times.front()-job->source>Time(1,4))
                job->interrupt=true;
            job->retired=true;
            return true;
        }),jobs.end());
        if(times.size()==1 && jobs.empty())return;
        for(Time source:times) {
            if(std::any_of(jobs.begin(),jobs.end(),[&](const Job& j){return j->source==source;}))continue;
            auto slot=std::make_shared<Slot>();
            slot->local=preview_ram::Lease::take(local,tier,cost);
            if(!slot->local) break;
            if(shared) {
                slot->shared=preview_ram::Lease::take(shared,tier,cost);
                if(!slot->shared) break;
            }
            slot->asset=asset;slot->source=source;
            slot->snapshot=scene.snapshot;slot->epoch=scene.playback_epoch;slot->clock=scene.playback_clock;
            jobs.push_back(std::move(slot));
        }
        std::sort(jobs.begin(),jobs.end(),[](const Job& a,const Job& b){return a->source<b->source;});
        if(!jobs.empty() && jobs.front()->source!=times.front()) drop();
        if(!jobs.empty() && !worker.joinable())worker=std::thread([this]{run();});
        changed.notify_all();
    }
public:
    struct Stats {
        std::uint64_t hits,waits,produced,bytes;
        unsigned ready;
    };
    Playback(Decode reader,std::shared_ptr<preview_ram::Quota> quota,std::uint64_t budget):
        decode(std::move(reader)),shared(std::move(quota)),local(std::make_shared<preview_ram::Quota>()) {
        local->configure(std::min(budget,ahead_max_bytes),false);
    }
    ~Playback() {
        {std::lock_guard<std::mutex> lock(mutex);stopping=true;drop();}
        if(worker.joinable())worker.join();
    }
    void clear() {
        std::lock_guard<std::mutex> lock(mutex);
        drop();
    }
    Stats stats() {
        std::lock_guard<std::mutex> lock(mutex);
        unsigned ready=0;
        for(auto& j:jobs) if(j->state==State::ready && j->live()) ++ready;
        return {hits,waits,produced,local->used(tier),ready};
    }
    void plan(const Scene& scene,Time now) noexcept {
        try {
            if(!scene.playback_epoch || !scene.playback_clock || !scene.snapshot || scene.speculative ||
               scene.playback_clock->load()!=scene.playback_epoch || scene.frame_rate<=0 ||
               !scene.viewed_source.empty() || !local->limit(tier)) return clear();
            const auto cap=std::min(scene.available_bytes,local->limit(tier));
            const bool solo=std::any_of(scene.tracks.begin(),scene.tracks.end(),[](auto& t){return t.enabled && t.solo;});
            for(const auto& track:scene.tracks) if(track.enabled && (!solo || track.solo)) {
                for(const auto& clip:track.clips) {
                    if(!clip.enabled || !clip.owner.empty() || clip.kind!=LayerKind::media || !clip.range.contains(now))continue;
                    auto it=std::find_if(scene.media.begin(),scene.media.end(),[&](auto& a){return a.id==clip.source_id;});
                    if(it==scene.media.end() || !it->direct_original || it->is_still_image ||
                       it->state!=MediaState::ready || it->original_file_identity.empty() ||
                       it->width<=0 || it->height<=0 || it->width>RendererLimits::max_source_dimension ||
                       it->height>RendererLimits::max_source_dimension)continue;
                    const auto cost=std::uint64_t(it->width)*it->height*4+64;
                    std::vector<Time> times;
                    for(unsigned i=0;ahead_reserve(i,i*cost,cost,cap);++i) {
                        auto t=frame_time(i,scene.frame_rate,now);
                        if(!clip.range.contains(t))break;
                        auto source=video_source_time(scene,clip,t);
                        if(i && (source<=times.back() || source-times.back()>Time(1,4)))break;
                        times.push_back(source);
                    }
                    if(times.empty())return clear();
                    return update(scene,*it,times,cost);
                }
            }
        } catch(...) {} // Keep direct demand available on allocation or mapping failure.
        clear();
    }
    Image take(const Scene& scene,const MediaAsset& asset,Time source) {
        if(!scene.playback_epoch)return {};
        std::unique_lock<std::mutex> lock(mutex);
        if(jobs.empty() || pressure())return {};
        auto job=jobs.front();
        if(!job->matches(scene,asset) || job->source!=source || !job->live())return {};
        // Join only the exact current-frame request, never wait to fill the
        // window. Wake promptly if a newer Viewer epoch wins.
        if(job->state==State::ready) ++hits;
        else if(job->state!=State::failed) ++waits;
        while(job->state==State::queued || job->state==State::reading) {
            if(!job->live() || stopping || pressure())return {};
            changed.wait_for(lock,std::chrono::milliseconds(2));
            if(scene.cancelled) {
                lock.unlock();
                if(scene.cancelled())throw RenderError(RenderErrorCode::cancelled,"Viewer source superseded");
                lock.lock();
            }
        }
        if(!ahead_deliver(job->live(),job->source==source,job->state==State::ready,stopping || pressure()))return {};
        lock.unlock();
        const auto identity=file_identity(asset.path);
        if(!identity || *identity!=asset.original_file_identity || !job->live())return {};
        return Image(job,job->image.get());
    }
};
}
