#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export LEAN_PATH="$tmp"
python3 ../tools/generate_point_effects.py --check
python3 ../tests/parameter_schema.py
"${CXX:-c++}" -std=c++17 -I../include -I../src/host -I../src/render -fsyntax-only ../src/host/viewer.cpp
"${CXX:-c++}" -std=c++17 -I../include ../tests/effect_contract.cpp -o "$tmp/effects"
"$tmp/effects"
"${CXX:-c++}" -std=c++17 -I../include ../tests/temporal.cpp -o "$tmp/temporal"
"$tmp/temporal"
"${CXX:-c++}" -std=c++17 -I../src/host ../tests/host/video_stack.cpp -o "$tmp/stack"
"$tmp/stack"
(cd .. && "${REAMIER_LUA:-lua5.4}" tests/host/motion.lua && "${REAMIER_LUA:-lua5.4}" tests/host/easing_panel.lua)
"${REAMIER_LUA:-lua5.4}" ../tests/host/easing_graph.lua
"${CXX:-c++}" -std=c++17 -I../include ../tests/working.cpp ../src/core/model.cpp -o "$tmp/working"
"$tmp/working"
"${CXX:-c++}" -std=c++17 -I../src/host ../tests/host/release_policy.cpp -o "$tmp/update-policy"
"$tmp/update-policy"
lean -DwarningAsError=true -o "$tmp/Model.olean" Model.lean
python3 audit.py "$tmp"
lean -DwarningAsError=true --run Oracle.lean > "$tmp/cases" || { tail -n 30 "$tmp/cases" >&2; exit 1; }
"${CXX:-c++}" -std=c++17 -I../include -I../src/host compare.cpp ../src/core/model.cpp ../src/host/edit_state.cpp -o "$tmp/compare"
"$tmp/compare" < "$tmp/cases"
"${CXX:-c++}" -std=c++17 -I../include ../tests/host/preview_sync.cpp -o "$tmp/preview-sync"
"$tmp/preview-sync"
"${CXX:-c++}" -std=c++17 -I../src/host ../tests/host/inline_settings.cpp -o "$tmp/inline-settings"
"$tmp/inline-settings"
(cd .. && "${REAMIER_LUA:-lua5.4}" tests/host/inline_editor.lua "$tmp/cases" &&
  "${REAMIER_LUA:-lua5.4}" tests/host/inline_settings.lua &&
  "${REAMIER_LUA:-lua5.4}" tests/host/composition_settings.lua &&
  "${REAMIER_LUA:-lua5.4}" tests/host/font_picker.lua)
(cd .. && "${REAMIER_LUA:-lua5.4}" tests/host/ui_scale.lua "$tmp/cases")
(cd .. && "${REAMIER_LUA:-lua5.4}" tests/host/panel_scale.lua)
"${CXX:-c++}" -std=c++17 -I../src/host ../tests/host/ruler.cpp -o "$tmp/ruler"
"$tmp/ruler"
"${CXX:-c++}" -std=c++17 -I../src/host ../tests/host/tab_strip.cpp -o "$tmp/tab-strip"
"$tmp/tab-strip"
"${CXX:-c++}" -std=c++17 -pthread -I../src/host -I../include ../tests/host/item_thumbnail.cpp ../src/core/model.cpp -o "$tmp/thumb"
"$tmp/thumb"
"${CXX:-c++}" -std=c++17 -I../src/host ../tests/host/toolbar_profile.cpp -o "$tmp/toolbar-profile"
"$tmp/toolbar-profile" "$tmp"
"${CXX:-c++}" -std=c++17 -I../include -I../src/host ../tests/host/viewer_scope.cpp ../src/core/model.cpp -o "$tmp/viewer-scope"
"$tmp/viewer-scope"
for part in store settings key; do
  "${CXX:-c++}" -std=c++17 -I../include -I../src/host "../tests/host/viewer_disk_$part.cpp" ../src/core/model.cpp -o "$tmp/disk-$part"
  "$tmp/disk-$part"
done
"${REAMIER_LUA:-lua5.4}" ../tests/host/fixed_vector.lua "$tmp/cases"
lean -DwarningAsError=true --run NumericOracle.lean > "$tmp/numeric"
"${REAMIER_LUA:-lua5.4}" ../tests/host/numeric_contract.lua "$tmp/numeric"

