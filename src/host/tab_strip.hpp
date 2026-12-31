// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ui_scale.hpp"
#include "ui_theme.hpp"
#include <algorithm>
#include <chrono>
#include <string_view>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <cstdlib>
#include <iterator>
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
// Stable command IDs index native_toolbar::commands. Visual order belongs to
// Row, so rearranging the strip never remaps a shortcut or toggle state.
enum class Tool {audio,video,layout,create,viewer,ram,dock,lock,tabs,parent,settings,more};
constexpr int tool_count=int(Tool::more)+1;
enum class Group {workspace,viewer,composition,menu};
struct ToolInfo {Group group;std::string_view help;};
inline constexpr ToolInfo tools[]={
    {Group::workspace,"Audio workspace"},
    {Group::workspace,"Video workspace"},
    {Group::workspace,"Workspace layout"},
    {Group::composition,"Create video track"},
    {Group::viewer,"Show or hide Viewer"},
    {Group::viewer,"Start or stop RAM preview of the time selection"},
    {Group::viewer,"Dock or float Viewer"},
    {Group::viewer,"Lock or unlock Viewer"},
    {Group::composition,"Compositions and Viewer target"},
    {Group::composition,"Return to parent and sync edits"},
    {Group::composition,"Composition Settings (Ctrl+K)"},
    {Group::menu,"ReaMier menu"}
};
static_assert(std::size(tools)==tool_count);
constexpr std::string_view tool_help(Tool tool){return tools[int(tool)].help;}
constexpr int tool_pitch(int height) {return (5*height+3)/4;}
constexpr int button_count(int width,int height) {
    if(height<14 || height>96 || width>32768 || width<8*height)return 0;
    return (std::min)(tool_count,(std::min)(width-8*height,width/2)/tool_pitch(height));
}
constexpr bool allowed(bool current,bool generation,bool editing,bool safe,bool chosen) {
    return current && generation && editing && safe && chosen;
}
constexpr unsigned bit(Tool t) {return 1u<<int(t);}
enum class Action {select,pin,close,move,tool,menu};
struct Event {
    void* project;
    std::string id; // empty for a command or generic menu; Root has token @root
    Action action;
    std::string target={};
    Tool tool=Tool::more;
    int x=0,y=0;
};
constexpr bool may_label(bool horizontal,bool room,bool clean,bool named) {
    return horizontal && room && clean && named;
}
// REAPER has no project tab control when only one RPP is open. In that
// case scale the standard 16-pixel row once, using the monitor DPI.
constexpr int row_height(int dpi,int native=0) {
    return native>=14 && native<=96 ? native : (16*std::clamp(dpi,100,400)+50)/100;
}
constexpr int lock_radius(int height) {return (height+2)/4;}
constexpr unsigned tab_color(int rgb,unsigned fallback) {
    return reamier::appearance::theme_rgb(rgb,fallback);
}
struct Colors {
    unsigned background,selected,face,selected_text,text;
    bool operator!=(const Colors& b) const {
        return background!=b.background || selected!=b.selected || face!=b.face ||
               selected_text!=b.selected_text || text!=b.text;
    }
};
template<class Read>
inline Colors colors(Read read,reamier::appearance::Theme theme) {
    const auto& f=reamier::appearance::palette(theme);
    const auto d=reamier::appearance::DockerColors::sample(read);
    return {tab_color(d.background,f.surface_panel),tab_color(d.selected,f.state_selected),
            tab_color(d.face,f.surface_raised),tab_color(d.selected_text,f.text_primary),
            tab_color(d.text,f.text_secondary)};
}
inline Colors defaults() {
    return colors([](const char*){return -1;},reamier::appearance::fallback);
}
// Stable IDs are resolved again only at drop. Never move the Root sentinel,
// switch edit scope, touch project content or create an Undo step.
inline bool move_tab(std::vector<std::string>& order,const std::string& id,const std::string& target) {
    if(order.empty() || !order.front().empty() || id.empty() || target.empty() || id==target)return false;
    const auto from=std::find(order.begin()+1,order.end(),id);
    const auto to=std::find(order.begin()+1,order.end(),target);
    if(from==order.end() || to==order.end())return false;
    if(from<to)std::rotate(from,from+1,to+1);
    else std::rotate(to,from,from+1);
    return true;
}
// Keep at least 32 logical pixels of the native ruler available.
constexpr bool fits(int width,int height,int row,int device) {
    return row>=14 && row<=96 && width>=8*row && width<=32768 &&
           height>=row+(32*std::clamp(device,100,400)+50)/100;
}

