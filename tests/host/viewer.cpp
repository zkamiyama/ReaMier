// SPDX-License-Identifier: GPL-3.0-or-later
#include "workspace.hpp"
#include "viewer_math.hpp"
#include "viewer_chrome.hpp"
#include "viewer_icons.hpp"
#include "viewer_idle_resources.hpp"
#include "viewer_pipeline.hpp"
#include "../../src/render/cpu_rows.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>
static void expect(bool b){if(!b) throw std::runtime_error("Viewer contract failed");}
static void pipelineContract() {
    using namespace reamier;
    constexpr std::uint64_t ms=1'000'000;
    rv::PipelineStatus state;
    state.rendering=4;
    state.activity->started_ns=ms;
    state.activity->effect=int(PointId::gaussian_blur);
    expect(!state.update(4,ms) && !state.update(4,100*ms) && state.phase<0);
    expect(state.update(4,101*ms) && state.phase==0 && state.message=="Compiling Gaussian Blur...");
    expect(!state.update(4,120*ms) && state.update(4,181*ms) && state.phase==1);
    // A queued job must not inherit the delayed status of a superseded frame.
    expect(state.update(5,182*ms) && state.phase<0);
    expect(!state.update(5,350*ms));
    state.rendering=5;
    state.activity->started_ns=351*ms;
    expect(!state.update(5,351*ms) && state.phase<0);
    state.activity->started_ns=400*ms;
    state.activity->effect=int(PointId::cdl);
    expect(!state.update(5,400*ms));
    expect(state.update(5,500*ms) && state.message=="Compiling CDL...");
    // If the UI was busy for all of a second compilation, still change
    // the name, even when the next animation phase coincides.
    state.activity->started_ns=520*ms;
    state.activity->effect=int(PointId::rgb_threshold);
    expect(state.update(5,620*ms) && state.message=="Compiling RGB Threshold...");
    state.activity->effect=0;
    expect(state.update(5,621*ms) && state.phase<0);
    // A changed project, transport, interaction or audio pressure restarts
    // the full quiet interval even when automatic RAM caching is disabled.
    state.enabled=true;
    expect(!state.allow(ms,true,true,true));
    expect(!state.allow(800*ms,true,true,true));
    expect(state.allow(801*ms,true,true,true) && state.activity->allowed());
    expect(!state.allow(802*ms,false,true,true) && !state.activity->allowed());
    expect(!state.allow(900*ms,true,true,true));
    expect(!state.allow(1800*ms,true,false,true));
    expect(!state.allow(2700*ms,true,true,false));
    expect(!state.allow(2800*ms,true,true,true));
    expect(state.allow(3600*ms,true,true,true));
    state.interrupt();
    expect(!state.activity->allowed());
    expect(!state.allow(3700*ms,true,true,true));
    state.enabled=false;
    expect(!state.allow(4600*ms,true,true,true));
}
static void idleResources(){
    using namespace rv::idle;
    using namespace reamier;
    using namespace preview_ram;
    // Starting an idle worker never takes ownership of the shared row team.
    // Other callers still use the normal thread count (including auto).
    const auto normal_lanes=detail::cpu_lanes();
    auto runtime=detail::row_runtime();
    for(unsigned n:{0u,1u,4u,8u,UINT32_MAX})
        expect(idle_policy::threads(true,n)==1 && idle_policy::threads(false,n)==n);
    unsigned rows=0,decoder_threads=0;
    std::thread background([&]{
        lower_priority();
        decoder_threads=idle_policy::worker_threads(0);
        detail::parallel_rows(3840,2160,[&](unsigned first,unsigned after) {
            if(first==0)rows=after;
        });
    });
    background.join();
    expect(decoder_threads==1 && idle_policy::worker_threads(0)==0);
    expect(rows==2160 && !runtime->team && detail::cpu_lanes()==normal_lanes);
    // Idle counter samples must progress, with >= 25% spare CPU. Missing,
    // reset or contradictory readings never authorize speculative work.
    expect(!cpu_room({}, {100,50}));
    expect(!cpu_room({100,50},{100,50}) && !cpu_room({100,50},{99,55}));
    expect(!cpu_room({100,50},{200,49}) && !cpu_room({100,50},{200,151}));
    expect(!cpu_room({100,50},{200,74}) && cpu_room({100,50},{200,75}));
    expect(!cpu_room({100,50},{201,75}) && cpu_room({100,50},{201,76}));
    expect(cpu_room({1,0},{UINT64_MAX,UINT64_MAX/2}));
    expect(!cpu_room({1,0},{UINT64_MAX,UINT64_MAX/4}));
    expect(backoff_ns(0)==4'000'000 && backoff_ns(33'000'000)==8'250'000 &&
           backoff_ns(UINT64_MAX)==50'000'000);

    RendererOptions options;
    Resources resources;
    expect(!resources.probe(options,1).ram);
    auto q=options.preview_quota=std::make_shared<Quota>();
    q->observe([]{return HostRam{};},UINT64_MAX); // controlled memory observations
    q->configure(MiB,false);
    auto held=Lease::take(q,Tier::history,MiB);
    expect(resources.probe(options,0).ram && !resources.probe(options,1).ram);
    q->configure(MiB-1,false);
    expect(!resources.probe(options,0).ram);
    held.reset();
    q->configure(0,false);
    expect(!resources.probe(options,0).ram);
    q->configure(MiB,false);
    q->observe([]{return HostRam{8*GiB,reserve-1};});
    expect(!resources.probe(options,0).ram);
    q->observe([]{return HostRam{8*GiB,4*GiB};});
    expect(resources.probe(options,MiB).ram && !resources.probe(options,UINT64_MAX).ram);
    q->observe([]{return HostRam{8*GiB,reserve+11*MiB};});
    expect(resources.probe(options,MiB,10*MiB).ram);
    expect(!resources.probe(options,MiB,10*MiB+1).ram);
    expect(!resources.probe(options,MiB,UINT64_MAX).ram);
    expect(resources.probe(options,0).ram);
    q->observe([]{return HostRam{8*GiB,4*GiB};});
    expect(q->used(Tier::history)==0); // probing itself cannot retain storage

    options.backend=RenderBackend::gpu;
    options.buffer_limit=GiB;
    expect(resources.probe(options,MiB).gpu);
    auto pool=options.heap_quota=std::make_shared<gpu_memory::Pool>();
    gpu_memory::Identity id;id.device[0]=id.driver[0]=1;
    gpu_memory::Layout layout;layout.count=1;layout.sizes[0]=4*GiB;
    auto heap=pool->bind(id,layout)[0];
    auto work=gpu_memory::Lease::take(heap,GiB, gpu_memory::Kind::working,GiB,0);
    expect(bool(work) && !resources.probe(options,MiB).gpu);
    options.backend=RenderBackend::cpu;
    expect(resources.probe(options,MiB).gpu);
    options.backend=RenderBackend::gpu;
    work.reset();
    expect(resources.probe(options,MiB).gpu);
    pool->configure(0);
    expect(!resources.probe(options,MiB).gpu);
}
static void chromeContract(){
    using namespace rv::chrome;
    for(int dpi:{75,88,100,125,150,175,200,250,300,350,400}) {
        const int bar=scaled(30,dpi);
        for(int width=0;width<=1300;++width){
            const auto first=layout(width,bar,dpi,0);
            if(width<scaled(85,dpi)-3){ // Very narrow: chrome remains in one row.
                expect(first.hit(-1,0)<0);
                if(!first.count)continue;
            }
            int seen[more]{};
            for(int p=0;p<first.pages;++p){
                auto l=layout(width,bar,dpi,p);
                expect(l.page==p && l.pages==first.pages);
                int end=0;
                for(int i=0;i<l.count;++i){
                    auto b=l.buttons[i];
                    expect(b.x>=end && b.x+b.w<=width && b.y>=0 && b.y+b.h<=bar && b.w>0 && b.h>0);
                    expect(l.hit(b.x,b.y)==b.id && l.hit(b.x+b.w-1,b.y+b.h-1)==b.id);
                    expect(l.hit(b.x,b.y-1)==-1 && l.hit(b.x,b.y+b.h)==-1);
                    expect(l.hit(b.x-1,b.y)==-1);
                    end=b.x+b.w;
                    if(b.id!=more)++seen[b.id];
                    else expect(i+1==l.count && l.pages>1);
                }
            }
            for(int n:seen)expect(n==1);
            expect(layout(width,bar,dpi,-1).page==0 && layout(width,bar,dpi,999).page==first.pages-1);
        }
    }
    const auto full=layout(1080,30,100,0), compact=layout(235,30,100,0);
    expect(full.pages==1 && full.count==more && full.buttons[0].id==0);
    expect(compact.pages>1 && compact.buttons[compact.count-1].id==more);
    // Navigation, preview, inspection, colour, comparison, lock. The two
    // preview controls must fit on the first page of a small docker.
    const char* groups[]={"f","qt","sri","coeg","abvwd","l"};
    int id=0;
    for(int group=0;group<int(std::size(groups));++group){
        for(char key:std::string_view(groups[group])){
            expect(id<more && controls[id].key==key && controls[id].group==group);
            expect(controls[id].help && *controls[id].help);
            if(id && controls[id-1].group!=group){
                const auto& previous=full.buttons[id-1];
                expect(full.buttons[id].x-previous.x-previous.w>=8);
            }
            ++id;
        }
    }
    expect(id==more && *controls[more].help);
    expect(compact.count>=4 && controls[compact.buttons[1].id].key=='q' &&
           controls[compact.buttons[2].id].key=='t');
    State s;
    expect(!active('t',s) && s.resolution==1);
    s.checker=true;
    expect(active('t',s));
    const char* names[]={"Auto","Full","Half","Third","Quarter"};
    for(int row=0;row<5;++row){
        s.resolution=row;
        expect(label(controls[full.find('q').id],s)==names[row] && resolutionKey(row)=="56789"[row]);
        const auto menu=popupBox({50,12,72,24},154,125,{0,0,160,290});
        expect(menu.x==6 && menu.y==36 && menu.w==154 && menu.h==125);
        expect(resolutionHit(menu,menu.x,menu.y+row*25)==row);
        expect(resolutionHit(menu,menu.x+153,menu.y+row*25+24)==row);
        expect(resolutionHit(menu,menu.x-1,menu.y)<0 && resolutionHit(menu,menu.x+154,menu.y)<0);
        expect(resolutionHit(menu,menu.x,menu.y+125)<0 && resolutionHit(menu,menu.x,menu.y-1)<0);
    }
    expect(!resolutionKey(-1) && !resolutionKey(5));
    expect(popupBox({-100,260,72,24},154,125,{-300,0,300,290}).y==135);
    expect(active('a',s) && !active('b',s) && !active('r',s) && !active('l',s));
    s.mode=3;s.channel=4;s.stored=s.roi=s.inspect=s.locked=true;
    expect(!active('a',s) && active('d',s) && active('v',s) && active('i',s) &&
           active('r',s) && active('l',s) && label(controls[full.find('c').id],s)=="Alpha");
}
static void guideContract() {
    using Shape=rv::Guide::Shape;
    constexpr unsigned cyan=0x00ffff;
    std::array<unsigned,100*100> image{};
    auto pixel=[&](int x,int y){return image[y*100+x];};
    rv::Guide guide;
    auto draw=[&](){
        image.fill(0);
        guide.paintColor(100,100,[&](int l,int t,int r,int b,unsigned color) {
            expect(0<=l && l<r && r<=100 && 0<=t && t<b && b<=100);
            for(int y=t;y<b;++y)std::fill(image.begin()+100*y+l,image.begin()+100*y+r,color);
        });
    };
    guide.points={{50,55},{15,30},{85,30},{85,80},{15,80},{50,10}};
    guide.shape=Shape::transform;
    draw();
    expect(pixel(15,80)==cyan && pixel(35,30)==cyan && pixel(50,20)==cyan);
    expect(pixel(50,55)==cyan && pixel(58,55)==cyan && pixel(50,47)==cyan);
    expect(pixel(55,10)==cyan && !pixel(54,59));
    expect(pixel(35,31)!=cyan && pixel(35,31)!=0); // visible over a cyan frame
    expect(guide.hit(50,55)==0 && guide.hit(59,55)==0 && guide.hit(50,10)==5 && guide.hit(50,20)<0);
    guide.points={{0,0},{100,0},{100,100},{0,100}};
    guide.shape=Shape::quad;
    draw();
    expect(pixel(0,55)==cyan && pixel(65,0)==cyan && pixel(99,99)==cyan && !pixel(50,50));
    // An explicit View on one parameter may put that corner at slot 0.
    // Only the outline follows geometric order. The wire remains unchanged.
    guide.points={{85,80},{15,20},{85,20},{15,80}};
    guide.order={1,2,0,3};
    draw();
    expect(pixel(15,50)==cyan && pixel(85,50)==cyan && !pixel(50,50));
    expect(guide.hit(85,80)==0 && guide.hit(15,20)==1);
    for(auto invalid:{0u,4u,~0u}) {
        guide.order[3]=invalid;
        draw();
        expect(!pixel(15,50) && !pixel(85,50) && pixel(85,80)==cyan);
    }
    guide.shape=Shape::segment;
    guide.points={{-1000000000,50},{1000000000,50}};
    draw();
    expect(pixel(0,50)==cyan && pixel(99,50)==cyan);
    guide.points={{-1000000000,-1000000000},{1000000000,1000000000}};
    int spans=0;
    guide.paintColor(4096,2160,[&](int l,int t,int r,int b,unsigned) {
        expect(0<=l && l<r && r<=4096 && 0<=t && t<b && b<=2160);
        expect(++spans<=512); // clipped before rasterization, bounded presentation work
    });
    expect(spans>8);
    guide.points={{-1000000000,-20},{1000000000,-20}};
    draw();
    expect(std::all_of(image.begin(),image.end(),[](unsigned p){return p==0;}));
    guide.shape=Shape::target;
    guide.points={{50,50}};
    draw();
    expect(pixel(50,50)==cyan && pixel(50,42)==cyan && !pixel(54,54));
    expect(guide.hit(50,41)==0 && guide.hit(50,40)<0);
}
int main(){
    guideContract();
    pipelineContract();
    idleResources();
    // Verify every generated integral DPI raster, not just scaled copies
    // of the default. In particular, inspect intermediate edge coverage.
    rv::icons::Cache masks;
    std::size_t bytes=0;
    for(int id=1;id<=int(rv::chrome::Icon::more);++id){
        for(int size=12;size<=64;++size){
            const auto& alpha=masks.get(rv::chrome::Icon(id),size);
            if(alpha.size()!=std::size_t(size)*size ||
               std::find(alpha.begin(),alpha.end(),0)==alpha.end() ||
               *std::max_element(alpha.begin(),alpha.end())<(size==12 && id==int(rv::chrome::Icon::more)?160:200) ||
               std::none_of(alpha.begin(),alpha.end(),[](auto a){return a>0 && a<255;}))
                return 9;
            if(&alpha!=&masks.get(rv::chrome::Icon(id),size))return 10;
            bytes+=alpha.size();
        }
    }
    std::cout<<"SVG alpha: 530 masks, "<<bytes<<" decoded bytes, "
             <<std::size(rv::icons::data::bytes)<<" RLE bytes\n";
    if(rv::chrome::blend(0xe7ebf0,0x262a2f,0)!=0x262a2f ||
       rv::chrome::blend(0xe7ebf0,0x262a2f,255)!=0xe7ebf0 ||
       rv::chrome::blend(0xff0000,0x0000ff,128)!=0x80007f)return 11;

    chromeContract();
    for(int i=0;i<16;i++) expect(rm_workspace::panel_mode(i&1,i&2,i&4,i&8)==((i&3)!=2?0:(i==10?2:1)));
    expect(rm_workspace::dock_rank(3)>rm_workspace::dock_rank(0));
    expect(rm_workspace::dock_rank(2)<rm_workspace::dock_rank(0));
    int sides[16]={1,3,2,2};
    // DockGetPosition uses 2 for the top and 0 for the bottom. A manually
    // opened log must not displace the Viewer or claim another top window.
    const auto two=rm_workspace::plan(sides);
    expect(two.project==0 && two.viewer==2 && two.controls==1 && two.log==4);
    sides[4]=2;
    const auto three=rm_workspace::plan(sides);
    expect(three.project==2 && three.viewer==3 && three.controls==4 && three.log==5);
    const auto saved=rm_workspace::plan(sides,true);
    expect(saved.project==0 && saved.viewer==2 && saved.controls==1 && saved.log==5);
    int bottom[16]={1,3,0,-1};
    const auto fallback=rm_workspace::plan(bottom);
    expect(fallback.project==0 && fallback.controls==1 && fallback.viewer==2 && fallback.log==4);
    std::fill(bottom+3,bottom+16,-1);
    expect(rm_workspace::plan(bottom).log==2);
    bottom[2]=2;
    expect(rm_workspace::plan(bottom).log==-1);
    for(int i=1;i<=32;++i)
        expect(rm_workspace::toolbar_command(i)==(i<=8?41678:i<=16?41927:42696)+i);
    expect(!rm_workspace::toolbar_command(0) && !rm_workspace::toolbar_command(33));
    expect(!rm_workspace::open_toolbar(1,-1,true));
    for(int mask=0;mask<16;++mask)
        expect(rv::direct(mask&1,mask&2,mask&4,mask&8)==(mask==7));
    expect(rv::side(2,49,50)==0 && rv::side(2,50,50)==1 && rv::side(3,99,50)==2);
    expect(!rv::inside(5,5,5) && !rv::inside(0,4,-1));
    rv::Pixel a{2,-1,.25f,.5f}, b{1,1,.125f,.25f};
    expect(rv::sample_rgb(a).value()[0]==4 && rv::sample_rgb(a).value()[1]==-2);
    expect(!rv::sample_rgb({1,1,1,0}) && !rv::sample_rgb({INFINITY,1,1,1}));
    auto delta=rv::select(2,a,b);
    expect(delta[0]==1 && delta[1]==2 && delta[3]==.25f);
    expect(rv::channel(a,4)[0]==.5f && rv::channel(a,1)[2]==2);
    expect(rv::grade(.25f,2)==.5f && rv::grade(-1,1)==0);
    rv::View view{200,100,100,100,1,0,0,0};
    expect(view.source(49,0).first==-1 && view.source(50,0).first==0);
    view.overscan=.5;
    auto uv=view.normalized(100,50);
    auto screen=view.screen(uv.first,uv.second);
    expect(screen.first==100 && screen.second==50);
    expect(!rv::guide_edit(true,true,false,false));
    auto mapped=rv::map_handle({0,-1,10,1,0,-10},.75,.5,200,100);
    expect(std::abs(mapped.first-.55)<1e-8 && std::abs(mapped.second-.9)<1e-8);
    rv::Guide handles;
    handles.points={{10,10},{18,10},{18,10}};
    expect(handles.hit(17,10)==1 && handles.hit(10,10)==0 && handles.hit(40,10)==-1);
    int painted=0;
    handles.paint(16,16,[&](int,int,int,int){++painted;});
    expect(painted==1);
    // At half scale, output pixel center 100.5 maps one source pixel right of center.
    expect(view.source(100,50).first==51 && view.source(50,0).first<0);
}
