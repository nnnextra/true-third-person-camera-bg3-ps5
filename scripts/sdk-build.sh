#!/usr/bin/env bash
# Run a command inside the PS5 payload SDK build container.
#
#   scripts/sdk-build.sh build-image          # build docker image ttpc-ps5-sdk (once)
#   scripts/sdk-build.sh <cmd> [args...]      # run <cmd> in the container, cwd=/work/ttpc-ps5
#
# Example:
#   ttpc-ps5/scripts/sdk-build.sh make -C ps5/hello
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"          # .../ttpc-ps5
WORK="$(cd "$ROOT/.." && pwd)"          # workspace root mounted at /work
IMAGE="${TTPC_SDK_IMAGE:-ttpc-ps5-sdk}"

if [[ "${1:-}" == "build-image" ]]; then
    shift
    docker build --platform linux/amd64 -t "$IMAGE" -f "$ROOT/docker/Dockerfile.sdk" "$ROOT/docker" "$@"
    exit 0
fi

if ! docker image inspect "$IMAGE" >/dev/null 2>&1; then
    echo "[sdk-build] image $IMAGE not found, building it first..." >&2
    docker build --platform linux/amd64 -t "$IMAGE" -f "$ROOT/docker/Dockerfile.sdk" "$ROOT/docker" >&2
fi

EXTRA=()
if [[ -d "$HOME/Documents/PS5" ]]; then
    EXTRA+=(-v "$HOME/Documents/PS5:/data/ps5:ro")
fi

exec docker run --rm --platform linux/amd64 \
    -v "$WORK:/work" \
    "${EXTRA[@]}" \
    -w /work/ttpc-ps5 \
    -e PS5_PAYLOAD_SDK=/opt/ps5-payload-sdk \
    "$IMAGE" "$@"
