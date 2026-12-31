#include "video_stack.hpp"
#include <cassert>
int main() {
    assert(video::can_ease(true,true,false,{.25,-.5,.75,1.5}));
    assert(!video::can_ease(true,true,false,{.25,-.5,1.1,1.5}));
    const auto eased=video::parse("RM1 E fx reamier.opacity 1 P value 0 - 3 1 0 3 1 5 0 Z value 1 .25 0 .75 0");
    const auto& segment=eased.front().params.at("value");
    assert(std::abs(segment.eval(2)-.125)<1e-7 && segment.eval(2,true)==0);
    assert(segment.eval(1)==0 && segment.eval(3)==1 && segment.eval(4)==.5);
    assert(std::abs(video::parse(video::shifted(eased,2))[0].params.at("value").eval(0)-.125)<1e-7);
    for(auto invalid:{" Z v 2 0 0 1 1"," Z v 1 -1 0 1 1"," Z v 1 0 0 1 17",
                      " Z v 1 0 0 1 1 Z v 1 0 0 1 1"," Z unknown 1 0 0 1 1"}) {
        try { video::parse(std::string("RM1 E e f 1 P v 0 - 2 1 0 2 1")+invalid); return 1; }
        catch(const std::runtime_error&) {}
    }
    const auto oldHold=video::parse("RM1 E a reamier.frame_hold 1 P step 2 - 0 P frame 6 - 0 P mix .5 - 0");
    assert(oldHold[0].params.size()==2 && oldHold[0].params.at("frame").base==6);
    // V is appended after its P numeric keys; only verified vector owners opt in.
    {
        const auto noMarker=video::parse("RM1 E a reamier.checkerboard 1 P dark_r .125 {old} 0");
        const auto current=video::parse("RM1 E a reamier.checkerboard 1 P dark_r .125 {new} 0 V dark_r 0 1");
        const auto& a=noMarker[0].params.at("dark_r");
        const auto& b=current[0].params.at("dark_r");
        assert(!video::vector_binding(true,a.vector_range,0,1));
        assert(video::vector_binding(false,a.vector_range,-16384,16384));
        assert(video::vector_binding(true,b.vector_range,0,1));
        assert(!video::vector_binding(true,b.vector_range,-65504,65504));
        const auto copied=video::parse(video::shifted(current,2));
        assert(copied[0].params.at("dark_r").vector_range==b.vector_range);
        for(auto invalid:{"RM1 E a reamier.checkerboard 1 V dark_r 0 1",
                          "RM1 E a reamier.checkerboard 1 P dark_r 0 - 0 V dark_r 0 1",
                          "RM1 E a reamier.checkerboard 1 P dark_r 0 b 0 V dark_r 0 1 V dark_r 0 1",
                          "RM1 E a reamier.checkerboard 1 P dark_r 0 b 0 V dark_r 1 0",
                          "RM1 E a reamier.checkerboard 1 P dark_r 0 b 1 0 .25 V dark_r 0 1"}) {
            bool rejected=false;
            try {video::parse(invalid);}catch(const std::runtime_error&){rejected=true;}
            assert(rejected);
        }
    }

    static_assert(video::remap_binding(true,true,true));
    static_assert(!video::remap_binding(true,true,false));
    assert(video::split_control("old",{{"old","new"},{"new","next"}})=="new");
    assert(video::split_control("missing",{{"old","new"}})=="missing");
    auto s=video::parse("RM1 E guid plugin 1 P gain 1 - 2 0 1 2 3");
    auto& c=s.at(0).params.at("gain");
    assert(c.eval(-1)==1 && c.eval(1)==2 && c.eval(3)==3);
    assert(c.eval(1,true)==1 && c.eval(2,true)==3);
    auto m=video::parse("RM1 E a b 1 P map_track 1 - 0 R chosen");
    assert(video::parse(video::shifted(m,3))[0].params.at("map_track").target=="chosen");
    assert(video::slot({"new","chosen"},"chosen")==2);
    assert(!video::slot({"new"},"chosen"));
    assert(!video::slot({"chosen","chosen"},"chosen"));
    auto ramp=video::parse("RM1 E a b 1 K u 0 0 0 0 Q 0 1000000 K v 1000000 1 1 1");
    assert(video::parse(video::shifted(ramp,2))[0].stops[1].id=="v");
    assert(video::parse(video::shifted(ramp,2))[0].stops[0].incoming==1000000);
    const std::string curve="RM1 E a reamier.curves 1 K p 0 0 0 0 J K q 1000000 1 1 1";
    const auto auto_curve=video::parse(curve);
    assert(auto_curve[0].stops[0].automatic && !auto_curve[0].stops[1].automatic);
    assert(video::shifted(auto_curve,0)==curve);
    auto timed_curve=video::parse("RM1 E a reamier.curves 1 T 2 K~p~0~0~0~0~J~K~q~1000000~1~1~1");
    assert(video::parse(video::shifted(timed_curve,1))[0].frames.at(1).stops[0].automatic);
    for(const auto& bad:{curve+" J",std::string("RM1 E a reamier.gradient_map 1 K p 0 0 0 0 J K q 1000000 1 1 1"),
                        std::string("RM1 E a reamier.curves 1 K p 0 0 0 0 J Q 0 1000000 K q 1000000 1 1 1")}) {
        try { video::parse(bad); return 1; } catch(const std::runtime_error&) {}
    }
    const std::string tone="C 0 m0 0 0 C 0 m1 1000000 1 C 1 r0 0 0 C 1 r1 250000 0.5 C 1 r2 1000000 1 C 2 g0 0 0 C 2 g1 1000000 1 C 3 b0 0 0 C 3 b1 1000000 1";
    const auto all=video::parse("RM1 E tone reamier.curves 1 "+tone);
    assert(all[0].has_tones() && all[0].tones[1][1].x==250000 && all[0].tones[2].size()==2);
    assert(video::shifted(all,0)=="RM1 E tone reamier.curves 1 "+tone);
    assert(all[0].tones[4].empty()); // Optional alpha: no write or migration for existing RGB data.
    const std::string alpha=" C 4 a0 0 0 C 4 a1 250000 0.5 C 4 a2 1000000 1";
    auto alphaStack=video::parse("RM1 E tone reamier.curves 1 "+tone+alpha);
    assert(alphaStack[0].tones[4][1].id=="a1" && alphaStack[0].tones[2].size()==2);
    assert(video::shifted(alphaStack,0)=="RM1 E tone reamier.curves 1 "+tone+alpha);
    for(const auto& bad:{std::string(" C 4 a0 0 0"),std::string(" C 5 bad 0 0 C 5 bad1 1000000 1"),
                         std::string(" C 4 m0 0 0 C 4 a1 1000000 1")}) {
        try { video::parse("RM1 E tone reamier.curves 1 "+tone+bad); return 1; } catch(const std::runtime_error&) {}
    }
    auto shape=tone+alpha;
    std::replace(shape.begin(),shape.end(),' ','~');
    const auto with_tone_key=video::parse("RM1 E tone reamier.curves 1 T 2 "+shape);
    assert(video::parse(video::shifted(with_tone_key,1))[0].frames.at(1).tones[1][1].id=="r1");
    assert(video::parse(video::shifted(with_tone_key,1))[0].frames.at(1).tones[4][1].id=="a1");
    for(const auto& bad:{"RM1 E tone reamier.curves 1 C 0 a 0 0 C 0 b 1000000 1",
                        "RM1 E tone reamier.gradient_map 1 C 0 a 0 0",
                        "RM1 E tone reamier.curves 1 C 4 a 0 0"}) {
        try { video::parse(bad); return 1; } catch(const std::runtime_error&) {}
    }
    const std::string head="RM1 E e reamier.gradient_ramp 1 I 1";
    const std::string first=" B a 0 0 0 0 0 333333 666667 0 0";
    const std::string interior=" B b 300000 1 0 0 2 0 1000000 2 0 300000 3 400000 2 1 0 0.1 0.3 4 0.6 0.7 0.9";
    const std::string next=" B c 600000 0 1 0 1 333333 666667 2 -1 650000 4 450000 0";
    const std::string last=" B d 1000000 1 1 1 0 333333 666667 0 0";
    auto modern=video::parse(head+first+interior+next+last);
    const auto& mx=modern[0].color_ramp;
    assert(mx.mode==1 && mx.points.size()==4 && mx.points[1].id=="b" && mx.points[1].u==0);
    assert(video::ramp::times(mx)==std::set<double>({-1,0,1,3,4}));
    const auto& middle=mx.points[1];
    assert(std::abs(video::ramp::position(middle,2)-366666.66666666667)<1e-8);
    assert(std::abs(video::ramp::color(middle,2)[0]-.2)<1e-12);
    auto shifted=video::parse(video::shifted(modern,1.25));
    const auto& split=shifted[0].color_ramp.points[1];
    assert(split.id==middle.id && split.basis==middle.basis &&
           split.positions.count(1.75) && split.colors.count(-.25));
    assert(video::ramp::position(split,.75)==video::ramp::position(middle,2));
    assert(video::ramp::color(split,.75)==video::ramp::color(middle,2));
    for(const auto& bad:{head+first+interior+next+last+" K legacy 0 0 0 0",
                         head+first+interior+next+last+" T 2 K~a~0~0~0~0",
                         head+first+first+last,head+first,
                         std::string("RM1 E e reamier.curves 1 I 0")+first+last,
                         head+first+" B b 300000 1 0 0 0 0 0 2 0 300000 3 700000 0"+next+last,
                         head+first+" B b 300000 1 0 0 0 0 0 2 0 300000 0 400000 0"+last,
                         head+first+" B b 300000 1 0 0 0 0 0 1 0 300000 1 0 -1 0 0"+last,
                         head+first+" B b 300000 1 0 0 0 0 0 65"+last}) {
        try { video::parse(bad); return 1; } catch(const std::runtime_error&) {}
    }
    auto too_large=mx;
    for(int j=0;j<63;++j)
        for(int i=0;i<4;++i) too_large.points[i].colors[100+63*i+j]={0,0,0};
    assert(too_large.points[1].colors.size()==65 && !video::ramp::valid(too_large));
    auto mesh=video::parse("RM1 E a b 1 M 2 2 2 0 0 0 0 0 0 1 -1");
    assert(video::parse(video::shifted(mesh,2))[0].grid.at(7)==-1);
    assert(video::grid_words(64,64,3)==12288 && !video::grid_words(65,2,2));
    auto life=video::parse("RM1 E a b 1 L a 0 0 0 0 0 1 L b 1000000 1 1 1 1 0");
    assert(video::parse(video::shifted(life,2))[0].stops[1].opacity==0);
    auto timed=video::parse("RM1 E a b 1 W 3 1 0 0.5");
    assert(video::parse(video::shifted(timed,2))[0].weights[2]==.5);
    auto stages=video::parse("RM1 E a b 1 E c d 1 U a");
    assert(video::parse(video::shifted(stages,2))[1].upstream=="a");
    auto audio=video::parse("RM1 E a b 1 A guid 128");
    assert(video::parse(video::shifted(audio,2))[0].bands==128);
    auto wipe=video::parse("RM1 E a b 1 P map_track 1 - 0 R dst P gradient_track 2 - 0 G map");
    assert(video::parse(video::shifted(wipe,0))[0].params.at("gradient_track").target=="map");
    auto ghosts=video::parse("RM1 E a b 1 F one -1 0.1 0.5 0 1 0");
    assert(video::parse(video::shifted(ghosts,1))[0].ghosts[0].axis==-1);
    auto external=video::parse("RM1 E fx a 1 U @node:track|stage");
    assert(video::parse(video::shifted(external,3))[0].upstream=="@node:track|stage");
    auto text=video::parse("RM1 E a b 1 H 2 1 41 42 00ff");
    assert(video::parse(video::shifted(text,1))[0].maskHex=="00ff");
    auto path=video::parse("RM1 E a b 1 D x 0 0 0 0 0 1 D y 1 0 0 1 0 0 D z 1 1 0 0 0 0");
    assert(video::parse(video::shifted(path,1))[0].path[1].components[3]==1);
    auto shapes=video::parse("RM1 E a b 1 T 2 W~2~1~0 T 3 W~2~0~1");
    assert(video::parse(video::shifted(shapes,1))[0].frames.at(1).weights[0]==1);
    auto right=video::parse(video::shifted(s,1));
    assert(right.at(0).params.at("gain").eval(0)==2);
    for(auto bad:{"RM2","RM1 E a b 1 E a c 0","RM1 E a b 1 P v 1 - 2 1 0 1 1",
                  "RM1 E a b 1 P v 1 - 1 0","RM1 E a b 1 P v nan - 0"}) {
        try { video::parse(bad); return 1; } catch(const std::runtime_error&) {}
    }
}
