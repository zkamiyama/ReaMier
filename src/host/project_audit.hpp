// SPDX-License-Identifier: Unlicense
#pragma once

class ReaProject;

namespace reamier::host {

// Main-thread, read-only validation. Call before converting sources or parking
// audio routing. A missing Master Bridge is allowed: preparation creates it.
// Render validation additionally requires an existing bridge to be active,
// serial, fully wet, and last in the enabled Master FX chain.
void audit_project(ReaProject* project, bool for_render = false);

} // namespace reamier::host
