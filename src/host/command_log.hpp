#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>

namespace reamier::host::command_log {
enum class Level { trace, info, warning, error };
inline constexpr int capacity=384, batch_capacity=96;
constexpr int row_count(int available,int covered,int limit) {
    return std::min(limit,std::max(0,available-covered));
}
constexpr const char* display(Level level) {
    switch(level) {
    case Level::trace: return "trace";
    case Level::warning: return "warning";
    case Level::error: return "error";
    default: return "info";
    }
}

// Call sites must supply allowlisted constants and numerical observations only,
// never exceptions, command arguments, filenames, paths or metadata from clips.
template<std::size_t N>
void text(std::array<char,N>& out,std::string_view value) noexcept {
    if(value.find_first_of("/\\@")!=std::string_view::npos) value="[redacted]";
    const auto n=std::min(N-1,value.size());
    for(std::size_t i=0;i<n;++i) {
        const auto c=static_cast<unsigned char>(value[i]);
        out[i]=c>=32 && c<127 ? char(c) : '?';
    }
    out[n]=0;
}
struct Row {
    int seq=0;
    std::int64_t elapsed=0;
    Level level=Level::info;
    std::array<char,20> category{};
    std::array<char,48> event{};
    std::array<char,160> detail{};
};
class Journal {
    using Clock=std::chrono::steady_clock;
    const Clock::time_point start_=Clock::now();
    std::mutex mutex_;
    std::array<Row,capacity> rows_{};
    int seq_=0, size_=0;
    std::atomic<unsigned> drops_{0};

    void append(Level level,std::string_view category,std::string_view event,std::string_view detail) noexcept {
        if(seq_==0x7fffffff) return; // Signed ReaScript cursor; bounded life even under sustained spam.
        auto& next=rows_[static_cast<unsigned>(seq_)%capacity];
        next.seq=++seq_;
        next.elapsed=std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-start_).count();
        next.level=level;
        text(next.category,category);text(next.event,event);text(next.detail,detail);
        if(size_<capacity) ++size_;
    }
    void record_dropped() noexcept {
        const auto dropped=drops_.exchange(0,std::memory_order_relaxed);
        if(!dropped) return;
        char digits[10];
        unsigned n=dropped,i=sizeof digits;
        do { digits[--i]=char('0'+n%10);n/=10; } while(n && i);
        append(Level::warning,"log","omitted on contention",std::string_view(digits+i,sizeof digits-i));
    }
public:
    void emit(Level level,std::string_view category,std::string_view event,std::string_view detail={}) noexcept {
        std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
        if(!lock){ drops_.fetch_add(1,std::memory_order_relaxed);return; }
        record_dropped();
        append(level,category,event,detail);
    }
    std::string read(int cursor) {
        std::array<Row,batch_capacity> copy{};
        int count=0;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            record_dropped();
            const auto covered=std::clamp(std::max(0,cursor)-(seq_-size_),0,size_);
            count=row_count(size_,covered,batch_capacity);
            for(int i=0;i<count;++i)
                copy[i]=rows_[static_cast<unsigned>(seq_-size_+covered+i)%capacity];
        }
        std::string wire;
        for(int i=0;i<count;++i) {
            const auto& r=copy[i];
            wire+=std::to_string(r.seq);wire+='\t';wire+=std::to_string(r.elapsed);wire+='\t';
            wire+=display(r.level);wire+='\t';wire+=r.category.data();wire+='\t';
            wire+=r.event.data();wire+='\t';wire+=r.detail.data();wire+='\n';
        }
        return wire;
    }
};
inline Journal journal;
inline void emit(Level level,std::string_view category,std::string_view event,std::string_view detail={}) noexcept {
    journal.emit(level,category,event,detail);
}
}
