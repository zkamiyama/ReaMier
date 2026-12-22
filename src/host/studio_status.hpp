// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace reamier::studio_status {
enum class View { overview, sources, rendering, environment };
enum class SourceState { unknown, empty, problem, preparing, ready };
enum class RenderWait { none, this_project, other_project };
inline constexpr std::size_t issue_limit=4;

constexpr SourceState source_state(bool snapshot,bool tracked,bool problems,bool preparing) {
    return !snapshot ? SourceState::unknown : !tracked ? SourceState::empty :
        problems ? SourceState::problem : preparing ? SourceState::preparing : SourceState::ready;
}
constexpr bool has_frame(bool cpu,bool gpu,bool direct) {return cpu || gpu || direct;}
template<class Backend> constexpr bool changes_backend(Backend current,Backend requested) {return current!=requested;}

struct Sources {
    std::size_t ready=0, preparing=0, missing=0, failed=0, unsupported=0;
    std::size_t count() const {return ready+preparing+missing+failed+unsupported;}
    bool problems() const {return missing!=0 || failed!=0 || unsupported!=0;}
};
struct Readback {
    bool has_snapshot=false, ensure_native_background=false, solo=false, automatic_dissolves=true;
    std::size_t proxy_count=0,non_visual=0;
    Sources sources;
    std::vector<std::string> source_errors;
    bool more_source_errors=false;
    std::string export_error,last_error,backend,last_backend,fallback;
    RenderWait render_wait=RenderWait::none;
    std::uint64_t cpu_frames=0,gpu_frames=0,direct_frames=0;
    std::uint64_t preview_bytes=0,disk_bytes=0,gpu_bytes=0;
    bool compress=false,software_only=false;
    bool preview_auto=false,gpu_auto=false,gpu_known=false;
    std::uint64_t host_total=0,host_available=0,gpu_local=0,gpu_reported=0,gpu_usage=0;
    std::string gpu_kind,gpu_source,preview_folder,feedback_folder,media_folder,cache_error,next_cache;
    int preview_divisor=1;
    bool tools_available=false;
    std::string tools_description,ffmpeg,ffprobe,preparation_error,mlt_libraries,mlt_directory,vulkan_device;
};

