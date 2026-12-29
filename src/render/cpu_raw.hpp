// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "raw_graph.hpp"
#include "reamier/raw_policy.hpp"
#include "reamier/renderer.hpp"
#include "slang_cpu.hpp"
#include <algorithm>
#include <cstring>
#include <list>
#include <mutex>

namespace reamier::detail {
// Values are the exact premultiplied FP32 bits at a fold, FX cut or strip.
// Requests are serialized by frame_mutex. An independent prefix may run on
// a demand worker, so don't keep iterators or borrowed pixels across calls.
class CpuRaw {
public:
    enum Kind { stage, strip, group };
private:
    struct Entry {
        preview_ram::Lease charge;
        Kind kind;
        std::string key;
        int width;
        Pixels data;
    };
    std::list<Entry> entries;
    std::mutex lock;
    std::uint64_t used=0,limit=0;
    std::size_t metadata=0;
    std::shared_ptr<preview_ram::Quota> quota;
    bool live() const {
        return limit && (!quota || quota->limit(preview_ram::Tier::history));
    }
    // Keep hot accumulators in preference to their cheap leaf inputs.
    bool evict(Kind kind) {
        auto victim=entries.end();
        for(auto i=entries.begin();i!=entries.end();++i)
            if(i->kind<=kind && (victim==entries.end() || i->kind<=victim->kind))victim=i;
        if(victim==entries.end())return false;
        metadata-=victim->key.size();
        used-=victim->data.size()*sizeof(Pixel);
        entries.erase(victim);
        return true;
    }
public:
    std::uint64_t hits[3]{};
    // Called outside the worker generation, after the previous pool drained.
    void clear() {
        entries.clear();
        metadata=0;used=limit=0;
    }
    void begin(const Scene& scene,const RendererOptions& options,std::uint64_t parallel) {
        quota=options.preview_quota;
        if(!scene.raw_graph || (quota && !quota->limit(preview_ram::Tier::history))) {
            clear();
            return;
        }
        const auto max=std::min(options.buffer_limit,RendererLimits::max_working_buffer_bytes);
        const auto surface=std::uint64_t(scene.width)*scene.height*sizeof(Pixel);
        const auto nested=std::count_if(scene.tracks.begin(),scene.tracks.end(),
                                      [](const auto& t){return !t.folder.empty();});
        const auto working=trim_bytes(max,max,(5+std::uint64_t(nested))*surface);
        limit=std::min(scene.available_bytes,trim_bytes(preview_ram::scratch_limit,working,parallel));
        while(used>limit && evict(group)){}
    }
    bool enabled() const {return limit!=0;}
    template<class Copy> bool visit(const raw::Node& node,Kind kind,int width,int rows,Copy copy) {
        if(!node || !live())return false;
        std::lock_guard<std::mutex> guard(lock);
        for(auto i=entries.begin();i!=entries.end();++i) {
            if(!raw_policy::reusable(bool(node),i->key==node.key,i->kind==kind && i->width==width,
                                     i->data.size()==std::size_t(width)*rows,live()))continue;
            copy(i->data);
            entries.splice(entries.begin(),entries,i);
            ++hits[kind];
            return true;
        }
        return false;
    }
    bool load(const raw::Node& node,Kind kind,int width,int rows,Pixel* to) {
        return visit(node,kind,width,rows,[&](const Pixels& data) {
            std::memcpy(to,data.data(),data.size()*sizeof(Pixel));
        });
    }
    void save(const raw::Node& node,Kind kind,int width,int rows,const Pixel* from) {
        const auto count=std::size_t(width)*rows;
        const auto bytes=count*sizeof(Pixel);
        if(!node || node.key.size()>65536 || !raw_policy::admit(0,bytes,limit) || !live())return;
        std::lock_guard<std::mutex> guard(lock);
        for(const auto& i:entries)if(i.kind==kind && i.key==node.key)return;
        while(entries.size()>=256 || metadata+node.key.size()>preview_ram::MiB ||
              !raw_policy::admit(used,bytes,limit))
            if(!evict(kind))return;
        preview_ram::Lease lease;
        if(quota) {
            while(!(lease=preview_ram::Lease::take(quota,preview_ram::Tier::scratch,bytes)))
                if(!evict(kind))return;
        }
        try {
            entries.push_front({std::move(lease),kind,node.key,width,Pixels(from,from+count)});
            metadata+=node.key.size();used+=bytes;
        } catch(const std::bad_alloc&) {} // Cache storage is strictly optional.
    }
};

// Store only independently certified output strips. Missing strips are
// recomputed as merged row ranges in the original (unscaled) coordinate
// system. Sampling inputs always remain full sized.
class CpuStrips {
    struct Missing {
        raw::Node node;
        int top,rows;
    };
    std::vector<Missing> pending;
    std::vector<DirtyRows> dirty;
    bool planned=false;
public:
    void restore(CpuRaw& cache,const Scene& scene,Time at,int step,Pixel* to) {
        if(!cache.enabled() || !raw::tiles(scene,at))return;
        if(step<=0)step=128;
        step=std::max(step,(scene.height+255)/256);
        std::size_t metadata=0;
        try {
            for(int y=0;y<scene.height;) {
                const int rows=std::min(step,scene.height-y);
                auto node=raw::tile(scene,at,y,rows);
                if(node)planned=true;
                if(!cache.load(node,CpuRaw::strip,scene.width,rows,to+std::size_t(y)*scene.width)) {
                    if(node && node.key.size()<=65536 && metadata+node.key.size()<=preview_ram::MiB) {
                        metadata+=node.key.size();
                        pending.push_back({std::move(node),y,rows});
                    }
                    if(!dirty.empty() && dirty.back().end==unsigned(y))dirty.back().end+=rows;
                    else dirty.push_back({unsigned(y),unsigned(y+rows)});
                }
                y+=rows;
            }
        } catch(const std::bad_alloc&) {
            planned=false;
            std::fill_n(to,std::size_t(scene.width)*scene.height,Pixel{});
        }
    }
    const std::vector<DirtyRows>* ranges() const {return planned?&dirty:nullptr;}
    void save(CpuRaw& cache,int width,const Pixel* from) const {
        if(planned)for(const auto& item:pending)
            cache.save(item.node,CpuRaw::strip,width,item.rows,from+std::size_t(item.top)*width);
    }
};
}
