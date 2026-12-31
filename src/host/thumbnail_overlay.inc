// SPDX-License-Identifier: GPL-3.0-or-later
// Main thread only. No item notes, take substitution, mouse windows, writes to
// REAPER or decode work in paint. The worker sees file metadata and times only.
namespace item_pictures {
using Clock=std::chrono::steady_clock;
struct Tile {
    RECT rect;
    thumbnail::Image pixels;
    int track,top,height;
    bool operator==(const Tile& b) const {
        return pixels==b.pixels && track==b.track && top==b.top && height==b.height &&
            rect.left==b.rect.left && rect.right==b.rect.right &&
            rect.top==b.rect.top && rect.bottom==b.rect.bottom;
    }
};
struct Overlay {
    HWND window=nullptr;
    std::vector<Tile> tiles;
    std::unique_ptr<thumbnail::Worker> decoder;
    Clock::time_point next{};
    std::uint64_t revision=0;
    bool paused=false;
    ReaProject* owner=nullptr; // Identity only, never dereference a saved project.
    int w=0,h=0,cursor=-1,playhead=-1,padding=2;
    double left=0,right=0;
    void redraw() const {
        if(window)for(const auto& t:tiles)InvalidateRect(window,&t.rect,FALSE);
    }
    void pause_decode() noexcept {if(decoder)decoder->pause();}
    void discard() {
        pause_decode();
        redraw();
        tiles.clear();
    }
    void suspend() noexcept {
        if(!paused)discard();
        paused=true;
    }
    // A vertical scroll need not change the project revision. On ordinary
    // playback recheck only the rows with pixels instead of walking the scene.
    bool same_rows(ReaProject* project)const {
        int last=-1;
        for(const auto& tile:tiles) {
            if(tile.track==last)continue;
            last=tile.track;
            auto* track=GetTrack(project,last);
            if(!track || !GetMediaTrackInfo_Value(track,"B_SHOWINTCP") ||
               tile.top!=int(GetMediaTrackInfo_Value(track,"I_TCPY")) ||
               tile.height!=int(GetMediaTrackInfo_Value(track,"I_TCPH")))return false;
        }
        return !tiles.empty();
    }
    void paint(HDC output=nullptr,const RECT* dirty=nullptr) const {
        if(!window || tiles.empty() || GetCapture())return;
        RECT area{};
        GetClientRect(window,&area);
        if(area.right!=w || area.bottom!=h)return;
        const auto dc=output?output:GetDC(window);
        if(!dc)return;
#ifdef _WIN32
        // Keep both native cursors visible, even on a full Arrange repaint.
        const int saved=SaveDC(dc);
        if(!saved || !thumbnail::prepare_blit(dc)){
            if(saved)RestoreDC(dc,saved);
            if(!output)ReleaseDC(window,dc);
            return;
        }
        if(dirty)IntersectClipRect(dc,dirty->left,dirty->top,dirty->right,dirty->bottom);
        if(cursor>=0)ExcludeClipRect(dc,cursor-padding,0,cursor+padding+1,h);
        if(playhead>=0)ExcludeClipRect(dc,playhead-padding,0,playhead+padding+1,h);
        BITMAPINFO info{};
        info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=thumbnail::width;
        info.bmiHeader.biHeight=-thumbnail::height;
        info.bmiHeader.biPlanes=1;
        info.bmiHeader.biBitCount=32;
        info.bmiHeader.biCompression=BI_RGB;
#endif
        for(const auto& t:tiles) {
            const auto& r=t.rect;
#ifdef _WIN32
            if(!RectVisible(dc,&r))continue;
            StretchDIBits(dc,r.left,r.top,r.right-r.left,r.bottom-r.top,0,0,
                          thumbnail::width,thumbnail::height,t.pixels->data(),&info,DIB_RGB_COLORS,SRCCOPY);
#elif defined(__linux__)
            auto blit=[&](int a,int b){
                if(!StretchBltFromMem || a>=b)return;
                const auto u=[&](int x){return (x-r.left)*thumbnail::width/(r.right-r.left);};
                StretchBltFromMem(dc,a,r.top,b-a,r.bottom-r.top,t.pixels->data()+u(a),
                                  std::max(1,int(u(b)-u(a))),thumbnail::height,thumbnail::width);
            };
            thumbnail::uncovered(r.left,r.right,cursor,playhead,padding,blit);
#endif
        }
#ifdef _WIN32
        RestoreDC(dc,saved);
#endif
        if(!output)ReleaseDC(window,dc);
    }
#ifdef _WIN32
    static LRESULT CALLBACK proc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data) {
        auto& self=*reinterpret_cast<Overlay*>(data);
        if(msg==WM_NCDESTROY) {
            RemoveWindowSubclass(hwnd,proc,id);
            self.window=nullptr;
            self.discard();
        } else if(msg==WM_HSCROLL || msg==WM_VSCROLL || msg==WM_MOUSEWHEEL ||
                  msg==WM_MOUSEHWHEEL || msg==WM_SIZE || msg==WM_LBUTTONDOWN) {
            self.discard();
        }
        RECT dirty{};
        const bool paint=msg==WM_PAINT && !self.tiles.empty();
        const bool clipped=paint && GetUpdateRect(hwnd,&dirty,FALSE);
        const auto result=DefSubclassProc(hwnd,msg,wp,lp);
        if(self.window==hwnd) {
            if(paint)self.paint(nullptr,clipped?&dirty:nullptr);
            else if(msg==WM_PRINTCLIENT && wp)self.paint(reinterpret_cast<HDC>(wp));
        }
        return result;
    }
#endif
    void detach() {
        discard();
#ifdef _WIN32
        if(window && IsWindow(window))RemoveWindowSubclass(window,proc,reinterpret_cast<UINT_PTR>(this));
#endif
        window=nullptr;
        revision=0;
    }
    void shutdown() {detach(); decoder.reset();}
    bool attach(HWND hwnd) {
        if(window==hwnd)return true;
        detach();
#ifdef _WIN32
        char name[64]{};
        if(!GetClassNameA(hwnd,name,sizeof(name)) || std::strcmp(name,"REAPERTrackListWindow"))return false;
        if(!SetWindowSubclass(hwnd,proc,reinterpret_cast<UINT_PTR>(this),
                              reinterpret_cast<DWORD_PTR>(this)))return false;
#endif
        window=hwnd;
        return true;
    }
    void tick(ReaProject* project,bool busy,bool editing,bool playback) {
        const auto now=Clock::now();
        if(owner!=project) {
            suspend();
            owner=project;
            revision=0;
        }
        const bool live=project && !audio_workspace;
        const bool reuse=rm_workspace::thumbnail_reuse(busy,playback,editing,live);
        if(!reuse && !rm_workspace::thumbnail_start(busy,editing,live)) {
            suspend();
            next=now+std::chrono::milliseconds(180);
            return;
        }
        // Playback has already cancelled decoding on the timer. No new worker,
        // source lookup or file access is allowed while serving the cache.
        if(reuse && (!decoder || !decoder->generation()))return;
        const auto update_head=[&]{
            playhead=-1;
            if(reuse && right>left && (GetPlayStateEx(project)&1)) {
                const auto at=GetPlayPositionEx(project);
                if(at>=left && at<right)playhead=rm_workspace::thumbnail_pixel(at-left,w/(right-left),w);
            }
        };
        if(now<next){update_head();return;}
        paused=false;
        next=now+std::chrono::milliseconds(125);
        const auto snapshot=worker->snapshot(project);
        const auto hwnd=GetDlgItem(reaper_host->hwnd_main,1000);
        if(!snapshot || snapshot->thumbs.empty() || !snapshot->error.empty() ||
           !hwnd || !IsWindowVisible(hwnd)) {if(window)detach();return;}
        if(!attach(hwnd))return;
        RECT client{};
        GetClientRect(hwnd,&client);
        if(client.right<=0 || client.bottom<=0){discard();return;}
        int dpi=100;
#ifdef _WIN32
        using Query=UINT(WINAPI*)(HWND);
        static auto query=reinterpret_cast<Query>(GetProcAddress(GetModuleHandleW(L"user32.dll"),"GetDpiForWindow"));
        if(query)dpi=std::clamp(int((query(hwnd)*100+48)/96),100,400);
#elif defined(__linux__)
        if(SWELL_GetScaling256)dpi=std::clamp((SWELL_GetScaling256()*100+128)/256,100,400);
#endif
        double a=0,b=0;
        GetSet_ArrangeView2(project,false,0,0,&a,&b);
        // The reported view span includes the vertical scrollbar on Windows.
        // Use REAPER's pixels/second, clipping at the actual drawable edge.
        const double zoom=GetHZoomLevel();
        if(!std::isfinite(b-a) || b<=a || !std::isfinite(zoom) || zoom<=0){discard();return;}
        b=a+client.right/zoom;
        if(revision!=snapshot->revision || w!=client.right || h!=client.bottom || left!=a || right!=b) {
            // Wait for zoom/scroll and native item rectangles to settle.
            discard();
            w=client.right;h=client.bottom;left=a;right=b;revision=snapshot->revision;
            if(!reuse)return;
        }
        const auto px=[dpi](int n){return (n*dpi+50)/100;};
        const auto x=[&](double t){return rm_workspace::thumbnail_pixel(t-left,zoom,w);};
        const auto at=GetCursorPositionEx(project);
        const int cx=at>=left && at<right?x(at):-1;
        update_head();
        if(cx!=cursor || padding!=px(2)){cursor=cx;padding=px(2);redraw();}
        if(reuse && same_rows(project)){paint();return;}
        std::vector<thumbnail::Request> requests;
        std::vector<Tile> boxes;
        const auto& scene=snapshot->scene;
        for(const auto& row:snapshot->thumbs) {
            if(requests.size()>=thumbnail::capacity)break;
            auto* track=GetTrack(project,row.track);
            if(!track || !GetMediaTrackInfo_Value(track,"B_SHOWINTCP"))continue;
            const int top=int(GetMediaTrackInfo_Value(track,"I_TCPY"));
            const int height=int(GetMediaTrackInfo_Value(track,"I_TCPH"));
            if(top>=h || top+height<=0 || height<px(54))continue;
            const auto& clips=scene.tracks.at(row.layer).clips;
            // An earlier item can outlive any number of overlapping later items.
            auto it=std::upper_bound(row.items.begin(),row.items.end(),left,
                [](double t,const auto& entry){return rm_workspace::thumbnail_candidate(t,entry.maxEnd);});
            for(;it!=row.items.end() && it->start<right && requests.size()<thumbnail::capacity;++it) {
                const auto& clip=clips.at(it->clip);
                const auto& asset=scene.media.at(it->asset);
                const int first=x(it->start),last=x(clip.range.end.to_double());
                if(!rm_workspace::thumbnail_visible(true,last-first,height,dpi))continue;
                auto* item=GetTrackMediaItem(track,it->item);
                if(!item || CountTakes(item)!=1 || item_text(item,"GUID")!=clip.id)continue;
                const int y=int(GetMediaItemInfo_Value(item,"I_LASTY"));
                const int body=int(GetMediaItemInfo_Value(item,"I_LASTH"));
                if(y<0 || y+body>height+1 || !rm_workspace::thumbnail_visible(true,last-first,body,dpi))continue;
                const int tx=first+px(10),ty=top+std::max(px(22),y+px(3));
                const int th=std::min(px(50),top+y+body-px(4)-ty);
                const int tw=(th*16+4)/9;
                if(th<px(20) || ty<0 || ty+th>h || tx+tw>last-px(8))continue;
                ParameterEvaluator remap;
                if(it->remap) {
                    const auto& curve=snapshot->automation.at(*it->remap);
                    remap=[&curve,&scene](const auto& id,const auto& param,Time time)->std::optional<double>{
                        if(id!=curve.effect_id || param!=curve.parameter_id)return {};
                        return curve.sample(time.to_double()*scene.frame_rate.to_double());
                    };
                }
                requests.push_back({clip.id,asset,thumbnail::source_time(asset,scene,clip,std::move(remap))});
                boxes.push_back({{tx,ty,tx+tw,ty+th},{},row.track,top,height});
            }
        }
        if(requests.empty()) {discard();return;}
        if(!reuse) {
            if(!decoder)decoder=std::make_unique<thumbnail::Worker>();
            if(!decoder->update(requests))return;
        }
        for(std::size_t i=0;i<requests.size();++i)
            if(!decoder->cached(requests[i],boxes[i].pixels))return;
        boxes.erase(std::remove_if(boxes.begin(),boxes.end(),[](const Tile& t){return !t.pixels;}),boxes.end());
        if(boxes!=tiles) {
            redraw();
            tiles=std::move(boxes);
            redraw();
        }
        // REAPER can repaint Arrange outside a dirty WM_PAINT. Restore cached
        // pixels on the existing 125 ms cadence without invalidating the host.
        paint();
    }
};
Overlay overlay;
}
