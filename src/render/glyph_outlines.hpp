// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "reamier/model.hpp"
#include "vector_path.hpp"

#include <algorithm>
#include <cmath>
#include <list>
#include <memory>
#include <string>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(REAMIER_FREETYPE_OUTLINES)
#include <fontconfig/fontconfig.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H
#endif

namespace reamier::detail {
#if defined(_WIN32) || defined(REAMIER_FREETYPE_OUTLINES)
namespace glyph {
constexpr std::size_t command_limit = 32768;

inline void close_contour(VectorPath& p) {
    if(!p.empty() && p.back().op!='Z') p.push_back({'Z',0,0,0,0,0,0});
}

#ifdef _WIN32
inline std::wstring wide(const std::string& s) {
    const int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),int(s.size()),nullptr,0);
    std::wstring w(n,L'\0');
    if(!n || MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),int(s.size()),w.data(),n)!=n)
        return {};
    return w;
}

inline bool extract(const TextMask& m,VectorPath& out) {
    const auto family=wide(m.font), text=wide(m.text);
    if(family.empty() || family.size()>=LF_FACESIZE || text.empty()) return false;
    struct DC {
        HDC dc=CreateCompatibleDC(nullptr);
        HFONT font=nullptr;
        ~DC() {
            if(dc) DeleteDC(dc);
            if(font) DeleteObject(font);
        }
    } context;
    HDC dc=context.dc;
    if(!dc) return false;
    context.font=CreateFontW(-1024,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
        OUT_TT_ONLY_PRECIS,CLIP_DEFAULT_PRECIS,NONANTIALIASED_QUALITY,DEFAULT_PITCH,family.c_str());
    if(!context.font || !SelectObject(dc,context.font)) return false;
    wchar_t actual[LF_FACESIZE]{};
    if(!GetTextFaceW(dc,LF_FACESIZE,actual) ||
       CompareStringOrdinal(actual,-1,family.c_str(),-1,TRUE)!=CSTR_EQUAL) return false;
    const int count=int(text.size());
    std::vector<WORD> glyphs(text.size());
    if(GetGlyphIndicesW(dc,text.data(),count,glyphs.data(),GGI_MARK_NONEXISTING_GLYPHS)!=DWORD(count) ||
       std::find(glyphs.begin(),glyphs.end(),WORD(0xffff))!=glyphs.end()) return false;
    // An opaque GDI background adds a rectangle around the text to the path.
    if(!SetBkMode(dc,TRANSPARENT) || !BeginPath(dc) || !TextOutW(dc,0,0,text.data(),count) ||
       !EndPath(dc)) return false;
    const int n=GetPath(dc,nullptr,nullptr,0);
    if(n<=0 || n>3*int(command_limit)) return false;
    std::vector<POINT> p(n);
    std::vector<BYTE> type(n);
    if(GetPath(dc,p.data(),type.data(),n)!=n) return false;
    for(int i=0;i<n;++i) {
        const auto kind=type[i]&~PT_CLOSEFIGURE;
        if(kind==PT_MOVETO) {
            close_contour(out);
            out.push_back({'M',double(p[i].x),double(p[i].y),0,0,0,0});
        } else if(out.empty() || out.back().op=='Z') return false;
        else if(kind==PT_LINETO) {
            out.push_back({'L',double(p[i].x),double(p[i].y),0,0,0,0});
        } else if(kind==PT_BEZIERTO && i+2<n && type[i+1]==PT_BEZIERTO &&
                  (type[i+2]&~PT_CLOSEFIGURE)==PT_BEZIERTO) {
            out.push_back({'C',double(p[i+2].x),double(p[i+2].y),double(p[i].x),double(p[i].y),
                          double(p[i+1].x),double(p[i+1].y)});
            i+=2;
        } else return false;
        if(type[i]&PT_CLOSEFIGURE) close_contour(out);
        if(out.size()>command_limit) return false;
    }
    close_contour(out);
    return out.size()<=command_limit;
}
#else
// Use font units, with the positive Y axis pointing down as in the source mask.
struct Pen {
    VectorPath& path;
    double x=0;
    double px(const FT_Vector* v) const { return x+double(v->x); }
    static int move(const FT_Vector* v,void* data) {
        auto& p=*static_cast<Pen*>(data);
        close_contour(p.path);
        p.path.push_back({'M',p.px(v),-double(v->y),0,0,0,0});
        return 0;
    }
    static int line(const FT_Vector* v,void* data) {
        auto& p=*static_cast<Pen*>(data);
        p.path.push_back({'L',p.px(v),-double(v->y),0,0,0,0});
        return 0;
    }
    static int conic(const FT_Vector* c,const FT_Vector* v,void* data) {
        auto& p=*static_cast<Pen*>(data);
        const auto& s=p.path.back();
        double x=p.px(v),y=-double(v->y),cx=p.px(c),cy=-double(c->y);
        p.path.push_back({'C',x,y,(s.x+2*cx)/3,(s.y+2*cy)/3,(x+2*cx)/3,(y+2*cy)/3});
        return 0;
    }
    static int cubic(const FT_Vector* c,const FT_Vector* d,const FT_Vector* v,void* data) {
        auto& p=*static_cast<Pen*>(data);
        p.path.push_back({'C',p.px(v),-double(v->y),p.px(c),-double(c->y),p.px(d),-double(d->y)});
        return 0;
    }
};
inline bool extract(const TextMask& m,VectorPath& out) {
    // Own the configuration locally. A plugin must never reset the host's font cache.
    using Config=std::unique_ptr<FcConfig,decltype(&FcConfigDestroy)>;
    thread_local Config config(FcInitLoadConfigAndFonts(),&FcConfigDestroy);
    if(!config) return false;
    using Pattern=std::unique_ptr<FcPattern,decltype(&FcPatternDestroy)>;
    Pattern query(FcPatternCreate(),&FcPatternDestroy);
    const auto* family=reinterpret_cast<const FcChar8*>(m.font.c_str());
    if(!query || !FcPatternAddString(query.get(),FC_FAMILY,family) ||
       !FcConfigSubstitute(config.get(),query.get(),FcMatchPattern)) return false;
    FcDefaultSubstitute(query.get());
    FcResult result{};
    Pattern match(FcFontMatch(config.get(),query.get(),&result),&FcPatternDestroy);
    FcChar8 *file=nullptr,*actual=nullptr;
    int index=0;
    if(!match || FcPatternGetString(match.get(),FC_FAMILY,0,&actual)!=FcResultMatch ||
       FcStrCmpIgnoreCase(family,actual)!=0 ||
       FcPatternGetString(match.get(),FC_FILE,0,&file)!=FcResultMatch ||
       FcPatternGetInteger(match.get(),FC_INDEX,0,&index)!=FcResultMatch) return false;
    struct Face {
        FT_Library lib=nullptr;
        FT_Face face=nullptr;
        ~Face() {
            if(face) FT_Done_Face(face);
            if(lib) FT_Done_FreeType(lib);
        }
    } font;
    if(FT_Init_FreeType(&font.lib) ||
       FT_New_Face(font.lib,reinterpret_cast<const char*>(file),index,&font.face) ||
       FT_Select_Charmap(font.face,FT_ENCODING_UNICODE)) return false;
    FT_Face face=font.face;
    FT_Outline_Funcs funcs{Pen::move,Pen::line,Pen::conic,Pen::cubic,0,0};
    Pen pen{out};
    FT_UInt prev=0;
    for(std::size_t i=0;i<m.text.size();) {
        FcChar32 code=0;
        const auto* s=reinterpret_cast<const FcChar8*>(m.text.data()+i);
        const int n=FcUtf8ToUcs4(s,&code,int(m.text.size()-i));
        constexpr unsigned minimum[]={0,0,0x80,0x800,0x10000};
        if(n<=0 || n>4 || code<minimum[n] || code>0x10ffff ||
           (code>=0xd800 && code<=0xdfff)) return false;
        i+=n;
        const auto id=FT_Get_Char_Index(face,code);
        if(!id || FT_Load_Glyph(face,id,FT_LOAD_NO_SCALE|FT_LOAD_NO_BITMAP) ||
           face->glyph->format!=FT_GLYPH_FORMAT_OUTLINE) return false;
        FT_Vector kern{};
        if(prev && FT_HAS_KERNING(face) && !FT_Get_Kerning(face,prev,id,FT_KERNING_UNSCALED,&kern))
            pen.x+=double(kern.x);
        auto& o=face->glyph->outline;
        // One move, at most n points and one close per contour. Allocate before C callbacks.
        if(o.n_points && o.n_contours) {
            const auto need=out.size()+std::size_t(o.n_points)+2*std::size_t(o.n_contours);
            if(need>command_limit) return false;
            if(need>out.capacity()) out.reserve(std::min(command_limit,std::max(need,2*out.capacity())));
            if(FT_Outline_Decompose(&o,&funcs,&pen)) return false;
            close_contour(out);
        }
        pen.x+=double(face->glyph->advance.x);
        prev=id;
    }
    return !out.empty();
}
#endif

