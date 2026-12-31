// SPDX-License-Identifier: GPL-3.0-or-later
// SetProjExtState persists in RPP files but is not part of native Undo.
// Snapshot only composition settings, including missing overrides. Never
// retain host pointers across a load or write a second copy into the RPP.
namespace settings_history {
constexpr char header[]="<REAMIER_SETTINGS_UNDO 1";
using Fields=std::map<std::string,std::string>;

bool owned(std::string_view key) {
    return key=="width" || key=="height" || key=="ocio_config" ||
           key=="ocio_display" || key=="ocio_view" || key.substr(0,8)=="working.";
}

bool collect(ReaProject* p,Fields& out) {
    char key[258]{},value[4097]{};
    std::size_t bytes=0;
    for(int i=0;i<65536;++i) {
        if(!EnumProjExtState(p,"ReaMier",i,key,sizeof(key),value,sizeof(value)))return true;
        if(!owned(key))continue;
        const auto k=std::strlen(key),v=std::strlen(value);
        bytes+=k+v;
        if(k>256 || !v || v>4095 || bytes>max_view_bytes || !out.emplace(key,value).second)
            return false; // Never save or restore a truncated set.
    }
    return false;
}
int* dimension(ReaProject* p,const char* name) {
    int size=0;
    const int offset=projectconfig_var_getoffs(name,&size);
    if(offset<0 || size!=sizeof(int))return nullptr;
    return static_cast<int*>(projectconfig_var_addr(p,offset));
}
void save(ReaProject* p,ProjectStateContext* ctx) {
    Fields fields;
    if(!p || !collect(p,fields))return;
    const auto* width=dimension(p,"projvidw");
    const auto* height=dimension(p,"projvidh");
    // Zero and negative native values can select the host's automatic size.
    Json native=nullptr;
    if(width && height)native=Json::array({*width,*height});
    write_project_chunk(ctx,header,Json::array({native,fields}).dump());
}
bool decode(const std::string& bytes,Fields& fields,std::optional<std::pair<int,int>>& native) {
    const auto data=Json::parse(bytes);
    // Only accept the canonical encoding emitted above, including unique keys.
    if(!data.is_array() || data.size()!=2 || !data[1].is_object() || data.dump()!=bytes)return false;
    if(!data[0].is_null()) {
        const auto& dims=data[0];
        if(!dims.is_array() || dims.size()!=2)return false;
        for(const auto& d:dims)
            if(!d.is_number_integer() || d.get<double>()<INT32_MIN || d.get<double>()>INT32_MAX)return false;
        native={{dims[0].get<int>(),dims[1].get<int>()}};
    }
    for(auto it=data[1].begin();it!=data[1].end();++it) {
        const auto& key=it.key();
        if(!owned(key) || key.size()>256 || key.find('\0')!=key.npos || !it->is_string())return false;
        const auto& value=it->get_ref<const std::string&>();
        if(value.empty() || value.size()>4095 || value.find('\0')!=value.npos)return false;
        if(key.substr(0,8)=="working.") {
            Working profile;
            if(!parse_working(value,profile,key=="working."))return false;
        } else if(key=="width" || key=="height") {
            int size=0;
            const auto end=value.data()+value.size();
            const auto parsed=std::from_chars(value.data(),end,size);
            if(parsed.ec!=std::errc{} || parsed.ptr!=end || size<=0)return false;
        }
        fields.emplace(key,value);
    }
    return true;
}
void load(ProjectStateContext* ctx,bool undo) {
    auto* p=GetCurrentProjectInLoadSave();
    std::string bytes;
    Fields before,after;
    std::optional<std::pair<int,int>> native;
    const bool valid=read_project_chunk(ctx,bytes) && undo && p && decode(bytes,after,native);
    if(!reamier::host::composition_settings::restore(undo,valid,p && p==GetCurrentProjectInLoadSave()))return;
    if(!collect(p,before))return;
    if(native) {
        auto* w=dimension(p,"projvidw");
        auto* h=dimension(p,"projvidh");
        if(!w || !h)return;
        *w=native->first;
        *h=native->second;
    }
    for(const auto& [key,value]:before)
        if(!after.count(key))SetProjExtState(p,"ReaMier",key.c_str(),"");
    for(const auto& [key,value]:after) {
        auto old=before.find(key);
        if(old==before.end() || old->second!=value)SetProjExtState(p,"ReaMier",key.c_str(),value.c_str());
    }
}
} // namespace settings_history
