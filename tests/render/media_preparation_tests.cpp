// SPDX-License-Identifier: Unlicense
#include "../../src/host/media_preparation.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <thread>

using namespace reamier;
using namespace reamier::host;
namespace fs = std::filesystem;

namespace {
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
std::string bytes(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}
}

int main(int argc, char** argv) {
    try {
        if (argc != 4) throw std::runtime_error("usage: media_preparation_tests FIXTURES SCRIPT PYTHON");
        const auto root = fs::u8path(argv[1]);
        const auto source = (root / "red.mkv").u8string();
        const auto original = bytes(fs::u8path(source));
        MediaPreparation queue(argv[2], (root / "prepared cache").u8string(), argv[3]);
        require(!queue.query(source, Rational(25)), "query should not implicitly enqueue");
        require(queue.request(source, Rational(25)).asset.state == MediaState::preparing,
                "initial request must enqueue without waiting for media");
        queue.request(source, Rational(25));
        queue.wait_until_idle();
        const auto result = queue.query(source, Rational(25));
        require(result.has_value(), "completed result missing");
        if (result->asset.state != MediaState::ready) throw std::runtime_error(result->error);
        require(queue.generation() == 1, "duplicate requests must share a single job");
        require(result->asset.width == 16 && result->asset.height == 16, "prepared dimensions wrong");
        require(result->asset.frame_rate == Rational(25), "stored frame rate wrong");
        require(result->asset.normalization_start == Time(0), "normalization origin wrong");
        require(result->asset.logical_extent == std::optional<TimeRange>(TimeRange{0, 1}), "logical extent wrong");
        require(result->asset.content_hash.size() == 64 && result->original_content_hash.size() == 64, "content hashes missing");
        require(result->asset.path != source && fs::is_regular_file(fs::u8path(result->asset.path)), "derived file wrong");
        require(result->original_path == fs::absolute(fs::u8path(source)).lexically_normal().u8string(), "original reference changed");
        require(bytes(fs::u8path(source)) == original, "preparation mutated original Sound media");
        require(queue.request(source, Rational(25)).asset.state == MediaState::ready, "ready job reran unexpectedly");
        require(queue.generation() == 1, "ready request changed completion generation");
        queue.retry(source, Rational(25));
        queue.wait_until_idle();
        require(queue.generation() == 2, "explicit retry did not complete");
        require(queue.query(source, Rational(25))->manifest_path == result->manifest_path, "identical preparation did not reuse immutable derivative");
        const auto missing = (root / "missing.mov").u8string();
        queue.request(missing, Rational(25));
        queue.wait_until_idle();
        const auto failure = queue.query(missing, Rational(25));
        require(failure && failure->asset.state == MediaState::failed && !failure->error.empty(), "missing file failure not reported");
        require(queue.request(missing, Rational(25)).asset.state == MediaState::failed, "failure retried automatically");
        require(queue.generation() == 3, "failed request started an implicit retry loop");
        queue.retry(missing, Rational(25));
        queue.wait_until_idle();
        require(queue.generation() == 4, "explicit failed-job retry did not run");
        const auto old_time = fs::last_write_time(fs::u8path(source));
        fs::copy_file(root / "blue.mkv", fs::u8path(source), fs::copy_options::overwrite_existing);
        fs::last_write_time(fs::u8path(source), old_time + std::chrono::seconds(2));
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        bool changed = false;
        while (std::chrono::steady_clock::now() < deadline) {
            const auto update = queue.query(source, Rational(25));
            if (update && update->asset.state == MediaState::failed) throw std::runtime_error(update->error);
            if (update && update->asset.state == MediaState::ready && update->asset.content_hash != result->asset.content_hash) {
                require(update->asset.path != result->asset.path, "changed original reused an old immutable derivative");
                changed = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        require(changed, "background source watcher did not prepare changed media");
        require(queue.generation() >= 6, "source change must invalidate before publishing a new ready derivative");
        const auto slow_cache = root / "slow-cache";
        auto slow = std::make_unique<MediaPreparation>((root / "slow_normalizer.py").u8string(),
            slow_cache.u8string(), argv[3], "ffmpeg", "ffprobe", std::chrono::seconds(60));
        slow->request(source, Rational(25));
        const auto started_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (!fs::exists(slow_cache / "started") && std::chrono::steady_clock::now() < started_deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        require(fs::exists(slow_cache / "started"), "cancellation fixture did not start");
        const auto stopped = std::chrono::steady_clock::now();
        slow.reset();
        require(std::chrono::steady_clock::now() - stopped < std::chrono::seconds(5),
                "destruction did not cancel and join its own normalization process");
        std::cout << "Media preparation queue, metadata, duplicate, retry, source-change, cancellation, and original-preservation checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Media preparation test failed: " << error.what() << '\n';
        return 1;
    }
}
