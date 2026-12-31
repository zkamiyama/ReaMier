// SPDX-License-Identifier: GPL-3.0-or-later
// Store views in the real RPP only. No view changes in REAPER undo snapshots.
// Hex protects chunk syntax and UTF-8 boundaries across short GetLine buffers.
constexpr std::size_t max_view_bytes=2*1024*1024;
void write_project_chunk(ProjectStateContext* ctx,const char* header,const std::string& bytes) {
    if(bytes.size()>max_view_bytes)return;
    ctx->AddLine("%s",header);
    constexpr auto digits="0123456789abcdef";
    for(std::size_t n=0;n<bytes.size();) {
        char line[513]{};
        for(int k=0;n<bytes.size() && k<512;k+=2) {
            const auto ch=static_cast<unsigned char>(bytes[n++]);
            line[k]=digits[ch>>4];
            line[k+1]=digits[ch&15];
        }
        ctx->AddLine("D %s",line);
    }
    ctx->AddLine(">");
}
bool read_project_chunk(ProjectStateContext* ctx,std::string& bytes) {
    bool valid=true,closed=false;
    char chunk[1024]{};
    while(ctx->GetLine(chunk,sizeof(chunk))>=0) {
        std::string_view s=chunk;
        if(s==">"){closed=true;break;}
        if(s.substr(0,2)!="D " || s.size()%2 || bytes.size()+s.size()/2-1>max_view_bytes)
            valid=false;
        if(!valid)continue;
        for(std::size_t k=2;k<s.size();k+=2) {
            unsigned v=0;
            const auto r=std::from_chars(chunk+k,chunk+k+2,v,16);
            if(r.ec!=std::errc{} || r.ptr!=chunk+k+2){valid=false;break;}
            bytes.push_back(static_cast<char>(v));
        }
    }
    return valid && closed;
}
#include "settings_history.inc"

void save_pages(ProjectStateContext* ctx,bool undo,project_config_extension_t*) {
    try {
        auto* p=GetCurrentProjectInLoadSave();
        if(undo){settings_history::save(p,ctx);return;}
        const auto i=workspaces.find(p);
        if(i==workspaces.end())return;
        auto& ws=i->second;
        if(ws.order.size()==1 && !ws.viewer)return;
        if(!ws.restore)remember_view(p,ws);
        Json data={{"active",ws.active},{"saved",ws.saved},{"audio",ws.suspended},{"pages",Json::array()}};
        if(ws.viewer)data["pin"]=*ws.viewer;
        for(const auto& key:ws.order) {
            auto& v=ws.pages.at(key);
            data["pages"].push_back(Json::array({key,v.parent,v.instance,v.seen,v.cursor,v.left,
                v.right,v.first,v.last,v.items,v.tracks,v.hidden}));
        }
        const auto bytes=data.dump();
        write_project_chunk(ctx,"<REAMIER_COMPOSITION_TABS 1",bytes);
    } catch(const std::exception&) {} // An optional view must never abort native Save.
}
bool read_pages(const char* line,ProjectStateContext* ctx,bool undo,project_config_extension_t*) {
    if(!line)return false;
    if(std::string_view(line)==settings_history::header){
        try {settings_history::load(ctx,undo);} catch(const std::exception&) {}
        return true;
    }
    if(std::string_view(line)!="<REAMIER_COMPOSITION_TABS 1")return false;
    try {
        auto* p=GetCurrentProjectInLoadSave();
        std::string bytes;
        if(!read_project_chunk(ctx,bytes) || !p || undo)return true;
        const auto data=Json::parse(bytes);
        Workspace ws;
        for(const auto& arr:data.at("pages")) {
            const auto id=arr.at(0).get<std::string>();
            if(id.size()>128 || id=="@root" || id.find_first_of("\r\n\t")!=id.npos)return true;
            if(!id.empty() && !ws.pages.count(id))ws.order.push_back(id);
            auto& v=ws.pages[id];
            arr.at(1).get_to(v.parent);arr.at(2).get_to(v.instance);arr.at(3).get_to(v.seen);
            arr.at(4).get_to(v.cursor);arr.at(5).get_to(v.left);arr.at(6).get_to(v.right);
            arr.at(7).get_to(v.first);arr.at(8).get_to(v.last);
            arr.at(9).get_to(v.items);arr.at(10).get_to(v.tracks);arr.at(11).get_to(v.hidden);
        }
        ws.active=data.at("active").get<std::string>();
        ws.saved=data.at("saved").get<std::string>();
        ws.suspended=data.value("audio",false);
        if(!ws.pages.count(ws.active))return true;
        if(data.contains("pin")) {
            auto key=data.at("pin").get<std::string>();
            if(ws.pages.count(key))ws.viewer=key;
        }
        ws.used=ws.order.size()>1;
        ws.epoch=++next_epoch;
        ws.restore=true;
        workspaces[p]=std::move(ws);
    } catch(const std::exception&) {}
    return true;
}
namespace native_tabs { void invalidate(ReaProject*); }
project_config_extension_t document_events{read_pages,save_pages,
    [](bool undo,project_config_extension_t*) {
        if(auto* p=GetCurrentProjectInLoadSave()) {
            if(!undo)native_tabs::invalidate(p);
            else if(auto it=workspaces.find(p);it!=workspaces.end() && it->second.used) {
                it->second.restore=true;
                it->second.epoch=++next_epoch;
            }
        }
    },nullptr};
