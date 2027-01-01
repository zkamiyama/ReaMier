// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cstdint>
#include <cmath>
#include <string>
#include <stdexcept>

namespace reamier {
constexpr int proxy_bits(int d,int s){return d==1 && s==1?8:d==3?16:32;}
constexpr bool admit_job(std::uint64_t u,std::uint64_t c,std::uint64_t l,bool ready,bool stale,bool busy){
    return ready && !stale && !busy && u<=l && c<=l-u;
}
constexpr bool resume_at(bool valid,std::int64_t stored,std::int64_t at){return valid && stored<at;}
struct Working {
    int depth = 0, space = 0;
};
inline constexpr const char* depths[]{"inherit","8","16","16f","32f"};
inline constexpr const char* spaces[]{"inherit","srgb","linear","rec709","acescg"};

inline bool parse_working(const std::string& text, Working& result, bool root=false) {
    for (int d=root; d<=4; ++d)
        for (int s=root; s<=4; ++s)
            if (text==std::string(depths[d])+","+spaces[s]) {
                result={d,s};
                return true;
            }
    return false;
}
inline Working resolve_working(Working root, Working local) {
    return {local.depth ? local.depth : root.depth,local.space ? local.space : root.space};
}
inline float sample_depth(float x,int depth) {
    if (depth==4) return x;
    if (depth==3) {
        const float a=std::min(std::abs(x),65504.f);
        const int exponent=a<0x1p-14f ? -24 : std::ilogb(a)-10;
        return std::copysign(std::ldexp(std::nearbyint(std::ldexp(a,-exponent)),exponent),x);
    }
    const float max=depth==1 ? 255.f : 65535.f;
    return std::round(std::clamp(x,0.f,1.f)*max)/max;
}
inline float linear_srgb(float x) {
    return x<=.04045f ? x/12.92f : std::pow((x+.055f)/1.055f,2.4f);
}
inline float encoded_srgb(float x) {
    return x<=.0031308f ? x*12.92f : 1.055f*std::pow(x,1.f/2.4f)-.055f;
}
}

namespace reamier {
enum Boundary { automatic_view, color_only, display_view, bypass_color };
inline bool needs_view(int src,int dst,int mode) {
    return mode==display_view || (mode==automatic_view && src==4 && (dst==1 || dst==3));
}
// Straight RGB. AP1 D60 <-> linear sRGB D65 including chromatic adaptation.
inline void convert_rgb(float* v,int src,int dst) {
    if (src==dst) return;
    for (int i=0;i<3;++i) {
        float x=v[i];
        if (src==1) v[i]=linear_srgb(x);
        if (src==3) v[i]=x<.081f ? x/4.5f : std::pow((x+.099f)/1.099f,1.f/.45f);
    }
    const float r=v[0],g=v[1],b=v[2];
    if (src==4) {
        v[0]=1.70505154f*r-.62179068f*g-.08325840f*b;
        v[1]=-.13025714f*r+1.14080269f*g-.01054853f*b;
        v[2]=-.02400328f*r-.12896898f*g+1.15297175f*b;
    } else if (dst==4) {
        v[0]=.61309740f*r+.33952315f*g+.04737945f*b;
        v[1]=.07019372f*r+.91635388f*g+.01345240f*b;
        v[2]=.02061559f*r+.10956977f*g+.86981463f*b;
    }
    for (int i=0;i<3;++i) {
        float x=v[i];
        if (dst==1) v[i]=encoded_srgb(x);
        if (dst==3) v[i]=x<.018f ? 4.5f*x : 1.099f*std::pow(x,.45f)-.099f;
    }
}
}

#include <cstdint>
#include <cstring>
#include <vector>
namespace reamier {
// Cache channels in straight-alpha form to avoid rounding premultiplied RGB twice.
class PackedChannels {
    int depth_;
    std::vector<std::uint8_t> data_;
public:
    static std::size_t stride(int d) { return d==4 ? 4 : d==1 ? 1 : 2; }
    PackedChannels(int depth,std::size_t count):depth_(depth),data_(stride(depth)*count) {}
    std::size_t bytes() const { return data_.size(); }
    void set(std::size_t i,float x) {
        auto* dst=data_.data()+i*stride(depth_);
        if (!std::isfinite(x)) throw std::invalid_argument("Nonfinite cache channel");
        float value=sample_depth(x,depth_);
        if (depth_==4) { std::memcpy(dst,&value,4); return; }
        if (depth_==1) { *dst=static_cast<std::uint8_t>(std::round(value*255)); return; }
        std::uint16_t word;
        if (depth_==2) word=static_cast<std::uint16_t>(std::round(value*65535));
        else {
            float a=std::abs(value);
            int exp=a<0x1p-14f ? 0 : std::ilogb(a)+15;
            int frac=exp ? int(std::ldexp(a,25-exp))-1024 : int(std::ldexp(a,24));
            word=static_cast<std::uint16_t>((std::signbit(value) ? 32768 : 0)+exp*1024+frac);
        }
        std::memcpy(dst,&word,2);
    }
    float get(std::size_t i) const {
        const auto* src=data_.data()+i*stride(depth_);
        if (depth_==4) { float value; std::memcpy(&value,src,4); return value; }
        if (depth_==1) return *src/255.f;
        std::uint16_t word;
        std::memcpy(&word,src,2);
        if (depth_==2) return word/65535.f;
        const int exp=(word>>10)&31;
        float v=std::ldexp(float((word&1023)+(exp ? 1024 : 0)),exp ? exp-25 : -24);
        return word&32768 ? -v : v;
    }
};
}

