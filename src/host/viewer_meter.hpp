// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace rv::meter {
using Count=std::uint64_t;
struct Counts {Count shown=0,dropped=0;};

constexpr Counts delta(bool playing,bool presented,bool continuous,Count step) noexcept {
    if(!playing || !presented)return {};
    if(!continuous)return {1,0};
    return step ? Counts{1,step-1} : Counts{};
}

enum class Mode { stopped,play,ram };
struct Reading {
    int tenths=-1;
    Count dropped=0;
    bool warning=false,stopped=true;
    bool operator!=(const Reading& r) const noexcept {
        return tenths!=r.tenths || dropped!=r.dropped || warning!=r.warning || stopped!=r.stopped;
    }
};

// UI thread only. Count accepted image handoffs, not UI ticks, canvas
// exposes, renders or vertical blanks. The clock's sequence is monotone
// even at a loop boundary. The timer fallback has only project frame IDs.
class Meter {
    static constexpr Count second=1'000'000'000;
    struct Point {Count at,total;};
    std::array<Point,128> history{}; // >1 s at the maximum paced rate
    unsigned first=0,size=0;
    Mode mode=Mode::stopped;
    Count started=0,lastDrop=0,epoch=0,sequence=0;
    std::int64_t frame=0;
    double target=0;
    Counts total;
    Reading retained;
    Point get(unsigned i) const noexcept {return history[(first+i)%history.size()];}
    void record(Count now,Counts next) noexcept {
        if(next.dropped>total.dropped)lastDrop=now;
        if(next.shown>total.shown) {
            if(size==history.size()) {
                first=(first+1)%history.size();
                --size;
            }
            history[(first+size++)%history.size()]={now,next.shown};
            // Keep the point immediately before the one-second window.
            while(size>2 && now-get(1).at>=second) {
                first=(first+1)%history.size();
                --size;
            }
        }
        total=next;
    }
public:
    void begin(Mode next,Count now,double rate) noexcept {
        if(mode==next && (next==Mode::stopped || target==rate))return;
        if(next==Mode::stopped) {
            retained=read(now);
            retained.stopped=true;
            retained.warning=retained.dropped!=0;
        } else {
            if(mode!=next)total={};
            size=first=0;
            started=now;
        }
        mode=next;target=rate;
    }
    void present(Count now,bool success,Count generation,Count seq,std::int64_t index) noexcept {
        const bool clocked=seq!=0;
        bool continuous=size && generation==epoch && clocked==(sequence!=0);
        // On a worker restart, transfer the anchor without crediting a
        // second presentation of the same held project frame.
        if(mode==Mode::play && success && size && !continuous && index==frame) {
            epoch=generation;sequence=seq;
            return;
        }
        Count step=0;
        if(continuous) {
            if(clocked) {
                if(seq>sequence)step=seq-sequence;
            } else {
                // The host can seek without changing project. Never charge
                // a backwards jump or a jump beyond elapsed time + jitter.
                if(index>=frame)step=Count(index)-Count(frame);
                const double elapsed=double(now-get(size-1).at)/second;
                continuous=index>=frame && double(step)<=target*elapsed+2;
            }
        }
        const auto add=delta(mode==Mode::play,success,continuous,step);
        if(!add.shown)return;
        epoch=generation;sequence=seq;frame=index;
        record(now,{total.shown+1,total.dropped+add.dropped});
    }
    // RAM loop progress coalesces many submissions in one UI poll. Its
    // counters already account for CPU frames missed before the paint.
    void preview(Count now,Count shown,Count dropped) noexcept {
        if(mode==Mode::ram)record(now,{shown,dropped});
    }
    Reading read(Count now) const noexcept {
        if(mode==Mode::stopped)return retained;
        Reading r{-1,total.dropped,total.dropped && now>=lastDrop && now-lastDrop<second,false};
        const Count last=size?get(size-1).at:started;
        const Count age=now>last?now-last:0;
        if(age>=second)r.tenths=0;
        else if(size>=2) {
            // Divide intervals by their span. Until a stall, use the
            // handoff timestamps to avoid jitter from UI polling phase.
            const Count end=double(age)*target>2.*second ? now : last;
            unsigned i=0;
            while(i+2<size && end-get(i+1).at>=second)++i;
            const auto base=get(i);
            auto span=end-base.at;
            double frames=double(total.shown-base.total);
            // Count only the part of the oldest interval inside the window.
            // This also lets the rate decay when no new image arrives.
            if(span>second) {
                const auto next=get(i+1);
                frames-=double(next.total-base.total)*double(span-second)/(next.at-base.at);
                span=second;
            }
            if(span)r.tenths=int(std::round(std::min(99999.,frames*10.*second/span)));
        }
        return r;
    }
};
} // namespace rv::meter
