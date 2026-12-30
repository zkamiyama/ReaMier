// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ui_scale.hpp"
#include "ui_theme_tokens.hpp"
#include <algorithm>
#include <cstdint>
#include <cwchar>
#include <cstdlib>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commctrl.h>
#endif

namespace rm_workspace {
namespace strip {
struct Tab {
    std::string id,label;
    bool active=false,pinned=false;
    bool operator==(const Tab& t) const {
        return active==t.active && pinned==t.pinned && id==t.id && label==t.label;
    }
};
enum class Action {select,pin,close};
struct Event {void* project;std::string id;Action action;};
constexpr bool may_label(bool horizontal,bool room,bool clean,bool named) {
    return horizontal && room && clean && named;
}
constexpr int row_height(int percent) {
    return (24*std::clamp(percent,75,400)+50)/100;
}
// Keep a usable native ruler even if the custom scale exceeds the OS scale.
constexpr bool fits(int width,int height,int row,int device) {
    return row>=18 && row<=96 && width>=8*row && width<=32768 &&
           height>=row+(32*std::clamp(device,100,400)+50)/100;
}

enum class Part {none,select,pin,close,previous,next};
struct Hit {
    int index=-1;
    Part part=Part::none;
    bool operator==(Hit x) const {return x.index==index && x.part==part;}
};
struct Slot {int index,left,right;};
struct Row {
    std::vector<Slot> slots;
    int width=0,height=0,first=1;
    bool overflow=false;
    Hit hit(int x,int y) const {
        if(x<0 || x>=width || y<0 || y>=height)return {};
        if(overflow && x>=width-2*height)
            return {-1,x<width-height ? Part::previous : Part::next};
        for(auto s:slots)if(x>=s.left && x<s.right)
            return {s.index,x<s.left+height ? Part::pin :
                    s.index && x>=s.right-height ? Part::close : Part::select};
        return {};
    }
};

// One geometry for painting and input. Root stays at the leading edge.
// Natural text extents are measured in the actual GDI font at monitor DPI.
inline Row layout(int width,int height,const std::vector<int>& titles,int first=1,int reveal=-1) {
    Row row;
    if(height<18 || height>96 || width<8*height || width>32768 || titles.empty())return row;
    const int n=int(titles.size()),root=3*height;
    auto preferred=[&](int i) {
        return std::clamp(std::clamp(titles[i],0,10*height)+5*height/2,
                          9*height/2,10*height);
    };
    row.width=width;
    row.height=height;
    row.slots.push_back({0,0,root});
    if(n==1)return row;
    int total=root;
    for(int i=1;i<n && total<=width;++i)total+=preferred(i);
    row.overflow=total>width;
    const int end=width-(row.overflow?2*height:0);
    first=row.overflow?std::clamp(first,1,n-1):1;
    if(reveal>0 && reveal<n) {
        int x=root;
        for(int i=first;i<reveal && x<end;++i)x+=preferred(i);
        if(reveal<first || x+3*height>end)first=reveal;
    }
    // Fill any remaining space to the left on the last page.
    int used=0;
    for(int i=first;i<n && used<end-root;++i)used+=preferred(i);
    while(first>1 && used+preferred(first-1)<=end-root)used+=preferred(--first);
    row.first=first;
    for(int i=first,x=root;i<n && end-x>=3*height;++i) {
        const int next=(std::min)(end,x+preferred(i));
        row.slots.push_back({i,x,next});
        x=next;
    }
    return row;
}
}

class TabStrip {
    using Theme=reamier::appearance::Theme;
    using Tabs=std::vector<strip::Tab>;
    std::optional<strip::Event> pending;
public:
    std::optional<strip::Event> poll() {return std::exchange(pending,std::nullopt);}
#ifdef _WIN32
private:
    HWND ruler=nullptr,bar=nullptr,tip=nullptr;
    HFONT font=nullptr;
    void* owner=nullptr;
    Theme theme=reamier::appearance::fallback;
    int device=100,height=0,inset=0,wheel=0,drag=0;
    bool tracking=false,scrolling=false;
    strip::Row row;
    strip::Hit hover,pressed;
    Tabs tabs;
    std::vector<std::wstring> labels;
    std::vector<int> widths;
    std::wstring hint;

