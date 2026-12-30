// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "viewer_disk_policy.hpp"
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>
#include <fcntl.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <io.h>
#include <share.h>
#else
#include <sys/file.h>
#include <unistd.h>
#endif

namespace rv::disk {
using Spans=std::vector<std::pair<std::int64_t,std::int64_t>>;
using Current=std::function<bool()>;

// Leave room for the host. The filesystem may report an unknown value
// even when the query itself succeeded.
constexpr bool space_for_write(std::uintmax_t available,std::uint64_t size) noexcept {
    return available!=std::uintmax_t(-1) && fits(128ull<<20,size,available);
}

// Single idle-worker owner. A competing process gets a miss, never a wait.
// The on-disk index is the directory itself. Names sort by key then sample.
// Each file contains an exact copy of its canonical name, raw packed pixels
// and a checksum of both. A failed read only touches unpublished scratch.
class Store {
    using Index=std::int64_t;
    using Bytes=std::uint64_t;
    using Path=std::filesystem::path;
    using Stamp=std::filesystem::file_time_type;
    struct Close {void operator()(FILE* f) const {std::fclose(f);}};
    using File=std::unique_ptr<FILE,Close>;
    struct Item { Index first,after; Bytes size; Stamp age; };
    static constexpr size_t digits=19,keyEnd=5+64,start=keyEnd+1,stop=start+digits+1,
                            nameBytes=stop+digits+5,overhead=nameBytes+sizeof(Bytes);
    static constexpr Index maxFrame=1000000000000LL;
    static constexpr Bytes maxRecords=65536;
    std::map<std::string,Item> files;
    std::set<std::pair<Stamp,std::string>> ages;
    Path root;
    std::string prefix,probe;
    Bytes bytes=0,limit=0,used=0,generation=0;
    Bytes activeBytes=0,activeCount=0;
    std::uintmax_t available=0;
    Stamp modified{};
    Spans visible;
    bool scanned=false;
    void sampleSpace() {
        std::error_code ec;
        available=std::filesystem::space(root,ec).available;
        if(ec)available=0;
    }
    static bool validKey(const std::string& s) {
        return s.size()==64 && s.find_first_not_of("0123456789abcdef")==std::string::npos;
    }
    static std::string field(Index i) {
        auto n=std::to_string(i);
        return std::string(digits-n.size(),'0')+n;
    }
    static bool parse(const std::string& name,Item& item) {
        if(name.size()!=nameBytes || name.compare(0,5,"rmv1-") || !validKey(name.substr(5,64)) ||
           name[keyEnd]!='-' || name[stop-1]!='-' || name.compare(stop+digits,5,".rgba"))return false;
        auto number=[](const char* p,Index& i) {
            auto r=std::from_chars(p,p+digits,i);
            return *p!='-' && r.ec==std::errc{} && r.ptr==p+digits;
        };
        return number(name.data()+start,item.first) && number(name.data()+stop,item.after) &&
               item.first<item.after && item.after<=maxFrame;
    }
    static bool regular(const Path& path) {
        return std::filesystem::is_regular_file(std::filesystem::symlink_status(path)) &&
               std::filesystem::hard_link_count(path)==1;
    }
    enum class Access { lock, create, read };
    static File handle(const Path& path,Access mode) {
        File result;
        const bool read=mode==Access::read;
        const bool lock=mode==Access::lock;
#ifdef _WIN32
        const auto flags=_O_BINARY|_O_NOINHERIT|(read?_O_RDONLY:_O_CREAT|_O_RDWR|(lock?0:_O_EXCL));
        int fd=-1;
        if(_wsopen_s(&fd,path.c_str(),flags,_SH_DENYRW,_S_IREAD|_S_IWRITE))return result;
        result.reset(_fdopen(fd,read?"rb":"r+b"));
        if(!result)_close(fd);
#else
        const auto flags=O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK|(read?O_RDONLY:O_CREAT|O_RDWR|(lock?0:O_EXCL));
        const auto fd=::open(path.c_str(),flags,0600);
        if(fd<0)return result;
        if(!lock || !::flock(fd,LOCK_EX|LOCK_NB))result.reset(::fdopen(fd,read?"rb":"r+b"));
        if(!result)::close(fd);
#endif
        return result;
    }
    bool header(const std::string& name) const {
        const auto path=root/name;
        if(!regular(path) || std::filesystem::file_size(path)!=bytes+overhead)return false;
        auto f=handle(path,Access::read);
        if(!f)throw std::runtime_error("Busy disk cache");
        char data[nameBytes];
        return std::fread(data,1,nameBytes,f.get())==nameBytes && !std::memcmp(data,name.data(),nameBytes);
    }
    // Also rotate through the active headers. In-place damage does not
    // change directory mtime, and some filesystems have coarse timestamps.
    bool intact() {
        if(visible.empty())return true;
        auto it=files.upper_bound(probe);
        if(it==files.end() || it->first.compare(0,prefix.size(),prefix))it=files.lower_bound(prefix);
        probe=it->first;
        return header(probe);
    }
    void invalidate(){scanned=false;visible.clear();probe.clear();}
    void insert(const std::string& name,const Item& item) {
        files.emplace(name,item);
        ages.emplace(item.age,name);
        used+=item.size;
    }
    void refresh() {
        modified=std::filesystem::last_write_time(root);
        visible.clear();activeBytes=activeCount=0;
        for(auto it=files.lower_bound(prefix);it!=files.end() && it->first.compare(0,prefix.size(),prefix)==0;++it) {
            const auto& item=it->second;
            if(item.size!=bytes+overhead)continue;
            ++activeCount;activeBytes+=item.size;
            if(!visible.empty() && visible.back().second>=item.first)
                visible.back().second=std::max(visible.back().second,item.after);
            else visible.emplace_back(item.first,item.after);
        }
        scanned=true;
    }
    // Generation covers LRU touches too, which do not change directory mtime.
    // A dead process releases the lock and leaves at most one private staging file.
    File acquire(const Current& current) {
        namespace fs=std::filesystem;
        File none;
        if(root.empty() || !current())return none;
        if(!fs::is_directory(fs::symlink_status(root))){invalidate();return none;}
        const auto gate=root/"rmv1.lock";
        if(fs::exists(fs::symlink_status(gate)) && !regular(gate))return none;
        auto file=handle(gate,Access::lock);
        if(!file)return none;
        Bytes serial=0;
        if(std::fread(&serial,sizeof serial,1,file.get())!=1)serial=0;
        if(scanned && generation==serial && modified==fs::last_write_time(root) && intact())return file;
        invalidate();files.clear();ages.clear();used=0;
        generation=serial;
        std::vector<std::string> broken;
        for(const auto& entry:fs::directory_iterator(root)) {
            if(!current())return none;
            const auto name=entry.path().filename().u8string();
            if(name=="rmv1.pending" && regular(entry.path())) {
                fs::remove(entry.path());continue;
            }
            Item item{};
            if(!parse(name,item) || !regular(entry.path()))continue;
            item.size=entry.file_size();item.age=entry.last_write_time();
            if(item.size>(1ull<<32) || files.size()>=maxRecords)return none;
            insert(name,item);
            if(!name.compare(0,prefix.size(),prefix) && !header(name))broken.push_back(name);
        }
        if(!broken.empty()) {
            if(!begin(file))return none;
            for(const auto& name:broken)if(!current() || !erase(name))return none;
        }
        refresh();
        return file;
    }
    bool begin(const File& lock) {
        ++generation;
        scanned=false;
        return !std::fseek(lock.get(),0,SEEK_SET) &&
               std::fwrite(&generation,sizeof generation,1,lock.get())==1 && !std::fflush(lock.get());
    }
    bool erase(const std::string& name) {
        const auto path=root/name;
        if(std::filesystem::exists(std::filesystem::symlink_status(path)) &&
           (!regular(path) || !std::filesystem::remove(path)))return false;
        const auto pos=files.find(name);
        used-=pos->second.size;
        ages.erase({pos->second.age,name});
        files.erase(pos);
        return true;
    }
    bool prune(Bytes incoming,const Current& current) {
        while(incoming?(!fits(used,incoming,limit) || files.size()>=maxRecords):used>limit) {
            if(!current() || ages.empty() || !erase(ages.begin()->second))return false;
        }
        return true;
    }
    Stamp latest() const {
        auto now=Stamp::clock::now();
        if(!ages.empty() && now<=ages.rbegin()->first && ages.rbegin()->first<Stamp::max()-std::chrono::seconds(1))
            now=ages.rbegin()->first+std::chrono::milliseconds(1);
        return now;
    }
    // Non-cryptographic integrity check, in words to keep the idle cost low.
    static void checksum(Bytes& sum,const char* p,size_t size) {
        while(size) {
            Bytes part=0;
            const auto n=std::min(sizeof part,size);
            std::memcpy(&part,p,n);p+=n;size-=n;
            sum=(sum^part)*1099511628211ull;
        }
    }
    bool transfer(FILE* file,const std::string& name,void* dst,const void* src,const Current& current) const {
        char header[nameBytes];
        const bool same=src?std::fwrite(name.data(),1,nameBytes,file)==nameBytes:
            std::fread(header,1,nameBytes,file)==nameBytes && !std::memcmp(header,name.data(),nameBytes);
        if(!same)return false;
        Bytes sum=14695981039346656037ull;
        checksum(sum,name.data(),name.size());
        for(size_t i=0;i<bytes;) {
            if(!current())return false;
            const size_t n=std::min<Bytes>(128*1024,bytes-i);
            if(src) {
                const auto p=static_cast<const char*>(src)+i;
                if(std::fwrite(p,1,n,file)!=n)return false;
                checksum(sum,p,n);
            } else {
                auto p=static_cast<char*>(dst)+i;
                if(std::fread(p,1,n,file)!=n)return false;
                checksum(sum,p,n);
            }
            i+=n;
        }
        Bytes stored=0;
        const bool complete=src?std::fwrite(&sum,sizeof sum,1,file)==1 && !std::fflush(file):
            std::fread(&stored,sizeof stored,1,file)==1 && std::fgetc(file)==EOF;
        return admit(current(),same,src || sum==stored,complete && !std::ferror(file));
    }
public:
    const Spans& spans() const noexcept {return visible;}
    // Called under the RAM bank lock. Older keys are evictable by global
    // LRU, but cycling a full active key would repeatedly redraw its tail.
    bool spare() const noexcept {
        return scanned && activeCount<maxRecords && fits(activeBytes,bytes+overhead,limit) &&
               space_for_write(available,bytes+overhead);
    }
    bool open(const Path& dir,const std::string& key,Bytes budget,Bytes pixelBytes,const Current& current) noexcept {
        try {
            namespace fs=std::filesystem;
            if(dir.empty() || !validKey(key) || !budget || !pixelBytes || pixelBytes>(1ull<<32)-overhead || !current()) {
                root.clear();invalidate();return false;
            }
            auto wanted="rmv1-"+key+"-";
            if(root!=dir || prefix!=wanted || bytes!=pixelBytes)invalidate();
            root=dir;prefix=std::move(wanted);bytes=pixelBytes;limit=budget;
            if(!fs::exists(root))fs::create_directories(root);
            auto lock=acquire(current);
            if(lock && current()) {
                sampleSpace();
                if(used<=limit)return true;
                if(begin(lock) && prune(0,current)){refresh();return true;}
            }
        } catch(...) {}
        root.clear();invalidate();return false;
    }
    bool load(Index index,void* pixels,Index& after,const Current& current) noexcept {
        try {
            if(index<0 || index>=maxFrame || !pixels || !current())return false;
            auto lock=acquire(current);
            if(!lock)return false;
            const auto range=std::lower_bound(visible.begin(),visible.end(),index,
                [](const auto& span,Index i){return span.second<=i;});
            if(range==visible.end() || range->first>index)return false;
            auto it=files.upper_bound(prefix+field(index)+"~");
            while(it!=files.begin()) {
                --it;
                const auto& name=it->first;
                auto& item=it->second;
                if(name.compare(0,prefix.size(),prefix))break;
                if(item.after<=index || item.size!=bytes+overhead)continue;
                auto path=root/name;
                if(!regular(path)){invalidate();return false;}
                auto input=handle(path,Access::read);
                if(!input)return false;
                const auto valid=transfer(input.get(),name,pixels,nullptr,current);
                input.reset();
                if(!current())return false;
                if(!begin(lock)){invalidate();return false;}
                if(!valid){erase(name);refresh();return false;}
                const auto now=latest();
                std::filesystem::last_write_time(path,now);
                ages.erase({item.age,name});
                item.age=now;
                ages.emplace(now,name);
                scanned=true;
                if(!current())return false;
                after=item.after;return true;
            }
        } catch(...) {invalidate();}
        return false;
    }
    bool save(Index first,Index after,const void* pixels,const Current& current) noexcept {
        try {
            namespace fs=std::filesystem;
            const auto size=bytes+overhead;
            if(first<0 || first>=after || after>maxFrame || !pixels || !fits(0,size,limit) || !current())return false;
            auto lock=acquire(current);
            if(!lock)return false;
            const auto name=prefix+field(first)+"-"+field(after)+".rgba";
            if(files.count(name))return files.at(name).size==size;
            sampleSpace();
            if(!space_for_write(available,size) || !current())return false;
            const auto temp=root/"rmv1.pending";
            auto output=handle(temp,Access::create);
            if(!output)return false;
            struct Cleanup {
                const Path& path;
                ~Cleanup(){std::error_code ec;std::filesystem::remove(path,ec);}
            } cleanup{temp};
            const auto wrote=transfer(output.get(),name,nullptr,pixels,current);
            if(std::fclose(output.release()) || !wrote || !current())return false;
            const auto now=latest();
            fs::last_write_time(temp,now);
            const auto path=root/name;
            if(fs::exists(fs::symlink_status(path)) || !begin(lock) || !prune(size,current) || !current()) {
                refresh();return false;
            }
            fs::rename(temp,path);
            available-=size;
            insert(name,{first,after,size,now});
            refresh();return true;
        } catch(...) {invalidate();return false;}
    }
};
}
