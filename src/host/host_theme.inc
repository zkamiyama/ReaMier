// SPDX-License-Identifier: GPL-3.0-or-later
// Only called on the host UI thread. No theme lookups or palette conversions
// in paint callbacks. The Viewer retains the current canvas and all render state.
void refresh_theme(bool force) {
    using Clock=std::chrono::steady_clock;
    static Clock::time_point next{};
    static appearance::ThemeCache cache;
    const auto now=Clock::now();
    if(!force && now<next)return;
    next=now+std::chrono::milliseconds(250);
    const auto mode=appearance::parse(appearance_state());
    if(!cache.update(mode,[](const char* key) {
        const int value=GetThemeColor(key,0);
        if(value==-1)return -1;
        int r=0,g=0,b=0;
        ColorFromNative(value,&r,&g,&b);
        return (r<<16)|(g<<8)|b;
    }) && !force)return;
    const auto wire=appearance::snapshot(cache.colors);
    SetExtState(appearance::section,"sessionPalette",wire.c_str(),false);
    rv::set_theme(cache.colors);
}
