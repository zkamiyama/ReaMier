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
    double last,phase;
    bool starting=true;
    Transport(const IdleInput& input,Time rate,Sample origin)
        :fps(rate.to_double()),speed(input.speed),left(input.loop_start),right(input.loop_end),
         loop(ram::selection(left,right,rate)),latest(origin),moved(origin.at),last(origin.position),phase(origin.position){}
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
        // Adjacent observations of a block-quantized device include two
        // rounding errors. At normal speed near 60 fps, confirm a forward
        // outlier against the smoothed phase before discarding the decoder.
        // The filter never supplies the position or extends its deadline.
        const auto delta=difference(next.position,last+speed*elapsed);
        const auto error=difference(next.position,phase+speed*elapsed);
        const bool realtime=!starting && input.liveInput && speed==1 && fps>=50 && fps<=60;
        const auto micros=[](double s) {
            return std::uint64_t(std::ceil(std::min(1.,std::abs(s))*1e6));
        };
        if(!scrub_policy::clock_sample(startup || std::abs(delta)<=std::max(.025,1.1/fps),
                                      realtime,distance>0,micros(delta),micros(error)))return false;
        phase=starting?next.position:next.position-error*.875;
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
// Query composition timestamps on the worker. DWM reports timings for
// the primary display, so never phase-lock a window on a different one.
struct DisplayPulse {
    using Ns=perf::Nanoseconds;
    Ns vblank=0,interval=0;
    static DisplayPulse read(const Target& target) {
#if defined(_WIN32) && defined(REAMIER_VIEWER_VK)
        MONITORINFO monitor{};
        monitor.cbSize=sizeof(monitor);
        auto screen=MonitorFromWindow(HWND(target.canvas),MONITOR_DEFAULTTONULL);
        if(!screen || !GetMonitorInfoW(screen,&monitor) || !(monitor.dwFlags&MONITORINFOF_PRIMARY))return {};
        DWM_TIMING_INFO info{};
        info.cbSize=sizeof(info);
        LARGE_INTEGER frequency{},counter{};
        if(FAILED(DwmGetCompositionTimingInfo(nullptr,&info)) || !info.qpcVBlank ||
           !info.qpcRefreshPeriod || !QueryPerformanceFrequency(&frequency) || frequency.QuadPart<=0 ||
           !QueryPerformanceCounter(&counter))return {};
        const auto now=perf::ns();
        const double scale=1e9/double(frequency.QuadPart);
        const double age=(double(counter.QuadPart)-double(info.qpcVBlank))*scale;
        const double interval=double(info.qpcRefreshPeriod)*scale;
        if(std::abs(age)>2*interval || interval<3'000'000 || interval>25'000'000 ||
           double(now)<=age)return {};
        return {Ns(double(now)-age),Ns(interval+.5)};
#else
        (void)target;
        return {};
#endif
    }
};

Done run_transport(Engine& engine,Work& work,requests::Admission& gate,TransportLog& log) noexcept {
    Done result;
    result.stamp=work.stamp;result.cancelled=true;result.clock_end=true;
    try {
        auto clock=std::move(work.transport);
        const bool interactive=work.scrub || work.projection;
        work.target.interactive=interactive;
        if(work.scrub && !work.scrub->navigation())work.prepared=std::make_shared<ScrubScene>();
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
        RefreshGrid grid;
        DisplayPulse pulse;
        std::uint64_t sampled_sequence=0;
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
            // Prepare one image ahead of the handoff. Query once per
            // sequence, but continue observing edits and audio while waiting.
            if(moving && sampled_sequence!=sequence && double(now)+period>=due) {
                pulse=DisplayPulse::read(work.target);
                sampled_sequence=sequence;
                now=perf::ns();
            }
            const auto candidate=sampled_sequence==sequence && pulse.interval && due>0 ?
                grid.select(perf::Nanoseconds(due)+pulse.interval/2,perf::Nanoseconds(period+.5),
                            pulse.vblank,pulse.interval,interactive) : 0;
            // A late UI heartbeat may expire between the audio due time
            // and the selected refresh. Keep observing audio until due in
            // that case, without reserving a GPU image we cannot submit.
            const auto deadline=sample.at+Transport::horizon-1;
            const auto slot=transport_policy::eligible_slot(candidate,deadline);
            const double lead=interactive?.86:.65;
            const auto begin=slot ? double(slot)-std::min(21'000'000.,period*lead) : due;
            if(double(now)<begin) {
                wait.pause(std::max<perf::Nanoseconds>(1,perf::Nanoseconds(begin-double(now))));
                continue;
            }
            // Never replay a backlog at the cost of live audio. A slow
            // frame advances the sequence number, leaving a measurable gap.
            if(double(now)>=due+delta()){advance();continue;}
            work.time=frame_time(index,work.snap->scene.frame_rate);
            work.stamp.deadline=deadline;
            if(!play_input(work))return result;
            auto row=work.trace;
            row.ticket=sample.ticket;row.sampled_frame=std::llround(sample.position*clock->fps);
            row.frame=index;row.sequence=sequence;row.clocked=true;row.submitted=now;
            row.slot=slot;row.refresh=pulse.interval;
            work.trace=row;
            auto done=render_work(engine,work,gate);
            if(done.result.completed)done=present_work(std::move(done),gate,&wait);
            auto& r=done.result;
            if(!r.gpu) {
                // A cache miss can take longer than a clock heartbeat.
                // Use the ordinary retry/deadline path for the rest of this play.
                result.clock_failed=gate.current(work.stamp) && !done.cancelled &&
                    (!work.scrub || work.scrub->fresh());
                return result;
            }
            if(work.scrub)++work.scrub->shown;
            grid.last=slot;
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
