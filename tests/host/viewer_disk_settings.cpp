// SPDX-License-Identifier: GPL-3.0-or-later
#include "preview_ram_settings.hpp"
#include "viewer_disk_policy.hpp"
#include "studio_status.hpp"
#include <iostream>
#include <filesystem>
#include <fstream>
#include <chrono>
#include <stdexcept>
int main(){
    using namespace reamier;
    RendererOptions options;
    namespace fs=std::filesystem;
    using namespace preview_ram;
    const auto parent=fs::temp_directory_path()/("reamier-settings-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    if(!fs::create_directory(parent))throw std::runtime_error("test folder");
    options.checkpoint_directory=(parent/"Feedback").u8string();
    if(host::viewer_auto_bytes(parent,32*GiB)!=16*GiB || host::viewer_auto_bytes(parent,0)!=GiB)
        throw std::runtime_error("No installer snapshot fallback");
    const auto file=parent/"viewer-cache-mib.txt";
    for(auto invalid:{"0","-1","16384x","41.2","16384\n32","18446744073709551615","99999999999999999999999999999"}) {
        std::ofstream(file)<<invalid;
        if(host::viewer_auto_bytes(parent,8*GiB)!=4*GiB)throw std::runtime_error("Corrupt snapshot");
    }
    std::ofstream(file)<<"16384\n";
    options.viewer_auto_bytes=host::viewer_auto_bytes(parent,8*GiB);
    fs::remove(file);fs::remove(parent);
    studio_status::Readback status;
    status.viewer_disk_limit=options.viewer_auto_bytes;
    status.auto_viewer_disk=true;
    if(studio_status::message(studio_status::View::environment,status).find("Disk: Auto (Viewer, 16 GiB)")==std::string::npos)
        throw std::runtime_error("Automatic Viewer disk history was reported as off");
    auto parse=[&](const char* text) {return host::read_preview_performance(text,options,{});};
    if(!parse("Auto,Auto,1,1,1024") || !options.auto_viewer_disk || options.disk_bytes ||
       rv::disk::limit(options)!=16*preview_ram::GiB || host::preview_performance(options)!="Auto,Auto,1,1,1024")
        throw std::runtime_error("Automatic Viewer cache altered other disk users");
    if(!parse("512,0,1,1,1024") || options.auto_viewer_disk || options.disk_bytes ||
       rv::disk::limit(options)) throw std::runtime_error("Explicit zero turned disk on");
    if(!parse("512,1024,1,1,1024") || options.auto_viewer_disk || options.disk_bytes!=1024*preview_ram::MiB ||
       host::preview_performance(options)!="512,1024,1,1,1024" ||
       parse("512,Autoo,1,1,1024") || parse("512,Auto,5,1,1024") || options.auto_viewer_disk ||
       options.disk_bytes!=1024*preview_ram::MiB)throw std::runtime_error("Changed manual or invalid input");
    if(rv::disk::limit(options)!=128*MiB || host::preview_dialog(options)!="512|1024 MiB shared|1|1|1024|Default" ||
       !host::read_preview_dialog(host::preview_dialog(options),options) || options.disk_bytes!=1024*MiB)
        throw std::runtime_error("Legacy shared budget was reinterpreted");
    const auto name=(parent/fs::u8path(u8"素材, cache")).u8string();
    const auto input="Auto|12|1|1|1024|"+name;
    if(!host::read_preview_dialog(input,options) || options.disk_bytes || options.auto_viewer_disk ||
       rv::disk::limit(options)!=12*GiB || host::preview_dialog(options)!=input ||
       host::preview_performance(options)!="Auto,12GiB,1,1,1024" ||
       rv::disk::directory(options)!=fs::u8path(name)/"ViewerCache" || fs::exists(parent))
        throw std::runtime_error("Viewer limit or UTF-8 folder did not round-trip");
    for(auto bad:{"Auto|2|1|1|1024|relative","Auto|8|1|1|1024|/a/../b","Auto|-1|1|1|1024|Default",
                  "Auto|8.5|1|1|1024|Default","Auto|17179869184|1|1|1024|Default",
                  "Auto|2|1|1|1024|Default|extra","Auto|4|1|1|1024|/bad\nfolder","Auto|8|1|1|2048|Default"}) {
        if(host::read_preview_dialog(bad,options) || host::preview_dialog(options)!=input)
            throw std::runtime_error("Invalid dialog edit must be atomic");
    }
    if(!parse("512,12GiB,1,1,1024") || rv::disk::limit(options)!=12*GiB ||
       !host::read_preview_dialog("512|0|1|1|1024|Default",options) || rv::disk::limit(options) ||
       !options.viewer_cache_parent.empty() || rv::disk::directory(options)!=parent/"ViewerCache" ||
       !host::read_preview_dialog("512|Auto|1|1|1024|Default",options) ||
       rv::disk::limit(options)!=16*GiB || !parse("512,0,1,1,1024") || rv::disk::limit(options))
        throw std::runtime_error("Disable, restore Auto, legacy zero or reset folder");
    std::cout<<"Automatic, disabled, manual disk settings and invalid rollback passed\n";
}
