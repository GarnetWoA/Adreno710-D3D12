#!/bin/bash
# Rebuilds what build.sh takes ready-made:  companions.sh engine|turnip|tests|samples|samples-nbody|check NEW_DIR
#   engine, turnip: the two companion DLLs.   tests: vkd3d-proton's suite.   samples*: DirectX samples.   check: inputs and tools only, no build.
# The recipes keep the paths of the old Garnet tree, and the binaries may depend on them. So they run in a sandbox that shows
# GarnetLab at those paths: no network, no real Garnet, sources unchanged (writes go to NEW_DIR/.work, removed on success).
set -euo pipefail
umask 077; cd "$(dirname "$0")"
what=${1:-} out=$(realpath -m "${2:?new directory}"); [ ! -e "$out" ] || { echo "$out exists"; exit 1; }
src=$(realpath .deps/source) in=$(dirname "$src") kit=$(realpath ../GarnetKit) old=$HOME/Dev/Garnet
x=$old/collect/gpu/d3d12 t=2026-12-26-triton-umd
case $what in
engine) d=$t/engine25 f=amdgpu_wddm_vkd3d.dll h=12ec421862539706246b48cb8ff3321e9105540b930440c20337781362238ffb
   # setup line of 2026-12-25-engine/build-engine.sh; its download and extraction would undo the patches
   run="host=$old/sources/mesa-t1/.host/root/usr; export PATH=\$(echo \$HOME/.local/opt/llvm-mingw-20261215*/bin):\$host/bin:\$PATH LD_LIBRARY_PATH=\$host/lib/x86_64-linux-gnu
   # the original took its build id from the repository around it, Garnet at 4611c5c
   mkdir /tmp/bin; printf '#!/bin/sh\ncase \"\$*\" in *abbrev=15*) echo 4611c5c10a8836f;; *) echo 4611c5c;; esac\n' > /tmp/bin/git; chmod +x /tmp/bin/git; export PATH=/tmp/bin:\$PATH
   cd $x/2026-12-25-engine; export TMPDIR=\$PWD; meson setup build --cross-file ../2026-12-24-vkd3d/arm64.ini --wrap-mode=nodownload --buildtype release -Db_ndebug=if-release -Dc_link_args=-Wl,--no-insert-timestamp -Dcpp_link_args=-Wl,--no-insert-timestamp -Denable_ddi_engine=true
   bash $x/$d/build.sh";;
turnip) d=$t/turnip27 f=libvulkan_freedreno.dll h=15ad9e3478452db7f4f0be2c245cb76767f8779617c94183b58a2651eddbf14d run="bash $x/$d/build.sh";;
tests) d=2026-12-26-reference/vkd3d-tests-bounded f=d3d12-tests.exe h=$(cut -c1-64 "$src/$d/SHA256SUMS.expected") run="export SOURCE_DATE_EPOCH=1798372347 # link time of the original
   bash $x/$d/build.sh";;
samples) d=2026-12-27-dxsamples-rgba f=pkg h= run="bash $x/$d/build.sh";;
samples-nbody) d=2026-12-27-nbody-fixed f=pkg h= run="bash $x/$d/build.sh";;
check) run="set -e; cd $x; h=$old/sources/mesa-t1/.host/root/usr; export LD_LIBRARY_PATH=\$h/lib/x86_64-linux-gnu
   \$h/bin/glslang --version | head -1; meson --version; \$HOME/.local/opt/llvm-mingw-20261215*/bin/aarch64-w64-mingw32-clang --version | head -1
   ls $t/{engine25,turnip27}/build.sh 2026-12-26-reference/vkd3d-tests-bounded/build.sh 2026-12-27-{dxsamples-rgba,nbody-fixed}/build.sh 2026-12-24-vkd3d/arm64.ini \
      $old/collect/2026-12-23-turnip-t3/windows-arm64.ini $old/collect/2026-12-23-wddm-umd/probe/build/ov/d3dumddi.h \
      $old/tools/kmdf_toolchain/sdk/c/Include/10.0.26100.0/shared/{d3dkmthk,d3dukmdt,d3dkmdt}.h $old/sources/mesa-t3/subprojects/DirectX-Headers-1.0/include/directx/d3d12.h >/dev/null
   ls -d $old/downloads/{dxc/bin/dxc,dxsamples/src} >/dev/null || echo 'samples: inputs not copied yet'; touch $x/writable; echo 'INPUTS OK'";;
*) sed -n 2,3p "$0"; exit 2;;
esac
wipe() { find "$1" -type d ! -perm -u+rwx -exec chmod u+rwx {} \;; rm -rf "$1"; } # the overlay leaves a directory without permissions
opt=(); for n in dxsamples dxc; do [ ! -d "$in/$n" ] || opt+=(--ro-bind "$in/$n" "$old/downloads/$n"); done
mkdir -p "$out/.work"/{up,ovl}
bwrap --ro-bind / / --dev /dev --proc /proc --tmpfs /tmp --tmpfs "$HOME/Dev" --unshare-net --die-with-parent \
   --overlay-src "$src" --overlay "$out/.work/up" "$out/.work/ovl" "$x" \
   --ro-bind "$in/shader-tools" "$old/sources/mesa-t1/.host/root/usr" --ro-bind "$in/mesa/subprojects" "$old/sources/mesa-t3/subprojects" \
   --ro-bind "$src/windows-arm64.ini" "$old/collect/2026-12-23-turnip-t3/windows-arm64.ini" \
   --ro-bind "$in/d3d11/probe/build/ov" "$old/collect/2026-12-23-wddm-umd/probe/build/ov" \
   --ro-bind "$kit" "$old/tools/kmdf_toolchain" "${opt[@]}" --chdir / bash -c "$run" > "$out/build.log" 2>&1 ||
   { tail -15 "$out/build.log" | cut -c1-300; echo "FAILED, everything kept in $out"; exit 1; }
if [ "$what" = check ]; then cat "$out/build.log"; wipe "$out"; exit; fi
cp -r "$out/.work/up/$d/$f" "$out/"
if [ -n "$h" ]; then echo "$h  $f" > "$out/SHA256SUMS"; r=$out; else cp "$src/$d/SHA256SUMS.expected" "$out/SHA256SUMS"; r=$out/$f; fi
if (cd "$r" && sha256sum --quiet -c "$out/SHA256SUMS"); then wipe "$out/.work"; echo "SAME AS THE ORIGINAL $out/$f"
else echo "DIFFERENT from the original, build tree kept: $out"; exit 3; fi
