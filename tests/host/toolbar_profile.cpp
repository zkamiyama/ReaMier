// SPDX-License-Identifier: GPL-3.0-or-later
#include "toolbar_profile.hpp"
#include "workspace.hpp"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <iostream>

int main(int argc,char** argv) {
    namespace fs=std::filesystem;
    assert(argc==2);
    const auto root=fs::path(argv[1])/"fixture";
    assert(fs::create_directory(root)); // A fresh private formal/check.sh directory.
    const auto folder=root/"UserPlugins"/"ReaMier";
    const auto menu=root/"reaper-menu.ini";
    const auto marker=root/"ReaMier"/"toolbar-setup.txt";
    fs::create_directories(folder/"toolbar");
    fs::create_directories(marker.parent_path());
    auto write=[](const fs::path& p,const std::string& s) {
        std::ofstream f(p,std::ios::binary);f<<s;assert(f.good());
    };
    auto read=[&]() {
        std::ifstream f(menu,std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(f),{});
    };
    const std::string preset="[Floating toolbar 1]\ntitle=ReaMier\nitem_0=_REAMIER_VIDEO Video\n";
    write(folder/"toolbar"/"ReaMier.ReaperMenu",preset);
    write(root/"reaper.ini","[reaper]\n");
    const auto setup=[&](bool idle=true){rm_toolbar::setup_profile(root,idle);};
    setup(false);
    assert(!fs::exists(menu));
    write(marker,"skipped");
    setup();
    assert(!fs::exists(menu));
    write(marker,"installed");
    const std::string user="[Floating toolbar 1]\ntitle=Edit\nitem_0=40001 Other";
    write(menu,user);
    setup();
    const auto added=read();
    assert(added.substr(0,user.size())==user && rm_toolbar::installed_slot(added)==2);
    setup();
    assert(read()==added);
    const std::string custom=user+"\n[Floating toolbar 6]\ntitle=ReaMier\nitem_0=40001 Edit\nitem_1=_REAMIER_COMPOSITING Comp\n";
    write(menu,custom);
    setup();
    assert(read()==custom && rm_toolbar::installed_slot(read())==6);
    // A legacy shortcut selects Video but is never rewritten in user profiles.
    assert(rm_workspace::menu_workspace("Compositing")==2);
    const std::string ambiguous=custom+"\n[Floating toolbar 5]\ntitle=ReaMier\nitem_0=_REAMIER_VIDEO Video";
    write(menu,ambiguous);
    setup();
    assert(!rm_toolbar::installed_slot(read()) && read()==ambiguous);
    std::string full;
    for(int slot=1;slot<=32;++slot)full+="[Floating toolbar "+std::to_string(slot)+"]\nitem_0=40001 User\n";
    write(menu,full);
    setup();
    assert(read()==full);
    fs::remove(menu);
    fs::remove(marker);
    setup();
    assert(read()==preset);
    using rm_workspace::toggle_toolbar;
    static_assert(!toggle_toolbar(1,-1,1,true) && !toggle_toolbar(1,-1,3,true));
    for(int mode:{1,2,3})for(int state:{-1,0,1})assert(!toggle_toolbar(32,state,mode,true));
    assert(toggle_toolbar(32,0,4,true) && !toggle_toolbar(32,0,4,false));
    std::cout<<"Toolbar setup: idle, opt-out, first free slot, customization, ambiguity and full menu passed\n";
}
