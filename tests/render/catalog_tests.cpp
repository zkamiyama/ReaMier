// SPDX-License-Identifier: GPL-3.0-or-later
#include "point_effects.hpp"
#include "time_graph.hpp"
#include "temporal.hpp"
#include "slang_cpu.hpp"
#include <iostream>
#include <stdexcept>

using namespace reamier;
using namespace reamier::detail;
constexpr int width=47, height=35;

static bool same(Pixel a,Pixel b) {
    return std::abs(a.x-b.x)<1e-5f && std::abs(a.y-b.y)<1e-5f &&
           std::abs(a.z-b.z)<1e-5f && std::abs(a.w-b.w)<1e-5f;
}

// The former scalar implementation remains an independent numerical oracle.
static void temporal_reference(const Pixels& source) {
    struct Image { int width,height; Pixels pixels; };
    auto scene=point_fixture::source();
    scene.width=width; scene.height=height;
    auto& track=scene.tracks[0];
    auto& clip=track.clips[0];
    {
        auto k=canvas(16,16);
        k.operation=7; k.bounds[3]=int(PointId::stabilization); k.bounds[2]=3;
        Pixels image(256),flow(256),result(256);
        for(int j=0;j<4;++j) {
            float x=j%2?1.f:-1.f,y=j/2?1.f:-1.f;
            flow[j]={1+x-y,2+x+y,0,1};
        }
        cpu_dispatch(k,result,image,&image,&flow);
        if(!same(result[0],Pixel{1,2,.25f,.25f}))
            throw std::runtime_error("Similarity motion fit");
    }
    constexpr int frame=8;
    auto at=[&](int index){
        auto out=std::make_shared<Image>(Image{width,height,source});
        for(int y=0;y<height;++y) for(int x=0;x<width;++x)
            out->pixels[y*width+x]=source[y*width+(x+index+width-frame)%width];
        return out;
    };
    for(bool weighted:{false,true})
    for(const auto& spec:point_effects) if(temporal_effect(spec.id)) {
        if(weighted && spec.id!=PointId::echo && spec.id!=PointId::motion_trail && spec.id!=PointId::accumulation && spec.id!=PointId::stabilization)
            continue;
        clip.effects={point_fixture::effect(spec.service)};
        auto& fx=clip.effects[0];
        if(weighted && spec.id==PointId::stabilization) fx.parameters={{"similarity",1}};
        else if(weighted) fx.parameters={{"weight_0",.3},{"weight_1",0},{"weight_2",1},{"weight_3",.75}};
        auto input=time_input(scene,fx,&clip,&track,"");
        auto oracle=*at(frame);
        if(int(spec.id)>=1024) {
            // External shaders have package-specific expected RGBA vectors.
            // This independent C++ oracle implements only the original 15.
            continue;
        }
        temporal_pixels(oracle,spec.id,standalone_point(fx,spec).values,[&](int offset){
            return at(spec.id==PointId::frame_hold?offset:frame+offset);
        });
        Pixels b,aux=source,tmp(source.size());
        run_time(scene,Time(frame,25),input,fx,[&](Time tick,int index){
            (index?aux:b)=at(int((tick*Time(25)).floor()))->pixels;
        },[&](const Constants& k,bool){
            cpu_dispatch(k,tmp,source,&b,&aux);
            tmp.swap(aux);
        });
        for(std::size_t i=0;i<source.size();++i)
            if(!same(oracle.pixels[i],aux[i]))
                throw std::runtime_error(fx.service+" temporal oracle at "+std::to_string(i));
    }
}

static Pixels draw(Constants k,const Pixels& image,int rows) {
    Pixels output;
    const int halo=spatial_halo(PointId(k.depth_code),int(k.scalar(0)),int(k.scalar(1)));
    for(int y=0;y<height;y+=rows) {
        const int first=std::max(0,y-halo), end=std::min(height,y+rows);
        const int last=std::min(height,end+halo);
        Pixels strip(image.begin()+first*width,image.begin()+last*width);
        Pixels result(strip.size());
        k.canvas[0]=width; k.canvas[1]=last-first;
        k.bounds[0]=first; k.bounds[1]=height;
        k.source_size[0]=375; k.source_size[1]=25000; k.formats[3]=4; k.in_space=2;
        cpu_dispatch(k,result,strip,&strip);
        output.insert(output.end(),result.begin()+(y-first)*width,result.begin()+(end-first)*width);
    }
    return output;
}

// A single premultiplied half-alpha pixel gives unambiguous copy locations.
static void cloner_samples() {
    Pixels input(width*height);
    const Pixel source{.4f,.2f,.1f,.5f};
    const int center=(height/2)*width+width/2;
    input[center]=source;
    auto check=[&](int mode, int count, std::initializer_list<int> offsets, Pixel expected) {
        auto fx=point_fixture::effect("reamier.cloner",{{"mode",mode},{"count",count},{"scale",1},
            {"columns",3},{"radius",4./height},{"offset_x",count==2 ? 0 : 4./width},
            {"offset_y",mode==2 ? 6./height : 0}});
        auto output=draw(standalone_point(fx,*point_effect(fx.service)),input,4);
        for(int i=0;i<width*height;++i) {
            const bool occupied=std::find(offsets.begin(),offsets.end(),i-center)!=offsets.end();
            if(!same(output[i],occupied ? expected : Pixel{}))
                throw std::runtime_error("Cloner layout or premultiplied alpha at "+std::to_string(i));
        }
    };
    check(0,1,{0},source);
    check(0,3,{-4,0,4},source);
    check(1,4,{-4*width,-4,4,4*width},source);
    check(2,5,{-3*width-4,-3*width,-3*width+4,3*width-4,3*width},source);
    check(0,2,{0},Pixel{.6f,.3f,.15f,.75f});
    // Parity must survive both the FP32 mantissa boundary and the full
    // signed range. A half-index shift changes every occupied pixel.
    for(int n:{1000,16777216,16777218,2147483646}) {
        check(0,n,{-22,-18,-14,-10,-6,-2,2,6,10,14,18,22},source);
    }
    for(int n:{16777215,16777217,2147483647})
        check(0,n,{-20,-16,-12,-8,-4,0,4,8,12,16,20},source);
    auto wide=point_fixture::effect("reamier.cloner",{{"mode",2},{"count",2147483647},
        {"columns",2147483646},{"offset_x",4./width},{"offset_y",6./height},{"scale",1}});
    auto sparse=draw(standalone_point(wide,*point_effect(wide.service)),input,4);
    for(int y=0;y<height;++y)for(int x=0;x<width;++x) {
        const bool hit=y==height/2-3 && x%4==1;
        if(!same(sparse[y*width+x],hit?source:Pixel{}))
            throw std::runtime_error("Cloner signed grid tail or column precision");
    }
    // A dense fan makes three batches. The exact opacity on the pivot
    // includes the last sample and never reuses a partially published frame.
    auto fan=point_fixture::effect("reamier.cloner",{{"mode",1},{"radius",0},{"count",2049},
        {"opacity",.001},{"scale",1}});
    auto output=draw(standalone_point(fan,*point_effect(fan.service)),input,4);
    if(std::abs(output[center].w-(1-std::pow(.9995,2049)))>.0001)
        throw std::runtime_error("Cloner lost a dispatch or rounded intermediate alpha");
    // HD, 1000 copies four pixels apart. The visible middle 480 stamps
    // have two lit pixels on each of two scanlines, with no edge clamping.
    constexpr int w=1920,h=1080;
    Pixels plate(w*h),rendered(w*h);
    for(int y:{h/2-1,h/2})for(int x:{w/2-1,w/2})plate[y*w+x]=source;
    auto many=point_fixture::effect("reamier.cloner",{{"mode",0},{"count",1000},
        {"scale",1},{"offset_x",4./w},{"offset_y",0}});
    auto k=standalone_point(many,*point_effect(many.service));
    k.canvas[0]=w; k.canvas[1]=h; k.bounds[1]=h; k.formats[3]=4;
    cpu_dispatch(k,rendered,plate);
    for(int i=0;i<w*h;++i) {
        bool lit=(i/w==h/2-1 || i/w==h/2) && (i%4==1 || i%4==2);
        if(!same(rendered[i],lit?source:Pixel{}))
            throw std::runtime_error("HD Cloner culling or spacing");
    }
    // Cancel after one submitted chunk even at the largest signed count.
    Scene pending;
    int probes=0;
    pending.cancelled=[&]{return ++probes==2;};
    fan.parameters["count"]=2147483647;
    k=standalone_point(fan,*point_effect(fan.service));
    k.canvas[0]=width; k.canvas[1]=height; k.bounds[1]=height; k.formats[3]=4;
    try {
        cpu_dispatch(k,output,input,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,&pending);
        throw std::runtime_error("Cloner ignored cancellation");
    } catch(const RenderError& e) {
        if(e.code()!=RenderErrorCode::cancelled || probes!=2)throw;
    }
}

