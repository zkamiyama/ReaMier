// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "release_policy.hpp"
#include <filesystem>
#include <functional>
#include <memory>

namespace reamier::update {
using Tell=std::function<void(const std::string&)>;
using Ask=std::function<bool(const std::string&)>;
class Updater {
public:
    Updater();
    ~Updater();
    void check(const char* current,const char* resource,const Tell& tell);
    void poll(const Ask& ask,const Tell& tell);
    void stop() noexcept;
private:
    struct State;
    std::unique_ptr<State> state;
};
// A local diagnostic entry point; shares the production file lock and hashing.
bool verify_local_installer(const std::filesystem::path&,const Digest&,std::uint64_t size);
}
