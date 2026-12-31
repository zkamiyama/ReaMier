// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/original_media.hpp"
#include "viewer_idle_resources.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace reamier::thumbnail {
inline constexpr int width=160,height=90,capacity=48;
using Pixels=std::array<std::uint32_t,width*height>; // opaque BGRA in little-endian memory
using Image=std::shared_ptr<const Pixels>;
#ifdef _WIN32
// The caller saves and restores the host DC. The worker has already filtered
// the image, so copy real color samples without GDI's monochrome reduction.
inline bool prepare_blit(HDC dc) {
    return SetStretchBltMode(dc,COLORONCOLOR)!=0;
}
#endif
struct Request {
    std::string key;
    MediaAsset asset;
    Time source;
};

// The prepared scene has no render-time evaluator. Resolve a captured
// Time Remap envelope without mutating or copying the project snapshot.
inline Time sample_time(const Scene& scene,const Clip& clip,ParameterEvaluator remap) {
    if(!remap)return video_source_time(scene,clip,clip.range.start);
    Scene sampling;
    sampling.animation=std::move(remap);
    return video_source_time(sampling,clip,clip.range.start);
}

inline Time source_time(const MediaAsset& asset,const Scene& scene,const Clip& clip,ParameterEvaluator remap) {
    return asset.is_still_image?Time(0):sample_time(scene,clip,std::move(remap));
}

// SWELL has no ExcludeClipRect. Emit only spans outside both cursor bands.
template<class Blit> void uncovered(int first,int after,int edit,int play,int radius,Blit blit) {
    for(int x:{std::min(edit,play),std::max(edit,play)}) {
        if(x<0)continue;
        const int end=std::min(after,x-radius);
        if(first<end)blit(first,end);
        first=std::max(first,x+radius+1);
    }
    if(first<after)blit(first,after);
}

// Reader supplies straight RGBA, including source rotation. Fit to a black
// matte and sample four subpixels without allocating another full-size frame.
inline Image fit(const DecodedFrame& frame,const original::Cancel& cancel) {
    const std::int64_t sw=frame.width,sh=frame.height;
    if(sw<=0 || sh<=0 || std::uint64_t(sw)*sh*4!=frame.rgba.size())return {};
    const auto w=std::clamp<std::int64_t>((height*sw+sh/2)/sh,1,width);
    const auto h=std::clamp<std::int64_t>((width*sh+sw/2)/sw,1,height);
    auto out=std::make_shared<Pixels>();
    out->fill(0xff000000u);
    for(int y=0;y<h;++y) {
        if(cancel())return {};
        for(int x=0;x<w;++x) {
            unsigned r=0,g=0,b=0;
            for(int dy:{1,3})for(int dx:{1,3}) {
                const auto sx=(4*x+dx)*sw/(4*w),sy=(4*y+dy)*sh/(4*h);
                const auto* p=frame.rgba.data()+(sy*sw+sx)*4;
                r+=p[0]*p[3];g+=p[1]*p[3];b+=p[2]*p[3];
            }
            auto average=[](unsigned c){return (c+510)/1020;};
            (*out)[((height-h)/2+y)*width+(width-w)/2+x]=
                0xff000000u | (average(r)<<16) | (average(g)<<8) | average(b);
        }
    }
    return out;
}

class Worker {
    using Frame=std::shared_ptr<const DecodedFrame>;
    using Decode=std::function<Frame(const Request&,const original::Cancel&)>;
    static Frame read(const Request& request,const original::Cancel& cancel) {
        const auto& a=request.asset;
        if(cancel())return {};
        const auto stamp=original::file_identity(a.path);
        if(!stamp || *stamp!=a.original_file_identity || cancel())return {};
        original::Reader reader(a,cancel,false,1);
        auto frame=reader.sample(request.source,cancel);
        if(cancel() || stamp!=original::file_identity(a.path))return {};
        return frame;
    }
    struct Entry {
        Request request;
        Image image;
        bool done=false; // Remember failed reads as well as successful ones.
        bool matches(const Request& other)const {
            const auto& a=request.asset;
            const auto& b=other.asset;
            return request.key==other.key && request.source==other.source && a.path==b.path &&
                a.video_stream_index==b.video_stream_index && a.original_file_identity==b.original_file_identity;
        }
    };
    using Slot=std::shared_ptr<Entry>;
    using Cache=std::array<Slot,capacity>;
    Decode decode_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::thread thread_;
    Cache cache_{};
    int visible_=0;
    Slot active_;
    bool stop_=false;
    std::atomic<std::uint64_t> epoch_{0},generation_{0};
    std::uint64_t admitted_=0;