static void fixed_rgb(Renderer& renderer,bool gpu) {
    // The prepared host Effect contains one base value for each sampled
    // parameter. Missing fields are deliberately not queried by evaluate_effect.
    auto scene=point_fixture::source();
    auto paint=point_fixture::effect("reamier.checkerboard",{{"size_px",128},{"height_px",128},
        {"dark_r",.25},{"dark_g",.5},{"dark_b",.875}});
    const auto spec=point_effect(paint.service);
    int members=0;
    for(int i=0;i<spec->count;++i) if(std::string_view(spec->parameters[i].key).rfind("dark_",0)==0 &&
        spec->parameters[i].native_curve && spec->parameters[i].vector_curve) ++members;
    if(members!=3) throw std::runtime_error("Fixed RGB does not have exactly three receivers");
    scene.tracks.front().effects={paint};
    const std::array<point_fixture::RGB,2> expected{{{.125,.375,.75},{.625,.0625,.4375}}};
    scene.animation=[&](const std::string& effect,const std::string& key,Time time)->std::optional<double>{
        if(effect!=paint.id) return {};
        const auto& at=expected[time==Time{}?0:1];
        if(key=="dark_r") return at[0];
        if(key=="dark_g") return at[1];
        if(key=="dark_b") return at[2];
        return {};
    };
    for(int frame=0;frame<2;++frame) {
        std::vector<float> values;
        scene.capture=[&](std::vector<float> actual){values=std::move(actual);};
        const auto before=renderer.diagnostics().gpu_frames;
        const auto result=renderer.render(scene,Time(2*frame,5));
        const auto diag=renderer.diagnostics();
        if(gpu && diag.gpu_frames!=before+1) throw std::runtime_error("Fixed RGB fell back: "+diag.fallback_reason);
        if(!result.rgba.empty() || values.size()!=std::size_t(scene.width*scene.height*4))
            throw std::runtime_error("Fixed RGB did not capture the working RGBA32F frame");
        for(std::size_t i=0;i<values.size();++i) {
            const double target=i%4==3 ? .5 : .5*expected[frame][i%4];
            if(!std::isfinite(values[i]) || std::abs(values[i]-target)>1e-6) {
                throw std::runtime_error("Fixed RGB "+diag.active_backend+" frame "+std::to_string(frame)+
                    " pixel ("+std::to_string(i/4%scene.width)+","+std::to_string(i/4/scene.width)+
                    ") component "+std::to_string(i%4)+" expected "+std::to_string(target)+
                    " got "+std::to_string(values[i]));
            }
        }
    }
}

static void hdr_fixed_colors(Renderer& renderer,bool gpu) {
    const std::array<float,3> pigment{2.75f,-.25f,4.125f};
    for(int space:{1,2,4}) for(bool fill:{false,true}) for(float mix:{0.f,.25f,1.f}) {
        auto scene=point_fixture::source(space);
        const auto source=point_fixture::capture(renderer,scene);
        auto fx=point_fixture::effect(fill?"reamier.fill":"reamier.gradient_map",{{"mix",mix}});
        for(int j=0;j<3;++j) {
            if(fill) fx.parameters[std::array<const char*,3>{"red","green","blue"}[j]]=pigment[j];
            else for(const auto* prefix:{"low_","middle_","high_"})
                fx.parameters[std::string(prefix)+"rgb"[j]]=pigment[j];
        }
        scene.tracks.front().effects={fx};
        auto before=renderer.diagnostics().gpu_frames;
        const auto packet=point_fixture::capture(renderer,scene);
        if(gpu && renderer.diagnostics().gpu_frames!=before+1)
            throw std::runtime_error("HDR fixed color fell back from Vulkan");
        for(std::size_t i=0;i<packet.size();++i) {
            auto channel=i%4;
            auto input=source[i]/.5f;
            if(channel!=3 && space==1)
                input=input<=.04045f ? input/12.92f : std::pow((input+.055f)/1.055f,2.4f);
            auto value=channel==3 ? .5f : input*(1-mix)+mix*pigment[channel];
            if(channel!=3 && space==1) value=point_fixture::encode(value);
            auto expected=channel==3 ? value : value*.5f;
            if(!std::isfinite(packet[i]) || std::abs(packet[i]-expected)>6e-6f)
                throw std::runtime_error("Signed/HDR wet/dry channel mismatch: "+fx.service);
        }
        fx.parameters[fill?"red":"low_r"]=65505;
        bool rejected=false;
        try {standalone_point(fx,*point_effect(fx.service));}catch(const RenderError&){rejected=true;}
        if(!rejected) throw std::runtime_error("Out of range HDR fixed color accepted");
    }
}

static void tone_curves(Renderer& renderer,bool gpu) {
    auto scene=point_fixture::source();
    scene.tracks[0].clips[0].rgb=0xd99849;
    auto fixed=point_fixture::effect("reamier.curves");
    auto automatic=fixed;
    const double knots[]{0,.15,.5,.85,1};
    // Independent cubic Bézier oracle. For the fixed default, endpoint slopes
    // are .6 and inner slopes .84, 1.4, .84 per unit of input.
    const double knotsSlope[]{.6,.84,1.4,.84,.6};
    for(int i=0;i<5;++i) {
        auto prefix="stop_"+std::to_string(i)+"_";
        automatic.parameters[prefix+"x"]=i/4.;
        for(auto c:{"r","g","b"}) automatic.parameters[prefix+c]=knots[i];
        if(i<4) automatic.parameters[prefix+"auto"]=1;
    }
    auto manual=automatic;
    manual.parameters.erase("stop_0_auto"); // deliberately Linear
    auto mixed=fixed;
    mixed.parameters["mix"]=.45;
    auto identity=fixed;
    identity.parameters={{"shadows",.25},{"midtones",.5},{"highlights",.75}};
    for(const auto& effect:{fixed,automatic,manual,mixed,identity}) {
        scene.tracks[0].effects={effect};
        const auto before=renderer.diagnostics().gpu_frames;
        const auto result=point_fixture::capture(renderer,scene);
        if(gpu && renderer.diagnostics().gpu_frames!=before+1)
            throw std::runtime_error("Curves software Vulkan fallback");
        for(std::size_t n=0;n<result.size();++n) {
            const int c=n%4;
            double expected=.5;
            if(c<3) {
                double x=point_fixture::decode(c==0?0xd9:(c==1?0x98:0x49));
                const int i=int(4*x);
                const double t=4*x-i, f=1-t;
                const double a=knots[i], b=knots[i+1];
                const double u=a+knotsSlope[i]/12, v=b-knotsSlope[i+1]/12;
                const double q=f*f*f*a+3*f*f*t*u+3*f*t*t*v+t*t*t*b;
                expected=.5*(effect.parameters==identity.parameters ? x :
                    effect.parameters==manual.parameters && i==0 ? a+(b-a)*t :
                    effect.parameters==mixed.parameters ? .55*x+.45*q : q);
            }
            if(!std::isfinite(result[n]) || std::abs(result[n]-expected)>1e-5)
                throw std::runtime_error("Curves renderer sample mismatch at "+std::to_string(n));
        }
    }
    std::cout<<"Curves fixed/Auto/Linear/Mix/identity rendered "<<(gpu?"on software Vulkan":"on CPU")<<"\n";
}