"${REAMIER_LUA:-lua5.4}" ../tests/host/effect_controls_interaction.lua "$tmp/cases"

"${REAMIER_LUA:-lua5.4}" ../tests/host/value_ladder_interaction.lua

lean -DwarningAsError=true --run EffectLabelOracle.lean > "$tmp/effect-labels"
"${REAMIER_LUA:-lua5.4}" ../tests/host/effect_labels.lua "$tmp/effect-labels"

"${REAMIER_LUA:-lua5.4}" ../tests/host/grouped_color_interaction.lua

lean -DwarningAsError=true --run ToneOracle.lean > "$tmp/tone"
"${REAMIER_LUA:-lua5.4}" ../tests/host/tone_oracle.lua "$tmp/tone"

lean -DwarningAsError=true --run ToneChannelsOracle.lean > "$tmp/tone-channels"
"${REAMIER_LUA:-lua5.4}" ../tests/host/tone_channels.lua "$tmp/tone-channels"

lean -DwarningAsError=true --run ToneAlphaOracle.lean > "$tmp/tone-alpha"
"${REAMIER_LUA:-lua5.4}" ../tests/host/tone_alpha.lua "$tmp/tone-alpha"

# Project presentation decisions use Lua in the host, not a parallel C++ implementation.
lean -DwarningAsError=true --run ProjectPanel.lean > "$tmp/project-panel"
(cd .. && "${REAMIER_LUA:-lua5.4}" tests/host/project_panel.lua "$tmp/project-panel")

lean -DwarningAsError=true --run EffectScaleOracle.lean > "$tmp/effect-scale"
"${REAMIER_LUA:-lua5.4}" ../tests/host/effect_panel_scale.lua "$tmp/effect-scale"

lean -DwarningAsError=true --run EffectCatalogOracle.lean > "$tmp/effect-catalog"
"${REAMIER_LUA:-lua5.4}" ../tests/host/effect_catalog.lua "$tmp/effect-catalog"

"${REAMIER_LUA:-lua5.4}" ../tests/host/color_ramp.lua

lean -DwarningAsError=true --run EffectSelectionOracle.lean > "$tmp/effect-selection"
"${REAMIER_LUA:-lua5.4}" ../tests/host/effect_selection.lua "$tmp/effect-selection"

python3 ../tools/generate_ui_theme.py --check
lean -DwarningAsError=true --run AppearanceOracle.lean > "$tmp/appearance"
"${CXX:-c++}" -std=c++17 -I../src/host ../tests/host/ui_theme.cpp -o "$tmp/theme"
"$tmp/theme" < "$tmp/appearance"
"${REAMIER_LUA:-lua5.4}" ../tests/host/ui_theme.lua "$tmp/appearance"

lean -DwarningAsError=true --run InspectorTintOracle.lean > "$tmp/inspector-tint"
"${REAMIER_LUA:-lua5.4}" ../tests/host/effect_controls_theme.lua "$tmp/inspector-tint"

lean -DwarningAsError=true --run ProjectDensityOracle.lean > "$tmp/project-density"
(cd .. && "${REAMIER_LUA:-lua5.4}" tests/host/project_density.lua "$tmp/project-density")

lean -DwarningAsError=true --run StudioStatusOracle.lean > "$tmp/studio-status"
"${CXX:-c++}" -std=c++17 -I../src/host ../tests/host/studio_status.cpp -o "$tmp/studio-status-test"
"$tmp/studio-status-test" < "$tmp/studio-status"

lean -DwarningAsError=true --run GradientRampOracle.lean > "$tmp/gradient-ramp-directions"
"${REAMIER_LUA:-lua5.4}" ../tests/host/ramp_directions.lua "$tmp/gradient-ramp-directions"

lean -DwarningAsError=true --run CommandLogOracle.lean > "$tmp/command-log"
"${CXX:-c++}" -std=c++17 -pthread -I../src/host ../tests/host/command_log.cpp -o "$tmp/command-log-test"
"$tmp/command-log-test" < "$tmp/command-log"
(cd .. && "${REAMIER_LUA:-lua5.4}" tests/host/command_log.lua)

"${CXX:-c++}" -std=c++17 ../tests/host/media_log_policy.cpp -o "$tmp/media-log-policy"
"$tmp/media-log-policy"

