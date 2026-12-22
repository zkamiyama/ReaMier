// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/renderer.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <type_traits>

namespace reamier::detail {
// Stable, length-delimited cache identity. Do not use object representations
// of STL classes (addresses and padding change across process launches).
class HistoryKey {
    std::uint64_t a=14695981039346656037ULL,b=0x9e3779b97f4a7c15ULL;
public:
    void bytes(const void* data,std::size_t n) {
        auto p=static_cast<const unsigned char*>(data);
        for(std::size_t i=0;i<n;++i) {
            a=(a^p[i])*1099511628211ULL;
            b=(b+p[i]+1)*0x9e3779b185ebca87ULL;
            b^=b>>29;
        }
    }
    template<class T> void add(const T& value) {
        static_assert(std::is_arithmetic_v<T> || std::is_enum_v<T>);
        bytes(&value,sizeof value);
    }
    void add(const std::string& s) { add(std::uint64_t(s.size())); bytes(s.data(),s.size()); }
    void add(Time t) { add(t.numerator()); add(t.denominator()); }
    void add(TimeRange t) { add(t.start); add(t.end); }
    template<class... Ts> void fields(const Ts&... values) { (add(values),...); }
    std::string str() const {
        std::string out;
        for(auto n:{a,b}) for(int i=60;i>=0;i-=4) out.push_back("0123456789abcdef"[(n>>i)&15]);
        return out;
    }
};

// A user-supplied animation callback, unversioned plugin state or an external
// display transform cannot be inferred from a clip ID. Replay those inputs.
inline std::string history_key(const Scene& scene,const Clip& clip,const Effect& fx,Time phase) {
    if((scene.animation && scene.automation_key.empty()) || !scene.ocio_config.empty()) return {};
    HistoryKey h;
    h.fields(4,scene.width,scene.height,scene.frame_rate,scene.preview_history,phase,
             scene.viewed_source,scene.automation_key,clip.id,fx.id,scene.working.empty());
    auto effects=[&](const std::vector<Effect>& list) {
        h.add(list.size());
        for(const auto& e:list) {
            if(e.enabled && e.service.rfind("reamier.",0)!=0) return false;
            h.fields(e.id,e.service,e.enabled,e.parameters.size(),e.properties.size());
            h.add(bool(e.caption));
            if(e.caption) {
                h.fields(e.caption->width,e.caption->height,e.caption->alpha.size());
                h.bytes(e.caption->alpha.data(),e.caption->alpha.size());
            }
            h.add(e.frames?e.frames->size():std::size_t(0));
            if(e.frames) for(const auto& key:*e.frames) {
                const auto& f=key.second;
                h.fields(key.first,f.columns,f.rows,f.ids.size(),f.values.size());
                for(const auto& id:f.ids) h.add(id);
                for(const auto& v:f.values) h.fields(v.first,v.second);
            }
            for(const auto& kv:e.parameters) h.fields(kv.first,kv.second);
            for(const auto& kv:e.properties) h.fields(kv.first,kv.second);
            for(double k:e.affine) h.add(k);
        }
        return true;
    };
    auto layer=[&](const Clip& c) {
        auto work=scene.profile(c.owner);
        h.fields(c.id,c.source_id,c.owner,c.kind,c.fit,c.rgb,c.range,c.mapping.timeline_origin,
                 c.mapping.source_origin,c.mapping.rate,bool(c.mapping.loop_range),c.mapping.markers.size(),
                 c.composition_start,c.composition_length,c.reverse_composition,c.boundary,work.depth,work.space);
        if(c.mapping.loop_range) h.add(*c.mapping.loop_range);
        for(const auto& m:c.mapping.markers) h.fields(m.timeline,m.source,m.slope);
        if(!effects(c.effects)) return false;
        if(c.kind!=LayerKind::media) return true;
        const auto& a=find_media(scene,c.source_id);
        if(a.state!=MediaState::ready) return false;
        h.fields(a.path,a.content_hash,a.exr_path,a.video_stream_index,a.width,a.height,a.frame_rate,
                 a.normalization_start,a.normalized_frame_count,a.is_still_image,a.hold_first_frame_before_start,
                 bool(a.logical_extent),bool(a.hold_last_frame_until));
        if(a.logical_extent) h.add(*a.logical_extent);
        if(a.hold_last_frame_until) h.add(*a.hold_last_frame_until);
        auto file=std::filesystem::u8path(a.exr_path.empty()?a.path:a.exr_path);
        std::error_code ec;
        auto stamp=std::filesystem::last_write_time(file,ec);
        if(ec || (a.exr_path.empty() && a.verified_mtime && *a.verified_mtime!=stamp.time_since_epoch().count()))
            return false;
        h.fields(stamp.time_since_epoch().count(),std::filesystem::file_size(file,ec));
        return !ec;
    };
    if(!layer(clip)) return {};
    if(clip.kind==LayerKind::composition) {
        if(scene.baked || scene.float_baked) return {};
        // Nested output also depends on compositing order, masks and parents.
        for(const auto& tr:scene.tracks) {
            h.fields(tr.id,tr.folder,tr.opacity,tr.enabled,tr.solo,tr.clips.size(),tr.dissolves.size());
            if(!effects(tr.effects)) return {};
            for(const auto& c:tr.clips) {
                if(!layer(c)) return {};
                h.fields(c.take_id,c.participant_id,c.parent,c.enabled,c.bypass,c.mask_transform,c.stack_order,
                         c.opacity,c.in_curve.direction,c.in_curve.s,c.out_curve.direction,c.out_curve.s,
                         bool(c.fade_in),bool(c.fade_out),c.parent_keys.size());
                if(c.fade_in) h.add(*c.fade_in);
                if(c.fade_out) h.add(*c.fade_out);
                for(const auto& kv:c.parent_keys) {
                    h.add(kv.first);
                    for(auto v:kv.second) h.add(v);
                }
            }
            for(const auto& d:tr.dissolves)
                h.fields(d.id,d.outgoing_participant_id,d.incoming_participant_id,d.range,d.phase_range,
                         d.stack_order,d.enabled,d.automatic);
        }
    }
    return h.str();
}

// Files are local caches. A fixed-size read, full key, time and payload checksum
// are required before returning any pixels. Never resize from on-disk fields.
class CheckpointFiles {
    using Path=std::filesystem::path;
    struct Header {
        char key[32];
        std::int64_t index;
        std::uint64_t checksum;
    };
    Path dir;
    std::uint64_t budget;
    inline static std::mutex access;
    static std::uint64_t checksum(const void* data,std::size_t n,std::int64_t index) {
        auto p=static_cast<const unsigned char*>(data);
        std::uint64_t sum=14695981039346656037ULL^std::uint64_t(index);
        for(std::size_t i=0;i<n;i+=4) {
            std::uint32_t word;
            std::memcpy(&word,p+i,4);
            sum=(sum^word)*1099511628211ULL;
        }
        return sum;
    }
    static bool owned(const std::filesystem::directory_entry& f) {
        if(f.is_symlink() || !f.is_regular_file()) return false;
        auto s=f.path().filename().u8string();
        return s.size()>=38 && s.size()<=56 && s.substr(33,1)=="-" &&
               s.substr(0,1)=="r" && s.substr(1,32).find_first_not_of("0123456789abcdef")==std::string::npos &&
               s.substr(s.size()-4)==".rmf" &&
               s.substr(34,s.size()-38).find_first_not_of("0123456789")==std::string::npos;
    }
public:
    explicit CheckpointFiles(const RendererOptions& opt):
        dir(std::filesystem::u8path(opt.checkpoint_directory)),budget(cache_share(opt.disk_bytes)) {}
    bool enabled(std::size_t n) const {return !dir.empty() && n && !(n%4) && can_reserve(sizeof(Header),n,budget);}
    std::int64_t read(const std::string& key,std::int64_t at,void* dst,std::size_t n) const {
        if(key.size()!=32 || !enabled(n)) return -1;
        std::lock_guard<std::mutex> guard(access);
        try {
            if(std::filesystem::is_symlink(std::filesystem::symlink_status(dir))) return -1;
            std::vector<std::pair<std::int64_t,Path>> candidates;
            for(const auto& f:std::filesystem::directory_iterator(dir)) {
                if(!owned(f) || f.file_size()!=sizeof(Header)+n) continue;
                auto name=f.path().filename().u8string();
                if(name.compare(1,32,key)) continue;
                auto i=std::stoll(name.substr(34));
                if(resume_at(i>=0,i,at)) candidates.emplace_back(i,f.path());
            }
            std::sort(candidates.rbegin(),candidates.rend());
            for(const auto& entry:candidates) {
                std::ifstream in(entry.second,std::ios::binary);
                Header h{};
                if(in.read(reinterpret_cast<char*>(&h),sizeof h) && h.index==entry.first &&
                   !std::memcmp(h.key,key.data(),32) && in.read(static_cast<char*>(dst),std::streamsize(n)) &&
                   h.checksum==checksum(dst,n,h.index)) return h.index;
            }
        } catch(const std::exception&) {}
        return -1;
    }
    bool write(const std::string& key,std::int64_t index,const void* src,std::size_t n) const {
        if(key.size()!=32 || index<0 || !enabled(n)) return false;
        std::lock_guard<std::mutex> guard(access);
        Path temp;
        try {
            if(std::filesystem::is_symlink(std::filesystem::symlink_status(dir))) return false;
            std::filesystem::create_directories(dir);
            const auto file=dir/("r"+key+"-"+std::to_string(index)+".rmf");
            std::vector<std::pair<std::filesystem::file_time_type,Path>> old;
            std::uint64_t used=0;
            for(const auto& f:std::filesystem::directory_iterator(dir)) if(owned(f)) {
                used+=f.file_size();
                old.emplace_back(f.last_write_time(),f.path());
            }
            std::sort(old.begin(),old.end());
            for(const auto& entry:old) {
                if(can_reserve(used,sizeof(Header)+n,budget)) break;
                used-=std::filesystem::file_size(entry.second);
                std::filesystem::remove(entry.second);
            }
            if(!can_reserve(used,sizeof(Header)+n,budget)) return false;
            temp=file;
            temp+="."+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".tmp";
            Header h{};
            std::memcpy(h.key,key.data(),32);
            h.index=index;
            h.checksum=checksum(src,n,index);
            std::ofstream out(temp,std::ios::binary|std::ios::trunc);
            out.write(reinterpret_cast<const char*>(&h),sizeof h);
            out.write(static_cast<const char*>(src),std::streamsize(n));
            out.close();
            if(!out) throw std::runtime_error("Incomplete checkpoint");
            std::filesystem::rename(temp,file);
            return true;
        } catch(const std::exception&) {
            std::error_code ec;
            if(!temp.empty()) std::filesystem::remove(temp,ec);
            return false;
        }
    }
};
}
