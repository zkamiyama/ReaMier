// SPDX-License-Identifier: GPL-3.0-or-later
#include "release_updater_win.hpp"
#include <windows.h>
#include <fstream>
#include <iostream>
using namespace reamier::update;
int wmain(int argc,wchar_t** argv){
    if(argc==4){
        const std::filesystem::path installer=argv[1];
        const std::wstring hex=argv[2];
        const auto expected=digest("sha256:"+std::string(hex.begin(),hex.end()));
        const auto length=std::stoull(argv[3]);
        if(installer.filename()!=asset_name || !expected || !length || length>max_asset ||
           !verify_local_installer(installer,*expected,length)) return 6;
        std::cout<<"Staged installer passed the production Windows updater verifier\n";
        return 0;
    }
    if(argc!=1) return 7;
    wchar_t dir[MAX_PATH+1]{},name[MAX_PATH+1]{};
    const auto n=GetTempPathW(MAX_PATH,dir);
    if(!n||n>=MAX_PATH||!GetTempFileNameW(dir,L"rmv",0,name)) return 1;
    const std::filesystem::path path=name;
    struct Cleanup { std::filesystem::path p; ~Cleanup(){std::error_code e;std::filesystem::remove(p,e);} } cleanup{path};
    { std::ofstream f(path,std::ios::binary|std::ios::trunc); f<<"abc"; if(!f) return 2; }
    const auto hash=digest("sha256:ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    if(!hash || !verify_local_installer(path,*hash,3) || verify_local_installer(path,*hash,2)) return 3;
    { std::ofstream f(path,std::ios::binary|std::ios::trunc); f<<"abd"; if(!f) return 4; }
    if(verify_local_installer(path,*hash,3)) return 5;
    std::cout<<"Windows installer verification: valid, wrong size, and same-size tamper passed\n";
}
