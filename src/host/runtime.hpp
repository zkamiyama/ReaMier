#pragma once
#include "reamier/bridge_api.h"
#include "reamier/bridge_preview.hpp"
#include "reamier/model.hpp"
#include "reamier/renderer.hpp"
#include "source_loading.hpp"
#include <condition_variable>
#include <deque>
#include <future>
#include <functional>
#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>

namespace reamier::host {

struct SampledParameter {
    std::string effect_id;
    std::string parameter_id;
    std::int64_t first_frame = 0;
    std::shared_ptr<const std::vector<double>> values;
    std::optional<double> sample(double frame) const;
};

class PreviewPlayback;
struct PreparedProject {
    Scene scene;
    // Indices into this immutable snapshot. Never store a host handle.
    struct ThumbTrack {
        struct Item {
            int item;
            std::size_t clip,asset;
            double start,maxEnd;
            std::optional<std::size_t> remap;
        };
        int track;
        std::size_t layer;
        std::vector<Item> items;
    };
    std::vector<ThumbTrack> thumbs;
    std::vector<SampledParameter> automation;
    std::uint64_t revision = 0;
    std::string error;
    bool native_background = true;
    std::set<std::string> watched_sources;
    std::map<std::string, std::string> media_errors;
    std::map<std::string,std::shared_ptr<const source_loading::Job>> source_loading_jobs;
    std::vector<source_loading::Range> viewer_sources;
    std::string export_error;
    std::size_t non_visual_items = 0;
    bool pending = false;
    void isolate_unavailable_media();
    std::map<std::string,std::string> proxies;
    Scene::FloatBake preview_float{},export_float{};
    Scene::Bake preview_bake{}, export_bake{};
    std::string video_source(const std::string& clip, const std::string& master, bool preview) const {
        if (preview) {
            auto found=proxies.find(clip);
            if (found!=proxies.end()) return found->second;
        }
        return master;
    }
    // Live Bridge input only. Never serialized or consulted by offline rendering.
    std::shared_ptr<const PreviewPlayback> playback;
    double timeline_end=0;
    bool ready() const { return error.empty() && export_error.empty() && !pending; }
};

// The worker never calls REAPER APIs. All host state and automation are captured
// by the main thread before publishing an immutable PreparedProject.
class RenderWorker {
public:
    explicit RenderWorker(RendererOptions options = {},std::function<void()> before_preview = {});
    std::shared_ptr<const Frame> preview_now(void*,const std::shared_ptr<const PreparedProject>&,double,
                                             double fps=0,std::uint64_t generation=0);
    bool try_snapshot(void*,std::shared_ptr<const PreparedProject>&);
    bool take_refresh(){return refresh_.exchange(false);}
    std::uint64_t preview_size();
    ~RenderWorker();
    RenderWorker(const RenderWorker&) = delete;
    RenderWorker& operator=(const RenderWorker&) = delete;
    void publish(void* project, std::shared_ptr<const PreparedProject> snapshot);
    void forget(void* project);
    std::shared_ptr<const PreparedProject> snapshot(void* project);
    Frame render(void* project, double time, double fps);
    Frame render(std::shared_ptr<const PreparedProject> project, double time, double fps,
                 bool offline = false, std::string* warning = nullptr);
    void reset_renderer();
    void error(void* project, const std::string& message);
    std::string last_error(void* project);
    void clear_error(void* project);
    void configure(RendererOptions options);
    RendererOptions configuration();
    RendererDiagnostics diagnostics();
private:
    struct Job {
        std::shared_ptr<const PreparedProject> project;
        double time;
        bool preview=false;
        void* id=nullptr;
        std::uint64_t epoch=0;
        bool forecast=false;
        unsigned forecast_start=0;
        bool offline=false, speculative=false;
        RendererOptions options;
        std::uint64_t configuration_generation = 0;
        using Promise=std::promise<std::pair<Frame, std::string>>;
        Promise result;
        std::vector<Promise> followers;
    };
    void run();
    std::mutex mutex_;
    std::condition_variable wake_;
    std::map<void*, std::shared_ptr<const PreparedProject>> projects_;
    std::map<void*, std::string> errors_;
    std::deque<std::unique_ptr<Job>> jobs_;
    Job* exporting_=nullptr; // borrowed under mutex_ until the worker detaches followers
    std::uint64_t export_joins_=0;
    bool stopping_ = false;
    RendererOptions options_;
    std::uint64_t configuration_generation_ = 1;
    RendererDiagnostics diagnostics_;
    void invalidate_preview();
    void finish_preview(const Job&,std::shared_ptr<const Frame>,const std::string&,preview_ram::Lease prepaid={});
    struct Entry { std::shared_ptr<const Frame> frame; std::uint64_t touch; };
    std::map<double,Entry> hot_,retired_;
    std::vector<std::pair<double,std::shared_ptr<const Frame>>> evicted_;
    const PreparedProject* active_=nullptr;
    std::uint64_t cancelled_jobs_=0;
    std::uint64_t preview_hits_=0,preview_drops_=0,preview_fallbacks_=0,archive_hits_=0;
    std::uint64_t epoch_=1,running_=0,tick_=0,bytes_=0;
    double requested_=0,running_time_=0;
    // The live callback only updates a single slot. Allocate the Job and
    // copy potentially large options on its consumer, off the video thread.
    struct PreviewRequest {
        void* id;
        std::shared_ptr<const PreparedProject> project;
        double time;
        bool forecast;
    };
    std::optional<PreviewRequest> pending_;
    bridge_preview::Window window_;
    bool clock_current(const PreparedProject&) const;
    std::atomic<bool> refresh_{false};
    std::function<void()> before_preview_;
    std::thread thread_;
};

} // namespace reamier::host
