// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "runtime.hpp"
#include <lz4.h>
#include "cache_codec.hpp"
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#ifdef REAMIER_PROXY_EXR
#include <OpenEXR/ImfHeader.h>
#include <OpenEXR/ImfCompression.h>
#include <OpenEXR/ImfOutputFile.h>
#include <OpenEXR/ImfInputFile.h>
#include <OpenEXR/ImfFrameBuffer.h>
#include <OpenEXR/ImfChannelList.h>
#include <OpenEXR/ImfStringAttribute.h>
#include <Imath/half.h>
#endif

namespace reamier::host {
inline Frame shrink_bake(const Frame& f,int s) {
    if(s!=1 && s!=2 && s!=4) throw std::invalid_argument("Invalid proxy scale");
    Frame out; out.width=(f.width+s-1)/s; out.height=(f.height+s-1)/s;
    out.rgba.resize(std::size_t(out.width)*out.height*4);
    for(int y=0;y<f.height;y+=s) for(int x=0;x<f.width;x+=s) {
        int sum[4]={},n=0;
        for(int j=y;j<std::min(y+s,f.height);++j) for(int i=x;i<std::min(x+s,f.width);++i) {
            ++n;
            for(int k=0;k<4;++k) sum[k]+=f.rgba[(std::size_t(j)*f.width+i)*4+k];
        }
        for(int k=0;k<4;++k) out.rgba[(std::size_t(y/s)*out.width+x/s)*4+k]=static_cast<std::uint8_t>((sum[k]+n/2)/n);
    }
    return out;
}
struct CompBake {
    std::filesystem::path folder;
    int width=0,height=0,scale=1,depth=1,space=1;
    bool high() const {return proxy_bits(depth,space)!=8;}
    Rational fps{25};
    Time start{},length{};
    bool master=false;
    bool enabled=true;

