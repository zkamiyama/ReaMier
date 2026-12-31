// SPDX-License-Identifier: GPL-3.0-or-later
#include "viewer.hpp"
#include "viewer_icons.hpp"
#include "ui_scale.hpp"
#include <stdexcept>
#include <cstdlib>
#include <cstring>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#else
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xresource.h>
#endif
namespace rv {
namespace {
static_assert(icons::data::low<=chrome::scaled(chrome::icon_logical_size,75) &&
              icons::data::high>=chrome::scaled(chrome::icon_logical_size,400),
              "The Viewer icon atlas must cover every supported UI scale");
// Popups have their own native surface. Never draw over a swapchain image
// or run a modal menu loop inside the host's UI timer.
void showPopup(Window&,chrome::Box);
void hidePopup(Window&);
void repaintPopup(Window&);
void dismiss(Window& window){
    window.tooltipAt=0;
    if(window.menuRow<0 && window.tip<0)return;
    window.tip=window.menuRow=-1;
    window.chromeDirty=true;
    hidePopup(window);
}
void showHelp(Window& window){
    if(!window.tooltipAt || reamier::perf::ns()<window.tooltipAt)return;
    window.tooltipAt=0;
    if(window.hover<0 || window.pointerMask || window.menuRow>=0)return;
    const auto& c=chrome::controls[window.hover];
    const auto button=chrome::layout(window.w,window.bar(),window.dpi,window.page).find(c.key);
    if(button.id<0)return;
    window.tip=button.id;
    showPopup(window,button);
}
void menuMove(Window& window,int offset){
    window.menuRow=(window.menuRow+offset+chrome::resolutionCount)%chrome::resolutionCount;
    repaintPopup(window);
}
void keyInput(Window& window,char key){
    const int choice=window.menuRow;
    dismiss(window);
    if(choice>=0){
        if(key==27)return;
        if(key=='\r' || key==' ')key=chrome::resolutionKey(choice);
    }
    window.keys+=key;
}
template<class Paint> chrome::Box positionPopup(Window& window,Paint& draw,chrome::Box anchor,chrome::Box screen){
    const int row=chrome::scaled(26,window.dpi);
    const bool menu=window.menuRow>=0;
    const int width=menu ? chrome::scaled(132,window.dpi)
                         : draw.width(chrome::controls[window.tip].help)+chrome::scaled(20,window.dpi);
    return chrome::popupBox(anchor,width,menu?row*chrome::resolutionCount:row,screen);
}
template<class Paint> void popupPaint(const Window& window,Paint& draw){
    const auto& style=window.theme;
    const auto area=window.popupArea;
    const int row=chrome::scaled(26,window.dpi);
    auto px=[&](int n){return chrome::scaled(n,window.dpi);};
    draw.rect(0,0,area.w,area.h,style.line_control);
    draw.rect(1,1,area.w-2,area.h-2,style.surface_panel);
    if(window.tip>=0){
        draw.text(px(10),row/2,chrome::controls[window.tip].help,style.text_primary);
    }else if(window.menuRow>=0){
        for(int i=0;i<chrome::resolutionCount;++i){
            const int y=i*row,center=y+row/2;
            const bool over=i==window.menuRow,on=i==window.resolution;
            if(over)draw.rect(1,y+1,area.w-2,row-2,style.state_selected);
            const auto ink=over?style.text_selected:style.text_primary;
            if(on)draw.rect(px(9),center-px(3),px(6),px(6),ink);
            draw.text(px(24),center,chrome::resolutions[i],ink);
            if(i>1)draw.text(area.w-px(33),center,"1/"+std::to_string(i),ink);
        }
    }
}
void cancelPointer(Window& window){
    dismiss(window);
    window.scaleChanged=true;
    window.adjustment.cancel();
    window.leftPress.reset();window.panPress.reset();
    window.leftRelease.reset();window.panRelease.reset();
    if(auto live=window.gesture.lock())live->active=false;
    window.gesture.reset();
    window.buttons=0;window.mx=window.my=-1;
    // Keep pointerMask until release so a held button cannot start a new drag.
}
bool updateScale(Window& window){
    const int percent=reamier::appearance::ui_percent(window.nativePercent,window.userPercent);
    if(window.dpi==percent)return false;
    window.dpi=percent;
    window.page=0;
    cancelPointer(window);
    return true;
}
void setGeometry(Window& window,int width,int height){
    dismiss(window);
    const int previousBar=window.bar();
    window.clientHeight=height;
    const bool resized=window.w!=width || window.h!=std::max(0,height-2*window.bar());
    if(previousBar!=window.bar() || (resized && (window.pointerMask || window.leftPress ||
        window.leftRelease || window.panPress || window.panRelease)))cancelPointer(window);
    window.w=width;window.h=std::max(0,height-2*window.bar());
    window.dirty=window.chromeDirty=true;
    window.hover=-1;
}
icons::Cache& iconMasks(){
    static icons::Cache cache;
    return cache;
}
template<class Paint> void chromePaint(Window& window,const chrome::State& state,Paint& draw){
    window.resolution=std::clamp(state.resolution,0,chrome::resolutionCount-1);
    const int w=window.w,h=window.h,bar=window.bar(),dpi=window.dpi;
    if(w<=0 || h<=0 || !bar)return;
    const auto& style=window.theme;
    auto px=[&](int n){return chrome::scaled(n,dpi);};
    draw.rect(0,0,w,bar,style.surface_panel);
    draw.rect(0,bar-1,w,1,style.line_divider);
    draw.rect(0,bar+h,w,bar,style.surface_app);
    draw.rect(0,bar+h,w,1,style.line_divider);
    auto fitText=[&](std::string s,int capacity){
        if(capacity<=0)return std::string{};
        if(draw.width(s)<=capacity)return s;
        const char* dots="...";
        if(draw.width(dots)>=capacity)return std::string{};
        do {
            size_t next=s.size()-1;
            while(next && (static_cast<unsigned char>(s[next])&0xc0)==0x80)--next;
            s.resize(next);
        } while(!s.empty() && draw.width(s)+draw.width(dots)>capacity);
        return s+dots;
    };
    const auto layout=chrome::layout(w,bar,dpi,window.page);
    int previous=-1;
    for(int i=0;i<layout.count;++i){
        const auto b=layout.buttons[i];
        const auto& c=chrome::controls[b.id];
        const bool menu=c.key=='q',grid=c.key=='t';
        const bool on=chrome::active(c.key,state) || (menu && window.menuRow>=0),over=b.id==window.hover;
        if(previous>=0 && c.group!=previous && b.id!=chrome::more)
            draw.rect(b.x-px(5),b.y+px(2),px(1),b.h-px(4),chrome::blend(style.line_control,style.surface_panel,155));
        previous=c.group;
        const auto background=on?style.state_selected:over?style.state_hover:style.surface_raised;
        draw.rect(b.x,b.y,b.w,b.h,background);
        const auto ink=on?style.text_selected:over?style.text_hover:style.text_raised;
        const int icon=grid || c.icon!=chrome::Icon::none?px(chrome::icon_logical_size):0;
        const int arrow=menu?px(13):0;
        auto label=fitText(chrome::label(c,state),b.w-px(7)-icon-(icon?px(4):0)-arrow);
        const int textSize=draw.width(label);
        const int spacing=icon && textSize?px(4):0;
        const int start=b.x+(b.w-icon-spacing-textSize-arrow)/2;
        if(menu){
            const int side=px(4),cx=label.empty()?b.x+b.w/2:b.x+b.w-px(10);
            for(int n=0;n<side;++n)
                draw.rect(cx-side+n,b.y+(b.h-side)/2+n,2*(side-n),1,ink);
        }
        if(icon && icon<=b.w && icon<=b.h){
            const int top=b.y+(b.h-icon)/2;
            if(grid){
                // Pixel-aligned checks with no dependency on a symbol font.
                draw.rect(start,top,icon,icon,chrome::blend(ink,background,65));
                for(int row=0;row<4;++row)for(int col=row%2;col<4;col+=2)
                    draw.rect(start+col*icon/4,top+row*icon/4,
                              (col+1)*icon/4-col*icon/4,(row+1)*icon/4-row*icon/4,ink);
            }else draw.mask(start,top,icon,iconMasks().get(c.icon,icon),ink,background);
        }
        // Draw the selected/hover rule after blitting the small tile so the
        // tile cannot overwrite it at any integral DPI rounding boundary.
        if(on || over)draw.rect(b.x,b.y+b.h-px(2),b.w,px(2),ink);
        if(!label.empty())draw.text(start+icon+spacing,b.y+b.h/2,label,ink);
    }
    std::string hoverHelp;
    if(window.hover>=0){
        if(window.hover==chrome::more)
            hoverHelp="Toolbar "+std::to_string(layout.page+1)+"/"+std::to_string(layout.pages)+
                "   |   "+chrome::controls[window.hover].help;
        else hoverHelp=chrome::controls[window.hover].help;
    }
    std::string message=!state.issue && !state.pin_status && !hoverHelp.empty()?hoverHelp:state.status;
    const int margin=px(10);
    // Reserve the meter before fitting status, hover help or metadata.
    // The spinner retains its existing anchor on the right edge.
    const int right=w-(state.spinner>=0?px(31):margin);
    auto meter=chrome::meterLabel(state.playback);
    if(draw.width(meter)>right-margin)meter=chrome::meterLabel(state.playback,true);
    meter=fitText(std::move(meter),right-margin);
    const int left=right-draw.width(meter);
    if(!meter.empty()){
        auto ink=state.playback.stopped ? style.text_secondary : style.text_primary;
        if(state.playback.warning){
            // A mid-gray REAPER face can force the theme's error ink to
            // nearly white. Keep the red and its contrast as a matched pair.
            const auto& alert=style.surface_app==reamier::appearance::light.surface_app
                ? reamier::appearance::light : reamier::appearance::dark;
            ink=alert.status_error;
            const int pad=px(4);
            draw.rect(left-pad,bar+h+pad,right-left+2*pad,bar-2*pad,
                      chrome::blend(ink,alert.surface_app,22));
        }
        draw.text(left,bar+h+bar/2,meter,ink);
    }
    const int limit=left-margin;
    if(state.spinner>=0) {
        // Keep the advancing dots and their label in the footer, outside the
        // native canvas. Very short dockers have no footer at all.
        const int size=px(3),cx=w-px(17),cy=bar+h+bar/2;
        if(cx>=px(8)) {
            constexpr int dx[]={0,4,6,4,0,-4,-6,-4},dy[]={-6,-4,0,4,6,4,0,-4};
            const auto offset=[&](int d) {return d<0?-px(-d):px(d);};
            for(int i=0;i<8;++i) {
                const int age=(state.spinner+8-i)%8;
                const auto ink=chrome::blend(style.accent_action,style.surface_app,255-28*age);
                draw.rect(cx+offset(dx[i])-size/2,cy+offset(dy[i])-size/2,size,size,ink);
            }
            message=fitText(std::move(message),limit-margin);
            if(!message.empty())draw.text(margin,cy,message,style.text_primary);
        }
    } else {
        const auto meta=fitText(
            state.pin_status?"":hoverHelp.empty()?state.meta:state.issue?hoverHelp:"",
            limit/2-margin);
        int location=limit-draw.width(meta);
        if(!meta.empty())draw.text(location,bar+h+bar/2,meta,style.text_secondary);
        message=fitText(std::move(message),location-margin-(meta.empty()?0:margin));
        if(!message.empty())draw.text(margin,bar+h+bar/2,message,state.issue?style.status_warning:style.text_primary);
    }
    // This stripe reflects native window focus, not the A/B selection.
    if(window.focused)draw.rect(0,0,w,px(2),style.state_focus);
}
}
void Window::wheel(std::int16_t delta) {
    if(menuRow>=0){
        if(delta)menuMove(*this,delta>0?-1:1);
        return;
    }
    dismiss(*this);
    // Carry precision-wheel fractions and apply coalesced detents as
    // one atomic update, using the same clamp order as the UI.
    const int total=wheelRemainder+delta;
    const int steps=reamier::scrub_policy::wheel_steps(total);
    wheelRemainder=total-steps*120;
    if(!steps)return;
    keys.append(std::abs(steps),steps>0?'+':'-');
    if(auto input=gesture.lock();input && input->motion->kind==drag::Kind::zoom) {
        auto& zoom=input->motion->zoom;
        double next=zoom.load();
        for(int i=0;i<std::abs(steps);++i)next=drag::wheel(next,steps>0);
        zoom=next;
        ++input->motion->wheelMessages;
    }
}
void Window::pointer(int x,int y,int mask){
    const auto layout=chrome::layout(w,bar(),dpi,page);
    const auto hit=layout.hit(x,y);
    if(menuRow>=0){
        const int row=chrome::resolutionHit(popupArea,x,y);
        const bool press=mask && !pointerMask,release=!mask && (pointerMask&1);
        pointerMask=mask;
        const bool opener=hit>=0 && chrome::controls[hit].key=='q';
        if((press && (row<0 || !(mask&1))) || (release && !opener)){
            if(row>=0 && release)keys+=chrome::resolutionKey(row);
            dismiss(*this);
            hover=-1;
        }else if(row>=0 && menuRow!=row){menuRow=row;repaintPopup(*this);}
        return; // consume outside clicks too, including ROI and pick gestures
    }
    if(mask || hover!=hit)dismiss(*this);
    if(hover!=hit){
        hover=hit;chromeDirty=true;
        if(hit>=0 && !mask)tooltipAt=reamier::perf::ns()+450'000'000;
    }
    my=y-bar();mx=x;
    // A quick re-press before the host timer supersedes the old pair.
    if(!reamier::scrub_policy::accept_release(bool(leftRelease),(mask&1) && !(pointerMask&1)))
        leftRelease.reset();
    if(!reamier::scrub_policy::accept_release(bool(panRelease),(mask&2) && !(pointerMask&2)))
        panRelease.reset();
    if((mask&1) && !(pointerMask&1)){
        if(hit==chrome::more){
            page=(layout.page+1)%layout.pages;
            chromeDirty=true;
        }else if(hit>=0){
            const auto key=chrome::controls[hit].key;
            if(key=='e' || key=='g')adjustment.press(key,x);
            else if(key=='q'){
                menuRow=resolution;chromeDirty=true;
                showPopup(*this,layout.find(key));
            }else keys+=key;
        }
        else if(my>=0 && my<h && x>=0 && x<w)
            leftPress=std::make_pair(x,my);
    }
    if(const char key=adjustment.move(x,!(mask&1),dpi))keys+=key;
    if((mask&2) && !pointerMask && inside(0,h,my) && inside(0,w,x))panPress={{x,my}};
    if((buttons&1) && !(mask&1))leftRelease={{x,my}};
    if((buttons&2) && !(mask&2))panRelease={{x,my}};
    if(auto input=gesture.lock();input && input->motion->kind!=drag::Kind::zoom) {
        const int held=input->motion->kind==drag::Kind::pan?2:1;
        if(!(mask&held))input->active=false;
        else input->motion->move(x,my);
    }
    if(!mask)buttons=0;
    else if(!pointerMask && my>=0 && my<h && x>=0 && x<w)buttons=mask;
    else buttons&=mask;
    pointerMask=mask;
}
#ifdef _WIN32
namespace {
constexpr COLORREF color(unsigned rgb){return RGB(rgb>>16,(rgb>>8)&255,rgb&255);}
std::wstring wide(std::string_view s){
    if(s.empty())return {};
    int n=MultiByteToWideChar(CP_UTF8,0,s.data(),int(s.size()),nullptr,0);
    std::wstring result(n,L'\0');
    if(n)MultiByteToWideChar(CP_UTF8,0,s.data(),int(s.size()),result.data(),n);
    return result;
}
struct Paint {
    HDC dc;
    int width(const std::string& s){
        auto value=wide(s);
        SIZE size{};GetTextExtentPoint32W(dc,value.data(),int(value.size()),&size);
        return size.cx;
    }
    void text(int x,int y,const std::string& s,unsigned rgb){
        auto value=wide(s);
        TEXTMETRICW metrics{};GetTextMetricsW(dc,&metrics);
        SetTextColor(dc,color(rgb));
        TextOutW(dc,x,y-metrics.tmHeight/2,value.data(),int(value.size()));
    }
    void rect(int x,int y,int w,int h,unsigned rgb){
        RECT r{x,y,x+w,y+h};
        SetDCBrushColor(dc,color(rgb));FillRect(dc,&r,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    }
    void mask(int x,int y,int size,const icons::Mask& alpha,unsigned ink,unsigned background){
        icons::Tile tile;
        icons::composite(tile,alpha,ink,background);
        BITMAPINFO info{};
        info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=size;info.bmiHeader.biHeight=-size;
        info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;
        SetDIBitsToDevice(dc,x,y,size,size,0,0,0,size,tile.data(),&info,DIB_RGB_COLORS);
    }
};
void setFont(Window& window){
    auto next=CreateFontW(-chrome::scaled(13,window.dpi),0,0,0,FW_MEDIUM,FALSE,FALSE,FALSE,
        DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,
        DEFAULT_PITCH|FF_DONTCARE,L"Segoe UI");
    if(next){
        if(window.font)DeleteObject(HFONT(window.font));
        window.font=next;
    }
}
void setDpi(Window& window,UINT dpi){
    window.nativePercent=std::clamp(int((dpi*100+48)/96),100,400);
    if(updateScale(window) || !window.font)setFont(window);
}
void hidePopup(Window& window){
    if(window.popup)ShowWindow(HWND(window.popup),SW_HIDE);
}
void repaintPopup(Window& window){
    if(window.popup)InvalidateRect(HWND(window.popup),nullptr,FALSE);
}
void showPopup(Window& window,chrome::Box anchor){
    const auto owner=HWND(window.handle);
    if(!IsWindowVisible(owner)){dismiss(window);return;}
    if(!window.popup){
        const auto popup=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,L"ReaMierViewerPopup",
            L"",WS_POPUP,0,0,1,1,owner,nullptr,HMODULE(window.platform),nullptr);
        if(!popup){dismiss(window);return;}
        window.popup=uintptr_t(popup);
        SetWindowLongPtr(popup,GWLP_USERDATA,LONG_PTR(&window));
    }
    POINT origin{};
    ClientToScreen(owner,&origin);
    MONITORINFO monitor{};
    monitor.cbSize=sizeof(monitor);
    if(!GetMonitorInfoW(MonitorFromWindow(owner,MONITOR_DEFAULTTONEAREST),&monitor)){
        dismiss(window);return;
    }
    const auto& r=monitor.rcWork;
    const chrome::Box screen{int(r.left-origin.x),int(r.top-origin.y),int(r.right-r.left),int(r.bottom-r.top)};
    const auto dc=GetDC(owner);
    if(!dc){dismiss(window);return;}
    const auto original=window.font?SelectObject(dc,HFONT(window.font)):nullptr;
    Paint draw{dc};
    window.popupArea=positionPopup(window,draw,anchor,screen);
    if(original)SelectObject(dc,original);
    ReleaseDC(owner,dc);
    const auto area=window.popupArea;
    SetWindowPos(HWND(window.popup),HWND_TOP,origin.x+area.x,origin.y+area.y,area.w,area.h,
                 SWP_SHOWWINDOW|SWP_NOACTIVATE);
    repaintPopup(window);
}
LRESULT popupMessage(Window& window,HWND hwnd,UINT msg,WPARAM k,LPARAM a){
    switch(msg){
    case WM_MOUSEACTIVATE:return MA_NOACTIVATE;
    case WM_CLOSE:dismiss(window);return 0;
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{
        PAINTSTRUCT paint{};
        const auto dc=BeginPaint(hwnd,&paint);
        SetBkMode(dc,TRANSPARENT);
        const auto original=window.font?SelectObject(dc,HFONT(window.font)):nullptr;
        Paint draw{dc};popupPaint(window,draw);
        if(original)SelectObject(dc,original);
        EndPaint(hwnd,&paint);
        return 0;
    }
    case WM_MOUSEMOVE:case WM_LBUTTONDOWN:case WM_LBUTTONUP:case WM_RBUTTONDOWN:
        if(window.menuRow>=0 && msg!=WM_RBUTTONDOWN){
            if(msg==WM_LBUTTONDOWN)SetCapture(HWND(window.handle));
            window.pointer(window.popupArea.x+GET_X_LPARAM(a),window.popupArea.y+GET_Y_LPARAM(a),
                           k&MK_LBUTTON?1:0);
        }else dismiss(window);
        return 0;
    }
    return DefWindowProcW(hwnd,msg,k,a);
}
LRESULT CALLBACK handleMessage(HWND hwnd,UINT msg,WPARAM k,LPARAM a){
    auto* s=reinterpret_cast<Window*>(GetWindowLongPtr(hwnd,GWLP_USERDATA));
    if(!s) return DefWindowProcW(hwnd,msg,k,a);
    if(hwnd==HWND(s->popup))return popupMessage(*s,hwnd,msg,k,a);
    switch(msg){
    case WM_CLOSE:s->close=true;return 0;
    case WM_PAINT:{PAINTSTRUCT p;BeginPaint(hwnd,&p);EndPaint(hwnd,&p);s->dirty=true;return 0;}
    case WM_ERASEBKGND:return 1;
    case WM_SETFOCUS:s->setFocus(true);return 0;
    case WM_KILLFOCUS:s->setFocus(false);dismiss(*s);return 0;
    case WM_MOVE:case WM_SHOWWINDOW:dismiss(*s);break;
    case WM_DPICHANGED:{
        setDpi(*s,LOWORD(k));
        if(s->placement!=2 && a){
            auto r=reinterpret_cast<const RECT*>(a);
            SetWindowPos(hwnd,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER|SWP_NOACTIVATE);
        }
        RECT r{};GetClientRect(hwnd,&r);s->resize(r.right,r.bottom);
        return 0;
    }
    case 0x02E3: { // WM_DPICHANGED_AFTERPARENT on per-monitor-aware REAPER.
        using DpiForWindow=UINT(WINAPI*)(HWND);
        const auto getDpi=reinterpret_cast<DpiForWindow>(GetProcAddress(GetModuleHandleW(L"user32.dll"),"GetDpiForWindow"));
        if(getDpi) {
            setDpi(*s,getDpi(hwnd));
            RECT r{};GetClientRect(hwnd,&r);s->resize(r.right,r.bottom);
        }
        return 0;
    }
    case WM_SIZE:
        if(k!=SIZE_MINIMIZED)s->resize(LOWORD(a),HIWORD(a));
        return 0;
    case WM_KEYDOWN:
        if(s->menuRow>=0 && (k==VK_UP || k==VK_DOWN)){
            menuMove(*s,k==VK_UP?-1:1);return 0;
        }
        break;
    case WM_CHAR:if(k<128)keyInput(*s,char(k));return 0;
    case WM_MOUSEWHEEL:s->wheel(GET_WHEEL_DELTA_WPARAM(k));return 0;
    case WM_MOUSELEAVE:if(!s->pointerMask)s->pointer(-1,-1,0);return 0;
    case WM_CANCELMODE:dismiss(*s);[[fallthrough]];
    case WM_CAPTURECHANGED:
        if(s->pointerMask){cancelPointer(*s);s->pointerMask=0;}
        return 0;
    case WM_LBUTTONDOWN:case WM_LBUTTONUP:case WM_MBUTTONDOWN:case WM_MBUTTONUP:
    case WM_RBUTTONDOWN:case WM_RBUTTONUP:case WM_MOUSEMOVE:
        if(msg==WM_LBUTTONDOWN || msg==WM_MBUTTONDOWN || msg==WM_RBUTTONDOWN){SetFocus(hwnd);SetCapture(hwnd);}
        if(msg==WM_MOUSEMOVE){TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,hwnd,0};TrackMouseEvent(&track);}
        s->pointer(GET_X_LPARAM(a),GET_Y_LPARAM(a),(k&MK_LBUTTON?1:0)|(k&(MK_MBUTTON|MK_RBUTTON)?2:0));
        if(!s->pointerMask && GetCapture()==hwnd)ReleaseCapture();
        return 0;
    }
    return DefWindowProcW(hwnd,msg,k,a);
}
}
void Window::resize(int width,int height){
    setGeometry(*this,width,height);
    if(canvas)MoveWindow(HWND(canvas),0,bar(),std::max(1,w),std::max(1,h),TRUE);
}
void Window::open(){
    HMODULE module=nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&handleMessage),&module);
    platform=module;
    WNDCLASSW wc{};wc.hInstance=module;
    wc.lpfnWndProc=handleMessage;wc.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));
    wc.lpszClassName=L"ReaMierViewerPopup";
    RegisterClassW(&wc);
    wc.lpszClassName=L"ReaMierNativeViewer";
    RegisterClassW(&wc);
    auto hwnd=CreateWindowExW(0,wc.lpszClassName,L"ReaMier Viewer",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
        CW_USEDEFAULT,CW_USEDEFAULT,1080,720,nullptr,nullptr,module,nullptr);
    if(!hwnd) throw std::runtime_error("Viewer window creation failed");
    handle=uintptr_t(hwnd);
    using DpiForWindow=UINT(WINAPI*)(HWND);
    const auto getDpi=reinterpret_cast<DpiForWindow>(GetProcAddress(GetModuleHandleW(L"user32.dll"),"GetDpiForWindow"));
    setDpi(*this,getDpi?getDpi(hwnd):96);
    RECT area;GetClientRect(hwnd,&area);resize(area.right,area.bottom);
    canvas=uintptr_t(CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_VISIBLE|WS_DISABLED,0,bar(),w,h,hwnd,nullptr,module,nullptr));
    if(!canvas) throw std::runtime_error("Viewer canvas creation failed");
    SetWindowLongPtr(hwnd,GWLP_USERDATA,LONG_PTR(this));
