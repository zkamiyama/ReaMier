// SPDX-License-Identifier: GPL-3.0-or-later
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
struct ReaProject { std::map<std::string,std::string> rows; };
struct ProjectStateContext {
    std::vector<std::string> lines;
    std::size_t pos=0;
    void AddLine(const char* format,...) {
        char data[4096]{};
        va_list args;
        va_start(args,format);
        const int n=std::vsnprintf(data,sizeof(data),format,args);
        va_end(args);
        assert(n>=0 && n<int(sizeof(data)));
        lines.emplace_back(data);
    }
    int GetLine(char* data,int size) {
        if(pos==lines.size()) return -1;
        std::snprintf(data,size,"%s",lines[pos++].c_str());
        return 0;
    }
};
static ReaProject* project=nullptr;
static bool project_open(ReaProject* p) {return p==project;}
static ReaProject* GetCurrentProjectInLoadSave() {return project;}
static int GetProjExtState(ReaProject* p,const char*,const char* id,char* raw,int size) {
    auto it=p->rows.find(id);
    if(it==p->rows.end()) return 0;
    std::snprintf(raw,size,"%s",it->second.c_str());
    return int(it->second.size());
}
static int SetProjExtState(ReaProject* p,const char*,const char* id,const char* raw) {
    if(*raw) p->rows[id]=raw;else p->rows.erase(id);
    return int(p->rows.size());
}
#include "../../src/host/project_folder_undo.inc"
int main() {
    ReaProject actual{{{"f","F\t\t0\t日本語"}, {"clip","M\tf\t0\t2\ttest.mov\tClip"}}};
    ReaProject somethingElse{};
    project=&actual;
    assert(folder_undo::track(&actual,"f") && folder_undo::track(&actual,"g"));
    assert(!folder_undo::track(&somethingElse,"f") && !folder_undo::track(&actual,"clip"));
    ProjectStateContext original;
    folder_undo::save(&original,false);
    assert(original.lines.empty());
    folder_undo::save(&original,true);
    assert(original.lines.size()==3 && original.lines.back()==">");
    actual.rows["f"]="F\tparent\t9\tRenamed";
    actual.rows["old"]="F\t\t0\tLegacy untouched";
    actual.rows["g"]="F\tf\t0\tAdded";
    actual.rows["clip"]="M\tf\t0\t2\tupdated.mov\tStill present";
    original.pos=1;
    assert(folder_undo::restore(original.lines[0].c_str(),&original,true));
    assert(actual.rows.size()==3 && actual.rows["f"]=="F\tparent\t9\t日本語" && actual.rows["old"]=="F\t\t0\tLegacy untouched" &&
           actual.rows["clip"].find("updated.mov")!=std::string::npos);
    const auto before=actual.rows;
    original.lines.insert(original.lines.begin()+2,original.lines[1]); // duplicate: fail closed
    original.pos=1;
    assert(folder_undo::restore(original.lines[0].c_str(),&original,true) && actual.rows==before);
    original.lines.erase(original.lines.begin()+2);
    original.lines.pop_back(); // truncated valid first row
    original.pos=1;
    assert(folder_undo::restore(original.lines[0].c_str(),&original,true) && actual.rows==before);
    original.lines.push_back(">");
    actual.rows["f"]="M\t\t0\t1\tother.mp4\tA different asset";
    const auto collision=actual.rows;
    original.pos=1;
    assert(folder_undo::restore(original.lines[0].c_str(),&original,true) && actual.rows==collision);
    assert(!folder_undo::restore(original.lines[0].c_str(),&original,false) && actual.rows==collision);
    puts("Folder-only Undo: UTF-8 bytes, no project-save duplication, deletion, media preservation and fail-closed malformed snapshots");
}
