#!/bin/bash
set -euo pipefail
# Sourced by build.sh in a fresh private work directory.
flags=(-std=gnu2x -O1 -ffunction-sections -fdata-sections -DGARNET_D12_ONLY -D_WIN32_WINNT=0x0A00 -DNTDDI_VERSION=0x0A000000
    -I. -isystem "$dx" -isystem "$wdk" -Itriton -Itriton/include -Itriton/translate -Itriton/workaround)
sources=(triton/tritonDdiGen12_translate.c triton/tritonDdiGen12_workaround.c
    triton/translate/*12.c triton/translate/tritonDxil.c triton/translate/tritonHostCaps.c
    triton/workaround/tritonWaShader12.c triton/workaround/tritonWaRegistry.c
    triton/workaround/tritonWaCaps.c triton/workaround/tritonWaShader.c)
obj=obj-arm64; [ -z "${HOT:-}" ] || { obj=obj-hot; flags+=(-DTRITON_HOT_LOG); } # HOT=1: arguments of calls in the log
mkdir "$obj"
for src in "${sources[@]}"; do
    name=${src##*/}
    "${bin[0]}/aarch64-w64-mingw32-clang" "${flags[@]}" -c "$src" -o "$obj/${name%.c}.o"
done
cpp_sources=(triton/translate/tritonDxbc.cpp dxbc-spirv/dxbc/{dxbc_container,dxbc_parser,dxbc_signature,dxbc_types}.cpp
    dxbc-spirv/util/*.cpp dxbc-spirv/ir/ir.cpp)
for src in "${cpp_sources[@]}"; do
    name=${src##*/}
    "${bin[0]}/aarch64-w64-mingw32-clang++" -std=c++20 -O1 -fno-exceptions -ffunction-sections -fdata-sections -D_WIN32_WINNT=0x0A00 \
        -isystem "$wdk" -Idxbc-spirv -Itriton -Itriton/include -Itriton/translate -Itriton/workaround \
        -c "$src" -o "$obj/${name%.cpp}-cpp.o"
done
echo "Triton ARM64 objects PASS (${#sources[@]} C, ${#cpp_sources[@]} C++ units)"