#ifndef REAMIER_DOCK
    ShowWindow(hwnd,SW_SHOW);
#endif
}
void Window::place(int mode){
    dismiss(*this);
    auto hwnd=HWND(handle);
    if(mode==1){
        SetParent(hwnd,nullptr);
        SetWindowLongPtr(hwnd,GWL_STYLE,WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN);
        SetWindowPos(hwnd,nullptr,80,80,1080,720,SWP_NOZORDER|SWP_FRAMECHANGED);
    }
    ShowWindow(hwnd,mode?SW_SHOW:SW_HIDE);
}
void Window::poll(){
    // REAPER dispatches native DPI notifications. The profile preference
    // also changes while docked, without any WM_SIZE or WM_DPICHANGED.
    if(updateScale(*this)){
        setFont(*this);
        resize(w,clientHeight);
    }
    showHelp(*this);
}
bool Window::paint(const std::vector<unsigned>& pixels,const std::string& title,const chrome::State& state){
    bool submitted=false;
    auto hwnd=HWND(handle);
    if(placement!=2 && caption!=title){caption=title;SetWindowTextW(hwnd,wide(title).c_str());}
    auto dc=GetDC(hwnd);
    if(dc){
        SetBkMode(dc,TRANSPARENT);
        auto originalFont=font?SelectObject(dc,HFONT(font)):nullptr;
        Paint painter{dc};chromePaint(*this,state,painter);
        if(originalFont)SelectObject(dc,originalFont);
        ReleaseDC(hwnd,dc);
    }
    if(h>0 && pixels.size()==size_t(w)*h){
        BITMAPINFO b{};b.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);b.bmiHeader.biWidth=w;
        b.bmiHeader.biHeight=-h;b.bmiHeader.biPlanes=1;b.bmiHeader.biBitCount=32;
        if((dc=GetDC(HWND(canvas)))) {
            submitted=SetDIBitsToDevice(dc,0,0,w,h,0,0,0,h,pixels.data(),&b,DIB_RGB_COLORS)==h;
            ReleaseDC(HWND(canvas),dc);
        }
    }
    chromeDirty=false;
    return submitted;
}
Window::~Window(){
#ifdef REAMIER_DOCK
    disposePanel(*this);
#endif
    if(popup) DestroyWindow(HWND(popup));
    if(handle) DestroyWindow(HWND(handle));
    if(font) DeleteObject(HFONT(font));
    if(platform){
        UnregisterClassW(L"ReaMierViewerPopup",HMODULE(platform));
        UnregisterClassW(L"ReaMierNativeViewer",HMODULE(platform));
    }
}
#else
namespace {
void setFont(Window& window){
    auto d=static_cast<Display*>(window.platform);
    const int size=chrome::scaled(13,window.dpi);
    const std::string name="-*-helvetica-medium-r-normal--"+std::to_string(size)+"-*-*-*-*-*-iso8859-1";
    auto next=XLoadQueryFont(d,name.c_str());
    if(!next && size>=22)next=XLoadQueryFont(d,"12x24");
    if(!next && size>=18)next=XLoadQueryFont(d,"10x20");
    if(!next && size>=15)next=XLoadQueryFont(d,"9x15");
    if(!next)next=XLoadQueryFont(d,"fixed");
    if(next){
        if(window.font)XFreeFont(d,static_cast<XFontStruct*>(window.font));
        window.font=next;
    }
    if(window.fontSet)XFreeFontSet(d,static_cast<XFontSet>(window.fontSet));
    // Use the host locale as-is. Never change the process-wide locale of REAPER.
    const auto pattern="-*-*-medium-r-normal--"+std::to_string(size)+"-*-*-*-*-*-*-*,fixed";
    char **missing=nullptr,*fallback=nullptr;
    int count=0;
    window.fontSet=XCreateFontSet(d,pattern.c_str(),&missing,&count,&fallback);
    if(missing)XFreeStringList(missing);
}
struct Paint {
    Display* d;::Window window; GC gc; XFontStruct* font; XFontSet fonts;
    bool utf8(const std::string& s) const {
        return fonts && std::any_of(s.begin(),s.end(),[](unsigned char c){return c>=128;});
    }
    int width(const std::string& s){
        if(utf8(s))return Xutf8TextEscapement(fonts,s.c_str(),int(s.size()));
        return s.empty()?0:font?XTextWidth(font,s.c_str(),int(s.size())):int(s.size())*6;
    }
    void text(int x,int y,const std::string& s,unsigned rgb){
        XSetForeground(d,gc,rgb);
        const int baseline=y+(font?(font->ascent-font->descent)/2:4);
        if(utf8(s))Xutf8DrawString(d,window,fonts,gc,x,baseline,s.c_str(),int(s.size()));
        else XDrawString(d,window,gc,x,baseline,s.c_str(),int(s.size()));
    }
    void rect(int x,int y,int w,int h,unsigned rgb){
        XSetForeground(d,gc,rgb);XFillRectangle(d,window,gc,x,y,w,h);
    }
    void mask(int x,int y,int size,const icons::Mask& alpha,unsigned ink,unsigned background){
        icons::Tile tile;
        icons::Tile storage{}; // XImage rows may contain native pitch padding.
        icons::composite(tile,alpha,ink,background);
        const int screen=DefaultScreen(d);
        auto img=XCreateImage(d,DefaultVisual(d,screen),DefaultDepth(d,screen),ZPixmap,0,
            reinterpret_cast<char*>(storage.data()),size,size,32,0);
        if(!img)return;
        // XCreateImage defines storage order; XPutPixel handles native channel
        // byte order. Chosen colors follow the same RGB pixel convention as
        // the other native Viewer chrome. Never sample the underlying canvas.
        if(img->bits_per_pixel<=32)
            for(int row=0;row<size;++row)
                for(int col=0;col<size;++col)
                    XPutPixel(img,col,row,tile[std::size_t(row)*size+col]);
        if(img->bits_per_pixel<=32)XPutImage(d,window,gc,img,0,0,x,y,size,size);
        img->data=nullptr;XDestroyImage(img);
    }
};
void hidePopup(Window& window){
    if(!window.popup)return;
    auto d=static_cast<Display*>(window.platform);
    XUnmapWindow(d,window.popup);
    XFlush(d);
}
void repaintPopup(Window& window){
    if(!window.popup || (window.tip<0 && window.menuRow<0))return;
    auto d=static_cast<Display*>(window.platform);
    auto gc=XCreateGC(d,window.popup,0,nullptr);
    auto face=static_cast<XFontStruct*>(window.font);
    if(face)XSetFont(d,gc,face->fid);
    Paint draw{d,window.popup,gc,face,static_cast<XFontSet>(window.fontSet)};
    popupPaint(window,draw);
    XFreeGC(d,gc);
    XFlush(d);
}
void showPopup(Window& window,chrome::Box anchor){
    auto d=static_cast<Display*>(window.platform);
    if(!d || !window.handle){dismiss(window);return;}
    const auto root=DefaultRootWindow(d);
    int x=0,y=0;
    ::Window child{};
    if(!XTranslateCoordinates(d,window.handle,root,0,0,&x,&y,&child)){dismiss(window);return;}
    const int screen=DefaultScreen(d);
    Paint draw{d,window.handle,nullptr,static_cast<XFontStruct*>(window.font),static_cast<XFontSet>(window.fontSet)};
    window.popupArea=positionPopup(window,draw,anchor,{-x,-y,DisplayWidth(d,screen),DisplayHeight(d,screen)});
    const auto area=window.popupArea;
    if(!window.popup){
        XSetWindowAttributes attrs{};
        attrs.override_redirect=True;
        attrs.event_mask=ExposureMask|PointerMotionMask|ButtonPressMask|ButtonReleaseMask;
        window.popup=XCreateWindow(d,root,x+area.x,y+area.y,area.w,area.h,0,CopyFromParent,InputOutput,
                                   CopyFromParent,CWOverrideRedirect|CWEventMask,&attrs);
    }else XMoveResizeWindow(d,window.popup,x+area.x,y+area.y,area.w,area.h);
    XMapRaised(d,window.popup);
    XFlush(d);
}
}
void Window::resize(int width,int height){
    setGeometry(*this,width,height);
    if(canvas)XMoveResizeWindow(static_cast<Display*>(platform),canvas,0,bar(),std::max(1,w),std::max(1,h));
}
void Window::open(){
    auto d=XOpenDisplay(nullptr);
    if(!d) throw std::runtime_error("Viewer needs an X11 or XWayland display");
    platform=d;w=1080;h=608;
    if(const char* resources=XResourceManagerString(d)){
        XrmInitialize();
        auto db=XrmGetStringDatabase(resources);
        XrmValue value{};char* type=nullptr;
        if(db && XrmGetResource(db,"Xft.dpi","Xft.Dpi",&type,&value) && value.addr){
            const double configured=std::strtod(value.addr,nullptr);
            if(configured>=96)nativePercent=int(std::min(400.,configured*100/96)+.5);
        }
        if(db)XrmDestroyDatabase(db);
    }
    updateScale(*this);
    setFont(*this);
    clientHeight=h+2*bar();
    handle=XCreateSimpleWindow(d,DefaultRootWindow(d),0,0,w,clientHeight,0,0,theme.surface_panel);
    canvas=XCreateSimpleWindow(d,handle,0,bar(),w,h,0,0,0x111318);
    XSelectInput(d,handle,ExposureMask|StructureNotifyMask|FocusChangeMask|KeyPressMask|ButtonPressMask|ButtonReleaseMask|PointerMotionMask|LeaveWindowMask);
    auto del=XInternAtom(d,"WM_DELETE_WINDOW",False);XSetWMProtocols(d,handle,&del,1);
    XMapWindow(d,canvas);
#ifndef REAMIER_DOCK
    XMapRaised(d,handle);
#endif
    XFlush(d);
}
void Window::place(int mode){
    dismiss(*this);
    auto d=static_cast<Display*>(platform);
    if(!mode){
        XUnmapWindow(d,handle);
        XReparentWindow(d,handle,DefaultRootWindow(d),0,0);
        XSync(d,False);
        return;
    }
    if(mode==2){
        XReparentWindow(d,handle,embed,0,0);
        XMoveResizeWindow(d,handle,0,0,std::max(1,w),std::max(1,h+2*bar()));
    }else XResizeWindow(d,handle,1080,668);
    XMapRaised(d,handle);XFlush(d);
}
void Window::poll(){
    auto d=static_cast<Display*>(platform);
    while(XPending(d)){
        XEvent e;XNextEvent(d,&e);
        if(e.xany.window==popup){
            if(e.type==Expose && !e.xexpose.count)repaintPopup(*this);
            if(e.type==MotionNotify || e.type==ButtonPress || e.type==ButtonRelease){
                if(menuRow<0)continue;
                const int dx=e.type==MotionNotify?e.xmotion.x:e.xbutton.x;
                const int dy=e.type==MotionNotify?e.xmotion.y:e.xbutton.y;
                if(e.type!=MotionNotify && (e.xbutton.button==4 || e.xbutton.button==5)){
                    if(e.type==ButtonPress)wheel(e.xbutton.button==4?120:-120);
                }else if(e.type!=MotionNotify && e.xbutton.button!=1)dismiss(*this);
                else pointer(popupArea.x+dx,popupArea.y+dy,
                             e.type==MotionNotify?pointerMask:e.type==ButtonPress?1:0);
            }
            continue;
        }
        if(e.type==UnmapNotify || e.type==FocusOut)dismiss(*this);
        if(e.type==ClientMessage && Atom(e.xclient.data.l[0])==XInternAtom(d,"WM_DELETE_WINDOW",False)) close=true;
        if(e.type==Expose) dirty=true;
        if(e.type==FocusIn || e.type==FocusOut)setFocus(e.type==FocusIn);
        if(e.type==ConfigureNotify)resize(e.xconfigure.width,e.xconfigure.height);
        if(e.type==KeyPress){
            char key[16];KeySym symbol{};
            int n=XLookupString(&e.xkey,key,sizeof(key),&symbol,nullptr);
            if(menuRow>=0 && (symbol==XK_Up || symbol==XK_Down))menuMove(*this,symbol==XK_Up?-1:1);
            else if(n==1)keyInput(*this,key[0]);
        }
        if(e.type==LeaveNotify && !pointerMask)pointer(-1,-1,0);
        if(e.type==MotionNotify)pointer(e.xmotion.x,e.xmotion.y,pointerMask);
        if(e.type==ButtonPress || e.type==ButtonRelease){
            if(e.xbutton.button==4 || e.xbutton.button==5){if(e.type==ButtonPress)wheel(e.xbutton.button==4?120:-120);}
            if(e.xbutton.button>=1 && e.xbutton.button<=3){
                const int bit=e.xbutton.button==1?1:2;
                pointer(e.xbutton.x,e.xbutton.y,e.type==ButtonRelease?pointerMask&~bit:pointerMask|bit);
            }
        }
    }
    // Already queued events refer to the previous canvas and toolbar bounds.
    if(updateScale(*this)){
        setFont(*this);
        resize(w,clientHeight);
    }
    showHelp(*this);
}
bool Window::paint(const std::vector<unsigned>& pixels,const std::string& title,const chrome::State& state){
    bool submitted=false;
    auto d=static_cast<Display*>(platform);
    auto gc=XCreateGC(d,handle,0,nullptr);
    if(caption!=title){
        caption=title;
        XStoreName(d,handle,title.c_str());
        XChangeProperty(d,handle,XInternAtom(d,"_NET_WM_NAME",False),XInternAtom(d,"UTF8_STRING",False),
            8,PropModeReplace,reinterpret_cast<const unsigned char*>(title.data()),int(title.size()));
    }
    auto face=static_cast<XFontStruct*>(font);
    if(face)XSetFont(d,gc,face->fid);
    Paint draw{d,handle,gc,face,static_cast<XFontSet>(fontSet)};chromePaint(*this,state,draw);
    if(h>0 && pixels.size()==size_t(w)*h){
        auto img=XCreateImage(d,DefaultVisual(d,DefaultScreen(d)),DefaultDepth(d,DefaultScreen(d)),ZPixmap,0,
            reinterpret_cast<char*>(const_cast<unsigned*>(pixels.data())),w,h,32,0);
        if(img){
            if(img->bits_per_pixel==32) {
                // Xlib queues the request asynchronously. Never synchronize
                // the display server just to gather a playback statistic.
                XPutImage(d,canvas,gc,img,0,0,0,0,w,h);
                submitted=true;
            }
            img->data=nullptr;XDestroyImage(img);
        }
    }
    XFreeGC(d,gc);XFlush(d);chromeDirty=false;
    return submitted;
}
Window::~Window(){
#ifdef REAMIER_DOCK
    disposePanel(*this);
#endif
    if(platform){
        auto d=static_cast<Display*>(platform);
        if(fontSet)XFreeFontSet(d,static_cast<XFontSet>(fontSet));
        if(font)XFreeFont(d,static_cast<XFontStruct*>(font));
        XCloseDisplay(d);
    }
}
#endif
}