    Slot pending() const {
        if(admitted_==epoch_.load())
            for(int i=0;i<visible_;++i)if(!cache_[i]->done)return cache_[i];
        return {};
    }
    void run() {
        rv::idle::lower_priority();
        std::unique_lock<std::mutex> lock(mutex_);
        for(;;) {
            wake_.wait(lock,[&]{return stop_ || (active_=pending());});
            if(stop_)return;
            const auto ticket=admitted_;
            lock.unlock();
            Image image;
            try {
                const original::Cancel cancel=[this,ticket]{return ticket!=epoch_.load();};
                if(!cancel()) {
                    auto frame=decode_(active_->request,cancel);
                    if(frame && !cancel())image=fit(*frame,cancel);
                }
            } catch(...) {} // An unsupported or offline original leaves the native item unchanged.
            lock.lock();
            if(ticket==epoch_.load()) {
                active_->image=std::move(image);
                active_->done=true;
                ++generation_;
            }
            active_.reset();
        }
    }
public:
    explicit Worker(Decode decode=read):decode_(std::move(decode)) {}
    ~Worker() {
        pause();
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stop_=true;
        }
        wake_.notify_one();
        if(thread_.joinable())thread_.join();
    }
    // Called by the UI, including the busy path. A quick resume must not
    // resurrect a sample cancelled during playback, an edit or recording.
    void pause() noexcept {++epoch_;}
    std::uint64_t generation()const noexcept {return generation_.load();}

    // Replace the visible set, never append an unbounded queue. A missed
    // try_lock is retried by the next UI tick. No host calls on the worker.
    bool update(const std::vector<Request>& visible) {
        std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
        if(!lock)return false;
        // Repeated UI ticks over a stationary view need neither an allocation
        // nor a worker wakeup. In particular, do not restart an in-flight read.
        if(admitted_==epoch_.load() && visible.size()==std::size_t(visible_) &&
           std::equal(visible.begin(),visible.end(),cache_.begin(),[](const Request& r,const Slot& slot){
               return r.asset.state==MediaState::ready && r.asset.direct_original && slot->matches(r);
           }))return true;
        Cache next{};
        int n=0;
        const auto included=[&](const std::string& key){
            for(int i=0;i<n;++i)if(next[i]->request.key==key)return true;
            return false;
        };
        for(std::size_t i=0;i<visible.size() && i<capacity;++i) {
            const auto& r=visible[i];
            if(r.key.empty() || r.asset.state!=MediaState::ready || !r.asset.direct_original ||
               r.asset.original_file_identity.empty() || included(r.key))continue;
            for(const auto& item:cache_) {
                if(!item)break;
                if(item->matches(r)){next[n]=item;break;}
            }
            if(!next[n])next[n]=std::make_shared<Entry>(Entry{r,{}});
            ++n;
        }
        if(n && !thread_.joinable())thread_=std::thread([this]{run();});
        if(active_ && std::find(next.begin(),next.begin()+n,active_)==next.begin()+n)pause();
        visible_=n;
        for(const auto& item:cache_) {
            if(!item || n==capacity)break;
            if(item->done && !included(item->request.key))next[n++]=item;
        }
        cache_.swap(next);
        admitted_=epoch_.load();
        if(pending())wake_.notify_one();
        return true;
    }
    Image find(const std::string& key) {
        std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
        if(lock)for(int i=0;i<visible_;++i)
            if(cache_[i]->request.key==key)return cache_[i]->image;
        return {};
    }
    // A paused worker can serve already completed images, even after a
    // scroll. A key alone cannot distinguish a trim or a replaced original.
    // A contended lookup leaves the UI's last complete set intact.
    bool cached(const Request& request,Image& image) {
        std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
        if(!lock)return false;
        image.reset();
        if(request.asset.direct_original && request.asset.state==MediaState::ready)
            for(const auto& slot:cache_) {
                if(!slot)break;
                if(slot->matches(request)){image=slot->image;break;}
            }
        return true;
    }
};
} // namespace reamier::thumbnail
