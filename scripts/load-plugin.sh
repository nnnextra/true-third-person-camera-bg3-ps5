#!/usr/bin/env bash
# Autonomously load an ELF plugin into the currently running game via nexHEN's local IPC:
#   1. write the plugin path to /data/ttpc/plugin_to_load.txt (FTP)
#   2. send dist/nexload.elf to the PS5 ELF loader (:9021) -> it calls SET_PLUGIN on 127.0.0.1:9030
#   3. print nexHEN's reply from /data/ttpc/nexload.log
#
# usage: load-plugin.sh <ps5_ip> <plugin_path_on_console> [nexload.elf]
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
IP="${1:?ps5 ip}"; PLUGIN="${2:?plugin path on console}"
NX="${3:-$HERE/../dist/nexload.elf}"
TMP="$(mktemp)"
printf '%s\n' "$PLUGIN" > "$TMP"
curl -s -m 15 -T "$TMP" "ftp://$IP:2121/data/ttpc/plugin_to_load.txt"
rm -f "$TMP"
nc -w 4 "$IP" 9021 < "$NX" || true
sleep 2
curl -s -m 10 "ftp://$IP:2121/data/ttpc/nexload.log" | tail -2