    static std::uint32_t checksum(const std::vector<std::uint8_t>& data) {
        std::uint32_t value=2166136261u;
        for(auto c:data) value=(value^c)*16777619u;
        return value;
    }
    static std::string pixel_hash(const std::vector<float>& pixels,bool fp16) {
        std::uint64_t hash=14695981039346656037ULL;
        for(float f:pixels) {
            if(fp16) f=sample_depth(f,3);
            std::uint32_t bits;
            std::memcpy(&bits,&f,sizeof(bits));
            hash=(hash^bits)*1099511628211ULL;
        }
        return std::to_string(hash);
    }
    using Header=std::array<std::int64_t,12>;
    Header header(std::int64_t i) const {
        return {0x524d5001,width,height,scale,fps.numerator(),fps.denominator(),
                start.numerator(),start.denominator(),length.numerator(),length.denominator(),i,0};
    }
    auto exr_path(std::int64_t i) const {return folder/(std::to_string(i)+".exr");}
    std::string identity(std::int64_t i) const {
        std::string key=std::to_string(depth)+"/"+std::to_string(space);
        for(auto n:header(i)) key+="/"+std::to_string(n);
        return key;
    }
    void write_float(std::int64_t i,const std::vector<float>& input,int w,int h) const {
#ifdef REAMIER_PROXY_EXR
        if(!high() || space<1 || space>4 || !canvas_fits(w,h,true) || input.size()!=std::size_t(w)*h*4 ||
           (scale!=1 && scale!=2 && scale!=4) || (w+scale-1)/scale!=width || (h+scale-1)/scale!=height)
            throw std::invalid_argument("Invalid working frame");
        std::vector<float> downsampled;
        if(scale!=1){
            downsampled.resize(std::size_t(width)*height*4);
            for(int y=0;y<h;y+=scale) for(int x=0;x<w;x+=scale){
                auto dst=downsampled.data()+(std::size_t(y/scale)*width+x/scale)*4;
                int n=0;
                for(int j=y;j<std::min(y+scale,h);++j) for(int k=x;k<std::min(x+scale,w);++k){
                    auto src=input.data()+(std::size_t(j)*w+k)*4;
                    for(int c=0;c<4;++c) dst[c]+=src[c];
                    ++n;
                }
                for(int c=0;c<4;++c) dst[c]/=float(n);
            }
        }
        const auto& data=scale==1?input:downsampled;
        bool fp16=depth==3;
        std::vector<Imath::half> halves;
        if(fp16) {
            halves.reserve(data.size());
            for(float v:data) halves.emplace_back(sample_depth(v,3));
        }
        auto type=fp16?Imf::HALF:Imf::FLOAT;
        auto size=fp16?sizeof(Imath::half):sizeof(float);
        auto ptr=fp16?reinterpret_cast<char*>(halves.data()):reinterpret_cast<char*>(const_cast<float*>(data.data()));
        Imf::Header hdr(width,height);
        hdr.compression()=Imf::ZIP_COMPRESSION;
        hdr.insert("reamierFrame",Imf::StringAttribute(identity(i)));
        hdr.insert("reamierSpace",Imf::StringAttribute(spaces[space]));
        hdr.insert("reamierHash",Imf::StringAttribute(pixel_hash(data,fp16)));
        Imf::FrameBuffer buffer;
        for(int c=0;c<4;++c){
            std::string name(1,"RGBA"[c]);
            hdr.channels().insert(name,Imf::Channel(type));
            buffer.insert(name,Imf::Slice(type,ptr+c*size,4*size,4*size*width));
        }
        Imf::OutputFile out(exr_path(i).string().c_str(),hdr);
        out.setFrameBuffer(buffer);
        out.writePixels(height);
#else
        (void)i;(void)input;(void)w;(void)h;
        throw std::runtime_error("OpenEXR is required for working-space proxies");
#endif
    }
    std::vector<float> load_float(std::int64_t i) const {
#ifdef REAMIER_PROXY_EXR
        try{
            if(!high() || width<1 || height<1 || space<1 || space>4 ||
               !canvas_fits(width,height,true)) return {};
            Imf::InputFile file(exr_path(i).string().c_str());
            auto& hdr=file.header();
            auto box=hdr.dataWindow();
            if(box.min.x || box.min.y || box.max.x!=width-1 || box.max.y!=height-1 ||
                hdr.typedAttribute<Imf::StringAttribute>("reamierFrame").value()!=identity(i)) return {};
            std::vector<float> data(std::size_t(width)*height*4);
            Imf::FrameBuffer buffer;
            for(int c=0;c<4;++c){
                std::string name(1,"RGBA"[c]);
                auto ch=hdr.channels().findChannel(name);
                if(!ch || ch->type!=(depth==3?Imf::HALF:Imf::FLOAT)) return {};
                buffer.insert(name,Imf::Slice(Imf::FLOAT,reinterpret_cast<char*>(data.data()+c),16,16ULL*width));
            }
            file.setFrameBuffer(buffer);
            file.readPixels(0,height-1);
            if(!exact_proxy(hdr.typedAttribute<Imf::StringAttribute>("reamierSpace").value()==spaces[space],
                            file.isComplete(),hdr.compression()==Imf::ZIP_COMPRESSION,
                            hdr.typedAttribute<Imf::StringAttribute>("reamierHash").value()==pixel_hash(data,depth==3)))
                return {};
            return data;
        }catch(const std::exception&){return {};}
#else
        (void)i;return {};
#endif
    }
    auto path(std::int64_t i) const { return folder/(std::to_string(i)+".rmp"); }
    void write(std::int64_t i,const Frame& f) const {
        if(width<=0 || height<=0 || f.width!=width || f.height!=height ||
           f.rgba.size()!=std::size_t(width)*height*4 || f.rgba.size()>LZ4_MAX_INPUT_SIZE)
            throw std::runtime_error("Invalid composition proxy frame");
        auto encoded=pack_cache(f.rgba);
        auto h=header(i);
        h[0]=0x524d5002;
        if(i%12 && f.rgba.size()<=32ULL*1024*1024){
            auto base=load(i-i%12);
            if(!base.empty()){
                auto delta=pack_cache(f.rgba,&base);
                if(delta.size()<encoded.size()-encoded.size()/8){
                    encoded=std::move(delta); h[0]=0x524d5003;
                }
            }
        }
        if(encoded.size()>=f.rgba.size()){ encoded=f.rgba; h[0]=0x524d5004; }
        if(encoded.size()>LZ4_MAX_INPUT_SIZE) throw std::runtime_error("Oversized proxy");
        h.back()=checksum(f.rgba);
        std::ofstream out(path(i),std::ios::binary);
        out.write(reinterpret_cast<const char*>(h.data()),sizeof h);
        out.write(reinterpret_cast<const char*>(encoded.data()),std::streamsize(encoded.size()));
        out.close();
        if(!out) throw std::runtime_error("Cannot write composition proxy");
    }
    std::vector<std::uint8_t> read(const Clip& c,Time offset,bool preview,int& w,int& h) const {
        if(high() || !use_bake(preview,enabled,c.composition_start==start && c.composition_length==length
                         && offset>=Time{} && offset<length,scale==1,master)) return {};
        auto i=(offset*fps).floor();
        if(!preview && frame_time(i,fps)!=offset) return {};
        auto result=load(i);
        if(result.empty()) return {};
        for(std::size_t j=0;j<result.size();j+=4) {
            int a=result[j+3];
            if(a && a!=255) for(int k=0;k<3;++k)
                result[j+k]=static_cast<std::uint8_t>(std::min(255,(result[j+k]*255+a/2)/a));
        }
        w=width; h=height;
        return result;
    }
    Bytes load(std::int64_t i) const {
        auto bytes=std::int64_t(width)*height*4;
        if(width<=0 || height<=0 || bytes<=0 || bytes>LZ4_MAX_INPUT_SIZE) return {};
        std::ifstream in(path(i),std::ios::binary|std::ios::ate);
        if(!in) return {};
        auto count=std::streamoff(in.tellg())-std::streamoff(sizeof(Header));
        if(count<=0 || count>LZ4_compressBound(int(bytes))) return {};
        Header got{};
        in.seekg(0);
        in.read(reinterpret_cast<char*>(got.data()),sizeof got);
        auto expected=header(i);
        if(got[0]<0x524d5001 || got[0]>0x524d5004) return {};
        expected[0]=got[0];
        expected.back()=got.back();
        if(!in || got!=expected) return {};
        std::vector<char> buffer(static_cast<std::size_t>(count));
        if(!in.read(buffer.data(),count)) return {};
        std::vector<std::uint8_t> result(static_cast<std::size_t>(bytes));
        if(got[0]==0x524d5001){
            if(LZ4_decompress_safe(buffer.data(),reinterpret_cast<char*>(result.data()),int(count),int(bytes))!=bytes) return {};
        } else if(got[0]==0x524d5004){
            if(count!=bytes) return {};
            std::copy(buffer.begin(),buffer.end(),result.begin());
        } else {
            Bytes base;
            if(got[0]==0x524d5003){
                if(i%12==0) return {};
                base=load(i-i%12);
                if(base.empty()) return {};
            }
            if(!unpack_cache(result,buffer.data(),buffer.size(),base.empty()?nullptr:&base)) return {};
        }
        if(checksum(result)!=got.back()) return {};
        return result;
    }
};
using BakeMap=std::map<std::string,CompBake>;
inline Scene::FloatBake float_reader(BakeMap entries,bool preview){
    if(entries.empty()) return {};
    return [entries=std::move(entries),preview](const Clip& c,Time offset,int& w,int& h)->std::vector<float>{
        auto it=entries.find(c.source_id);
        if(it==entries.end()) return {};
        auto& b=it->second;
        if(!b.high() || !use_bake(preview,b.enabled,c.composition_start==b.start && c.composition_length==b.length &&
            offset>=Time{} && offset<b.length,b.scale==1,b.master)) return {};
        auto i=(offset*b.fps).floor();
        if(!preview && frame_time(i,b.fps)!=offset) return {};
        auto p=b.load_float(i);
        if(!p.empty()){w=b.width;h=b.height;}
        return p;
    };
}
inline Scene::Bake bake_reader(BakeMap entries,bool preview) {
    if(entries.empty()) return {};
    return [entries=std::move(entries),preview](const Clip& c,Time offset,int& w,int& h){
        auto it=entries.find(c.source_id);
        if(it!=entries.end()) return it->second.read(c,offset,preview,w,h);
        return std::vector<std::uint8_t>{};
    };
}
}
