// SPDX-License-Identifier: Unlicense
#include "runtime.hpp"
#include <future>
#include <iostream>
#include <stdexcept>

using namespace reamier;
using namespace reamier::host;
void check(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
int main() {
    try {
        RenderWorker worker;
        int project_identity = 0;
        auto first = std::make_shared<PreparedProject>();
        first->scene.width = 8; first->scene.height = 8;
        first->scene.frame_rate = {30000,1001}; first->revision = 1;
        worker.publish(&project_identity, first);
        auto acquired = worker.snapshot(&project_identity);
        auto second = std::make_shared<PreparedProject>(*first);
        second->scene.width = 16; second->revision = 2;
        worker.publish(&project_identity, second);
        const auto retained = worker.render(acquired, frame_time(10, first->scene.frame_rate).to_double(), first->scene.frame_rate.to_double());
        check(retained.width == 8 && acquired->revision == 1, "Captured pixels and revision must refer to the same immutable scene");
        auto queued = std::async(std::launch::async, [&] {
            return worker.render(worker.snapshot(&project_identity), 0, second->scene.frame_rate.to_double());
        });
        check(queued.get().width == 16, "New render must use the newly acquired scene");
        worker.forget(&project_identity);
        check(!worker.snapshot(&project_identity), "Closed project must no longer be discoverable");
        check(worker.render(acquired, 0, first->scene.frame_rate.to_double()).width == 8,
              "An acquired immutable render survives removal of the project lookup");
        bool failed = false;
        try { worker.render(&project_identity, 0, 30); } catch (const std::exception&) { failed = true; }
        check(failed, "A new request for a closed project must fail");
        std::cout << "Runtime snapshot lifetime and generation checks passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
