// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone Phase 12b experiment. Not connected to ReaMier or REAPER.
#pragma once
#include "reamier/preview_ram_quota.hpp"
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <io.h>
#else
#include <unistd.h>
#ifdef __linux__
#include <sys/resource.h>
#endif
#endif

namespace viewer_disk_experiment {
using namespace reamier::preview_ram;
inline constexpr std::uint64_t max_frame=32*MiB,max_disk=128*MiB;
inline constexpr unsigned max_records=4,header_bytes=48;
using Bytes=std::vector<std::uint8_t>;
struct Key {
    std::uint64_t epoch=0, frame=0, scope=0;
    std::uint32_t w=0,h=0;
    bool operator==(const Key& b) const noexcept {
        return epoch==b.epoch && frame==b.frame && scope==b.scope && w==b.w && h==b.h;
    }
    std::uint64_t bytes() const noexcept {
        if(!w || !h || w>8192 || h>8192)return 0;
        const auto size=16ULL*w*h;
        return size<=max_frame?size:0;
    }
};
struct Blob;
using Picture=std::shared_ptr<const Blob>;
struct Blob {
    const std::shared_ptr<const Quota> account;
    Lease lease;
    Bytes pixels;
private:
    Blob(std::shared_ptr<const Quota> o,Lease l,Bytes v):account(std::move(o)),lease(std::move(l)),pixels(std::move(v)){}
    friend class History;
    friend Picture clone(const std::shared_ptr<Quota>&,const std::uint8_t*,std::size_t);
};
// Call only on a bounded auxiliary owner with a completed immutable source.
inline Picture clone(const std::shared_ptr<Quota>& quota,const std::uint8_t* bytes,std::size_t n){
    if(!bytes || !n || n>max_frame || !quota)return {};
    auto lease=Lease::take(quota,Tier::history,n);
    if(!lease)return {};
    Bytes copy(bytes,bytes+n);
    if(!lease.resize(copy.capacity()))return {};
    return Picture(new Blob(quota,std::move(lease),std::move(copy)));
}
inline std::uint32_t crc(const Bytes& p) noexcept {
    static constexpr auto table=[]{
        std::array<std::uint32_t,256> t{};
        for(unsigned x=0;x<t.size();++x){auto v=x;for(unsigned i=0;i<8;++i)v=(v>>1)^((v&1)?0xedb88320U:0U);t[x]=v;}
        return t;
    }();
    std::uint32_t v=~0U;
    for(auto b:p)v=table[(v^b)&255U]^(v>>8);
    return ~v;
}
inline void pack(std::array<std::uint8_t,header_bytes>& h,unsigned i,std::uint64_t n) noexcept {
    for(unsigned j=0;j<8;++j)h[i+j]=std::uint8_t(n>>(j*8));
}
inline auto header(Key k,std::uint32_t checksum) noexcept {
    std::array<std::uint8_t,header_bytes> h{};
    pack(h,0,0x315741524d414552ULL);pack(h,8,k.epoch);pack(h,16,k.scope);pack(h,24,k.frame);
    pack(h,32,std::uint64_t(k.w)<<32|k.h);pack(h,40,std::uint64_t(k.bytes())<<32|checksum);
    return h;
}
class History {
    struct Close {void operator()(std::FILE* f) const noexcept {std::fclose(f);}};
    using Record=std::unique_ptr<std::FILE,Close>;
    struct Entry {Key key;Record file;std::uint64_t bytes;};
    enum class Operation { capture,request, fault };
public:
    enum class Damage { truncate,flip,missing };
    struct Stats {std::uint64_t opened,written,read,corrupt,evicted,bytes;bool low_priority;};
private:
    struct Job {Operation op;Key key;Picture picture;Damage fault=Damage::missing;};
    const std::shared_ptr<Quota> quota_;
    const std::uint64_t limit_;
    std::atomic<std::uint64_t> epoch_{1}, scope_{0}, opened_{},written_{},read_{},corrupt_{},evicted_{},files_{};
    std::atomic<bool> playing_{},pressure_{},shutdown_{},test_hold_{},test_running_{},low_priority_{};
    std::mutex mailbox_;
    std::condition_variable wake_;
    std::optional<Job> pending_;
    std::optional<std::pair<Key,Picture>> ready_;
    bool busy_=false;
    std::thread worker_;
    std::vector<Entry> entries_; // used exclusively by disk worker

