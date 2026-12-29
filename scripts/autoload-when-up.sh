#!/bin/bash
# Poll the nexHEN daemon log over FTP; when a new PPSA14002 PID appears, inject the given plugin.
# Usage: autoload-when-up.sh <ps5_ip> <plugin_path_on_console> [old_pid] [timeout_s]
IP="$1"; PLUGIN="$2"; OLD_PID="${3:-0}"; TIMEOUT="${4:-1800}"
HERE="$(cd "$(dirname "$0")" && pwd)"
TMP="$HERE/../logs/autoload_daemon.txt"
mkdir -p "$HERE/../logs"
echo "[autoload] $(date +%H:%M:%S) waiting for new PPSA14002 PID (ignoring PID $OLD_PID) -> $PLUGIN"
end=$((SECONDS + TIMEOUT))
while [ $SECONDS -lt $end ]; do
  curl -s -m 6 "ftp://$IP:2121/data/nexHEN/logs/daemon.txt" -o "$TMP" 2>/dev/null
  pid="$(grep -o 'Target game detected: PPSA14002 (PID [0-9]*' "$TMP" 2>/dev/null | tail -1 | grep -o '[0-9]*$')"
  if [ -n "$pid" ] && [ "$pid" != "$OLD_PID" ]; then
    echo "[autoload] $(date +%H:%M:%S) new PID $pid detected - injecting"
    for try in 1 2 3 4 5; do
      out="$("$HERE/load-plugin.sh" "$IP" "$PLUGIN" 2>&1)"
      echo "[autoload] try $try: $out"
      if echo "$out" | grep -q "reply status=0"; then
        echo "[autoload] $(date +%H:%M:%S) injected into PID $pid OK"
        # wait a moment and show whether hooks logged anything
        exit 0
      fi
      sleep 2
      curl -s -m 6 "ftp://$IP:2121/data/nexHEN/logs/daemon.txt" -o "$TMP" 2>/dev/null
      pid2="$(grep -o 'Target game detected: PPSA14002 (PID [0-9]*' "$TMP" 2>/dev/null | tail -1 | grep -o '[0-9]*$')"
      if [ -n "$pid2" ]; then pid="$pid2"; fi
      if [ "$pid" = "$OLD_PID" ]; then pid=""; break; fi
    done
    if [ -z "$pid" ]; then echo "[autoload] game went away again, resuming wait"; continue; fi
    echo "[autoload] $(date +%H:%M:%S) giving up after 5 tries"
    exit 1
  fi
  sleep 2
done
echo "[autoload] timeout"
exit 2
