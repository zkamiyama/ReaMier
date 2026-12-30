// SPDX-License-Identifier: GPL-3.0-or-later
// Included by viewer.cpp after the presentation and transport types.
drag::Sample sample_pointer(const drag::Motion& motion) {
#ifdef _WIN32
    // The UI thread validates capture and supplies the client origin. No
    // window messages or REAPER calls from the worker, even on a slow tick.
    if(motion.captured) {
        const bool held=motion.kind==drag::Kind::pan?
            ((GetAsyncKeyState(VK_MBUTTON)|GetAsyncKeyState(VK_RBUTTON))&0x8000):
            (GetAsyncKeyState(VK_LBUTTON)&0x8000);
        POINT p{};
        if(held && GetCursorPos(&p))return motion.at(p.x-motion.originX,p.y-motion.originY);
    }
#endif
    return motion.read();
}

// Navigation cannot change the composition. Keep one completed private
// buffer within its consume callback, once per gesture. No render lock is
// held here. An interruption or missed UI heartbeat releases the buffer.
bool navigate(Done& frame,Work& work,requests::Admission& gate,TransportLog* log,
              TransportWait& wait,perf::Nanoseconds due,perf::Nanoseconds period) {
    auto& target=work.target;
    const auto& input=work.scrub;
    const auto& motion=*input->motion;
    const auto& stamps=frame.result.display_sources;
    const auto live=[&]{return gate.current(work.stamp) && input->fresh();};
    auto row=frame.trace;
    row.route=frame.result.diagnostic.active_backend=="vulkan-software"?
        perf::Route::vulkan_software:perf::Route::vulkan_hardware;
    row.surface_attempt=true;
    return std::move(frame.result.completed).consume([&](VulkanPreview view,int w,int h){
        bool first=true;
        drag::WheelCadence cadence;
        while(live()) {
            const auto now=perf::ns();
            if(scrub_policy::wait_for_sample(first,now,due)){wait.pause(due-now);continue;}
            if(!first)due=scrub_policy::advance(now,due,period);
            const auto p=sample_pointer(motion);
            auto& s=target.viewport;
            if(motion.kind==drag::Kind::zoom) {
                // The counter is a scheduling hint only. The latest scale
                // remains authoritative even if another message arrives.
                const auto delay=cadence.delay(motion.wheelMessages.load(),!first && s.zoom==p.view.zoom,period);
                if(delay && delay<=UINT64_MAX-now)due=now+delay;
            }
            if(!first && s.zoom==p.view.zoom && s.panX==p.view.panX && s.panY==p.view.panY &&
               (motion.kind!=drag::Kind::roi ||
                (s.x0==p.x0 && s.x1==p.x1 && s.y0==p.y0 && s.y1==p.y1)))continue;
            p.apply(s);
            motion.project(p,target.guide);
            if(!first) {
                row.submitted=row.begin=row.finished=now;
                row.decodes=row.composes=0;row.phases={};
            }
            row.sequence=input->shown.load()+1;
            row.present_begin=perf::ns();
            row.direct_api_ok=present(target,view,w,h,[&]{
                row.transfer_ready=perf::ns();
                if(!live() || (stamps && !stamps->empty() && resident::sources(*work.snap)!=*stamps))return false;
                row.queue_begin=perf::ns();
                return input->fresh() && gate.commit(work.stamp,row.queue_begin);
            });
            row.present_end=perf::ns();
            if(!row.direct_api_ok)return !live();
            if(log)log->push({row,false,view.packed_rgba8});
            ++input->shown;
            first=false;
        }
        return true;
    });
}
