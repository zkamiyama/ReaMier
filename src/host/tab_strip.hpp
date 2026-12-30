// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cwchar>
#include <string>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commctrl.h>
#endif

namespace rm_workspace {
namespace strip {
constexpr bool may_label(bool horizontal,bool room,bool clean,bool named) {
    return horizontal && room && clean && named;
}
struct Band {
    int left=0,top=0,right=0,bottom=0;
    constexpr int width() const {return right-left;}
    constexpr int height() const {return bottom-top;}
};
// Leave the native tabs, Monitoring FX button and top/bottom rules alone.
// All dimensions are actual client pixels. Bound the size of the GDI read.
constexpr Band band(int w,int h) {
    if(h<12 || h>64 || w<24*h || w>32768)return {};
    const int end=(std::min)(w*87/100,w-6*h);
    const int start=(std::max)(w*60/100,end-512);
    const int inset=(std::max)(1,h/16);
    if(end-start<8*h)return {};
    return {start,inset,end,h-inset};
}
inline bool uniform(const std::uint32_t* pixels,std::size_t n) {
    if(!pixels || !n)return false;
    for(std::size_t i=1;i<n;++i)
        if((pixels[i]^pixels[0]) & 0xffffffu)return false;
    return true;
}
inline double contrast(unsigned a,unsigned b) {
    auto luminance=[](unsigned rgb) {
        auto channel=[](unsigned c) {
            const double v=(c&255)/255.;
            return v<=.04045?v/12.92:std::pow((v+.055)/1.055,2.4);
        };
        return .2126*channel(rgb>>16)+.7152*channel(rgb>>8)+.0722*channel(rgb)+.05;
    };
    const double ratio=luminance(a)/luminance(b);
    return ratio>=1 ? ratio : 1/ratio;
}
}

// The WDL tab control has no public caption setter. Paint a read-only
// annotation only on verified empty space. Never change a project filename,
// create a child window, handle input or replace the SWELL window procedure.
class TabStrip {
#ifdef _WIN32
    HWND window=nullptr;
    std::string label;
    std::wstring text;
    static bool background(HDC dc,strip::Band b,unsigned& rgb) {
        BITMAPINFO info{};
        auto& header=info.bmiHeader;
        header.biSize=sizeof(header);header.biWidth=b.width();header.biHeight=-b.height();
        header.biPlanes=1;header.biBitCount=32;header.biCompression=BI_RGB;
        void* bits=nullptr;
        auto memory=CreateCompatibleDC(dc);
        if(!memory)return false;
        auto image=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
        auto old=image ? SelectObject(memory,image) : nullptr;
        bool clean=false;
        if(old) {
            if(BitBlt(memory,0,0,b.width(),b.height(),dc,b.left,b.top,SRCCOPY) && GdiFlush()) {
                const auto pixels=static_cast<const std::uint32_t*>(bits);
                clean=strip::uniform(pixels,b.width()*b.height());
                if(clean)rgb=pixels[0]&0xffffffu;
            }
            SelectObject(memory,old);
        }
        if(image)DeleteObject(image);
        DeleteDC(memory);
        return clean;
    }
    static COLORREF ink(unsigned background) {
        COLORREF best=CLR_INVALID;
        double minimum=4.5;
        for(int role : {COLOR_WINDOWTEXT,COLOR_WINDOW,COLOR_HIGHLIGHTTEXT}) {
            const auto color=GetSysColor(role);
            const auto ratio=strip::contrast(background,
                RGB(GetBValue(color),GetGValue(color),GetRValue(color)));
            if(ratio>=minimum) {best=color;minimum=ratio;}
        }
        return best;
    }
    void paint() const {
        RECT r{};
        if(!GetClientRect(window,&r))return;
        const auto b=strip::band(r.right,r.bottom);
        if(!b.width())return;
        const auto dc=GetDC(window);
        if(!dc)return;
        unsigned rgb=0;
        const bool clean=background(dc,b,rgb);
        if(strip::may_label(r.right>r.bottom,b.width()>0,clean,!text.empty())) {
            const auto color=ink(rgb);
            auto font=color==CLR_INVALID ? nullptr : CreateFontW(-r.bottom*3/4,0,0,0,FW_NORMAL,
                FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,
                DEFAULT_QUALITY,DEFAULT_PITCH,L"Segoe UI");
            if(font) {
                const int state=SaveDC(dc);
                if(state) {
                    const int pad=r.bottom/2;
                    RECT area{b.left+pad,b.top,b.right-pad,b.bottom};
                    if(SelectObject(dc,font) && SetBkMode(dc,TRANSPARENT) && SetTextColor(dc,color)!=CLR_INVALID)
                        DrawTextW(dc,text.c_str(),int(text.size()),&area,
                            DT_RIGHT|DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS);
                    RestoreDC(dc,state);
                }
                DeleteObject(font);
            }
        }
        ReleaseDC(window,dc);
    }
    static LRESULT CALLBACK message(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data) {
        auto& self=*reinterpret_cast<TabStrip*>(data);
        if(msg==WM_NCDESTROY) {
            RemoveWindowSubclass(h,message,id);
            self.window=nullptr;
        }
        // Ensure a partial invalidation cannot leave fragments of the prior
        // label in the sample when native tabs are moved or resized.
        if(msg==WM_PAINT) {
            RECT client{},dirty{};
            if(GetClientRect(h,&client) && GetUpdateRect(h,&dirty,FALSE)) {
                const auto b=strip::band(client.right,client.bottom);
                if(!b.width() || dirty.right<=b.left || dirty.left>=b.right)
                    return DefSubclassProc(h,msg,wp,lp);
                const RECT area{b.left,b.top,b.right,b.bottom};
                InvalidateRect(h,&area,FALSE);
            }
        }
        const auto result=DefSubclassProc(h,msg,wp,lp);
        if(self.window==h) {
            if(msg==WM_PAINT)self.paint();
            else if(msg==WM_SIZE)InvalidateRect(h,nullptr,FALSE);
        }
        return result;
    }
public:
    void clear() {
        if(window && IsWindow(window)) {
            RemoveWindowSubclass(window,message,reinterpret_cast<UINT_PTR>(this));
            InvalidateRect(window,nullptr,FALSE);
        }
        window=nullptr;
        label.clear();
        text.clear();
    }
    void update(HWND main,const std::string& next) {
        auto h=main && !next.empty() ? GetDlgItem(main,999) : nullptr;
        if(!h || !IsWindowVisible(h)) {clear();return;}
        if(h==window && label==next)return;
        if(h!=window) {
            clear();
            wchar_t cls[64]{};
            if(GetParent(h)!=main || !GetClassNameW(h,cls,64) || std::wcscmp(cls,L"WDLTabCtrl") ||
               !SetWindowSubclass(h,message,reinterpret_cast<UINT_PTR>(this),reinterpret_cast<DWORD_PTR>(this)))return;
            window=h;
        }
        label=next;
        const int n=next.size()<=4096?int(next.size()):0;
        text.resize(n);
        text.resize(MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,next.data(),n,text.data(),n));
        InvalidateRect(window,nullptr,FALSE);
    }
#else
public:
    void update(void*,const std::string&) {}
    void clear() {}
#endif
};
}
