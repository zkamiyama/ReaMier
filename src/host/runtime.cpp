// SPDX-License-Identifier: Unlicense
#include "runtime.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace reamier::host {
RenderWorker::RenderWorker() : thread_([this] { run(); }) {}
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
Frame RenderWorker::render(std::shared_ptr<const PreparedProject> project, double time, double fps) {
    if (!std::isfinite(time) || !std::isfinite(fps) || fps <= 0)
        throw std::invalid_argument("Invalid host video timestamp or frame rate");
    if (!project) throw std::runtime_error("Project snapshot is not ready");
    auto job = std::make_unique<Job>();
    job->time = time;
    job->fps = fps;
    auto result = job->result.get_future();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_)
            throw std::runtime_error("Project snapshot is not ready");
        job->project = std::move(project);
        jobs_.push_back(std::move(job));
    }
    wake_.notify_one();
    return result.get();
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
void RenderWorker::run() {
    std::unique_ptr<Renderer> renderer;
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
            const auto fps = scene.frame_rate.to_double();
            if (std::abs(job->fps - fps) > 1e-5)
                throw std::runtime_error("Render FPS changed; prepare the project at the requested FPS");
            const double grid = job->time * fps;
            if (std::abs(grid) > 1e12)
                throw std::runtime_error("Host video timestamp is outside the supported frame range");
            const auto index = static_cast<std::int64_t>(std::llround(grid));
            const bool on_grid = std::abs(grid - static_cast<double>(index)) <= 1e-5;
            if (!prepared.automation.empty() && !on_grid)
                throw std::runtime_error("Host requested a time outside the prepared automation frame grid");
            const auto render_time = on_grid ? frame_time(index, scene.frame_rate) : Time::from_seconds(job->time);
            auto apply = [&](std::vector<Effect>& effects) {
                for (auto& effect : effects) {
                    for (const auto& curve : prepared.automation) {
                        if (curve.effect_id != effect.id) continue;
                        const auto offset = index - curve.first_frame;
                        if (curve.values && offset >= 0 && static_cast<std::size_t>(offset) < curve.values->size())
                            effect.parameters[curve.parameter_id] = (*curve.values)[static_cast<std::size_t>(offset)];
                    }
                }
            };
            for (auto& track : scene.tracks) {
                apply(track.effects);
                for (auto& clip : track.clips) if (clip.range.contains(render_time))
                    apply(clip.effects);
            }
            if (!renderer) renderer = std::make_unique<Renderer>();
            job->result.set_value(renderer->render(scene, render_time));
        } catch (...) {
            job->result.set_exception(std::current_exception());
        }
    }
}
} // namespace reamier::host