    bool valid(const Key& k) const noexcept {
        return limit_ && k.epoch && k.scope && k.bytes() && k.bytes()+header_bytes<=limit_ &&
            k.scope==scope_.load(std::memory_order_acquire) && k.epoch==epoch_.load(std::memory_order_acquire) &&
            !playing_.load(std::memory_order_acquire) && !pressure_.load(std::memory_order_acquire) &&
            !shutdown_.load(std::memory_order_acquire) && !quota_->pressured() &&
            quota_->used(Tier::history)<=quota_->limit(Tier::history);
    }
    bool post(Job&& j) {
        if(!valid(j.key))return false;
        std::unique_lock<std::mutex> lock(mailbox_,std::try_to_lock);
        if(!lock.owns_lock() || !valid(j.key) || busy_ || pending_)return false;
        pending_=std::move(j);
        wake_.notify_one();
        return true;
    }
    void remove(std::size_t p) noexcept {
        auto bytes=entries_[p].bytes;
        entries_.erase(entries_.begin()+p); // descriptor closes before credit
        files_.fetch_sub(bytes,std::memory_order_release);
        ++evicted_;
    }
    void purge() noexcept {while(!entries_.empty())remove(entries_.size()-1);}
    std::size_t find(Key k) const noexcept {
        for(std::size_t i=0;i<entries_.size();++i)if(entries_[i].key==k)return i;
        return entries_.size();
    }
    void write(Job& j) {
        const auto n=j.key.bytes();
        const auto file_size=header_bytes+n;
        if(!j.picture || j.picture->pixels.size()!=n || !j.picture->lease || file_size>limit_ ||
           find(j.key)!=entries_.size())return;
        // Do not borrow or reclaim a user path. tmpfile returns an exclusive,
        // anonymous/delete-on-close file on the tested OS.
        while(entries_.size()>=max_records || files_.load()>limit_-file_size)remove(0);
        if(!valid(j.key))return;
        Record file(std::tmpfile());if(!file)return;
        ++opened_;
        // Count the full reserved record before it can grow, including header.
        // There is at most one writer and no external lease on these files.
        files_+=file_size;
        struct Pending {
            std::atomic<std::uint64_t>& used;std::uint64_t bytes;
            ~Pending(){if(bytes)used.fetch_sub(bytes,std::memory_order_release);}
        } pending{files_,file_size};
        const auto& pixels=j.picture->pixels;
        const auto h=header(j.key,crc(pixels));
        if(valid(j.key) && std::fwrite(h.data(),1,h.size(),file.get())==h.size() &&
           std::fwrite(pixels.data(),1,pixels.size(),file.get())==pixels.size() &&
           std::fflush(file.get())==0 && std::ftell(file.get())==long(file_size) && valid(j.key)) {
            entries_.push_back({j.key,std::move(file),file_size});
            pending.bytes=0;++written_;
        } else file.reset(); // before the pending credit returns
    }
    Picture restored(Job& j) {
        const auto index=find(j.key);
        if(index==entries_.size())return {};
        auto& e=entries_[index];
        const auto n=j.key.bytes();
        auto token=Lease::take(quota_,Tier::history,n);
        if(!token)return {};
        Bytes pixels(n);
        if(!token.resize(pixels.capacity()) || !valid(j.key))return {};
        std::array<std::uint8_t,header_bytes> stored{};
        std::clearerr(e.file.get());
        if(std::fseek(e.file.get(),0,SEEK_SET) || std::fread(stored.data(),1,stored.size(),e.file.get())!=stored.size() ||
           std::fread(pixels.data(),1,pixels.size(),e.file.get())!=pixels.size() || std::fgetc(e.file.get())!=EOF ||
           std::ferror(e.file.get()) || stored!=header(j.key,crc(pixels))) {
            ++corrupt_;remove(index);return {};
        }
        if(!valid(j.key))return {};
        ++read_;
        return Picture(new Blob(quota_,std::move(token),std::move(pixels)));
    }
    void fault(Job& j) noexcept {
        const auto i=find(j.key);if(i==entries_.size())return;
        auto* f=entries_[i].file.get();
        if(j.fault==Damage::missing) {remove(i);return;}
        if(j.fault==Damage::flip) {
            if(!std::fseek(f,header_bytes+ j.key.bytes()/2,SEEK_SET)){
                const auto byte=std::fgetc(f);
                if(byte!=EOF && !std::fseek(f,-1,SEEK_CUR)){std::fputc(byte^32,f);std::fflush(f);}
            }
            return;
        }
#ifdef _WIN32
        (void)_chsize_s(_fileno(f),header_bytes+7);
#else
        (void)::ftruncate(::fileno(f),header_bytes+7);
#endif
        // Account conservatively until corruption is observed and reclaimed.
    }
    static bool prioritize() noexcept {
#ifdef _WIN32
        return SetThreadPriority(GetCurrentThread(),THREAD_MODE_BACKGROUND_BEGIN)!=0;
#elif defined(__linux__)
        const auto priority=getpriority(PRIO_PROCESS,0);
        return priority>=10 || setpriority(PRIO_PROCESS,0,10)==0;
#else
        return false; // don't silently assert this worker is lower priority
#endif
    }
    void run() noexcept {
        low_priority_=prioritize();
        if(!low_priority_) { shutdown_=true;return; }
        std::uint64_t handled=0;
        try {
            entries_.reserve(max_records);
            while(!shutdown_) {
                std::optional<Job> job;
                const auto epoch=epoch_.load(std::memory_order_acquire);
                if(epoch!=handled) {
                    purge();handled=epoch;
                    std::lock_guard<std::mutex> lock(mailbox_);
                    if(ready_ && ready_->first.epoch!=handled)ready_.reset();
                    if(pending_ && pending_->key.epoch!=handled)pending_.reset();
                }
                {
                    std::unique_lock<std::mutex> lock(mailbox_);
                    wake_.wait_for(lock,std::chrono::milliseconds(10),[&]{return shutdown_ || pending_ || epoch_.load()!=handled;});
                    if(shutdown_)break;
                    if(epoch_.load()!=handled || !pending_)continue;
                    job=std::exchange(pending_,std::nullopt);busy_=true;
                }
                Picture image;
                if(job && valid(job->key)) {
                    test_running_=true;
                    while(test_hold_ && valid(job->key))std::this_thread::sleep_for(std::chrono::milliseconds(1));
                    if(valid(job->key)) {
                        if(job->op==Operation::capture)write(*job);
                        else if(job->op==Operation::request)image=restored(*job);
                        else fault(*job);
                    }
                    test_running_=false;
                }
                {
                    std::unique_lock<std::mutex> lock(mailbox_);
                    if(image && valid(job->key))ready_.emplace(job->key,std::move(image));
                    busy_=false;
                }
            }
        }catch(...){shutdown_=true;test_running_=false;}
        purge();
        std::lock_guard<std::mutex> lock(mailbox_);ready_.reset();pending_.reset();busy_=false;
    }
public:
    explicit History(bool enabled=false,std::uint64_t bytes=0,std::shared_ptr<Quota> quota={})
        :quota_(std::move(quota)),limit_(enabled && quota_?std::min(bytes,max_disk):0){
        if(limit_)worker_=std::thread([this]{run();});
    }
    History(const History&)=delete;
    // This joins an ordinary non-cancellable OS I/O call. Standalone test
    // process only. Not acceptable as a product Viewer/UI unload policy.
    ~History(){shutdown_=true;wake_.notify_one();if(worker_.joinable())worker_.join();}
    Stats stats() const noexcept {return {opened_,written_,read_,corrupt_,evicted_,files_,low_priority_};}
    std::uint64_t epoch() const noexcept {return epoch_.load(std::memory_order_acquire);}
    void invalidate() noexcept {
        if(epoch_.fetch_add(1,std::memory_order_acq_rel)==unknown)shutdown_=true;
        wake_.notify_one();
    }
    // Called by the single foreground owner when project/source/device/
    // display signature changes. The opaque token is a session-local ID.
    void bind_scope(std::uint64_t next) noexcept {
        if(scope_.load(std::memory_order_acquire)==next)return;
        // Remove authorization before advancing the generation. A worker
        // can never see the new scope paired with the preceding epoch.
        scope_.store(0,std::memory_order_release);
        invalidate();
        scope_.store(next,std::memory_order_release);
    }
    void playback(bool b) noexcept {playing_.store(b,std::memory_order_release);if(b)invalidate();}
    void pressure(bool b) noexcept {pressure_.store(b,std::memory_order_release);if(b)invalidate();}
    bool capture(Key k,const Picture& p,bool completed_ram) {return completed_ram && p && p->account==quota_ && post({Operation::capture,k,p});}
    bool request(Key k) {return post({Operation::request,k,{}});}
    Picture take(Key k) {
        if(!valid(k))return {};
        std::unique_lock<std::mutex> lock(mailbox_,std::try_to_lock);
        if(!lock.owns_lock() || !ready_ || !(ready_->first==k) || !valid(k))return {};
        auto result=std::move(ready_->second);ready_.reset();return result;
    }
    bool inject(Key k,Damage failure) {return post({Operation::fault,k,{},failure});}
    void hold_test_io(bool hold) noexcept {test_hold_=hold;}
    bool test_io_running() const noexcept {return test_running_.load(std::memory_order_acquire);}
};
}