// Align the ink, preserving REAPER's padding, bearings, and baseline in mask space.
struct Range {
    double lo=1e30,hi=-1e30;
    void add(double t) { lo=std::min(lo,t); hi=std::max(hi,t); }
    void cubic(double s,double a,double b,double e) {
        const double A=-s+3*a-3*b+e,B=2*(s-2*a+b),C=a-s;
        auto sample=[&](double t) {
            if(t>0 && t<1) {
                const double u=1-t;
                add(u*u*u*s+3*t*u*u*a+3*t*t*u*b+t*t*t*e);
            }
        };
        const double d=B*B-4*A*C;
        if(std::abs(A)<1e-9) { if(B!=0) sample(-C/B); }
        else if(d>=0) {
            sample((-B+std::sqrt(d))/(2*A));
            sample((-B-std::sqrt(d))/(2*A));
        }
    }
};

inline std::shared_ptr<const VectorPath> make(const TextMask& m) {
    Range ix,iy;
    for(int y=0;y<m.height;++y) for(int x=0;x<m.width;++x)
        if(m.alpha[y*m.width+x]) { ix.add(x); iy.add(y); }
    if(ix.lo>ix.hi) return {};
    auto path=std::make_shared<VectorPath>();
    if(!extract(m,*path)) return {};
    Range x,y;
    double sx=0,sy=0;
    for(const auto& p:*path) {
        if(p.op=='Z') continue;
        if(p.op=='C') {
            x.cubic(sx,p.cx,p.dx,p.x);
            y.cubic(sy,p.cy,p.dy,p.y);
        }
        x.add(sx=p.x); y.add(sy=p.y);
    }
    if(x.hi<=x.lo || y.hi<=y.lo) return {};
    auto X=[&](double t) { return ix.lo+(t-x.lo)*(ix.hi+1-ix.lo)/(x.hi-x.lo); };
    auto Y=[&](double t) { return iy.lo+(t-y.lo)*(iy.hi+1-iy.lo)/(y.hi-y.lo); };
    for(auto& p:*path) {
        if(p.op=='Z') continue;
        p.x=X(p.x); p.y=Y(p.y);
        if(p.op=='C') { p.cx=X(p.cx); p.cy=Y(p.cy); p.dx=X(p.dx); p.dy=Y(p.dy); }
    }
    return path;
}
} // namespace glyph
#endif

