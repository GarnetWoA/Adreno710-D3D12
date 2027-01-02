# D3D12 driver on Triton's translation (DDI 0082)

[GarnetWoA](https://github.com/GarnetWoA/GarnetWoA) · [Installation guide](https://github.com/GarnetWoA/GarnetWoA/blob/main/docs/INSTALL.md)

The Direct3D 12 user-mode driver of the [Adreno 710 graphics stack](https://github.com/GarnetWoA/GarnetWoA#graphics), native ARM64.
`garnet_d3d12umd.dll` translates the DDI with Triton and calls the vkd3d-proton engine
(`amdgpu_wddm_vkd3d.dll`) on its own Turnip (`garnet_d3d12vk.dll`), over the
[miniport](https://github.com/GarnetWoA/Adreno710-KMD).

## Status

Stable in GPU driver package 0.0.128.0, tested on one phone. GPU development is closed.
Registered for every ARM64 program. Per-test results: [TESTS.md](TESTS.md).

- Feature level 11_0, shader model 6.5, variable rate shading tier 1, view instancing tier 2, any border colour
  (512 KiB per device), ExecuteIndirect with state changes.
- ExecuteIndirect signatures that change a root CBV also need `VKD3D_CONFIG=force_raw_va_cbv`. It is off; set it per
  program if needed (cost not measured).
- Not offered: tiled resources, ray tracing, mesh shaders, shader models above 6.5, feature level above 11_0.
  Level 11_1 needs forced sample counts up to 16 and with a render target; Turnip has 1, 2, 4 without one.

## Get a built driver

There are no binary releases. [The GPU section of the installation guide](https://github.com/GarnetWoA/GarnetWoA/blob/main/docs/INSTALL.md#8-optional-gpu-driver)
builds and installs the driver package. [tools/gpu/README.md](https://github.com/GarnetWoA/GarnetWoA/blob/main/tools/gpu/README.md)
builds all four GPU components from pinned public commits.

## Registry switches

DWORD values in `HKLM\SOFTWARE\Garnet\D3D12`: `Off=1` leaves every program without this driver; `Log=1` writes
`%TEMP%\d12-<program>.log`.

## Develop

A public clone does not build on its own and has no host tests. `build.sh` needs sibling checkouts of
Adreno710-KMD and Adreno710-D3D11, llvm-mingw 20261215 UCRT, llvm-readobj, Python 3, and two ignored links:

- `.deps/ov`: the D3D11 WDK header overlay.
- `.deps/inputs`: `triton/`, `d3d12umddi.h`, `ddi/`, `headers/`, `directx/`, `include/`, `vulkan/`,
  `amdgpu_wddm_vkd3d.dll` and `libvulkan_freedreno.dll` (the Turnip with hosted queues, only for D3D12).

The kit assembles all of it from public pins. `build.sh` then checks both companion DLLs against pinned hashes.

```bash
bash build.sh installed NEW_DIR   # the package's driver
bash build.sh PROBE.exe NEW_DIR   # a driver bound to one test program
```

The generated DDI slots must match `triton-slots.inc`. `HOT=1` logs each call with its arguments and the
address of a crash in `d12copy.log`.

These need inputs or a lab that the public clone lacks:

- `companions.sh engine|turnip|tests|samples NEW_DIR` rebuilds the companion DLLs, the test suite and the DirectX
  samples from a private snapshot (`.deps/source`) and compares them with the originals.
- `run.sh <out dir> <new evidence dir>` (one trial; `DESKTOP=1` on the interactive desktop) and `run-suite.sh
  <out dir> <new evidence dir> [names]` (vkd3d-proton tests; `ETW=1`, `WARN=1`, `CONFIG=`) drive the maintainer's
  phone through sibling `GarnetWoA` and `Adreno710-KMD`. `compare.sh <A> <B>` lists tests whose result changed.

Phone rules: one trial at a time and one test at a time (25 s limit); never retry a failed run unchanged; never
edit a script while it runs.

## Contracts

- `winsys.h`, `backend.h`, `umd.cpp` and `scope-table.h` are ours (device, memory, queues, fences, caps);
  `dxbc-spirv/` is third-party MIT code. Triton comes from the inputs, with local edits (`clear-state.patch` forwards
  ClearState).
- `offered()` in `umd.cpp` is a copy of the engine's caps: read the engine's `D3D12_OPTIONS` again after an engine
  or Turnip change.
- The DDI has no shared flag, so every kernel resource carries its description (`Share`) and the opener places it
  again. Direct3D 11 opens only linear surfaces, so SIMULTANEOUS_ACCESS 2D textures are linear.
- CPU textures are linear only on CPU-visible or cross-adapter heaps, with at most 256 subresources. The initial
  allocation query must already report the linear layout, before Windows fixes it.
- Only linear surfaces verified at bind can be presented. DXGI gives no distinct present bit, so this path also
  affects simple committed BGRA8/RGBA8 render targets.
- A pipeline the engine refuses returns E_OUTOFMEMORY: E_INVALIDARG removes the device.
- Do not leave a process-wide exception handler installed: it can outlive the DLL.
- The package holds two Turnips: the D3D12 one has the hosted queues and no disk cache of its own. Merging them
  needs a CTS run.

## License

Original project code and documentation are available under the [MIT license](LICENSE).
Keep the copyright and permission notices when redistributing copies or substantial portions.
Preserve the [Triton](TRITON-LICENSE) and [DXBC-SPIRV](dxbc-spirv/LICENSE) licenses. External libraries retain their own terms.
