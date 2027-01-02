# D3D12 driver on Triton's translation (DDI 0082)

[GarnetWoA](https://github.com/GarnetWoA/GarnetWoA) · [Installation guide](https://github.com/GarnetWoA/GarnetWoA/blob/main/docs/INSTALL.md)

Development source for the [Adreno 710 graphics stack](https://github.com/GarnetWoA/GarnetWoA#graphics). A standalone checkout lacks some required build inputs.

## Offline build

Keep Adreno710-KMD and Adreno710-D3D11 beside this checkout. Link
`.deps/ov` to the D3D11 WDK overlay and `.deps/inputs` to the private
snapshot containing `triton/`, `d3d12umddi.h`, `ddi/`, `headers/`,
`directx/`, `include/`, `vulkan/`, `amdgpu_wddm_vkd3d.dll` and
`libvulkan_freedreno.dll`. The hosted-queue Turnip library is specific
to D3D12. Both companion DLLs are checked against pinned hashes.

Run `bash build.sh installed NEW_DIR` or `bash build.sh PROBE.exe NEW_DIR`
with llvm-mingw 20261215 UCRT, llvm-readobj and Python 3. Triton objects
are temporary. The generated DDI slots must match `triton-slots.inc`.
Phone trials: `run.sh` and `run-suite.sh` need sibling `GarnetWoA` (lock
and FREE check) and `Adreno710-KMD` (phone link). Run only one phone trial at a time.

`companions.sh engine|turnip|tests|samples NEW_DIR` rebuilds the two
companion DLLs, the test suite and the DirectX samples from `.deps/source`
(GarnetLab `inputs/d3d12-source`) and compares them with the originals.
It shows the inputs at their old paths in a bubblewrap sandbox without
network. `check` only tests the inputs.

## Historical experiments (original lab paths)

- `triton/`, `dxbc-spirv/`: MIT code of others, edits in `triton/CHANGES.md`. `winsys.h`, `backend.h`, `umd.cpp`,
  `scope-table.h`: ours (device, memory, queues, fences, caps).
- `triton-build.sh`: compiles Triton. `build.sh <probe.exe> <out dir>`: driver bound to one test program. `HOT=1`:
  diagnostic build, each call with its arguments and the address of a crash in `d12copy.log`.
- `engine/`, `turnip/`: rebuilt libraries with our patches (`bundle.patch`; `queues16.patch` plus the count, now 24, in
  `tu_umd.h`). Sources stay in `../2026-12-25-engine` and `../2026-12-25-queues/work`.
- `run.sh <out dir> <new evidence dir>`: one phone trial, about 1 min (compute, triangle, cube).
- `run-suite.sh <out dir> <new evidence dir> [names]`: vkd3d-proton tests, ONE AT A TIME (user, 2026-12-27), 25 s limit
  (longest finished one: 24.3 s). `ETW=1`: Windows' own reasons (`JournalEntry`). `WARN=1`: engine warnings, 3 s more each.
  `out-control`: same tests with vkd3d-proton and no driver of ours. Never edit a script while it runs: copy it first.
- Build 7: 23 queues and bundle fix. Cube PASS. Do not run 7h: its exception handler outlives the DLL. Use 8h or later for diagnostics.
- From build 12 use `engine12/` (`engine/bundle.patch` plus `engine12/cpu-linear.patch` in the same engine tree). The CPU-visible linear path preserves writes across first use. Build 13 answers the initial allocation query before Windows fixes the layout. `../2026-12-27-texture/` checks the CPU and GPU views independently.
- From `out-suite8` (normal) use `../2026-12-26-reference/vkd3d-tests-bounded/build.sh`: same suite with the trailing UAV buffer check bounded in uint32 words. Original exe retained for comparison. Build 9: `clear-state.patch` against the local Triton copy.
- From build 17 use `engine17/` (`engine16/cpu-dimensions.patch`, `engine17/sample-positions.patch`, same engine tree). `build.sh installed <new dir>`: the package's driver; `new.sh` of Adreno710-KMD builds it for every package. HKLM\SOFTWARE\Garnet\D3D12: `Off=1` disables it, `Log=1` writes %TEMP%\d12-<program>.log. Two Turnips in the package: the D3D12 one has the hosted queues and no disk cache of its own; one DLL for both needs a CTS run.
- Shared resources (15): the DDI has no shared flag, so every kernel resource carries its description (`Share`) and the opener places it again. Direct3D 11 opens only linear surfaces, so SIMULTANEOUS_ACCESS 2D textures are linear. CPU textures (16): linear only on CPU-visible or cross-adapter heaps, at most 256 subresources. Probes: `../2026-12-27-shared/`, `../2026-12-27-cputex/`, `../2026-12-27-msaa/`. `compare.sh <A> <B>`: tests whose result changed.
- Builds 19 to 22 (2026-12-27), each adds one thing: 19 level 11_1; 20 `turnip20/` (vkd3d profile) and shader model 6.5; 21 variable rate shading tier 1; 22 view instancing tier 2. OBSERVED with 22: `phone-50-level`, `phone-50-full` (12 min). Level 11_1 withdrawn (user, 2026-12-27): it needs forced sample counts up to 16 and with a render target, Turnip has 1, 2, 4 without one.
- Build 23: `turnip23/` offers any border colour (`border.patch`), 512 KiB per device.
- **Build 24 = 23 at level 11_0, and a pipeline the engine refuses gives E_OUTOFMEMORY** (E_INVALIDARG removed the device: 8 forced samples without target). `phone-51-level` PASS, `phone-52-border`. `out-installed24` is in 0.0.78.0. Sources before it: `before24/`. For 20 to 22 use `before19/build20-22.sh`.
- Build 25: `engine25/view-loop.patch`, on E_NOTIMPL a view instancing pipeline is made again with the draw loop. `phone-53-view`: `test_view_instancing` passes. In 0.0.79.0. `suite.ps1` takes `-Config` (`CONFIG=`).
- Build 27, in 0.0.83.0: ExecuteIndirect with state changes, `../2026-12-27-dgc/README.md`. `phone-59-focus`: 145 of 146.
- State of every failing test: `TESTS.md`. Order of events: per-boot log, entries "Triton".
- `offered()` in `umd.cpp` is a copy of the engine's caps: read the `engine D3D12_OPTIONS` lines again after an engine or
  Turnip change.
- `DESKTOP=1 bash run.sh <out> <new evidence dir>` runs the bound probe on the interactive desktop, alone in `app/` since `phone-23-gears`. `../2026-12-27-present/`: creation, `visible/` for one BGRA8 flip, `flip/` for six distinct frames, `gears/` for the bounded LGPL demo. Only linear surfaces verified at bind can be presented. DXGI gave no distinct present bit, so the path also affects simple committed BGRA8 render targets.
- Not offered: tiled resources, ray tracing, mesh shaders, SM above 6.5, level above 11_0.
- Phone folders `C:\drivers\garnet-d12-*` deleted 2026-12-27 (28); the 55 files that were only there (all of `phone-6` results,
  compute logs, ETW traces) are in `../2026-12-27-phone-leftovers/`.

## License

Original project code and documentation are available under the [MIT license](LICENSE).
Keep the copyright and permission notices when redistributing copies or substantial portions.
Preserve the [Triton](TRITON-LICENSE) and [DXBC-SPIRV](dxbc-spirv/LICENSE) licenses. External libraries retain their own terms.
