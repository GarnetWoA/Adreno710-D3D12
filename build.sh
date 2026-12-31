#!/bin/bash
# build.sh <probe.exe> <out dir>: the driver bound to one test program (renamed d12copy.exe), with its libraries.
# build.sh installed <out dir>: the driver of the package, for every program.
set -euo pipefail
inst=(); [ "$1" != installed ] || inst=(-DGARNET_INSTALLED)
exe=$(realpath -m "$1"); out=$(realpath -m "$2")
cd "$(dirname "$0")"; here=$PWD; umask 077
mkdir -m700 "$out"
work=$(mktemp -d "$out/.work.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
export TMPDIR="$work"
. ./deps.sh
cp -r "$inputs/triton" "$inputs/d3d12umddi.h" dxbc-spirv *.h umd.cpp "$TMPDIR/"
cd "$TMPDIR"
bin=( "$HOME"/.local/opt/llvm-mingw-20261215*/bin )
[[ ${#bin[@]} == 1 && -x $bin/aarch64-w64-mingw32-clang ]] || { echo "Expected one llvm-mingw 20261215 toolchain"; exit 1; }
hot=(); [ -z "${HOT:-}" ] || hot=(-DTRITON_HOT_LOG)
source "$here/triton-build.sh" > "$out/triton-build.log" 2>&1
python3 -I "$here/gen-triton-tables.py"
cmp triton-slots.inc "$here/triton-slots.inc"
if [ ${#inst[@]} = 0 ]; then mkdir "$out/app"; cp "$exe" "$out/app/d12copy.exe"; fi
[ ${#inst[@]} != 0 ] || python3 -I - "$exe" > identity.inc <<'P'
import hashlib,sys
b=open(sys.argv[1],'rb').read()
print('constexpr DWORD imageSize=',len(b),';')
print('constexpr BYTE imageHash[]={',','.join(map(str,hashlib.sha256(b).digest())),'};')
P
"$bin/aarch64-w64-mingw32-clang++" -std=c++20 -O2 -Wall -Werror -fno-exceptions -fno-strict-enums -static -s \
    -Wl,--no-insert-timestamp,--gc-sections,--exclude-all-symbols -shared \
    "${hot[@]}" "${inst[@]}" -DGARNET_D12_COMPUTE -DGARNET_D12_EXPERIMENTAL_FL11 -D_WIN32_WINNT=0x0A00 -DNTDDI_VERSION=0x0A000000 \
    "${includes[@]}" -I. -isystem "$dx" -isystem "$wdk" \
    -include "$here/../Adreno710-D3D11/headers.h" -I"$here/../Adreno710-KMD" -I"$here/../Adreno710-KMD/drivers/garnet-gpu" \
    -Itriton -Itriton/include -Itriton/translate -Itriton/workaround \
    umd.cpp $obj/*.o -Wl,--allow-multiple-definition -ladvapi32 -lbcrypt -o "$out/garnet_d3d12umd.dll"
llvm-readobj --file-headers --coff-exports --coff-imports "$out/garnet_d3d12umd.dll" > "$out/umd.pe"
grep -q IMAGE_FILE_MACHINE_ARM64 "$out/umd.pe"; grep -q 'Name: OpenAdapter12$' "$out/umd.pe"
awk '/^Import \{/{i=1} /^DelayImport /{exit 1} i && / Name: /{if(tolower($2)!~/^(kernel32|advapi32|bcrypt|api-ms-win-crt-[a-z0-9-]+)\.dll$/){print; exit 1}; i=0}' "$out/umd.pe"
cd "$out"
cp -L "$inputs/amdgpu_wddm_vkd3d.dll" "$inputs/libvulkan_freedreno.dll" .
sha256sum -c <<'H'
12ec421862539706246b48cb8ff3321e9105540b930440c20337781362238ffb  amdgpu_wddm_vkd3d.dll
15ad9e3478452db7f4f0be2c245cb76767f8779617c94183b58a2651eddbf14d  libvulkan_freedreno.dll
H
if [ ${#inst[@]} != 0 ]; then mv libvulkan_freedreno.dll garnet_d3d12vk.dll; sha256sum *.dll | tee SHA256SUMS; exit; fi
sha256sum garnet_d3d12umd.dll app/d12copy.exe amdgpu_wddm_vkd3d.dll libvulkan_freedreno.dll | tee SHA256SUMS
