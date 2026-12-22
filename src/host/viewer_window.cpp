// SPDX-License-Identifier: GPL-3.0-or-later
#include "viewer.hpp"
#include <stdexcept>
#include <cstdlib>
#include <cstring>
#include <cctype>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#else
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#endif
namespace rv {
namespace {
constexpr int bar=30;
const char actions[]="favbwdcriolegs";
const char* labels[]={"Fit","A","Set B","B","Wipe","Diff","RGB","ROI","Pick","OCIO","Lock","EV","Gamma","Over"};
void point(Window& s,int x,int y,int mask){
    if(y<0 && (mask&1) && !(s.buttons&1) && x>=0 && x<14*60)
        s.keys+=actions[x/60];
    s.mx=x; s.my=y; s.buttons=mask;
}
#ifdef _WIN32
LRESULT CALLBACK handleMessage(HWND hwnd,UINT msg,WPARAM k,LPARAM a){
    auto* s=reinterpret_cast<Window*>(GetWindowLongPtr(hwnd,GWLP_USERDATA));
    if(!s) return DefWindowProcW(hwnd,msg,k,a);
    switch(msg){
    case WM_CLOSE:s->close=true;return 0;
    case WM_PAINT:{PAINTSTRUCT p;BeginPaint(hwnd,&p);EndPaint(hwnd,&p);s->dirty=true;return 0;}
    case WM_ERASEBKGND:return 1;
    case WM_SIZE:
        if(k!=SIZE_MINIMIZED){
            s->w=LOWORD(a);s->h=HIWORD(a)-2*bar;
            MoveWindow(HWND(s->canvas),0,bar,s->w,s->h,TRUE); s->dirty=true;
        }
        return 0;
    case WM_CHAR: if(k<128) s->keys+=char(k);return 0;
    case WM_MOUSEWHEEL:s->keys+=GET_WHEEL_DELTA_WPARAM(k)>0?'+':'-';return 0;
    case WM_LBUTTONDOWN:case WM_LBUTTONUP:case WM_MBUTTONDOWN:case WM_MBUTTONUP:
    case WM_RBUTTONDOWN:case WM_RBUTTONUP:case WM_MOUSEMOVE:
        if(msg==WM_LBUTTONDOWN || msg==WM_MBUTTONDOWN || msg==WM_RBUTTONDOWN) {SetFocus(hwnd);SetCapture(hwnd);}
        if(!(k&(MK_LBUTTON|MK_RBUTTON|MK_MBUTTON)) && GetCapture()==hwnd) ReleaseCapture();
        if(msg==WM_LBUTTONDOWN) s->leftPress=std::make_pair(GET_X_LPARAM(a),GET_Y_LPARAM(a)-bar);
        point(*s,GET_X_LPARAM(a),GET_Y_LPARAM(a)-bar,(k&MK_LBUTTON?1:0)|(k&(MK_MBUTTON|MK_RBUTTON)?2:0));
        return 0;
    }
    return DefWindowProcW(hwnd,msg,k,a);
}
#endif
}
#ifdef _WIN32
void Window::open(){
    HMODULE module=nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&handleMessage),&module);
    platform=module;
    WNDCLASSW wc{};wc.hInstance=module;wc.lpszClassName=L"ReaMierNativeViewer";
    wc.lpfnWndProc=handleMessage;wc.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));
    RegisterClassW(&wc);
    auto hwnd=CreateWindowExW(0,wc.lpszClassName,L"ReaMier Viewer",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
        CW_USEDEFAULT,CW_USEDEFAULT,1080,720,nullptr,nullptr,module,nullptr);
    if(!hwnd) throw std::runtime_error("Viewer window creation failed");
    handle=uintptr_t(hwnd);
    RECT area;GetClientRect(hwnd,&area);w=area.right;h=area.bottom-2*bar;
    canvas=uintptr_t(CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_VISIBLE|WS_DISABLED,0,bar,w,h,hwnd,nullptr,module,nullptr));
    if(!canvas) throw std::runtime_error("Viewer canvas creation failed");
    SetWindowLongPtr(hwnd,GWLP_USERDATA,LONG_PTR(this));
#ifndef REAMIER_DOCK
    ShowWindow(hwnd,SW_SHOW);
