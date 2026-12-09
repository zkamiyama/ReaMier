// SPDX-License-Identifier: Unlicense
#pragma once

#include "reamier/model.hpp"

#include <map>
#include <string>

namespace reamier::host {

struct SplitInheritance {
    std::string parent_item_id;
    std::string parent_take_id;
    std::string child_item_id;
    std::string child_take_id;
    // Positive native Take-envelope time displacement. Source reverse does not
    // reverse a Take FX envelope's coordinate system.
    Time envelope_time_delta;
};

struct ReconciledEditState {
    std::map<std::string, std::string> item_state;
    std::string track_state;
    // Only newly born children of a proved partition with the original
    // Item/Take owner still present. Empty on subsequent captures or ordinary
    // copies, so an intentional later FX deletion cannot trigger inheritance.
    std::vector<SplitInheritance> new_split_children;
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