inline std::string one_line(std::string_view input,std::size_t limit=220) {
    std::size_t end=input.size();
    const bool clipped=end>limit;
    if(clipped){
        end=limit;
        // Never emit half of a UTF-8 character at the end of a capped line.
        while(end && (static_cast<unsigned char>(input[end])&0xc0)==0x80) --end;
    }
    std::string result;
    result.reserve(end+3);
    for(std::size_t i=0;i<end;++i){
        const auto ch=static_cast<unsigned char>(input[i]);
        result+=ch<32 || ch==127 ? ' ' : input[i];
    }
    if(clipped)result+="...";
    return result;
}
inline const char* title(View view) {
    switch(view){
    case View::overview: return "ReaMier Status: Overview";
    case View::sources: return "ReaMier Status: Media Sources";
    case View::rendering: return "ReaMier Status: Rendering";
    case View::environment: return "ReaMier Status: Environment";
    }
    return "ReaMier Status";
}
inline std::string waiting(RenderWait state) {
    if(state==RenderWait::this_project)return "REAPER Render is waiting for preparation in the current project. Cancel from the Actions list.";
    if(state==RenderWait::other_project)return "A REAPER Render request is queued for a different project.";
    return "No REAPER Render request waiting for preparation.";
}
inline std::string message(View view,const Readback& r) {
    const auto& s=r.sources;
    const auto total=s.count();
    std::string out;
    auto n=[](auto v){return std::to_string(v);};
    auto line=[&](const char* label,const std::string& value){
        if(!value.empty())out+="\n"+std::string(label)+one_line(value);
    };
    switch(view){
    case View::overview:
        switch(source_state(r.has_snapshot,total!=0,s.problems(),s.preparing!=0)){
        case SourceState::unknown:
            out="No project snapshot\nIf this persists, run ReaMier: Refresh video.";break;
        case SourceState::empty:
            out="No tracked media sources\nThis does not describe the Viewer picture; generated layers may still render.";break;
        case SourceState::problem:
            out="Sources need attention\nOpen Status > Media Sources to see missing, failed or unsupported sources.";break;
        case SourceState::preparing:
            out="Preparation in progress\nReopen Media Sources to check progress.";break;
        case SourceState::ready:
            out="All tracked sources are ready\nSource readiness does not confirm a completed render.";break;
        }
        if(r.has_snapshot)out+="\n\nSources ready: "+n(s.ready)+" / "+n(total);
        out+="\n\n"+waiting(r.render_wait);
        if(!r.export_error.empty() || !r.last_error.empty())
            out+="\n\nA diagnostic is recorded. Open Status > Rendering for details.";
        return out;
    case View::sources:
        if(!r.has_snapshot)return "No project snapshot\nSource counts and proxy information are not known. Run ReaMier: Refresh video if this persists.";
        out="Media preparation\n\nReady: "+n(s.ready)+" / "+n(total)+"\nPreparing: "+n(s.preparing)+
            "\nMissing: "+n(s.missing)+"\nFailed: "+n(s.failed)+"\nUnsupported: "+n(s.unsupported)+
            "\n\nActive preview proxies: "+n(r.proxy_count);
        if(r.non_visual)out+="\nSkipped non-visual items: "+n(r.non_visual)+"\nAssociate the original video if extracted audio should contribute picture.";
        for(std::size_t i=0;i<r.source_errors.size() && i<issue_limit;++i)line("- ",r.source_errors[i]);
        if(r.more_source_errors || r.source_errors.size()>issue_limit)out+="\nUse Full diagnostics for more details.";
        return out;
    case View::rendering:
        out="REAPER Render\n"+waiting(r.render_wait)+"\n\nWorker diagnostics";
        line("Configured backend: ",r.backend);
        if(r.software_only)out+="\nSoftware Vulkan only (override)";
        if(has_frame(r.cpu_frames!=0,r.gpu_frames!=0,r.direct_frames!=0))line("Last frame: ",r.last_backend);
        else out+="\nNo frame recorded by the render worker.";
        line("Fallback: ",r.fallback);
        line("Export: ",r.export_error);
        if(r.last_error!=r.export_error)line("Latest error: ",r.last_error);
        if(r.has_snapshot){
            out+=r.ensure_native_background ? "\n\nSound video background: on" : "\n\nSound video background: off";
            out+=r.automatic_dissolves ? "\nAutomatic dissolves: on" : "\nAutomatic dissolves: off";
            if(r.solo)out+="\nVideo solo is active. Use Clear all Video solos to restore other tracks.";
        }
        return out;
    case View::environment:
        out="Video preparation tools";
        if(r.tools_available){line("",r.tools_description);line("FFmpeg: ",r.ffmpeg);line("ffprobe: ",r.ffprobe);}
        else {out+="\nUnavailable";line("",r.preparation_error);}
        out+="\n\nPreview and memory\nRAM: "+n(r.preview_bytes>>20)+" MiB"+(r.preview_auto?" (Auto target)":" (manual)")+
            "\nDisk: "+n(r.disk_bytes>>20)+" MiB"+(r.disk_bytes==0?" (off)":!r.cache_error.empty()?" (unavailable)":"")+
            "\nLZ4: "+(r.compress?"on":"off")+"\nPreview divisor: "+n(r.preview_divisor);
        if(r.host_total) out+="\nDetected RAM: "+n(r.host_total>>20)+" MiB";
        if(r.host_available) out+=" ("+n(r.host_available>>20)+" MiB available now)";
        if(r.preview_auto) out+="\nAuto RAM keeps 2 GiB free; uses up to one-eighth of total and one-third of remaining RAM.";
        out+="\nGPU buffer limit: ";
        if(r.gpu_auto && !r.gpu_known) out+="Auto (waiting for Vulkan device)";
        else out+=n(r.gpu_bytes>>20)+std::string(r.gpu_auto?" MiB (Auto)":" MiB (manual)");
        if(r.gpu_known){
            out+="\nGPU memory source: "+r.gpu_source+"; "+r.gpu_kind;
            if(r.gpu_local) out+="; "+n(r.gpu_local>>20)+" MiB local heap";
            if(r.gpu_reported) out+="; "+n(r.gpu_usage>>20)+"/"+n(r.gpu_reported>>20)+" MiB process usage / driver budget";
            else if(r.gpu_auto)out+="; no live driver budget, conservative cap";
            if(r.gpu_auto && r.gpu_reported)
                out+="\nAuto GPU reserves driver headroom and bounds allocation by adapter type.";
        }
        out+="\n\nRendered disk cache folders";
        line("Preview spill (temporary): ",r.preview_folder);
        line("Feedback checkpoints: ",r.feedback_folder);
        line("Legacy prepared media (separate): ",r.media_folder);
        line("Disk cache unavailable: ",r.cache_error);
        line("Pending restart: ",r.next_cache);
        line("Vulkan device: ",r.vulkan_device);
        line("MLT FFmpeg libraries: ",r.mlt_libraries);
        line("",r.mlt_directory);
        out+="\n\nSound video uses REAPER's native decoder.";
        return out;
    }
    return {};
}
}
