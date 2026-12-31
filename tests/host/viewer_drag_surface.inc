// SPDX-License-Identifier: GPL-3.0-or-later
// A WaveOut observation can advance by two or three whole 1024-sample
// blocks after a short UI interval. Replay the observed 44.1 kHz pattern.
void playbackClockJitter() {
    IdleInput live;
    live.liveInput=true;live.speed=1;
    const auto block=1024./44100.;
    Transport clock(live,60,{0,0,{}});
    auto feed=[&](unsigned ms,int blocks){
        return clock.update(live,{ms*1'000'000ULL,blocks*block,{}});
    };
    if(!feed(23,1) || !feed(67,2) || !feed(85,4) || !feed(130,5) ||
       !feed(162,7) || !feed(208,8) || !feed(238,11))
        throw std::runtime_error("Quantized playback restarted the Viewer");
    // The filter only determines whether to keep this transport. Publish
    // the unmodified position and never renew a stalled observation.
    if(!feed(270,11) || clock.sample().position!=11*block ||
       clock.sample().at!=238'000'000 || feed(323,11) || feed(270,16) || feed(270,9))
        throw std::runtime_error("Stall or seek survived the playback guard");
    live.speed=2;
    if(feed(270,12))throw std::runtime_error("Rate change retained the playback clock");
}
// Real pointer path, separate window and actual Vulkan queue. The input
// travels beyond the hit radius before the first host tick.
void dragSurface(Window&,const Snapshot& source,RendererOptions opt) {
    struct Close {~Close(){rv::shutdown();}} close;
    playbackClockJitter();
    auto project=std::make_shared<host::PreparedProject>(*source);
    auto& effects=project->scene.tracks.front().clips.front().effects;
    effects.push_back(Effect{"drag","reamier.transform",true,{{"translate_x",0},{"translate_y",0}},{}});
    int owner=0;
    show();
    auto& w=session->window;
    w.poll();w.resize(96,64+2*w.bar());
    IdleInput input;
    input.guideBinding="handle translate_x -96 96 .5 .010416666666666666 translate_y -64 64 .5 .015625";
    std::string guide="handle drag .5 .5",response;
    bool playing=false;
    auto origin=perf::ns();
    auto step=[&] {
        response.clear();
        const double t=playing?std::fmod(double(perf::ns()-origin)/1e9,1.):0.;
        if(input.scrub)input.scrub->heartbeat=perf::ns();
        tick(&owner,&owner,project,t,opt,false,false,guide,&response,playing,{},{},input);
        if(!session || !session->error.empty())throw std::runtime_error("Interactive Viewer session failed");
    };
    auto wait=[&](auto ready){
        const auto deadline=perf::ns()+6'000'000'000ULL;
        do {
            step();
            if(ready())return;
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
        }while(perf::ns()<deadline);
        throw std::runtime_error("No live drag result");
    };
    const auto settled=[&]{return session->shown==project && session->wanted.id &&
        session->lastAccepted==session->wanted.id;};
    wait(settled);
    auto numeric=input.scrub=std::make_shared<Scrub>();
    numeric->type="clip";numeric->id="original";numeric->effect="drag";
    numeric->key="translate_x";numeric->value=12;
    wait([&] {
        numeric->heartbeat=perf::ns();
        return numeric->shown && readCanvasPixel(w,60,32)==0x00ffff;
    });
    numeric->active=false;input.scrub.reset();wait(settled);
    auto pointer=[&](int x,int y,int buttons){w.pointer(x,y+w.bar(),buttons);};
    auto showing=[&]{return session->continuous && session->scrub && session->scrub->shown.load();};
    pointer(48,32,1);pointer(68,45,1);
    wait([&]{return showing() && readCanvasPixel(w,68,45)==0x00ffff;});
    if(!session->dragging || !response.empty())
        throw std::runtime_error("Point pressed before timer did not track");
    // A pixel well away from both markers must reveal the background
    // at positive displacement, then the video at negative displacement.
    const auto background=readCanvasPixel(w,5,5);
    pointer(30,19,1);
    const auto same=session->scrub;
    wait([&]{return same->shown.load()>=2 && readCanvasPixel(w,5,5)!=background &&
                    readCanvasPixel(w,30,19)==0x00ffff;});
    if(!response.empty() ||
       effects.back().parameters.at("translate_x") || effects.back().parameters.at("translate_y"))
        throw std::runtime_error("Live guide mutated project or failed to move image");
    pointer(26,17,0);pointer(41,30,0);step();
    if(response.rfind("handle ",0)!=0 || session->dragging || same->fresh())
        throw std::runtime_error("Missing release or live input after release");
    std::istringstream wire(response);
    std::string token;double x,y;int slot;
    if(!(wire>>token>>x>>y>>slot) || slot!=1 || std::abs(x-26.5/96)>1e-8 || std::abs(y-17.5/64)>1e-8)
        throw std::runtime_error("Lost release position");
    step();if(!response.empty())throw std::runtime_error("Duplicate handle commit");
    pointer(48,32,1);step();w.keys+=char(27);step();pointer(73,41,0);step();
    if(!response.empty())throw std::runtime_error("Escape committed guide");
    pointer(48,32,1);pointer(48,32,0);step();
    if(!response.empty())throw std::runtime_error("Stationary click moved a subpixel point");
    // A release from an older press must not target the next handle.
    pointer(48,32,1);pointer(55,36,0);pointer(48,32,1);step();
    if(!response.empty() || !session->dragging)
        throw std::runtime_error("Release and re-press crossed gestures");
    w.keys+=char(27);step();pointer(48,32,0);step();
    // A virtual Transform must affect only the selected clip in the
    // worker-private scene. Release outside the canvas cancels insertion.
    auto actual=project;
    project=std::make_shared<host::PreparedProject>(*source);
    input.guideBinding.clear();
    guide="virtual original|@transform @transform 1 1 1";
    wait(settled);
    if(session->guide.points.size()!=6)throw std::runtime_error("Missing virtual frame");
    pointer(48,32,1);pointer(67,41,1);
    wait([&]{return showing() && session->scalar==19 && session->second==9;});
    if(!project->scene.tracks.front().clips.front().effects.empty() ||
       !project->scene.tracks.front().effects.empty())
        throw std::runtime_error("Virtual transform changed persistent scene");
    pointer(97,1,0);step();
    if(!response.empty())throw std::runtime_error("Out of bounds virtual release");
    project=actual;
    // The transform wire uses composition pixels and exact press deltas,
    // not the normalised XY values used by spatial effects.
    input.guideBinding.clear();
    guide="move drag @transform 1 1 1";
    wait(settled);
    if(session->guide.points.size()!=6 || session->guide.points[0]!=std::make_pair(48,32))
        throw std::runtime_error("Missing Transform controls");
    pointer(48,32,1);pointer(62,41,1);
    wait([&]{return showing() && session->scalar==14 && session->second==9;});
    if(effects.back().parameters.at("translate_x") || !response.empty())
        throw std::runtime_error("Transform preview leaked into project");
    pointer(59,38,0);step();
    if(response!="move 11 6 1")throw std::runtime_error("Wrong transform delta "+response);
    wait(settled);
    pointer(48,32,1);pointer(48,32,0);step();
    if(!response.empty())throw std::runtime_error("Click created a Transform");
    // Envelope ownership for one field must not disable the others.
    guide="locked drag @transform 0 1 1";
    wait(settled);
    pointer(48,32,1);pointer(68,32,0);step();
    if(!response.empty())throw std::runtime_error("Edited bound position");
    auto corner=session->guide.points.at(3);
    pointer(corner.first,corner.second,1);pointer(corner.first-12,corner.second-8,0);step();
    if(response!="locked 0.75 0.75 4")throw std::runtime_error("Wrong corner scale "+response);
    auto knob=session->guide.points.at(5);
    pointer(knob.first,knob.second,1);pointer(62,32,0);step();
    if(response!="locked 90 0 6")throw std::runtime_error("Wrong knob rotation "+response);
    pointer(knob.first,knob.second,1);step();
    guide="other drag @transform 1 1 1";
    pointer(62,32,0);step();
    if(!response.empty())throw std::runtime_error("Old selection received a transform");
    wait(settled);
    pointer(48,32,1);pointer(60,30,0);
    guide="new drag @transform 1 1 1";step();
    if(!response.empty())throw std::runtime_error("A queued press crossed a selection change");
    wait(settled);
    pointer(48,32,1);step();
    w.resize(106,64+2*w.bar());pointer(70,30,0);step();
    if(!response.empty())throw std::runtime_error("Transform survived resize");
    w.resize(96,64+2*w.bar());
    input.guideBinding="handle translate_x -96 96 .5 .010416666666666666 translate_y -64 64 .5 .015625";
    guide.clear();wait(settled);
    pointer(20,20,2);pointer(30,24,2);wait(showing);
    auto pan=session->scrub;
    pointer(40,28,2);wait([&]{return pan->shown.load()>=2;});
    pointer(44,30,0);step();
    if(session->settings.panX!=24 || session->settings.panY!=10 || pan->fresh())
        throw std::runtime_error("Missing final pan delta");
    w.wheel(30);w.wheel(60);w.wheel(-30);
    if(!w.keys.empty())throw std::runtime_error("Partial wheel input changed zoom");
    w.wheel(60);wait(showing);
    auto zoom=session->scrub;
    // Time between detents is independent of the UI heartbeat.
    session->zoomTick=perf::ns()-300'000'000;step();
    if(session->scrub!=zoom)throw std::runtime_error("Reopened a live zoom burst");
    w.wheel(-240);
    if(w.keys!="--" || zoom->motion->zoom!=.8)throw std::runtime_error("Coalesced wheel steps");
    wait([&]{return zoom->shown.load()>=2;});
    w.wheel(120);wait([&]{return zoom->shown.load()>=3;});
    if(session->settings.zoom!=1)throw std::runtime_error("Zoom drift");
    session->zoomTick=perf::ns()-500'000'000;step();
    if(session->scrub)throw std::runtime_error("Zoom worker outlived burst");
    w.keys+="fr";step();
    pointer(2,3,1);pointer(24,28,1);wait(showing);
    auto roi=session->scrub;
    pointer(42,49,1);wait([&]{return roi->shown.load()>=2;});
    pointer(58,51,0);step();
    if(session->settings.x0!=2 || session->settings.x1!=59 || session->settings.y1!=52 || roi->fresh())
        throw std::runtime_error("Missing final ROI bounds");
    // Drive the actual audio-clock worker. A held input must keep
    // advancing source frames even when the pointer does not move.
    w.keys+="rf";step();wait(settled);
    playing=input.liveInput=input.busy=true;
    input.speed=1;input.loop_end=1;
    origin=perf::ns();
    guide="handle drag .5 .5";
    auto active=[&]{
        return session->transport && session->scrub && !session->continuous &&
               session->scrub->shown.load()>=3;
    };
    numeric=input.scrub=std::make_shared<Scrub>();
    numeric->type="clip";numeric->id="original";numeric->effect="drag";
    numeric->key="translate_x";numeric->value=12;
    wait([&]{return active() && readCanvasPixel(w,60,32)==0x00ffff;});
    const auto at=session->stamp;
    numeric->value=-12;
    wait([&]{return active() && session->stamp!=at && readCanvasPixel(w,36,32)==0x00ffff;});
    numeric->active=false;input.scrub.reset();step();
    pointer(48,32,1);pointer(65,38,1);
    wait([&]{return active() && readCanvasPixel(w,65,38)==0x00ffff;});
    if(!session->dragging || !response.empty())throw std::runtime_error("Premature playing guide commit");
    pointer(65,38,0);step();
    if(response.rfind("handle ",0)!=0 || effects.back().parameters.at("translate_x"))
        throw std::runtime_error("Playing guide did not commit exactly on release");
    pointer(48,32,1);step();
    playing=input.liveInput=input.busy=false;input.speed=0;
    pointer(54,32,0);step();
    if(!response.empty() || session->dragging)throw std::runtime_error("Playing guide survived stop");
    guide.clear();wait(settled);
    playing=input.liveInput=input.busy=true;input.speed=1;origin=perf::ns();
    pointer(20,20,2);pointer(26,26,2);wait(active);
    const auto playingPan=session->scrub;
    pointer(38,28,2);wait([&]{return playingPan->shown.load()>=5;});
    pointer(42,28,0);step();
    if(session->settings.panX!=22 || playingPan->fresh())throw std::runtime_error("Playing pan end");
    w.wheel(120);wait(active);
    if(!session->scrub->navigation() || session->settings.zoom!=1.25)
        throw std::runtime_error("Playing zoom did not use the transport");
    w.keys+="fr";step();
    pointer(2,3,1);pointer(40,38,1);wait(active);
    auto playingRoi=session->scrub;
    pointer(60,45,1);wait([&]{return playingRoi->shown.load()>=5;});
    // Host revocation is immediate, including while the left button is down.
    interrupt_idle();
    if(session->transport || session->scrub)throw std::runtime_error("Recording retained playback worker");
    pointer(60,45,0);
    playing=input.liveInput=input.busy=false;input.speed=input.loop_end=0;step();
    if(session->settings.x1!=61 || session->settings.y1!=46)throw std::runtime_error("Playing ROI end");
    // An inspect view cannot use the direct GPU path. Pan it at every
    // timer tick. It must both progress and keep its decoded source.
    session->settings.inspect=true;session->settings.roi=false;session->dirty=true;
    wait(settled);
    const auto pixels=session->image;
    if(!pixels)throw std::runtime_error("Missing inspect pixels");
    pointer(30,30,2);
    const auto initial=session->lastAccepted;
    int pos=30;
    wait([&] {
        pointer(++pos%60+10,30,2);
        return session->lastAccepted>initial;
    });
    if(session->image!=pixels)throw std::runtime_error("Pan recomposed the unchanged inspect image");
    pointer(50,30,0);step();
}