    static int monitor(HWND h) {
        using Query=UINT(WINAPI*)(HWND);
        static auto query=reinterpret_cast<Query>(GetProcAddress(GetModuleHandleW(L"user32.dll"),"GetDpiForWindow"));
        return query?std::clamp(int((query(h)*100+48)/96),100,400):100;
    }
    static COLORREF rgb(unsigned color) {return RGB(color>>16,(color>>8)&255,color&255);}
    static void fill(HDC dc,int x,int y,int right,int bottom,unsigned color) {
        RECT r{x,y,right,bottom};
        SetDCBrushColor(dc,rgb(color));
        FillRect(dc,&r,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    }
    // Use paths in device pixels. No symbol-font availability or emoji fallback.
    enum class Glyph {locked,unlock,close,left,right};
    void glyph(HDC dc,int x,Glyph kind,unsigned color) const {
        const int y=height/2,u=(std::max)(1,(height+12)/24),r=(height+1)/6;
        auto pen=CreatePen(PS_SOLID,u,rgb(color));
        if(!pen)return;
        auto previous=SelectObject(dc,pen);
        if(kind==Glyph::locked || kind==Glyph::unlock) {
            const int cx=x+(kind==Glyph::unlock?r:0);
            const int a=3*r/4;
            const int shoulder=y-r/2;
            Arc(dc,cx-a,shoulder-a,cx+a+1,shoulder+a+1,cx+a,shoulder,cx-a,shoulder);
            if(kind==Glyph::unlock) {
                MoveToEx(dc,cx-a,shoulder,nullptr);
                LineTo(dc,cx-a,y+u);
            }
            auto brush=SelectObject(dc,GetStockObject(HOLLOW_BRUSH));
            Rectangle(dc,x-r,shoulder,x+r+1,y+r+1);
            SelectObject(dc,brush);
            fill(dc,x-u/2,y,x+(u+1)/2,y+r/2+u,color);
        } else if(kind==Glyph::close) {
            MoveToEx(dc,x-r,y-r,nullptr);LineTo(dc,x+r+1,y+r+1);
            MoveToEx(dc,x-r,y+r,nullptr);LineTo(dc,x+r+1,y-r-1);
        } else {
            const int d=kind==Glyph::left ? r/2 : -r/2;
            POINT points[]={{x+d,y-r},{x-d,y},{x+d,y+r}};
            Polyline(dc,points,3);
        }
        SelectObject(dc,previous);
        DeleteObject(pen);
    }
    bool enabled(strip::Part part) const {
        return part==strip::Part::previous ? row.first>1 :
               !row.slots.empty() && row.slots.back().index+1<int(tabs.size());
    }
    void paint(HDC dc) const {
        using strip::Part;
        const auto& c=reamier::appearance::palette(theme);
        const int h=height,width=row.width,line=(std::max)(1,(h+12)/24);
        const int saved=SaveDC(dc);
        if(!saved)return;
        fill(dc,0,0,width,h,c.surface_panel);
        fill(dc,0,h-line,width,h,c.line_divider);
        if(font)SelectObject(dc,font);
        SetBkMode(dc,TRANSPARENT);
        for(auto slot:row.slots) {
            const auto& tab=tabs[slot.index];
            const bool hot=hover.index==slot.index;
            const int left=slot.left,right=slot.right;
            fill(dc,left,0,right-line,h-line,tab.active?c.state_selected:hot?c.state_hover:c.surface_raised);
            fill(dc,right-line,0,right,h,c.line_divider);
            if(tab.active)fill(dc,left,h-line*2,right-line,h,c.accent_action);
            if(hot && (hover.part==Part::close || hover.part==Part::pin)) {
                const int x=hover.part==Part::pin ? left : right-h;
                fill(dc,x+2*line,2*line,x+h-2*line,h-2*line,c.surface_input);
            }
            if(tab.pinned || hot)
                glyph(dc,left+h/2,tab.pinned?Glyph::locked:Glyph::unlock,
                      tab.pinned || hover.part==Part::pin?c.accent_action:c.text_secondary);
            if(slot.index)glyph(dc,right-h/2,Glyph::close,hot?c.text_primary:c.text_disabled);
            RECT text{left+h,0,right-(slot.index?h:line),h-line};
            const auto& name=labels[slot.index];
            SetTextColor(dc,rgb(tab.active || hot ? c.text_primary : c.text_secondary));
            DrawTextW(dc,name.c_str(),int(name.size()),&text,
                DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);
        }
        if(row.overflow)for(int i=0;i<2;++i) {
            const auto part=i ? Part::next : Part::previous;
            const int left=width-(2-i)*h;
            if(hover.part==part && enabled(part))fill(dc,left,0,left+h,h-line,c.state_hover);
            glyph(dc,left+h/2,i?Glyph::right:Glyph::left,enabled(part)?c.text_primary:c.text_disabled);
        }
        RestoreDC(dc,saved);
    }
    void measure() {
        labels.clear(); widths.clear();
        HDC dc=GetDC(bar);
        auto old=dc && font ? SelectObject(dc,font) : nullptr;
        for(const auto& tab:tabs) {
            const auto& name=tab.label;
            const int n=int((std::min)(name.size(),std::size_t(4096)));
            std::wstring title(n,L'\0');
            title.resize(MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,name.data(),n,title.data(),n));
            if(title.empty())title=L"...";
            SIZE size{};
            if(!dc || !GetTextExtentPoint32W(dc,title.c_str(),int(title.size()),&size))size.cx=5*height;
            widths.push_back(size.cx);
            labels.push_back(std::move(title));
        }
        if(old)SelectObject(dc,old);
        if(dc)ReleaseDC(bar,dc);
    }
    void tooltip() {
        if(!tip)return;
        using strip::Part;
        if(hover.part==Part::previous)hint=L"Previous tabs";
        else if(hover.part==Part::next)hint=L"Next tabs";
        else if(hover.index>=0) {
            hint=labels[hover.index];
            if(hover.part==Part::pin)
                hint=tabs[hover.index].pinned ? L"Unlock Viewer" : L"Lock Viewer to "+hint;
            if(hover.part==Part::close)hint=L"Close "+hint;
        } else hint.clear();
        TOOLINFOW t{};
        t.cbSize=sizeof(t);t.hwnd=bar;t.uId=reinterpret_cast<UINT_PTR>(bar);
        t.uFlags=TTF_IDISHWND|TTF_SUBCLASS;t.lpszText=hint.data();
        SendMessageW(tip,TTM_UPDATETIPTEXTW,0,reinterpret_cast<LPARAM>(&t));
    }
    void scroll(int steps) {
        if(!steps || !row.overflow)return;
        row=strip::layout(row.width,height,widths,row.first+steps);
        hover={};
        if(tip)SendMessage(tip,TTM_POP,0,0);
        InvalidateRect(bar,nullptr,FALSE);
    }
    void click(strip::Hit hit,bool middle) {
        using strip::Part;
        if(!middle && (hit.part==Part::previous || hit.part==Part::next)) {
            if(enabled(hit.part))scroll(hit.part==Part::next ? 1 : -1);
        } else if(hit.index>=0 && hit.index<int(tabs.size()) && !pending) {
            const bool close=middle || hit.part==Part::close;
            if(close && !hit.index)return;
            pending=strip::Event{owner,tabs[hit.index].id,close ? strip::Action::close :
                                 hit.part==Part::pin ? strip::Action::pin : strip::Action::select};
        }
    }
    LRESULT pointer(UINT msg,WPARAM wp,LPARAM lp) {
        const int x=short(LOWORD(lp)),y=short(HIWORD(lp));
        const auto hit=row.hit(x,y);
        if(msg==WM_MOUSEWHEEL || msg==WM_MOUSEHWHEEL) {
            wheel+=(msg==WM_MOUSEWHEEL?-1:1)*short(HIWORD(wp));
            scroll(wheel/WHEEL_DELTA);
            wheel%=WHEEL_DELTA;
        } else if(msg==WM_LBUTTONDOWN || msg==WM_MBUTTONDOWN) {
            pressed=hit;drag=x;scrolling=false;
            SetCapture(bar);
        } else if(msg==WM_LBUTTONUP || msg==WM_MBUTTONUP) {
            if(GetCapture()==bar) {
                const bool accept=!scrolling && pressed==hit;
                ReleaseCapture();
                if(accept)click(hit,msg==WM_MBUTTONUP);
            }
        } else if(msg==WM_MOUSEMOVE) {
            if(!tracking) {
                TRACKMOUSEEVENT event{sizeof(event),TME_LEAVE,bar,0};
                tracking=TrackMouseEvent(&event)!=FALSE;
            }
            if(pressed.part==strip::Part::select && row.overflow && GetCapture()==bar &&
               std::abs(x-drag)>=height) {
                scrolling=true;
                scroll((drag-x)/height);drag=x;
            } else if(!(hover==hit)) {
                hover=hit;
                tooltip();
                InvalidateRect(bar,nullptr,FALSE);
            }
        }
        return 0;
    }
    static LRESULT CALLBACK bar_proc(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data) {
        auto& self=*reinterpret_cast<TabStrip*>(data);
        switch(msg) {
        case WM_NCDESTROY:
            RemoveWindowSubclass(h,bar_proc,id);
            self.bar=nullptr;
            break;
        case WM_NCHITTEST:return HTCLIENT;
        case WM_MOUSEACTIVATE:return MA_NOACTIVATE;
        case WM_ERASEBKGND:return 1;
        case WM_PRINTCLIENT: if(wp) self.paint(reinterpret_cast<HDC>(wp)); return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            auto dc=BeginPaint(h,&ps);
            if(dc) {
                auto mem=CreateCompatibleDC(dc);
                auto bitmap=mem?CreateCompatibleBitmap(dc,self.row.width,self.height):nullptr;
                if(bitmap) {
                    auto old=SelectObject(mem,bitmap);
                    self.paint(mem);
                    BitBlt(dc,0,0,self.row.width,self.height,mem,0,0,SRCCOPY);
                    SelectObject(mem,old);DeleteObject(bitmap);
                } else self.paint(dc);
                if(mem)DeleteDC(mem);
            }
            EndPaint(h,&ps);
            return 0;
        }
        case WM_CAPTURECHANGED:self.pressed={};self.scrolling=false;return 0;
        case WM_MOUSELEAVE:
            self.tracking=false;self.hover={};InvalidateRect(h,nullptr,FALSE);return 0;
        case WM_MOUSEMOVE:case WM_MOUSEWHEEL:case WM_MOUSEHWHEEL:
        case WM_LBUTTONDOWN:case WM_LBUTTONUP:case WM_MBUTTONDOWN:case WM_MBUTTONUP:
            // No project enumeration, host edits or callbacks inside the window procedure.
            try {return self.pointer(msg,wp,lp);} catch(...) {return 0;}
        }
        return DefSubclassProc(h,msg,wp,lp);
    }
    // Leave REAPER's native project tabs, TCP, toolbar and ruler window bounds
    // untouched. Reserve a reversible nonclient inset above the ruler client.
    // ClientToScreen, mouse coordinates and the coverage bar use the inset client.
    static LRESULT CALLBACK frame_proc(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data) {
        auto& self=*reinterpret_cast<TabStrip*>(data);
        if(msg==WM_NCDESTROY) {
            RemoveWindowSubclass(h,frame_proc,id);
            self.ruler=nullptr;
            if(self.bar)ShowWindow(self.bar,SW_HIDE);
        }
        const auto result=DefSubclassProc(h,msg,wp,lp);
        if(h==self.ruler && msg==WM_NCCALCSIZE && lp) {
            auto& r=wp?reinterpret_cast<NCCALCSIZE_PARAMS*>(lp)->rgrc[0]:*reinterpret_cast<RECT*>(lp);
            self.inset=strip::fits(r.right-r.left,r.bottom-r.top,self.height,self.device)?self.height:0;
            r.top+=self.inset;
            if(self.inset)return wp?WVR_REDRAW:0;
        }
        if(h==self.ruler && msg==WM_NCPAINT && self.bar)InvalidateRect(self.bar,nullptr,FALSE);
        return result;
    }
    UINT_PTR key() const {return reinterpret_cast<UINT_PTR>(this);}
    static void frame_change(HWND h) {
        SetWindowPos(h,nullptr,0,0,0,0,SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOMOVE|SWP_NOSIZE|SWP_FRAMECHANGED);
    }
    bool attach(HWND main,HWND native) {
        bar=CreateWindowExW(WS_EX_NOPARENTNOTIFY,L"STATIC",L"ReaMier Compositions",
                WS_CHILD|WS_CLIPSIBLINGS,0,0,0,0,main,nullptr,GetModuleHandleW(nullptr),nullptr);
        const auto data=reinterpret_cast<DWORD_PTR>(this);
        if(!bar || !SetWindowSubclass(bar,bar_proc,key(),data) ||
           !SetWindowSubclass(native,frame_proc,key(),data))return false;
        ruler=native;
        tip=CreateWindowExW(WS_EX_TOPMOST|WS_EX_NOACTIVATE,TOOLTIPS_CLASSW,nullptr,
             WS_POPUP|TTS_ALWAYSTIP|TTS_NOPREFIX,0,0,0,0,bar,nullptr,GetModuleHandleW(nullptr),nullptr);
        if(tip) {
            TOOLINFOW t{};
            t.cbSize=sizeof(t);t.uFlags=TTF_IDISHWND|TTF_SUBCLASS;
            t.hwnd=bar;t.uId=reinterpret_cast<UINT_PTR>(bar);t.lpszText=hint.data();
            SendMessageW(tip,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&t));
        }
        return true;
    }
