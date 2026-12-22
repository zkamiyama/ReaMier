// SPDX-License-Identifier: GPL-3.0-or-later
// This block exists only in REAPER Undo snapshots, not in ordinary RPP files.
namespace folder_undo {
constexpr char section[]="ReaMier.Project";
constexpr char marker[]="<REAMIER_PROJECT_FOLDER_UNDO 1";
constexpr std::size_t max_records=8192;
constexpr std::size_t max_bytes=2*1024*1024;
constexpr std::size_t max_id=256;
constexpr std::size_t max_value=1024;
using Folders=std::map<std::string,std::string>;

bool folder(std::string_view wire) { return wire.size()>=2 && wire.substr(0,2)=="F\t"; }

// Anchors are session-local and contain only IDs touched by the inline
// editor. A native baseline taken before the first edit may legitimately
// omit them. Never interpret such a baseline as "clear all old folders".
std::map<ReaProject*,Folders> origins;

void forget(ReaProject* project) { origins.erase(project); }
std::optional<std::string> read(ReaProject* project,const std::string& id) {
    char wire[max_value+2]{};
    if(GetProjExtState(project,section,id.c_str(),wire,sizeof(wire))<=0) return std::string{};
    const std::string out(wire);
    if(out.size()>max_value || !folder(out)) return std::nullopt;
    return out;
}
std::optional<Folders> snapshot(ReaProject* project) {
    if(!project) return std::nullopt;
    Folders rows;
    const auto found=origins.find(project);
    if(found==origins.end()) return rows;
    std::size_t bytes=0;
    for(const auto& [id,_]:found->second) {
        auto data=read(project,id);
        if(!data || data->empty()) continue;
        bytes+=id.size()+data->size();
        if(bytes>max_bytes) return std::nullopt;
        rows.emplace(id,std::move(*data));
    }
    return rows;
}

std::string hex(std::string_view raw) {
    constexpr char digits[]="0123456789abcdef";
    std::string out;
    out.reserve(raw.size()*2);
    for(unsigned char ch:raw) {
        out+=digits[ch>>4];
        out+=digits[ch&15];
    }
    return out;
}
bool unhex(std::string_view text,std::size_t bound,std::string& raw) {
    if(text.empty() || text.size()%2 || text.size()/2>bound) return false;
    raw.reserve(text.size()/2);
    const auto digit=[](char c) { return c>='0' && c<='9' ? c-'0' : c>='a' && c<='f' ? c-'a'+10 : -1; };
    for(std::size_t i=0;i<text.size();i+=2) {
        const int a=digit(text[i]),b=digit(text[i+1]);
        if(a<0 || b<0 || (a==0 && b==0)) return false;
        raw+=static_cast<char>((a<<4)|b);
    }
    return true;
}

void save(ProjectStateContext* ctx,bool undo) {
    if(!undo || !ctx) return;
    const auto rows=snapshot(GetCurrentProjectInLoadSave());
    if(!rows) return;
    ctx->AddLine("%s",marker);
    for(const auto& [id,data]:*rows) ctx->AddLine("ROW %s %s",hex(id).c_str(),hex(data).c_str());
    ctx->AddLine(">");
}

bool restore(const char* line,ProjectStateContext* ctx,bool undo) {
    if(!undo || !line || !ctx || std::string_view(line)!=marker) return false;
    auto* project=GetCurrentProjectInLoadSave();
    Folders incoming;
    bool valid=project!=nullptr,end=false;
    std::size_t bytes=0;
    char buffer[2*(max_id+max_value)+32]{};
    while(ctx->GetLine(buffer,sizeof(buffer))>=0) {
        std::string_view row(buffer);
        if(row==">") {end=true;break;}
        if(!valid) continue;
        const auto split=row.find(' ',4);
        std::string id,wire;
        if(row.substr(0,4)!="ROW " || split==std::string_view::npos ||
           !unhex(row.substr(4,split-4),max_id,id) ||
           !unhex(row.substr(split+1),max_value,wire) || !folder(wire) ||
           incoming.size()>=max_records || bytes+id.size()+wire.size()>max_bytes ||
           incoming.count(id)) {valid=false;continue;}
        bytes+=id.size()+wire.size();
        incoming.emplace(std::move(id),std::move(wire));
    }
    if(!valid || !end) return true; // no partial overwrite on malformed Undo data
    const auto tracked=origins.find(project);
    if(tracked==origins.end()) return true; // normal reload resets the session
    Folders changes;
    for(const auto& [id,initial]:tracked->second) {
        const auto now=read(project,id);
        if(!now) continue; // never overwrite an unrelated asset using the same ID
        const auto selected=incoming.find(id);
        const std::string& desired=selected!=incoming.end() ? selected->second : initial;
        if(desired==*now) continue;
        if(desired.empty()) {
            if(initial.empty()) changes.emplace(id,"");
        } else if(now->empty()) {
            if(initial.empty()) changes.emplace(id,desired); // redo only a creation we own
        } else {
            // A rename owns the display name, not a later folder move or label.
            const auto current_name=now->find('\t',now->find('\t',2)+1);
            const auto desired_name=desired.find('\t',desired.find('\t',2)+1);
            if(current_name!=std::string::npos && desired_name!=std::string::npos)
                changes.emplace(id,now->substr(0,current_name+1)+desired.substr(desired_name+1));
        }
    }
    for(const auto& [id,raw]:changes) SetProjExtState(project,section,id.c_str(),raw.c_str());
    return true;
}

bool track(ReaProject* project,const char* id) {
    try {
        if(!project || !project_open(project) || !id || !*id || std::string_view(id).size()>max_id) return false;
        for(auto it=origins.begin();it!=origins.end();) {
            if(project_open(it->first)) ++it; else it=origins.erase(it);
        }
        auto& tracked=origins[project];
        if(tracked.count(id)) return read(project,id).has_value();
        if(tracked.size()>=max_records || (tracked.size()+1)*(max_id+max_value)>max_bytes) return false;
        auto current=read(project,id);
        if(!current) return false;
        tracked.emplace(id,std::move(*current));
        return true;
    } catch(...) {return false;}
}
void* track_vararg(void** args,int n) {
    return reinterpret_cast<void*>(n>=2 && track(static_cast<ReaProject*>(args[0]),
        static_cast<const char*>(args[1])) ? 1 : 0);
}
}
