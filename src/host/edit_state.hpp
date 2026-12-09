// SPDX-License-Identifier: Unlicense
#pragma once

#include "reamier/model.hpp"

#include <map>
#include <string>

namespace reamier::host {

struct ReconciledEditState {
    std::map<std::string, std::string> item_state;
    std::string track_state;
};

// Input Clip fades are the currently observed native manual fade handles. Output
// fades are visual phase ranges, which may extend outside a split child's range.
// Source/time observations use the host adapter's 1ns quantization. A proved
// split restores the prior exact mapping and canonical touching boundaries;
// the original native observations are retained separately for later captures.
// Persist item_state as P_EXT:ReaMier.visual_state and track_state as
// P_EXT:ReaMier.transitions in the same host Undo operation as the native edit.
// Parsing/reconciliation is transactional: failure leaves current unchanged.
ReconciledEditState reconcile_edits(
    VideoTrack& current,
    const std::map<std::string, std::string>& item_saved_json,
    const std::string& track_saved_json);

} // namespace reamier::host
