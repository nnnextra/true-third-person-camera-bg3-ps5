#!/usr/bin/env bash
# Gate G0 check: look for TTPC-PS5 hello-plugin evidence on the console.
#   scripts/check-gate0.sh [ps5_ip]
set -uo pipefail
IP="${1:-${TTC_PS5_IP:-192.168.1.87}}"
DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
LOGS="$DIR/logs"
mkdir -p "$LOGS"

echo "== 1. /data/ttc/hello.log on console"
if curl -s -m 10 "ftp://$IP:2121/data/ttc/hello.log" -o "$LOGS/hello.log"; then
    if [ -s "$LOGS/hello.log" ]; then
        echo "FOUND ($(wc -c < "$LOGS/hello.log" | tr -d ' ') bytes):"
        cat "$LOGS/hello.log"
    else
        echo "empty / missing"
        rm -f "$LOGS/hello.log"
    fi
else
    echo "not found"
fi

echo
echo "== 2. /data/hello.log fallback"
if curl -s -m 10 "ftp://$IP:2121/data/hello.log" -o "$LOGS/hello_fallback.log" && [ -s "$LOGS/hello_fallback.log" ]; then
    echo "FOUND:"; cat "$LOGS/hello_fallback.log"
else
    rm -f "$LOGS/hello_fallback.log"; echo "not found"
fi

echo
echo "== 3. nexHEN daemon log (plugins / PPSA14002)"
curl -s -m 10 "ftp://$IP:2121/data/nexHEN/logs/daemon.txt" -o "$LOGS/nexhen_daemon.txt" || true
grep -n -iE "plugin|PPSA14002|ttcp_hello|module|fail|error" "$LOGS/nexhen_daemon.txt" | tail -25 || true

echo
echo "== 4. klog lines mentioning ttc / ttcp_hello (4 s sample)"
"$DIR/scripts/ps5.sh" klog "$IP" 4 'ttc|ttcp_hello|TtpcHello' | tail -25 || true