static std::map<std::string,double> tone_packet() {
    std::map<std::string,double> p={{"tone_mode",1}};
    for(int c=0;c<4;++c) {
        auto k="tone_"+std::to_string(c)+"_";
        p[k+"0_x"]=p[k+"0_y"]=0;
        p[k+"1_x"]=p[k+"1_y"]=1;
    }
    return p;
}

static void tone_channels(Renderer& renderer,bool gpu) {
    auto scene=point_fixture::source();
    scene.tracks[0].clips[0].rgb=0xd99849;
    for(int variant=0;variant<5;++variant) {
        auto p=tone_packet();
        if(variant>=1 && variant<=3) {
            auto key="tone_"+std::to_string(variant)+"_";
            p[key+"0_y"]=.1;
            p[key+"1_y"]=.6;
        }
        if(variant==4) {
            p["tone_0_0_y"]=.2; p["tone_0_1_y"]=.9;
            p["tone_1_0_y"]=.1; p["tone_1_1_y"]=.6;
        }
        const double expected[]{point_fixture::decode(0xd9),point_fixture::decode(0x98),point_fixture::decode(0x49)};
        scene.tracks[0].effects={point_fixture::effect("reamier.curves",p)};
        const auto frames=renderer.diagnostics().gpu_frames;
        const auto result=point_fixture::capture(renderer,scene);
        if(gpu && renderer.diagnostics().gpu_frames!=frames+1)
            throw std::runtime_error("Independent Curves used CPU fallback");
        for(std::size_t i=0;i<result.size();++i) {
            int c=i%4;
            double v=c==3 ? 1 : expected[c];
            if(c<3 && variant==4) v=.2+.7*v; // normalized master before the component
            if(c<3 && (variant==c+1 || (variant==4 && c==0))) v=.1+.5*v;
            if(!std::isfinite(result[i]) || std::abs(result[i]-.5*v)>1e-5)
                throw std::runtime_error("Independent Curves channel or master order");
        }
    }
    std::cout<<"Independent Curves identity, R/G/B isolation and noncommuting master order "
        <<(gpu?"on software Vulkan":"on CPU")<<"\n";
}

static std::map<std::string,double> alpha_packet(double black=0,double white=1) {
    auto p=tone_packet();
    p["tone_4_0_x"]=0;
    p["tone_4_1_x"]=1;
    p["tone_4_0_y"]=black;
    p["tone_4_1_y"]=white;
    return p;
}

static void tone_alpha(Renderer& renderer,bool gpu) {
    // Exercise the renderer in both linear and encoded working formats.
    for(int working:{1,2}) {
        auto scene=point_fixture::source(working);
        for(int variant=0;variant<6;++variant) {
            auto p=alpha_packet();
            double start=.5, alpha=start, redWeight=1;
            if(variant==1) { p["tone_4_1_y"]=.5; alpha=.25; }
            if(variant==2) { p["tone_4_0_y"]=.4; alpha=.7; }
            if(variant==3) {
                p["tone_4_1_y"]=.5;
                p["tone_1_1_y"]=0;
                p["mix"]=.25;
                alpha=.4375;
                redWeight=(.75*start)/alpha; // noncommuting straight vs premul blend
            }
            if(variant==4) { p["tone_4_1_y"]=0; alpha=0; }
            if(variant==5) {
                scene.tracks.front().clips.front().opacity=0;
                p["tone_4_0_y"]=.4;
                p["tone_0_0_y"]=.2;
                alpha=.4; // No hidden straight RGB survives zero input alpha.
            }
            scene.tracks.front().effects={point_fixture::effect("reamier.curves",p)};
            const auto count=renderer.diagnostics().gpu_frames;
            const auto values=point_fixture::capture(renderer,scene);
            if(gpu && renderer.diagnostics().gpu_frames!=count+1)
                throw std::runtime_error("Alpha Curves software Vulkan fallback");
            const int color[]{0x80,0x40,0x20};
            for(std::size_t i=0;i<values.size();++i) {
                const int c=i%4;
                double expected=alpha;
                if(c<3) {
                    const double straight=variant==5?0:point_fixture::decode(color[c])*(c==0?redWeight:1);
                    expected=(working==1?point_fixture::encode(straight):straight)*alpha;
                }
                if(!std::isfinite(values[i]) || std::abs(values[i]-expected)>1e-5)
                    throw std::runtime_error("Alpha Curves coverage, straight color, or Mix at variant "+std::to_string(variant)+
                        " ch "+std::to_string(c)+" expected "+std::to_string(expected)+" got "+std::to_string(values[i]));
            }
        }
    }
    std::cout<<"Alpha Curves: identity, reduction/increase, zero, zero lift to black and premultiplied Mix "
        <<(gpu?"on software Vulkan":"on CPU")<<"\n";
}

