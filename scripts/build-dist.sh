#!/usr/bin/env bash
# Build the Gate G0/G1 distribution files inside the SDK container:
#   dist/hello.prx        - smoke-test PRX plugin (TTPC-PS5 Tier T0)
#   dist/ploader.elf      - PS5 plugin loader (entity6/ps5-plugin-loader, GPL-3.0)
#   dist/ploader.toml     - loader config template
#
# Usage: ttpc-ps5/scripts/build-dist.sh
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$HERE/.."

./scripts/sdk-build.sh bash -lc '
set -e
echo "== toolchain =="
prospero-clang --version | head -2
echo "== hello.prx =="
make -C ps5/hello clean all
echo "== ploader.elf =="
make -C third_party/ploader clean all
mkdir -p dist
cp third_party/ploader/ploader.elf dist/ploader.elf
cp third_party/ploader/ploader.toml dist/ploader.toml.example
echo "== dist =="
ls -la dist
file dist/ploader.elf dist/hello.prx
strings dist/ploader.elf | grep -i "clang version" | sort -u | head -3
strings dist/hello.prx | grep -i "clang version" | sort -u | head -3
'