#endif
}
void Window::place(int mode){
    auto hwnd=HWND(handle);
    if(mode==1){
        SetParent(hwnd,nullptr);
        SetWindowLongPtr(hwnd,GWL_STYLE,WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN);
        SetWindowPos(hwnd,nullptr,80,80,1080,720,SWP_NOZORDER|SWP_FRAMECHANGED);
    }
    ShowWindow(hwnd,mode?SW_SHOW:SW_HIDE);
}
void Window::poll(){} // REAPER dispatches on the owning UI thread.
void Window::paint(const std::vector<unsigned>& pixels,const std::string& title,const std::string& status){
    auto hwnd=HWND(handle);
    if(placement!=2)SetWindowTextA(hwnd,title.c_str());
    auto dc=GetDC(hwnd);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(217,226,235));
    auto brush=CreateSolidBrush(RGB(34,38,45));
    RECT r{0,0,w,h+2*bar};FillRect(dc,&r,brush);DeleteObject(brush);
    for(int i=0;i<14;i++) TextOutA(dc,i*60+8,6,labels[i],int(strlen(labels[i])));
    TextOutA(dc,6,h+bar+6,status.c_str(),int(status.size()));ReleaseDC(hwnd,dc);
    if(pixels.size()==size_t(w)*h){
        BITMAPINFO b{};b.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);b.bmiHeader.biWidth=w;
        b.bmiHeader.biHeight=-h;b.bmiHeader.biPlanes=1;b.bmiHeader.biBitCount=32;
        dc=GetDC(HWND(canvas));SetDIBitsToDevice(dc,0,0,w,h,0,0,0,h,pixels.data(),&b,DIB_RGB_COLORS);
        ReleaseDC(HWND(canvas),dc);
    }
}
Window::~Window(){
#ifdef REAMIER_DOCK
    disposePanel(*this);
#endif
    if(handle) DestroyWindow(HWND(handle));
    if(platform) UnregisterClassW(L"ReaMierNativeViewer",HMODULE(platform));
}
#else
void Window::open(){
    auto d=XOpenDisplay(nullptr);
    if(!d) throw std::runtime_error("Viewer needs an X11 or XWayland display");
    platform=d;w=1080;h=608;
    handle=XCreateSimpleWindow(d,DefaultRootWindow(d),0,0,w,h+2*bar,0,0,0x22262d);
    canvas=XCreateSimpleWindow(d,handle,0,bar,w,h,0,0,0x111318);
    XSelectInput(d,handle,ExposureMask|StructureNotifyMask|KeyPressMask|ButtonPressMask|ButtonReleaseMask|PointerMotionMask);
    auto del=XInternAtom(d,"WM_DELETE_WINDOW",False);XSetWMProtocols(d,handle,&del,1);
    XMapWindow(d,canvas);
#ifndef REAMIER_DOCK
    XMapRaised(d,handle);
#endif
    XFlush(d);
}
void Window::place(int mode){
    auto d=static_cast<Display*>(platform);
    if(!mode){
        XUnmapWindow(d,handle);
        XReparentWindow(d,handle,DefaultRootWindow(d),0,0);
        XSync(d,False);
        return;
    }
    if(mode==2){
        XReparentWindow(d,handle,embed,0,0);
        XMoveResizeWindow(d,handle,0,0,std::max(1,w),std::max(1,h+2*bar));
    }else XResizeWindow(d,handle,1080,668);
    XMapRaised(d,handle);XFlush(d);
}
void Window::poll(){
    auto d=static_cast<Display*>(platform);
    while(XPending(d)){
        XEvent e;XNextEvent(d,&e);
        if(e.type==ClientMessage && Atom(e.xclient.data.l[0])==XInternAtom(d,"WM_DELETE_WINDOW",False)) close=true;
        if(e.type==Expose) dirty=true;
        if(e.type==ConfigureNotify){
            w=e.xconfigure.width;h=e.xconfigure.height-2*bar;dirty=true;
            if(h>0) XResizeWindow(d,canvas,w,h);
        }
        if(e.type==KeyPress){
            char key[16];int n=XLookupString(&e.xkey,key,sizeof(key),nullptr,nullptr);
            if(n==1)keys+=key[0];
        }
        if(e.type==MotionNotify) point(*this,e.xmotion.x,e.xmotion.y-bar,buttons);
        if(e.type==ButtonPress || e.type==ButtonRelease){
            if(e.xbutton.button>3){if(e.type==ButtonPress)keys+=e.xbutton.button==4?'+':'-';}
            else {
                if(e.type==ButtonPress && e.xbutton.button==1)
                    leftPress=std::make_pair(e.xbutton.x,e.xbutton.y-bar);
                point(*this,e.xbutton.x,e.xbutton.y-bar,e.type==ButtonRelease?0:e.xbutton.button==1?1:2);
            }
        }
    }
}
void Window::paint(const std::vector<unsigned>& pixels,const std::string& title,const std::string& status){
    auto d=static_cast<Display*>(platform);auto gc=DefaultGC(d,DefaultScreen(d));
    XStoreName(d,handle,title.c_str());XSetForeground(d,gc,0x22262d);
    XFillRectangle(d,handle,gc,0,0,w,bar);XFillRectangle(d,handle,gc,0,h+bar,w,bar);
    XSetForeground(d,gc,0xd9e2eb);
    for(int i=0;i<14;i++) XDrawString(d,handle,gc,i*60+8,19,labels[i],int(strlen(labels[i])));
    XDrawString(d,handle,gc,6,h+bar+19,status.c_str(),int(status.size()));
    if(pixels.size()==size_t(w)*h){
        auto img=XCreateImage(d,DefaultVisual(d,DefaultScreen(d)),DefaultDepth(d,DefaultScreen(d)),ZPixmap,0,
            reinterpret_cast<char*>(const_cast<unsigned*>(pixels.data())),w,h,32,0);
        if(img){
            if(img->bits_per_pixel==32) XPutImage(d,canvas,gc,img,0,0,0,0,w,h);
            img->data=nullptr;XDestroyImage(img);
        }
    }
    XFlush(d);
}
Window::~Window(){
#ifdef REAMIER_DOCK
    disposePanel(*this);
#endif
    if(platform) XCloseDisplay(static_cast<Display*>(platform));}
#endif
}
