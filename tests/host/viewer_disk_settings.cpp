// SPDX-License-Identifier: GPL-3.0-or-later
#include "preview_ram_settings.hpp"
#include "viewer_disk_policy.hpp"
#include "studio_status.hpp"
#include <iostream>
#include <stdexcept>
int main(){
    using namespace reamier;
    RendererOptions options;
    studio_status::Readback status;
    status.auto_viewer_disk=true;
    if(studio_status::message(studio_status::View::environment,status).find("Disk: Auto")==std::string::npos)
        throw std::runtime_error("Automatic Viewer disk history was reported as off");
    auto parse=[&](const char* text) {return host::read_preview_performance(text,options,{});};
    if(!parse("Auto,Auto,1,1,1024") || !options.auto_viewer_disk || options.disk_bytes ||
       rv::disk::budget(true,0)!=1024*preview_ram::MiB || host::preview_performance(options)!="Auto,Auto,1,1,1024")
        throw std::runtime_error("Automatic Viewer cache altered other disk users");
    if(!parse("512,0,1,1,1024") || options.auto_viewer_disk || options.disk_bytes ||
       rv::disk::budget(false,0)) throw std::runtime_error("Explicit zero turned disk on");
    if(!parse("512,1024,1,1,1024") || options.auto_viewer_disk || options.disk_bytes!=1024*preview_ram::MiB ||
       host::preview_performance(options)!="512,1024,1,1,1024" ||
       parse("512,Autoo,1,1,1024") || parse("512,Auto,5,1,1024") || options.auto_viewer_disk ||
       options.disk_bytes!=1024*preview_ram::MiB)throw std::runtime_error("Changed manual or invalid input");
    std::cout<<"Automatic, disabled, manual disk settings and invalid rollback passed\n";
}
