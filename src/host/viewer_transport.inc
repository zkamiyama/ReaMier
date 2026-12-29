// SPDX-License-Identifier: GPL-3.0-or-later
// Included inside viewer.cpp. Only the timer samples REAPER. During
// ordinary playback the existing renderer worker owns both cadence and
// presentation. It neither waits for acknowledgement nor queues pixels.
struct Transport {
    using Ns=perf::Nanoseconds;
    static constexpr Ns horizon=85'000'000;
    struct Sample {
        Ns at;
        double position;
        perf::Ticket ticket;
    };
    const double fps,speed,left,right;
    const ram::Range loop;
    std::mutex mutex;
    Sample latest;
    // Timer-only observations. Even a responsive timer doesn't authorize
    // extrapolation indefinitely when the audio device is stalled.
    Ns moved;
    double last;
    bool starting=true;
    Transport(const IdleInput& input,Time rate,Sample origin)
        :fps(rate.to_double()),speed(input.speed),left(input.loop_start),right(input.loop_end),
         loop(ram::selection(left,right,rate)),latest(origin),moved(origin.at),last(origin.position){}
    double difference(double a,double b) const {
        return loop.count?std::remainder(a-b,right-left):a-b;
    }
    bool update(const IdleInput& input,Sample next) {
        if(input.speed!=speed || left!=input.loop_start || right!=input.loop_end ||
           next.at<moved || next.at-moved>=horizon)return false;
        if(next.position==last)return true;
        const double elapsed=double(next.at-moved)/1e9;
        // Startup latency can occupy much of the first sample interval.
        // Still reject a jump beyond the elapsed audio time.
        const auto distance=difference(next.position,last);
        const bool startup=starting && distance>=0 && distance<=speed*elapsed+.5/fps;
        if(!startup && std::abs(difference(next.position,last+speed*elapsed))>std::max(.025,1.1/fps))
            return false;
        moved=next.at;last=next.position;starting=false;
        std::unique_lock<std::mutex> guard(mutex,std::try_to_lock);
        if(guard)latest=next;
        return true;
    }
    Sample sample() {
        std::lock_guard<std::mutex> guard(mutex);
        return latest;
    }
};
struct TransportLog {
    struct Record {
        perf::Row row;
        bool hit=false,packed=false,ram=false;
        std::uint64_t original=0,workers=0,ready=0;
    };
    // One producer and one consumer. The heartbeat limits the number of
    // unobserved frames. No device lease or UI object enters this ring.
    std::array<Record,32> data{};
    std::atomic<unsigned> read{0},write{0};
    bool push(Record entry) {
        const unsigned i=write.load(std::memory_order_relaxed);
        if(i-read.load(std::memory_order_acquire)>=data.size())return false;
        data[i%data.size()]=entry;
        write.store(i+1,std::memory_order_release);
        return true;
    }
    bool pop(Record& entry) {
        const unsigned i=read.load(std::memory_order_relaxed);
        if(i==write.load(std::memory_order_acquire))return false;
        entry=data[i%data.size()];
        read.store(i+1,std::memory_order_release);
        return true;
    }
};
// A private high resolution wait on Windows avoids changing system timer
// resolution. Never busy-wait. Short slices bound cancellation latency.
struct TransportWait {
#ifdef _WIN32
    HANDLE timer=CreateWaitableTimerExW(nullptr,nullptr,0x2,TIMER_MODIFY_STATE|SYNCHRONIZE);
    ~TransportWait(){if(timer)CloseHandle(timer);}
#endif
    void pause(perf::Nanoseconds remaining) {
        const auto ns=std::min<perf::Nanoseconds>(remaining,4'000'000);
#ifdef _WIN32
        LARGE_INTEGER interval;
        interval.QuadPart=-LONGLONG((ns+99)/100);
        if(timer && SetWaitableTimer(timer,&interval,0,nullptr,nullptr,FALSE)) {
            WaitForSingleObject(timer,8);return;
        }
#endif
        std::this_thread::sleep_for(std::chrono::nanoseconds(ns));
    }
};

