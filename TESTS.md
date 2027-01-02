# Test state of the D3D12 driver

vkd3d-proton suite, 632 tests in `tests.txt`, one process each, 25 s limit, on the phone. **Last full run
(2026-12-27): 566 without failures** (some with skips), 66 that fail, crash or time out. WHEA 0. Later fixes were
checked by rerunning only the affected tests, not with a new full run: 60 remain, listed below. `compare.sh <A> <B>` lists the tests that changed between two runs.

## Expected (2)

- `test_vrs_clip_distance` (6 failures): the test uses a per-primitive rate (tier 2) and checks only tier 1.
- `test_execute_indirect_state` (2 failures; 3 with `force_raw_va_cbv`): test bug. It writes out of bounds, the
  compiler drops the store, and the test expects 2064 where 64 is right.

`test_custom_border_color_limits` and `test_custom_border_color_limits_compute` (listed below): exactly 1024
failures each is expected, the test uses 5120 colours and Turnip has 4096.

## Open: pass without our driver, not explained by Windows (8)

The control is vkd3d-proton beside the program on Turnip, without this driver.

- `test_depth_stencil_sampling`: stencil reads one clear late; the test moves only the depth plane to a readable
  state (INFERRED misuse).
- `test_stencil_load`: same as `test_depth_stencil_sampling`.
- `test_stress_suballocation`: over 25 s; the control passes; cause UNKNOWN.
- `test_planar_video_formats`: Map(NULL), and Windows wants level 12 for NV12 with mips.
- `test_root_signature_embedded`: pipeline refused by Windows (no root signature found, signature mismatch);
  probably its rules.
- `test_raytracing_create_root_signature_from_subobject`: cause UNKNOWN.
- `test_misc_agility_sdk_feature_checks`: expects a newer Direct3D than the one in Windows (INFERRED).
- `test_unusual_builtin_stage_io_dxbc`: OBSERVED crash in `dxilconv.dll+0xc26b8`, predicted by
  `d3d12_pso.c:5452`.

## Refused by Windows itself (12)

OBSERVED in the runtime's ETW journal (`JournalEntry`) before any call of ours: states without the matching
resource flag, wrong topology type with tessellation, work in a suspended render pass (message 1207),
D3D12SDKPath without developer mode. vkd3d does not check these rules. Nothing to fix here.

`test_sdk_configuration_set_sdk_path` `test_sdk_configuration1` `test_device_factory_create_device` `test_device_configuration` `test_nop_tessellation_shaders` `test_quad_tessellation_wrong_pso_topology_dxbc` `test_quad_tessellation_wrong_pso_topology_dxil` `test_renderpass_resolve_suspend_resume` `test_conservative_ssbo_vectorization_dxbc_heap_desc` `test_conservative_ssbo_vectorization_dxbc_root_desc` `test_conservative_ssbo_vectorization_dxil_heap_desc` `test_conservative_ssbo_vectorization_dxil_root_desc`

## Fail without our driver too (38)

OBSERVED in the control: Turnip, engine, kernel driver or the test. Known kinds: small f16 values flushed to zero
(INFERRED: Turnip offers shaderDenormPreserveFloat16 only from A8XX, `tu_device.cc:1062`; not our translation),
custom border colour limits, line coverage, 3D slice views, predication, timestamp frequency and calibration
(probably the kernel driver, INFERRED), out of memory or timeouts in stress tests. Look only if a program needs them.

`test_device_factory` `test_create_committed_resource` `test_fence_pending_signal_cpu_rewind_plain` `test_fence_pending_signal_cpu_rewind_shared` `test_shader_instructions` `test_shader_instructions_dxil` `test_query_timestamp` `test_resolve_non_issued_query_data` `test_suballocate_small_textures_size` `test_conditional_rendering` `test_clock_calibration` `test_open_heap_from_address` `test_undefined_structured_raw_read_typed_dxbc` `test_undefined_structured_raw_read_typed_dxil` `test_stress_suballocation_multithread` `test_stress_suballocation_rebar` `test_stress_fallback_render_target_allocation_device` `test_map_texture_validation` `test_uav_3d_sliced_view` `test_fence_wait_robustness` `test_fence_wait_robustness_shared` `test_concurrent_signal_stress` `test_fp16_rounding_behavior_legacy` `test_line_rasterization` `test_heap_non_zeroed_behavior_stress` `test_committed_non_zeroed_behavior_stress` `test_placed_msaa_alignment_workaround` `test_custom_border_color_limits` `test_custom_border_color_limits_compute` `test_use_before_alloc_stress` `test_deferred_clears` `test_byte_buffer_addressing_wrap` `test_query_heap_cpu_resolve_timestamp` `test_copy_block_spam` `test_misaligned_root_desc_dxbc` `test_misaligned_root_desc_dxil` `test_precise_mad_dxbc` `test_precise_mad_dxil`

## Crashes and timeouts

Some of the tests above crash (16). INFERRED: the test goes on after an error and uses an object it does not have.

- Windows rules: `test_nop_tessellation_shaders`, `test_quad_tessellation_wrong_pso_topology_*` (2),
  `test_conservative_ssbo_vectorization_*` (4), `test_placed_msaa_alignment_workaround`,
  `test_renderpass_resolve_suspend_resume`.
- Load, also without our driver: `test_fence_wait_robustness`, `test_fence_wait_robustness_shared`,
  `test_use_before_alloc_stress` (device reset), `test_stress_suballocation_multithread` (MapGpuVirtualAddress
  C0000001; address space used up, INFERRED).
- Also without our driver: `test_conditional_rendering` (predicated copies are not skipped),
  `test_query_heap_cpu_resolve_timestamp` (no Device15).
- `test_unusual_builtin_stage_io_dxbc`: inside dxilconv.dll.

Five exceed the 25 s limit: `test_stress_suballocation`, `test_stress_fallback_render_target_allocation_device`,
`test_concurrent_signal_stress`, `test_heap_non_zeroed_behavior_stress`, `test_committed_non_zeroed_behavior_stress`.

## Test build

The suite is vkd3d-proton's, with one correction: the trailing UAV buffer check of the clear test is bounded in
uint32 words (the original could read 2 MiB from a 1 MiB buffer). Its sources and build inputs are not in the
public clone (see `companions.sh`).
