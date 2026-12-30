// SPDX-License-Identifier: GPL-3.0-or-later
// One owner, the existing low-priority idle worker. No host, presentation
// or audio thread ever opens a cache file or traverses the directory.
struct IdleDisk {
    disk::Store store;
    ram::Bytes epoch=0,serial=0;
    std::string identity;
    IdleBank::Sources sources;
    ram::Report inventory;
    ram::Index scan=0;
    bool ready=false;
    void reset() {
        epoch=0;scan=0;ready=false;
        inventory.reset();identity.clear();sources.clear();
    }
    // An epoch is just a cheap in-session guard. It cannot be used as a
    // persistent identity, as its counter restarts on each process launch.
    void prepare(const Work& w,const IdleBank::Sources& observed,bool surface,int width,int height,
                 const disk::Current& current) noexcept {
        ready=false;
        try {
            const auto& opt=w.options;
            const auto cap=disk::budget(opt.auto_viewer_disk,disk_shares(opt.disk_bytes,true).viewer);
            if(!cap || opt.checkpoint_directory.empty() || !current())return;
            const auto parent=std::filesystem::u8path(opt.checkpoint_directory).parent_path();
            if(!parent.is_absolute())return;
            if(epoch!=w.coverage_epoch || sources!=observed) {
                reset();
                identity=disk::key(w,observed,surface,width,height,current);
                if(!current())return;
                sources=observed;epoch=w.coverage_epoch;
            }
            if(!disk::permit(!w.stamp.playing && !w.job,current(),!opt.preview_quota->pressured(),
                             !identity.empty()))return;
            ready=store.open(parent/"ViewerCache",identity,cap,ram::Bytes(width)*height*4,current);
        } catch(...) {reset();}
    }
    ram::Report report() {
        if(!ready || store.spans().empty()){inventory.reset();return {};}
        if(!inventory || inventory->epoch!=epoch || inventory->spans!=store.spans()) {
            auto next=std::make_shared<ram::Inventory>();
            next->epoch=epoch;next->serial=++serial;
            next->spans=store.spans();inventory=next;
        }
        return inventory;
    }
    ram::Index endOf(ram::Index index) const {
        if(!ready)return index;
        const auto& spans=store.spans();
        auto it=std::lower_bound(spans.begin(),spans.end(),index,
            [](const auto& v,auto i){return v.second<=i;});
        return it!=spans.end() && it->first<=index?it->second:index;
    }
    bool restore(ram::Entry& frame,bool surface,ram::Index at,ram::Index& after,const disk::Current& current) {
        if(endOf(at)==at || !current())return false;
        const auto size=frame.charge.bytes();
        // Decode into a charged, unpublished history slot. A truncated read
        // can never leave a partial canvas attached to the fallback render.
        if(surface) {
            std::vector<std::uint8_t> rgba(size);
            if(!store.load(at,rgba.data(),after,current))return false;
            frame.gpu.rgba.swap(rgba);
        } else {
            static_assert(sizeof(unsigned)==4);
            std::vector<unsigned> canvas(size/4);
            if(!store.load(at,canvas.data(),after,current))return false;
            frame.canvas.swap(canvas);
        }
        return true;
    }
    bool save(const ram::Entry& frame,ram::Index index,ram::Index after,const disk::Current& current) {
        if(!ready || !current() || !frame.valid() || endOf(index)>=after)return false;
        const void* data=frame.canvas.empty()?static_cast<const void*>(frame.gpu.rgba.data()):frame.canvas.data();
        return store.save(index,after,data,current);
    }
};
