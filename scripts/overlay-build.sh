#!/usr/bin/env bash
# Build the ShellUI overlay PUI reference payload with a libc++-capable ps5-payload-sdk (v0.43 release zip).
# Runs inside the ttpc-ps5-sdk Docker build container; output: packages/shellui-mod-menu/overlay/bin/ttpc_overlay_payload.elf
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
"$HERE/sdk-build.sh" bash -lc '
set -e
cd /tmp
python3 - <<PY
import urllib.request, zipfile, os
if not os.path.exists("/tmp/sdk/ps5-payload-sdk"):
    urllib.request.urlretrieve("https://github.com/ps5-payload-dev/sdk/releases/download/v0.43/ps5-payload-sdk.zip", "/tmp/sdk.zip")
    zipfile.ZipFile("/tmp/sdk.zip").extractall("/tmp/sdk")
PY
chmod -R 755 /tmp/sdk/ps5-payload-sdk/bin
cd /work/ttpc-ps5/packages/shellui-mod-menu/overlay
rm -rf bin
make PS5_PAYLOAD_SDK=/tmp/sdk/ps5-payload-sdk
'
