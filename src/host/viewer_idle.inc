// SPDX-License-Identifier: GPL-3.0-or-later
// Included inside the native Viewer implementation. The timer gives out
// permits for a single image, never a queue of future rendering requests.
struct IdleRequest {
    Work work;
    ram::Range selection;
    ram::Index end=0,cursor=0;
    bool drop=false;
};
struct IdleResult {
    ram::Report report,saved;
    DiskStats stats;
    const char* reason=nullptr;
    std::uint64_t delay_ms=100,rendered=0,shared=0,raw=0;
};
struct IdleRenderer {
    idle::Resources resources;
    IdleDisk persistent;
    std::unique_ptr<Engine> engine;
    // Use the contiguous span index to skip arbitrarily long holds in one
    // step. A time selection is visited first, then the rest of the scene.
    static ram::Index missing(const ram::Inventory& have,ram::Range range,ram::Index cursor,const IdleDisk* disk=nullptr) {
        const auto first=range.first,after=first+ram::Index(range.count);
        ram::Bytes offset=0;
        while(offset<range.count) {
            const auto i=idle_policy::target(first,after,cursor,offset);
            if(i<0)break;
            auto n=ram::contiguous(have,{i,ram::Bytes(after-i)});
            if(disk)n=std::max(n,ram::Bytes(std::min(after,disk->endOf(i))-i));
            if(!n)return i;
            offset+=n;
        }
        return -1;
    }
    IdleResult step(IdleRequest& request,requests::Admission& permission) {
        auto& w=request.work;
        auto& bank=*w.bank;
        const auto current=[&]{return permission.current(w.stamp);};
        if(request.drop) {
            bank.release();engine.reset();persistent.reset();return {};
        }
        IdleResult result;
        if(!current())return result;
        auto& opt=w.options;
        const auto q=opt.preview_quota;
        const auto& scene=w.snap->scene;
        const bool surface=native_surface(w.snap,w.settings,opt,w.idle_cpu);
        const int width=surface?w.render_width():w.target.w,height=surface?w.render_height():w.target.h;
        const auto bytes=ram::Bytes(width)*height*4;
        const auto working=ram::Bytes(w.render_width())*w.render_height()*16*5;
        auto room=resources.probe(opt,0);
        if(!room.ram || !q || bytes>q->limit(ram::tier)) {
            result.reason="Not enough preview RAM for one frame";
            bank.release();engine.reset();result.delay_ms=800;return result;
        }
        room=resources.probe(opt,0,working+bytes);
        if(!room.gpu || !room.ram || !idle::gpu_room(opt,bytes)) {
            result.reason=room.ram?"Waiting for GPU buffer space":"Waiting for system RAM";
            engine.reset();result.delay_ms=600;return result;
        }
        if(!idle_policy::admit(!w.stamp.playing,current(),!w.job,room.cpu,room.gpu,room.ram,request.end>0)) {
            if(!room.cpu)result.reason="Waiting for next CPU slot";
            return result;
        }
        const auto start=perf::ns();
        if(!resident::predictable(*w.snap,true)) {
            result.reason=!w.snap->proxies.empty()?"Preview proxy active":
                !scene.ocio_config.empty()?"External OCIO config active":
                scene.placebo_finish?"Output finishing enabled":
                w.snap->preview_bake || w.snap->preview_float?"Composition proxy active":
                "Composition or effect cannot be cached";
            bank.release();engine.reset();result.delay_ms=1500;return result;
        }
        auto sources=resident::sources(*w.snap);
        if(!sources || !current()) {
            if(!sources){result.reason="Cannot verify source files";bank.release();engine.reset();}
            result.delay_ms=800;return result;
        }
        const disk::Current live=[&]{return current() && !q->pressured() && q->limit(ram::tier);};
        persistent.prepare(w,*sources,surface,width,height,live);
        result.saved=persistent.report();
        ram::Index index;
        bool diskOnly=false;
        ram::Saved inherited;
        ram::Index inheritedEnd=0;
        std::unique_ptr<Engine> retired;
        {
            std::lock_guard<std::mutex> guard(bank.lock);
            if(!current())return result;
            const bool same=bank.stamps && *sources==*bank.stamps;
            if(bank.epoch==w.coverage_epoch && !same) {
                bank.reset();retired=std::move(engine);return result;
            }
            if(bank.epoch!=w.coverage_epoch) {
                // Never carry entries across a tab, backend or viewing change.
                idle::Reuse reuse;
                if(same && bank.previous && bank.key.matches(w,false))
                    reuse=idle::compare(*bank.previous,*w.snap);
                if(!current())return result;
                if(reuse.valid)bank.frames.rebind(w.coverage_epoch,q,[&](auto a,auto b){return reuse.keep(a,b);});
                else bank.frames.scope(w.coverage_epoch,q);
                if(!same)retired=std::move(engine);
                bank.key.assign(w);bank.epoch=w.coverage_epoch;bank.previous=w.snap;
                bank.stamps=std::make_shared<const IdleBank::Sources>(*sources);
            }
            result.report=bank.frames.inventory();
            index=missing(*result.report,request.selection,request.cursor);
            const bool selected=index>=0;
            if(!selected)index=missing(*result.report,{0,ram::Bytes(request.end)},request.cursor);
            // Sweep a transferred prefix even if another part of the
            // project has a hole. Borrow before a reservation could evict
            // that frame. Skip entire runs already backed by this key.
            if(persistent.ready) {
                auto candidate=bank.frames.next_saved(persistent.endOf(persistent.scan),inheritedEnd);
                if(candidate && persistent.endOf(candidate->first)<inheritedEnd)
                    inherited=std::move(candidate);
                else if(candidate)persistent.scan=inheritedEnd;
            }
            if(!inherited) {
                if(index<0){result.reason="Complete";result.delay_ms=750;return result;}
                // A static interval beginning before the caret needs just one
                // physical entry even if the user stopped in the middle of it.
                if(index && !result.report->frames) {
                    ram::Index after=0;
                    host::spans::Analysis(*w.snap,0,request.end).inspect(after);
                    if(after>index)index=0;
                }
                // Reprioritize on selection or cursor changes. Do not evict the
                // beginning of a full range just to keep chasing its moving end.
                const auto first=request.selection.first;
                const auto last=first+ram::Index(request.selection.count);
                const bool seek=selected && persistent.ready && first<=request.cursor && request.cursor<last;
                const auto left=selected && !seek?first:request.cursor;
                const auto right=selected?last:request.end;
                const bool promote=(selected || !request.selection.count) && index>=left;
                if(!current())return result;
                // Preserve source read-ahead for a long uncached tail, without
                // reducing a user's explicit selection or a one-image budget.
                const auto cap=q->limit(ram::tier);
                const auto sourceBytes=ram::Bytes(scene.width)*scene.height*4;
                const auto headroom=!selected && cap>=bytes+sourceBytes &&
                    std::any_of(scene.media.begin(),scene.media.end(),[](const auto& m) {
                        return m.direct_original && !m.is_still_image;
                    }) ? std::min(cap/4,sourceBytes*2):0;
                w.filling=bank.frames.reserve(width,height,promote?left:0,promote?right:request.end,{},headroom);
                // Eviction can precede a cancelled render. Republish only the
                // surviving completed spans before releasing the bank lock.
                if(!result.report->current)result.report=bank.frames.inventory();
                if(!w.filling && persistent.ready && persistent.store.spare()) {
                    // One scratch image may extend the disk-only tail without
                    // evicting a playable prefix or spinning on a full disk.
                    index=missing(*result.report,request.selection,request.cursor,&persistent);
                    if(index<0)index=missing(*result.report,{0,ram::Bytes(request.end)},request.cursor,&persistent);
                    if(index>=0) {
                        auto scratch=preview_ram::Lease::take(q,preview_ram::Tier::scratch,bytes);
                        if(scratch) {
                            diskOnly=true;
                            w.filling=std::make_shared<ram::Entry>();
                            w.filling->charge=std::move(scratch);
                            w.filling->gpu.width=width;w.filling->gpu.height=height;
                        }
                    }
                }
                if(diskOnly || !w.filling)result.reason=diskOnly?"RAM full, extending disk cache":"Preview RAM limit reached";
                if(!w.filling) {result.delay_ms=600;return result;}
            }
        }
        retired.reset();
        if(!live())return result;
        if(inherited) {
            if(persistent.save(*inherited,inherited->first,inheritedEnd,live))++result.stats.writes;
            persistent.scan=disk::advance(persistent.scan,inheritedEnd,live());
            result.saved=persistent.report();
            resources.finish(perf::elapsed(start,perf::ns()));
            result.delay_ms=20;return result;
        }
        ram::Index after=0;
        const bool restored=!diskOnly && persistent.restore(*w.filling,surface,index,after,live);
        if(!live())return result;
        if(!restored) {
            // No native presentation from this thread. The foreground renderer
            // alone owns its swapchain and uses the existing packed upload path.
            if(!engine)engine=std::make_unique<Engine>(false,false);
            opt.workers=0;opt.parallel_bytes=0;opt.worker_start=idle::lower_priority;
            opt.disk_bytes=0;opt.checkpoint_directory.clear();
            w.force_readback=w.idle_cpu;
            w.time=frame_time(index,scene.frame_rate);
            auto image=engine->draw(w,permission);
            image.completed={};
            after=std::clamp(image.stable_after,index+1,request.end);
            result.raw=image.raw_hit;
        }
        const auto end=std::clamp(after,index+1,request.end);
        const bool unchanged=live() && resident::sources(*w.snap)==sources;
        std::unique_lock<std::mutex> guard(bank.lock);
        if(!unchanged && current()) {bank.reset();retired=std::move(engine);return {};}
        if(!idle_policy::publish(bank.epoch==w.coverage_epoch,unchanged,w.filling->valid(),
                q->limit(ram::tier) && q->used(ram::tier)<=q->limit(ram::tier),current()))return {};
        if(!diskOnly && bank.frames.commit(index,w.filling,true,true,end)) {
            result.report=bank.frames.inventory();
            const auto length=ram::contiguous(*result.report,{index,ram::Bytes(end-index)});
            result.shared=length?length-1:0;
            result.rendered=!restored;result.stats.hits=restored;result.delay_ms=10;
        }
        guard.unlock();
        // Never hold the foreground bank lock across file I/O.
        if(!restored && (diskOnly || result.rendered) && persistent.save(*w.filling,index,end,live)) {
            ++result.stats.writes;result.delay_ms=10;
        } else if(diskOnly)result.delay_ms=1500;
        result.saved=persistent.report();
        resources.finish(perf::elapsed(start,perf::ns()));
        return result;
    }
    IdleResult run(IdleRequest request,requests::Admission& permission) noexcept {
        try {
            auto result=step(request,permission);
            if(result.delay_ms>=600 || !permission.current(request.work.stamp))engine.reset();
            return result;
        }
        catch(...) {
            engine.reset();
            IdleResult failed;failed.delay_ms=permission.current(request.work.stamp)?1500:100;
            failed.reason="Background render failed, retrying";
            return failed; // An optional error never replaces the foreground.
        }
    }
};
// Timer-side state. No rendering, file identity checks, waits, blocking
// mailbox operations or mutable cache traversal on the host thread.
struct IdleController {
    bool enabled=[] {
        const auto* value=std::getenv("REAMIER_VIEWER_IDLE_CACHE");
        return !value || std::string_view(value)!="0";
    }();
    bool active=false,outstanding=false,owns=false;
    const char* paused="Waiting for Viewer";
    const char* reason=nullptr;
    requests::Stamp submitted{};
    ram::Report saved;
    DiskStats stats;
    void* project=nullptr;
    void* root=nullptr;
    requests::Admission admission;
    std::shared_ptr<IdleBank> bank=std::make_shared<IdleBank>();
    requests::Worker<IdleRequest,IdleResult> worker{
        [&gate=admission,renderer=IdleRenderer{},started=false](IdleRequest w) mutable {
            if(!started){idle::lower_priority();started=true;}
            return renderer.run(std::move(w),gate);
        }};
    std::uint64_t next=0,epoch=0;
    ram::Range selection;
    ram::Index end=0;
    void interrupt() {
        admission.invalidate();
        reason=nullptr;
        next=perf::ns()+300'000'000ULL;
    }
    ~IdleController(){interrupt();}
    void discard() {
        interrupt();active=false;saved.reset();
        if(worker.try_take())outstanding=false;
        if(!owns || outstanding)return;
        IdleRequest drop;drop.drop=true;drop.work.bank=bank;
        std::optional<IdleRequest> old;
        if(worker.try_submit(std::move(drop),old)){outstanding=true;owns=false;}
    }
    // Between timer ticks a worker can already have replaced the inventory.
    // Read only its published spans, without waiting for the bank or rendering.
    ram::Report latest(const ram::Report& report,std::uint64_t expected) const {
        if(!active)return {};
        if(report && report->epoch==expected && report->current)return report;
        std::unique_lock<std::mutex> hold(bank->lock,std::try_to_lock);
        const auto fresh=hold?bank->frames.published():ram::Report{};
        return ruler::recover(active,bool(hold),fresh && fresh->epoch==expected,
                              fresh && fresh->current)?fresh:ram::Report{};
    }
    void poll(const Work& w,IdleInput input,bool eligible,bool foreground,ram::Report& report) {
        const auto now=perf::ns();
        if(auto result=worker.try_take()) {
            outstanding=false;
            if(admission.current(submitted))reason=result->reason;
            if(result->report && result->report->epoch==w.coverage_epoch) {
                saved=result->saved;
                stats.hits+=result->stats.hits;stats.writes+=result->stats.writes;
            }
            if(result->report && result->report->epoch==w.coverage_epoch && result->report->current) {
                report=result->report;
                if(result->rendered && (report->bytes==ram::Bytes(w.render_width())*w.render_height()*4 ||
                   result->shared || (selection.count && ram::contiguous(*report,selection)==selection.count &&
                   ram::contiguous(*report,{0,ram::Bytes(end)})==ram::Bytes(end)))) {
                    clog::emit(clog::Level::trace,"viewer","Idle cache ready",
                        "frames="+std::to_string(report->frames)+" bytes="+std::to_string(report->bytes)+
                        " shared="+std::to_string(result->shared)+" raw_hit="+std::to_string(result->raw));
                }
            }
            next=std::max(next,now+result->delay_ms*std::uint64_t(1'000'000));
        }
        const auto rate=w.snap->scene.frame_rate;
        const auto range=ram::selection(input.left,input.right,rate);
        const auto extent=ram::selection(0,input.end,rate);
        const auto length=std::max(ram::Index(extent.count),range.first+ram::Index(range.count));
        active=eligible && length>0;
        if(epoch!=w.coverage_epoch || !active){report.reset();saved.reset();}
        // Clocked playback can inherit a manual loop without returning its
        // first per-frame result. Read only immutable metadata, never wait.
        if(active && (!report || !report->current))report=latest(report,w.coverage_epoch);
        if(foreground || input.busy || !active || epoch!=w.coverage_epoch || !(range==selection) || end!=length)
            interrupt();
        epoch=w.coverage_epoch;selection=range;end=length;
        if(owns && (w.project!=project || w.root!=root || (w.options.preview_quota && w.options.preview_quota->pressured()))) {
            discard();return;
        }
        if(w.job){owns=false;return;} // foreground takes the bank on its worker
        // The ordinary renderer may take a completed manual cache on
        // its next request, before we see any reply or get an idle turn.
        // Arrange cleanup even if that reply is superseded by a tab close.
        if(active && foreground && w.options.preview_quota->limit(ram::tier)) {
            owns=true;project=w.project;root=w.root;
        }
        if(outstanding || (active && now<next) || (!active && !owns))return;
        IdleRequest task;
        task.drop=!active;
        if(active) {
            task.work=w;task.selection=selection;task.end=end;
            task.cursor=std::clamp<ram::Index>((w.time*rate).floor(),0,end-1);
        }
        task.work.bank=bank;task.work.stamp={admission.epoch(),1,0,false};
        const auto stamp=task.work.stamp;
        std::optional<IdleRequest> replaced;
        if(worker.try_submit(std::move(task),replaced)) {
            submitted=stamp;
            outstanding=true;owns=active;project=w.project;root=w.root;
        }
    }
};