Done run_transport(Engine& engine,Work& work,requests::Admission& gate,TransportLog& log) noexcept {
    Done result;
    result.stamp=work.stamp;result.cancelled=true;result.clock_end=true;
    try {
        auto clock=std::move(work.transport);
        auto anchor=clock->sample();
        const auto first=clock->loop.first,after=first+ram::Index(clock->loop.count);
        const auto looping=clock->loop.count!=0;
        auto index=ram::Index(std::llround(anchor.position*clock->fps));
        if(looping)index=std::clamp(index,first,after-1);
        const auto period=1e9/(clock->fps*clock->speed);
        // Absolute due times retain fractional periods, including NTSC
        // rates. At a repeat boundary respect the actual audio loop length.
        double due=double(anchor.at)+std::clamp(double(index)-anchor.position*clock->fps,-.5,.5)*period;
        const auto delta=[&] {
            if(looping && index==after-1)
                return ((clock->right-clock->left)*clock->fps-double(clock->loop.count-1))*period;
            return period;
        };
        std::uint64_t sequence=1;
        const auto advance=[&] {
            due+=delta();
            index=looping?transport_policy::advance(first,after,index,1):index+1;
            ++sequence;
        };
        TransportWait wait;
        bool moving=false;
        for(;;) {
            auto sample=clock->sample();
            auto now=perf::ns();
            if(!transport_policy::live(gate.current(work.stamp),work.stamp.playing,
                    sample.at>=anchor.at,now,sample.at,Transport::horizon))return result;
            if(sample.at!=anchor.at) {
                // Slew to the latency-compensated audio clock. Don't turn a
                // quantized audio-block position into a second frame skip.
                const double expected=double(index)/clock->fps+
                    (double(sample.at)-due)*clock->speed/1e9;
                const double error=clock->difference(sample.position,expected);
                if(!moving) {
                    // The first advancing audio observation sets the phase.
                    // Do not count time spent priming the audio device.
                    due-=error*1e9/clock->speed;
                    moving=true;
                } else {
                    if(std::abs(error)>std::max(.050,1.6/clock->fps))return result;
                    due-=std::clamp(error*1e9/clock->speed*.18,-period*.04,period*.04);
                }
                anchor=sample;
            }
            if(!transport_policy::can_issue(moving,sequence)) {
                wait.pause(1'000'000);continue;
            }
            if(double(now)<due) {
                wait.pause(std::max<perf::Nanoseconds>(1,perf::Nanoseconds(due-double(now))));
                continue;
            }
            // Never replay a backlog at the cost of live audio. A slow
            // frame advances the sequence number, leaving a measurable gap.
            if(double(now)>=due+delta()){advance();continue;}
            work.time=frame_time(index,work.snap->scene.frame_rate);
            work.stamp.deadline=sample.at+Transport::horizon-1;
            auto row=work.trace;
            row.ticket=sample.ticket;row.sampled_frame=std::llround(sample.position*clock->fps);
            row.frame=index;row.sequence=sequence;row.clocked=true;row.submitted=now;
            work.trace=row;
            auto done=render_work(engine,work,gate);
            if(done.result.completed)done=present_work(std::move(done),gate);
            auto& r=done.result;
            if(!r.gpu) {
                // A cache miss can take longer than a clock heartbeat.
                // Use the ordinary retry/deadline path for the rest of this play.
                result.clock_failed=gate.current(work.stamp);
                return result;
            }
            const auto& d=r.diagnostic;
            done.trace.route=d.active_backend=="vulkan-software"?perf::Route::vulkan_software:perf::Route::vulkan_hardware;
            done.trace.direct_api_ok=true;done.trace.surface_attempt=true;
            done.trace.decodes=r.decode.cpu+r.decode.original+r.decode.gpu;
            done.trace.composes=r.composed;
            if(!log.push({done.trace,r.idle_hit,r.packed,r.ram_replay,d.original_decode_frames,
                          d.source_worker_frames,d.source_ready_hits}))return result;
            advance();
        }
    } catch(...) {
        result.clock_failed=true;
        return result; // Resume the ordinary per-tick renderer.
    }
}
