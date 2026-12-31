# Test state of the D3D12 driver, 2026-12-27

**Current: `phone-49-full` (17), 566/632 without failures** (some with skips), 44 failed at case level, 17 crashes, 5 timeouts, WHEA 0; one process at a time, 25 s limit. Installed for every program from 0.0.74.0 (build 18 = 17 without the program gate). `compare.sh <A> <B>` lists changed tests: against `phone-30-full` (13) 23 changed, all for the better.
Every one of the 66 is in one of the three lists below.

Rounds before: `phone-30-full` (13) 548; `phone-24-full` (11) and `phone-18-full` (9) 545; builds 1 to 6 together 542.

## Builds 22 and 24 against `phone-49-full` (2026-12-27)

`phone-50-full` (22): again 566/44/17/5. Fixed: `test_sampler_rounding` (275 failures before), `test_shader_fp16`, `test_structured_buffer_addressing_wrap`; `test_byte_buffer_addressing_wrap` fails instead of crashing. Now run and pass: `sm62_denorm`, `sm65_wave_intrinsics`, `vrs_depth_write_*`, `vrs_sample_mask`, `stencil_export_*`. New failures, all skipped before:
- `test_vrs_clip_distance` (6): the test uses a per-primitive rate, which is tier 2, and checks only tier 1. Expected.
- `test_view_instancing` (4): real gap, see README, Next.
- `test_view_instancing_indirect_state` (crash): the command signature is refused (ExecuteIndirect), the test goes on with NULL. Expected.

`phone-52-border` (24): `test_sampler_border_color` and `test_custom_border_color_srgb` pass. `test_custom_border_color_limits*`: exactly 1024 failures each is expected: 5120 colours, Turnip has 4096.

## The 17 crashes

INFERRED: the test goes on after an error and uses an object it does not have. First error and Windows' reason per test: `phone-45-crash/fail.zip`.
- Breaks a rule of Windows: `test_nop_tessellation_shaders`, `test_quad_tessellation_wrong_pso_topology_*` (2), `test_conservative_ssbo_vectorization_*` (4), `test_placed_msaa_alignment_workaround`, `test_renderpass_resolve_suspend_resume` (GPU work while the pass is suspended, message 1207).
- Load, also without our driver: `test_fence_wait_robustness`, `test_fence_wait_robustness_shared`, `test_use_before_alloc_stress` (device reset), `test_stress_suballocation_multithread` (MapGpuVirtualAddress C0000001; address space used up, INFERRED).
- `test_conditional_rendering`: predicated copies are not skipped. `test_byte_buffer_addressing_wrap`: compute pipeline refused, 0x80070057. `test_query_heap_cpu_resolve_timestamp`: no Device15. All three also without our driver.
- `test_unusual_builtin_stage_io_dxbc`: inside dxilconv.dll.

## Open: pass on the control, not explained by Windows (9)

- `test_depth_stencil_sampling`: stencil reads one clear late; the test moves only the depth plane to a readable state (INFERRED misuse)
- `test_stencil_load`: same as `test_depth_stencil_sampling`
- `test_stress_suballocation`: over 25 s; the control passes; cause UNKNOWN
- `test_planar_video_formats`: same Map(NULL), and Windows wants level 12 for NV12 with mips
- `test_root_signature_embedded`: pipeline refused by Windows (no root signature found, signature mismatch); probably its rules
- `test_structured_buffer_addressing_wrap`: PSO creation E_INVALIDARG, test then binds a null PSO (`d3d12_robustness.c:2232`). SM limit suspected.
- `test_raytracing_create_root_signature_from_subobject`: cause UNKNOWN
- `test_misc_agility_sdk_feature_checks`: expects a newer Direct3D than the one in Windows (INFERRED)
- `test_unusual_builtin_stage_io_dxbc`: OBSERVED dxilconv.dll+0xc26b8, predicted by `d3d12_pso.c:5452`.

## Refused by Windows itself (12)

OBSERVED in the runtime journal (`phone-10-etw`, `phone-45-crash`, event `JournalEntry`) before any call of ours: states without the matching resource flag, wrong topology type with tessellation, work in a suspended render pass, D3D12SDKPath without developer mode. vkd3d does not check these rules. Nothing to fix here.
Until build 16 this list also held 14 resolve and copy tests: wrong, our driver did not offer sample positions tier 1, which region resolve needs.

`test_sdk_configuration_set_sdk_path` `test_sdk_configuration1` `test_device_factory_create_device` `test_device_configuration` `test_nop_tessellation_shaders` `test_quad_tessellation_wrong_pso_topology_dxbc` `test_quad_tessellation_wrong_pso_topology_dxil` `test_renderpass_resolve_suspend_resume` `test_conservative_ssbo_vectorization_dxbc_heap_desc` `test_conservative_ssbo_vectorization_dxbc_root_desc` `test_conservative_ssbo_vectorization_dxil_heap_desc` `test_conservative_ssbo_vectorization_dxil_root_desc`

