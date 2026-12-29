#!/usr/bin/env python3
"""
Tiny PS5 helper for the TTPC-PS5 lab (stdlib only).

Commands:
  send     <ip> <file.elf> [--port 9021]        push an ELF payload to elfldr (same as: nc -N ip 9021 < file)
  ftp-ls   <ip> [remote_path] [--port 2121]    list a directory on the PS5 FTP payload
  ftp-put  <ip> <local> <remote> [--port 2121] upload a file (creates parent dirs if needed on /data)
  ftp-get  <ip> <remote> <local> [--port 2121] download a file
  wait     <ip> <port> [--timeout 120]         wait until a TCP port accepts connections

Defaults:  FTP user "anonymous", password "anonymous".
"""
import argparse
import ftplib
import os
import socket
import sys
import time


def cmd_send(args):
    data = open(args.file, "rb").read()
    with socket.create_connection((args.ip, args.port), timeout=15) as s:
        s.sendall(data)
        try:
            s.shutdown(socket.SHUT_WR)
        except OSError:
            pass
    print(f"sent {len(data)} bytes from {args.file} to {args.ip}:{args.port}")


def ftp_connect(args):
    ftp = ftplib.FTP()
    ftp.connect(args.ip, args.port, timeout=20)
    ftp.login(args.user, args.password)
    return ftp


def cmd_ftp_ls(args):
    ftp = ftp_connect(args)
    ftp.set_pasv(True)
    path = args.remote or "/"
    lines = []
    ftp.retrlines(f"LIST {path}", lines.append)
    for line in lines:
        print(line)
    ftp.quit()


def cmd_ftp_put(args):
    ftp = ftp_connect(args)
    ftp.set_pasv(True)
    remote = args.remote
    if args.mkdirs:
        parts = [p for p in remote.split("/") if p]
        cur = "/" if remote.startswith("/") else ""
        for p in parts[:-1]:
            cur = (cur.rstrip("/") + "/" + p) if cur else p
            try:
                ftp.mkd(cur)
            except ftplib.all_errors:
                pass
    with open(args.local, "rb") as f:
        size = os.path.getsize(args.local)
        ftp.storbinary(f"STOR {remote}", f)
    print(f"uploaded {args.local} ({size} bytes) -> {remote}")
    ftp.quit()


def cmd_ftp_get(args):
    ftp = ftp_connect(args)
    ftp.set_pasv(True)
    os.makedirs(os.path.dirname(os.path.abspath(args.local)), exist_ok=True)
    with open(args.local, "wb") as f:
        ftp.retrbinary(f"RETR {args.remote}", f.write)
    print(f"downloaded {args.remote} -> {args.local} ({os.path.getsize(args.local)} bytes)")
    ftp.quit()


def cmd_wait(args):
    deadline = time.time() + args.timeout
    while time.time() < deadline:
        try:
            with socket.create_connection((args.ip, args.port), timeout=2):
                print(f"{args.ip}:{args.port} is up")
                return
        except OSError:
            time.sleep(1)
    print(f"timeout: {args.ip}:{args.port} not reachable after {args.timeout}s", file=sys.stderr)
    sys.exit(1)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)

    p = sub.add_parser("send")
    p.add_argument("ip")
    p.add_argument("file")
    p.add_argument("--port", type=int, default=9021)
    p.set_defaults(func=cmd_send)

    for name, func in (("ftp-ls", cmd_ftp_ls), ("ftp-put", cmd_ftp_put), ("ftp-get", cmd_ftp_get)):
        p = sub.add_parser(name)
        p.add_argument("ip")
        if name == "ftp-ls":
            p.add_argument("remote", nargs="?")
        elif name == "ftp-put":
            p.add_argument("local")
            p.add_argument("remote")
            p.add_argument("--mkdirs", action="store_true", default=True)
            p.add_argument("--no-mkdirs", dest="mkdirs", action="store_false")
        else:
            p.add_argument("remote")
            p.add_argument("local")
        p.add_argument("--port", type=int, default=2121)
        p.add_argument("--user", default="anonymous")
        p.add_argument("--password", default="anonymous")
        p.set_defaults(func=func)

    p = sub.add_parser("wait")
    p.add_argument("ip")
    p.add_argument("port", type=int)
    p.add_argument("--timeout", type=int, default=120)
    p.set_defaults(func=cmd_wait)

    args = ap.parse_args()
    args.func(args)


if __name__ == "__main__":
    main()