lean -DwarningAsError=true --run ViewerPerfOracle.lean > "$tmp/viewer-perf"
"${CXX:-c++}" -std=c++17 -pthread -I../include -I../src/host ../tests/host/viewer_perf.cpp -o "$tmp/viewer-perf-test"
"$tmp/viewer-perf-test" < "$tmp/viewer-perf"
python3 ../tests/test_viewer_trace.py

"${CXX:-c++}" -std=c++17 -pthread -I../include -I../src/host ../tests/host/viewer_clock.cpp ../src/core/model.cpp -o "$tmp/viewer-clock"
"$tmp/viewer-clock"
"${CXX:-c++}" -std=c++17 -pthread -I../include -I../src/host ../tests/host/preview_playback.cpp -o "$tmp/preview-playback"
"$tmp/preview-playback"

lean -DwarningAsError=true --run ViewerRequestOracle.lean > "$tmp/viewer-request"
"${CXX:-c++}" -std=c++17 -pthread -I../src/host ../tests/host/viewer_requests.cpp -o "$tmp/viewer-request-test"
"$tmp/viewer-request-test" --oracle < "$tmp/viewer-request"

"${CXX:-c++}" -std=c++17 -I../include -I../src/host ../tests/host/viewer_input.cpp ../src/core/model.cpp -o "$tmp/viewer-input"
"$tmp/viewer-input"
"${CXX:-c++}" -std=c++17 -I../include -I../src/host ../tests/host/viewer_drag.cpp ../src/core/model.cpp -o "$tmp/viewer-drag"
"$tmp/viewer-drag"
"${CXX:-c++}" -std=c++17 -I../src/host ../tests/host/viewer_viewport.cpp -o "$tmp/viewer-viewport"
"$tmp/viewer-viewport"

lean -DwarningAsError=true --run ViewerLeaseOracle.lean > "$tmp/viewer-lease"
"${CXX:-c++}" -std=c++17 -I../include ../tests/render/preview_lease_policy.cpp -o "$tmp/viewer-lease-test"
"$tmp/viewer-lease-test" < "$tmp/viewer-lease"

lean -DwarningAsError=true --run ViewerResidentOracle.lean > "$tmp/viewer-resident"
"${CXX:-c++}" -std=c++17 -I../src/render ../tests/render/viewer_resident_policy.cpp -o "$tmp/viewer-resident-test"
"$tmp/viewer-resident-test" < "$tmp/viewer-resident"

lean -DwarningAsError=true --run ViewerRamOracle.lean > "$tmp/viewer-ram"
"${CXX:-c++}" -std=c++17 -I../src/render ../tests/render/viewer_ram_policy.cpp -o "$tmp/viewer-ram-test"
"$tmp/viewer-ram-test" < "$tmp/viewer-ram"

lean -DwarningAsError=true --run PreviewQuotaOracle.lean > "$tmp/preview-quota"
"${CXX:-c++}" -std=c++17 -pthread -I../include ../tests/render/preview_ram_quota_policy.cpp -o "$tmp/preview-quota-test"
"$tmp/preview-quota-test" < "$tmp/preview-quota"

lean -DwarningAsError=true --run HeapQuotaOracle.lean > "$tmp/heap-quota"
"${CXX:-c++}" -std=c++17 -pthread -I../include ../tests/render/vulkan_heap_quota_policy.cpp -o "$tmp/heap-quota-test"
"$tmp/heap-quota-test" < "$tmp/heap-quota"

lean -DwarningAsError=true --run NativeCoverageOracle.lean > "$tmp/native-coverage"
"${CXX:-c++}" -std=c++17 -pthread -I../include ../tests/host/native_coverage.cpp ../src/core/model.cpp -o "$tmp/native-coverage-test"
"$tmp/native-coverage-test" < "$tmp/native-coverage"
(cd .. && "${REAMIER_LUA:-lua5.4}" tests/host/workspace.lua)

# Isolated source-side policy. This does not alter the Viewer oracle.
lean -DwarningAsError=true --run OriginalAheadPolicy.lean > "$tmp/original-ahead"
"${CXX:-c++}" -std=c++17 -I../src/render ../tests/render/original_ahead_policy.cpp -o "$tmp/original-ahead-test"
"$tmp/original-ahead-test" < "$tmp/original-ahead"
(cd .. && "${REAMIER_LUA:-lua5.4}" tests/host/effect_conditions.lua)
