// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/renderer.hpp"
#include <algorithm>
#include <cmath>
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
struct Entry {
    pr::Lease charge; // release after the last image reader
    Bytes epoch=0;
    reamier::Frame gpu; // exact full-resolution, display-referred RGBA8
    std::vector<unsigned> canvas; // CPU display route, 8-bit window RGB
    bool valid() const {
        const auto cost=Bytes(gpu.width)*gpu.height*4;
        return charge && charge.bytes()==cost &&
            ((gpu.rgba.size()==cost && gpu.rgba.capacity()<=cost && canvas.empty()) ||
             (canvas.size()*sizeof(unsigned)==cost && canvas.capacity()*sizeof(unsigned)<=cost && gpu.rgba.empty()));
    }
};
using Saved=std::shared_ptr<const Entry>;
struct Inventory {
    Bytes epoch=0,serial=0,frames=0,bytes=0;
    std::vector<std::pair<Index,Index>> spans; // complete, half-open frame ranges
};
using Report=std::shared_ptr<const Inventory>;

// A single Viewer worker owns the images and all LRU operations. UI receives
// a compact immutable range list, never a reference to a mutable cache.
class Cache {
    struct Item { Saved saved; Bytes use; };
    std::map<Index,Item> items;
    Budget quota;
    Bytes epoch=0,serial=0,clock=0;
    Report last;
    void changed(){++serial;last.reset();}
    bool evict(Index protect,Index after) {
        auto oldest=items.end();
        for(auto i=items.begin();i!=items.end();++i) {
            if(protect>=0 && i->first>=protect && i->first<after)continue;
            if(oldest==items.end() || i->second.use<oldest->second.use)oldest=i;
        }
        if(oldest==items.end())return false;
        items.erase(oldest);changed();return true;
    }
public:
    static constexpr Bytes max_entries=65536;
    void clear(){items.clear();changed();}
    void scope(Bytes generation,Budget next) {
        if(epoch!=generation || quota!=next) {
            clear();epoch=generation;quota=std::move(next);
        }
        if(!quota || !epoch || quota->used(tier)>quota->limit(tier)) {
            if(!items.empty())clear();
        }
    }
    Saved lookup(Index i) {
        auto it=items.find(i);
        if(it==items.end())return {};
        it->second.use=++clock;
        return it->second.saved;
    }
    std::shared_ptr<Entry> reserve(int width,int height,Index protect=-1,
                                   Index after=std::numeric_limits<Index>::max()) {
        if(!epoch || !quota || width<=0 || height<=0)return {};
        const auto bytes=Bytes(width)*height*4;
        if(bytes>quota->limit(tier))return {};
        for(;;) {
            if(items.size()<max_entries) {
                auto lease=pr::Lease::take(quota,tier,bytes);
                if(lease) {
                    auto entry=std::make_shared<Entry>();
                    entry->charge=std::move(lease);entry->epoch=epoch;
                    entry->gpu.width=width;entry->gpu.height=height;
                    return entry;
                }
            }
            if(!evict(protect,after))return {};
        }
    }
    bool commit(Index i,const std::shared_ptr<Entry>& entry,bool live,bool unchanged) {
        if(!entry || !quota || !publish(live,unchanged,entry->epoch==epoch,entry->valid()) ||
           quota->used(tier)>quota->limit(tier) || items.size()>=max_entries)return false;
        items.insert_or_assign(i,Item{entry,++clock});changed();return true;
    }
    std::pair<Index,Saved> retire(Bytes keep) {
        if(items.empty() || items.size()<=keep)return {};
        auto oldest=std::min_element(items.begin(),items.end(),[](const auto& a,const auto& b){
            return a.second.use<b.second.use;
        });
        auto out=std::make_pair(oldest->first,std::move(oldest->second.saved));
        items.erase(oldest);changed();return out;
    }
    Report inventory() {
        if(last)return last;
        auto value=std::make_shared<Inventory>();
        value->epoch=epoch;value->serial=serial;value->frames=items.size();
        for(const auto& [i,item]:items) {
            value->bytes+=item.saved->charge.bytes();
            if(!value->spans.empty() && value->spans.back().second==i)++value->spans.back().second;
            else value->spans.emplace_back(i,i+1);
        }
        return last=value;
    }
};
}