namespace reamier {
inline bool direct_exr(bool managed,bool ready,bool still,bool exr) {
    return managed && ready && still && exr;
}
}

namespace reamier {
enum Route { cpu_path, gpu_path, cpu_bridge, incompatible_fx };
inline Route gpu_route(bool managed,bool exr,bool finish,bool byte_fx,bool high) {
    (void)exr;
    if (byte_fx && managed && high) return incompatible_fx;
    return (byte_fx || finish) ? cpu_bridge : gpu_path;
}
}

namespace reamier {
inline bool safe_dispatch(unsigned a,unsigned b,unsigned mask,unsigned dst) { return dst && dst!=a && dst!=b && dst!=mask; }
inline bool direct_preview(bool requested,bool gpu,bool ready) { return requested && gpu && ready; }
}

namespace reamier {
constexpr unsigned pixel_bytes(int d) { return d==1?4:(d==2||d==3)?8:16; }
constexpr bool can_reserve(std::uint64_t live,std::uint64_t bytes,std::uint64_t limit) {
    return live<=limit && bytes<=limit-live;
}
constexpr bool flush_batch(unsigned count,unsigned capacity,bool host) {
    return count && (host || count>=capacity);
}

constexpr int stripe_rows(int remaining,int limit,bool local) {
    return local?std::min(remaining,std::max(1,limit)):remaining;
}
// Software Vulkan can compile the shader on its first queue submission.
constexpr std::uint64_t compute_wait_ns(bool software,bool first) {
    return software && first ? 10000000000ULL : 2000000000ULL;
}
constexpr bool device_allowed(bool cpu,bool force,bool opt) { return force?cpu:(!cpu||opt); }

constexpr bool reuse_sample(bool valid,bool mapped,bool previous,std::int64_t i,std::int64_t j) {
    return valid && mapped==previous && i==j;
}

constexpr bool shader_view(bool aces,bool sdr,bool uniforms,bool textures) {
    return aces && sdr && !uniforms && !textures;
}

constexpr bool permit_ahead(bool offline,bool grid,bool pure,bool assets) {
    return offline && grid && pure && assets;
}
constexpr bool hit_ahead(bool eligible,bool snapshot,bool time,bool settings) {
    return eligible && snapshot && time && settings;
}

constexpr int retry_rows(int rows,bool local) {return local?rows/2:0;}
constexpr bool canvas_fits(int width,int height,bool gpu) {
    const int edge=gpu?8192:4096;
    return width>0 && height>0 && width<=edge && height<=edge &&
        width*height<=(gpu?8192*4608:4096*2304);
}

constexpr bool reuse_node(bool pure,bool source,bool time,bool region) {
    return pure && source && time && region;
}

// Coherence alone does not imply fast CPU reads. Keep system memory
// ahead of device-local heaps and rank cached readback within each group.
constexpr int host_heap_order(bool readback,bool local,bool cached) noexcept {
    return readback ? 2*int(local)+int(!cached) : int(local);
}

constexpr bool allow_local(std::uint64_t usage,std::uint64_t budget,std::uint64_t bytes) {
    return can_reserve(usage,bytes,budget-budget/8);
}

constexpr bool lut_supported(unsigned textures,unsigned cubes,unsigned edge) {
    return !textures && cubes==1 && edge>=2 && edge<=128;
}

constexpr bool host_wait(bool recording,bool referenced) {
    return recording && referenced;
}

constexpr bool take_prediction(bool queued,bool offline,bool owner,bool request,bool config) {
    return !queued || hit_ahead(offline,owner,request,config);
}
}
namespace reamier {
constexpr int playback_route(bool offline,bool exact,bool prior) {
    return offline?0:exact?1:prior?2:3;
}
constexpr bool publish_preview(bool owner,bool config,bool requested) {
    return owner && config && requested;
}
constexpr bool preview_admission(std::uint64_t used,std::uint64_t incoming,std::uint64_t limit) {
    return used<=limit && incoming<=limit-used;
}
}
namespace reamier {
constexpr int preview_edge(int p,int divisor,bool live) {
    return live && divisor>1 ? p/divisor+int(p%divisor!=0) : p;
}
constexpr bool archive_hit(bool live,bool epoch,bool time,bool valid) {
    return live && epoch && time && valid;
}
constexpr std::uint64_t cache_share(std::uint64_t n){return n/2;}
// One configured disk ceiling per host. The three writers own separate files
// and can run concurrently, so none may borrow another writer's allowance.
struct DiskShares {
    std::uint64_t bridge,checkpoints,viewer;
};
constexpr DiskShares disk_shares(std::uint64_t bytes,bool has_checkpoints) noexcept {
    const auto viewer=bytes/4;
    const auto checkpoints=has_checkpoints?cache_share(bytes):0;
    return {bytes-viewer-checkpoints,checkpoints,viewer};
}
}
namespace reamier {
constexpr int roi_start(int row,int halo){return std::max(0,row-halo);}
constexpr int roi_end(int row,int rows,int halo,int height){return std::min(height,row+rows+halo);}
}
namespace reamier {
constexpr bool lut_fits(std::uint64_t used,std::uint64_t next){
    return next && can_reserve(used,next,16777216);
}
}
namespace reamier {
constexpr bool next_bank(bool b){return !b;}
constexpr bool wait_resource(bool recorded,bool pending,bool referenced){
    return host_wait(recorded || pending,referenced);
}
constexpr std::uint64_t trim_bytes(std::uint64_t limit,std::uint64_t available,std::uint64_t reserve){
    return available>reserve?std::min(limit,available-reserve):0;
}
}
namespace reamier {
constexpr bool pair_frames(bool eligible,bool independent,bool whole,bool budget) {
    return eligible && independent && whole && budget;
}
}
namespace reamier {
constexpr bool ofx_sample(bool first,bool inside,bool exact,bool budget) {
    return first && inside && exact && budget;
}
}
namespace reamier {
constexpr bool bind_bake(bool enabled,int scale) {
    return enabled && (scale==1 || scale==2 || scale==4);
}
constexpr bool use_bake(bool preview,bool enabled,bool valid,bool full,bool allow) {
    return enabled && valid && (preview || (full && allow));
}
}
namespace reamier {
constexpr bool demand_edge(bool earlier,bool upstream,bool same) {
    return upstream || (same && earlier);
}
constexpr bool covers_demand(int a,int b,int x,int y) {
    return a<=x && x<y && y<=b;
}
}

