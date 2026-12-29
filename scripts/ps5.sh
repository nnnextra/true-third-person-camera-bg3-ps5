#!/usr/bin/env bash
# TTPC-PS5 console helper (uses curl for FTP and nc for payloads/klog, because macOS
# Local Network privacy blocks /usr/bin/python3 from reaching the LAN while curl/nc work).
#
#   ps5.sh ls   <ip> <remote_dir> [ftp_port]
#   ps5.sh get  <ip> <remote> <local> [ftp_port]
#   ps5.sh put  <ip> <local> <remote> [ftp_port]     (creates parent dirs)
#   ps5.sh send <ip> <file.elf> [elf_port]            (push payload to elfldr, default 9021)
#   ps5.sh klog <ip> [seconds] [grep_pattern]         (capture klog stream on 3232)
set -euo pipefail

cmd="${1:?usage: ps5.sh ls|get|put|send|klog ...}"
shift

case "$cmd" in
  ls)
    ip="$1"; dir="${2:-/}"; port="${3:-2121}"
    curl -s -m 15 "ftp://$ip:$port$dir/" | tail -n +2 | awk '{printf "%10s  %s %s %s  %s\n", $5, $6, $7, $8, $9}'
    ;;
  get)
    ip="$1"; remote="$2"; local="$3"; port="${4:-2121}"
    mkdir -p "$(dirname "$local")"
    curl -s -m 60 "ftp://$ip:$port$remote" -o "$local"
    echo "got $remote -> $local ($(wc -c < "$local" | tr -d ' ') bytes)"
    ;;
  put)
    ip="$1"; local="$2"; remote="$3"; port="${4:-2121}"
    curl -s --ftp-create-dirs -m 300 -T "$local" "ftp://$ip:$port$remote"
    echo "put $local -> $remote"
    ;;
  send)
    ip="$1"; file="$2"; port="${3:-9021}"
    nc -w 4 "$ip" "$port" < "$file" || true
    echo "sent $(wc -c < "$file" | tr -d ' ') bytes to $ip:$port"
    ;;
  klog)
    ip="$1"; secs="${2:-4}"; pat="${3:-}"
    tmp="$(mktemp)"
    ( nc "$ip" 3232 > "$tmp" 2>/dev/null & echo $! > "$tmp.pid" )
    sleep "$secs"
    kill "$(cat "$tmp.pid")" 2>/dev/null || true
    if [ -n "$pat" ]; then grep -aE "$pat" "$tmp" || true; else cat "$tmp"; fi
    rm -f "$tmp" "$tmp.pid"
    ;;
  *)
    echo "unknown command: $cmd" >&2; exit 2 ;;
esac
