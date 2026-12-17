#pragma once
// SPDX-License-Identifier: Unlicense
#include "reamier/bridge_api.h"
#include "reamier/model.hpp"
#include "reamier/renderer.hpp"
#include <condition_variable>
#include <deque>
#include <future>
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

struct PreparedProject {
    Scene scene;
    std::vector<SampledParameter> automation;
    std::uint64_t revision = 0;
    std::string error;
    bool native_background = true;
    std::set<std::string> watched_sources;
    std::map<std::string, std::string> media_errors;
    std::string export_error;
    std::size_t non_visual_items = 0;
    bool pending = false;
    void isolate_unavailable_media();
    std::map<std::string,std::string> proxies;
    std::string video_source(const std::string& clip, const std::string& master, bool preview) const {
        if (preview) {
            auto found=proxies.find(clip);
            if (found!=proxies.end()) return found->second;
        }
        return master;
    }
    bool ready() const { return error.empty() && export_error.empty() && !pending; }
};

// The worker never calls REAPER APIs. All host state and automation are captured
// by the main thread before publishing an immutable PreparedProject.
class RenderWorker {
public:
    explicit RenderWorker(RendererOptions options = {});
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
        bool preview;
        bool offline=false, speculative=false;
        RendererOptions options;
        std::uint64_t configuration_generation = 0;
        std::promise<std::pair<Frame, std::string>> result;
    };
    void run();
    std::mutex mutex_;
    std::condition_variable wake_;
    std::map<void*, std::shared_ptr<const PreparedProject>> projects_;
    std::map<void*, std::string> errors_;
    std::deque<std::unique_ptr<Job>> jobs_;
    bool stopping_ = false;
    RendererOptions options_;
    std::uint64_t configuration_generation_ = 1;
    RendererDiagnostics diagnostics_;
    std::thread thread_;
};

} // namespace reamier::host
