#!/usr/bin/env bash
# Build a clean source+binary release tarball (excludes dev logs/screenshots, local test sample of game code,
# build caches and compiled host-test binaries).
#   scripts/make-release.sh [version]   -> dist/ttpc-ps5-<version>-src.tar.gz
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
VER="${1:-v1.11}"
OUT="$ROOT/dist/ttpc-ps5-${VER}-src.tar.gz"
cd "$ROOT"
[ -f dist/ttpc.elf ] || { echo "missing dist/ttpc.elf (build plugin first)"; exit 1; }
[ -f packages/shellui-mod-menu/host_loader/bin/ttpc_overlay_host.elf ] || { echo "missing packages/shellui-mod-menu/host_loader/bin/ttpc_overlay_host.elf"; exit 1; }
[ -f dist/ttpc_watch.elf ] || { echo "missing dist/ttpc_watch.elf (build with: scripts/sdk-build.sh make -C ps5/ttpc_watch)"; exit 1; }
[ -f dist/ttpc_install.elf ] || { echo "missing dist/ttpc_install.elf (build with: scripts/sdk-build.sh make -C ps5/ttpc_install)"; exit 1; }
tar -czf "$OUT" \
  --exclude='__pycache__' --exclude='*.pyc' --exclude='.DS_Store' \
  --exclude='host_tests/fn_38e1000.bin' \
  --exclude='host_tests/test_anchor' --exclude='host_tests/test_camera_math' --exclude='host_tests/test_floor_clip' \
  --exclude='host_tests/test_glide' --exclude='host_tests/test_input_remap' --exclude='host_tests/test_preset_manifest' \
  --exclude='host_tests/test_slots' --exclude='host_tests/test_script_bridge' --exclude='host_tests/test_pad_routing' \
  --exclude='host_tests/test_hook_38e1210' --exclude='host_tests/test_hook_stub' \
  --exclude='ps5/*/build' --exclude='ps5/padprobe' --exclude='tools/*.asm' --exclude='tools/*.txt' \
  README.md COPYING THIRD_PARTY_NOTICES.md docs presets core ps5 packages scripts third_party docker \
  dist/ttpc.elf dist/ttpc_watch.elf dist/ttpc_install.elf packages/shellui-mod-menu/host_loader/bin/ttpc_overlay_host.elf
echo "wrote $OUT ($(du -h "$OUT" | cut -f1))"
tar -tzf "$OUT" | wc -l | awk '{print $1 " files"}'
