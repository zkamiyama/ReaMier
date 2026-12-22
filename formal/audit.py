"""Check the transitive axioms of every named model theorem using Lean."""
import pathlib
import re
import subprocess
import sys

model = pathlib.Path("Model.lean").read_text()
names = re.findall(r"^theorem (\w+)", model, re.M)
required = set("""value_ladder_rebase value_ladder_conserves_pixels value_ladder_residual_bound updater_only_official updater_verified updater_confirmed slot_attached slot_shared_last slot_preferred reset_discards stale_layout layout_restored scrub_stale scrub_other scrub_end workspace_menu_empty workspace_menu_bounded numeric_stale numeric_preview numeric_invalid numeric_noop numeric_ready effect_controls_value_visible effect_controls_keys_partition effect_controls_label_room effect_controls_editable_single_row effect_controls_warning_separate_row split_control_unmodified split_control_rebound package_input_in_bounds remap_requires_owned_control reference_past_bounded reference_future_one_step spatial_package_bounds package_id_isolated package_stream_limit text_mask_bound empty_text_mask path_handle_budget path_no_pair handle_axis_delta handle_axis_identity sibling_no_reverse sibling_isolation sample_stale sample_transparent single_block_translation disabled_similarity guide_slot_bound guide_slot_invalid handles_bounded shape_hold_ids shape_hold_dimension shape_matching ghost_record_limit gradient_wipe_inputs guide_export_clean guide_other_stage guide_mode_unknown audio_bins_fit audio_legacy upstream_bound upstream_cycle sample_limit sample_reject stop_payload_bound grid_width_rejected grid_height_rejected gaussian_tap_in_record guide_locked guide_playing guide_roi stop_ordered stop_duplicate slot_unique slot_missing slot_ambiguous held_before held_at_or_after replay_no_front replay_track_only replay_lower temporal_no_spatial_pipeline temporal_strict_prefix temporal_missing opening_support earlier_in_range earlier_exact earlier_boundary private_video exposed_video recover_video stack_rejected stack_restored video_moved warmup_complete warmup_pending catalog_roundtrip catalog_generic catalog_outside_chain global_source_covered stream_read_bound stream_no_overlap stream_pending stream_retired stream_audio_tail neighborhood_support separable_zero_still_stores separable_axis_order separable_one_precision_write separable_vertical_support separable_unsharp_unchanged spatial_not_over spatial_low_nibble spatial_accumulation_bound spatial_accumulation_composes spatial_strip_contains mosaic_center_bounded mosaic_half_extent point_reject_oversized point_unknown point_not_fused point_materialize kernel_barrier wait_hardware wait_steady wait_bounded kernel_solid output_external output_display output_raw output_row kernel_capacity kernel_reject kernel_prefix kernel_order kernel_split kernel_stale kernel_fallback panel_audio panel_closed panel_video panel_fallback wipe_left wipe_right difference_both roi_excludes_end roi_empty inspect_full viewer_transform_required viewer_inverse viewer_nested viewer_export viewer_closed viewer_isolation workspace_roundtrip workspace_closed walk_bound no_cycle preserved no_dangling nested_save undo_redo
partition trim stale reorder isolated allocation_safe undo_edit roundtrip conflict
export_safe closed_root reject_external nested_time parent_scope project_dags refuse_delete retained invalidated cache_safe keep_world precompose_samples organize_frames fork_original switch_tab save_frames av_sync manual_transition disable_auto master_export proxy_fallback separate_comps stretch_order remap_independent bypass_native remap_turn projection_preserves_sample render_stack_order render_stack_complete reuse_safe missing_preserves plugin_clear midpoint_frame working_root working_explicit working_reject bypass_view scene_view same_scene frame_precision exr_requires_source finish_cpu exr_gpu reject_lossy_fx hybrid_fx no_unready_preview no_cpu_preview_handle no_feedback no_mask_alias no_null_output packed_bound reserve_limit host_flush empty_batch stripe_bound stripe_progress full_region software_only sample_identity evicted_sample reject_unbound_textures reject_dynamic_uniforms avoid_stateful avoid_preview no_old_snapshot no_old_settings no_wrong_time retry_decreases no_partial_retry output_bounded same_node local_headroom lut_extent preserve_upload fresh_upload demand_priority join_prediction playback_never_waits export_never_substitutes no_stale_completion cache_bounded export_full_size export_bypasses_archive reject_old_cache split_budget roi_contains halo_composes lut_buffer_bound submitted_stays_live bank_exclusive protect_other_apps pair_independent no_pair_under_pressure ofx_sample_sound bake_master bake_missing demand_progress demand_no_self demand_contains job_bound job_unique job_cancel job_dependency proxy_exact no_future_resume no_stale_resume independent_order
reject_back_edge single_owner join_in_flight failed_unchanged stale_unchanged
demand_before_prediction both_budgets release_restores shared_core shared_extension
missing_feature_fence no_wait_api_fence no_ambiguous_features no_inferred_feature
submit_failure_preserves accepted_advances no_signal_wrap signal_bounded await_own_signal completed_no_wait
no_early_recycle increasing_signal strict_survives stale_stops replay_suffix
ordered_parallel intact_proxy no_stale_history playback_progress drop_old_queue identical_exports capture_not_shared
terminal_progress bounded_fanout expanding_needs_fuel suffix_preserved canonical_replay prior_is_canonical cpu_stripe_progress stripe_disjoint stripe_cover fallback_order fallback_terminates fallback_explicit hardware_first software_second cpu_last loader_absent loader_partial loader_preserves_order
fx_envelope_visibility_absent fx_envelope_visibility_roundtrip
scalar_curve_bound_exclusive scalar_curve_missing_blocked scalar_curve_static_no_bridge scalar_curve_first_key scalar_curve_legacy_edit
effect_label_bad_metadata effect_label_out_of_palette effect_label_unrelated effect_label_selected""".split())
if not required.issubset(names):
    sys.exit(f"Missing proofs: {required.difference(names)}")
for file in pathlib.Path(".").glob("*.lean"):
    if re.search(r"\b(sorry|admit|axiom|native_decide)\b", file.read_text()):
        sys.exit(f"Unverified declaration or tactic in {file}")
path = pathlib.Path(sys.argv[1]) / "Audit.lean"
path.write_text("import Model\n" + "".join(f"#print axioms ReaMier.{n}\n" for n in names))
output = subprocess.check_output(["lean", str(path)], text=True)
for n in names:
    match = re.search(rf"'ReaMier\.{n}' (?:does not depend on any axioms|depends on axioms: \[([^\]]*)\])", output)
    if not match or set((match[1] or "").split(", ")) - {"", "propext", "Quot.sound", "Classical.choice"}:
        sys.exit(f"Unexpected trust dependency for {n}\n{output}")
print(f"{len(names)} proofs checked")
