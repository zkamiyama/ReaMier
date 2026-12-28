// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/preview_ram_quota.hpp"
#include <array>
#include <map>
#include <mutex>
#include <tuple>

namespace reamier::gpu_memory {
enum class Area { dedicated, system, software };
enum class Kind { working, optional };
struct Identity {
    std::array<std::uint8_t,16> device{},driver{};
    std::array<std::uint8_t,8> luid{};
    std::uint32_t node=0,vendor=0,product=0;
    Area area=Area::system;
    bool valid() const {
        const auto nonzero=[](const auto& a){return std::any_of(a.begin(),a.end(),[](auto c){return c!=0;});};
        return nonzero(device) && nonzero(driver);
    }
    auto tie() const {return std::tie(device,driver,luid,node,vendor,product,area);}
    bool operator<(const Identity& rhs) const {return tie()<rhs.tie();}
};
inline constexpr unsigned max_heaps=16;
struct Layout {
    std::array<std::uint64_t,max_heaps> sizes{};
    std::array<std::uint32_t,max_heaps> flags{};
    unsigned count=0;
    bool valid() const {
        return count && count<=max_heaps &&
            std::all_of(sizes.begin(),sizes.begin()+count,[](auto s){return s!=0;});
    }
    bool operator==(const Layout& x) const {return count==x.count && sizes==x.sizes && flags==x.flags;}
};
// A ceiling for tracked app allocations, not an estimate of process VRAM.
// Keep the existing per-context limit independent; reserve at most one
// additional context's configured working range. The optional tier cannot
// consume more than 1/8 of the resulting tracked heap ceiling.
constexpr std::uint64_t cap(std::uint64_t heap,std::uint64_t requested,Area area) noexcept {
    const auto twice=requested>UINT64_MAX/2?UINT64_MAX:2*requested;
    if(area==Area::dedicated)return std::min(twice,heap-heap/4);
    const auto room=std::min(heap/4, std::uint64_t(area==Area::software?1:2)*preview_ram::GiB);
    return std::min(twice,room);
}
// heapUsage already includes tracked memory to an implementation-dependent
// extent. Never add local reservations back to the reported free memory.
constexpr std::uint64_t optional_cap(std::uint64_t hard,std::uint64_t budget,std::uint64_t used,
                                     Area area) noexcept {
    if(!budget)return area==Area::software?hard/8:0;
    const auto guard=std::min(budget/4,256*preview_ram::MiB);
    return used>budget-guard?0:std::min(hard/8,budget-guard-used);
}
struct Meter {
    std::atomic<std::uint64_t> working{},optional{},identities{};
};

class Heap {
    friend class Lease;
    std::shared_ptr<Meter> meter_;
    std::atomic<std::uint64_t> bytes_{},optional_{};
    static bool charge(std::atomic<std::uint64_t>& counter,std::uint64_t bytes,std::uint64_t limit) noexcept {
        auto before=counter.load(std::memory_order_relaxed);
        for(unsigned attempt=0;attempt<8 && preview_ram::admit(before,bytes,limit);++attempt)
            if(counter.compare_exchange_weak(before,before+bytes,std::memory_order_acq_rel))return true;
        return false;
    }
    bool take(std::uint64_t bytes,Kind kind,std::uint64_t hard,std::uint64_t optional_cap) noexcept {
        if(kind==Kind::optional && !charge(optional_,bytes,optional_cap))return false;
        if(!charge(bytes_,bytes,hard)) {
            if(kind==Kind::optional)optional_.fetch_sub(bytes,std::memory_order_release);
            return false;
        }
        (kind==Kind::optional?meter_->optional:meter_->working).fetch_add(bytes,std::memory_order_release);
        return true;
    }
    void release(std::uint64_t bytes,Kind kind) noexcept {
        // A concurrent optional claim cannot see the same hard bytes twice.
        bytes_.fetch_sub(bytes,std::memory_order_release);
        if(kind==Kind::optional)optional_.fetch_sub(bytes,std::memory_order_release);
        (kind==Kind::optional?meter_->optional:meter_->working).fetch_sub(bytes,std::memory_order_release);
    }
public:
    explicit Heap(std::shared_ptr<Meter> meter):meter_(std::move(meter)){}
    std::uint64_t used() const noexcept {return bytes_.load(std::memory_order_acquire);}
};
class Lease {
    std::shared_ptr<Heap> heap_;
    std::uint64_t bytes_=0;
    Kind kind_{};
public:
    Lease()=default;
    Lease(const Lease&)=delete;
    Lease& operator=(const Lease&)=delete;
    Lease(Lease&& rhs) noexcept {*this=std::move(rhs);}
    Lease& operator=(Lease&& rhs) noexcept {
        if(this!=&rhs){reset();heap_=std::move(rhs.heap_);bytes_=std::exchange(rhs.bytes_,0);kind_=rhs.kind_;}
        return *this;
    }
    ~Lease(){reset();}
    explicit operator bool() const noexcept {return bool(heap_);}
    static Lease take(const std::shared_ptr<Heap>& heap,std::uint64_t bytes,Kind kind,
                      std::uint64_t hard,std::uint64_t opt) noexcept {
        Lease token;
        if(heap && heap->take(bytes,kind,hard,opt)){
            token.heap_=heap;token.bytes_=bytes;token.kind_=kind;
        }
        return token;
    }
    void reset() noexcept {
        if(heap_)heap_->release(bytes_,kind_);
        heap_.reset();bytes_=0;
    }
};
class Pool {
    struct Adapter {
        Layout layout;
        std::array<std::shared_ptr<Heap>,max_heaps> heaps;
    };
    std::shared_ptr<Meter> meter_=std::make_shared<Meter>();
    std::atomic<std::uint64_t> configured_{preview_ram::GiB};
    std::mutex registry_;
    std::map<Identity,Adapter> adapters_;  // no lock after binding the context
public:
    void configure(std::uint64_t requested) noexcept {configured_.store(requested,std::memory_order_release);}
    std::uint64_t configured() const noexcept {return configured_.load(std::memory_order_acquire);}
    auto bind(const Identity& id,const Layout& layout) -> std::array<std::shared_ptr<Heap>,max_heaps> {
        if(!id.valid() || !layout.valid())return {};
        std::lock_guard<std::mutex> hold(registry_);
        auto found=adapters_.find(id);
        if(found!=adapters_.end())return layout==found->second.layout?found->second.heaps:decltype(Adapter::heaps){};
        if(adapters_.size()>=16)return {};  // never a growing registry on repeated reconnects
        Adapter adapter{};adapter.layout=layout;
        for(unsigned i=0;i<layout.count;++i)adapter.heaps[i]=std::make_shared<Heap>(meter_);
        const auto placed=adapters_.emplace(id,std::move(adapter));
        meter_->identities.fetch_add(1,std::memory_order_release);
        return placed.first->second.heaps;
    }
    struct Stats {std::uint64_t working,optional,adapters;};
    Stats stats() const noexcept {
        return {meter_->working.load(std::memory_order_acquire),meter_->optional.load(std::memory_order_acquire),
                meter_->identities.load(std::memory_order_acquire)};
    }
};
}
