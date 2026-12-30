// SPDX-License-Identifier: GPL-3.0-or-later
#include "viewer_scope.hpp"
#include <iostream>
#include <stdexcept>

using namespace reamier;
using namespace reamier::host;
using rv::scoped_view;
static void check(bool ok) {
    if(!ok) throw std::runtime_error("composition Viewer isolation failed");
}

int main() {
    for(int bits=0;bits<16;++bits) {
        const int expected=(bits&1)==0 || (bits&2) ? 0 : (bits&12)==12 ? 1 : 2;
        check(rv::composition_view::decision(bits&1,bits&2,bits&4,bits&8)==expected);
    }
    auto root=std::make_shared<PreparedProject>();
    root->revision=9;
    root->timeline_end=40;
    root->scene.working[""]={1,1};
    root->scene.working["A"]={2,3};
    auto& track=root->scene.tracks.emplace_back();
    for(const auto& owner:{"","A","B"}) {
        auto& clip=track.clips.emplace_back();
        clip.id=std::string("clip")+owner;
        clip.owner=owner;
        clip.range={Time{},Time{clip.owner.empty()?40:clip.owner=="A"?7:13}};
        clip.kind=clip.owner=="A"?LayerKind::composition:LayerKind::solid;
        if(clip.owner=="A")clip.source_id="B";
    }
    auto samples=std::make_shared<const std::vector<double>>(1000,1.);
    root->automation.push_back({"fx","value",0,samples});
    auto top=std::make_shared<source_loading::Job>();
    auto child=std::make_shared<source_loading::Job>();
    top->stage=source_loading::Stage::ready;
    child->stage=source_loading::Stage::failed;
    root->viewer_sources={{{Time{},Time{8}},top,{}},{{Time{},Time{8}},child,"A"}};
    auto status=[](const auto& p) {
        return source_loading::at(p->viewer_sources,Time{1},source_loading::Clock::now(),p->scene.bake_owner);
    };
    check(!scoped_view(nullptr,"A"));
    check(scoped_view(root,"")==root);
    auto a=scoped_view(root,"A");
    check(a && a!=root && a->revision==root->revision && a->timeline_end==7);
    check(a->scene.bake_owner=="A" && a->scene.viewed_source=="A");
    check(a->scene.profile(a->scene.bake_owner).space==3);
    check(a->automation.front().values==samples);
    check(status(root)->stage==source_loading::Stage::ready);
    check(status(a)->stage==source_loading::Stage::failed);
    // A directly renders its own composition reference. Retain B for recursion.
    check(scoped_track(a->scene.tracks.front(),a->scene.bake_owner).clips.at(0).source_id=="B");
    check(scoped_track(a->scene.tracks.front(),"B").clips.at(0).id=="clipB");
    for(int i=0;i<100;++i)check(scoped_view(root,"A")==a);
    std::weak_ptr<const PreparedProject> expired=a;
    a.reset();
    check(!expired.expired());
    auto b=scoped_view(root,"B");
    check(expired.expired() && b->scene.bake_owner=="B" && !status(b) && b->timeline_end==13);
    // Same revision and source ID do not imply the same document after Undo/reload.
    auto replacement=std::make_shared<PreparedProject>(*root);
    replacement->scene.tracks[0].clips.back().id="new";
    auto changed=scoped_view(replacement,"B");
    check(changed!=b && changed->scene.tracks[0].clips.back().id=="new");
    check(b->scene.tracks[0].clips.back().id=="clipB");
    expired=changed;
    changed.reset();
    check(scoped_view(root,"")==root && expired.expired());
    expired=scoped_view(root,"A");
    check(!expired.expired() && !scoped_view(nullptr,"") && expired.expired());
    check(root->scene.bake_owner.empty() && root->scene.viewed_source.empty() &&
          root->scene.profile("").space==1 && root->timeline_end==40);
    std::cout<<"Viewer composition selection, immutable Root, nested references, loading and cache reuse passed\n";
}
