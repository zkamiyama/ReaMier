// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/transport_policy.hpp"
#include "reamier/viewer_perf.hpp"
#include <ostream>
namespace reamier::perf {
inline void csv(const Capture& capture,std::ostream& out) {
    out<<"capture_id,request_id,event,tick_ns,event_ns,generation,frame,width,height,viewport_w,viewport_h,playing,route,"
          "direct_api_ok,direct_attempt,frame_to_paint,newer_frame_while_pending,submit_ns,worker_begin_ns,worker_end_ns,result_observed";
    for(auto stage:stage_names) out<<','<<stage<<"_wall_ns,"<<stage<<"_count";
    out<<",resident_viewer_hit,presented,present_begin_ns,present_end_ns,sampled_frame,sequence,decodes,composes,clocked,transfer_ready_ns,slot_ns,queue_begin_ns,refresh_ns\n";
    auto relative=[&](Nanoseconds stamp){return stamp ? elapsed(capture.origin(),stamp) : 0;};
    for(std::size_t n=0;n<capture.size();++n) {
        const auto& r=capture[n];
        out<<r.ticket.capture<<','<<r.ticket.id<<','<<event_names[unsigned(r.event)]<<','<<relative(r.ticket.tick)<<','
           <<relative(r.at)<<','<<r.generation<<','<<r.frame<<','<<r.width<<','<<r.height<<','
           <<r.viewer_w<<','<<r.viewer_h<<','<<r.playing<<','<<route_names[unsigned(r.route)]<<','<<r.direct_api_ok<<','
           <<r.surface_attempt<<','<<r.frame_to_paint<<','<<r.newer_frame_requested<<','
           <<relative(r.submitted)<<','<<relative(r.begin)<<','<<relative(r.finished)<<','<<r.result_observed;
        for(const auto& phase:r.phases) out<<','<<phase.wall_ns<<','<<phase.count;
        out<<','<<r.resident_viewer_hit<<','<<transport_policy::presented(r.direct_api_ok,r.frame_to_paint)
           <<','<<relative(r.present_begin)<<','<<relative(r.present_end)<<','<<r.sampled_frame
           <<','<<r.sequence<<','<<r.decodes<<','<<r.composes<<','<<r.clocked
           <<','<<relative(r.transfer_ready)<<','<<relative(r.slot)<<','<<relative(r.queue_begin)<<','<<r.refresh<<'\n';
    }
}
}
