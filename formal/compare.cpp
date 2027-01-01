#include "../src/render/vector_path.hpp"
#include "../src/render/cloner.hpp"
#include "viewer_disk_policy.hpp"
#include "preview_ram_settings.hpp"
#include "ruler_coverage.hpp"
#include "ui_scale.hpp"
#include "reamier/idle_policy.hpp"
#include "reamier/pipeline_policy.hpp"
#include "viewer_meter.hpp"
#include "inline_settings.hpp"
#include "composition_settings.hpp"
#include "reamier/transport_policy.hpp"
#include "reamier/bridge_preview.hpp"
#include "preview_playback.hpp"
#include "reamier/scrub_policy.hpp"
#include "reamier/preview_sync.hpp"
#include "../src/render/playback_policy.hpp"
#include "viewer_display_cache.hpp"
#include "viewer_requests.hpp"
#include "reamier/static_preview.hpp"
#include "reamier/raw_policy.hpp"
#include "../src/render/original_policy.hpp"
#include "../src/render/idle_threads.hpp"
#include "../src/render/cpu_rows.hpp"
#include "../src/render/backend_retry.hpp"
#include "../src/render/fusion.hpp"
#include "reamier/point_registry.hpp"
#include "../src/render/spatial_footprint.hpp"
#include "video_stack.hpp"
#include "viewer_idle_resources.hpp"
#include "viewer_math.hpp"
#include "viewer_drag.hpp"
#include "viewer_viewport.hpp"
#include "viewer_chrome.hpp"
#include "workspace.hpp"
#include "ui_theme.hpp"
#include "toolbar_install.hpp"
#include "tab_strip.hpp"
#include "composition_tabs.hpp"
#include "viewer_scope_policy.hpp"
#include "release_policy.hpp"
#include <cmath>
#include "composition_graph.hpp"
#include "edit_policy.hpp"
#include "font_catalog_policy.hpp"
#include "edit_state.hpp"
#include "runtime.hpp"
#include "reamier/model.hpp"
#include <iostream>
#include <stdexcept>
using namespace reamier;
using host::CompositionGraph;
static_assert(point_effect("reamier.posterize")->parameters[0].native_curve); // Independent integer.
static_assert(!point_effect("reamier.rgb_gain")->parameters[0].native_curve);
static_assert(point_effect("reamier.corner_pin")->parameters[0].native_curve && point_effect("reamier.corner_pin")->parameters[0].vector_curve);
static_assert(!point_effect("reamier.levels")->parameters[0].native_curve);
static_assert(!point_effect("reamier.levels")->parameters[1].native_curve);
static_assert(point_effect("reamier.levels")->parameters[4].native_curve);
static_assert(!point_effect("reamier.shape_fill")->parameters[0].native_curve);
constexpr bool native_field(std::string_view effect,std::string_view key) {
    auto def=point_effect(effect);
    for(int i=0;i<def->count;++i)
        if(def->parameters[i].key==key) return def->parameters[i].native_curve;
    throw "Unknown point field";
}
static_assert(!native_field("reamier.gradient_wipe","map_track"));
static_assert(!native_field("reamier.invert","channel"));
constexpr bool static_hdr_triplet(std::string_view effect, int count) {
    const auto* def=point_effect(effect);
    for (int n=0;n<count;++n) {
        const auto& p=def->parameters[n];
        if (p.native_curve || p.vector_curve || p.low!=-65504 || p.high!=65504) return false;
    }
    return true;
}
static_assert(static_hdr_triplet("reamier.fill",3));
static_assert(static_hdr_triplet("reamier.gradient_map",9));
static_assert(native_field("reamier.fill","mix"));
static std::string id(int n) { return n ? std::to_string(n) : ""; }
static bool accepted(Scene& s) {
    try { validate_scene(s); return true; }
    catch (const std::invalid_argument&) { return false; }
}
static Clip layer(int n, int parent=0) {
    Clip c;
    c.id=c.participant_id=id(n);
    c.parent=id(parent);
    c.kind=LayerKind::controller;
    c.range={0,1};
    return c;
}
int main() {
    int sides[16]={0,1,2,3,4,4,4,4,4,4,4,4,4,4,4,4};
    auto videoLayout=rm_workspace::plan(sides);
    int upper[16]={0,1,3,0,0,0,0,0,0,0,0,0,2,2,2,4};
    auto three=rm_workspace::plan(upper);
    if(videoLayout.project!=1 || videoLayout.controls!=3 || videoLayout.viewer!=2 ||
       videoLayout.log!=0 || three.project!=12 || three.controls!=14 ||
       three.viewer!=13 || three.log!=0) return 3;
    for(auto& side:sides) side=-1;
    sides[9]=0;
    auto shared=rm_workspace::plan(sides);
    if(shared.project!=9 || shared.controls!=9 || shared.log!=9 || shared.viewer!=9) return 4;
    std::string op;
    int cases=0, errors=0;
    while (std::cin>>op) {
        Scene scene;
        scene.tracks.resize(1);
        scene.tracks.front().id="track";
        auto& clips=scene.tracks.front().clips;
        CompositionGraph graph;
        auto edge=[&](int i,int j) {
            graph.link(id(i),id(j));
            auto c=layer(int(clips.size())+1);
            c.kind=LayerKind::composition;
            c.owner=id(i);
            c.source_id=id(j);
            clips.push_back(c);
        };
        int a=0,b=0,c=0,d=0,v=0,w=0;
        bool ok=false;
        if (op=="syncPosition") {
            std::cin>>a>>b>>c>>d>>v;
            const auto t=preview_sync::position(a/1.e6,b,d&1,d&2,c/1000.,1.,1.1);
            ok=std::abs(t*1.e6-v)<1.e-5;
        } else if (op=="syncSetting") {
            std::cin>>a>>b>>c>>d>>v;
            const auto text=std::to_string(a)+(b?"":"x");
            int old=41;
            ok=preview_sync::read_ms(text,old)==bool(c) && old==d && preview_sync::parse_ms(text)==v;
        } else if (op=="fontCatalog") {
            std::cin>>a>>b>>c>>d>>v;
            ok=reamier::fonts::start_scan(a,b,c)==bool(d) && reamier::fonts::replace(a,c)==bool(v);
        } else if (op=="pipelineCacheId") {
            std::cin>>a>>b>>c>>d>>v;
            const auto first=pipeline::cache_id(a), second=pipeline::cache_id(b);
            ok=first==c && second==d && (first==second)==bool(v);
        } else if (op=="pipelineShow") {
            std::uint64_t elapsed;
            std::cin>>a>>b>>elapsed>>v;
            ok=pipeline::show(a,b,elapsed)==bool(v);
        } else if (op=="pipelinePermit") {
            std::cin>>a>>b>>c>>d>>v;
            ok=pipeline::permit(a,b,c,d)==bool(v);
        } else if (op=="pipelineReusable") {
            std::uint64_t bytes;
            std::cin>>a>>b>>c>>bytes>>v;
            ok=pipeline::reusable(a,b,c,bytes)==bool(v);
        } else if (op=="pipelinePublish") {
            std::cin>>a>>b>>c>>v>>w;
            const bool publish=pipeline::publish(a,b,c);
            ok=publish==bool(v) && (publish ? 17 : (c ? 42 : 0))==w;
        } else if (op=="dragInteractive") {
            std::cin>>a>>v;
            ok=scrub_policy::interactive(a&1,a&2,a&4,a&8,a&16,a&32)==bool(v);
        } else if (op=="dragDefer") {
            std::cin>>a>>v;
            ok=scrub_policy::defer_update(a&1,a&2,a&4)==bool(v);
        } else if (op=="dragGuide") {
            std::cin>>a>>v;
            ok=scrub_policy::guide_action(a&1,a&2,a&4,a&8)==unsigned(v);
        } else if (op=="playInput") {
            std::cin>>a>>v;
            ok=scrub_policy::allow_playback_input(a&1,a&2,a&4,a&8)==bool(v);
        } else if (op=="playRoute") {
            std::cin>>a>>v;
            ok=scrub_policy::play_route(a&1,a&2,a&4,a&8)==bool(v);
        } else if (op=="playTransient") {
            std::cin>>a>>v;
            ok=scrub_policy::transient_frame(a&1,a&2)==bool(v);
        } else if (op=="playRetain") {
            std::cin>>a>>v;
            ok=scrub_policy::may_retain_scene(a&1,a&2,a&4)==bool(v);
        } else if (op=="playValid") {
            std::cin>>a>>v;
            ok=scrub_policy::valid_preview(a&1,a&2,a&4,a&8)==bool(v);
        } else if (op=="playRelease") {
            std::cin>>a>>v>>w>>b;
            const bool valid=scrub_policy::valid_preview(a&1,a&2,a&4,a&8);
            const bool commit=scrub_policy::guide_action(valid,a&16,a&32,a&64)==2;
            ok=(commit?57:41)==v && (commit?2:1)==w && (commit?41:19)==b;
        } else if (op=="playGuide") {
            std::cin>>a>>v;
            ok=scrub_policy::allow_guide(a&1,a&2,a&4,a&8,a&16)==bool(v);
        } else if (op=="panelFresh" || op=="staleGuide" || op=="guideEditable" || op=="inlineCut") {
            // Exercised by the production Lua handlers in the panel and inline editor tests.
            std::string line;
            std::getline(std::cin,line);
            continue;
        } else if (op=="holdSource") {
            std::cin>>a>>v;
            const bool hold=scrub_policy::hold_source(a&1,a&2);
            ok=hold==bool(v) && raw_policy::exact_source(true,false,hold,hold,false)==bool(v) &&
               raw_policy::exact_source(true,false,true,hold,true) &&
               raw_policy::exact_source(true,true,false,hold,false);
        } else if (op=="stagePixels") {
            std::cin>>a>>v;
            ok=scrub_policy::stage_pixels(a&1,a&2,a&4,a&8)==bool(v);
        } else if (op=="renderLead") {
            std::uint64_t cap,peak,expected;
            std::cin>>cap>>peak>>a>>expected;
            ok=scrub_policy::render_lead(cap,peak,a)==expected;
        } else if (op=="retireClockEnd") {
            std::uint64_t oldEpoch,newEpoch,current,now,deadline;
            std::cin>>a>>oldEpoch>>newEpoch>>current>>now>>deadline>>v;
            const rv::requests::ClockEnd old{{oldEpoch,1,0,bool(a&2)},bool(a&1)};
            const rv::requests::Stamp next{newEpoch,2,deadline,bool(a&8)};
            ok=rv::requests::retire_clock_end(old,next,a&4,current,now)==bool(v);
        } else if (op=="clockSample") {
            std::uint64_t delta,phase;
            std::cin>>a>>delta>>phase>>v;
            ok=scrub_policy::clock_sample(a&1,a&2,a&4,delta,phase)==bool(v);
            if(!ok && errors<5)std::cerr<<"sample "<<a<<" delta "<<delta<<" phase "<<phase<<" expected "<<v<<"\n";
        } else if (op=="recoverClock") {
            std::uint64_t delta,phase;
            std::cin>>a>>b>>delta>>phase>>v;
            ok=scrub_policy::recover_clock(a&1,a&2,a&4,a&8,b/1000.,a&16,delta,phase,a&32)==bool(v);
            if(!ok && errors<5)std::cerr<<"recoverClock "<<a<<" "<<b<<" delta "<<delta
                                        <<" phase "<<phase<<" expected "<<v<<"\n";
        } else if (op=="settledPair") {
            std::uint64_t delta,phase,combined,block,half;
            std::cin>>a>>delta>>phase>>combined>>block>>half>>v;
            ok=scrub_policy::settled_pair(a&1,a&2,delta,phase,combined,block,half)==bool(v);
            if(!ok && errors<5)std::cerr<<op<<" "<<a<<" "<<delta<<" "<<phase<<" "<<combined
                                        <<" "<<block<<" "<<half<<" expected "<<v<<"\n";
        } else if (op=="phaseThreshold") {
            std::uint64_t half,block,expected;
            std::cin>>half>>block>>expected;
            ok=scrub_policy::phase_threshold(half,block)==expected;
        } else if (op=="allowPresent") {
            std::uint64_t observed,planned;
            std::cin>>observed>>planned>>v;
            ok=scrub_policy::allow_present(observed,planned)==bool(v);
        } else if (op=="confirmPhase") {
            std::uint64_t count,error,half;
            std::cin>>a>>count>>error>>half>>v;
            ok=scrub_policy::confirm_phase(a&1,a&2,count,error,half)==bool(v);
        } else if (op=="directDisplay") {
            std::cin>>a>>v;
            ok=scrub_policy::direct_display(a&1,a&2,a&4,a&8,a&16)==bool(v);
        } else if (op=="playGrid") {
            std::uint64_t period,refresh;
            std::cin>>a>>period>>refresh>>v;
            ok=scrub_policy::one_to_one(a,period,refresh)==bool(v);
            if(!ok && errors<5)std::cerr<<"live "<<a<<" period "<<period<<" refresh "<<refresh<<" expected "<<v<<"\n";
        } else if (op=="dragMappedView") {
            std::cin>>a>>v;
            ok=scrub_policy::mapped_view(a&1,a&2,a&4,a&8)==bool(v);
        } else if (op=="dragReuseImage") {
            std::cin>>a>>v;
            ok=scrub_policy::reuse_image(a&1,a&2,a&4)==bool(v);
        } else if (op=="dragAcceptRelease") {
            std::cin>>a>>v;
            ok=scrub_policy::accept_release(a&1,a&2)==bool(v);
        } else if (op=="dragWait") {
            std::uint64_t now,due;
            std::cin>>a>>now>>due>>v;
            ok=scrub_policy::wait_for_sample(a,now,due)==bool(v);
        } else if (op=="dragWheelActive") {
            std::uint64_t age;
            std::cin>>a>>age>>v;
            ok=scrub_policy::wheel_active(a,age)==bool(v);
        } else if (op=="dragWheelDelay") {
            std::uint64_t period,expected;
            std::cin>>a>>period>>expected;
            const auto delay=scrub_policy::wheel_delay(a&1,a&2,a&4,period);
            ok=delay==expected;
            if(!ok && errors<5)std::cerr<<"period "<<period<<" delay "<<delay<<" expected "<<expected<<"\n";
        } else if (op=="dragWheel") {
            std::cin>>a>>b>>v>>w;
            const int steps=scrub_policy::wheel_steps(a+b);
            ok=steps==v && a+b-120*steps==w;
        } else if (op=="dragZoom") {
            std::cin>>a>>b>>v;
            ok=std::abs(2000.*rv::drag::wheel(a/100.,b)-v)<1e-8;
        } else if (op=="dragPan" || op=="dragInterval") {
            std::cin>>a>>b>>c>>d;
            rv::drag::Motion motion;
            motion.view={1920,1080,3840,2160,1,0,0,0};
            motion.start={a,b};
            motion.move(9,9); // Replaced before the next sample.
            motion.move(b,a);
            if(op=="dragPan") {
                motion.kind=rv::drag::Kind::pan;
                motion.view.panX=13;motion.view.panY=-41;
                const auto p=motion.read();
                ok=p.view.panX==c && p.view.panY==d;
            } else {
                std::cin>>v>>w;
                motion.kind=rv::drag::Kind::roi;
                struct Bounds {
                    double zoom=1,panX=0,panY=0;
                    int x0=10,y0=10,x1=20,y1=20;
                } bounds;
                motion.read().apply(bounds);
                ok=bounds.x0==c && bounds.y0==d && bounds.x1==v && bounds.y1==w;
            }
        } else if (op=="dragVisible") {
            int x0,y0,x1,y1;
            std::cin>>a>>b>>c>>x0>>y0>>x1>>y1>>v;
            ok=rv::viewport::visible(a,b,3840,2160,c,x0,y0,x1,y1)==bool(v);
        } else if (op=="scrubStable") {
            std::uint64_t before,after;
            std::cin>>before>>after>>v;
            ok=scrub_policy::stable(before,after)==bool(v);
        } else if (op=="scrubSampleCursor") {
            std::cin>>a>>b>>c>>d>>w>>v;
            ok=scrub_policy::sample_cursor(a,b,c,d,w)==bool(v);
        } else if (op=="scrubSelect") {
            std::uint64_t before,after;
            std::cin>>a>>b>>c>>d>>before>>after>>v;
            const bool stable=scrub_policy::stable(before,after);
            ok=(scrub_policy::sample_cursor(a,b,c,stable,d) ? -17 : 42)==v;
        } else if (op=="scrubPhase") {
            std::uint64_t now,vblank,period,expected;
            std::cin>>now>>vblank>>period>>expected;
            const auto actual=scrub_policy::phase(now,vblank,period);
            ok=actual==expected;
            if(!ok && errors<5) std::cerr<<"phase("<<now<<","<<vblank<<","<<period
                                       <<") returned "<<actual<<", expected "<<expected<<"\n";
        } else if (op=="scrubMailbox") {
            std::cin>>a>>b>>v;
            ok=scrub_policy::mailbox(a,b)==bool(v);
        } else if (op=="scrubTenths") {
            int value,anchor,x,step,low,high;
            std::cin>>value>>anchor>>x>>step>>low>>high>>a>>b>>v;
            const auto result=scrub_policy::adjust(value,anchor,x,step,low,high,a,b);
            ok=std::abs(result*10-v)<1e-9;
        } else if (op=="scrubReuse") {
            std::cin>>a>>b>>c>>v;
            ok=scrub_policy::reuse(a,b,c)==bool(v);
        } else if (op=="scrubLive") {
            std::uint64_t now,heartbeat,limit;
            std::cin>>a>>b>>c>>now>>heartbeat>>limit>>v;
            ok=scrub_policy::live(a,b,c,now,heartbeat,limit)==bool(v);
        } else if (op=="scrubCanShow") {
            std::cin>>a>>b>>c>>d>>v;
            ok=scrub_policy::can_show(a,b,c,d)==bool(v);
        } else if (op=="scrubEligible") {
            std::cin>>a>>b>>c>>d>>w>>v;
            ok=scrub_policy::eligible(a,b,c,d,w)==bool(v);
        } else if (op=="rawExactSource") {
            std::cin>>a>>b>>c>>d>>w>>v;
            ok=raw_policy::exact_source(a,b,c,d,w)==bool(v);
        } else if (op=="rawDirectInput") {
            std::cin>>a>>b>>c>>d>>w>>v;
            ok=raw_policy::direct_input(a,b,c,d,w)==bool(v);
        } else if (op=="scrubAdvance") {
            std::uint64_t now,due,period,expected;
            std::cin>>now>>due>>period>>expected;
            ok=scrub_policy::advance(now,due,period)==expected;
        } else if (op=="frameDeadline") {
            std::uint64_t sample,next,expected;
            std::cin>>sample>>next>>expected;
            ok=transport_policy::frame_deadline(sample,next)==expected;
        } else if (op=="playbackFrame") {
            std::int64_t f,first,after,expected;
            std::cin>>a>>f>>first>>after>>expected;
            ok=transport_policy::playback_frame(a,f,first,after)==expected;
        } else if (op=="armSlot") {
            std::uint64_t armed,target,now,expected; std::cin>>armed>>target>>now>>expected;
            ok=transport_policy::arm_slot(armed,target,now)==expected;
        } else if (op=="evictBefore") {
            std::uint64_t left,right; std::cin>>a>>b>>left>>right>>v;
            ok=bridge_preview::evict_before(a,b,left,right)==bool(v);
        } else if (op=="bridgeSlots") {
            std::uint64_t pixels,limit; unsigned expected;
            std::cin>>a>>pixels>>limit>>expected;
            ok=bridge_preview::slots(a,pixels,limit)==expected;
        } else if (op=="hostHeapOrder") {
            std::cin>>a>>b>>c>>v;
            ok=host_heap_order(a,b,c)==v;
        } else if (op=="wakeTarget") {
            std::uint64_t slot,refresh,prior,delay,expected,updated;
            std::cin>>slot>>refresh>>prior>>delay>>expected>>updated;
            ok=transport_policy::wake_target(slot,refresh,prior)==expected &&
               transport_policy::wake_estimate(prior,delay)==updated;
        } else if (op=="bridgeHorizon") {
            unsigned elapsed,expected; std::cin>>elapsed>>expected;
            ok=bridge_preview::horizon(elapsed)==expected;
        } else if (op=="bridgePlan") {
            unsigned code;
            std::cin>>a>>code>>v;
            ok=bridge_preview::plan(a&1,a&2,a&4,a&8,a&16)==code &&
                bridge_preview::deliver(a&1,a&4,a&16)==bool(v);
        } else if (op=="bridgeStable") {
            std::uint64_t before,after;
            std::cin>>before>>after>>v;
            ok=host::PreviewPlayback::stable(before,after)==bool(v);
        } else if (op=="handoffTarget") {
            std::uint64_t due,refresh,expected;
            std::cin>>a>>due>>refresh>>expected;
            const auto got=transport_policy::handoff_target(a,due,refresh);
            ok=got==expected;
            if(!ok && errors<5)std::cerr<<op<<" "<<a<<" "<<due<<" "<<refresh<<" expected "<<expected<<" got "<<got<<"\n";
        } else if (op=="eligibleSlot") {
            std::uint64_t slot,deadline,expected;
            std::cin>>slot>>deadline>>expected;
            ok=transport_policy::eligible_slot(slot,deadline)==expected;
        } else if (op=="chooseSlot") {
            std::uint64_t desired,earlier,refresh,predicted,expected;
            std::cin>>desired>>earlier>>refresh>>predicted>>expected;
            ok=transport_policy::choose_slot(desired,earlier,refresh,predicted)==expected;
        } else if (op=="mergeDispatch") {
            int mode,base,encoded;
            std::cin>>mode>>base>>encoded;
            const auto merge=Merge(mode);
            ok=merge_dispatch(base,merge)==encoded && parse_merge(merge_name(merge))==merge;
        } else if (op=="mergeOpaque" || op=="mergeCoverage") {
            int mode,x,y,expected;
            std::cin>>mode>>x>>y>>expected;
            const bool alpha=op=="mergeCoverage";
            ok=4*merge_channel(mode,x*.5f,alpha?x*.5f:1.f,y*.5f,alpha?y*.5f:1.f,alpha)==expected;
        } else if (op=="previewRam") {
            std::uint64_t total,used,avail,nominal,limit;
            std::cin>>total>>used>>avail>>nominal>>limit;
            auto quota=std::make_shared<preview_ram::Quota>();
            quota->configure(used,false);
            const auto held=preview_ram::Lease::take(quota,preview_ram::Tier::history,used);
            quota->configure(0,true);
            quota->observe([&]{return preview_ram::HostRam{total,avail};});
            ok=quota->configured_history()==nominal && quota->limit(preview_ram::Tier::history)==limit &&
               quota->used(preview_ram::Tier::history)==used;
        } else if (op=="previewRamSample") {
            using namespace preview_ram;
            std::uint64_t total,opening,retired,added,avail,request,cap;
            bool fits;
            std::cin>>total>>opening>>retired>>added>>avail>>request>>cap>>fits;
            auto quota=std::make_shared<Quota>();
            quota->configure(opening+added,true);
            auto held=Lease::take(quota,Tier::history,opening);
            Lease late;
            bool retired_ok=true;
            quota->observe([&]{
                if(retired)retired_ok=held.resize(opening-retired);
                late=Lease::take(quota,Tier::history,added);
                return HostRam{total,avail};
            });
            ok=retired_ok && quota->used(Tier::history)==opening-retired+added &&
                quota->limit(Tier::history)==cap && bool(Lease::take(quota,Tier::history,request))==fits;
        } else if (op=="settingsKey") {
            std::string key;
            int owned;
            std::cin>>key>>owned;
            ok=host::composition_settings::owned(key)==bool(owned);
        } else if (op=="settingsPolicy") {
            int mask,write,restore;
            std::cin>>mask>>write>>restore;
            ok=host::composition_settings::should_write(mask&1,mask&2,mask&4,mask&8)==bool(write)
                && host::composition_settings::restore(mask&1,mask&2,mask&4)==bool(restore);
        } else if (op=="inlineToken") {
            std::uint64_t last,expected;
            std::cin>>last>>expected;
            ok=host::inline_settings::next_token(last)==expected;
        } else if (op=="inlineAccept") {
            int mask,expected;
            std::cin>>mask>>expected;
            ok=host::inline_settings::can_apply(mask&1,mask&2,mask&4,mask&8,mask&16)==bool(expected);
        } else if (op=="viewerMeter") {
            std::uint64_t step,shown,drops;
            std::cin>>a>>b>>c>>step>>shown>>drops;
            auto delta=rv::meter::delta(a,b,c,step);
            ok=delta.shown==shown && delta.dropped==drops;
        } else if (op=="transportCanPresent") {
            std::uint64_t now,target,deadline;
            std::cin>>a>>b>>now>>target>>deadline>>v;
            ok=transport_policy::can_present(a,b,now,target,deadline)==bool(v);
        } else if (op=="transportCanIssue") {
            std::uint64_t sequence;
            std::cin>>a>>sequence>>v;
            ok=transport_policy::can_issue(a,sequence)==bool(v);
        } else if (op=="transportLive") {
            std::uint64_t now,sampled,horizon;
            std::cin>>a>>b>>c>>now>>sampled>>horizon>>v;
            ok=transport_policy::live(a,b,c,now,sampled,horizon)==bool(v);
        } else if (op=="transportAdvance") {
            std::int64_t first,after,frame,expected;
            std::uint64_t steps;
            std::cin>>first>>after>>frame>>steps>>expected;
            ok=transport_policy::advance(first,after,frame,steps)==expected;
        } else if (op=="transportPresented") {
            std::cin>>a>>b>>v;
            ok=transport_policy::presented(a,b)==bool(v);
        } else if (op=="compClick") {
            std::cin>>a>>v;
            ok=rm_workspace::composition_click(a&1,a&2,a&4,a&8,a&16,a&32)==bool(v);
        } else if (op=="thumbReuse") {
            std::cin>>a>>v;
            ok=rm_workspace::thumbnail_reuse(a&1,a&2,a&4,a&8)==bool(v);
        } else if (op=="idleThreads") {
            unsigned ordinary,expected;
            std::cin>>a>>ordinary>>expected;
            ok=idle_policy::threads(a,ordinary)==expected;
        } else if (op=="previewScale") {
            std::cin>>a>>b>>c>>d>>v;
            ok=rv::preview_scale(a,b,c)==d && rv::preview_extent(b,d)==v;
        } else if (op=="overGrid") {
            unsigned alpha,bg,expected;
            std::cin>>a>>b>>c>>alpha>>bg>>expected;
            ok=rv::viewport::backdrop(a,b,c)==bg && rv::viewport::over(alpha,alpha,bg)==expected;
        } else if (op=="idleBackoff") {
            std::uint64_t elapsed,expected;
            std::cin>>elapsed>>expected;
            ok=rv::idle::backoff_ns(elapsed)==expected;
        } else if (op=="idleAdmit") {
            int e,f,g;
            std::cin>>a>>b>>c>>d>>e>>f>>g>>v;
            ok=idle_policy::admit(a,b,c,d,e,f,g)==bool(v);
        } else if (op=="idlePublish") {
            std::cin>>a>>b>>c>>d>>w>>v;
            ok=idle_policy::publish(a,b,c,d,w)==bool(v);
        } else if (op=="idleHit") {
            std::cin>>a>>b>>c>>d>>v;
            ok=idle_policy::hit(a,b,c,d)==bool(v);
        } else if (op=="idleTarget") {
            std::int64_t first,after,cursor,expected;
            std::uint64_t offset;
            std::cin>>first>>after>>cursor>>offset>>expected;
            ok=idle_policy::target(first,after,cursor,offset)==expected;
        } else if (op=="idleUntouched") {
            std::int64_t first,after,dirty_first,dirty_after;
            std::cin>>first>>after>>dirty_first>>dirty_after>>v;
            ok=idle_policy::untouched(first,after,dirty_first,dirty_after)==bool(v);
        } else if (op=="rawRetry") {
            std::cin>>a>>b>>c>>v;
            ok=raw_policy::retry(bool(a),bool(b),bool(c))==bool(v);
        } else if (op=="rawRetain") {
            std::cin>>a>>b>>v;
            ok=raw_policy::retain(bool(a),bool(b))==bool(v);
        } else if (op=="rawReusable") {
            std::cin>>a>>b>>c>>d>>w>>v;
            ok=raw_policy::reusable(bool(a),bool(b),bool(c),bool(d),bool(w))==bool(v);
        } else if (op=="rawStable") {
            std::cin>>a>>b>>c>>d>>v;
            ok=raw_policy::stable(bool(a),bool(b),bool(c),bool(d))==bool(v);
        } else if (op=="rawPrefix") {
            std::size_t index,cut;
            std::cin>>index>>cut>>a>>v;
            ok=raw_policy::prefix(index,cut,bool(a))==bool(v);
        } else if (op=="rawAdmit") {
            std::uint64_t used,bytes,limit;
            std::cin>>used>>bytes>>limit>>v;
            ok=raw_policy::admit(used,bytes,limit)==bool(v);
        } else if (op=="rawCovered") {
            std::int64_t top,bottom,first,after,halo;
            std::cin>>top>>bottom>>first>>after>>halo>>v;
            ok=raw_policy::covered(top,bottom,first,after,halo)==bool(v);
        } else if (op=="staticBound") {
            std::int64_t first,after,boundary,expected;
            std::cin>>first>>after>>boundary>>a>>expected;
            ok=static_preview::bound(first,after,boundary,bool(a))==expected;
        } else if (op=="staticExtend") {
            std::size_t count,position,expected;
            std::cin>>count>>position>>a>>expected;
            ok=static_preview::extend(count,position,bool(a))==expected;
        } else if (op=="staticDecoder") {
            std::cin>>a>>b>>c>>v;
            ok=static_preview::reopen(bool(a),bool(b),bool(c))==bool(v);
        } else if (op=="staticGroup") {
            std::cin>>a>>b>>c>>v;
            ok=static_preview::group_match(bool(a),bool(b),bool(c))==bool(v);
        } else if (op=="staticRead" || op=="staticReopen") {
            const bool reopen=op=="staticReopen";
            std::int64_t first,after,frame;
            std::cin>>first>>after>>frame>>a>>b>>v>>w;
            auto quota=std::make_shared<preview_ram::Quota>();
            quota->configure(4,false);
            rv::ram::Cache cache;
            cache.scope(1,quota);
            auto entry=cache.reserve(1,1);
            if(!entry)return 5;
            entry->canvas.push_back(17);
            if(!cache.commit(first,entry,true,true,reopen?first+1:after))return 6;
            if(reopen) {
                const auto previous=cache.inventory();
                cache.extend(first,after,cache.lookup(first));
                if(previous->current)return 7;
            }
            const auto report=cache.inventory();
            const auto count=std::uint64_t(after-first);
            const auto hit=cache.lookup(frame);
            ok=static_preview::contains(first,after,frame,bool(a),bool(b))==bool(w) &&
               report->bytes==unsigned(v) && quota->used(rv::ram::tier)==unsigned(v) &&
               rv::ram::contiguous(*report,{first,count+1})==count &&
               (a && b && hit ? hit->canvas.at(0) : 0)==unsigned(w) && (!hit || hit==entry);
        } else if (op=="ram8Duplicate") {
            std::uint64_t used,bytes,limit,remaining;
            std::cin>>used>>bytes>>limit>>remaining>>v;
            ok=preview_ram::can_duplicate(used,bytes,limit,remaining)==bool(v);
        } else if (op=="ram8Disk") {
            std::uint64_t bytes,bridge,checkpoints,viewer;
            std::cin>>bytes>>a>>bridge>>checkpoints>>viewer;
            const auto shares=disk_shares(bytes,a);
            ok=shares.bridge==bridge && shares.checkpoints==checkpoints && shares.viewer==viewer;
        } else if (op=="ram8Prefix") {
            std::cin>>a>>b>>v;
            rv::ram::Inventory inventory;
            inventory.spans={{3,9},{12,18}};
            // Same shape on each side of a hole, then withdraw the report.
            ok=rv::ram::contiguous(inventory,{a,unsigned(b)})==unsigned(v) &&
               rv::ram::contiguous(inventory,{9+a,unsigned(b)})==unsigned(v);
            inventory.current=false;
            ok=ok && rv::ram::contiguous(inventory,{a,unsigned(b)})==0;
        } else if (op=="ram8Commit") {
            std::cin>>a>>b>>c>>d>>w>>v;
            auto quota=std::make_shared<preview_ram::Quota>();
            quota->configure(8,false);
            rv::ram::Cache cache;
            cache.scope(1,quota);
            auto entry=cache.reserve(1,1);
            if(!entry)return 5;
            if(w)entry->canvas.push_back(17);
            if(d==0) {
                quota=std::make_shared<preview_ram::Quota>();
                quota->configure(8,false);
            }
            cache.scope(c?1:2,quota);
            if(d==2)cache.clear();
            if(d==3) {
                quota->configure(0,false);
                cache.scope(1,quota);
                quota->configure(8,false);
            }
            const bool committed=cache.commit(0,entry,a,b);
            const auto saved=cache.lookup(0);
            ok=committed==bool(v) && (saved?saved->canvas.at(0):0)==unsigned(v);
        } else if (op=="ram8Range") {
            std::cin>>a>>b>>c>>d>>v>>w;
            const auto frames=rv::ram::selection(a/1000.,b/1000.,Time(c,d));
            ok=frames.first==v && frames.count==unsigned(w);
        } else if (op=="ram8Capacity") {
            std::cin>>a>>b>>c>>v;
            ok=rv::ram::capacity(a,b,c)==unsigned(v);
        } else if (op=="ram8Publish") {
            std::cin>>a>>b>>c>>d>>v;
            ok=rv::ram::publish(a,b,c,d)==bool(v);
        } else if (op=="ram8Start") {
            std::cin>>a>>b>>c>>v;
            ok=rv::ram::start(a,b,c)==bool(v);
        } else if (op=="ram8Loop") {
            std::cin>>a>>b>>c>>v;
            ok=rv::ram::loop(a,b,c)==v;
        } else if (op=="originalWorkers") {
            std::cin>>a>>b>>c>>v;
            ok=original::worker_count(a,b,c)==unsigned(v);
        } else if (op=="originalSplit") {
            std::cin>>a>>b>>c>>d>>v;
            ok=original::split_hint(a,b,c,d/1000.)==bool(v);
        } else if (op=="packedPreview") {
            std::cin>>a>>b>>c>>d>>w>>v;
            ok=original::packed_preview(a,b,c,d,w)==bool(v);
        } else if (op=="aheadDeliver") {
            std::cin>>a>>b>>c>>d>>v;
            ok=original::ahead_deliver(a,b,c,d)==bool(v);
        } else if (op=="aheadReserve") {
            std::cin>>a>>b>>c>>d>>v;
            ok=original::ahead_reserve(a,b,c,d)==bool(v);
        } else if (op=="originalCharge") {
            std::cin>>a>>b>>c>>v;
            ok=original::can_charge(b*1048576ULL,c*1048576ULL,original::history_limit(a))==bool(v);
        } else if (op=="originalAlpha") {
            std::cin>>a>>b>>c>>v;
            ok=original::alpha_can_present(a,b,c)==bool(v);
        } else if (op=="mid") {
            std::cin>>a>>b>>v;
            ok=std::floor(frame_center_seconds(a,b)*b)==v;
        } else if (op=="reuse" || op=="plugin") {
            std::cin>>a>>b>>c>>v;
            ok=op=="reuse" ? reuse_graph(a,b,c)==bool(v) : select_plugin(a,b,c)==size_t(v);
        } else if (op=="graph" || op=="empty") {
            if (op=="empty") edge(1,0);
            else {
                std::cin>>a;
                for (int i=0;i<9;++i) if (a&(1<<i)) edge(i/3+1,i%3+1);
            }
            std::cin>>v;
            ok=graph.valid()==v && accepted(scene)==v;
        } else if (op=="chain") {
            std::cin>>a>>v>>w;
            for (int i=0;i<a;++i) edge(i,i+1);
            ok=graph.valid()==v && accepted(scene)==v;
            clips.clear();
            for (int i=0;i<=a;++i) clips.push_back(layer(i+1,i));
            ok=ok && accepted(scene)==w;
        } else if (op=="parents") {
            std::cin>>a>>b>>c>>d>>v;
            clips={layer(1,a),layer(2,b),layer(3,c)};
            clips.back().owner=id(d);
            ok=accepted(scene)==v;
        } else if (op=="split") {
            std::cin>>a>>b>>c>>v>>w;
            auto item=layer(1);
            item.range={a,b};
            item.mapping.timeline_origin=a;
            item.mapping.source_origin=3;
            item.mapping.rate=-2;
            item.effects.push_back(Effect{"original","reamier.opacity"});
            try {
                auto pair=split_clip(item,c,{"2","take",{"copy"}});
                ok=v && pair.left.range==TimeRange{a,c} && pair.right.range==TimeRange{c,b}
                    && pair.right.mapping.source_time(c)==Time(w)
                    && pair.left.effects.front().id=="original" && pair.right.effects.front().id=="copy";
            } catch (const std::invalid_argument&) { ok=!v; }
        } else if (op=="root") {
            std::cin>>a>>b>>c>>v;
            int target=1;
            for (int i=0;i<a;++i)
                target=host::live_root(2,true,target,[](int){return true;});
            ok=host::live_root(a ? 2 : 1,a!=0,target,[&](int n){return n==1 ? b : c;})==v;
        } else if (op=="ready") {
            std::cin>>a>>v;
            host::PreparedProject state;
            if (a&1) state.error="capture";
            if (a&2) state.export_error="blocked";
            state.pending=a&4;
            ok=state.ready()==v;
        } else if (op=="window") {
            long long start=0,end=0;
            std::cin>>start>>end>>v;
            try {
                auto bounds=host::automation_window(start,end,1);
                ok=v && bounds.first==start && bounds.second==end;
            } catch (const std::invalid_argument&) { ok=!v; }
        } else if (op=="adjust") {
            std::cin>>a>>v;
            auto adjustment=layer(1);
            adjustment.kind=LayerKind::adjustment;
            adjustment.owner=id(a&1);
            clips.push_back(adjustment);
            auto& track=scene.tracks.front();
            track.folder=id((a>>1)&1);
            ok=(track.folder==id(a>>3) && !scoped_track(track,id((a>>2)&1)).clips.empty())==v;
        } else if (op=="fx") {
            std::cin>>a>>v;
            std::vector<Effect> fx{{"1","reamier.brightness"},{"2","reamier.brightness"}};
            if (a%2) std::swap(fx[0],fx[1]);
            ok=true;
            for (auto& effect : fx) {
                effect.parameters["gain"]=0;
                auto evaluated=evaluate_effect(effect,0,[&](auto key,auto,auto){return key=="1" ? a : -1;});
                ok=ok && evaluated.parameters.at("gain")== (effect.id=="1" ? v : -1);
            }
        } else if (op=="history") {
            std::cin>>a>>v>>w;
            auto& track=scene.tracks.front();
            auto original=layer(1);
            original.take_id="take1";
            original.source_id="asset";
            original.kind=LayerKind::media;
            original.range={0,20};
            clips.push_back(original);
            const auto before=host::reconcile_edits(track,{},{});
            auto edited=track;
            edited.clips.front().range.end=a;
            auto right=original;
            right.range.start=a;
            right.mapping.timeline_origin=right.mapping.source_origin=a;
            right.id="2";
            right.take_id="take2";
            right.stack_order=1;
            edited.clips.push_back(right);
            auto inherited=before.item_state;
            inherited["2"]=inherited.at("1");
            auto split=edited;
            auto after=host::reconcile_edits(split,inherited,before.track_state);
            auto undone=host::reconcile_edits(track,before.item_state,before.track_state);
            auto redone=host::reconcile_edits(edited,after.item_state,after.track_state);
            ok=after.new_split_children.size()==1 && redone.new_split_children.empty()
                && track.clips[0].range.end==Time(v) && edited.clips[0].range.end==Time(w)
                && before.item_state==undone.item_state && before.track_state==undone.track_state
                && after.item_state==redone.item_state && after.track_state==redone.track_state;
        } else if (op=="worker") {
            std::cin>>a>>b>>c>>v>>w;
            ok=host::may_report(c,a,b)==v &&
               host::cache_hit(std::to_string(a),c ? "" : std::to_string(b))==w;
        } else if (op=="wrap") {
            std::cin>>a>>b>>v;
            SourceMapping mapping; mapping.timeline_origin=a;
            ok=Time(a)+mapping.source_time(b)==Time(v);
        } else if (op=="transition") {
            std::cin>>a>>v;
            Dissolve transition; transition.enabled=a&2; transition.automatic=a&1;
            ok=host::transition_enabled(transition.automatic,transition.enabled,a&4)==v;
        } else if (op=="proxy") {
            std::cin>>a>>v;
            host::PreparedProject state;
            if (a&2) state.proxies["clip"]="2";
            ok=state.video_source("clip","1",a&1)==id(v);
        } else if (op=="stretch") {
            std::cin>>a>>b>>c>>v;
            ok=ordered_stretch_pair(c ? -1 : 1,a,b)==bool(v);
        } else if (op=="remap") {
            std::cin>>a>>b>>c>>v;
            Clip item; item.mapping.source_origin=a;
            Effect fx; fx.service="reamier.time_remap"; fx.enabled=c;
            fx.parameters["source_time"]=b; item.effects.push_back(fx);
            ok=video_source_time(scene,item,0)==Time(v);
        } else if (op=="project") {
            std::cin>>a>>b>>c>>d>>v;
            Clip item; item.range={0,4}; item.mapping.source_origin=a; item.mapping.rate=b;
            if (c) item.mapping.loop_range=TimeRange{0,5};
            const auto keys=project_time_remap(item,1);
            Time actual=keys.front().source;
            for (std::size_t i=1;i<keys.size();++i) {
                const auto& left=keys[i-1]; const auto& right=keys[i];
                if (Time(d)<=right.timeline) {
                    actual=left.source+(right.source-left.source)*
                        ((Time(d)-left.timeline)/(right.timeline-left.timeline));
                    break;
                }
            }
            ok=actual==Time(v);
        } else if (op=="stack") {
            std::cin>>a>>v; scene.tracks.clear();
            for(int i=0;i<a;++i){VideoTrack t; t.id=std::to_string(i); scene.tracks.push_back(t);}
            auto order=render_stack(scene,""); ok=int(order.size())==v;
            for(auto index:order){std::string label; std::cin>>label>>b; ok=ok && label=="track" && int(index)==b;}
        } else if (op=="blend") {
            std::cin>>a>>v;
            clips={layer(1),layer(2)};
            clips[0].range={0,2}; clips[1].range={1,3};
            clips[0].owner=id(a&1); clips[1].owner=id((a>>1)&1);
            if (a&4) clips[0].kind=LayerKind::solid;
            clips[1].kind=(a&8) ? LayerKind::solid : LayerKind::adjustment;
            reconcile_automatic_dissolves(scene.tracks.front());
            ok=int(scene.tracks.front().dissolves.size())==v;
        } else if (op=="working") {
            std::cin>>a>>b>>c>>v;
            auto w=resolve_working({int(a),int(5-a)},{int(b),int(c)});
            ok=w.depth*10+w.space==v;
        } else if (op=="view") {
            std::cin>>a>>b>>c>>v;
            ok=needs_view(a,b,c)==v;
        } else if (op=="directexr") {
            std::cin>>a>>v;
            ok=direct_exr(a&1,a&2,a&4,a&8)==v;
        } else if (op=="route") {
            std::cin>>a>>v;
            ok=gpu_route(a&1,a&2,a&4,a&8,a&16)==v;
        } else if (op=="reuseframe") {
            std::cin>>a>>b>>c>>v; ok=reuse_sample(a&1,a&2,a&4,b,c)==v;
        } else if (op=="shaderview") {
            std::cin>>a>>v; ok=shader_view(a&1,a&2,a&4,a&8)==v;
        } else if (op=="ahead") {
            std::cin>>a>>b>>v; ok=permit_ahead(a&1,a&2,a&4,a&8)==b && hit_ahead(a&1,a&2,a&4,a&8)==v;
        } else if (op=="canvas") {
            std::cin>>a>>b>>c>>v>>d; ok=canvas_fits(a,b,c)==v && retry_rows(b,c)==d;
        } else if (op=="reusenode") {
            std::cin>>a>>v; ok=reuse_node(a&1,a&2,a&4,a&8)==v;
        } else if (op=="localheap") {
            std::cin>>a>>b>>v; ok=allow_local(a,b,2)==v;
        } else if (op=="playback") {
            std::cin>>a>>b>>v; ok=playback_route(a&1,a&2,a&4)==b && publish_preview(a&1,a&2,a&4)==v;
        } else if (op=="admission") {
            std::cin>>a>>b>>v; ok=preview_admission(a,b,8)==v;
        } else if (op=="cachelevel") {
            std::cin>>a>>b>>c>>d>>v; ok=preview_edge(b,4,a&1)==c && cache_share(b)==d && archive_hit(a&1,a&2,a&4,a&8)==v;
        } else if (op=="roi") {
            std::cin>>a>>b>>c>>v; ok=roi_start(a,b)==c && roi_end(a,5,b,16)==v;
        } else if (op=="lutbuffer") {
            std::cin>>a>>b>>v; ok=lut_fits(a,b)==v;
        } else if (op=="bank") {
            std::cin>>a>>b>>c>>d>>v; ok=next_bank(a&1)==c && wait_resource(a&1,a&2,a&4)==d && trim_bytes(5,b,3)==v;
        } else if (op=="paired") {
            std::cin>>a>>v; ok=pair_frames(a&1,a&2,a&4,a&8)==v;
        } else if (op=="terminal") {
            std::cin>>a>>b>>c>>v;
            std::vector<int> flags{a&1,a&2,a&4,a&8};
            ok=demand_room(a&1,a&2,a&4)==b && parallel_prefix(flags,[](int i){return i!=0;})==c &&
               canonical_state(a&1,a&2)==v;
        } else if (op=="hostflight") {
            std::cin>>a>>b>>v;
            ok=keep_preview(a&1,a&2,a&4,a&8)==b && share_export(a&1,a&2,a&4,a&8)==v;
        } else if (op=="owner") {
            std::cin>>a>>b>>v;
            ok=route_demand(a&1,a&2,a&4,a&8)==b && exact_proxy(a&1,a&2,a&4,a&8)==v;
        } else if (op=="cancel") {
            std::cin>>a>>b>>v;
            ok=job_priority(a&1,a&2)==b && stop_work(a&1,a&2,a&4)==v;
        } else if (op=="panel") {
            std::cin>>a>>v;
            ok=rm_workspace::panel_mode(a&1,a&2,a&4,a&8)==v;
        } else if (op=="viewer") {
            std::cin>>a>>b>>c>>d>>v;
            ok=rv::side(a,b,8)==c && rv::inside(3,12,b)==d && rv::direct(b&1,b&2,b&4,b&8)==v;
        } else if (op=="viewtime") {
            int tick,expected; std::cin>>tick>>expected;
            ok=rm_workspace::parent_time(10,3,1,tick)==expected;
        } else if(op=="scopeRow") {
            std::cin>>a>>b>>v;
            ok=rm_workspace::strip::row_height(a,b)==v;
        } else if(op=="lockRadius") {
            std::cin>>a>>v;
            ok=rm_workspace::strip::lock_radius(a)==v;
        } else if(op=="precompSpan") {
            int offset,first,last,cursor;
            std::cin>>a>>b>>c>>d>>offset>>first>>last>>cursor;
            rm_workspace::PrecompSpan span{double(a),double(b)};
            ok=span.include(c,d)==(d>0) && span.first==first && span.last==last && span.entry(offset)==cursor;
        } else if(op=="defaultChord") {
            std::cin>>a>>b>>c>>d;
            const auto chord=rm_workspace::default_chord(a,b);
            ok=chord.key==c && chord.shift==bool(d);
        } else if(op=="videoTint") {
            std::cin>>a>>b>>c>>d>>v;
            const auto result=rm_workspace::video_tint(a,b,c,0x14848c8);
            ok=result.color==d && result.owned==bool(v);
        } else if(op=="tabColor") {
            int rgb;
            std::cin>>rgb>>v;
            ok=rm_workspace::strip::tab_color(rgb,35)==unsigned(v) && appearance::theme_rgb(rgb,35)==unsigned(v);
        } else if(op=="panelCanvas") {
            std::cin>>a>>b>>v;
            using appearance::Theme;
            const auto mode=a==0 ? Theme::follow : a==1 ? Theme::dark : Theme::light;
            auto sample=[&](std::string_view key) {
                return key=="docker_bg" ? b : 0xabcdef;
            };
            appearance::ThemeCache cache;
            cache.update(mode,sample);
            const auto tabs=rm_workspace::strip::colors(sample,mode);
            ok=cache.colors.surface_panel==unsigned(v) && (a || tabs.background==unsigned(v));
        } else if(op=="moveRow") {
            std::cin>>a>>b>>v;
            std::vector<std::string> ids{"","1","2","3"};
            auto id=[](int n){return n?std::to_string(n):std::string{};};
            const bool moved=rm_workspace::strip::move_tab(ids,id(a),id(b));
            int result=0;
            for(const auto& key:ids)result=result*10+(key.empty()?0:std::stoi(key));
            ok=ids.size()==4 && ids.front().empty() && result==v && moved==(v!=123);
        } else if(op=="scopeGate") {
            std::cin>>a>>b>>c>>d>>v;
            ok=rm_tabs::allowed(a&1,a&2,a&4,a&8)==bool(b) &&
               rv::composition_view::decision(a&1,a&2,a&4,a&8)==c &&
               rm_tabs::visible(a&1,a&2,a&4,a&8)==bool(d) &&
               rm_tabs::restore_transport(a&1,a&2)==bool(v);
        } else if(op=="scopeRestore") {
            std::cin>>a>>b>>c>>d>>v;
            ok=rm_tabs::keep_scope(a&1,a&2)==bool(b) && rm_tabs::keep_selection(a&4,a&8)==bool(c)
                && rm_tabs::capture_allowed(a&1,a&8)==bool(d) && rm_tabs::remember_transport(a&2,a&4)==bool(v);
        } else if(op=="scopeClose") {
            std::cin>>a>>b>>c>>d>>v;
            ok=rm_tabs::after_close(a,b,3,bool(c))==d &&
               rm_tabs::after_pin_close(std::optional<int>{a},b).value_or(99)==v;
        } else if(op=="tabName") {
            std::string alias,take,expected;
            std::cin>>alias>>take>>expected;
            ok=rm_workspace::tab_name(alias=="-" ? "" : alias,take=="-" ? "" : take,"Comp123")==expected;
        } else if(op=="freeToolbar") {
            std::uint32_t mask=0;
            std::cin>>mask>>v;
            ok=rm_toolbar::free_slot(mask)==v;
        } else if(op=="nativeTab") {
            std::cin>>a>>b>>c>>d>>v;
            ok=rm_workspace::destination(17,23,a&1,a&2,a&4,a&8)==b &&
               rm_workspace::keep_link(a&1,a&2,a&4)==bool(c) &&
               rm_workspace::handoff(a&1,a&2,a&4,a&8)==bool(d) &&
               rm_workspace::strip::may_label(a&1,a&2,a&4,a&8)==bool(v);
        } else if(op=="workspaceToolbar") {
            std::cin>>a>>b>>c>>d>>v;
            ok=rm_workspace::toggle_toolbar(a,b,c,d)==bool(v);
        } else if(op=="rowTools") {
            std::cin>>a>>b>>c>>v;
            ok=rm_workspace::strip::tool_pitch(b)==c && rm_workspace::strip::button_count(a,b)==v;
        } else if(op=="rowSettings") {
            std::cin>>a>>b>>v;
            using namespace rm_workspace::strip;
            const auto row=layout(std::max(128+a*20,a*40),16,{28});
            ok=row.buttons==a && (row.hit(row.tools_left()+b*20,8).tool==Tool::settings)==bool(v);
        } else if(op=="rowAllowed") {
            std::cin>>a>>v;
            ok=rm_workspace::strip::allowed(a&1,a&2,a&4,a&8,a&16)==bool(v);
        } else if(op=="toolbarRegister") {
            std::cin>>a>>v;
            ok=rm_toolbar::auto_register(a&1,a&2,a&4,a&8,a&16)==bool(v);
        } else if(op=="nativeToolbar") {
            std::cin>>a>>b>>c>>v;
            ok=rm_workspace::open_toolbar(a,b,c)==bool(v);
        } else if (op=="workspace") {
            std::cin>>a>>b>>v;
            ok=rm_workspace::pinned(a&1,a&2,a&4,a&8)==b && rm_workspace::target(a&2,a&4,11,22)==v;
        } else if (op=="timeline") {
            std::cin>>a>>b>>v;
            ok=timeline_enabled(a&1,a&2,a&4)==b &&
               timeline_enabled(a&1,a&2,published_timeline(a&4,a&8))==v;
        } else if (op=="computeWait") {
            std::cin>>a>>v;
            ok=compute_wait_ns(a&1,a&2)==std::uint64_t(v)*1000000;
        } else if (op=="output") {
            std::cin>>a>>v;
            ok=detail::fuse_output(a&1,a&2,a&4)==v;
        } else if (op=="kernel") {
            std::cin>>a>>b>>c>>v;
            ok=detail::kernel_append(a,b)==c && detail::kernel_code(3,a,b)==unsigned(v);
        } else if (op=="vectorReady") {
            std::cin>>a>>v;
            ok=detail::vector_ready(a&1,a&2,a&4,a&8)==bool(v);
        } else if (op=="vectorRow") {
            std::cin>>a>>b>>c>>v;
            ok=detail::vector_row(a,b,c)==bool(v);
        } else if (op=="easeVertical") {
            std::cin>>a>>v;
            ok=video::can_ease(true,true,false,{.345,a*.001,.75,-a*.001})==bool(v);
        } else if (op=="easeSegment") {
            std::cin>>a>>b>>v;
            ok=video::can_ease(a&1,a&2,a&4,{b*.001,.01,.72,1})==bool(v);
        } else if (op=="easeMid") {
            std::cin>>a>>b>>c>>v;
            video::Curve curve;
            curve.keys={{0,0},{2,8000}};
            curve.easing[0]={a*.001,b*.001,1-a*.001,c*.001};
            ok=std::abs(curve.eval(1)-v)<1e-4;
        } else if (op=="cloneBatch") {
            std::cin>>a>>b>>c>>v;
            ok=detail::clone_batch_end(a,b,c)==v;
        } else if (op=="cloneCount") {
            std::uint64_t n=0;
            std::cin>>n>>v;
            const auto* e=point_effect("reamier.cloner");
            ok=e && e->count==11 && std::string_view(e->parameters[1].key)=="count" &&
               std::string_view(e->parameters[4].key)=="columns" &&
               std::clamp(double(n),e->parameters[1].low,e->parameters[1].high)==v &&
               std::clamp(double(n),e->parameters[4].low,e->parameters[4].high)==v;
        } else if (op=="cloneWords") {
            std::cin>>a>>b>>c;
            ok=detail::clone_low(a)==b && detail::clone_high(a)==c &&
               detail::clone_index(float(b),float(c))==a;
        } else if (op=="motionInsert") {
            std::string kind;
            std::cin>>kind>>a>>b>>v;
            ok=video::motion_kind(kind)==bool(b) &&
               video::motion_insert(kind,a&1,a&2,a&4)==bool(v);
        } else if (op=="catalogKey") {
            std::cin>>a>>b>>v;
            ok=detail::catalog_key(a,b)==v;
        } else if (op=="warmup") {
            std::cin>>a>>b>>c>>v;
            ok=detail::needs_warmup(a,b,c)==bool(v);
        } else if (op=="stream") {
            std::cin>>a>>b>>v;
            ok=detail::fits_stream(a,b,4096)==bool(v);
        } else if (op=="retire") {
            std::cin>>a>>b>>v;
            ok=detail::stream_start(a,b,27)==unsigned(v);
        } else if (op=="sampleCount") {
            std::cin>>a>>v;
            ok=video::sample_count(a)==v;
        } else if (op=="stopStride") {
            std::cin>>a>>v;
            ok=detail::stop_stride(PointId(a))==v;
        } else if (op=="gridWords") {
            std::cin>>a>>b>>c>>v;
            ok=video::grid_words(a,b,c)==v;
        } else if (op=="handleAxis") {
            std::cin>>a>>b>>c>>v;
            ok=rv::handle_axis(a,b,c)==v;
        } else if (op=="textMask") {
            std::cin>>a>>b>>v;
            ok=video::text_mask_size(a,b)==v;
        } else if (op=="splitControl") {
            std::cin>>a>>v;
            ok=video::split_control(std::to_string(a),{{"1","2"},{"2","4"}})==std::to_string(v);
        } else if (op=="packageInput") {
            std::cin>>a>>b>>c>>v;
            ok=detail::package_input_slot(a,b,c).value_or(999)==v;
        } else if (op=="remapBinding") {
            std::cin>>a>>b>>c>>v;
            ok=video::remap_binding(a,b,c)==bool(v);
        } else if (op=="referenceDelta") {
            std::cin>>a>>b>>c>>v;
            ok=detail::reference_delta(bool(a),b,c)==v;
        } else if (op=="spatialPackage") {
            std::cin>>a>>b>>c>>v;
            ok=spatial_package(a,b,c)==bool(v);
        } else if (op=="packagePoint") {
            std::cin>>a>>b>>v;
            ok=package_point(a,b)==bool(v);
        } else if (op=="pathCount") {
            std::cin>>a>>v;
            ok=detail::path_count(a)==bool(v);
        } else if (op=="gizmoVisible") {
            std::cin>>a>>b>>v;
            ok=rv::drag::gizmo_visible(a&1,a&2,a&4)==bool(b) &&
               rv::drag::gizmo_press(a&1,a&2,a&4)==bool(v);
        } else if (op=="gizmoSlot") {
            std::cin>>a>>b>>v;
            ok=rv::drag::gizmo_slot(a,b&1,b&2,b&4)==bool(v);
        } else if (op=="gizmoApply") {
            std::cin>>a>>v;
            ok=rv::drag::gizmo_apply(a&1,a&2,a&4,a&8)==bool(v);
        } else if (op=="guideSlot") {
            std::cin>>a>>b>>v;
            ok=rv::guide_slot(a,b)==bool(v);
        } else if (op=="allowSample") {
            std::cin>>a>>b>>c>>d>>v;
            ok=rv::allow_sample(a,b,c,d)==bool(v);
        } else if (op=="colorPick") {
            int e;
            std::cin>>a>>b>>c>>d>>e>>v;
            ok=rv::allow_color_pick(a,b,c,d,e)==bool(v);
        } else if (op=="fixedVec") {
            int changed,safe;
            std::cin>>a>>b>>c>>d>>changed>>safe>>v;
            ok=video::fixed_vec_route(a,b,c,d,changed,safe)==v;
        } else if (op=="hdrChip") {
            std::cin>>a>>b>>c>>d>>v;
            ok=rv::allow_hdr_chip(a,b,c,d)==bool(v);
        } else if (op=="guideEdit") {
            std::cin>>a>>b>>c>>d>>v;
            ok=rv::guide_edit(a,b,c,d)==bool(v);
        } else if (op=="validStop") {
            std::cin>>a>>b>>v;
            ok=video::valid_stop(a,b)==bool(v);
        } else if (op=="videoSlot") {
            std::cin>>a>>b>>v;
            std::vector<std::string> ids(a-1,"other");
            ids.insert(ids.end(),b,"selected");
            ok=video::slot(ids,"selected")==v;
        } else if (op=="heldValue") {
            std::cin>>a>>v;
            video::Curve control;
            control.keys={{1,5},{4,1}};
            ok=control.eval(a,true)==v;
        } else if (op=="replayLayer") {
            std::cin>>a>>b>>c>>v;
            ok=detail::replay_layer(a,b,c)==bool(v);
        } else if (op=="siblingStage") {
            std::cin>>a>>b>>c>>v;
            ok=detail::sibling_stage(a,b,c)==bool(v);
        } else if (op=="timeStage") {
            std::cin>>a>>v;
            ok=detail::temporal_effect(PointId(a))==bool(v);
        } else if (op=="handles") {
            std::cin>>a>>b>>v;
            ok=video::valid_handles(a,b)==bool(v);
        } else if (op=="shapeBlend") {
            std::cin>>a>>b>>c>>v;
            StructuredFrame left,right;
            if(!a) left.ids.push_back("new");
            if(!b) left.columns=2;
            if(!c) left.values["x"]=1;
            ok=left.compatible(right)==bool(v);
        } else if (op=="ghostCount") {
            std::cin>>a>>v;
            ok=detail::ghost_count(a)==bool(v);
        } else if (op=="stabilize") {
            std::cin>>a>>b>>v;
            ok=detail::stabilization_pass(a,b)==v;
        } else if (op=="guideMode") {
            std::cin>>a>>b>>c>>v;
            ok=detail::guide_mode(a,b,c)==v;
        } else if (op=="audioBands") {
            std::cin>>a>>v;
            ok=video::audio_bands(a)==bool(v);
        } else if (op=="upstreamCut") {
            std::cin>>a>>b>>v;
            ok=detail::upstream_cut(a,b).value_or(999)==std::size_t(v);
        } else if (op=="timePrefix") {
            std::cin>>a>>b>>v;
            ok=detail::time_prefix(a,b).value_or(999)==std::size_t(v);
        } else if (op=="earlier") {
            std::cin>>a>>b>>v;
            ok=detail::earlier_frame(a,b)==v;
        } else if (op=="pointProgram") {
            std::cin>>a>>b>>v;
            ok=point_operation(a,b)==v && !detail::kernel_append(0,point_operation(a,b));
        } else if (op=="blurPass") {
            int axis,storage,halo,needed;
            std::cin>>a>>b>>c>>d>>axis>>storage>>halo>>needed;
            const auto actual=detail::blur_pass_axis(PointId(a),b);
            ok=detail::blur_pass_count(PointId(a))==d && int(actual)==axis &&
               detail::blur_pass_depth(actual,c)==storage && detail::blur_pass_halo(PointId(a),3,5,actual)==halo &&
               detail::blur_pass_needed(actual,0)==bool(needed);
        } else if (op=="spatialHalo") {
            std::cin>>a>>b>>c>>d>>v;
            ok=detail::spatial_halo(PointId(a),b,c)==d && detail::accumulate_halo(11,5,d)==v;
        } else if (op=="variant") {
            std::cin>>a>>b>>c>>v;
            ok=detail::specialized_key(a,b,c)==unsigned(v);
        } else if (op=="point") {
            std::uint64_t issued,completed,after,target;
            std::cin>>issued>>completed>>a>>after>>target;
            ok=signal_after(issued,a)==after && pending_signal(issued,completed)==target;
        } else if (op=="budgets") {
            std::cin>>a>>b>>c>>d>>v;
            ok=permits_work(5,a,b,c,5,1)==d && bank_ready(a,b)==v;
        } else if (op=="job") {
            std::cin>>a>>b>>v; ok=admit_job(2,b,5,a&1,a&2,a&4)==v;
        } else if (op=="resume") {
            std::cin>>a>>b>>v; ok=resume_at(a&1,b,3)==v;
        } else if (op=="bits") {
            std::cin>>a>>b>>v; ok=proxy_bits(a,b)==v;
        } else if (op=="edge") {
            std::cin>>a>>v; ok=demand_edge(a&1,a&2,a&4)==v;
        } else if (op=="covers") {
            std::cin>>a>>b>>v; ok=covers_demand(1,5,a,b)==v;
        } else if (op=="bake") {
            std::cin>>a>>v; ok=use_bake(a&1,a&2,a&4,a&8,a&16)==v;
        } else if(op=="bindBake") {
            std::cin>>a>>b>>v; ok=bind_bake(a,b)==bool(v);
        } else if (op=="ofxsample") {
            std::cin>>a>>v; ok=ofx_sample(a&1,a&2,a&4,a&8)==v;
        } else if (op=="join") {
            std::cin>>a>>v; ok=take_prediction(a&1,a&2,a&4,a&8,a&16)==v;
        } else if (op=="hostwait") {
            std::cin>>a>>v; ok=host_wait(a&1,a&2)==v;
        } else if (op=="lut") {
            std::cin>>a>>b>>c>>v; ok=lut_supported(a,b,c)==v;
        } else if (op=="stripe") {
            std::cin>>a>>b>>c>>v; ok=stripe_rows(a,b,c)==v;
        } else if (op=="device") {
            std::cin>>a>>v; ok=device_allowed(a&1,a&2,a&4)==v;
        } else if (op=="storage") {
            int fits,flush;
            std::cin>>a>>b>>c>>v>>fits>>flush;
            ok=pixel_bytes(a)==v && can_reserve(b,pixel_bytes(a),16)==fits && flush_batch(b,16,c)==flush;
        } else if (op=="dispatch") {
            std::cin>>a>>b>>c>>d>>v;
            ok=safe_dispatch(a,b,c,d)==v;
        } else if (op=="privateLoader") {
            std::cin>>a>>b>>c>>d>>v;
            ok=(detail::private_ready(a,b)?(c?0:(detail::retry_software(true,false)&&d?1:2)):2)==v;
        } else if (op=="retrySoftware") {
            std::cin>>a>>b>>v;
            ok=detail::retry_software(a,b)==v;
        } else if (op=="chosenBackend") {
            std::cin>>a>>b>>v;
            ok=(a?0:(detail::retry_software(true,false)&&b?1:2))==v;
        } else if (op=="cpuStripe") {
            std::cin>>a>>b>>c>>v;
            ok=int(reamier::detail::stripe_end(a,b,c))==v;
        } else if (op=="contestedEnd") {
            unsigned height,first,expected;
            std::cin>>height>>first>>expected;
            ok=reamier::detail::contested_end(height,first)==expected;
        } else if (op=="videoSource") {
            std::cin>>a>>b>>c>>v;
            ok=video::source(a,b,c)==v;
        } else if (op=="nativeCurveSource") {
            int active,keyed;
            std::cin>>a>>b>>c>>active>>keyed>>v;
            ok=video::source(video::native_curve_binding(a,b,c),active,keyed)==v;
        } else if (op=="videoTime") {
            int expected;
            std::cin>>a>>expected;
            ok=video::local_time(a,2,3)==expected;
        } else if(op=="videoTop") {
            std::cin>>a>>b>>v;
            ok=rm_workspace::video_top(a,b)==bool(v);
        } else if(op=="videoLog") {
            std::cin>>a>>v;
            ok=rm_workspace::video_log(a&1,a&2,a&4,a&8)==bool(v);
        } else if(op=="thumb") {
            std::cin>>a>>b>>c>>d>>v;
            ok=rm_workspace::thumbnail_visible(a,b,c,d)==bool(v);
        } else if(op=="thumbPixel") {
            std::cin>>a>>b>>c>>v;
            ok=rm_workspace::thumbnail_pixel(a/1000.,b/100.,c)==v;
        } else if(op=="thumbPrefix") {
            std::cin>>a>>b>>c>>d>>v;
            const double stop=rm_workspace::thumbnail_prefix(a,b);
            ok=stop==d && rm_workspace::thumbnail_candidate(c,stop)==bool(v);
        } else if(op=="thumbStart") {
            std::cin>>a>>v;
            ok=rm_workspace::thumbnail_start(a&1,a&2,a&4)==bool(v);
        } else if (op=="slotCost") {
            std::cin>>a>>b>>c>>v;
            ok=rm_workspace::slot_cost(a,b,c)==v;
        } else if (op=="keepLayout") {
            std::cin>>a>>b>>c>>v;
            ok=rm_workspace::keep_layout(a,b,c)==v;
        } else if (op=="rampGap") {
            std::cin>>a>>b>>v;
            ok=video::ramp::gap(a,b)==bool(v);
        } else if (op=="showScrub") {
            std::cin>>a>>b>>c>>v;
            ok=rm_workspace::show_scrub(a,b,c)==v;
        } else if (op=="updaterLaunch") {
            std::cin>>a>>b>>c>>v;
            ok=update::permit_launch(a,b,c)==bool(v);
        } else if (op=="workspaceMenu") {
            std::string workspace;
            std::cin>>workspace>>v;
            ok=rm_workspace::menu_workspace(workspace)==v;
        } else if (op=="diskSame") {
            std::cin>>a>>b>>c>>d>>v;
            ok=rv::disk::same(a,b,c,d)==bool(v);
        } else if (op=="diskScan") {
            std::cin>>a>>b>>c>>v;
            ok=rv::disk::advance(a,b,c)==v;
        } else if (op=="diskAutoMiB") {
            std::uint64_t saved,total,expected;
            std::cin>>saved>>total>>expected;
            ok=rv::disk::auto_mib(saved,total)==expected;
        } else if (op=="diskBudget") {
            std::uint64_t share,installed,manual,expected;
            std::cin>>a>>share>>installed>>manual>>expected;
            ok=rv::disk::budget(a,share,installed,manual)==expected;
        } else if (op=="diskEdit") {
            std::string path;
            std::cin>>a>>b>>v>>path;
            RendererOptions options;
            const auto base=std::filesystem::temp_directory_path();
            options.viewer_disk_bytes=2ULL<<30;
            options.viewer_cache_parent=(base/"old").u8string();
            const std::string input=std::string("Auto|")+(a?"8":"-1")+"|1|1|1024|"+
                (b?(base/"new").u8string():"relative");
            const bool applied=host::read_preview_dialog(input,options);
            ok=applied==(a && b) && options.viewer_disk_bytes==(std::uint64_t(v)<<30) &&
                options.viewer_cache_parent==(base/path).u8string();
        } else if (op=="diskPermit") {
            std::cin>>a>>b>>c>>d>>v;
            ok=rv::disk::permit(a,b,c,d)==bool(v);
        } else if (op=="diskAdmit") {
            std::cin>>a>>b>>c>>d>>v;
            ok=rv::disk::admit(a,b,c,d)==bool(v);
        } else if (op=="diskFits") {
            std::cin>>a>>b>>c>>v;
            ok=rv::disk::fits(a,b,c)==bool(v);
        } else if (op=="diskDash") {
            std::cin>>a>>b>>v;
            ok=ruler::dash_length(a,b)==v;
        } else if (op=="uiScale") {
            std::cin>>a>>b>>c>>v;
            ok=appearance::ui_choice(125,b)==c && appearance::ui_percent(a,b)==v;
        } else if (op=="rulerHeight") {
            std::cin>>a>>b>>v;
            ok=ruler::height(a,b)==v;
        } else if (op=="rulerRecover") {
            std::cin>>a>>b>>c>>d>>v;
            ok=ruler::recover(a,b,c,d)==bool(v);
        } else if (op=="rulerReusable") {
            std::cin>>a>>b>>c>>d>>v;
            ok=ruler::reusable(a,b,c,d)==bool(v);
        } else if (op=="viewerCoverage") {
            std::cin>>a>>b>>c>>v;
            ok=rv::chrome::coverage_channel(a,b,c)==v;
        } else if (op=="holdSlot") {
            std::cin>>a>>b>>c>>v;
            ok=detail::absolute_frame(a?PointId::frame_hold:PointId::echo,b,c)==v;
        } else if (op=="present") {
            std::cin>>a>>v;
            ok=direct_preview(a&1,a&2,a&4)==v;
        } else return 2;
        if (!std::cin) return 2;
        ++cases;
        if (!ok && ++errors<=5 && op!="scrubPhase" && op!="dragWheelDelay" && op!="playGrid" &&
            op!="clockSample" && op!="recoverClock" && op!="settledPair" && op!="handoffTarget")
            std::cerr<<op<<" "<<a<<" "<<b<<" "<<c<<" "<<d<<" expected "<<v<<"\n";
    }
    std::cout<<cases<<" cases, "<<errors<<" differences\n";
    return errors || cases!=43103;
}
