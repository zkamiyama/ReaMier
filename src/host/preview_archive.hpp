// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/renderer.hpp"
#include "reamier/working.hpp"
#include <lz4.h>
#include "cache_codec.hpp"
#include "cache_location.hpp"
#include <deque>
#include <memory>
#include <algorithm>

namespace reamier::host {
// Worker-owned session cache. No file, codec or wait on the video callback.
class PreviewArchive {
    struct Block {
        double time;
        int w,h;
        bool compressed;
        std::uint64_t offset=0;
        std::size_t length=0;
        std::vector<char> bytes;
        bool zstd=false;
    };
    struct Close{ void operator()(FILE* f) const {std::fclose(f);} };
    std::unique_ptr<FILE,Close> file_;
    std::string directory_;
    FILE* temporary() const {
        if(directory_.empty()) return std::tmpfile();
        const auto path=storage::fs::u8path(directory_);
        std::error_code ec;
        const auto before=storage::fs::symlink_status(path,ec);
        if(!ec && storage::fs::is_symlink(before)) return nullptr;
        storage::fs::create_directories(path,ec);
        if(ec) return nullptr;
        return storage::open_temporary(path);
    }
    std::deque<Block> ram_,disk_;
    std::uint64_t epoch_=0,limit_=0,used_=0,capacity_=0,tail_=0;
    bool compress_=false;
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
            Bytes raw(std::size_t(block.w)*block.h*4);
            if(block.compressed){
                if(LZ4_decompress_safe(block.bytes.data(),reinterpret_cast<char*>(raw.data()),
                                       int(block.length),int(raw.size()))!=int(raw.size())) return;
            } else std::copy(block.bytes.begin(),block.bytes.end(),raw.begin());
            auto encoded=pack_cache(raw);
            if(encoded.size()<block.length){
                block.bytes.assign(encoded.begin(),encoded.end());
                block.length=encoded.size(); block.compressed=block.zstd=true;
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
        disk_.push_back(std::move(block));
        if(disk_.size()>65536) disk_.pop_front();
    }
public:
    std::uint64_t used() const {return used_;}
    std::uint64_t epoch() const {return epoch_;}
    void reset(std::uint64_t epoch,std::uint64_t ram,std::uint64_t disk,bool compress,std::string directory={}){
        ram_.clear(); disk_.clear(); file_.reset();
        used_=tail_=0; epoch_=epoch; limit_=ram; capacity_=disk; compress_=compress; directory_=std::move(directory);
    }
    void store(double t,const Frame& f){
        if((!limit_ && !capacity_) || f.rgba.empty() || f.rgba.size()>LZ4_MAX_INPUT_SIZE) return;
        const auto* data=reinterpret_cast<const char*>(f.rgba.data());
        const int n=int(f.rgba.size());
        Block block{t,f.width,f.height,false,0,0,{}};
        if(compress_){
            std::vector<char> buffer(LZ4_compressBound(n));
            int size=LZ4_compress_default(data,buffer.data(),n,int(buffer.size()));
            if(size>0 && size<n-n/8){
                block.bytes.assign(buffer.begin(),buffer.begin()+size);
                block.compressed=true;
            }
        }
        if(!block.compressed) block.bytes.assign(data,data+n);
        block.length=block.bytes.size();
        if(block.length>limit_){spill(std::move(block));return;}
        while(!ram_.empty() && (ram_.size()>=8192 || !preview_admission(used_,block.length,limit_))){
            Block old=std::move(ram_.front()); ram_.pop_front();
            used_-=old.length;
            spill(std::move(old));
        }
        ram_.push_back(std::move(block)); used_+=ram_.back().length;
    }
    std::shared_ptr<const Frame> load(std::uint64_t epoch,double t){
        for(auto* level:{&ram_,&disk_}) for(auto it=level->rbegin();it!=level->rend();++it){
            const auto& b=*it;
            auto n=std::size_t(b.w)*b.h*4;
            if(!archive_hit(true,epoch==epoch_,b.time==t,n<=LZ4_MAX_INPUT_SIZE && (b.compressed || n==b.length))) continue;
            std::vector<char> temp;
            const char* data=b.bytes.data();
            if(level==&disk_){
                temp.resize(b.length);
                if(!file_ || !seek(b.offset) || std::fread(temp.data(),1,b.length,file_.get())!=b.length) return {};
                data=temp.data();
            }
            auto f=std::make_shared<Frame>();
            f->width=b.w; f->height=b.h; f->rgba.resize(n);
            if(b.zstd){
                if(!unpack_cache(f->rgba,data,b.length)) return {};
            } else if(b.compressed){
                if(LZ4_decompress_safe(data,reinterpret_cast<char*>(f->rgba.data()),int(b.length),int(n))!=int(n)) return {};
            } else std::copy_n(data,n,f->rgba.begin());
            return f;
        }
        return {};
    }
};
}