public:
    void clear() {
        if(tip && IsWindow(tip))DestroyWindow(tip);
        tip=nullptr;
        if(bar && IsWindow(bar))DestroyWindow(bar);
        bar=nullptr;
        auto h=std::exchange(ruler,nullptr);
        if(h && IsWindow(h) && RemoveWindowSubclass(h,frame_proc,key()))frame_change(h);
        if(font)DeleteObject(font);
        font=nullptr;
        owner=nullptr;tabs.clear();labels.clear();widths.clear();pending.reset();
        row={};height=inset=wheel=0;hover={};pressed={};tracking=scrolling=false;
    }
    void update(HWND main,void* project,const Tabs& next,int percent=100,
                Theme style=reamier::appearance::fallback) {
        auto h=main && project && !next.empty()?GetDlgItem(main,1005):nullptr;
        if(!h || !IsWindowVisible(h)) {if(bar || ruler)clear();return;}
        if(h!=ruler || !bar) {
            clear();
            wchar_t cls[64]{};
            if(GetParent(h)!=main || !GetClassNameW(h,cls,64) || std::wcscmp(cls,L"REAPERTimeDisplay"))return;
            if(!attach(main,h)){clear();return;}
        }
        const int dpi=monitor(h);
        const int px=strip::row_height(reamier::appearance::ui_percent(dpi,percent));
        const bool scaled=px!=height || device!=dpi;
        if(scaled) {
            height=px;device=dpi;
            if(font)DeleteObject(font);
            font=CreateFontW(-(height*13+12)/24,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,
                             DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,
                             CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
            frame_change(h);
        }
        RECT r{},outer{};
        POINT origin{};
        if(h!=ruler || !bar || !GetClientRect(h,&r) || !GetWindowRect(h,&outer) ||
           !ClientToScreen(h,&origin))return;
        const bool room=strip::fits(r.right,r.bottom+inset,height,device);
        const bool clean=inset==height && origin.y-outer.top>=height;
        if(!strip::may_label(r.right>r.bottom,room,clean,!next.empty())) {
            if(IsWindowVisible(bar))ShowWindow(bar,SW_HIDE);
            return;
        }
        const bool changed=owner!=project || tabs!=next;
        const bool resize=row.width!=r.right;
        const bool recolor=theme!=style;
        if(changed || scaled || resize) {
            if(GetCapture()==bar)ReleaseCapture();
            pressed={};hover={};
            if(tip)SendMessage(tip,TTM_POP,0,0);
            if(owner!=project){row.first=1;pending.reset();}
            owner=project;
            if(changed || scaled) {tabs=next;measure();}
            int active=-1;
            for(int i=0;i<int(tabs.size());++i)if(tabs[i].active)active=i;
            row=strip::layout(r.right,height,widths,row.first,active);
        }
        theme=style;
        RECT current{};
        const int y=origin.y-height;
        if(!GetWindowRect(bar,&current) || current.left!=origin.x || current.top!=y ||
           changed || scaled || resize || !IsWindowVisible(bar)) {
            origin.y=y;
            ScreenToClient(main,&origin);
            SetWindowPos(bar,HWND_TOP,origin.x,origin.y,row.width,height,SWP_NOACTIVATE|SWP_SHOWWINDOW);
        }
        if(changed || scaled || resize || recolor)InvalidateRect(bar,nullptr,FALSE);
    }
#else
    void clear() {pending.reset();}
    void update(void*,void*,const Tabs&,int=100,Theme=reamier::appearance::fallback) {}
#endif
};
}