static void variable_payload(Renderer& renderer,bool gpu) {
    auto checkPackage=[&](const char* service,unsigned rgb,std::array<double,4> expected) {
        auto scene=point_fixture::source();
        scene.tracks[0].clips[0].rgb=rgb;
        scene.tracks[0].effects={point_fixture::effect(service)};
        auto frames=renderer.diagnostics().gpu_frames;
        auto values=point_fixture::capture(renderer,scene);
        if(gpu && renderer.diagnostics().gpu_frames!=frames+1) throw std::runtime_error("Package CPU fallback");
        for(std::size_t i=0;i<values.size();++i) {
            double target=expected[i%4];
            if(!std::isfinite(values[i]) || std::abs(values[i]-target)>.0001)
                throw std::runtime_error(std::string(service)+" package default fixture");
        }
    };
#include "package_cases.inc"
    {
        auto scene=point_fixture::source();
        // More than two batches, including a final one-copy tail. B is
        // always the immediately previous FP32 output, never the source.
        scene.tracks[0].effects={point_fixture::effect("reamier.cloner",
            {{"mode",1},{"count",2049},{"scale",1},{"radius",0},{"opacity",.001}})};
        const auto before=renderer.diagnostics().gpu_frames;
        auto values=point_fixture::capture(renderer,scene);
        const auto center=4*(scene.height/2*scene.width+scene.width/2);
        if((gpu && renderer.diagnostics().gpu_frames!=before+1) ||
           !std::isfinite(values[center+3]) ||
           std::abs(values[center+3]-(1-std::pow(.9995,2049)))>.0001)
            throw std::runtime_error("Dense Cloner lost a batch or fell back");
    }
    {
        auto scene=point_fixture::source();
        auto label=point_fixture::effect("reamier.readout",{{"origin_x",0},{"origin_y",0},{"height_px",4}});
        label.caption=std::make_shared<TextMask>(TextMask{2,4,{255,0,127,12,0,0,0,255}});
        scene.tracks[0].effects={label};
        auto count=renderer.diagnostics().gpu_frames;
        auto pixels=point_fixture::capture(renderer,scene);
        if((gpu && renderer.diagnostics().gpu_frames!=count+1) ||
           pixels[3]!=1 || pixels[7]!=.5f || pixels[4*(3*scene.width+1)+3]!=1 ||
           std::abs(pixels[4*scene.width+3]-(.5f+.5f*127/255))>.0001f)
            throw std::runtime_error("Embedded text mask");
    }
    for(auto name:{"reamier.shape_fill","reamier.shape_stroke"}) {
        auto scene=point_fixture::source();
        auto polygon=point_fixture::effect(name);
        for(int j=0;j<4;++j) {
            double v[]={j==0||j==3?-1.:1.,j<2?-1.:1.,0,0,0,j==0?-.25:0};
            for(int c=0;c<6;++c) polygon.parameters["vertex_"+std::to_string(6*j+c)]=v[c];
        }
        auto original=point_fixture::capture(renderer,scene);
        scene.tracks[0].effects={polygon};
        auto count=renderer.diagnostics().gpu_frames;
        auto result=point_fixture::capture(renderer,scene);
        auto center=(scene.width*scene.height/2)*4;
        bool fill=polygon.service=="reamier.shape_fill";
        if((gpu && renderer.diagnostics().gpu_frames!=count+1) ||
           std::abs(result[center+3]-(fill?1.f:.5f))>.0001f ||
           std::abs(result[3]-original[3])>.0001f || result[center+8*scene.width+3]<=.5f)
            throw std::runtime_error(polygon.service+" coverage at center, corner, edge "+std::to_string(result[center+3])+" "+std::to_string(result[3])+" "+std::to_string(result[center+8*scene.width+3]));
    }
    {
        auto scene=point_fixture::source();
        auto flare=point_fixture::effect("reamier.lens_flare",
            {{"light_x",.5},{"light_y",.5},{"amount",.25},{"color_r",1},{"color_g",1},{"color_b",1},
             {"ghost_0_axis",1},{"ghost_0_radius",0},{"ghost_0_gain",0},
             {"ghost_0_r",0},{"ghost_0_g",1},{"ghost_0_b",0}});
        scene.tracks.front().effects={flare};
        auto count=renderer.diagnostics().gpu_frames;
        auto base=point_fixture::capture(renderer,scene);
        auto frames=std::make_shared<StructuredFrames>();
        for(int t:{-1,1}) {
            auto& key=(*frames)[t];
            key.ids={"ghost"};
            key.values["ghost_0_gain"]=t<0?0:1;
        }
        scene.tracks.front().effects[0].parameters.erase("ghost_0_gain");
        scene.tracks.front().effects[0].frames=frames;
        auto tinted=point_fixture::capture(renderer,scene);
        const int mid=(scene.width*scene.height/2)*4;
        if((gpu && renderer.diagnostics().gpu_frames!=count+2) ||
            std::abs(tinted[mid+1]-base[mid+1]-.125f)>.0001f ||
            base[mid]!=tinted[mid] || base[mid+2]!=tinted[mid+2])
            throw std::runtime_error("Lens ghost color or amplitude");
    }
    for(int mask:{0,0xffffff}) {
        auto scene=point_fixture::source();
        auto& src=scene.tracks[0].clips[0];
        src.opacity=1; src.rgb=0xff0000;
        for(int j=1;j<=2;++j) {
            auto track=scene.tracks.front();
            track.id="aux-"+std::to_string(j);
            auto& clip=track.clips[0];
            clip.id=clip.take_id=clip.participant_id=track.id;
            clip.rgb=j==1?0x00ff00:mask;
            scene.tracks.push_back(track);
        }
        scene.tracks[0].effects={point_fixture::effect("reamier.gradient_wipe",
            {{"map_track",2},{"gradient_track",3},{"completion",.5},{"feather",0}})};
        auto count=renderer.diagnostics().gpu_frames;
        auto result=point_fixture::capture(renderer,scene);
        if((gpu && renderer.diagnostics().gpu_frames!=count+1) ||
           result[0]!=(mask?1.f:0.f) || result[1]!=(mask?0.f:1.f) || result[2]!=0.f)
            throw std::runtime_error("Independent gradient wipe destination and matte");
    }
    for(auto name:{"reamier.particles","reamier.beam"}) {
        auto scene=point_fixture::source();
        auto expected=point_fixture::capture(renderer,scene);
        auto profile=point_fixture::effect(name);
        for(int n=0;n<2;++n) {
            auto prefix="stop_"+std::to_string(n)+"_";
            profile.parameters[prefix+"x"]=n;
            for(auto field:{"r","g","b","size"}) profile.parameters[prefix+field]=1;
            profile.parameters[prefix+"opacity"]=0;
        }
        scene.tracks.front().effects={profile};
        auto count=renderer.diagnostics().gpu_frames;
        const auto result=point_fixture::capture(renderer,scene);
        if(gpu && renderer.diagnostics().gpu_frames!=count+1)
            throw std::runtime_error("Profile fallback");
        for(std::size_t i=0;i<result.size();++i)
            if(!std::isfinite(result[i]) || std::abs(result[i]-expected[i])>.0001f)
                throw std::runtime_error("Zero opacity profile changed input");
    }
    for(auto channels:{2,3}) {
        auto scene=point_fixture::source();
        const auto before=point_fixture::capture(renderer,scene);
        auto grid=point_fixture::effect(channels==2?"reamier.mesh_warp":"reamier.gradient_mesh",
                                        {{"grid_width",5},{"grid_height",4}});
        for(int i=0;i<20*channels;++i)
            grid.parameters["grid_"+std::to_string(i)]=channels==3 && i%3==1?1:0;
        scene.tracks.front().effects={grid};
        const auto count=renderer.diagnostics().gpu_frames;
        auto result=point_fixture::capture(renderer,scene);
        if(gpu && renderer.diagnostics().gpu_frames!=count+1)
            throw std::runtime_error("Grid fallback");
        for(std::size_t i=0;i<result.size();++i) {
            float expected=channels==2 ? before[i] : i%4==1 || i%4==3 ? 1.f : 0.f;
            if(!std::isfinite(result[i]) || std::abs(result[i]-expected)>.0001f)
                throw std::runtime_error("Grid interpolation");
        }
    }
    for(auto name:{"reamier.curves","reamier.gradient_map","reamier.gradient_ramp","reamier.radial_ramp","reamier.false_color"}) {
        auto scene=point_fixture::source();
        auto transfer=point_fixture::effect(name);
        for(int i=0;i<=256;++i) {
            const auto prefix="stop_"+std::to_string(i)+"_";
            transfer.parameters[prefix+"x"]=i/256.;
            transfer.parameters[prefix+"r"]=1;
            transfer.parameters[prefix+"g"]=0;
            transfer.parameters[prefix+"b"]=.5;
        }
        scene.tracks.front().effects={transfer};
        const auto count=renderer.diagnostics().gpu_frames;
        const auto result=point_fixture::capture(renderer,scene);
        if(std::abs(result[0]-.5f)>.0001f || std::abs(result[1])>.0001f ||
           std::abs(result[2]-.25f)>.0001f || (gpu && renderer.diagnostics().gpu_frames!=count+1))
            throw std::runtime_error(std::string(name)+" wide stop payload mismatch");
        transfer.parameters["stop_1_x"]=0;
        try { standalone_point(transfer,*point_effect(name)); }
        catch(const RenderError&) { continue; }
        throw std::runtime_error("Duplicate positions accepted");
    }
    auto s=point_fixture::source();
    s.width=129; s.height=17;
    auto fx=point_fixture::effect("reamier.audio_display",{{"mode",1},{"amount",1}});
    for(int i=8;i<129;++i) fx.parameters["band_"+std::to_string(i)]=0;
    // Force multiple command bank rotations. The last band is outside JSFX.
    for(int i=0;i<140;++i) {
        auto pass=point_fixture::effect("reamier.color_offset",{{"red",.001},{"blue",0}});
        pass.id=std::to_string(i);
        s.tracks.front().effects.push_back(pass);
    }
    const auto before=renderer.diagnostics().gpu_frames;
    s.tracks.front().effects.push_back(fx);
    auto empty=point_fixture::capture(renderer,s);
    s.tracks.front().effects.back().parameters["band_128"]=1;
    auto full=point_fixture::capture(renderer,s);
    if(full[128*4+3]!=1.f || empty[128*4+3]!=.5f || full[3]!=.5f ||
       std::abs(full[0]-float(.5*(point_fixture::decode(128)+.14)))>.0001f)
        throw std::runtime_error("Parameter offset, tail or reuse mismatch");
    if(gpu && renderer.diagnostics().gpu_frames!=before+2)
        throw std::runtime_error("Variable-length Vulkan test fell back to CPU");
    // Exceed the initial 1024-word page and read the very last word.
    s.width=2049; s.height=1;
    s.tracks.front().effects.clear();
    for(int i=129;i<2049;++i) fx.parameters["band_"+std::to_string(i)]=i==2048 ? 1 : 0;
    s.tracks.front().effects.push_back(fx);
    auto wide=point_fixture::capture(renderer,s);
    if(wide[2048*4+3]!=1.f || wide[2047*4+3]!=.5f ||
       (gpu && renderer.diagnostics().gpu_frames!=before+3))
        throw std::runtime_error("Parameter page growth mismatch");
    fx.parameters.erase("band_9");
    try { standalone_point(fx,*point_effect(fx.service)); }
    catch(const RenderError&) { return; }
    throw std::runtime_error("Sparse audio tail accepted");
}

