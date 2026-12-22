// SPDX-License-Identifier: GPL-3.0-or-later
#include "release_policy.hpp"
#include <cassert>
#include <functional>
#include <iostream>
using namespace reamier::update;
int main() {
    const auto older=version("0.9.2",false),newer=version("v0.10.0",true);
    assert(older && newer && *newer>*older);
    for(const auto* s:{"","v000.1.2","1.1.2","v-1.1.2","v1.1.2-rc.1","v1.1.2+foo","v1.1.2/../","v9999999.1.2","v1.1.2."})
        assert(!version(s,true));
    const auto hash="sha256:"+std::string(64,'a');
    assert(digest(hash)->front()==0xaa && !digest(hash+"0") && !digest("sha256:"+std::string(64,'z')));
    assert(download_redirect("https://release-assets.githubusercontent.com/asset?x=y"));
    assert(download_redirect("https://objects.githubusercontent.com/asset"));
    for(const auto* url:{"https://release-assets.githubusercontent.com.evil.test/a",
            "https://release-assets.githubusercontent.com@evil.test/a","https://release-assets.githubusercontent.com:443/a",
            "https://release-assets.githubusercontent.com\\@evil.test/a",
            "http://release-assets.githubusercontent.com/a","https://github.com/other/a",
            "https://release-assets.githubusercontent.com/a#x","https://release-assets.githubusercontent.com",
            "https://release-assets.githubusercontent.com/a\r\n"})
        assert(!download_redirect(url));
    const auto asset=nlohmann::json{{"name",asset_name},{"state","uploaded"},
        {"browser_download_url",asset_url(*newer)},{"digest",hash},{"size",1024U}};
    const auto release=nlohmann::json{{"tag_name","v0.10.0"},{"draft",false},{"prerelease",false},
        {"assets",nlohmann::json::array({asset})}};
    const auto valid=parse_offer(release.dump(),*older);
    assert(valid && valid->size==1024 && valid->hash==*digest(hash));
    assert(!parse_offer(release.dump(),*newer));
    assert(!parse_offer(release.dump(),*version("0.11.0",false)));
    const auto fails=[&](std::function<void(nlohmann::json&)> mut) {
        auto j=release; mut(j);
        try { parse_offer(j.dump(),*older); assert(false); } catch(const std::exception&) {}
    };
    fails([](auto& j){j["draft"]=true;});
    fails([](auto& j){j["prerelease"]=true;});
    fails([](auto& j){j["assets"][0].erase("digest");});
    fails([](auto& j){j["assets"][0]["size"]=-1;});
    fails([](auto& j){j["assets"][0]["size"]=max_asset+1;});
    fails([](auto& j){j["assets"][0]["browser_download_url"]="https://github.com/other/release.exe";});
    fails([](auto& j){j["assets"].push_back(j["assets"][0]);});
    fails([](auto& j){j["assets"][0]["name"]="other.exe";});
    fails([](auto& j){j["assets"][0]["state"]="open";});
    assert(!permit_launch(false,true,true));
    assert(!permit_launch(true,false,true));
    assert(!permit_launch(true,true,false));
    assert(permit_launch(true,true,true));
    std::cout<<"Release/update trust cases passed\n";
}