enum class Part {none,select,pin,close,previous,next,tool};
struct Hit {
    int index=-1;
    Part part=Part::none;
    Tool tool=Tool::more;
    bool operator==(Hit x) const {return x.index==index && x.part==part && x.tool==tool;}
};
struct Slot {int index,left,right;};
struct Row {
    std::vector<Slot> slots;
    int width=0,height=0,first=1;
    bool overflow=false;
    int buttons=0;
    int tools_left() const {return width-buttons*tool_pitch(height);}
    Tool tool_at(int i) const {
        // Keep the most useful commands and a way to reach all others.
        if(i==buttons-1)return Tool::more;
        constexpr Tool full[]={Tool::audio,Tool::video,Tool::layout,
            Tool::viewer,Tool::ram,Tool::dock,Tool::lock,
            Tool::create,Tool::tabs,Tool::parent,Tool::settings};
        static_assert(std::size(full)==tool_count-1);
        if(buttons==tool_count)return full[i];
        // This row is only visible in Video, so keep the switch back to
        // Audio before showing a button for the current workspace.
        constexpr Tool compact[]={Tool::viewer,Tool::ram,Tool::settings,Tool::create,
            Tool::tabs,Tool::parent,Tool::dock,Tool::lock,Tool::audio,Tool::layout};
        static_assert(std::size(compact)==tool_count-2);
        return compact[i];
    }
    bool divider(int i) const {
        return !i || tools[int(tool_at(i))].group!=tools[int(tool_at(i-1))].group;
    }
    Hit hit(int x,int y) const {
        if(x<0 || x>=width || y<0 || y>=height)return {};
        const int edge=tools_left();
        if(x>=edge)return {-1,Part::tool,tool_at((x-edge)/tool_pitch(height))};
        if(overflow && x>=edge-2*height)
            return {-1,x<edge-height ? Part::previous : Part::next};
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
    if(height<14 || height>96 || width<8*height || width>32768 || titles.empty())return row;
    const int n=int(titles.size()),root=3*height;
    auto preferred=[&](int i) {
        return std::clamp(std::clamp(titles[i],0,10*height)+5*height/2,
                          9*height/2,10*height);
    };
    row.width=width;
    row.height=height;
    row.buttons=button_count(width,height);
    width=row.tools_left();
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
    using Tabs=std::vector<strip::Tab>;
    std::optional<strip::Event> pending;
public:
    std::optional<strip::Event> poll() {return std::exchange(pending,std::nullopt);}
#if defined(_WIN32) || (defined(__linux__) && defined(_WDL_SWELL_H_) && defined(SWELL_PROVIDED_BY_APP))
private:
    HWND ruler=nullptr,bar=nullptr;
    HFONT font=nullptr;
    void* owner=nullptr;
    strip::Colors theme=strip::defaults();
    unsigned checks=0;
    int device=100,height=0,inset=0,wheel=0,drag=0;
    bool tracking=false,moving=false,middle_down=false;
    strip::Row row;
    strip::Hit hover,pressed;
    Tabs tabs;
    std::vector<int> widths;
#ifdef _WIN32
    HWND tip=nullptr;
    std::vector<std::wstring> labels;
    std::wstring hint;

    static int monitor(HWND h) {
        using Query=UINT(WINAPI*)(HWND);
        static auto query=reinterpret_cast<Query>(GetProcAddress(GetModuleHandleW(L"user32.dll"),"GetDpiForWindow"));
        return query?std::clamp(int((query(h)*100+48)/96),100,400):100;
    }
#else
    RECT reserved{};
    using Clock=std::chrono::steady_clock;
    Clock::time_point hoverSince{};
    strip::Hit tipTarget{};
    bool tipVisible=false;
    void (*hostTip)(const char*,int,int,bool)=nullptr;
    // SWELL does not provide Win32 tooltip controls. Call REAPER only from
    // the existing UI tick and only when a hint actually changes.
    void clearTip(){
        if(tipVisible && hostTip)hostTip("",0,0,false);
        tipVisible=false;tipTarget={};
    }
    void updateTip(){
        if(!hostTip)return;
        if(moving || GetCapture() || hover.part==strip::Part::none){clearTip();return;}
        if(!(tipTarget==hover)){
            clearTip();
            tipTarget=hover;
            hoverSince=Clock::now();
            return;
        }
        if(tipVisible || Clock::now()-hoverSince<std::chrono::milliseconds(450))return;
        std::string text;
        using strip::Part;
        if(hover.part==Part::tool)text=strip::tool_help(hover.tool);
        else if(hover.part==Part::previous)text="Previous tabs";
        else if(hover.part==Part::next)text="Next tabs";
        else if(hover.index>=0 && hover.index<int(tabs.size())){
            const auto& tab=tabs[hover.index];
            text=tab.label;
            if(hover.part==Part::pin)text=tab.pinned?"Unlock Viewer":"Lock Viewer to "+text;
            if(hover.part==Part::close)text="Close "+text;
        }
        if(text.empty())return;
        POINT p{};GetCursorPos(&p);
        hostTip(text.c_str(),p.x,p.y+height,false);
        tipVisible=true;
    }
    static int monitor(HWND) {
        return SWELL_GetScaling256?std::clamp((SWELL_GetScaling256()*100+128)/256,100,400):100;
    }
#endif
    static COLORREF rgb(unsigned color) {return RGB(color>>16,(color>>8)&255,color&255);}
    static void fill(HDC dc,int x,int y,int right,int bottom,unsigned color) {
        RECT r{x,y,right,bottom};
#ifdef _WIN32
        SetDCBrushColor(dc,rgb(color));
        FillRect(dc,&r,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
#else
        if(auto brush=CreateSolidBrush(rgb(color))) {
            FillRect(dc,&r,brush);
            DeleteObject(brush);
        }
#endif
    }
    // Use paths in device pixels. No symbol-font availability or emoji fallback.
    enum class Glyph {locked,unlock,close,left,right};
    void glyph(HDC dc,int x,Glyph kind,unsigned color) const {
        const bool lock=kind==Glyph::locked || kind==Glyph::unlock;
        const int y=height/2,u=(std::max)(1,(height+8)/20);
        const int r=lock?strip::lock_radius(height):(height+2)/5;
        auto pen=CreatePen(PS_SOLID,u,rgb(color));
        if(!pen)return;
        auto previous=SelectObject(dc,pen);
        if(lock) {
            // Keep the arch hollow even on the smallest native tab. The
            // open shackle pivots out to the right inside the same hit box.
            const int cx=x+(kind==Glyph::unlock?r:0),a=r/2;
            const int shoulder=y-u,top=shoulder-r;
            MoveToEx(dc,cx-a,shoulder,nullptr);
            LineTo(dc,cx-a,top+u);
            LineTo(dc,cx-a+u,top);
            LineTo(dc,cx+a-u,top);
            LineTo(dc,cx+a,top+u);
            LineTo(dc,cx+a,kind==Glyph::unlock?shoulder-u:shoulder);
            auto brush=SelectObject(dc,GetStockObject(NULL_BRUSH));
            Rectangle(dc,x-r,shoulder,x+r+1,y+r+1);
            SelectObject(dc,brush);
            fill(dc,x-u/2,y+u,x+(u+1)/2,y+r-u,color);
        } else if(kind==Glyph::close) {
            MoveToEx(dc,x-r,y-r,nullptr);LineTo(dc,x+r+1,y+r+1);
            MoveToEx(dc,x-r,y+r,nullptr);LineTo(dc,x+r+1,y-r-1);
        } else {
            const int d=kind==Glyph::left ? r/2 : -r/2;
            MoveToEx(dc,x+d,y-r,nullptr);LineTo(dc,x-d,y);LineTo(dc,x+d,y+r);
        }
        SelectObject(dc,previous);
        DeleteObject(pen);
    }
#include "tab_icons.hpp"
    bool enabled(strip::Part part) const {
        return part==strip::Part::previous ? row.first>1 :
               !row.slots.empty() && row.slots.back().index+1<int(tabs.size());
    }
    static unsigned blend(unsigned a,unsigned b) {
        return (a&b)+(((a^b)&0xfefefe)>>1);
    }
    void paint(HDC dc) const {
        using strip::Part;
        const auto& c=theme;
        const int h=height,width=row.width,line=(std::max)(1,(h+12)/24);
#ifdef _WIN32
        const int saved=SaveDC(dc);
        if(!saved)return;
#endif
        fill(dc,0,0,width,h,c.background);
        const auto old=font?SelectObject(dc,font):nullptr;
        SetBkMode(dc,TRANSPARENT);
        for(auto slot:row.slots) {
            const auto& tab=tabs[slot.index];
            const bool hot=!moving && hover.index==slot.index;
            const int left=slot.left,right=slot.right;
            const auto fg=tab.active?c.selected_text:c.text;
            const auto bg=tab.active?c.selected:c.face;
            const auto mid=blend(fg,bg);
            const int top=tab.active?line:2*line;
            const auto face=hot?blend(bg,blend(bg,mid)):bg;
            fill(dc,left,top+line,right-line,h,face);
            fill(dc,left+line,top,right-2*line,top+line,face);
            if(hot && (hover.part==Part::close || hover.part==Part::pin)) {
                const int x=hover.part==Part::pin ? left : right-h;
                fill(dc,x+2*line,2*line,x+h-2*line,h-2*line,blend(bg,mid));
            }
            if(tab.pinned || hot)
                glyph(dc,left+h/2,tab.pinned?Glyph::locked:Glyph::unlock,fg);
            if(slot.index)glyph(dc,right-h/2,Glyph::close,hot?fg:blend(mid,fg));
            RECT text{left+h,line,right-(slot.index?h:line),h};
            SetTextColor(dc,rgb(fg));
#ifdef _WIN32
            const auto& name=labels[slot.index];
            DrawTextW(dc,name.c_str(),int(name.size()),&text,
                DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);
#else
            // SWELL clips instead of adding ellipses. Keep the beginning of
            // a wide UTF-8 label visible, even in the last partial slot.
            DrawText(dc,tab.label.c_str(),-1,&text,
                (widths[slot.index]>text.right-text.left?DT_LEFT:DT_CENTER)|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
#endif
            if(can_drop(hover) && hover.index==slot.index) {
                // Moving right inserts after the target, moving left before it.
                const int edge=slot.index>pressed.index ? right-2*line : left;
                fill(dc,edge,0,edge+2*line,h,fg);
            }
        }
        if(row.overflow)for(int i=0;i<2;++i) {
            const auto part=i ? Part::next : Part::previous;
            const int left=row.tools_left()-(2-i)*h;
            if(hover.part==part && enabled(part))fill(dc,left,0,left+h,h,c.face);
            glyph(dc,left+h/2,i?Glyph::right:Glyph::left,enabled(part)?c.text:blend(c.text,c.background));
        }
        const int pitch=strip::tool_pitch(h);
        for(int i=0;i<row.buttons;++i) {
            const auto tool=row.tool_at(i);
            const int x=row.tools_left()+pitch*i;
            const bool hot=hover.part==Part::tool && hover.tool==tool && !moving;
            const bool on=(checks&strip::bit(tool))!=0;
            const auto fg=on?c.selected_text:c.text;
            const auto bg=on?c.selected:c.background;
            if(on || hot)fill(dc,x+line,0,x+pitch-line,h,hot?blend(bg,blend(fg,bg)):bg);
            if(row.divider(i))
                fill(dc,x,h/6,x+line,h-h/6,blend(c.background,c.text));
            tool_glyph(dc,x+pitch/2,tool,fg);
        }
        if(old)SelectObject(dc,old);
#ifdef _WIN32
        RestoreDC(dc,saved);
#endif
    }
    void measure() {
#ifdef _WIN32
        labels.clear();
#endif
        widths.clear();
        HDC dc=GetDC(bar);
        auto old=dc && font ? SelectObject(dc,font) : nullptr;
        for(const auto& tab:tabs) {
            const auto& name=tab.label;
#ifdef _WIN32
            const int n=int((std::min)(name.size(),std::size_t(4096)));
            std::wstring title(n,L'\0');
            title.resize(MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,name.data(),n,title.data(),n));
            if(title.empty())title=L"...";
            SIZE size{};
            if(!dc || !GetTextExtentPoint32W(dc,title.c_str(),int(title.size()),&size))size.cx=5*height;
            widths.push_back(size.cx);
            labels.push_back(std::move(title));
#else
            RECT r{};
            if(dc)DrawText(dc,name.c_str(),-1,&r,DT_SINGLELINE|DT_NOPREFIX|DT_CALCRECT);
            widths.push_back(r.right>0?r.right:5*height);
#endif
        }
        if(old)SelectObject(dc,old);
        if(dc)ReleaseDC(bar,dc);
    }
#ifdef _WIN32
    void tooltip() {
        if(!tip)return;
        using strip::Part;
        if(hover.part==Part::previous)hint=L"Previous tabs";
        else if(hover.part==Part::next)hint=L"Next tabs";
        else if(hover.part==Part::tool) {
            const auto name=strip::tool_help(hover.tool);
            hint.assign(name.begin(),name.end());
        } else if(hover.index>=0) {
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
#endif
    void scroll(int steps) {
        if(!steps || !row.overflow)return;
        row=strip::layout(row.width,height,widths,row.first+steps);
        hover={};
#ifdef _WIN32
        if(tip)SendMessage(tip,TTM_POP,0,0);
#endif
        InvalidateRect(bar,nullptr,FALSE);
    }
    void context(strip::Hit hit,int x,int y) {
        if(pending || GetCapture() || moving)return;
        POINT at{x,y};
        ClientToScreen(bar,&at);
        pending=strip::Event{owner,hit.index>=0?tabs[hit.index].id:std::string{},
                             strip::Action::menu,{},strip::Tool::more,int(at.x),int(at.y)};
#ifdef _WIN32
        if(tip)SendMessage(tip,TTM_POP,0,0);
#endif
    }
    void click(strip::Hit hit,bool middle) {
        using strip::Part;
        if(!middle && hit.part==Part::tool && !pending) {
            if(hit.tool==strip::Tool::more)context(hit,row.width-strip::tool_pitch(height),height);
            else pending=strip::Event{owner,{},strip::Action::tool,{},hit.tool};
        } else if(!middle && (hit.part==Part::previous || hit.part==Part::next)) {
            if(enabled(hit.part))scroll(hit.part==Part::next ? 1 : -1);
        } else if(hit.index>=0 && hit.index<int(tabs.size()) && !pending) {
            const bool close=middle || hit.part==Part::close;
            if(close && !hit.index)return;
            pending=strip::Event{owner,tabs[hit.index].id,close ? strip::Action::close :
                                 hit.part==Part::pin ? strip::Action::pin : strip::Action::select};
        }
    }
    bool can_drop(strip::Hit hit) const {
        return moving && hit.index>0 && hit.index!=pressed.index;
    }
    void cancel_gesture() {
        if(moving) {
            moving=false;
            hover={};
            InvalidateRect(bar,nullptr,FALSE);
        }
        pressed={};
    }
    LRESULT pointer(UINT msg,WPARAM wp,LPARAM lp) {
        using strip::Part;
        const int x=short(LOWORD(lp)),y=short(HIWORD(lp));
        const auto hit=row.hit(x,y);
        if(msg==WM_RBUTTONUP) {
            context(hit,x,y);
        } else if(msg==WM_CONTEXTMENU) {
            POINT pt{x,y};
            if(lp==-1)pt={row.width-strip::tool_pitch(height),height/2};
            else ScreenToClient(bar,&pt);
            context(row.hit(pt.x,pt.y),pt.x,pt.y);
        } else if(msg==WM_MOUSEWHEEL || msg==WM_MOUSEHWHEEL) {
            wheel+=(msg==WM_MOUSEWHEEL?-1:1)*short(HIWORD(wp));
            scroll(wheel/120);
            wheel%=120;
        } else if(msg==WM_LBUTTONDOWN || msg==WM_MBUTTONDOWN) {
            if(GetCapture()==bar)return 0;
            pressed=hit;drag=x;moving=false;middle_down=msg==WM_MBUTTONDOWN;
            SetCapture(bar);
        } else if(msg==WM_LBUTTONUP || msg==WM_MBUTTONUP) {
            if(GetCapture()==bar && middle_down==(msg==WM_MBUTTONUP)) {
                const bool accept=!moving && pressed==hit;
                const int source=can_drop(hit)?pressed.index:-1;
                cancel_gesture();
                ReleaseCapture();
                if(accept)click(hit,msg==WM_MBUTTONUP);
                else if(source>0 && !pending)
                    pending=strip::Event{owner,tabs[source].id,strip::Action::move,tabs[hit.index].id};
            }
        } else if(msg==WM_MOUSEMOVE) {
#ifdef _WIN32
            if(!tracking) {
                TRACKMOUSEEVENT event{sizeof(event),TME_LEAVE,bar,0};
                tracking=TrackMouseEvent(&event)!=FALSE;
            }
#endif
            if(!moving && !middle_down && pressed.index>0 && pressed.part==Part::select &&
               GetCapture()==bar && std::abs(x-drag)>=(std::max)(3,height/4)) {
                moving=true;
#ifdef _WIN32
                if(tip)SendMessage(tip,TTM_POP,0,0);
#endif
                InvalidateRect(bar,nullptr,FALSE);
            }
            if(!(hover==hit)) {
                // Wheel and arrow entry scroll the viewport, never the source index.
                if(moving && (hit.part==Part::previous || hit.part==Part::next) && enabled(hit.part))
                    scroll(hit.part==Part::next ? 1 : -1);
                hover=hit;
#ifdef _WIN32
                if(!moving)tooltip();
#endif
                InvalidateRect(bar,nullptr,FALSE);
            }
        }
        return 0;
    }
#ifdef _WIN32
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
        case WM_CANCELMODE:
            if(GetCapture()==h)ReleaseCapture();
            self.cancel_gesture();return 0;
        case WM_CAPTURECHANGED:self.cancel_gesture();return 0;
        case WM_MOUSELEAVE:
            self.tracking=false;self.hover={};InvalidateRect(h,nullptr,FALSE);return 0;
        case WM_RBUTTONDOWN:return 0;
        case WM_RBUTTONUP:case WM_CONTEXTMENU:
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
        wchar_t cls[64]{};
        if(!GetClassNameW(native,cls,64) || std::wcscmp(cls,L"REAPERTimeDisplay"))return false;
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
    void detach() {
        labels.clear();
        auto h=std::exchange(ruler,nullptr);
        if(h && IsWindow(h) && RemoveWindowSubclass(h,frame_proc,key()))frame_change(h);
    }
#else
    // A template-free SWELL dialog is our own child, with the callback
    // receiving WM_CREATE directly. Never replace a native SWELL window proc.
    static LRESULT bar_proc(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
        if(msg==WM_CREATE)SetWindowLong(h,GWL_USERDATA,lp);
        auto self=reinterpret_cast<TabStrip*>(GetWindowLong(h,GWL_USERDATA));
        if(self)switch(msg) {
        case WM_DESTROY:
            SetWindowLong(h,GWL_USERDATA,0);
            self->bar=nullptr;
            break;
        case WM_NCHITTEST:return HTCLIENT;
        case WM_ERASEBKGND:return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            if(auto dc=BeginPaint(h,&ps))self->paint(dc);
            EndPaint(h,&ps);
            return 0;
        }
        case WM_CAPTURECHANGED:self->cancel_gesture();return 0;
        case WM_RBUTTONDOWN:return 0;
        case WM_RBUTTONUP:case WM_CONTEXTMENU:
        case WM_MOUSEMOVE:case WM_MOUSEWHEEL:case WM_MOUSEHWHEEL:
        case WM_LBUTTONDOWN:case WM_LBUTTONUP:case WM_MBUTTONDOWN:case WM_MBUTTONUP:
            try {return self->pointer(msg,wp,lp);} catch(...) {return 0;}
        }
        return DefWindowProc(h,msg,wp,lp);
    }
    static constexpr auto key="ReaMier.Compositions";
    // SWELL GetWindowRect for a child returns a screen origin. Retain
    // parent-relative positions so dragging the main window never adds an inset.
    static bool bounds(HWND h,RECT& r) {
        if(!GetWindowRect(h,&r))return false;
        POINT p{r.left,r.top};
        ScreenToClient(GetParent(h),&p);
        r={p.x,p.y,p.x+r.right-r.left,p.y+r.bottom-r.top};
        return true;
    }
    static bool matches(RECT a,RECT b) {
        return a.left==b.left && a.top==b.top && a.right==b.right && a.bottom==b.bottom;
    }
    static void position(HWND h,RECT r) {
        SetWindowPos(h,nullptr,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_NOACTIVATE|SWP_NOZORDER);
    }
    bool attach(HWND main,HWND native) {
        char cls[64]{};
        if(!GetClassName(native,cls,64) || GetProp(native,key))return false;
        if(std::strcmp(cls,"REAPERTimeDisplay")) {
            // Unnamed SWELL controls default to "unknown". Require the
            // matching edge of the native Arrange child as a second check.
            auto arrange=GetDlgItem(main,1000);
            RECT a{},b{};
            if(std::strcmp(cls,"unknown") || !arrange || !bounds(arrange,a) || !bounds(native,b)
               || a.top!=b.bottom || a.left!=b.left || a.right!=b.right)return false;
        }
        bar=SWELL_CreateDialog(nullptr,nullptr,main,bar_proc,reinterpret_cast<LPARAM>(this));
        if(!bar || GetParent(bar)!=main || !SetProp(native,key,this))return false;
        ruler=native;
        return true;
    }
    void detach() {
        auto h=std::exchange(ruler,nullptr);
        if(!h || !IsWindow(h) || GetProp(h,key)!=this)return;
        RemoveProp(h,key);
        RECT r{};
        if(inset && bounds(h,r) && matches(r,reserved)) {
            r.top-=inset;
            position(h,r);
        }
    }
#endif
public:
#ifndef _WIN32
    void set_tooltip(void (*callback)(const char*,int,int,bool)){hostTip=callback;}
#endif
    void clear() {
#ifdef _WIN32
        if(tip && IsWindow(tip))DestroyWindow(tip);
        tip=nullptr;
#else
        clearTip();
#endif
        if(bar && IsWindow(bar))DestroyWindow(bar);
        bar=nullptr;
        detach();
        if(font)DeleteObject(font);
        font=nullptr;
        owner=nullptr;tabs.clear();widths.clear();pending.reset();
        row={};checks=0;height=inset=wheel=0;hover={};pressed={};tracking=moving=middle_down=false;
    }
    void update(HWND main,void* project,const Tabs& next,strip::Colors style=strip::defaults(),unsigned active_tools=0) {
#ifndef _WIN32
        if(!SWELL_CreateDialog || !GetDlgItem || !GetClassName || !GetProp || !SetProp || !RemoveProp)return;
#endif
        auto h=main && project && !next.empty()?GetDlgItem(main,1005):nullptr;
        if(!h || !IsWindowVisible(h)) {if(bar || ruler)clear();return;}
        if((bar || ruler) && (h!=ruler || !bar))clear();
        if(GetParent(h)!=main){clear();return;}
        const int dpi=monitor(h);
        auto projects=GetDlgItem(main,999);
        RECT tabs_rect{};
        if(projects && IsWindowVisible(projects))GetClientRect(projects,&tabs_rect);
        const int px=strip::row_height(dpi,tabs_rect.bottom-tabs_rect.top);
        RECT r{};
        POINT origin{};
#ifndef _WIN32
        if(ruler && GetProp(h,key)!=this)clear();
        // REAPER may resize just the TCP or right docker. Preserve that
        // horizontal change without applying a second vertical inset.
        RECT native{};
        if(!bounds(h,native)){clear();return;}
        if(inset && native.top==reserved.top && native.bottom==reserved.bottom) {
            reserved=native;
            native.top-=inset;
        } else inset=0;
        if(GetCapture() && GetCapture()!=bar) {
            clearTip();
            if(!inset && bar && IsWindowVisible(bar))ShowWindow(bar,SW_HIDE);
            return;
        }
        const int width=native.right-native.left,full=native.bottom-native.top;
        GetClientRect(h,&r);
        const bool room=strip::fits(width,full,px,dpi);
        const bool clean=r.right==width && r.bottom==full-inset;
        if(!strip::may_label(width>full,room,clean,!next.empty())){clear();return;}
#endif
        if(!bar && !attach(main,h)){clear();return;}
        const bool scaled=px!=height || device!=dpi;
        if(scaled) {
            height=px;device=dpi;
            if(font)DeleteObject(font);
#ifdef _WIN32
            font=CreateFontW(-(height*12+8)/16,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,
                             DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,
                             CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
            frame_change(h);
#else
            font=CreateFont(-(height*12+8)/16,0,0,0,FW_NORMAL,0,0,0,0,0,0,0,0,"Sans");
#endif
        }
#ifdef _WIN32
        RECT outer{};
        if(h!=ruler || !bar || !GetClientRect(h,&r) || !GetWindowRect(h,&outer) ||
           !ClientToScreen(h,&origin))return;
        const bool room=strip::fits(r.right,r.bottom+inset,height,device);
        const bool clean=inset==height && origin.y-outer.top>=height;
        if(!strip::may_label(r.right>r.bottom,room,clean,!next.empty())) {
            if(IsWindowVisible(bar))ShowWindow(bar,SW_HIDE);
            return;
        }
#else
        if(inset!=height) {
            reserved=native;
            reserved.top+=height;
            inset=height;
            position(h,reserved);
            RECT check{};
            if(!bar || !IsWindow(h) || !bounds(h,check) || !matches(check,reserved)){clear();return;}
        }
        ClientToScreen(h,&origin);
        if(hover.part!=strip::Part::none) {
            POINT p{};
            GetCursorPos(&p);ScreenToClient(bar,&p);
            if(row.hit(p.x,p.y).part==strip::Part::none) {
                hover={};InvalidateRect(bar,nullptr,FALSE);
            }
        }
#endif
        const bool changed=owner!=project || tabs!=next;
        const bool resize=row.width!=r.right;
        const bool recolor=theme!=style || checks!=active_tools;
        checks=active_tools;
        if(changed || scaled || resize) {
            if(GetCapture()==bar)ReleaseCapture();
            cancel_gesture();hover={};
#ifdef _WIN32
            if(tip)SendMessage(tip,TTM_POP,0,0);
#endif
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
           current.right-current.left!=row.width || current.bottom-current.top!=height ||
           !IsWindowVisible(bar)) {
            origin.y=y;
            ScreenToClient(main,&origin);
            SetWindowPos(bar,HWND_TOP,origin.x,origin.y,row.width,height,SWP_NOACTIVATE|SWP_SHOWWINDOW);
#ifndef _WIN32
            if(!IsWindowVisible(bar))ShowWindow(bar,SW_SHOWNA);
#endif
        }
        if(changed || scaled || resize || recolor)InvalidateRect(bar,nullptr,FALSE);
#ifndef _WIN32
        updateTip();
#endif
    }
#else
    void clear() {pending.reset();}
    void update(void*,void*,const Tabs&,strip::Colors=strip::defaults(),unsigned=0) {}
#endif
};
}
