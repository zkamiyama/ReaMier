// SPDX-License-Identifier: GPL-3.0-or-later
// Included inside viewer.cpp. Only the timer samples REAPER. During
// ordinary playback the existing renderer worker owns both cadence and
// presentation. It neither waits for acknowledgement nor queues pixels.
#include "viewer_transport_clock.inc"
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

requests::ClockEnd run_transport(Engine& engine,Work& work,requests::Admission& gate,TransportLog& log) noexcept {
    requests::ClockEnd result{work.stamp};
    try {
        auto clock=std::move(work.transport);
        const bool interactive=work.scrub || work.projection;
        work.target.interactive=interactive;
        if(work.scrub && !work.scrub->navigation())work.prepared=std::make_shared<ScrubScene>();
        auto anchor=clock->sample();
        const auto first=clock->loop.first,after=first+ram::Index(clock->loop.count);
        const auto looping=clock->loop.count!=0;
        const auto frameAt=[&](double p) {
            return transport_policy::playback_frame(looping,std::llround(p*clock->fps),first,after);
        };
        auto index=frameAt(anchor.position);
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
        // Worker-private. No history crosses transport or display changes.
        // Keep preparation spikes across a two-second cycle at 30 fps.
        // Only the cost history changes, never the number of held images.
        std::array<perf::Nanoseconds,64> costs{};
        auto ceiling=perf::Nanoseconds(std::min(21'000'000.,period*(interactive?.86:.65)));
        auto lead=ceiling;
        unsigned count=0,cursor=0;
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
                    if(sample.revision!=anchor.revision) {
                        // Confirmed displacement. Discard the old display
                        // prediction, but keep the live decoder and epoch.
                        due-=error*1e9/clock->speed;
                        grid={};
                        lead=ceiling;count=cursor=0;
                        sampled_sequence=0;
                    } else {
                        const double elapsed=double(sample.at-anchor.at)/1e9;
                        const double gain=-std::expm1(-elapsed/.161);
                        const double limit=period*std::min(.04,elapsed*1.25);
                        due-=std::clamp(error*1e9/clock->speed*gain,-limit,limit);
                    }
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
            // A slot is halfway BETWEEN refreshes. Target the midpoint
            // before the desired vblank on the normal 1x playback path.
            // Actual scanout still depends on the compositor and driver.
            const bool align=!interactive && !looping && clock->speed==1;
            const auto plan=sampled_sequence==sequence && pulse.interval && due>0 ?
                grid.plan(align,interactive,perf::Nanoseconds(due),perf::Nanoseconds(period+.5),
                          pulse.vblank,pulse.interval) : RefreshGrid::Plan{};
            // Never replay a backlog at the cost of live audio. Keep the
            // same bound through decode, transfer and final queue admission.
            const double nextDue=due+delta();
            if(double(now)>=nextDue){advance();continue;}
            const auto heartbeat=sample.at+Transport::horizon-1;
            const auto deadline=transport_policy::frame_deadline(heartbeat,
                perf::Nanoseconds(std::ceil(nextDue)));
            // A late UI heartbeat may expire between the audio due time
            // and the selected refresh. Keep observing audio until due in
            // that case, without reserving a GPU image we cannot submit.
            const auto slot=transport_policy::eligible_slot(plan.slot,deadline);
            const auto begin=slot ? double(slot)-double(lead) : due;
            if(double(now)<begin) {
                wait.pause(std::max<perf::Nanoseconds>(1,perf::Nanoseconds(begin-double(now))));
                continue;
            }
            work.time=frame_time(index,work.snap->scene.frame_rate);
            work.stamp.deadline=deadline;
            if(!play_input(work))return result;
            auto row=work.trace;
            row.ticket=sample.ticket;row.sampled_frame=frameAt(sample.position);
            row.frame=index;row.sequence=sequence;row.clocked=true;row.submitted=now;
            row.slot=slot;row.refresh=plan.refresh;
            work.trace=row;
            auto done=render_work(engine,work,gate);
            const PhaseGuard phase{&clock->published,sample.revision};
            if(done.result.completed) {
                done=present_work(std::move(done),gate,&wait,phase,align);
                // The lease is now released. Recompute this frame's due
                // time or skip it, without reporting a renderer failure.
                if(done.cancelled && !phase.current() && gate.current(work.stamp) &&
                   (!work.scrub || work.scrub->fresh()))continue;
            }
            auto& r=done.result;
            if(!r.gpu) {
                // A missed frame is not a failed renderer. Leave the
                // sequence gap observable and resample the audio clock.
                if(done.cancelled && !done.error && deadline<heartbeat && perf::ns()>deadline &&
                   gate.current(work.stamp) && phase.current() && (!work.scrub || work.scrub->fresh())) {
                    advance();
                    continue;
                }
                // A cache miss can take longer than a clock heartbeat.
                // Use the ordinary retry/deadline path for the rest of this play.
                result.failed=gate.current(work.stamp) && !done.cancelled &&
                    (!work.scrub || work.scrub->fresh());
                return result;
            }
            if(work.scrub)++work.scrub->shown;
            grid.last=plan.refresh ? slot : 0;
            if(!interactive && ceiling>16'000'000) {
                if(slot && done.trace.transfer_ready>=now) {
                    costs[cursor]=done.trace.transfer_ready-now;
                    cursor=(cursor+1)%costs.size();
                    if(count<costs.size())++count;
                    lead=scrub_policy::render_lead(ceiling,*std::max_element(costs.begin(),costs.end()),
                                                    count==costs.size());
                } else {
                    lead=ceiling;count=cursor=0;
                }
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
        result.failed=true;
        return result; // Resume the ordinary per-tick renderer.
    }
}
