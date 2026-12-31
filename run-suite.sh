#!/bin/bash
# vkd3d tests on the phone: run-suite.sh <out dir> <new evidence dir> [names file]. Keep the screen on. One test at a time (user, 2026-12-27); ETW=1 keeps the runtime trace, WARN=1 the engine warnings (3 s more each).
set -euo pipefail
cd "$(dirname "$0")"; umask 077
o=${1:?out dir}; W=${2:?new evidence dir}; [ ! -e "$W" ]
(cd "$o" && sha256sum -c SHA256SUMS)
pwsh -NoProfile -Command '$ErrorActionPreference="Stop"; $e=$null; [void][System.Management.Automation.Language.Parser]::ParseFile((Resolve-Path suite.ps1),[ref]$null,[ref]$e); if($e){$e;exit 1}'
list=$(realpath "${3:-tests.txt}")
[[ -s $list ]] || exit 1
. ../GarnetWoA/tools/pc/phone-guard.sh
. ../Adreno710-KMD/drivers/garnet-wddm/phone/link.sh; link 3
mkdir -m700 "$W"; cp "$list" "$W/tests.txt"; cp suite.ps1 $o/SHA256SUMS "$W/"
dir="C:/drivers/garnet-d12-$(basename "$W")-$(date +%H%M%S)"
ssh "${O[@]}" "$T" "powershell -NoProfile -Command \"New-Item -ErrorAction Stop -ItemType Directory -Path '$dir' | Out-Null\""
c=; [ -e $o/garnet_d3d12umd.dll ] || c=-Control
scp -q "${O[@]}" "$W/tests.txt" suite.ps1 $o/app/d12copy.exe $o/*.dll $o/SHA256SUMS "$T:$dir/"
timeout 5400 ssh "${O[@]}" "$T" "powershell -NoProfile -ExecutionPolicy Bypass -File $dir/suite.ps1 -Dir $dir $c ${ETW:+-Etw} ${WARN:+-Warn} -Jobs ${JOBS:-1} -Limit ${LIMIT:-25} ${CONFIG:+-Config $CONFIG}" 2>&1 | tr -d '\r' | tee "$W/out.txt" || true
for f in results.txt fail.zip; do scp -q "${O[@]}" "$T:$dir/$f" "$W/" || echo "no $f"; done
