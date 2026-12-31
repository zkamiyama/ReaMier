// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "viewer_input.hpp"
#include <cassert>
#include <cmath>

int main() {
    // Windows DWM can report the *next* refresh. With a 60 Hz screen,
    // observations of that refresh from either side must agree on the
    // same grid, irrespective of when the user first pressed the mouse.
    constexpr auto period=16'666'000ULL;
    constexpr auto refresh=100'000'000ULL;
    const auto due=refresh-period/6;
    for(const auto sample:{refresh-15'000'000,refresh-8'000'000,refresh-4'000'000}) {
        assert(reamier::scrub_policy::phase(sample,refresh,period)==due);
        assert(reamier::scrub_policy::phase(sample,refresh-period,period)==due);
    }
    assert(reamier::scrub_policy::phase(due,refresh,period)==due+period);
    {
        rv::Scrub drag;
        drag.heartbeat=reamier::perf::ns();
        drag.value=.3;
        int queries=0;
        auto position=[&](int& x,bool& ctrl,bool& shift) {
            ++queries;x=230;ctrl=false;shift=false;return true;
        };
        // Render ticks may outnumber host messages. Never poll outside a
        // captured gesture. A torn anchor must preserve the panel value.
        assert(drag.sample(true,position)==.3 && !queries);
        drag.anchor(true,200,.4,.01,0.,1.);
        assert(drag.sample(false,position)==.3 && !queries);
        assert(std::abs(drag.sample(true,position)-.7)<1e-10 && queries==1);
        assert(drag.sample(true,[&](int&,bool&,bool&){return false;})==.3);
        assert(drag.sample(true,[&](int& x,bool&,bool&){
            drag.anchor(true,250,.5,.01,0.,1.);x=220;return true;
        })==.3);
        drag.active=false;
        assert(drag.sample(true,position)==.3 && queries==1);
    }
    const std::string base="42 track track-1 track-1 fx-1 reamier.opacity value 0.5";
    const std::string wire=base+" 200 0.004";
    assert(rv::parse_scrub(base.c_str(),false));
    assert(!rv::parse_scrub(base.c_str(),true));
    assert(!rv::parse_scrub(wire.c_str(),false));
    assert(!rv::parse_scrub(nullptr,true));
    for(const auto* suffix:{" 200 0"," 200 -1"," 200 inf"," 200 1e400"," 200 1 junk"," 2.4 1"})
        assert(!rv::parse_scrub((base+suffix).c_str(),true));

    int editor=0,other=1;
    rv::ViewerInput input;
    auto source=std::make_shared<reamier::host::PreparedProject>();
    // Discrete and ladder values have already been snapped by the panel.
    // A timer or stray pointer must not extrapolate an additional step.
    auto stepped=rv::parse_scrub(base.c_str(),false).value();
    assert(input.update(&editor,source,stepped,0,1));
    auto panel=input.session(&editor,42,source);
    input.move(200,true,false);
    assert(panel && !panel->captured && panel->value==.5);
    auto anchor=rv::parse_scrub(wire.c_str(),true).value();
    assert(!input.renew(&editor,anchor));
    input.clear();
    assert(input.update(&editor,source,anchor,0,1));
    auto first=input.session(&editor,42,source);
    auto live=anchor;live.playing=true;
    assert(!input.renew(&editor,live));
    assert(!input.session(&editor,42,source,true) && !first->active);
    assert(input.update(&editor,source,live,0,1));
    auto inPlay=input.session(&editor,42,source,true);
    assert(inPlay && input.renew(&editor,live));
    assert(!input.session(&editor,42,source,false) && !inPlay->active);
    assert(input.update(&editor,source,anchor,0,1));
    first=input.session(&editor,42,source);
    assert(first && first->effect=="track-1|fx-1" && first->key=="value");
    const auto beat=first->heartbeat.load();
    input.move(210,true,true);
    assert(std::abs(first->value.load()-.504)<1e-10);
    input.move(230,false,true);
    assert(first->value.load()==1);
    input.move(200,false,false);
    assert(first->value.load()==.5 && first->heartbeat.load()==beat);
    anchor.value=.75;
    anchor.x=210;
    assert(input.update(&editor,source,anchor,0,1));
    assert(first==input.session(&editor,42,source));
    assert(!input.renew(&other,anchor));
    assert(input.renew(&editor,anchor));
    input.move(211,false,false);
    assert(std::abs(first->value.load()-.754)<1e-10);
    anchor.instance="fx-2";
    assert(input.update(&editor,source,anchor,0,1));
    auto second=input.session(&editor,42,source);
    assert(second && first!=second && !first->active);
    assert(!input.session(&other,42,source) && !second->active);
    assert(input.update(&editor,source,anchor,0,1));
    auto third=input.session(&editor,42,source);
    assert(!input.session(&editor,43,source) && !third->active);
    assert(input.update(&editor,source,anchor,0,1));
    auto fourth=input.session(&editor,42,source);
    fourth->heartbeat=reamier::perf::ns()-rv::scrub_timeout_ns;
    input.move(0,false,false);
    assert(!input.session(&editor,42,source) && !fourth->active && fourth->value==.75);
    assert(input.update(&editor,source,anchor,0,1));
    auto fifth=input.session(&editor,42,source);
    input.clear();
    assert(!fifth->active && !input.session(&editor,42,source));
    assert(input.update(&editor,source,anchor,0,1));
    auto sixth=input.session(&editor,42,source);
    auto replacement=std::make_shared<reamier::host::PreparedProject>();
    assert(!input.session(&editor,42,replacement) && !sixth->active);
#ifdef _WIN32
    // Exercise the actual Win32 subclass chain, including a capture that
    // starts after the panel's initial sample and ends before Lua runs again.
    HWND window=CreateWindowExW(0,L"STATIC",L"Viewer input test",WS_POPUP,
        0,0,400,100,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    assert(window);
    assert(input.update(&editor,source,anchor,0,1));
    SetCapture(window);
    assert(GetCapture()==window);
    assert(input.renew(&editor,anchor));
    auto captured=input.session(&editor,42,source);
    assert(captured);
    SendMessageW(window,WM_MOUSEMOVE,MK_LBUTTON|MK_CONTROL,MAKELPARAM(220,20));
    assert(std::abs(captured->value.load()-.754)<1e-10);
    SendMessageW(window,WM_MOUSEMOVE,MK_LBUTTON|MK_SHIFT,MAKELPARAM(208,20));
    assert(std::abs(captured->value.load()-.67)<1e-10);
    SendMessageW(window,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(WORD(-20),20));
    assert(captured->value==0);
    SendMessageW(window,WM_LBUTTONUP,0,MAKELPARAM(210,20));
    assert(!captured->active);
    SetCapture(window);
    assert(input.update(&editor,source,anchor,0,1));
    captured=input.session(&editor,42,source);
    ReleaseCapture();
    assert(!captured->active);
    SetCapture(window);
    assert(input.update(&editor,source,anchor,0,1));
    captured=input.session(&editor,42,source);
    SendMessageW(window,WM_KEYDOWN,VK_ESCAPE,0);
    assert(!captured->active);
    assert(input.update(&editor,source,anchor,0,1));
    captured=input.session(&editor,42,source);
    DestroyWindow(window);
    assert(!captured->active);
#endif
    anchor.value=2;
    assert(!input.update(&editor,source,anchor,0,1));
}
