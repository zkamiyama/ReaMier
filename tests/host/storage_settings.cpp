// SPDX-License-Identifier: GPL-3.0-or-later
#include "cache_location.hpp"
#include "../../src/render/checkpoints.hpp"
#include "performance_settings.hpp"
#include "viewer_render_options.hpp"
#include "system_memory.hpp"
#include <chrono>
#include <cstdlib>
#include <future>
#include <fstream>
#include <iostream>

using namespace reamier;
using namespace reamier::host;
using memory::MiB;
using memory::GiB;
static void require(bool condition,const char* what) {
    if(!condition) throw std::runtime_error(what);
}
int main() {
    RendererOptions config;
    const memory::Ram ram{64*GiB,42*GiB};
    require(parse_performance("512,2048,1,4,1024",config,ram),"legacy numeric settings");
    require(!config.auto_preview_budget && !config.auto_gpu_budget && config.preview_bytes==512*MiB &&
        config.buffer_limit==GiB && performance_fields(config)=="512,2048,1,4,1024","preserve legacy overrides");
    require(parse_performance("+512,+2048,1,4,+1024",config,ram) &&
        performance_fields(config)=="512,2048,1,4,1024","preserve signed legacy overrides");
    require(parse_performance("auto,0,1,1,AuTo",config,ram) && config.auto_preview_budget && config.auto_gpu_budget &&
        config.preview_bytes==8*GiB && performance_fields(config)=="Auto,0,1,1,Auto","Auto persisted as mode");
    require(parse_performance(" 0 ,32,0,8,8192 ",config,ram) && config.preview_bytes==0 && config.buffer_limit==8*GiB,
            "manual off and enlarged ceiling");
    for(const auto bad:{"4096,,1,1,Auto","Auto,0,1,5,1024","Auto,0,0,1,8193","Auto,-1,1,1,1024",
                       "Auto,0,1,1,1024,extra","Auto,0,0,1,-1","1x,0,0,1,Auto"})
        require(!parse_performance(bad,config,ram) && performance_fields(config)=="0,32,0,8,8192","invalid input no write");
    require(memory::preview({})==512*MiB && memory::preview({8*GiB,2*GiB})==0,"RAM fallback and under pressure");
    const auto disk=system_memory();
    if(disk.available!=memory::unknown && disk.total)
        require(disk.available<=disk.total,"operating-system RAM readback");
    require(memory::gpu({memory::Kind::discrete,24*GiB,22*GiB,2*GiB,0})==8*GiB,"24 GiB dedicated");
    require(memory::gpu({memory::Kind::discrete,24*GiB,22*GiB,20*GiB,0})==768*MiB,"respect other usage");
    require(memory::gpu({memory::Kind::discrete,24*GiB,22*GiB,20*GiB,4*GiB})==2816*MiB,"own budget accounting");
    require(memory::gpu({memory::Kind::discrete,24*GiB,0,0,0})==GiB,"no invented driver budget");
    require(memory::gpu({memory::Kind::integrated,16*GiB,14*GiB,2*GiB,0})==GiB,"UMA cap");
    require(memory::gpu({memory::Kind::software,48*GiB,32*GiB,5*GiB,0})==512*MiB,"software cap");
    require(memory::gpu({memory::Kind::discrete,24*GiB,4*GiB,5*GiB,0})==0,"pressured budget");
    const rv::RenderKey initial(config);
    config.disk_bytes=0;
    require(initial==rv::RenderKey(config),"cache controls do not churn native Viewer");
    config.buffer_limit=256*MiB;
    require(!(initial==rv::RenderKey(config)),"manual limit changes existing Viewer");
    config.auto_gpu_budget=true;
    const rv::RenderKey automatic(config);
    config.buffer_limit=1024*MiB;
    require(automatic==rv::RenderKey(config),"placeholder not part of Auto renderer key");
    require(!(initial==automatic),"toggle mode without backend change refreshes Viewer");

    rv::RenderAdmission fence;
    std::promise<void> unblock;
    auto ticket=fence.ticket();
    auto delayed=std::async(std::launch::async,[&fence,ticket,gate=unblock.get_future()]() mutable {
        gate.wait();
        return fence.current(ticket);
    });
    fence.invalidate();
    unblock.set_value();
    require(!delayed.get() && fence.current(fence.ticket()),"concurrent old presentation refused");

    namespace fs=std::filesystem;
    const auto root=fs::temp_directory_path()/("reamier-cache-contract-"+
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    struct Cleanup {fs::path root;~Cleanup(){std::error_code ec;fs::remove_all(root,ec);}} cleanup{root};
    fs::create_directories(root);
    const auto resource=root/"portable profile";
    const auto rendered=root/fs::u8path(u8"映像 # é cache");
    fs::create_directories(resource/"ReaMier"/"Feedback");
    fs::create_directories(rendered);
    const auto existing=resource/"ReaMier"/"Feedback"/"existing.rmf";
    std::ofstream(existing)<<"unchanged";
    const auto clear=storage::locations(resource,"Default");
    require(clear.render_error.empty() && fs::u8path(clear.feedback)==existing.parent_path() &&
            fs::u8path(clear.media)==resource/"ReaMier"/"media","default paths, separate legacy preparation");
    const auto next=storage::locations(resource,rendered.u8string());
    const auto selected=fs::canonical(rendered);
    require(next.render_error.empty() && fs::u8path(next.feedback)==selected/"Feedback" &&
            fs::u8path(next.preview)==selected/"Preview" && next.media==clear.media,"Unicode selected rendered cache paths");
    require(!fs::exists(selected/"Preview") && fs::is_empty(selected) && fs::file_size(existing)==9,"setting creates no cache, moves no files");
    require(!storage::locations(resource,"relative/path").render_error.empty(),"relative path rejected");
    require(!storage::locations(resource,(root/"not present").u8string()).render_error.empty(),"missing mount not silently redirected");
    std::ofstream(selected/"Preview")<<"not a folder";
    require(!storage::locations(resource,rendered.u8string()).render_error.empty(),"non-directory cache target rejected");
    fs::remove(selected/"Preview");
    fs::create_directories(selected/"Preview");
    auto* spill=storage::open_temporary(selected/"Preview");
    require(spill && std::fwrite("preview",1,7,spill)==7,"create spill on explicitly selected filesystem");
    std::rewind(spill);
    char data[8]{};
    require(std::fread(data,1,7,spill)==7 && std::string(data)=="preview","spill bytes intact");
    std::fclose(spill);
    require(fs::is_empty(selected/"Preview") && fs::file_size(existing)==9,"close removes only own file");
    RendererOptions checkpoint;
    checkpoint.disk_bytes=MiB;
    checkpoint.checkpoint_directory=next.feedback;
    detail::CheckpointFiles files(checkpoint);
    const std::uint32_t reference[]={0,121,45,255};
    std::uint32_t result[4]{};
    const std::string key(32,'a');
    require(files.write(key,1,reference,sizeof(reference)) &&
        files.read(key,2,result,sizeof(result))==1 &&
        std::equal(std::begin(reference),std::end(reference),std::begin(result)),"selected Feedback cache roundtrip");
    require(fs::directory_iterator(selected/"Feedback")!=fs::directory_iterator{} &&
            fs::file_size(existing)==9,"Feedback uses only new root");

#ifndef _WIN32
    fs::remove(selected/"Preview");
    fs::create_directory_symlink(resource,selected/"Preview");
    require(!storage::locations(resource,rendered.u8string()).render_error.empty(),"child symlink does not redirect cache");
#endif
    std::cout<<"RAM, device caps, legacy overrides, Viewer fence and portable cache settings passed\n";
}
