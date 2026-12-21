#pragma once

#include "edit_state.hpp"

class MediaItem;

namespace reamier::host {

using SplitControls=std::map<std::string,std::map<std::string,std::string>>;

// Main-thread native calls only. A proved native split restores existing
// ReaMier curves from the full pre-edit state on both sides: native Split can
// otherwise change Bezier segment geometry. Missing effects are created only
// on a newly born child with split-copy explicitly disabled and an empty chain.
// Missing/corrupt pre-edit state fails explicitly. Failed repairs roll back
// inserted effects and edited envelopes. Returns true if native state changed.
bool repair_split_take_fx(const std::vector<SplitInheritance>& splits,
                         const std::map<std::string, MediaItem*>& native_items,
                         SplitControls* copied=nullptr);

// After successful repair and capture, save complete native envelope state for
// the next edit. Writes only changed P_EXT:ReaMier.take_fx_state; caller owns the
// native Undo operation. Never call on a read-only render capture.
void remember_take_fx(const std::map<std::string, MediaItem*>& native_items);
void clear_take_fx_state(MediaItem* item);

} // namespace reamier::host
