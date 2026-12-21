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
    // Pretend to be a platform launcher that exited successfully without
    // executing the Python code. Do not assert any vendor-specific behavior.
    if(argc>1 && std::string(argv[1])=="-X") return 0;
    try {
        if (argc != 4) throw std::runtime_error("usage: media_preparation_tests FIXTURES SCRIPT PYTHON");
        const auto root = fs::u8path(argv[1]);
        const auto source = (root / "red.mkv").u8string();
        const auto original = bytes(fs::u8path(source));
        {
            const std::string reason = "Explicit FFmpeg tool selection is invalid; no native video fallback is available";
            MediaPreparation unavailable("not-executed.py", (root / "unavailable cache").u8string(),
                "not-executed-python", "not-executed-ffmpeg", "not-executed-ffprobe", std::chrono::seconds(1), reason);
            const auto failed = unavailable.request(source, Rational(25));
            require(failed.asset.state == MediaState::failed && failed.error == reason,
                    "backend-unavailable must fail the media request with its exact diagnostic");
            unavailable.wait_until_idle();
            require(unavailable.query(source, Rational(25))->error == reason,
                    "backend-unavailable diagnostic must remain queryable");
            require(!fs::exists(root / "unavailable cache"), "backend-unavailable must not run a fallback command");
            require(bytes(fs::u8path(source)) == original, "backend-unavailable must preserve original Sound media");
        }
        {
            MediaPreparation no_script((root / "missing-normalizer.py").u8string(),
                (root / "missing-script cache").u8string(), argv[3]);
            no_script.request(source, Rational(25));
            no_script.wait_until_idle();
            const auto failed=no_script.query(source, Rational(25));
            require(failed && failed->asset.state==MediaState::failed &&
                    failed->error.find("normalize_media.py")!=std::string::npos,
                    "missing preparation script must be actionable");
        }
        {
            MediaPreparation no_python(argv[2], (root / "missing-python cache").u8string(),
                (root / "missing-python.exe").u8string());
            no_python.request(source, Rational(25));
            no_python.wait_until_idle();
            const auto failed=no_python.query(source, Rational(25));
            require(failed && failed->asset.state==MediaState::failed &&
                    failed->error.find("REAMIER_PYTHON")!=std::string::npos,
                    "missing Python must be actionable before transcode");
        }
        {
            MediaPreparation inert_launcher(argv[2], (root / "inert Python cache").u8string(),
                fs::absolute(fs::u8path(argv[0])).u8string());
            inert_launcher.request(source, Rational(25));
            inert_launcher.wait_until_idle();
            const auto failed=inert_launcher.query(source, Rational(25));
            require(failed && failed->asset.state==MediaState::failed &&
                    failed->error.find("REAMIER_PYTHON")!=std::string::npos,
                    "zero exit cannot stand in for a functioning Python launcher");
            require(!fs::exists(root / "inert Python cache"),"invalid launcher must not touch media");
        }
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
        require(result->asset.normalized_frame_count == 25, "stored frame count was lost while loading the manifest");
        require(!result->asset.hold_last_frame_until, "video-only media gained an unbounded trailing hold");
        require(!result->asset.is_still_image, "ordinary video was misclassified as a still image");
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
        const auto tail_path = (root / "audio-tail.mkv").u8string();
        queue.request(tail_path, Rational(25));
        queue.wait_until_idle();
        const auto tail = queue.query(tail_path, Rational(25));
        if (!tail || tail->asset.state != MediaState::ready)
            throw std::runtime_error(tail ? tail->error : "Prepared audio-tail result is missing");
        require(tail->asset.normalization_start == Time(1, 2), "audio-tail normalization origin changed");
        require(tail->asset.logical_extent == std::optional<TimeRange>(TimeRange{Time(1, 2), Time(3, 2)}),
                "audio-tail extended the actual video presentation extent");
        require(tail->asset.hold_first_frame_before_start, "audio-tail lost its explicit leading hold");
        require(tail->asset.hold_last_frame_until == std::optional<Time>(Time(2)),
                "audio-tail finite source end was lost while loading the manifest");
        require(tail->asset.normalized_frame_count == 25, "audio-tail stored count incorrectly includes the held region");
        const auto still_path = (root / "still.png").u8string();
        const auto still_before = bytes(fs::u8path(still_path));
        queue.request(still_path, Rational(25));
        queue.wait_until_idle();
        const auto still = queue.query(still_path, Rational(25));
        if (!still || still->asset.state != MediaState::ready)
            throw std::runtime_error(still ? still->error : "Prepared PNG result is missing");
        require(still->asset.is_still_image, "verified PNG still semantics were lost while loading the manifest");
        require(still->asset.normalized_frame_count == 1 && !still->asset.hold_last_frame_until,
                "static image must retain its separate whole-Clip hold semantics");
        require(bytes(fs::u8path(still_path)) == still_before, "preparation changed the original still image");
        const auto audio_path = (root / "silence.wav").u8string();
        queue.request(audio_path, Rational(25));
        queue.wait_until_idle();
        const auto audio = queue.query(audio_path, Rational(25));
        require(audio && audio->audio_only && audio->error.empty() && !failure->audio_only,
                "Readable audio must be distinguished from missing or corrupt video");
        const auto stamp = queue.generation();
        fs::remove(fs::u8path(still->asset.path));
        const auto repair_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
        while (queue.generation() < stamp + 2 && std::chrono::steady_clock::now() < repair_deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        queue.wait_until_idle();
        const auto repaired = queue.query(still_path, Rational(25));
        require(repaired && repaired->asset.state == MediaState::ready && fs::exists(fs::u8path(repaired->asset.path))
                && repaired->asset.content_hash == still->asset.content_hash, "Removed cache did not self-heal");
        queue.retain({repaired->asset.id});
        require(!queue.query(audio_path, Rational(25)) && queue.query(still_path, Rational(25)),
                "Closing a project must release unused watches and keep shared assets");
        const auto slow_cache = root / "slow-cache";
        auto slow = std::make_unique<MediaPreparation>((root / "slow_normalizer.py").u8string(),
            slow_cache.u8string(), argv[3], "ffmpeg", "ffprobe", std::chrono::seconds(60));
        const auto slow_source=slow->request(source, Rational(25)).asset.id;
        const auto started_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (!fs::exists(slow_cache / "started") && std::chrono::steady_clock::now() < started_deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        require(fs::exists(slow_cache / "started"), "cancellation fixture did not start");
        const auto waiting_source=slow->request(tail_path, Rational(25)).asset.id;
        const auto scoped=slow->activity({slow_source,waiting_source});
        require(scoped.running && scoped.queued==1, "preparation must distinguish active from queued");
        require(!slow->activity({waiting_source}).running &&
                slow->activity({waiting_source}).queued==1, "other project's running source leaked into status");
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
