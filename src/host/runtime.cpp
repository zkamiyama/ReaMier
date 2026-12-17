// SPDX-License-Identifier: Unlicense
#include "runtime.hpp"
#include "edit_policy.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace reamier::host {
std::optional<double> SampledParameter::sample(double frame) const {
    if (!values || values->empty() || !std::isfinite(frame)) return std::nullopt;
    const double local = frame - static_cast<double>(first_frame);
    if (local < 0 || local > static_cast<double>(values->size() - 1)) return std::nullopt;
    const auto i = static_cast<std::size_t>(local);
    const double a = (*values)[i];
    if (i + 1 == values->size() || local == i) return a;
    return a + ((*values)[i + 1] - a) * (local - i);
}

// Run once after edit reconciliation. Keep participants and dissolve phases
// intact while a source is offline. Both compositors use the enabled member
// at full strength when the other side of a dissolve is absent.
void PreparedProject::isolate_unavailable_media() {
    for (auto& track : scene.tracks) {
        if (!visible_track(scene,track)) continue;
        for (auto& clip : track.clips) {
            if (!clip.enabled || clip.kind != LayerKind::media) continue;
            const auto& asset = find_media(scene, clip.source_id);
            if (asset.state == MediaState::ready) continue;
            clip.enabled = false;
            if (asset.state == MediaState::preparing) pending = true;
            else if (export_error.empty()) {
                const auto detail = media_errors.find(asset.id);
                export_error = detail == media_errors.end() ? "Unavailable video: " + asset.id : detail->second;
            }
        }
    }
}

