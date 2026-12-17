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
    int width=0,height=0,scale=1;
    Rational fps{25};
    Time start{},length{};
    bool master=false;
    bool enabled=true;

    static std::uint32_t checksum(const std::vector<std::uint8_t>& data) {
        std::uint32_t value=2166136261u;
        for(auto c:data) value=(value^c)*16777619u;
        return value;
    }
    using Header=std::array<std::int64_t,12>;
    Header header(std::int64_t i) const {
        return {0x524d5001,width,height,scale,fps.numerator(),fps.denominator(),
                start.numerator(),start.denominator(),length.numerator(),length.denominator(),i,0};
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
        if(!use_bake(preview,enabled,c.composition_start==start && c.composition_length==length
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
inline Scene::Bake bake_reader(BakeMap entries,bool preview) {
    if(entries.empty()) return {};
    return [entries=std::move(entries),preview](const Clip& c,Time offset,int& w,int& h){
        auto it=entries.find(c.source_id);
        if(it!=entries.end()) return it->second.read(c,offset,preview,w,h);
        return std::vector<std::uint8_t>{};
    };
}
}
