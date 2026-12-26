#include "media_preparation.hpp"
#include "command_log.hpp"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <map>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

namespace reamier::host {
namespace {
namespace fs=std::filesystem;
using Stage=source_loading::Stage;
using Clock=source_loading::Clock;
using command_log::Level;

template<class... Args>
void event(Level level,std::string_view action,const char* fmt,Args... args) noexcept {
    char detail[160]{};
    std::snprintf(detail,sizeof(detail),fmt,args...);
    command_log::emit(level,"media",action,detail);
}
struct Key {
    std::string path;
    int stream;
    bool operator<(const Key& rhs)const {return std::tie(path,stream)<std::tie(rhs.path,rhs.stream);}
    std::string id()const {return "original:"+path+"\n"+std::to_string(stream);}
};
Key key(const std::string& path,int stream) {
    if(path.empty() || stream<0) throw std::invalid_argument("Invalid original media path or stream");
    return {fs::absolute(fs::u8path(path)).lexically_normal().u8string(),stream};
}
struct FileState {
    bool regular=false;
    std::uintmax_t size=0;
    fs::file_time_type mtime{};
    std::optional<std::string> identity;
    bool operator!=(const FileState& rhs)const {
        return std::tie(regular,size,mtime,identity)!=std::tie(rhs.regular,rhs.size,rhs.mtime,rhs.identity);
    }
};
MediaPreparation::OpenOriginal required(MediaPreparation::OpenOriginal open) {
    if(!open) throw std::invalid_argument("Original media opener is required");
    return open;
}
}
class MediaPreparation::Impl {
public:
    explicit Impl(OpenOriginal open,IdentifyOriginal identify)
        : open_(required(std::move(open))), identify_(std::move(identify)), worker_([this]{run();}) {}
    ~Impl(){
        cancelled_.store(true,std::memory_order_release);
        wake_.notify_all();
        worker_.join();
    }
    PreparationResult request(const Key& k,bool retry) {
        std::lock_guard<std::mutex> lock(mu_);
        auto prior=entries_.find(k);
        if(prior!=entries_.end() && (!retry || prior->second.result.asset.state==MediaState::preparing))
            return prior->second.result;
        return enqueue(k,retry?"refresh":"source-request");
    }
    std::optional<PreparationResult> query(const Key& k) const {
        std::lock_guard<std::mutex> lock(mu_);
        const auto i=entries_.find(k);
        return i==entries_.end()?std::nullopt:std::optional<PreparationResult>(i->second.result);
    }
    void retain(const std::set<std::string>& live) {
        std::lock_guard<std::mutex> lock(mu_);
        for(auto i=entries_.begin();i!=entries_.end();) {
            if(!live.count(i->second.result.asset.id)) i=entries_.erase(i);
            else ++i;
        }
        queue_.erase(std::remove_if(queue_.begin(),queue_.end(),[&](const Task& j){return !live.count(j.key.id());}),
                     queue_.end());
        idle_.notify_all();
    }
    void wait_until_idle(){
        std::unique_lock<std::mutex> lock(mu_);
        idle_.wait(lock,[&]{return queue_.empty() && !active_;});
    }
    std::atomic<std::uint64_t> generation{0};
private:
    FileState observe(const std::string& path)const {
        const auto file=fs::u8path(path);
        std::error_code ec;
        FileState s;
        if(!fs::is_regular_file(file,ec) || ec) return s;
        s.size=fs::file_size(file,ec);
        if(ec) return s;
        s.mtime=fs::last_write_time(file,ec);
        if(ec) return s;
        s.regular=true;
        if(identify_) s.identity=identify_(path);
        return s;
    }
    struct Entry { PreparationResult result; FileState source; unsigned long long number; };
    struct Task { Key key; unsigned long long number; std::shared_ptr<source_loading::Job> progress; };
    PreparationResult enqueue(const Key& k,const char* reason) {
        PreparationResult pending;
        pending.asset.id=k.id();
        pending.asset.state=MediaState::preparing;
        pending.loading=std::make_shared<source_loading::Job>();
        const auto id=++next_;
        entries_[k]={pending,{},id};
        queue_.push_back({k,id,pending.loading});
        event(Level::info,"original-queued","job=%llu queue=%zu stream=%d trigger=%s",id,queue_.size(),k.stream,reason);
        wake_.notify_one();
        return pending;
    }
    void run(){
        for(;;){
            std::optional<Task> task;
            struct Watched {Key key;FileState state;unsigned long long number;};
            std::vector<Watched> watch;
            {
                std::unique_lock<std::mutex> lock(mu_);
                wake_.wait_for(lock,std::chrono::milliseconds(500),[&]{return cancelled_.load() || !queue_.empty();});
                if(cancelled_.load()) return;
                if(queue_.empty()){
                    for(const auto& [k,e]:entries_)
                        if(e.result.asset.state!=MediaState::preparing) watch.push_back({k,e.source,e.number});
                }else{
                    task=std::move(queue_.front());
                    queue_.pop_front();
                    active_=true;
                }
            }
            if(!task) {
                for(const auto& w:watch) {
                    if(cancelled_.load()) return;
                    if(!(observe(w.key.path)!=w.state)) continue;
                    std::lock_guard<std::mutex> lock(mu_);
                    const auto i=entries_.find(w.key);
                    if(i==entries_.end() || i->second.number!=w.number ||
                        i->second.result.asset.state==MediaState::preparing) continue;
                    enqueue(w.key,"source-changed");
                    generation.fetch_add(1,std::memory_order_release);
                }
                continue;
            }
            const auto begin=Clock::now();
            task->progress->stage.store(Stage::opening,std::memory_order_release);
            const auto delay=std::chrono::duration_cast<std::chrono::milliseconds>(begin-task->progress->since).count();
            event(Level::info,"original-open-attempt","job=%llu wait-ms=%lld stream=%d",task->number,
                  static_cast<long long>(delay),task->key.stream);
            PreparationResult result;
            auto before=observe(task->key.path);
            const char* failure=nullptr;
            try {
                if(!before.regular) throw std::runtime_error("Original video is missing or not a regular local file");
                result=open_(task->key.path,task->key.stream,cancelled_);
                if(!result.audio_only && (!result.asset.direct_original || result.asset.state!=MediaState::ready ||
                    result.asset.path!=task->key.path)) throw std::runtime_error("Original opener returned invalid metadata");
                if(result.audio_only) result.asset.state=MediaState::unsupported;
                else {
                    result.asset.verified_mtime=before.mtime.time_since_epoch().count();
                    result.asset.verified_size=before.size;
                }
            } catch(const std::exception& e) {
                result.error=e.what();
                failure=before.regular?"original-open-rejected":"original-missing";
            } catch(...) {
                result.error="Unknown original video open failure";
                failure="original-open-rejected";
            }
            const auto after=observe(task->key.path);
            if(before!=after) {
                failure="source-changed-while-opening";
                result.error="Original video changed while opening";
            }
            if(failure) {
                result.asset=MediaAsset{};
                result.asset.state=MediaState::failed;
                result.audio_only=false;
            }
            result.asset.id=task->key.id();
            result.loading=task->progress;
            {
                std::lock_guard<std::mutex> lock(mu_);
                const auto i=entries_.find(task->key);
                if(i!=entries_.end() && i->second.number==task->number) {
                    const auto spent=static_cast<long long>(
                        std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-begin).count());
                    if(failure) event(Level::warning,"original-open-failed","job=%llu elapsed-ms=%lld reason=%s",task->number,spent,failure);
                    else if(result.audio_only) event(Level::info,"source-audio-only","job=%llu elapsed-ms=%lld",task->number,spent);
                    else event(Level::info,"original-opened","job=%llu elapsed-ms=%lld dimensions=%dx%d on-demand-pts=1",
                               task->number,spent,result.asset.width,result.asset.height);
                    task->progress->stage.store(failure?Stage::failed:result.audio_only?Stage::audio_only:Stage::ready,
                                                std::memory_order_release);
                    i->second.result=std::move(result);
                    i->second.source=std::move(before);
                }
                active_=false;
                generation.fetch_add(1,std::memory_order_release);
            }
            idle_.notify_all();
        }
    }

    OpenOriginal open_;
    IdentifyOriginal identify_;
    mutable std::mutex mu_;
    std::condition_variable wake_,idle_;
    std::map<Key,Entry> entries_;
    std::deque<Task> queue_;
    unsigned long long next_=0;
    std::atomic<bool> cancelled_{false};
    bool active_=false;
    std::thread worker_;
};
MediaPreparation::MediaPreparation(OpenOriginal opener,IdentifyOriginal identify)
    :impl_(std::make_unique<Impl>(std::move(opener),std::move(identify))) {}
MediaPreparation::~MediaPreparation()=default;
PreparationResult MediaPreparation::request(const std::string& path,int ordinal){return impl_->request(key(path,ordinal),false);}
std::optional<PreparationResult> MediaPreparation::query(const std::string& path,int ordinal)const{return impl_->query(key(path,ordinal));}
PreparationResult MediaPreparation::retry(const std::string& path,int ordinal){return impl_->request(key(path,ordinal),true);}
std::uint64_t MediaPreparation::generation()const noexcept{return impl_->generation.load(std::memory_order_acquire);}
void MediaPreparation::retain(const std::set<std::string>& live){impl_->retain(live);}
void MediaPreparation::wait_until_idle(){impl_->wait_until_idle();}
}
