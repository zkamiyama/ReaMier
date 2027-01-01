// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "runtime.hpp"
#include "reamier/viewer_perf.hpp"
#include "reamier/scrub_policy.hpp"
#include "viewer_math.hpp"
#include "viewer_drag.hpp"
#include "inline_settings.hpp"
#include "viewer_chrome.hpp"
#include "ui_theme_tokens.hpp"
#include <functional>
#include <atomic>
namespace reamier::ruler { struct Ranges; }
namespace rv {
struct Settings {
    std::string overlayId;
    int overlayMode=0;
    std::string path,display,view,look;
    float exposure=0,gamma=1;
    int channel=0,mode=0;
    bool checker=false;
    int resolution=1; // Auto=0, otherwise a divisor from 1 to 4.
    int step=1,renderStep=1; // Resolved display grid and safe scene reduction.
    unsigned colorRevision=0;
    double wipe=.5,zoom=1,overscan=0,panX=0,panY=0;
    bool roi=false,inspect=false,raw=false;
    int x0=0,y0=0,x1=0,y1=0;
};
struct Scrub;
struct Window {
    void* platform=nullptr;
    uintptr_t handle=0,canvas=0;
    uintptr_t wrapper=0,bridge=0,embed=0;
    int placement=-1;
    bool failed=false;
    std::string layout;
    void place(int mode);
    void release();
    bool arrange(bool audio,bool enabled,bool flip);
    int w=0,h=0,mx=0,my=0,buttons=0;
    int nativePercent=100,userPercent=100,dpi=100;
    int clientHeight=0,hover=-1,page=0,pointerMask=0;
    // One non-activating popup shared by hover help and preview resolution.
    uintptr_t popup=0;
    chrome::Box popupArea{};
    int tip=-1,menuRow=-1,resolution=1;
    std::uint64_t tooltipAt=0;
    bool chromeDirty=true,focused=false,scaleChanged=false;
    reamier::appearance::Palette theme=reamier::appearance::dark;
    void setFocus(bool focus) {if(focused!=focus){focused=focus;chromeDirty=true;}}
    int bar() const {
        const int size=chrome::scaled(chrome::toolbar_height,dpi);
        // If both bars cannot fit, keep the canvas usable in the short docker.
        return clientHeight>0 && clientHeight<=2*size ? 0 : size;
    }
    void resize(int width,int height);
    void pointer(int x,int y,int mask);
    bool close=false,dirty=true;
    std::string keys,caption;
    reamier::host::inline_settings::Adjustment adjustment;
    void* font=nullptr;
#ifndef _WIN32
    void* fontSet=nullptr;
#endif
    std::optional<std::pair<int,int>> leftPress,panPress,leftRelease,panRelease;
    std::weak_ptr<Scrub> gesture;
    int wheelRemainder=0;
    void wheel(std::int16_t delta);
    void open();
    void poll();
    bool paint(const std::vector<unsigned>&,const std::string&,const chrome::State&);
    ~Window();
};
struct Target {void* platform; uintptr_t canvas; int w,h; Guide guide{}; bool interactive=false; Settings viewport{};};
using PresentAdmission=std::function<bool()>;
bool present(const Target&,reamier::VulkanPreview,int,int,const PresentAdmission& admission={});
void toggle();
bool toggle_ram_preview(double left,double right,void* project=nullptr,
                        std::shared_ptr<const reamier::host::PreparedProject> source={});
std::string ram_preview_status();
std::string idle_preview_status();
void show(bool flip=false);
void set_theme(const reamier::appearance::Palette&);
inline void set_theme(reamier::appearance::Theme theme){set_theme(reamier::appearance::palette(theme));}
void set_tab_label(const std::string&);
void set_ui_scale(int percent);
void disposePanel(Window&);
bool active();
std::string hdr_color_chips(void* project,const std::array<double,6>& working);
void interrupt_idle();
struct DiskStats {std::uint64_t hits=0,writes=0;};
DiskStats disk_stats();
void shutdown();
std::string native_history_coverage(void* project,double left,double right,int pixels,const char* known,
                                    reamier::ruler::Ranges* ranges=nullptr);
void start_performance_capture();
std::string save_performance_capture(const char* resource);
// The UI owns the gesture. The renderer reads bounded scalar input and
// never touches a host handle, the message queue or the project.
inline constexpr std::uint64_t scrub_timeout_ns=150'000'000;
struct Scrub {
    std::string effect,key,type,id;
    std::shared_ptr<drag::Motion> motion;
    bool navigation() const {return motion && motion->kind!=drag::Kind::point;}
    bool edits(const std::string& name) const {
        return key==name || (motion && !navigation() && motion->fields[1].key==name);
    }
    std::optional<reamier::Effect> insert;
    std::atomic<double> value{0};
    std::atomic<std::uint64_t> heartbeat{0},shown{0};
    std::atomic<bool> active{true};
    // One writer (the panel) publishes a screen-space anchor. A renderer
    // racing a new sample uses the most recent scalar without retrying.
    std::atomic<std::uint64_t> version{0};
    std::atomic<bool> captured{false};
    std::atomic<int> screen_x{0};
    std::atomic<double> base{0},step{0},low{0},high{0};
    std::atomic<unsigned> modifiers{0};
    void anchor(bool capture,int x,double origin,double scale,double minimum,double maximum) noexcept {
        ++version;
        captured=capture;screen_x=x;base=origin;step=scale;low=minimum;high=maximum;
        ++version;
    }
    template<class Position>
    double sample(bool held,Position read) const {
        const auto before=version.load();
        const bool capture=captured.load();
        if(!capture || !held || !fresh())return value.load();
        const int start=screen_x.load();
        const double origin=base.load(),scale=step.load(),minimum=low.load(),maximum=high.load();
        int x=0;
        bool ctrl=false,shift=false;
        const bool available=read(x,ctrl,shift);
        const bool consistent=reamier::scrub_policy::stable(before,version.load());
        if(!reamier::scrub_policy::sample_cursor(capture,held,fresh(),consistent,available))
            return value.load();
        return reamier::scrub_policy::adjust(origin,start,x,scale,minimum,maximum,ctrl,shift);
    }
    bool fresh() const {
        const auto beat=heartbeat.load();
        const auto now=reamier::perf::ns();
        return reamier::scrub_policy::live(true,active.load(),true,now,beat,scrub_timeout_ns);
    }
};
struct IdleInput {
    double end=0,left=0,right=0;
    bool busy=false;
    // The active foreground transport can accept input even though its
    // playback keeps idle rendering and pipeline warm-up suspended.
    bool liveInput=false;
    // Only a live, ordinary transport may supply a positive speed.
    double speed=0,loop_start=0,loop_end=0;
    std::uint64_t sampled=0;
    std::shared_ptr<Scrub> scrub{};
    std::string guideBinding;
    bool underrun=false,other_playing=false;
    std::uint64_t deviceBlockUs=0;
    int syncMs=0;
};
void tick(void* root,void* project,std::shared_ptr<const reamier::host::PreparedProject>,double,
          reamier::RendererOptions,bool locked,bool hidden,
          std::string request={},std::string* response=nullptr,bool playing=false,std::string overlay={},std::string pick={},IdleInput background={});
}
namespace rv {
bool edit(Settings&,char);
std::uint64_t begin_display_edit();
bool apply_display(std::uint64_t token,char field,const Settings& draft);
void lock();
}