static std::map<std::string,double> ramp_packet(int mode,int basis) {
    std::map<std::string,double> p={{"ramp_mode",mode}};
    const double at[]{0,.5,1};
    const point_fixture::RGB colors[]{{1,0,0},{0,.8,.1},{0,0,1}};
    for(int i=0;i<3;++i) {
        const auto k="ramp_"+std::to_string(i)+"_";
        p[k+"x"]=at[i]; p[k+"basis"]=i==0 ? basis : 0;
        p[k+"r"]=colors[i][0]; p[k+"g"]=colors[i][1]; p[k+"b"]=colors[i][2];
        p[k+"u"]=.2; p[k+"v"]=.85;
    }
    return p;
}

static void color_ramps(Renderer& renderer,bool gpu) {
    using namespace point_fixture;
    const auto close=[](float a,double b,double eps=2e-5) {
        if(!std::isfinite(a) || std::abs(a-b)>eps)
            throw std::runtime_error("Color Ramp expected "+std::to_string(b)+" got "+std::to_string(a));
    };
    for(int basis=0;basis<3;++basis) {
        auto fx=effect("reamier.gradient_ramp",ramp_packet(0,basis));
        auto rgb=preview_color_ramp(fx,2,{0,.125f,.25f,.499f,.5f,1},false);
        constexpr double t=.25,r=1-t;
        const double q=basis==1 ? 0 : basis==0 ? t : t*(3*r*(r*.2+t*.85)+t*t);
        close(rgb[0][0],1); close(rgb[1][0],1-q); close(rgb[1][1],q*.8); close(rgb[1][2],q*.1);
        close(rgb[4][1],.8); close(rgb[5][2],1);
        if(basis==1) close(rgb[3][0],1);
        const auto reference=preview_color_ramp(fx,2,{.125f},true);
        close(reference[0][0],encode(1-q)); close(reference[0][1],encode(q*.8));
    }
    // Standard D65 red ↔ blue, shorter hue arc through magenta. Retain
    // the negative green rather than clipping it into the working gamut.
    auto hue=ramp_packet(1,0);
    hue["ramp_1_r"]=0; hue["ramp_1_g"]=0; hue["ramp_1_b"]=1;
    auto magenta=preview_color_ramp(effect("reamier.gradient_ramp",hue),2,{.25f},false)[0];
    close(magenta[0],.491764,4e-4); close(magenta[1],-.025644,4e-4); close(magenta[2],.538366,4e-4);
    auto ap1=hue;
    const point_fixture::RGB primaries[]{{.61309740,.07019372,.02061559},{.04737945,.01345240,.86981463}};
    for(int i=0;i<2;++i) {
        const auto prefix="ramp_"+std::to_string(i)+"_";
        for(int c=0;c<3;++c) ap1[prefix+std::string(1,"rgb"[c])]=primaries[i][c];
    }
    const auto m709=preview_color_ramp(effect("reamier.gradient_ramp",hue),2,{.25f},true)[0];
    const auto map1=preview_color_ramp(effect("reamier.gradient_ramp",ap1),4,{.25f},true)[0];
    for(int c=0;c<3;++c) close(m709[c],map1[c],4e-4);
    for(int s=1;s<=4;++s) for(int mode=0;mode<2;++mode)
        for(const char* plugin:{"reamier.gradient_ramp","reamier.radial_ramp","reamier.gradient_map"}) {
            auto scene=source(s);
            auto fx=effect(plugin,ramp_packet(mode,2));
            scene.tracks[0].effects={fx};
            const auto old=renderer.diagnostics().gpu_frames;
            const auto dry=source(s);
            auto result=capture(renderer,scene);
            if(gpu && renderer.diagnostics().gpu_frames!=old+1)
                throw std::runtime_error("Color Ramp used CPU fallback");
            const auto ungraded=capture(renderer,dry);
            std::vector<float> xs;
            const bool map=fx.service=="reamier.gradient_map";
            const bool radial=fx.service=="reamier.radial_ramp";
            auto decode_working=[&](double x) {
                if(s==1) return x<=.04045 ? x/12.92 : std::pow((x+.055)/1.055,2.4);
                if(s==3) return x<.081 ? x/4.5 : std::pow((x+.099)/1.099,1/.45);
                return x;
            };
            auto encode_working=[&](double x) {
                if(s==1) return encode(x);
                if(s==3) return x<.018 ? x*4.5 : 1.099*std::pow(x,.45)-.099;
                return x;
            };
            const point_fixture::RGB luma_weights=s==4 ? point_fixture::RGB{.27222872,.67408177,.05368952}:
                                                       point_fixture::RGB{.2126,.7152,.0722};
            for(int y=0;y<scene.height;++y) for(int x=0;x<scene.width;++x) {
                float t=0;
                if(map) {
                    for(int c=0;c<3;++c) t+=float(luma_weights[c]*decode_working(ungraded[c]/.5));
                } else if(radial)
                    t=float(std::hypot(x+.5-scene.width*.5,y+.5-scene.height*.5)/(scene.height*.5));
                else t=(x+.5f)/scene.width;
                xs.push_back(std::clamp(t,0.f,1.f));
            }
            auto rgb=preview_color_ramp(fx,s,xs,false);
            for(std::size_t n=0;n<rgb.size();++n) {
                for(int c=0;c<3;++c) close(result[4*n+c],.5*(map ? encode_working(rgb[n][c]):rgb[n][c]),8e-5);
                close(result[4*n+3],.5);
            }
        }
    std::cout<<"Color Ramp normalized points, Hold/Bézier, signed OKLCH/ACEScg and shared preview vs 24 renders "
             <<(gpu?"on software Vulkan":"on CPU")<<" without fallback\n";
}

