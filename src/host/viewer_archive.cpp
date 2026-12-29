// SPDX-License-Identifier: GPL-3.0-or-later
#include "viewer_archive.hpp"
#include "preview_archive.hpp"
#include <thread>
#include <mutex>
#include <condition_variable>
#include <cstring>

namespace rv::ram {
struct Archive::Impl {
    struct Policy {
        Bytes epoch=0,ram=0,disk=0,serial=0;
        bool compress=false;
        Budget quota;
    };
    Policy desired;
    Bytes active=0; // guarded by storage, published only after reset
    std::mutex gate,storage;
    std::condition_variable signal;
    bool changed=false,stopping=false;
    Saved pending;
    Index index=0;
    reamier::host::PreviewArchive archive;
    std::thread thread;
    Impl():thread([this]{run();}){}
    ~Impl(){
        {std::lock_guard<std::mutex> lock(gate);stopping=true;}
        signal.notify_one();
        thread.join();
    }
    void run() {
        for(;;) {
            std::unique_lock<std::mutex> lock(gate);
            signal.wait(lock,[this]{return changed || pending || stopping;});
            if(stopping)return;
            auto policy=desired;
            const bool reset=std::exchange(changed,false);
            auto old=std::move(pending);
            auto at=index;
            lock.unlock();
            std::lock_guard<std::mutex> guard(storage);
            try {
                if(reset) {
                    archive.reset(policy.epoch,policy.ram,policy.disk,policy.compress,policy.quota);
                    active=policy.serial;
                }
                if(old && old->epoch==policy.epoch && active==policy.serial)
                    archive.store(double(at),old->gpu,old->canvas.empty()?nullptr:&old->canvas);
            } catch(...) {} // Optional retirement cannot fail the displayed frame.
        }
    }
};
Archive::Archive()=default;
Archive::Archive(Archive&&) noexcept=default;
Archive::~Archive()=default;
void Archive::configure(Bytes epoch,Budget budget,Bytes disk,bool compress) noexcept {
    const auto room=budget?budget->limit(tier):0;
    if(!room || (!disk && !compress))epoch=0;
    if(!worker && !epoch)return;
    try {
        if(!worker)worker=std::make_unique<Impl>();
        auto& w=*worker;
        std::lock_guard<std::mutex> lock(w.gate);
        if(w.desired.epoch==epoch && w.desired.quota==budget && w.desired.ram==room/3 &&
           w.desired.disk==disk && w.desired.compress==compress)return;
        w.desired={epoch,room/3,disk,w.desired.serial+1,compress,budget};
        w.pending.reset();w.changed=true;w.signal.notify_one();
    } catch(...) {}
}
bool Archive::enabled() const noexcept {
    return worker && worker->desired.epoch && worker->desired.quota->limit(tier);
}
bool Archive::offer(Index i,Saved saved) noexcept {
    if(!enabled() || !saved || !saved->valid())return false;
    auto& w=*worker;
    std::unique_lock<std::mutex> lock(w.gate,std::try_to_lock);
    if(!lock || w.pending || saved->epoch!=w.desired.epoch)return false;
    w.index=i;w.pending=std::move(saved);w.signal.notify_one();
    return true;
}
std::shared_ptr<const reamier::Frame> Archive::find(Index i,bool disk) noexcept {
    return load(i,disk,false);
}
bool Archive::restore_canvas(Index i,bool disk,Entry& target) noexcept {
    if(!enabled() || target.epoch!=worker->desired.epoch || !target.charge ||
       target.gpu.rgba.capacity() || target.canvas.capacity())return false;
    const auto frame=load(i,disk,true);
    if(!frame || frame->width!=target.gpu.width || frame->height!=target.gpu.height ||
       frame->rgba.size()!=target.charge.bytes())return false;
    try {
        target.canvas.resize(frame->rgba.size()/sizeof(unsigned));
        std::memcpy(target.canvas.data(),frame->rgba.data(),frame->rgba.size());
        return target.valid();
    }catch(...) {return false;}
}
std::shared_ptr<const reamier::Frame> Archive::load(Index i,bool disk,bool canvas) noexcept {
    if(!enabled())return {};
    try {
        std::unique_lock<std::mutex> guard(worker->storage,std::try_to_lock);
        if(guard && worker->active==worker->desired.serial)
            return worker->archive.load(worker->desired.epoch,double(i),nullptr,disk,canvas);
    }catch(...) {}
    return {};
}
}
