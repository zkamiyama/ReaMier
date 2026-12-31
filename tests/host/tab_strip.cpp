// SPDX-License-Identifier: GPL-3.0-or-later
#if defined(__linux__) && defined(SWELL_LOAD_SWELL_DYLIB)
#include "swell.h"
#endif
#include "workspace.hpp"
#include "tab_strip.hpp"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <climits>
#include <iostream>
#include <vector>

#ifdef _WIN32
// Exercise actual nonclient sizing, child hit testing and teardown in a
// standalone offscreen window. Never create or send input to a user project.
static void test_native_ruler() {
    using namespace rm_workspace::strip;
    // The standalone probe can run without a comctl32 v6 manifest. STATIC
    // is already registered by USER32; only the tooltip class needs loading.
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_BAR_CLASSES};
    assert(InitCommonControlsEx(&controls));
    WNDCLASSW wc{};
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpszClassName=L"REAPERTimeDisplay";
    wc.lpfnWndProc=DefWindowProcW;
    assert(RegisterClassW(&wc));
    auto main=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,L"STATIC",L"test",
                WS_POPUP|WS_CLIPCHILDREN,-12000,-12000,2600,640,nullptr,nullptr,wc.hInstance,nullptr);
    assert(main);
    auto projects=CreateWindowExW(0,L"STATIC",nullptr,WS_CHILD|WS_VISIBLE,
                    0,0,2500,16,main,reinterpret_cast<HMENU>(INT_PTR(999)),wc.hInstance,nullptr);
    assert(projects);
    auto ruler=CreateWindowExW(0,wc.lpszClassName,nullptr,WS_CHILD|WS_VISIBLE,
                 350,17,2200,400,main,reinterpret_cast<HMENU>(INT_PTR(1005)),wc.hInstance,nullptr);
    assert(ruler);
    ShowWindow(main,SW_SHOWNOACTIVATE);
    auto client=[](HWND h) {
        RECT r{};
        assert(GetClientRect(h,&r));
        MapWindowPoints(h,nullptr,reinterpret_cast<POINT*>(&r),2);
        return r;
    };
    auto frame=[](HWND h) {
        RECT r{};
        assert(GetWindowRect(h,&r));
        return r;
    };
    const auto before=client(ruler),bounds=frame(ruler);
    const std::vector<Tab> tabs{{"@root","Root",true,false},{"one","Intro",false,true},
                                {"two",u8"\u7159",false,false}};
    rm_workspace::TabStrip strip;
    int project=0,other=1;
    for(int native : {16,17,24,32,48,16}) {
        SetWindowPos(projects,nullptr,0,0,2500,native,SWP_NOZORDER|SWP_NOACTIVATE);
        strip.update(main,&project,tabs);
        auto bar=FindWindowExW(main,nullptr,L"STATIC",L"ReaMier Compositions");
        assert(bar && IsWindowVisible(bar));
        const auto after=client(ruler),outer=frame(ruler),row=client(bar);
        const int h=row.bottom-row.top;
        assert(h==native);
        assert(EqualRect(&bounds,&outer));
        assert(before.top==row.top && before.left==row.left && before.right==row.right);
        assert(after.top==row.bottom && after.left==before.left && after.right==before.right);
        // The ruler cache and REAPER hit tests share its original bottom edge.
        assert(after.bottom==before.bottom);
        POINT bottom{before.left+100,before.bottom-1};
        assert(ScreenToClient(ruler,&bottom));
        assert(bottom.x==100 && bottom.y==after.bottom-after.top-1);
        UpdateWindow(bar);
        if(h==16) {
            // Inspect the actual glyph. Shrinking the old icon left only a
            // single lit pixel above its body, losing the hole in the shackle.
            auto dc=GetDC(bar);
            auto mem=CreateCompatibleDC(dc);
            auto bitmap=CreateCompatibleBitmap(dc,8*h,h);
            assert(dc && mem && bitmap);
            auto old=SelectObject(mem,bitmap);
            SendMessageW(bar,WM_PRINTCLIENT,reinterpret_cast<WPARAM>(mem),PRF_CLIENT);
            const int x=3*h+h/2;
            auto ink=[&](int dx,int y){return GetPixel(mem,x+dx,y)==RGB(0xb2,0xba,0xc6);};
            assert(ink(-2,5) && !ink(0,5) && ink(2,5));
            assert(ink(-4,9) && ink(0,9) && ink(4,9));
            SelectObject(mem,old);
            DeleteObject(bitmap);
            DeleteDC(mem);
            ReleaseDC(bar,dc);
        }
        auto press=[&](int x,bool middle=false) {
            auto where=MAKELPARAM(x,h/2);
            SendMessageW(bar,middle?WM_MBUTTONDOWN:WM_LBUTTONDOWN,0,where);
            SendMessageW(bar,middle?WM_MBUTTONUP:WM_LBUTTONUP,0,where);
        };
        press(2*h,true);
        assert(!strip.poll());
        press(3*h+h/2);
        auto e=strip.poll();
        assert(e && e->project==&project && e->id=="one" && e->action==Action::pin);
        press(5*h);
        e=strip.poll();
        assert(e && e->id=="one" && e->action==Action::select);
        press(5*h,true);
        e=strip.poll();
        assert(e && e->id=="one" && e->action==Action::close);
        const int right=row.right-row.left;
        const auto expected=layout(right,h,{1});
        for(int i=0;i<tool_count;++i) {
            const int x=right-(tool_count-i)*tool_pitch(h)+tool_pitch(h)/2;
            press(x,true);
            assert(!strip.poll());
            press(x);
            e=strip.poll();
            assert(e && e->project==&project && e->id.empty() && e->tool==expected.tool_at(i));
            assert(e->action==(e->tool==Tool::more?Action::menu:Action::tool));
        }
        SendMessageW(bar,WM_RBUTTONUP,0,MAKELPARAM(5*h,h/2));
        e=strip.poll();
        assert(e && e->action==Action::menu && e->id=="one" && e->project==&project);
        SendMessageW(bar,WM_RBUTTONUP,0,MAKELPARAM(right-2,h/2));
        e=strip.poll();
        assert(e && e->action==Action::menu && e->id.empty());
        press(2*h);
        strip.update(main,&other,tabs);
        assert(!strip.poll());
    }
    {
        std::vector<Tab> items{{"@root","Root"},{"a","A",false,true},{"b","B",true},{"c","C"}};
        strip.update(main,&project,items);
        auto bar=FindWindowExW(main,nullptr,L"STATIC",L"ReaMier Compositions");
        assert(bar);
        const auto bar_bounds=client(bar);
        const int h=bar_bounds.bottom-bar_bounds.top;
        const auto slots=layout(bar_bounds.right-bar_bounds.left,h,{1,1,1,1}).slots;
        assert(slots.size()==4);
        auto center=[&](int i){return (slots[i].left+slots[i].right)/2;};
        auto send=[&](UINT msg,int x){SendMessageW(bar,msg,0,MAKELPARAM(x,h/2));};
        auto drag=[&](int from,int to) {
            send(WM_LBUTTONDOWN,from);
            send(WM_MOUSEMOVE,to);
            assert(!strip.poll()); // No host changes until button up.
            send(WM_LBUTTONUP,to);
            return strip.poll();
        };
        const int a=center(1),b=center(2),c=center(3);
        auto e=drag(a,c);
        assert(e && e->action==Action::move && e->project==&project && e->id=="a" && e->target=="c");
        e=drag(c,a);
        assert(e && e->action==Action::move && e->id=="c" && e->target=="a");
        e=drag(a,a+1);
        assert(e && e->action==Action::select && e->id=="a");
        assert(!drag(a,bar_bounds.right-bar_bounds.left-3) && !drag(bar_bounds.right-bar_bounds.left-3,a));
        assert(!drag(2*h,a) && !drag(a,2*h) && !drag(a,-1));
        assert(!drag(slots[1].left+h/2,b) && !drag(slots[1].right-h/2,b));
        send(WM_LBUTTONDOWN,a);
        send(WM_MOUSEMOVE,b);
        send(WM_LBUTTONUP,a);
        assert(!strip.poll()); // Returning to the start cancels the move and the click.
        send(WM_LBUTTONDOWN,a);
        send(WM_MOUSEMOVE,c);
        SendMessageW(bar,WM_CANCELMODE,0,0);
        send(WM_LBUTTONUP,c);
        assert(!strip.poll() && GetCapture()!=bar);
        send(WM_LBUTTONDOWN,a);
        send(WM_MOUSEMOVE,c);
        SetCapture(ruler);
        send(WM_LBUTTONUP,c);
        assert(!strip.poll() && GetCapture()==ruler);
        ReleaseCapture();
        send(WM_LBUTTONDOWN,a);
        send(WM_MOUSEMOVE,c);
        strip.update(main,&other,items);
        send(WM_LBUTTONUP,c);
        assert(!strip.poll());
        // Scroll during a move. The source is now offscreen and the second
        // visible composition has changed, but each ID must remain unambiguous.
        for(int i=0;i<100;++i)items.push_back({std::to_string(i),"X"});
        strip.update(main,&project,items);
        send(WM_LBUTTONDOWN,a);
        send(WM_MOUSEMOVE,b);
        SendMessageW(bar,WM_MOUSEWHEEL,MAKEWPARAM(0,-WHEEL_DELTA),0);
        send(WM_LBUTTONUP,b);
        e=strip.poll();
        assert(e && e->action==Action::move && e->id=="a" && e->target=="c");
        send(WM_LBUTTONDOWN,b);
        send(WM_MOUSEMOVE,bar_bounds.right-bar_bounds.left-tool_count*tool_pitch(h)-3*h/2); // Previous arrow.
        send(WM_MOUSEMOVE,a);
        send(WM_LBUTTONUP,a);
        e=strip.poll();
        assert(e && e->action==Action::move && e->id=="c" && e->target=="a");
    }
    SetWindowPos(ruler,nullptr,350,17,2200,16,SWP_NOZORDER|SWP_NOACTIVATE);
    strip.update(main,&other,tabs);
    auto tiny=client(ruler);
    assert(tiny.bottom-tiny.top==16);
    assert(!IsWindowVisible(FindWindowExW(main,nullptr,L"STATIC",L"ReaMier Compositions")));
    SetWindowPos(ruler,nullptr,350,17,2200,400,SWP_NOZORDER|SWP_NOACTIVATE);
    strip.update(main,&other,tabs);
    strip.clear();
    auto final_client=client(ruler);
    assert(EqualRect(&before,&final_client));
    assert(!FindWindowExW(main,nullptr,L"STATIC",L"ReaMier Compositions"));
    strip.update(main,&project,tabs);
    DestroyWindow(main);
    strip.clear();
    assert(UnregisterClassW(wc.lpszClassName,wc.hInstance));
    std::cout<<"Win32 ruler bounds, click routing, DPI changes and frame restoration passed\n";
}
#elif defined(__linux__) && defined(SWELL_LOAD_SWELL_DYLIB)
// Optional native test against WDL built with "make NOGDK=1". Link WDL's
// swell-modstub-generic.cpp with SWELL_PROVIDED_BY_APP and SWELL_LOAD_SWELL_DYLIB.
extern "C" INT_PTR SWELLAppMain(int,INT_PTR,INT_PTR) {return 0;}
static void test_native_ruler() {
    using namespace rm_workspace::strip;
    auto main=SWELL_CreateDialog(nullptr,nullptr,nullptr,DefWindowProc,0);
    auto ruler=SWELL_CreateDialog(nullptr,nullptr,main,DefWindowProc,0);
    auto projects=SWELL_CreateDialog(nullptr,nullptr,main,DefWindowProc,0);
    assert(projects);
    SetWindowLong(projects,GWL_ID,999);
    ShowWindow(projects,SW_SHOWNA);
    assert(main && ruler);
    SWELL_SetClassName(ruler,"REAPERTimeDisplay");
    SetWindowLong(ruler,GWL_ID,1005);
    SetWindowPos(main,nullptr,5,9,1400,800,SWP_NOZORDER);
    SetWindowPos(ruler,nullptr,350,17,853,180,SWP_NOZORDER);
    ShowWindow(main,SW_SHOWNA);
    ShowWindow(ruler,SW_SHOWNA);
    auto frame=[](HWND h) {
        RECT r{};
        assert(GetWindowRect(h,&r));
        return r;
    };
    auto find_bar=[&]()->HWND {
        for(auto h=GetWindow(main,GW_CHILD);h;h=GetWindow(h,GW_HWNDNEXT))
            if(h!=ruler && h!=projects && IsWindowVisible(h))return h;
        return nullptr;
    };
    const auto before=frame(ruler);
    const auto proc=GetWindowLong(ruler,GWL_WNDPROC);
    const std::vector<Tab> tabs{{"@root","Root",true,false},{"one",u8"Intro \u7159",false,true}};
    rm_workspace::TabStrip strip;
    int project=0;
    SetCapture(ruler);
    strip.update(main,&project,tabs);
    assert(!find_bar() && frame(ruler).top==before.top);
    ReleaseCapture();
    for(int native : {16,16,17,24,32,48,16}) {
        SetWindowPos(projects,nullptr,0,0,1200,native,SWP_NOZORDER);
        strip.update(main,&project,tabs);
        auto bar=find_bar();
        assert(bar && GetParent(bar)==main);
        const auto row=frame(bar),after=frame(ruler);
        const int h=row.bottom-row.top;
        assert(h==native);
        assert(row.left==before.left && row.right==before.right && row.top==before.top);
        assert(after.top==row.bottom && after.bottom==before.bottom);
        assert(GetWindowLong(ruler,GWL_WNDPROC)==proc);
        auto where=MAKELPARAM(3*h+h/2,h/2);
        SendMessage(bar,WM_LBUTTONDOWN,0,where);
        SendMessage(bar,WM_LBUTTONUP,0,where);
        auto e=strip.poll();
        assert(e && e->id=="one" && e->action==Action::pin && e->project==&project);
        where=MAKELPARAM(row.right-row.left-3,h/2);
        SendMessage(bar,WM_LBUTTONDOWN,0,where);
        SendMessage(bar,WM_LBUTTONUP,0,where);
        e=strip.poll();
        assert(e && e->action==Action::menu && e->id.empty());
        SendMessage(bar,WM_RBUTTONUP,0,MAKELPARAM(2*h,h/2));
        e=strip.poll();
        assert(e && e->action==Action::menu && e->id=="@root");
    }
    // A width-only resize must never apply a second inset.
    const auto split=frame(ruler);
    SetWindowPos(ruler,nullptr,0,0,790,split.bottom-split.top,SWP_NOZORDER|SWP_NOMOVE);
    strip.update(main,&project,tabs);
    assert(frame(ruler).top==split.top && frame(find_bar()).right==before.left+790);
    // A native gesture must retain capture and its original coordinates.
    SetCapture(ruler);
    strip.update(main,&project,tabs);
    assert(GetCapture()==ruler && frame(ruler).top==split.top);
    ReleaseCapture();
    // A replacement ruler must not leave its predecessor shrunk.
    SetWindowLong(ruler,GWL_ID,0);
    auto replacement=SWELL_CreateDialog(nullptr,nullptr,main,DefWindowProc,0);
    SWELL_SetClassName(replacement,"REAPERTimeDisplay");
    SetWindowLong(replacement,GWL_ID,1005);
    SetWindowPos(replacement,nullptr,350,17,853,180,SWP_NOZORDER);
    ShowWindow(replacement,SW_SHOWNA);
    strip.update(main,&project,tabs);
    assert(frame(ruler).top==before.top && frame(replacement).top==split.top);
    DestroyWindow(replacement);
    SetWindowLong(ruler,GWL_ID,1005);
    strip.update(main,&project,tabs);
    assert(frame(ruler).top==split.top);
    // An intervening REAPER layout wins, even if the extension unloads before a tick.
    SetWindowPos(ruler,nullptr,380,22,790,42,SWP_NOZORDER);
    const auto tiny=frame(ruler);
    strip.clear();
    assert(frame(ruler).top==tiny.top && frame(ruler).bottom==tiny.bottom && !find_bar());
    strip.update(main,&project,tabs);
    assert(!find_bar() && frame(ruler).top==tiny.top);
    SetWindowPos(ruler,nullptr,350,17,853,180,SWP_NOZORDER);
    strip.update(main,&project,tabs);
    assert(find_bar());
    strip.clear();
    assert(!find_bar() && frame(ruler).top==before.top && frame(ruler).bottom==before.bottom);
    SWELL_SetClassName(ruler,"Unrelated");
    strip.update(main,&project,tabs);
    assert(!find_bar() && frame(ruler).top==before.top);
    SWELL_SetClassName(ruler,"REAPERTimeDisplay");
    strip.update(main,&project,tabs);
    DestroyWindow(main);
    strip.clear();
    std::cout<<"SWELL ruler split, DPI changes, click routing and restoration passed\n";
}
#endif

