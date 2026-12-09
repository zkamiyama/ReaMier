#pragma once
// SPDX-License-Identifier: Unlicense
#include <chrono>
#include <atomic>
#include <string>
#include <vector>
namespace reamier::host {
struct ProcessResult { int exit_code; std::string output; };
// Executes argv directly. No shell, command substitution, or inherited stdin.
ProcessResult run_process(const std::vector<std::string>& argv,
                          std::chrono::seconds timeout = std::chrono::seconds(3600),
                          const std::atomic<bool>* cancel = nullptr);
}
