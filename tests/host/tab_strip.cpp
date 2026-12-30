// SPDX-License-Identifier: GPL-3.0-or-later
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
    for(int percent : {100,125,150,200,75,100}) {
        strip.update(main,&project,tabs,percent);
        auto bar=FindWindowExW(main,nullptr,L"STATIC",L"ReaMier Compositions");
        assert(bar && IsWindowVisible(bar));
        const auto after=client(ruler),outer=frame(ruler),row=client(bar);
        const int h=row.bottom-row.top;
        assert(h>=18 && h<=96);
        assert(EqualRect(&bounds,&outer));
        assert(before.top==row.top && before.left==row.left && before.right==row.right);
        assert(after.top==row.bottom && after.left==before.left && after.right==before.right);
        // The ruler cache and REAPER hit tests share its original bottom edge.
        assert(after.bottom==before.bottom);
        POINT bottom{before.left+100,before.bottom-1};
        assert(ScreenToClient(ruler,&bottom));
        assert(bottom.x==100 && bottom.y==after.bottom-after.top-1);
        UpdateWindow(bar);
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
        press(2*h);
        strip.update(main,&other,tabs,percent);
        assert(!strip.poll());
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
#endif

int main() {
#ifdef _WIN32
    test_native_ruler();
#endif
    using namespace rm_workspace::strip;
    static_assert(may_label(true,true,true,true));
    static_assert(!may_label(true,true,false,true));
    static_assert(!may_label(true,true,true,false));
    static_assert(!may_label(false,true,true,true));
    static_assert(!may_label(true,false,true,true));

    static_assert(row_height(0)==18 && row_height(100)==24 && row_height(125)==30);
    static_assert(row_height(150)==36 && row_height(200)==48 && row_height(INT_MAX)==96);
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
                assert(row.hit(w-2*h,h/2).part==Part::previous);
                assert(row.hit(w-h,h/2).part==Part::next);
                int end=0;
                for(auto s:row.slots) {
                    assert(s.left==end && s.right<=w-2*h && s.right-s.left>=3*h);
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
