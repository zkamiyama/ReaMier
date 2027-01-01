// SPDX-License-Identifier: GPL-3.0-or-later
// Included by the Viewer and its standalone timer regression test.
struct Transport {
    using Ns=perf::Nanoseconds;
    static constexpr Ns horizon=85'000'000;
    struct Sample {
        Ns at;
        double position;
        perf::Ticket ticket;
        // Cumulative so a missed try_lock cannot lose a phase correction.
        std::uint64_t revision=0;
    };
    const double fps,speed,left,right;
    const ram::Range loop;
    std::mutex mutex;
    Sample latest;
    // Timer-only observations. Even a responsive timer doesn't authorize
    // extrapolation indefinitely when the audio device is stalled.
    Ns moved;
    double last,phase;
    bool starting=true,recovered=false;
    double pendingDelta=0;
    std::uint64_t pendingBlock=0;
    std::uint64_t revision=0;
    // A worker may be waiting inside WSI with a previous sample. Publish
    // a correction only when its replacement timestamp is also available.
    std::atomic<std::uint64_t> published{0};
    unsigned outside=0;
    bool ahead=false;
    Transport(const IdleInput& input,Time rate,Sample origin)
        :fps(rate.to_double()),speed(input.speed),left(input.loop_start),right(input.loop_end),
         loop(ram::selection(left,right,rate)),latest(origin),moved(origin.at),last(origin.position),phase(origin.position){}
    double difference(double a,double b) const {
        return loop.count?std::remainder(a-b,right-left):a-b;
    }
    bool update(const IdleInput& input,Sample next) {
        if(!std::isfinite(next.position) || input.speed!=speed || left!=input.loop_start || right!=input.loop_end ||
           next.at<moved || next.at-moved>=horizon)return false;
        if(next.position==last)return true;
        if(next.at==moved)return false;
        const double elapsed=double(next.at-moved)/1e9;
        // Startup latency can occupy much of the first sample interval.
        // Still reject a jump beyond the elapsed audio time.
        const auto distance=difference(next.position,last);
        const bool startup=starting && distance>=0 && distance<=speed*elapsed+.5/fps;
        // While checking a phase excursion, keep extrapolating from
        // the last stable estimate. Never substitute it for REAPER time.
        const auto delta=difference(next.position,last+speed*elapsed);
        const auto error=difference(next.position,phase+speed*elapsed);
        const bool tracking=!starting && input.liveInput && speed==1 && !loop.count;
        // Preserve the existing loop-wrap policy. Only a non-looping
        // foreground transport may learn an independent phase change.
        const bool highRate=fps>=50 && fps<=60;
        const bool loopRealtime=loop.count && !starting && input.liveInput && speed==1 && highRate;
        const auto micros=[](double s) {
            return std::uint64_t(std::ceil(std::min(1.,std::abs(s))*1e6));
        };
        const auto deltaUs=micros(delta),phaseUs=micros(error);
        const bool ordinary=scrub_policy::clock_sample(startup || std::abs(delta)<=std::max(.025,1.1/fps),
                                                       loopRealtime,distance>0,deltaUs,phaseUs);
        if(!ordinary) {
            if(recovered) {
                // A short timer interval followed by a long one can split
                // the same audio progress across two irregular readings.
                // Require cancellation within one known block and consume
                // the pair. A third outlier still ends this transport.
                const bool pair=tracking && highRate && pendingBlock==input.deviceBlockUs &&
                    pendingDelta!=0 && (pendingDelta>0)!=(delta>0);
                if(!scrub_policy::settled_pair(pair,distance>0,deltaUs,phaseUs,
                        micros(pendingDelta+delta),pendingBlock,micros(.5/fps)))return false;
                pendingBlock=0;
            } else {
                if(!scrub_policy::recover_clock(input.liveInput,starting,loop.count!=0,recovered,
                                               speed,distance>0,deltaUs,phaseUs,highRate))return false;
                recovered=true;
                pendingDelta=delta;
                pendingBlock=input.deviceBlockUs;
            }
        } else {
            pendingBlock=0;
            if(distance>0)recovered=false;
        }
        // A device may report positions in whole blocks. Don't interpret
        // that quantization as a persistent change to the audio timeline.
        const auto threshold=scrub_policy::phase_threshold(micros(.5/fps),input.deviceBlockUs);
        const bool forward=distance>0;
        const bool same=outside && ahead==(error>0);
        if(tracking && scrub_policy::confirm_phase(forward,same,outside,phaseUs,threshold)) {
            // All three advances agree. Correct video only, in this epoch.
            ++revision;
            phase=next.position;
            outside=0;
        } else if(tracking && forward && phaseUs>threshold) {
            outside=same?outside+1:1;
            ahead=error>0;
            phase+=elapsed;
        } else {
            // 240 ms gives the old 7/8 retention at a 32 ms cadence.
            const double retain=tracking?std::exp(-elapsed/.240):.875;
            phase=starting?next.position:next.position-error*retain;
            outside=0;
        }
        next.revision=revision;
        moved=next.at;last=next.position;starting=false;
        std::unique_lock<std::mutex> guard(mutex,std::try_to_lock);
        if(guard) {
            const bool revised=latest.revision!=revision;
            latest=next;
            if(revised)published.store(revision,std::memory_order_release);
        }
        return true;
    }
    Sample sample() {
        std::lock_guard<std::mutex> guard(mutex);
        return latest;
    }
};
