// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/renderer.hpp"
#include "reamier/working.hpp"
#include <lz4.h>
#include "cache_codec.hpp"
#include <cstdio>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#endif
#include <deque>
#include <memory>
#include <algorithm>

namespace reamier::host {
// Worker-owned session cache. No file, codec or wait on the video callback.
class PreviewArchive {
    struct Block {
        preview_ram::Lease charge;
        double time;
        int w,h;
        bool compressed;
        std::uint64_t offset=0;
        std::size_t length=0;
        std::vector<char> bytes;
        bool zstd=false,canvas=false;
    };
    struct Close{ void operator()(FILE* f) const {std::fclose(f);} };
    std::unique_ptr<FILE,Close> file_;
    static FILE* temporary(){
#ifdef _WIN32
        wchar_t path[MAX_PATH+1]{},name[MAX_PATH+1]{};
        auto n=GetTempPathW(MAX_PATH,path);
        if(!n || n>=MAX_PATH || !GetTempFileNameW(path,L"RMC",0,name)) return nullptr;
        auto handle=CreateFileW(name,GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,
            FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE,nullptr);
        if(handle==INVALID_HANDLE_VALUE){ DeleteFileW(name); return nullptr; }
        auto fd=_open_osfhandle(reinterpret_cast<intptr_t>(handle),_O_BINARY|_O_RDWR);
        if(fd<0){ CloseHandle(handle); return nullptr; }
        auto file=_fdopen(fd,"w+b");
        if(!file) _close(fd);
        return file;
#else
        return std::tmpfile();
#endif
    }
    std::deque<Block> ram_,disk_;
    std::uint64_t epoch_=0,limit_=0,used_=0,capacity_=0,tail_=0;
    bool compress_=false;
    std::shared_ptr<preview_ram::Quota> quota_;
    preview_ram::Lease scratch(std::uint64_t bytes) {
        return preview_ram::Lease::take(quota_,preview_ram::Tier::scratch,bytes);
    }
    bool seek(std::uint64_t pos){
#ifdef _WIN32
        return !_fseeki64(file_.get(),static_cast<__int64>(pos),SEEK_SET);
#else
        return !fseeko(file_.get(),static_cast<off_t>(pos),SEEK_SET);
#endif
    }
    void spill(Block block){
        if(!capacity_) return;
        if(compress_){
            const auto n=std::size_t(block.w)*block.h*4;
            const auto bound=ZSTD_compressBound(n);
            auto temporary=scratch(n+bound);
            if(!quota_ || temporary){
                Bytes raw(n);
                if(block.compressed){
                    if(LZ4_decompress_safe(block.bytes.data(),reinterpret_cast<char*>(raw.data()),
                                           int(block.length),int(raw.size()))!=int(raw.size())) return;
                } else std::copy(block.bytes.begin(),block.bytes.end(),raw.begin());
                auto encoded=pack_cache(raw);
                if(encoded.size()<block.length){
                    // A smaller assignment reuses the existing vector capacity.
                    block.bytes.assign(encoded.begin(),encoded.end());
                    block.length=encoded.size();block.compressed=block.zstd=true;
                }
            }
        }
        if(block.length>capacity_) return;
        if(!file_) file_.reset(temporary());
        if(!file_) return;
        if(!preview_admission(tail_,block.length,capacity_)) tail_=0;
        const auto end=tail_+block.length;
        disk_.erase(std::remove_if(disk_.begin(),disk_.end(),[&](const Block& old){
            return old.offset<end && old.offset+old.length>tail_;
        }),disk_.end());
        if(!seek(tail_) || std::fwrite(block.bytes.data(),1,block.length,file_.get())!=block.length){
            disk_.clear(); file_.reset(); tail_=0; return;
        }
        block.offset=tail_; tail_=end;
        std::vector<char>().swap(block.bytes);
        block.charge.reset();
        disk_.push_back(std::move(block));
        if(disk_.size()>65536) disk_.pop_front();
    }
public:
    std::uint64_t used() const {return used_;}
    std::uint64_t epoch() const {return epoch_;}
    void reset(std::uint64_t epoch,std::uint64_t ram,std::uint64_t disk,bool compress,
               std::shared_ptr<preview_ram::Quota> quota={}){
        ram_.clear(); disk_.clear(); file_.reset();
        used_=tail_=0; epoch_=epoch; limit_=ram; capacity_=disk; compress_=compress; quota_=std::move(quota);
    }
    void store(double t,const Frame& f,const std::vector<unsigned>* canvas=nullptr){
        // CPU canvases are window RGB words. Never replay those bytes as
        // display-referred GPU RGBA8, even if their dimensions match.
        const auto size_bytes=canvas?canvas->size()*sizeof(unsigned):f.rgba.size();
        if((!limit_ && !capacity_) || f.width<=0 || f.height<=0 || size_bytes>LZ4_MAX_INPUT_SIZE ||
           size_bytes!=std::uint64_t(f.width)*f.height*4) return;
        const auto* data=canvas?reinterpret_cast<const char*>(canvas->data()):
                                reinterpret_cast<const char*>(f.rgba.data());
        const int n=int(size_bytes);
        Block block{{},t,f.width,f.height,false,0,0,{},false,canvas!=nullptr};
        if(quota_ && quota_->pressured())return;
        if(compress_){
            const auto bound=LZ4_compressBound(n);
            auto temporary=scratch(bound);
            if(!quota_ || temporary){
                std::vector<char> buffer(bound);
                int size=LZ4_compress_default(data,buffer.data(),n,int(buffer.size()));
                if(size>0 && size<n-n/8){
                    block.charge=scratch(size);
                    if(!quota_ || block.charge){
                        block.bytes.assign(buffer.begin(),buffer.begin()+size);
                        block.compressed=true;
                    }
                }
            }
        }
        if(!block.compressed){
            block.charge=scratch(n);
            if(quota_ && !block.charge)return;
            block.bytes.assign(data,data+n);
        }
        if(quota_ && !block.charge.resize(block.bytes.capacity()))return;
        block.length=block.bytes.size();
        const auto size=quota_?block.bytes.capacity():block.length;
        if(size>limit_){spill(std::move(block));return;}
        const auto evict=[&]{
            Block old=std::move(ram_.front());ram_.pop_front();
            used_-=quota_?old.bytes.capacity():old.length;
            spill(std::move(old));
        };
        while(!ram_.empty() && (ram_.size()>=8192 || !preview_admission(used_,size,limit_)))evict();
        if(quota_){
            // First preserve already-existing pressure reservations. The
            // worker may yield only its own evictable cold entries.
            while(!block.charge.move_to(preview_ram::Tier::history)){
                if(ram_.empty()){spill(std::move(block));return;}
                evict();
            }
        }
        ram_.push_back(std::move(block)); used_+=size;
    }
    std::shared_ptr<const Frame> load(std::uint64_t epoch,double t,preview_ram::Lease* delivery=nullptr,
                                      bool allow_disk=true,bool canvas=false){
        if(quota_ && quota_->pressured())return {};
        for(auto* level:{&ram_,&disk_}) if(allow_disk || level!=&disk_) for(auto it=level->rbegin();it!=level->rend();++it){
            const auto& b=*it;
            if(b.canvas!=canvas)continue;
            auto n=std::size_t(b.w)*b.h*4;
            if(!archive_hit(true,epoch==epoch_,b.time==t,n<=LZ4_MAX_INPUT_SIZE && (b.compressed || n==b.length))) continue;
            auto output=scratch(n);
            auto input=level==&disk_?scratch(b.length):preview_ram::Lease{};
            if(quota_ && (!output || (level==&disk_ && !input)))return {};
            std::vector<char> temp;
            const char* data=b.bytes.data();
            if(level==&disk_){
                temp.resize(b.length);
                if(quota_ && !input.resize(temp.capacity()))return {};
                if(!file_ || !seek(b.offset) || std::fread(temp.data(),1,b.length,file_.get())!=b.length) return {};
                data=temp.data();
            }
            auto f=std::make_shared<Frame>();
            f->width=b.w; f->height=b.h; f->rgba.resize(n);
            if(quota_ && !output.resize(f->rgba.capacity()))return {};
            if(b.zstd){
                if(!unpack_cache(f->rgba,data,b.length)) return {};
            } else if(b.compressed){
                if(LZ4_decompress_safe(data,reinterpret_cast<char*>(f->rgba.data()),int(b.length),int(n))!=int(n)) return {};
            } else std::copy_n(data,n,f->rgba.begin());
            if(delivery){*delivery=std::move(output);return f;}
            return preview_ram::pin(std::shared_ptr<const Frame>(std::move(f)),std::move(output));
        }
        return {};
    }
};
}