// Render workers only. A cache hit never consults the font system or locks another worker.
// Empty results are cached too, so missing fonts use the saved mask without per-frame retries.
inline std::shared_ptr<const VectorPath> glyph_outlines(const TextMask& mask) {
#if defined(_WIN32) || defined(REAMIER_FREETYPE_OUTLINES)
    if(mask.width<1 || mask.width>1024 || mask.height<1 || mask.height>128 ||
       mask.alpha.size()!=std::size_t(mask.width*mask.height) ||
       mask.text.empty() || mask.text.size()>4096 || mask.font.empty() || mask.font.size()>256 ||
       mask.font.find('\0')!=std::string::npos ||
       std::any_of(mask.text.begin(),mask.text.end(),[](unsigned char c){return c<32;})) return {};
    struct Entry {
        TextMask key;
        std::shared_ptr<const VectorPath> path;
        std::size_t bytes() const {
            return sizeof(Entry)+key.alpha.capacity()+key.text.capacity()+key.font.capacity()+
                (path ? path->capacity()*sizeof(VectorCommand) : 0);
        }
    };
    thread_local std::list<Entry> cache;
    thread_local std::size_t bytes=0;
    for(auto it=cache.begin();it!=cache.end();++it) {
        const auto& k=it->key;
        if(k.width==mask.width && k.height==mask.height && k.text==mask.text &&
           k.font==mask.font && k.alpha==mask.alpha) {
            cache.splice(cache.begin(),cache,it);
            return it->path;
        }
    }
    auto path=glyph::make(mask);
    cache.push_front({mask,path});
    bytes+=cache.front().bytes();
    while(cache.size()>32 || bytes>4*1024*1024) {
        bytes-=cache.back().bytes();
        cache.pop_back();
    }
    return path;
#else
    (void)mask;
    return {};
#endif
}
} // namespace reamier::detail