## Fail without our driver too (45)

OBSERVED with vkd3d-proton beside the program on the Turnip of 0.0.71.0 (`phone-8-control`): Turnip, engine, kernel driver or the test. Known kinds: small f16 values flushed to zero (INFERRED: Turnip offers shaderDenormPreserveFloat16 only from A8XX, `tu_device.cc:1062`; not our translation), custom border colours, line coverage, sampler rounding, 3D slice views, `ExecuteIndirect` that changes root arguments or vertex buffers, predication, timestamp frequency and calibration (probably the kernel driver, INFERRED), out of memory in stress tests. Look only if a program needs them.

`test_device_factory` `test_create_committed_resource` `test_fence_pending_signal_cpu_rewind_plain` `test_fence_pending_signal_cpu_rewind_shared` `test_shader_instructions` `test_shader_instructions_dxil` `test_query_timestamp` `test_resolve_non_issued_query_data` `test_execute_indirect_multi_dispatch_root_constants` `test_execute_indirect_multi_dispatch_root_descriptors` `test_execute_indirect_state_vbo_offsets` `test_suballocate_small_textures_size` `test_conditional_rendering` `test_sampler_border_color` `test_clock_calibration` `test_open_heap_from_address` `test_undefined_structured_raw_read_typed_dxbc` `test_undefined_structured_raw_read_typed_dxil` `test_stress_suballocation_multithread` `test_stress_suballocation_rebar` `test_stress_fallback_render_target_allocation_device` `test_shader_fp16` `test_map_texture_validation` `test_uav_3d_sliced_view` `test_fence_wait_robustness` `test_fence_wait_robustness_shared` `test_concurrent_signal_stress` `test_fp16_rounding_behavior_legacy` `test_line_rasterization` `test_sampler_rounding` `test_heap_non_zeroed_behavior_stress` `test_committed_non_zeroed_behavior_stress` `test_placed_msaa_alignment_workaround` `test_custom_border_color_limits` `test_custom_border_color_limits_compute` `test_custom_border_color_srgb` `test_use_before_alloc_stress` `test_deferred_clears` `test_byte_buffer_addressing_wrap` `test_query_heap_cpu_resolve_timestamp` `test_copy_block_spam` `test_misaligned_root_desc_dxbc` `test_misaligned_root_desc_dxil` `test_precise_mad_dxbc` `test_precise_mad_dxil`

## Notes by build

- `phone-15-handler` (8h): `test_create_command_queue`, `test_reset_command_allocator`, `test_queue_wait` PASS after removing the diagnostic exception handler on close. Seven cases reached CloseAdapter on 7h, six stopped crashing on 8h.
- `phone-16-bounded` (8): same three PASS. `test_clear_unordered_access_view_buffer` PASS with a test correction only. OBSERVED exe+15dff0 reads 4 bytes per iteration; `d3d12_clear.c:777` used the UAV element size for the trailing word count. The R16 case could read 2 MiB from 1 MiB. Keep this separate from driver gains.
- `phone-17-clear` (9): `test_uninit_root_parameters` PASS. In 8h Windows sent `pfnClearRootArguments` after setting constants, Triton ignored it; 9 forwards ClearState. Initial pipeline, allocator reset and bounded clear also PASS.
- `out-suite9g` uses `../2026-12-26-reference/vkd3d-tests-guarded/build.sh`. In addition to the bound, stop at two existing skips and at one failed pipeline assertion. No feature credit for skips.
- `phone-25-texture` (11h), `phone-26-linear` (12h), `phone-27-layout` (13h): simple RGBA8 UNORM textures 4/33/65 x 37. The first two failed Map(NULL). Reporting the linear layout before creation made Map, CPU readback with untouched padding and GPU readback pass. `phone-28-texture` (13) passes `test_map_resource`, `test_read_write_subresource_2d`, `test_read_subresource_rt`. `phone-29-gears`: 120 presents, image and motion PASS.
- Build 14: RGBA8 back buffers accepted beside BGRA8 (`winsys.h`, `display`). DirectX samples in RGBA8 (`../2026-12-27-dxsamples-rgba`): 10 of 12 run, static ones equal to WARP. `phone-31-gears` PASS, `phone-32-texture` as build 13. The other two (`phone-33-*`): nBodyGravity is a bug of the sample (uses `Barrier()` without checking support), runs with that line fixed (`../2026-12-27-nbody-fixed`). ExecuteIndirect that changes root arguments needs `VK_EXT_device_generated_commands`, absent in Turnip: we refuse it instead of drawing wrong. Will not be done (user, 2026-12-27).