static int gradient_edges(Renderer& renderer,bool gpu) {
    using namespace point_fixture;
    const auto near=[](double actual,double expected,const std::string& where) {
        if(!std::isfinite(actual) || std::abs(actual-expected)>7e-5)
            throw std::runtime_error(where+": expected "+std::to_string(expected)+", read "+std::to_string(actual));
    };
    const point_fixture::RGB stops[]{{.2,.4,.6},{.68,.18,.34},{.82,.62,.12}};
    // Independent seam oracles on a signed quarter-unit lattice. Odd Mirror
    // seams (including -1) give the exact end color, Repeat always restarts.
    constexpr std::array<int,17> repeat{0,1,2,3,0,1,2,3,0,1,2,3,0,1,2,3,0};
    constexpr std::array<int,17> mirror{0,1,2,3,4,3,2,1,0,1,2,3,4,3,2,1,0};
    auto applyEdge=[&](int mode,int y,int x,bool vertical) {
        if(!vertical) {
            const int quarter=x-14; // width=32, scale=1/8, offset=1/64, theta=0.
            if(mode==0) return std::clamp(quarter/4.,0.,1.);
            const auto& expect=mode==1 ? repeat : mirror;
            const auto idx=quarter< -8 ? quarter+16 : quarter>8 ? quarter-16 : quarter;
            return expect[idx+8]/4.;
        }
        // The orthogonal fixture uses a non-dyadic offset to avoid accidental
        // exact seams when a platform's sin/cos approximation is near 90°.
        const double u=.5+((y+.5-13./2)/13.-.031)/.125;
        if(mode==0) return std::clamp(u,0.,1.);
        if(mode==1) return u-std::floor(u);
        const double n=std::floor(u);
        return int(n)%2==0 ? u-n : 1-(u-n);
    };
    const auto run=[&](Scene scene,const Effect& fx) {
        scene.tracks[0].effects={fx};
        const auto before=renderer.diagnostics().gpu_frames;
        auto out=capture(renderer,scene);
        if(gpu && renderer.diagnostics().gpu_frames!=before+1)
            throw std::runtime_error("Gradient Ramp edge sample fell back to CPU: "+renderer.diagnostics().fallback_reason);
        return out;
    };
    int frames=0;
    for(int form=0;form<4;++form) {
        auto fx=effect("reamier.gradient_ramp",{{"scale",.125},{"offset",1./64}});
        if(form==0) {
            for(int c=0;c<3;++c) {
                fx.parameters["start_"+std::string(1,"rgb"[c])]=stops[0][c];
                fx.parameters["end_"+std::string(1,"rgb"[c])]=stops[2][c];
            }
        } else if(form==1) {
            for(int j=0;j<3;++j) {
                const auto k="stop_"+std::to_string(j)+"_";
                fx.parameters[k+"x"]=j*.5;
                for(int c=0;c<3;++c) fx.parameters[k+std::string(1,"rgb"[c])]=stops[j][c];
            }
            fx.parameters["stop_0_outgoing"]=.2;
            fx.parameters["stop_0_incoming"]=.85;
        } else {
            fx.parameters=ramp_packet(form-2,2);
            fx.parameters["scale"]=.125; fx.parameters["offset"]=1./64;
            for(int j=0;j<3;++j) for(int c=0;c<3;++c)
                fx.parameters["ramp_"+std::to_string(j)+"_"+std::string(1,"rgb"[c])]=stops[j][c];
        }
        auto scene=source(); scene.width=32; scene.height=13;
        auto historical=run(scene,fx);
        ++frames;
        for(bool vertical:{false,true}) for(int coverage:{0,1}) for(int mode:{0,1,2}) {
            auto next=fx;
            next.parameters["coverage"]=coverage; next.parameters["edge_mode"]=mode;
            if(vertical) {next.parameters["angle_deg"]=90;next.parameters["offset"]=.031;}
            auto actual=run(scene,next);
            ++frames;
            if(!vertical && !coverage && !mode && actual!=historical)
                throw std::runtime_error("Missing Edges changed default Extend on an old payload");
            const auto packet=standalone_point(next,*point_effect(next.service));
            const std::size_t words=form==0 ? 11 : form==1 ? 29 : 34;
            if(packet.values.size()!=words || int(packet.scalar(10))!=coverage+2*mode ||
               (form==1 && packet.scalar(11)!=0) ||
               (form>=2 && packet.scalar(11)!=1-form))
                throw std::runtime_error("Gradient Ramp stop payload moved when packing Edges");
            if(form>=2) {
                const std::vector<float> probes{0,.25f,.5f,.75f,1};
                if(preview_color_ramp(next,2,probes,true)!=preview_color_ramp(fx,2,probes,true))
                    throw std::runtime_error("Edges/Coverage leaked into the normalized Color Ramp strip");
            }
            std::vector<float> u;
            for(int y=0;y<scene.height;++y) for(int x=0;x<scene.width;++x)
                u.push_back(float(applyEdge(mode,y,x,vertical)));
            const auto rgb=form==3 ? preview_color_ramp(fx,2,u,false) : std::vector<std::array<float,3>>{};
            const double alpha=coverage ? 1. : .5;
            for(std::size_t n=0;n<u.size();++n) {
                const double x=u[n];
                const int lo=form==0 || x<.5 ? 0 : 1;
                const int hi=form==0 ? 2 : lo+1;
                const double t=form==0 ? x : 2*x-lo;
                const double r=1-t;
                const double mix=form==0 || lo!=0 ? t : 3*r*r*t*.2+3*r*t*t*.85+t*t*t;
                const auto where="Gradient Ramp form="+std::to_string(form)+" edges="+std::to_string(mode)+
                    " coverage="+std::to_string(coverage)+" vertical="+std::to_string(vertical)+
                    " pixel="+std::to_string(n);
                for(int c=0;c<3;++c)
                    near(actual[n*4+c],alpha*(form==3 ? rgb[n][c] : stops[lo][c]+(stops[hi][c]-stops[lo][c])*mix),where);
                near(actual[n*4+3],alpha,where+" alpha");
            }
        }
    }
    std::cout<<"Gradient Ramp Edges: "<<frames<<" "<<(gpu?"software Vulkan":"CPU")
        <<" frames, signed seams, orientation, old defaults, unchanged strip and independent coverage\n";
    return frames;
}

