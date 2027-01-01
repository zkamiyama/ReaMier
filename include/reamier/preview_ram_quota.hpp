// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <limits>
#include <memory>
#include <utility>

namespace reamier::preview_ram {
inline constexpr std::uint64_t MiB=1ULL<<20,GiB=1024*MiB;
inline constexpr std::uint64_t unknown=std::numeric_limits<std::uint64_t>::max();
// Working scratch and a one-frame handoff do not silently consume the user's
// optional history setting. Two RGBA8 maximum Vulkan-area buffers allow one
// visible frame and its replacement while the consumer drops the prior ref.
inline constexpr std::uint64_t scratch_limit=128*MiB;
inline constexpr std::uint64_t delivery_limit=2ULL*8192*4608*4;
inline constexpr std::uint64_t reserve=2*GiB;
struct HostRam {std::uint64_t total=0,available=unknown;};
constexpr std::uint64_t estimate(HostRam host) noexcept {
    // Nominal ceiling only. No preallocation, and no dependence on how
    // much of the cache is already resident at the time of the sample.
    return host.total?host.total/2:512*MiB;
}
constexpr bool admit(std::uint64_t used,std::uint64_t request,std::uint64_t cap) noexcept {
    return request && used<=cap && request<=cap-used;
}
constexpr bool can_duplicate(std::uint64_t used,std::uint64_t bytes,std::uint64_t cap,
                             std::uint64_t remaining) noexcept {
    return remaining<=cap && admit(used,bytes,cap-remaining);
}
// Host-backed GPU working has a separate foreground allowance; optional
// GPU history competes in the same byte pool as CPU/Archive history.
inline constexpr std::uint64_t gpu_working_limit=2*GiB;
enum class Tier : unsigned { history,scratch,delivery,gpu_working };

class Lease;
// Shared by every participating owner of a plugin instance. Optional offers
// can fail on contention without blocking; destruction only subtracts an
// atomic charge and cannot invoke another thread's eviction machinery.
class Quota {
    friend class Lease;
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free &&
                  std::atomic<unsigned>::is_always_lock_free && std::atomic<bool>::is_always_lock_free,
                  "Preview accounting must not lock");
    std::array<std::atomic<std::uint64_t>,4> usage_{};
    std::atomic<std::uint64_t> manual_{0},auto_{0},auto_room_{unknown},last_sample_{0},
        sampled_total_{0},sampled_available_{unknown};
    std::atomic<std::uint64_t> retiring_history_{0},retired_history_{0};
    std::atomic<bool> automatic_{false},pressure_{false};
    std::atomic_flag sampling_=ATOMIC_FLAG_INIT;
    std::atomic<unsigned> delivery_slots_{0};
    bool charge(Tier tier,std::uint64_t bytes,std::uint64_t remaining=0) noexcept {
        auto& used=usage_[unsigned(tier)];
        auto before=used.load(std::memory_order_relaxed);
        for(unsigned i=0;i<8;++i){
            const auto cap=limit(tier);
            if(!can_duplicate(before,bytes,cap,remaining))return false;
            if(used.compare_exchange_weak(before,before+bytes,std::memory_order_acq_rel)){
                // A concurrent manual edit/pressure step cannot grant a
                // reservation that already exceeds the newly published cap.
                if(can_duplicate(before,bytes,limit(tier),remaining))return true;
                release(tier,bytes);
                return false;
            }
        }
        return false;
    }
    void release(Tier tier,std::uint64_t bytes) noexcept {
        auto& used=usage_[unsigned(tier)];
        if(tier==Tier::history){
            // Keep these operations in the same total order as the sampler's
            // reads. Its interval covers every decrement, including one
            // already in progress when sampling starts.
            retiring_history_.fetch_add(bytes);
            used.fetch_sub(bytes);
            retired_history_.fetch_add(bytes);
        } else {
            used.fetch_sub(bytes,std::memory_order_release);
        }
    }
    bool take_delivery_slot() noexcept {
        auto slots=delivery_slots_.load(std::memory_order_relaxed);
        for(unsigned retry=0;slots<2 && retry<8;++retry)
            if(delivery_slots_.compare_exchange_weak(slots,slots+1,std::memory_order_acq_rel))return true;
        return false;
    }
    void return_delivery_slot() noexcept {delivery_slots_.fetch_sub(1,std::memory_order_release);}
    bool take_lease(Tier tier,std::uint64_t bytes) noexcept {
        if(tier==Tier::delivery && !take_delivery_slot())return false;
        if(charge(tier,bytes))return true;
        if(tier==Tier::delivery)return_delivery_slot();
        return false;
    }
    void return_lease(Tier tier,std::uint64_t bytes) noexcept {
        release(tier,bytes);
        if(tier==Tier::delivery)return_delivery_slot();
    }
    bool sample_due(std::uint64_t now) const noexcept {
        const auto last=last_sample_.load(std::memory_order_relaxed);
        return now>last && (!last || now-last>=250'000'000ULL);
    }
    void publish_observation(HostRam host,std::uint64_t credit) noexcept {
        const bool low=host.available==unknown?pressured():
            host.available<(pressured()?3*GiB:reserve);
        if(low)pressure_.store(true,std::memory_order_release);
        const auto growth=host.available>reserve?host.available-reserve:0;
        auto_room_.store(host.available==unknown?unknown:credit+std::min(unknown-credit,growth),
                         std::memory_order_release);
        auto_.store(estimate(host),std::memory_order_release);
        sampled_total_.store(host.total,std::memory_order_release);
        sampled_available_.store(host.available,std::memory_order_release);
        if(!low)pressure_.store(false,std::memory_order_release);
    }
public:
    void configure(std::uint64_t bytes,bool auto_enabled) noexcept {
        if(auto_enabled)auto_.store(bytes,std::memory_order_release);
        else manual_.store(bytes,std::memory_order_release);
        automatic_.store(auto_enabled,std::memory_order_release);
    }
    bool automatic() const noexcept {return automatic_.load(std::memory_order_acquire);}
    bool pressured() const noexcept {return pressure_.load(std::memory_order_acquire);}
    std::uint64_t configured_history() const noexcept {
        return (automatic()?auto_:manual_).load(std::memory_order_acquire);
    }
    std::uint64_t used(Tier tier) const noexcept {return usage_[unsigned(tier)].load(std::memory_order_acquire);}
    std::uint64_t limit(Tier tier) const noexcept {
        if(tier==Tier::delivery)return delivery_limit;
        if(tier==Tier::scratch)return scratch_limit;
        if(tier==Tier::gpu_working)return gpu_working_limit;
        if(pressured())return 0;
        if(!automatic())return manual_.load(std::memory_order_acquire);
        return std::min(auto_.load(std::memory_order_acquire),auto_room_.load(std::memory_order_acquire));
    }
    HostRam last_observation() const noexcept {
        return {sampled_total_.load(std::memory_order_acquire),sampled_available_.load(std::memory_order_acquire)};
    }
    // The caller supplies the OS read so the history baseline always
    // precedes it. Competing samplers skip rather than wait.
    template<class Read>
    bool observe(Read&& read,std::uint64_t now=0) {
        if((now && !sample_due(now)) || sampling_.test_and_set(std::memory_order_acquire))return false;
        struct Clear {
            std::atomic_flag& flag;
            ~Clear(){flag.clear(std::memory_order_release);}
        } clear{sampling_};
        if(now){
            if(!sample_due(now))return false;
            last_sample_.store(now,std::memory_order_relaxed);
        }
        const auto retired=retired_history_.load();
        const auto opening=usage_[unsigned(Tier::history)].load();
        const HostRam host=std::forward<Read>(read)();
        // Unsigned subtraction also covers a counter wrap, provided fewer
        // than 2^64 bytes retire in a single observation interval.
        const auto retiring=retiring_history_.load()-retired;
        const auto credit=opening-std::min(opening,retiring);
        publish_observation(host,credit);
        return true;
    }
};
class Lease {
    std::shared_ptr<Quota> owner_;
    std::uint64_t bytes_=0;
    Tier tier_{};
    Lease(std::shared_ptr<Quota> owner,Tier tier,std::uint64_t bytes):
        owner_(std::move(owner)),bytes_(bytes),tier_(tier){}
public:
    Lease()=default;
    Lease(const Lease&)=delete;
    Lease& operator=(const Lease&)=delete;
    Lease(Lease&& other) noexcept { *this=std::move(other); }
    Lease& operator=(Lease&& other) noexcept {
        if(this!=&other){
            reset();
            owner_=std::move(other.owner_);tier_=other.tier_;
            bytes_=std::exchange(other.bytes_,0);
        }
        return *this;
    }
    ~Lease(){reset();}
    static Lease take(const std::shared_ptr<Quota>& owner,Tier tier,std::uint64_t bytes) noexcept {
        return owner && owner->take_lease(tier,bytes)?Lease(owner,tier,bytes):Lease{};
    }
    static Lease duplicate(const std::shared_ptr<Quota>& owner,std::uint64_t bytes,std::uint64_t remaining) noexcept {
        return owner && owner->charge(Tier::history,bytes,remaining)?Lease(owner,Tier::history,bytes):Lease{};
    }
    explicit operator bool() const noexcept {return bool(owner_);}
    std::uint64_t bytes() const noexcept {return bytes_;}
    void reset() noexcept {
        if(owner_)owner_->return_lease(tier_,bytes_);
        bytes_=0;owner_.reset();
    }
    bool resize(std::uint64_t bytes) noexcept {
        if(!owner_)return false;
        if(bytes>bytes_ && !owner_->charge(tier_,bytes-bytes_))return false;
        if(bytes<bytes_)owner_->release(tier_,bytes_-bytes);
        bytes_=bytes;return true;
    }
    bool move_to(Tier dest) noexcept {
        if(!owner_ || !bytes_)return false;
        if(tier_==dest)return true;
        // Overlap the two reservations briefly rather than leave an
        // uncharged live allocation or give its bytes to both owners.
        if(!owner_->take_lease(dest,bytes_))return false;
        owner_->return_lease(tier_,bytes_);
        tier_=dest;return true;
    }
};
template<class T>
std::shared_ptr<const T> pin(std::shared_ptr<const T> payload,Lease charge) {
    if(!charge)return payload;
    // Members destroy in reverse order: free the actual payload before the
    // allocation charge is returned. Cached/outstanding consumers share it.
    struct Hold {
        Lease charge;
        std::shared_ptr<const T> payload;
    };
    auto owner=std::make_shared<Hold>(Hold{std::move(charge),std::move(payload)});
    const auto* value=owner->payload.get();
    return std::shared_ptr<const T>(std::move(owner),value);
}

}
