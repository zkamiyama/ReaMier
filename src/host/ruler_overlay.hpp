// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ruler_coverage.hpp"
#include "ui_scale.hpp"
#include "ui_theme_tokens.hpp"
#include <cmath>
#ifdef _WIN32
#include <commctrl.h>
#endif

namespace reamier::ruler {
// UI thread only. Draw after the native ruler, without a child window,
// marker objects, project writes, mouse hooks or changes to REAPER's DPI.
class Overlay {
    HWND window=nullptr;
    State state;
    appearance::Theme theme=appearance::fallback;
    static int devicePercent(HWND hwnd) {
#ifdef _WIN32
        using Query=UINT(WINAPI*)(HWND);
        static auto query=reinterpret_cast<Query>(GetProcAddress(GetModuleHandleW(L"user32.dll"),"GetDpiForWindow"));
        return query?std::clamp(int((query(hwnd)*100+48)/96),100,400):100;
#else
        (void)hwnd;
        return SWELL_GetScaling256?std::clamp((SWELL_GetScaling256()*100+128)/256,100,400):100;
#endif
    }
    void invalidate(const View& v) const {
        if(window && v.thickness>0 && v.width>0) {
            const RECT strip{v.offset,v.bottom-v.thickness,v.offset+v.width,v.bottom};
            InvalidateRect(window,&strip,FALSE);
        }
    }
    void paint() const {
        if(!window || state.empty())return;
        RECT area{};
        GetClientRect(window,&area);
        if(area.bottom!=state.view.bottom || area.right!=state.view.width)return;
        const auto dc=GetDC(window);
        if(!dc)return;
        auto brush=[](unsigned c){return CreateSolidBrush(RGB((c>>16)&255,(c>>8)&255,c&255));};
        const auto& palette=appearance::palette(theme);
        auto green=state.spans.ram.empty()?nullptr:brush(palette.status_success);
        auto blue=state.spans.gpu.empty()?nullptr:brush(palette.accent_action);
        auto purple=state.spans.disk.empty()?nullptr:brush(theme==appearance::Theme::dark?0xcb9bff:0x7329a4);
        state.paint([&](Tier tier,int x,int y,int right,int bottom) {
            const RECT run{x,y,right,bottom};
            if(auto ink=tier==Tier::disk?purple:tier==Tier::ram?green:blue)FillRect(dc,&run,ink);
        });
        if(green)DeleteObject(green);
        if(blue)DeleteObject(blue);
        if(purple)DeleteObject(purple);
        ReleaseDC(window,dc);
    }
#ifdef _WIN32
    static LRESULT CALLBACK onMessage(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data) {
        auto& self=*reinterpret_cast<Overlay*>(data);
        if(msg==WM_NCDESTROY) {
            RemoveWindowSubclass(h,onMessage,id);
            self.window=nullptr;
            self.state={};
        }
        const auto result=DefSubclassProc(h,msg,wp,lp);
        if(msg==WM_PAINT && self.window==h)self.paint();
        return result;
    }
#endif
public:
    void clear() {
        if(window && IsWindow(window)) {
#ifdef _WIN32
            RemoveWindowSubclass(window,onMessage,reinterpret_cast<UINT_PTR>(this));
#endif
            if(!state.empty())invalidate(state.view);
        }
        window=nullptr;
        state={};
    }
    template<class TimeRange,class Read>
    void tick(HWND main,void* project,int revision,int custom,appearance::Theme style,
              TimeRange timeRange,Read read) {
        // The timeline child (1005) contains the marker/region lanes.
        // A host with a missing or hidden ruler simply has no overlay.
        HWND hwnd=main && project ? GetDlgItem(main,1005) : nullptr;
        if(!hwnd || !IsWindowVisible(hwnd)){clear();return;}
        if(hwnd!=window) {
            clear();
#ifdef _WIN32
            if(!SetWindowSubclass(hwnd,onMessage,reinterpret_cast<UINT_PTR>(this),
                                  reinterpret_cast<DWORD_PTR>(this)))return;
#endif
            window=hwnd;
        }
        RECT bounds{};
        GetClientRect(hwnd,&bounds);
        View view{project,revision};
        view.width=int(bounds.right);view.bottom=int(bounds.bottom);
        view.thickness=height(view.bottom,appearance::ui_percent(devicePercent(hwnd),custom));
        if(view.width<1 || view.thickness<1){clear();return;}
        POINT origin{0,0};
        ClientToScreen(hwnd,&origin);
        timeRange(int(origin.x),int(origin.x)+view.width,&view.left,&view.right);
        if(!std::isfinite(view.left) || !std::isfinite(view.right) || !(view.left<view.right)){
            clear();return;
        }
        Ranges next;
        auto status=read(view.left,view.right,view.columns(),state.known(view),&next);
        const auto previous=state.view;
        const bool wasVisible=!state.empty();
        const bool changed=state.update(view,std::move(status),std::move(next));
        const bool recolor=theme!=style;
        theme=style;
        if(changed || recolor) {
            if(wasVisible)invalidate(previous);
#ifdef _WIN32
            if(!state.empty() && (!wasVisible || !previous.matches(view)))invalidate(view);
#endif
        }
#ifndef _WIN32
        // SWELL has no safely removable subclass chain. Restore the runs
        // after host redraws without replacing any extension's window proc.
        paint();
#endif
    }
};
}
