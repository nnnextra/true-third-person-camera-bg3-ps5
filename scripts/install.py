#!/usr/bin/env python3
"""One-command PC installer for True Third-Person Camera on PS5.

Sends the self-contained dist/ttpc_install.elf payload to the PS5 ELF loader port (default 9021).
The payload writes the plugin, overlay host, overlay, menu layout and presets, registers the
autoload watcher and overlay host in nexHEN payloads.ini (so both start at every boot), starts
them now and logs the result to /data/ttpc/install.log.

Usage:
  python3 scripts/install.py 192.168.1.87
  TTC_PS5_IP=192.168.1.87 python3 scripts/install.py
  python3 scripts/install.py 192.168.1.87 --port 9022 --ftp-port 2121

Close Baldur's Gate 3 before installing. nexHEN specifically (tested v1.50 build 240; other HENs are not supported) must be running on the PS5 (the installer uses its IPC);
the script prints a clear error if it is not. The plugin loads on the next game launch.
Needs `nc` (netcat) and `curl` on PATH; Python sockets are used only if `nc` is missing.
"""
import argparse
import os
import shutil
import socket
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
DEFAULT_PAYLOAD = os.path.join(ROOT, "dist", "ttpc_install.elf")


def send_payload(ip, port, data):
    nc = shutil.which("nc")
    if nc:
        subprocess.run([nc, "-w", "4", ip, str(port)], input=data, timeout=45, check=False)
        return
    with socket.create_connection((ip, port), timeout=10) as s:
        s.sendall(data)
        try:
            s.shutdown(socket.SHUT_WR)
        except OSError:
            pass


def fetch_log(ip, ftp_port):
    curl = shutil.which("curl")
    if not curl:
        return None
    r = subprocess.run([curl, "-s", "-m", "8", "ftp://%s:%d/data/ttpc/install.log" % (ip, ftp_port)],
                       capture_output=True)
    if r.returncode != 0 or not r.stdout:
        return None
    return r.stdout.decode("utf-8", "replace")


def main():
    ap = argparse.ArgumentParser(description="Install True Third-Person Camera on a PS5 (sends ttpc_install.elf to the payload port).")
    ap.add_argument("ip", nargs="?", default=os.environ.get("TTC_PS5_IP"), help="PS5 IP address (or set TTC_PS5_IP)")
    ap.add_argument("--port", type=int, default=9021, help="ELF loader / payload port (default 9021)")
    ap.add_argument("--ftp-port", type=int, default=2121, help="PS5 FTP port used to read the install log (default 2121)")
    ap.add_argument("--payload", default=DEFAULT_PAYLOAD, help="installer ELF (default dist/ttpc_install.elf)")
    ap.add_argument("--timeout", type=float, default=15.0, help="seconds to wait for the install log (default 15)")
    a = ap.parse_args()

    if not a.ip:
        sys.exit("No PS5 IP given. Pass it as an argument or set TTC_PS5_IP.")
    if not os.path.isfile(a.payload):
        sys.exit("Missing %s. Build it with: scripts/sdk-build.sh make -C ps5/ttpc_install" % a.payload)

    data = open(a.payload, "rb").read()
    old_log = fetch_log(a.ip, a.ftp_port)
    print("Sending %s (%.2f MB) to %s:%d ..." % (os.path.relpath(a.payload, ROOT), len(data) / 1e6, a.ip, a.port))
    try:
        send_payload(a.ip, a.port, data)
    except Exception as e:
        sys.exit("Could not send the payload: %s\nCheck the IP and that your ELF loader is running and listening on port %d." % (e, a.port))

    log = None
    deadline = time.time() + a.timeout
    while time.time() < deadline:
        time.sleep(0.7)
        cur = fetch_log(a.ip, a.ftp_port)
        if cur and cur != old_log and "RESULT:" in cur:
            log = cur
            break
    if not log:
        tail = fetch_log(a.ip, a.ftp_port) or ""
        print("No new install log appeared at /data/ttpc/install.log within %.0fs." % a.timeout)
        if tail:
            print("--- install.log ---\n" + "\n".join(tail.splitlines()[-12:]))
        print("The payload may not have run (check that port %d is your ELF loader) or the console is not reachable over FTP." % a.port)
        sys.exit(1)

    lines = [l for l in log.splitlines() if l.strip()]
    print("\n".join(lines[-16:]))
    result = next((l for l in lines if "RESULT:" in l), "")
    if "RESULT: OK" in result:
        print("\nInstalled. Start Baldur's Gate 3 (or wait a few seconds if it is already running).")
        print("In game: hold Square for close view, hold L3 + R3 for the settings menu (or L3 + D-pad Up without the overlay).")
        print("After a reboot both helpers start automatically; nothing else to run.")
        if "overlay failed" in result:
            print("Note: the overlay could not be injected this time; hold L3 + D-pad Up for the simple fallback menu.")
            sys.exit(2)
        sys.exit(0)
    print("\nInstall failed. See /data/ttpc/install.log on the console.")
    sys.exit(1)


if __name__ == "__main__":
    main()