static int gradient_directions(Renderer& renderer,bool gpu) {
    using namespace point_fixture;
    const int sizes[][2]{{32,18},{19,19},{18,32}};
    int count=0;
    for(const auto& size:sizes) {
        const double w=size[0],h=size[1];
        for(int sy:{-1,1}) for(int sx:{-1,1}) {
            auto scene=source();
            scene.width=size[0]; scene.height=size[1];
            const double angle=std::atan2(sy*h,sx*w)*180/3.14159265358979323846;
            const auto fx=effect("reamier.gradient_ramp",{{"angle_deg",angle}});
            scene.tracks[0].effects={fx};
            const auto before=renderer.diagnostics().gpu_frames;
            const auto frame=capture(renderer,scene);
            if(gpu && renderer.diagnostics().gpu_frames!=before+1)
                throw std::runtime_error("Gradient Ramp diagonal fell back to CPU: "+renderer.diagnostics().fallback_reason);
            for(int y=0;y<scene.height;++y) for(int x=0;x<scene.width;++x) {
                // A unit axis along the true screen-space opposite-corner
                // vector is proportional to (sx*W, sy*H). Its norm cancels.
                const double expected=.5*(.5+(sx*w*(x+.5-w*.5)+sy*h*(y+.5-h*.5))/(w*w+h*h));
                const auto n=std::size_t(y*scene.width+x)*4;
                for(int c=0;c<4;++c) {
                    const double v=c==3 ? .5 : expected;
                    if(!std::isfinite(frame[n+c]) || std::abs(frame[n+c]-v)>1e-5)
                        throw std::runtime_error("Gradient Ramp did not run between actual composition corners");
                }
            }
            ++count;
        }
    }
    std::cout<<"Gradient Ramp: "<<count<<" actual corner directions on landscape, square and portrait "
             <<(gpu?"software Vulkan":"CPU")<<" frames\n";
    return count;
}

static int parity() {
    RendererOptions options;
    options.backend=RenderBackend::gpu;
    options.software_only=true;
    options.allow_software_vulkan=true;
    options.tile_rows=4;
    Renderer pointRenderer(options);
    auto require=[](bool ok,const std::string& message) {
        if(!ok) throw std::runtime_error(message);
    };
    // Use a patterned non-uniform input so identity or missing passes
    // cannot hide behind a solid. Reject fallback even on the last pass.
    Renderer catalogReference;
    for(const auto& spec:point_effects) {
        if((int(spec.id)<20 || int(spec.id)>168) && spec.id!=PointId::cloner) continue;
        auto s=point_fixture::source();
        auto background=point_fixture::effect("reamier.four_color_gradient");
        background.id="pattern";
        auto fx=point_fixture::effect(spec.service);
        if(spec.id==PointId::surface_lighting || spec.id==PointId::texturize ||
           spec.id==PointId::displacement_map) fx.parameters["map_track"]=1;
        s.tracks.front().effects={background,fx};
        const auto expected=point_fixture::capture(catalogReference,s);
        const auto before=pointRenderer.diagnostics().gpu_frames;
        const auto actual=point_fixture::capture(pointRenderer,s);
        require(pointRenderer.diagnostics().gpu_frames==before+1,
                fx.service+" used fallback: "+pointRenderer.diagnostics().fallback_reason);
        for(std::size_t i=0;i<expected.size();++i) {
            require(std::isfinite(expected[i]) && std::isfinite(actual[i]) &&
                    std::abs(actual[i]-expected[i])<.002f,
                    fx.service+" CPU/Vulkan mismatch at channel "+std::to_string(i)+
                    " CPU "+std::to_string(expected[i])+" Vulkan "+std::to_string(actual[i]));
        }
    }
    auto frames=pointRenderer.diagnostics().gpu_frames;
    std::cout<<frames<<" catalog frames on "<<pointRenderer.diagnostics().vk_renderer<<"\n";
    variable_payload(pointRenderer,true);
    fixed_rgb(pointRenderer,true);
    hdr_fixed_colors(pointRenderer,true);
    tone_curves(pointRenderer,true);
    tone_channels(pointRenderer,true);
    tone_alpha(pointRenderer,true);
    color_ramps(pointRenderer,true);
    if(gradient_edges(pointRenderer,true)!=52 || gradient_directions(pointRenderer,true)!=12) return 1;
    return frames!=150;
}

