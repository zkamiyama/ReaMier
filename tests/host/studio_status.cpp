// SPDX-License-Identifier: GPL-3.0-or-later
#include "studio_status.hpp"
#include <stdexcept>
#include <iostream>

using namespace reamier::studio_status;
static void check(bool ok,const char* message){
    if(!ok)throw std::runtime_error(message);
}
static bool contains(const std::string& text,std::string_view clue){return text.find(clue)!=std::string::npos;}

int main() try {
    unsigned cases=0;
    for(std::string kind; std::cin>>kind; ++cases){
        bool a=false,b=false,c=false,d=false;
        int expected=0;
        if(kind=="status") {
            std::cin>>a>>b>>c>>d>>expected;
            check(static_cast<int>(source_state(a,b,c,d))==expected,"media state");
        } else if(kind=="frame") {
            std::cin>>a>>b>>c>>expected;
            check(has_frame(a,b,c)==bool(expected),"recorded worker frame");
        } else if(kind=="backend") {
            std::cin>>a>>expected;
            check(changes_backend(a?1:0,1)==bool(expected),"same-backend action took effect");
        } else throw std::runtime_error("Unknown proof case");
    }
    check(cases==26,"Missing proof cases");
    Readback state;
    state.backend="auto";
    state.last_backend="cpu"; // default enum is not evidence of a frame.
    check(contains(message(View::overview,state),"No project snapshot"),"unknown was shown as readied");
    check(!contains(message(View::sources,state),"0 / 0"),"unknown media got an invented count");
    check(contains(message(View::rendering,state),"No frame recorded") && !contains(message(View::rendering,state),"Last frame: cpu"),"unmeasured frame reported");
    state.has_snapshot=true;
    check(contains(message(View::overview,state),"No tracked media sources"),"empty vs ready confused");
    state.sources={3,2,1,1,1};
    state.render_wait=RenderWait::other_project;
    state.last_error="Render failure from the current project";
    state.idle_preview="Waiting for processing headroom";
    check(contains(message(View::rendering,state),"Idle RAM preview: "+state.idle_preview),
          "Idle blocker missing from render status");
    state.preparation_error="Toolchain unavailable";
    state.source_errors={"C:\\assets\\broken.mov\nruntime details"};
    const auto overview=message(View::overview,state);
    const auto sources=message(View::sources,state);
    check(contains(overview,"Sources need attention") && !contains(overview,"All tracked sources are ready"),"combined ready and failed");
    check(contains(sources,"Ready: 3 / 8") && contains(sources,"Preparing: 2") &&
          contains(sources,"Missing: 1") && contains(sources,"Failed: 1") && contains(sources,"Unsupported: 1"),"nonexclusive source counts");
    check(!contains(overview,"C:\\assets") && !contains(sources,"\nruntime details"),"details leaked into overview or inserted unintended row");
    check(contains(message(View::rendering,state),"different project"),"other tab's render was implied to be current");
    check(contains(message(View::environment,state),"Toolchain unavailable"),"missing environment details");
    state.sources={0,1,0,0,0};
    check(contains(message(View::overview,state),"Preparation in progress"),"preparing mislabeled");
    state.sources={1,0,0,0,0};
    state.cpu_frames=2;state.last_backend="cpu";
    state.render_wait=RenderWait::this_project;
    const auto render=message(View::rendering,state);
    check(contains(message(View::overview,state),"All tracked sources are ready") && contains(render,"Last frame: cpu") &&
          contains(render,"current project"),"ready sources and recorded frame were not isolated");
    auto clipped=one_line(std::string(258,'a')+"日本語",260);
    check(clipped.size()<264 && !contains(clipped,"日"),"truncated multibyte character");
    for(int j=0;j<20;++j)state.source_errors.push_back("detail "+std::to_string(j));
    check(contains(message(View::sources,state),"Use Full diagnostics"),"compact view overflow has no fallback");
    std::cout<<"Studio status: 26 Lean/C++ routing cases and actual report wording passed\n";
    return 0;
} catch(const std::exception& e) {
    std::cerr<<e.what()<<'\n';return 1;
}
