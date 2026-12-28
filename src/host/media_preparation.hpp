#pragma once

#include "reamier/model.hpp"
#include "source_loading.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>

namespace reamier::host {

struct PreparationResult {
    MediaAsset asset;
    bool audio_only=false;
    std::string error;
    std::shared_ptr<source_loading::Job> loading;
};

// Worker-owned, read-only original-file inspection. No REAPER calls, child
// process, generated media, whole-file hash or persistent state. Frame reads
// occur on demand in the renderer. Legacy offline conversion is a separate CLI.
class MediaPreparation {
public:
    using OpenOriginal=std::function<PreparationResult(const std::string&,int,const std::atomic<bool>&)>;
    using IdentifyOriginal=std::function<std::optional<std::string>(const std::string&)>;
    explicit MediaPreparation(OpenOriginal,IdentifyOriginal={});
    ~MediaPreparation();
    MediaPreparation(const MediaPreparation&)=delete;
    MediaPreparation& operator=(const MediaPreparation&)=delete;

    PreparationResult request(const std::string& path,int video_ordinal=0);
    std::optional<PreparationResult> query(const std::string& path,int video_ordinal=0) const;
    PreparationResult retry(const std::string& path,int video_ordinal=0);
    std::uint64_t generation() const noexcept;

    void retain(const std::set<std::string>& live);
    void wait_until_idle(); // Explicit render/availability fence, not ordinary UI.
private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};
}
