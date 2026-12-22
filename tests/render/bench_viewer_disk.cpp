// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone experiment. Never opens any ReaMier, project or user cache path.
#include <lz4.h>
#include <zstd.h>
#include <zlib.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using Bytes=std::vector<char>;
using Clock=std::chrono::steady_clock;
constexpr std::size_t MiB=1024*1024, largest=32*MiB, chunk=MiB;
enum Codec { raw,lz4,z1,z3 };
enum Pattern { flat,ramp,varied,noisy };
constexpr std::array codecs{"raw","lz4-fast","zstd-1","zstd-3"};
constexpr std::array patterns{"flat","ramp","varied","noisy"};
static_assert(sizeof(float)==4 && std::numeric_limits<float>::is_iec559);
void require(bool b,const char* why) {if(!b)throw std::runtime_error(why);}
double elapsed(Clock::time_point since) {
    return std::chrono::duration<double,std::milli>(Clock::now()-since).count();
}
std::uint32_t hash(std::uint32_t x) {
    x^=x>>16; x*=0x7feb352dU; x^=x>>15; x*=0x846ca68bU; return x^(x>>16);
}
float noise(std::uint32_t x) { return (float(hash(x)>>8)/16777216.f)-.5f; }
struct Frame { int w,h; Bytes data; };
Frame fixture(int w,int h,Pattern kind,int take) {
    Frame f{w,h,Bytes(std::size_t(w)*h*16)};
    for(int y=0;y<h;++y) for(int x=0;x<w;++x) {
        const auto i=std::size_t(y)*w+x;
        const float u=float(x)/float(w-1),v=float(y)/float(h-1);
        std::array<float,4> p{.18f,.36f,1.2f,1.f};
        if(kind==ramp)p={u,u*.75f+v*.125f,v*1.2f,1.f};
        if(kind>=varied) {
            // Composite plates: moving masked foreground, banded sky,
            // foreground texture, varied luminance, and structured alpha.
            const auto band=std::sin(u*11+v*5+take*.2f);
            const auto tex=std::sin(u*90-v*60)*std::cos(v*42+u*31);
            const auto dx=u-.46f-take*.035f,dy=v-.52f;
            const auto mask=std::clamp((.105f-dx*dx-dy*dy)*42.f,0.f,1.f);
            for(unsigned c=0;c<3;++c) {
                const auto n=noise(std::uint32_t(i*4+c+take*997231U));
                const auto base=.15f+c*.055f+.10f*band+(c==1?.09f:.04f)*tex+.28f*v+.20f*mask*(1-v);
                // Varied: mild grain and quantized 12-bit source values;
                // noisy: unquantized per-channel HDR noise and finite negatives.
                const auto val=kind==varied?std::round((base+n*.012f)*4095.f)/4095.f:base+n*.95f;
                p[c]=kind==noisy && v<.13f?val*4.f:val;
            }
            p[3]=v>.96f?mask:1.f;
        }
        std::memcpy(f.data.data()+16*i,p.data(),16);
    }
    return f;
}
std::size_t bound(Codec c,std::size_t n) {
    return c==raw?n:c==lz4?std::size_t(LZ4_compressBound(int(n))):ZSTD_compressBound(n);
}
std::size_t encode(Codec c,const char* in,std::size_t n,char* out,std::size_t capacity) {
    if(c==raw){if(capacity<n)return 0;std::memcpy(out,in,n);return n;}
    if(c==lz4)return std::size_t(LZ4_compress_default(in,out,int(n),int(capacity)));
    const auto m=ZSTD_compress(out,capacity,in,n,c==z1?1:3);
    return ZSTD_isError(m)?0:m;
}
bool decode(Codec c,const char* in,std::size_t n,Bytes& out) {
    if(c==raw){if(n!=out.size())return false;std::memcpy(out.data(),in,n);return true;}
    if(c==lz4)return LZ4_decompress_safe(in,out.data(),int(n),int(out.size()))==int(out.size());
    const auto recovered=ZSTD_decompress(out.data(),out.size(),in,n);
    return !ZSTD_isError(recovered) && recovered==out.size();
}
std::uint32_t crc(const Bytes& b,std::size_t n) {
    return std::uint32_t(crc32(0,reinterpret_cast<const Bytef*>(b.data()),uInt(n)));
}
// Serialized scratch-only witness: fixed little-endian fields; neither this
// private format nor CRC32 alone is proposed as a persistent product key.
void put(Bytes& out,std::uint32_t n) {for(unsigned i=0;i<4;++i)out.push_back(char(n>>(8*i)));}
std::uint32_t get(const Bytes& in,unsigned pos) {
    std::uint32_t v=0;for(unsigned i=0;i<4;++i)v|=std::uint32_t(std::uint8_t(in[pos+i]))<<(8*i);
    return v;
}
Bytes record(const Frame& f,Codec codec,const Bytes& data,std::size_t n) {
    Bytes r;
    r.reserve(24+n);
    put(r,0x32465252U);put(r,f.w);put(r,f.h);put(r,codec);put(r,std::uint32_t(n));put(r,crc(f.data,f.data.size()));
    r.insert(r.end(),data.begin(),data.begin()+n);return r;
}
bool read_record(const Bytes& r,const Frame& wanted,Bytes& out) {
    if(r.size()<24 || get(r,0)!=0x32465252U || get(r,4)!=unsigned(wanted.w) ||
       get(r,8)!=unsigned(wanted.h) || get(r,12)>3 || r.size()-24!=get(r,16))return false;
    const auto c=Codec(get(r,12));const auto bytes=std::uint64_t(get(r,4))*get(r,8)*16;
    if(!bytes || bytes>largest || bytes!=out.size() || get(r,16)>bound(c,bytes))return false;
    return decode(c,r.data()+24,r.size()-24,out) && crc(out,out.size())==get(r,20);
}
void scratch_roundtrip(const Frame& f,Codec codec,const Bytes& packed,std::size_t n,Bytes& out) {
    auto r=record(f,codec,packed,n);
    struct Close {void operator()(std::FILE* f) const {std::fclose(f);}};
    auto file=std::unique_ptr<std::FILE,Close>(std::tmpfile());
    require(bool(file),"Scratch temp file unavailable");
    require(std::fwrite(r.data(),1,r.size(),file.get())==r.size() && !std::fflush(file.get()),"Scratch write");
    std::rewind(file.get());Bytes reread(r.size());
    require(std::fread(reread.data(),1,reread.size(),file.get())==r.size(),"Scratch read");
    require(read_record(reread,f,out) && out==f.data,"Scratch file differs");
    // Truncation, wrong identity, unknown codec, valid-length bytes flipped.
    const auto tail=reread.back();reread.pop_back();
    require(!read_record(reread,f,out),"Truncation accepted");reread.push_back(tail);
    reread[4]^=1;require(!read_record(reread,f,out),"Wrong geometry accepted");reread[4]^=1;
    reread[12]^=64;require(!read_record(reread,f,out),"Unknown codec accepted");reread[12]^=64;
    reread[20]^=1;require(!read_record(reread,f,out),"Corrupt checksum accepted");reread[20]^=1;
    reread[24+(n-1)/2]^=8;
    // A bit in ignorable codec metadata can be equivalent. This witness is
    // about decoded payload integrity, not authenticity of the bytestream.
    require(!read_record(reread,f,out) || out==f.data,"Corrupt payload exposed");
}
bool admit(std::size_t n,std::size_t workspace,Codec c,bool idle,bool pressure,bool stable) {
    return idle && !pressure && stable && n && n<=largest && n<=workspace && bound(c,n)<=workspace-n;
}
struct Probe { std::size_t blocks=0,total=0;bool timed_out=false;double ms=0; };
Probe bounded_probe(const Frame& f,Codec c,double ms) {
    Bytes out(bound(c,chunk));
    const auto start=Clock::now();Probe result;
    for(std::size_t pos=0;pos<f.data.size();pos+=chunk) {
        if(elapsed(start)>=ms){result.timed_out=true;break;}
        const auto n=std::min(chunk,f.data.size()-pos);
        const auto size=encode(c,f.data.data()+pos,n,out.data(),out.size());
        require(size>0,"Block probe failed");
        result.total+=size;++result.blocks;
    }
    result.ms=elapsed(start);
    result.timed_out=result.timed_out || result.ms>ms;
    return result;
}
double quantile(std::vector<double> v,float q) {
    std::sort(v.begin(),v.end());return v[std::size_t(std::ceil(q*v.size()))-1];
}
}
int main(int argc,char** argv) {
    try {
        const int repeats=argc>1?std::stoi(argv[1]):9;
        require(repeats>=3&&repeats<=31,"Runs must be between 3 and 31");
        const auto t0=Clock::now();require(bounded_probe(fixture(64,64,flat,0),z1,0).blocks==0,"Missed initial deadline");
        require(elapsed(t0)>=0,"Clock failed");
        std::cout<<"# LZ4 "<<LZ4_versionString()<<" Zstd "<<ZSTD_versionString()<<" repetitions="<<repeats
                 <<"; p95 is nearest rank\nwidth,height,pattern,codec,raw_bytes,ratio_p50,stored_min,stored_max,enc_ms_p50,enc_ms_p95,dec_ms_p50,dec_ms_p95,8ms_blocks,8ms_elapsed,8ms_abandoned,scratch_bound_bytes\n";
        for(const auto& resolution:{std::pair{1280,720},std::pair{1920,1080}})for(auto pattern:{flat,ramp,varied,noisy}){
            const auto [w,h]=resolution;
            std::array<Frame,3> f{fixture(w,h,pattern,0),fixture(w,h,pattern,1),fixture(w,h,pattern,2)};
            const auto bytes=f[0].data.size();
            Bytes out(bytes);
            for(auto codec:{raw,lz4,z1,z3}){
                const auto limit=bound(codec,bytes);Bytes packed(limit);
                require(admit(bytes,72*MiB,codec,true,false,true) &&
                        !admit(bytes,72*MiB,codec,false,false,true) &&
                        !admit(bytes,72*MiB,codec,true,true,true) &&
                        !admit(bytes,72*MiB,codec,true,false,false) &&
                        !admit(bytes,bytes+limit-1,codec,true,false,true) &&
                        !admit(3840ULL*2160*16,300*MiB,codec,true,false,true),"Admission mismatch");
                auto last=encode(codec,f[0].data.data(),bytes,packed.data(),limit);
                require(last&&decode(codec,packed.data(),last,out)&&out==f[0].data,"Warmup mismatch");
                scratch_roundtrip(f[0],codec,packed,last,out);
                std::vector<double> enc,dec,ratio;
                std::size_t smallest=bytes+limit,largest_seen=0;
                for(int i=0;i<repeats;++i){
                    auto& current=f[unsigned(i)%3];
                    auto start=Clock::now();const auto n=encode(codec,current.data.data(),bytes,packed.data(),limit);
                    enc.push_back(elapsed(start));require(n!=0,"Encode failed");
                    start=Clock::now();const bool okay=decode(codec,packed.data(),n,out);
                    dec.push_back(elapsed(start));require(okay && out==current.data,"Exact RGBA32F mismatch");
                    ratio.push_back(double(n)/bytes);smallest=std::min(smallest,n);largest_seen=std::max(largest_seen,n);
                }
                const auto probe=bounded_probe(f[0],codec,8.0);
                std::cout<<w<<','<<h<<','<<patterns[pattern]<<','<<codecs[codec]<<','<<bytes<<','
                         <<std::fixed<<std::setprecision(4)<<quantile(ratio,.5f)<<','<<smallest<<','<<largest_seen<<','
                         <<quantile(enc,.5f)<<','<<quantile(enc,.95f)<<','<<quantile(dec,.5f)<<','<<quantile(dec,.95f)<<','
                         <<probe.blocks<<','<<probe.ms<<','<<probe.timed_out<<','<<bytes+limit<<'\n';
            }
        }
        std::cout<<"# verified byte equality, bounded admission, scratch roundtrip and rejection witnesses; 4K excluded (132710400 B)\n";
    } catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
