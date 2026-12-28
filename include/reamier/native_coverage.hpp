// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/model.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <mutex>
#include <optional>
namespace reamier::native_coverage {
constexpr unsigned gpu_capacity=4,ram_capacity=8;
constexpr int max_width=8192;
constexpr bool source_matches(bool known,bool equal) noexcept {return known && equal;}
constexpr bool covered(bool scope,bool retained,bool complete,bool certified) noexcept {
    return scope && retained && complete && certified;
}
enum class State {waiting,unavailable,ready};

template<unsigned N> struct Frames {
    std::array<Time,N> time{};
    unsigned count=0;
    bool contains(Time t) const {return std::find(time.begin(),time.begin()+count,t)!=time.begin()+count;}
    void push(Time t){
        if(count==N || contains(t))return;
        const auto pos=std::lower_bound(time.begin(),time.begin()+count,t);
        std::move_backward(pos,time.begin()+count,time.begin()+count+1);
        *pos=t;++count;
    }
    void keep(const Frames& live){
        const auto end=std::remove_if(time.begin(),time.begin()+count,[&](Time t){return !live.contains(t);});
        count=static_cast<unsigned>(end-time.begin());
    }
    bool operator==(const Frames& other) const {
        return count==other.count && std::equal(time.begin(),time.begin()+count,other.time.begin());
    }
};
struct Inventory {
    std::uint64_t epoch=0,serial=0;
    State state=State::waiting;
    bool ramEnabled=false,ramPending=false;
    Frames<gpu_capacity> gpu;
    Frames<ram_capacity> ram;
    bool equals(const Inventory& other) const {
        return epoch==other.epoch && state==other.state && ramEnabled==other.ramEnabled &&
            ramPending==other.ramPending && gpu==other.gpu && ram==other.ram;
    }
};
// GPU/Viewer workers publish this small metadata only. UI uses try_read;
// no engine/renderer lock, device query, fence, disk or IPC is involved.
class Mailbox {
    mutable std::mutex mutex_;
    Inventory candidate_,visible_;
    std::uint64_t serial_=0;
    void replace(Inventory next) {
        if(next.equals(visible_))return;
        next.serial=++serial_;
        visible_=next;
    }
public:
    void stage(Inventory committed) {
        std::lock_guard<std::mutex> lock(mutex_);
        if(!committed.epoch || committed.epoch<candidate_.epoch)return;
        // Withdraws are immediate; new ranges are provisional until the
        // Viewer worker has checked the matching live source and ticket.
        Inventory next=visible_;
        if(next.epoch!=committed.epoch)next={committed.epoch};
        candidate_=committed;
        next.ramEnabled=committed.ramEnabled;
        next.ramPending=committed.ramPending;
        next.gpu.keep(committed.gpu);
        next.ram.keep(committed.ram);
        replace(next);
    }
    void approve(std::uint64_t epoch) {
        std::lock_guard<std::mutex> lock(mutex_);
        if(epoch && candidate_.epoch==epoch)replace(candidate_);
    }
    void clear(std::uint64_t epoch,State state) {
        std::lock_guard<std::mutex> lock(mutex_);
        if(!epoch || epoch<candidate_.epoch)return;
        candidate_={epoch,0,state};
        replace(candidate_);
    }
    std::optional<Inventory> read(std::uint64_t epoch) const {
        std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
        if(!lock || !epoch || visible_.epoch!=epoch)return {};
        return visible_;
    }
};
struct Span {int a,b;};
inline std::optional<Span> project(Time at,Time fps,double left,double right,int width) {
    if(width<1 || width>max_width || !std::isfinite(left) || !std::isfinite(right-left) ||
       !(left<right) || fps<=Time(0))return {};
    try {
        const auto n=at*fps;
        if(n.denominator()!=1)return {};
        const auto a=std::max(left,at.to_double()),b=std::min(right,((n+Time(1))/fps).to_double());
        if(!(a<b))return {};
        const auto x=std::clamp(int(std::floor(((a-left)/(right-left))*width)),0,width);
        const auto y=std::clamp(int(std::ceil(((b-left)/(right-left))*width)),0,width);
        if(x<y)return Span{x,y};
    } catch(const std::exception&) {}
    return {};
}
}