int main(int argc,char** argv) {
    if(argc==2 && std::string_view(argv[1])=="--gradient-edges-cpu") {
        Renderer r;
        return gradient_edges(r,false)!=52 || gradient_directions(r,false)!=12;
    }
    if(argc==2 && std::string_view(argv[1])=="--gradient-edges-software-vulkan") {
        RendererOptions o;
        o.backend=RenderBackend::gpu;
        o.software_only=true;
        o.allow_software_vulkan=true;
        o.tile_rows=4;
        Renderer r(o);
        return gradient_edges(r,true)!=52 || gradient_directions(r,true)!=12;
    }
    if(argc==2 && std::string_view(argv[1])=="--software-vulkan") return parity();
    if(argc!=1) return 2;
    cloner_samples();
    bool fused=false;
    auto xf=point_fixture::effect("reamier.transform",{{"translate_y",4}});
    auto gain=point_fixture::effect("reamier.brightness",{{"gain",.25}});
    plan_effects({xf,gain},.5,false,[&](const Constants& k) {
        fused=uses_parameter_stream(k.operation) && k.values.size()==10 &&
              k.scalar(5)==4 && k.scalar(8)==.25f && k.scalar(9)==.5f;
    },[](const Effect&){});
    if(!fused) throw std::runtime_error("Missing affine/gain parameter stream");
    Renderer cpu;
    hdr_fixed_colors(cpu,false);
    variable_payload(cpu,false);
    RendererOptions fixedOptions;
    fixedOptions.backend=RenderBackend::cpu;
    Renderer fixedCpu(fixedOptions);
    fixed_rgb(fixedCpu,false);
    tone_curves(cpu,false);
    tone_channels(cpu,false);
    tone_alpha(cpu,false);
    color_ramps(cpu,false);
    if(gradient_edges(cpu,false)!=52 || gradient_directions(cpu,false)!=12) return 1;
    Pixels image;
    for(int i=0;i<width*height;++i) {
        float a=i%9==0 ? 0.f : (i%11==0 ? .8f : .5f);
        image.push_back({a*(i%17)/13.f,a*(i%11)/10.f,a*(i%7)/8.f,a});
    }
    temporal_reference(image);
    // Independent samples in a linear working space.
    auto sample=[](const char* name,Pixel rgba,std::map<std::string,double> args={}) {
        auto fx=point_fixture::effect(name,args);
        auto k=standalone_point(fx,*point_effect(name));
        return draw(k,Pixels(width*height,rgba),height)[0];
    };
    const Pixel quarter{.125f,.125f,.125f,.5f};
    const std::map<std::string,double> stops={{"stop_0_x",0},{"stop_0_r",0},{"stop_0_g",0},{"stop_0_b",0},
        {"stop_1_x",.25},{"stop_1_r",1},{"stop_1_g",0},{"stop_1_b",.5},
        {"stop_2_x",1},{"stop_2_r",1},{"stop_2_g",1},{"stop_2_b",1}};
    for(auto effect:{"reamier.curves","reamier.gradient_map"})
        if(!same(sample(effect,quarter,stops),Pixel{.5f,0,.25f,.5f}))
            throw std::runtime_error("Variable RGB stops");
    auto smooth=stops;
    smooth["stop_0_outgoing"]=0;
    smooth["stop_0_incoming"]=1;
    smooth["stop_1_x"]=.5;
    const Pixel eighth{.0625f,.0625f,.0625f,.5f};
    if(!same(sample("reamier.curves",eighth),Pixel{.03375f,.03375f,.03375f,.5f}) ||
       !same(sample("reamier.curves",{-.1f,.625f,.125f,.5f}),Pixel{-.1f,.625f,.075f,.5f}) ||
       !same(sample("reamier.curves",eighth,{{"mix",0}}),eighth))
        throw std::runtime_error("Smooth fixed curve, out-of-range passthrough or Mix=0");
    // Tight, unevenly spaced stops with different directions per channel.
    std::map<std::string,double> variable={{"stop_0_x",0},{"stop_0_r",0},{"stop_0_g",1},{"stop_0_b",.2},{"stop_0_auto",1},
        {"stop_1_x",.125},{"stop_1_r",.9},{"stop_1_g",.3},{"stop_1_b",.2},{"stop_1_auto",1},
        {"stop_2_x",1},{"stop_2_r",.4},{"stop_2_g",.6},{"stop_2_b",.9}};
    if(!same(sample("reamier.curves",Pixel{.03125f,.03125f,.03125f,.5f},variable),
             Pixel{.28125f,.28125f,.1f,.5f}))
        throw std::runtime_error("Auto turns must flatten, stay between knots and preserve flat spans");
    for(int invalid=0;invalid<4;++invalid) {
        auto args=variable;
        if(invalid==0) args["stop_2_auto"]=1;
        if(invalid==1) args["stop_1_auto"]=.5;
        if(invalid==2) args["stop_0_outgoing"]=0;
        bool rejected=false;
        try { standalone_point(point_fixture::effect(invalid==3?"reamier.gradient_map":"reamier.curves",args),
                               *point_effect(invalid==3?"reamier.gradient_map":"reamier.curves")); }
        catch(const RenderError&) { rejected=true; }
        if(!rejected) throw std::runtime_error("Invalid Auto stop payload accepted");
    }
    if(!same(sample("reamier.curves",eighth,smooth),Pixel{.078125f,0,.0390625f,.5f}))
        throw std::runtime_error("Cubic stop interpolation");
    if(!same(sample("reamier.curves",quarter),Pixel{.075f,.075f,.075f,.5f}) ||
       !same(sample("reamier.chroma_key",{0,.5f,0,.5f}),Pixel{0,0,0,0}) ||
       !same(sample("reamier.luma_to_alpha",quarter),Pixel{.03125f,.03125f,.03125f,.125f}) ||
       !same(sample("reamier.alpha_convert",quarter,{{"premultiply",0}}),Pixel{.25f,.25f,.25f,.5f}))
        throw std::runtime_error("Independent color and matte samples");
    const Pixel alphaSource{.4f,.2f,.1f,.5f}, transparent{0.f,0.f,0.f,0.f};
    const auto identityAlpha=sample("reamier.curves",alphaSource,alpha_packet());
    const auto identityClear=sample("reamier.curves",transparent,alpha_packet());
    if(identityAlpha.x!=alphaSource.x || identityAlpha.y!=alphaSource.y || identityAlpha.z!=alphaSource.z ||
       identityAlpha.w!=alphaSource.w || !same(identityClear,transparent))
        throw std::runtime_error("Identity Alpha must preserve input and transparent black");
    auto premul=alpha_packet(0,.5);
    premul["tone_1_1_y"]=0;
    premul["mix"]=.25;
    auto raised=alpha_packet(.4,1);
    raised["tone_0_0_y"]=.2;
    if(!same(sample("reamier.curves",alphaSource,alpha_packet(0,.5)),Pixel{.2f,.1f,.05f,.25f}) ||
       !same(sample("reamier.curves",alphaSource,alpha_packet(.4,1)),Pixel{.56f,.28f,.14f,.7f}) ||
       !same(sample("reamier.curves",alphaSource,alpha_packet(0,0)),transparent) ||
       !same(sample("reamier.curves",alphaSource,premul),Pixel{.3f,.175f,.0875f,.4375f}) ||
       !same(sample("reamier.curves",transparent,raised),Pixel{0,0,0,.4f}))
        throw std::runtime_error("Alpha Curves scalar premultiplied oracle");
    raised["mix"]=0;
    if(!same(sample("reamier.curves",transparent,raised),transparent))
        throw std::runtime_error("Alpha Curves Mix=0 must not raise alpha");
    auto broken=alpha_packet();
    broken.erase("tone_4_1_y");
    bool alphaRejected=false;
    try { standalone_point(point_fixture::effect("reamier.curves",broken),*point_effect("reamier.curves")); }
    catch(const RenderError&) { alphaRejected=true; }
    if(!alphaRejected) throw std::runtime_error("Incomplete Alpha curve accepted");
    auto channels=tone_packet();
    if(!same(sample("reamier.curves",Pixel{-.125f,.625f,.125f,.5f},channels),
             Pixel{-.125f,.625f,.125f,.5f}))
        throw std::runtime_error("New Curves identity clipped HDR/headroom");
    // Intentional solarization in red, zero tangent at the peak and RGB isolation.
    channels["tone_1_1_x"]=.25; channels["tone_1_1_y"]=1;
    channels["tone_1_2_x"]=1; channels["tone_1_2_y"]=0;
    if(!same(sample("reamier.curves",Pixel{.125f,.25f,.125f,.5f},channels),Pixel{.5f,.25f,.125f,.5f}))
        throw std::runtime_error("Intentional nonmonotone channel peak or independent position lost");
    const auto monotone=[&](float from,float to,bool descending) {
        float previous=descending?1:-1;
        for(int i=0;i<=32;++i) {
            const auto x=from+(to-from)*i/32;
            const auto result=sample("reamier.curves",Pixel{x*.5f,.25f,.125f,.5f},channels);
            if(!(0<=result.x && result.x<=.5f && (descending?previous>=result.x:previous<=result.x)))
                throw std::runtime_error("Tonal segment escaped its endpoints or reversed");
            previous=result.x;
        }
    };
    monotone(0,.25f,false);
    monotone(.25f,1,true);
    for(int invalid=0;invalid<4;++invalid) {
        auto args=channels;
        if(invalid==0) args.erase("tone_1_0_y");
        if(invalid==1) args["tone_1_1_x"]=1;
        if(invalid==2) args["stop_0_x"]=0;
        if(invalid==3) args["tone_mode"]=0;
        bool rejected=false;
        try { standalone_point(point_fixture::effect("reamier.curves",args),*point_effect("reamier.curves")); }
        catch(const RenderError&) { rejected=true; }
        if(!rejected) throw std::runtime_error("Invalid independent Curves payload accepted");
    }
    int count=0;
    for(const auto& spec:point_effects) {
        if((int(spec.id)<20 || int(spec.id)>168) && spec.id!=PointId::cloner) continue;
        ++count;
        for(int mode=0;mode<3;++mode) {
            Effect fx{spec.service,spec.service,true,{},{}};
            if(mode) for(int j=0;j<spec.count;++j) {
                const auto& p=spec.parameters[j];
                fx.parameters[p.key]=mode==1 ? p.low : p.high;
            }
            auto k=standalone_point(fx,spec);
            auto full=draw(k,image,height), strips=draw(k,image,4);
            bool changed=false;
            for(std::size_t i=0;i<image.size();++i) {
                if(!same(full[i],strips[i]) || (!spec.spatial && full[i].w!=image[i].w))
                    throw std::runtime_error(fx.service+" strip, finite or alpha mismatch");
                changed |= !same(full[i],image[i]);
            }
            if(spec.id>=PointId::gradient_wipe && spec.id<=PointId::lens_reveal) {
                if(mode==1 && !same(full[1],image[1])) throw std::runtime_error(fx.service+" start");
                if(mode==2 && !same(full[1],image[1])) throw std::runtime_error(fx.service+" end");
            }
            if(!mode && !changed) throw std::runtime_error(fx.service+" inactive");
            if(!mode && spec.id==PointId::fill && !same(full[1],Pixel{.5f,0,0,.5f}))
                throw std::runtime_error("fill premultiplication");
            if(!mode && spec.id==PointId::mirror && !same(full[width-1],image[0]))
                throw std::runtime_error("mirror reflection");
        }
    }
    std::cout<<count<<" effects tested at defaults and both limits\n";
    return count!=150;
}