namespace reamier {
// 0 reject, 1 join the existing owner, 2 compute.
constexpr int route_demand(bool cancelled,bool cycle,bool present,bool ready) {
    return cancelled || cycle ? 0 : present ? 1 : ready ? 2 : 0;
}
constexpr bool exact_proxy(bool key,bool complete,bool format,bool intact) {
    return key && complete && format && intact;
}
constexpr int job_priority(bool speculative,bool live) { return speculative ? 2 : live ? 1 : 0; }
constexpr bool keep_preview(bool valid,bool precise,bool admitted,bool recent) {
    return valid && (precise || (admitted && recent));
}
constexpr bool share_export(bool eligible,bool snapshot,bool settings,bool timestamp) {
    return eligible && snapshot && settings && timestamp;
}
constexpr bool demand_room(bool slot,bool terminal,bool fuel) { return slot && (terminal || fuel); }
constexpr bool canonical_state(bool gpu,bool final_sample) { return !(gpu && final_sample); }
template<class Stages,class Predicate>
std::size_t parallel_prefix(const Stages& stages,Predicate ready) {
    return std::size_t(std::find_if_not(stages.begin(),stages.end(),ready)-stages.begin());
}
constexpr bool stop_work(bool strict,bool current,bool busy) { return !strict && (!current || busy); }
constexpr bool permits_work(std::uint64_t limit,std::uint64_t used,std::uint64_t cost,
                            std::uint64_t gpu,std::uint64_t free,std::uint64_t reserved) {
    return can_reserve(used,cost,limit) && can_reserve(gpu,reserved,free);
}
constexpr bool timeline_enabled(bool core,bool khr,bool feature) { return (core || khr) && feature; }
constexpr bool published_timeline(bool positive,bool negative) { return positive && !negative; }
constexpr std::uint64_t signal_after(std::uint64_t issued,bool success) {
    return success && issued<UINT64_MAX ? issued+1 : issued;
}
constexpr std::uint64_t pending_signal(std::uint64_t issued,std::uint64_t completed) {
    return issued>completed ? issued : 0;
}
constexpr bool bank_ready(std::uint64_t issued,std::uint64_t completed) { return issued<=completed; }
}
