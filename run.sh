#!/bin/bash
# One Windows trial of a build.sh output: run.sh <out dir> <new evidence dir>. Never retry a failed run unchanged.
set -euo pipefail
cd "$(dirname "$0")"; umask 077
o=${1:?out dir}; W=${2:?new evidence dir}; [ ! -e "$W" ]
(cd "$o" && sha256sum -c SHA256SUMS)
pwsh -NoProfile -Command '$ErrorActionPreference="Stop"; $e=$null; [void][System.Management.Automation.Language.Parser]::ParseFile((Resolve-Path d12t.ps1),[ref]$null,[ref]$e); if($e){$e;exit 1}'
. ../GarnetWoA/tools/pc/phone-guard.sh
. ../Adreno710-KMD/drivers/garnet-wddm/phone/link.sh; link 3
mkdir -m700 "$W"; cp d12t.ps1 $o/SHA256SUMS "$W/"
dir="C:/drivers/garnet-d12-$(basename "$W")-$(date +%H%M%S)"
ssh "${O[@]}" "$T" "powershell -NoProfile -Command \"New-Item -ErrorAction Stop -ItemType Directory -Path '$dir' | Out-Null\""
shopt -s nullglob
scp -q "${O[@]}" d12t.ps1 $o/app/d12copy.exe $o/app/*.cso $o/garnet_d3d12umd.dll $o/libvulkan_freedreno.dll $o/amdgpu_wddm_vkd3d.dll $o/SHA256SUMS "$T:$dir/"
timeout 240 ssh "${O[@]}" "$T" "powershell -NoProfile -ExecutionPolicy Bypass -File $dir/d12t.ps1 -Dir $dir ${DESKTOP:+-Desktop}" 2>&1 | tr -d '\r' | tee "$W/out.txt" || true
for f in "${DESKTOP:+app/}d12copy.log" d12.xml; do scp -q "${O[@]}" "$T:$dir/$f" "$W/" || echo "no $f"; done
if grep -q 'D12 PRESENT-VISIBLE' "$W/out.txt"; then
    for f in d12visible.log d12visible-control.bmp d12visible-frame.bmp; do
        scp -q "${O[@]}" "$T:$dir/app/$f" "$W/" || echo "no $f"
    done
fi
