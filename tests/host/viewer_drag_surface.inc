// SPDX-License-Identifier: GPL-3.0-or-later
// Real pointer path, separate window and actual Vulkan queue. The input
// travels beyond the hit radius before the first host tick.
void dragSurface(Window&,const Snapshot& source,RendererOptions opt) {
    struct Close {~Close(){rv::shutdown();}} close;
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
    auto step=[&] {
        response.clear();
        tick(&owner,&owner,project,0,opt,false,false,guide,&response,false,{},{},input);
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
    // A release from an older press must not target the next handle.
    pointer(48,32,1);pointer(55,36,0);pointer(48,32,1);step();
    if(!response.empty() || !session->dragging)
        throw std::runtime_error("Release and re-press crossed gestures");
    w.keys+=char(27);step();pointer(48,32,0);step();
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