static_assert(rm_workspace::video_tint(true,false,0x40c0,0x14848c8).owned);
static_assert(!rm_workspace::video_tint(true,false,0x1000000,0x14848c8).owned);
int main() {
    for(int m=0;m<64;++m)
        assert(rm_workspace::composition_click(m&1,m&2,m&4,m&8,m&16,m&32)==(m==63));
#if defined(_WIN32) || (defined(__linux__) && defined(SWELL_LOAD_SWELL_DYLIB))
    test_native_ruler();
#endif
    using namespace rm_workspace::strip;
    // Even with no compositions open, the right edge opens the menu.
    auto single=layout(900,16,{28});
    assert(single.hit(899,8).part==Part::tool && single.hit(899,8).tool==Tool::more);
    // Composition editing lives in Video. No third workspace button or
    // unused click target may separate Video and Layout in a full row.
    constexpr Tool full[]={Tool::audio,Tool::video,Tool::layout,Tool::viewer,Tool::ram,Tool::dock,
                           Tool::lock,Tool::create,Tool::tabs,Tool::parent,Tool::settings,Tool::more};
    assert(single.buttons==12 && single.height==16 && single.tools_left()==660);
    assert(single.buttons==int(std::size(full)) && single.buttons==tool_count);
    for(int i=0;i<single.buttons;++i){
        assert(single.tool_at(i)==full[i]);
        assert(single.divider(i)==(i==0 || i==3 || i==7 || i==11));
        assert(!tool_help(full[i]).empty());
    }
    assert(tool_help(Tool::settings).find("Ctrl+K")!=std::string_view::npos);
    auto narrow=layout(400,16,{28});
    assert(narrow.buttons==10 && narrow.tool_at(0)==Tool::viewer &&
           narrow.tool_at(2)==Tool::settings && narrow.tool_at(8)==Tool::audio && narrow.tool_at(9)==Tool::more);
    for(int i=0;i<narrow.buttons;++i)
        assert(narrow.divider(i)==(i==0 || i==2 || i==6 || i==8 || i==9));
    for(int h:{14,16,17,20,24,28,32,48,64,96}) {
        for(int w=8*h;w<=40*h;w+=3) {
            const auto row=layout(w,h,{1,30,200,400,400,60,200,70});
            assert(row.height==h && row.width==w && row.tools_left()>=8*h);
            assert(row.slots.back().right<=row.tools_left()-(row.overflow?2*h:0));
            assert(row.hit(row.tools_left()-1,0).part!=Part::tool);
            bool seen[tool_count]{};
            for(int i=0;i<row.buttons;++i) {
                const int left=row.tools_left()+i*tool_pitch(h);
                auto a=row.hit(left,0),b=row.hit(left+tool_pitch(h)-1,h-1);
                assert(a==b && a.part==Part::tool && a.index==-1);
                assert(!seen[int(a.tool)] && (a.tool==Tool::more)==(i==row.buttons-1));
                seen[int(a.tool)]=true;
                if(row.buttons==tool_count)assert(a.tool==full[i]);
            }
            assert(seen[int(Tool::settings)]==(row.buttons>=4));
        }
    }
    static_assert(may_label(true,true,true,true));
    static_assert(!may_label(true,true,false,true));
    static_assert(!may_label(true,true,true,false));
    static_assert(!may_label(false,true,true,true));
    static_assert(!may_label(true,false,true,true));

    static_assert(row_height(0)==16 && row_height(100)==16 && row_height(125)==20);
    static_assert(row_height(150)==24 && row_height(200)==32 && row_height(INT_MAX)==64);
    static_assert(row_height(200,17)==17 && row_height(100,32)==32 && row_height(200,-1)==32);
    static_assert(tab_color(0,0xffffff)==0 && tab_color(-1,0x123456)==0x123456);
    const auto skin=colors([](std::string_view key) {
        if(key=="docker_selface")return 0;
        if(key=="docker_unselface")return 0x234567;
        if(key=="docker_text_sel")return 0xffffff;
        if(key=="docker_text")return 0x987654;
        return -1;
    },reamier::appearance::Theme::light);
    assert(skin.selected==0 && skin.face==0x234567 && skin.selected_text==0xffffff &&
           skin.text==0x987654 && skin.background==reamier::appearance::light.surface_panel);
    static_assert(fits(853,48,16,100) && !fits(853,47,16,100));
    std::vector<std::string> ids{"","one","two","three"};
    const auto original=ids;
    assert(!move_tab(ids,"one","gone") && !move_tab(ids,"","one") &&
           !move_tab(ids,"two","") && !move_tab(ids,"one","one") && ids==original);
    assert(move_tab(ids,"one","three"));
    assert((ids==std::vector<std::string>{"","two","three","one"}));
    assert(move_tab(ids,"one","two") && ids==original);
    static_assert(fits(853,86,24,100) && fits(853,86,48,100));
    static_assert(!fits(853,55,24,100) && !fits(853,111,48,200));
    assert(layout(1000,24,{}).slots.empty());
    const std::vector<int> titles{28,32,40,4096};
    for(int w : {-1,0,16,150,INT_MAX}) assert(layout(w,24,titles).slots.empty());
    for(int h : {-1,0,1,10,97,INT_MAX}) assert(layout(1204,h,titles).slots.empty());

    for(int percent : {75,100,125,150,175,200,250,300,400}) {
        const int h=row_height(percent);
        const auto all=layout(50*h,h,titles);
        assert(all.slots.size()==titles.size() && !all.overflow);
        assert(all.slots.front().left==0 && all.slots.front().right==3*h);
        assert(all.slots.back().right-all.slots.back().left==10*h);
        assert(all.hit(10,-1).part==Part::none && all.hit(10,h).part==Part::none);
        assert(all.hit(-1,0).part==Part::none && all.hit(50*h,0).part==Part::none);
        assert(all.hit(10,0).part==Part::pin);
        assert(all.hit(3*h-1,0).part==Part::select); // Root has no close button.
        assert(all.hit(3*h,0).part==Part::pin);
        assert(all.hit(4*h,0).part==Part::select);
        for(auto s:all.slots) {
            const auto last=all.hit(s.right-1,h/2);
            assert(last.index==s.index && last.part==(s.index?Part::close:Part::select));
            assert(all.hit(s.left+h/2,h/2).part==Part::pin);
        }
        std::vector<int> many(170,65);
        for(int w : {8*h,9*h,13*h,31*h,60*h}) {
            for(int requested : {-1,1,2,64,169,INT_MAX}) {
                const auto row=layout(w,h,many,requested);
                assert(row.overflow && row.slots.front().index==0 && row.slots.size()>=2);
                assert(row.slots[1].index==row.first);
                assert(row.hit(row.tools_left()-2*h,h/2).part==Part::previous);
                assert(row.hit(row.tools_left()-h,h/2).part==Part::next);
                int end=0;
                for(auto s:row.slots) {
                    assert(s.left==end && s.right<=row.tools_left()-2*h && s.right-s.left>=3*h);
                    assert(s.index>=0 && s.index<int(many.size()));
                    for(int x=s.left;x<s.right;++x) {
                        auto hit=row.hit(x,h/2);
                        assert(hit.index==s.index);
                        assert(hit.part==(x<s.left+h ? Part::pin :
                               s.index && x>=s.right-h ? Part::close : Part::select));
                    }
                    end=s.right;
                }
                for(int target : {1,37,169}) {
                    auto revealed=layout(w,h,many,row.first,target);
                    bool present=false;
                    for(auto s:revealed.slots)if(s.index==target)present=true;
                    assert(present);
                }
            }
        }
    }
    // Different projects and renames must still invalidate the row when
    // the ordinal positions and the active index are unchanged.
    const Tab a{"a","Intro",true,false}, b{"b","Intro",true,false};
    assert(a==a && !(a==b) && !(a==Tab{"a","Intro",true,true}));
    assert(!(a==Tab{"a","Intro 2",true,false}));
    std::cout<<"Composition row: pinned Root, overflow, reveal and DPI-aware hit testing passed\n";
}