RenderWorker::RenderWorker(RendererOptions options) : options_(options), thread_([this] { run(); }) {
    diagnostics_.requested_backend = options.backend;
    diagnostics_.fallback_reason = "Renderer has not rendered a frame yet";
}
RenderWorker::~RenderWorker() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
    }
    wake_.notify_all();
    thread_.join();
}
void RenderWorker::publish(void* project, std::shared_ptr<const PreparedProject> state) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto old = projects_.find(project);
    const auto last = errors_.find(project);
    if (old != projects_.end() && last != errors_.end() && state->export_error.empty() &&
        last->second == old->second->export_error) errors_.erase(last);
    projects_[project] = std::move(state);
}
void RenderWorker::forget(void* project) {
    std::lock_guard<std::mutex> lock(mutex_);
    projects_.erase(project);
    errors_.erase(project);
}
std::shared_ptr<const PreparedProject> RenderWorker::snapshot(void* project) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = projects_.find(project);
    return it == projects_.end() ? nullptr : it->second;
}
Frame RenderWorker::render(void* project, double time, double fps) {
    return render(snapshot(project), time, fps);
}
Frame RenderWorker::render(std::shared_ptr<const PreparedProject> project, double time, double fps,
                           bool offline, std::string* warning) {
    if (!std::isfinite(time) || !std::isfinite(fps) || fps <= 0)
        throw std::invalid_argument("Invalid host video timestamp or frame rate");
    if (!project) throw std::runtime_error("Project snapshot is not ready");
    auto job = std::make_unique<Job>();
    job->time = time;
    if (offline && !project->ready()) {
        if (!project->error.empty()) throw std::runtime_error(project->error);
        throw std::runtime_error(project->export_error.empty() ? "Video preparation is still in progress" : project->export_error);
    }
    job->preview = !offline && warning;
    auto result = job->result.get_future();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_)
            throw std::runtime_error("Project snapshot is not ready");
        job->project = std::move(project);
        job->options = options_;
        job->configuration_generation = configuration_generation_;
        jobs_.push_back(std::move(job));
    }
    wake_.notify_one();
    auto completed = result.get();
    if (warning) *warning = std::move(completed.second);
    return std::move(completed.first);
}
void RenderWorker::error(void* project, const std::string& message) {
    std::lock_guard<std::mutex> lock(mutex_);
    errors_[project] = message.substr(0, 4096);
}
std::string RenderWorker::last_error(void* project) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = errors_.find(project);
    return it == errors_.end() ? std::string{} : it->second;
}
void RenderWorker::clear_error(void* project) {
    std::lock_guard<std::mutex> lock(mutex_);
    errors_.erase(project);
}
void RenderWorker::reset_renderer() {
    std::lock_guard<std::mutex> lock(mutex_);
    ++configuration_generation_;
}
void RenderWorker::configure(RendererOptions options) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (options_.backend == options.backend && options_.allow_software_vulkan == options.allow_software_vulkan &&
        options_.software_only==options.software_only && options_.tile_rows==options.tile_rows) return;
    options_ = options;
    ++configuration_generation_;
}
RendererOptions RenderWorker::configuration() {
    std::lock_guard<std::mutex> lock(mutex_);
    return options_;
}
RendererDiagnostics RenderWorker::diagnostics() {
    std::lock_guard<std::mutex> lock(mutex_);
    return diagnostics_;
}
void RenderWorker::run() {
    std::unique_ptr<Renderer> renderer;
    std::uint64_t renderer_generation = 0;
    for (;;) {
        std::unique_ptr<Job> job;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            wake_.wait(lock, [this] { return stopping_ || !jobs_.empty(); });
            if (stopping_ && jobs_.empty()) return;
            job = std::move(jobs_.front());
            jobs_.pop_front();
        }
        try {
            const auto& prepared = *job->project;
            if (!prepared.error.empty()) throw std::runtime_error(prepared.error);
            Scene scene = prepared.scene;
            if (job->preview && !prepared.proxies.empty())
                for (auto& track : scene.tracks) for (auto& clip : track.clips)
                    if (clip.kind==LayerKind::media)
                        clip.source_id=prepared.video_source(clip.id,clip.source_id,job->preview);
            const auto fps = scene.frame_rate.to_double();
            const double grid = job->time * fps;
            if (std::abs(grid) > 1e12)
                throw std::runtime_error("Host video timestamp is outside the supported frame range");
            const auto index = static_cast<std::int64_t>(std::llround(grid));
            const bool on_grid = std::abs(grid - static_cast<double>(index)) <= 1e-5;
            const auto render_time = on_grid ? frame_time(index, scene.frame_rate) : Time::from_seconds(job->time);
            scene.animation = [&](const std::string& id, const std::string& param, Time time) -> std::optional<double> {
                for (const auto& curve : prepared.automation)
                    if (curve.effect_id == id && curve.parameter_id == param)
                        return curve.sample(time.to_double() * fps);
                return std::nullopt;
            };
            auto apply = [&](std::vector<Effect>& effects) {
                for (auto& effect : effects) {
                    for (const auto& curve : prepared.automation) {
                        if (curve.effect_id != effect.id) continue;
                        if (const auto value = curve.sample(on_grid ? static_cast<double>(index) : grid))
                            effect.parameters[curve.parameter_id] = *value;
                    }
                }
            };
            for (auto& track : scene.tracks) {
                apply(track.effects);
                for (auto& clip : track.clips) if (clip.owner.empty() && clip.range.contains(render_time))
                    apply(clip.effects);
            }
            if (!renderer || renderer_generation != job->configuration_generation) {
                renderer.reset();
                renderer = std::make_unique<Renderer>(job->options);
                renderer_generation = job->configuration_generation;
            }
            std::string warning;
            auto frame = job->preview ? renderer->preview(scene, render_time, warning)
                                      : renderer->render(scene, render_time);
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (may_report(bool(renderer), job->configuration_generation, configuration_generation_))
                    diagnostics_ = renderer->diagnostics();
            }
            job->result.set_value({std::move(frame), std::move(warning)});
        } catch (...) {
            if (renderer) {
                std::lock_guard<std::mutex> lock(mutex_);
                if (may_report(bool(renderer), job->configuration_generation, configuration_generation_))
                    diagnostics_ = renderer->diagnostics();
            }
            job->result.set_exception(std::current_exception());
        }
    }
}
} // namespace reamier::host
