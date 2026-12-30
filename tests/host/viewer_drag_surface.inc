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
    auto pointer=[&](int x,int y,int buttons){w.pointer(x,y+w.bar(),buttons);};
    auto showing=[&]{return session->continuous && session->scrub && session->scrub->shown.load();};
    pointer(48,32,1);pointer(68,45,1);
    wait(showing);
    if(!session->dragging || !response.empty() || !awaitCanvasPixel(w,68,45,0x00ffff))
        throw std::runtime_error("Point pressed before timer did not track");
    // A pixel well away from both markers must reveal the background
    // at positive displacement, then the video at negative displacement.
    const auto background=readCanvasPixel(w,5,5);
    pointer(30,19,1);
    const auto same=session->scrub;
    wait([&]{return same->shown.load()>=2 && readCanvasPixel(w,5,5)!=background;});
    if(!response.empty() || !awaitCanvasPixel(w,30,19,0x00ffff) ||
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
    guide.clear();wait(settled);
    pointer(20,20,2);pointer(30,24,2);wait(showing);
    auto pan=session->scrub;
    pointer(40,28,2);wait([&]{return pan->shown.load()>=2;});
    pointer(44,30,0);step();
    if(session->settings.panX!=24 || session->settings.panY!=10 || pan->fresh())
        throw std::runtime_error("Missing final pan delta");
    w.wheel(true);wait(showing);
    auto zoom=session->scrub;
    w.wheel(false);wait([&]{return zoom->shown.load()>=2;});
    if(session->settings.zoom!=1)throw std::runtime_error("Zoom drift");
    w.keys+="fr";step();
    pointer(2,3,1);pointer(24,28,1);wait(showing);
    auto roi=session->scrub;
    pointer(42,49,1);wait([&]{return roi->shown.load()>=2;});
    pointer(58,51,0);step();
    if(session->settings.x0!=2 || session->settings.x1!=59 || session->settings.y1!=52 || roi->fresh())
        throw std::runtime_error("Missing final ROI bounds");
}
