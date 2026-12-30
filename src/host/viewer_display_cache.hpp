// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/renderer.hpp"
#include "reamier/static_preview.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <utility>
#include <vector>

namespace rv::ram {
using Index=std::int64_t;
using Bytes=std::uint64_t;
namespace pr=reamier::preview_ram;
using Budget=std::shared_ptr<pr::Quota>;
constexpr auto tier=pr::Tier::history;
constexpr Bytes capacity(Bytes frames,Bytes pixels,Bytes budget) noexcept {
    return pixels?std::min(frames,(budget/4)/pixels):0;
}
constexpr bool publish(bool live,bool unchanged,bool exact,bool complete) noexcept {
    return live && unchanged && exact && complete;
}
constexpr bool start(Bytes wanted,Bytes filled,bool live) noexcept {
    return live && wanted && filled==wanted;
}
constexpr Index loop(Index first,Bytes ready,Bytes elapsed) noexcept {
    return first+(ready?Index(elapsed%ready):0);
}
struct Range {
    Index first=0;
    Bytes count=0;
    bool operator==(const Range& b) const {return first==b.first && count==b.count;}
};
inline Range selection(double left,double right,reamier::Time fps) noexcept {
    const auto a=left*fps.to_double(),b=right*fps.to_double();
    // Snap floating-point host values within a tiny fraction of one frame.
    if(!(0<=a && a<b && b<1.e12))return {};
    const Index first=Index(std::ceil(a-1.e-8)),after=Index(std::ceil(b-1.e-8));
    return {first,Bytes(after-first)};
}
// A reset or quota change can reuse the same epoch. A pending transfer
// keeps its original scope alive, so a new scope can never alias it.
struct ReservationScope {};
struct Entry {
    std::shared_ptr<const ReservationScope> scope;
    pr::Lease charge; // release after the last image reader
    Bytes epoch=0;
    Index first=0; // canonical sample time in resident GPU history
    reamier::Frame gpu; // exact full-resolution, display-referred RGBA8
    std::vector<unsigned> canvas; // CPU display route, 8-bit window RGB
    bool valid() const {
        const auto cost=Bytes(gpu.width)*gpu.height*4;
        return charge && gpu.width>0 && gpu.height>0 && charge.bytes()==cost &&
            ((gpu.rgba.size()==cost && gpu.rgba.capacity()==cost && !canvas.capacity()) ||
             (canvas.size()*sizeof(unsigned)==cost && canvas.capacity()==canvas.size() && !gpu.rgba.capacity()));
    }
};
using Saved=std::shared_ptr<const Entry>;
struct Inventory {
    Bytes epoch=0,serial=0,frames=0,bytes=0;
    std::vector<std::pair<Index,Index>> spans; // complete, half-open frame ranges
    mutable std::atomic<bool> current{true}; // withdrawn before eviction
};
using Report=std::shared_ptr<const Inventory>;
inline Bytes contiguous(const Inventory& inventory,Range requested) noexcept {
    // Inventory spans are sorted and coalesced. Only the span containing
    // the first frame can belong to the requested playable prefix.
    const auto it=std::lower_bound(inventory.spans.begin(),inventory.spans.end(),requested.first,
        [](const auto& span,Index first){return span.second<=first;});
    if(!inventory.current || it==inventory.spans.end() || it->first>requested.first)return 0;
    return std::min(requested.count,Bytes(it->second)-Bytes(requested.first));
}

// A single Viewer worker owns the images and all LRU operations. UI receives
// a compact immutable range list, never a reference to a mutable cache.
class Cache {
    struct Item { std::shared_ptr<Entry> saved; Bytes use; Index after; };
    std::map<Index,Item> items;
    Budget quota;
    std::shared_ptr<const ReservationScope> reservations;
    Bytes epoch=0,serial=0,clock=0;
    Report last;
    void changed(){
        if(last)last->current=false;
        ++serial;last.reset();
    }
    void check_limit() {
        if(reservations && (!quota || !epoch || quota->used(tier)>quota->limit(tier)))clear();
    }
    auto victim(Index protect,Index after) {
        auto oldest=items.end();
        for(auto i=items.begin();i!=items.end();++i) {
            if(protect>=0 && i->second.after>protect && i->first<after)continue;
            // The UI can still be painting a frame. Erasing the map entry
            // would create a hole without releasing any of its charge.
            if(i->second.saved.use_count()!=1)continue;
            if(oldest==items.end() || i->second.use<oldest->second.use)oldest=i;
        }
        return oldest;
    }
public:
    Cache()=default;
    Cache(Cache&&) noexcept=default;
    ~Cache(){changed();}
    static constexpr Bytes max_entries=65536;
    void clear(){changed();reservations.reset();items.clear();}
    void swap(Cache& other) noexcept {
        items.swap(other.items);quota.swap(other.quota);reservations.swap(other.reservations);
        std::swap(epoch,other.epoch);std::swap(serial,other.serial);std::swap(clock,other.clock);
        last.swap(other.last);
    }
    void scope(Bytes generation,Budget next) {
        if(epoch!=generation || quota!=next) {
            clear();epoch=generation;quota=std::move(next);
        }
        check_limit();
    }
    // Only the idle writer can rebind an inventory, under its bank lock.
    // Entries held by an outgoing display must not change under its reader.
    template<class Keep>
    void rebind(Bytes generation,Budget next,Keep keep) {
        if(quota!=next || !generation){scope(generation,std::move(next));return;}
        changed();reservations.reset();epoch=generation;
        for(auto i=items.begin();i!=items.end();) {
            if(i->second.saved.use_count()!=1 || !keep(i->first,i->second.after))i=items.erase(i);
            else {i->second.saved->epoch=epoch;++i;}
        }
        if(!items.empty())reservations=std::make_shared<ReservationScope>();
        check_limit();
    }
    Saved lookup(Index i) {
        check_limit();
        auto it=items.upper_bound(i);
        if(it==items.begin())return {};
        --it;
        if(!reamier::static_preview::contains(it->first,it->second.after,i,true,true))return {};
        it->second.use=++clock;
        return it->second.saved;
    }
    std::shared_ptr<Entry> reserve(int width,int height,Index protect=-1,
                                   Index after=std::numeric_limits<Index>::max(),
                                   const std::function<void(Index,Saved)>& offer={},Bytes headroom=0) {
        check_limit();
        if(!epoch || !quota || width<=0 || height<=0)return {};
        const auto bytes=Bytes(width)*height*4;
        if(bytes>quota->limit(tier))return {};
        std::pair<Index,Saved> retiring;
        for(;;) {
            if(items.size()<max_entries) {
                auto lease=pr::Lease::duplicate(quota,bytes,headroom);
                if(lease) {
                    if(!reservations)reservations=std::make_shared<ReservationScope>();
                    auto entry=std::make_shared<Entry>();
                    entry->scope=reservations;
                    entry->charge=std::move(lease);entry->epoch=epoch;
                    entry->gpu.width=width;entry->gpu.height=height;
                    // Claim the hot slot before letting compression compete
                    // for the remaining history allowance.
                    if(retiring.second)offer(retiring.first,std::move(retiring.second));
                    return entry;
                }
            }
            auto oldest=victim(protect,after);
            if(oldest==items.end())return {};
            changed();
            if(offer && !retiring.second && oldest->second.saved->charge.move_to(pr::Tier::scratch))
                retiring={oldest->first,std::move(oldest->second.saved)};
            items.erase(oldest);
        }
    }
    bool commit(Index i,const std::shared_ptr<Entry>& entry,bool live,bool unchanged,Index after=0) {
        check_limit();
        if(!entry || !quota || !reservations || entry->scope!=reservations ||
           !publish(live,unchanged,entry->epoch==epoch,entry->valid()) ||
           quota->used(tier)>quota->limit(tier) || items.size()>=max_entries)return false;
        if(i<0 || i==std::numeric_limits<Index>::max())return false;
        if(!after)after=i+1;
        if(after<=i)return false;
        // Another seek may already own part of this interval. Never replace
        // those images or leave overlapping entries with different LRU ages.
        auto next=items.lower_bound(i);
        if(next!=items.begin() && std::prev(next)->second.after>i)return false;
        if(next!=items.end())after=std::min(after,next->first);
        if(after<=i)return false;
        entry->first=i;
        changed();items.emplace_hint(next,i,Item{entry,++clock,after});return true;
    }
    // A new selection can be longer than the one that first produced a
    // frame. Only the validated owner can extend that same physical entry.
    void extend(Index i,Index after,const Saved& hit) {
        check_limit();
        if(!hit || i<hit->first)return;
        auto it=items.find(hit->first);
        if(it==items.end() || it->second.saved!=hit || i>=it->second.after)return;
        auto next=std::next(it);
        if(next!=items.end())after=std::min(after,next->first);
        if(after>it->second.after) {
            changed();
            it->second.after=after;
        }
    }
    std::pair<Index,Saved> retire(Bytes keep) {
        if(items.empty() || items.size()<=keep)return {};
        auto oldest=victim(-1,0);
        if(oldest==items.end() || !oldest->second.saved->charge.move_to(pr::Tier::scratch))return {};
        changed();
        auto out=std::make_pair(oldest->first,std::move(oldest->second.saved));
        items.erase(oldest);return out;
    }
    // Caller owns the bank lock. Only the producer builds the span list.
    Report published() const {return last;}
    // A bank inherited from a manual preview may contain completed frames
    // which were never visited by the idle writer. Only borrow one at a time.
    Saved next_saved(Index& from,Index& after) const {
        const auto it=items.lower_bound(from);
        if(it==items.end())return {};
        after=it->second.after;from=after;
        return it->second.saved;
    }
    Report inventory() {
        check_limit();
        if(last)return last;
        auto value=std::make_shared<Inventory>();
        value->epoch=epoch;value->serial=serial;
        for(const auto& [i,item]:items) {
            value->frames+=Bytes(item.after-i);
            value->bytes+=item.saved->charge.bytes();
            if(!value->spans.empty() && value->spans.back().second==i)value->spans.back().second=item.after;
            else value->spans.emplace_back(i,item.after);
        }
        return last=value;
    }
};
}
