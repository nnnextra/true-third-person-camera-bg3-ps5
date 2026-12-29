# TTPC-PS5 Lab Runbook — Gates G0 → G1

## Gate G0: PASSED (2026-12-28)

`ttpc_hello.elf` (plain ELF plugin built with ps5-payload-sdk) was injected by nexHEN into **BG3 PPSA14002, PID 176** while running:
- toast "TTPC-PS5 hello ELF plugin loaded! PID: 176" shown,
- `/data/ttpc/hello.log` written (module_start line + 3 heartbeats + clean return),
- klog lines `[ttpc] ...` observed on port 3232,
- nexHEN daemon log: `[PASS] [Plugins] ELF plugin /user/data/nexHEN/plugins/ttpc_hello.elf injected into PPSA14002 (PID 176)`.

**What failed and why:** the OnionHEN-style FSELF PRX (`ttpc_hello.prx`, ET_SCE_DYNAMIC wrapped by nexHEN via `elf_to_fself`) was rejected by the game's rtld:
`entry load ... failed, 0x80020008 SCE_KERNEL_ERROR_ENOEXEC`, klog `Failed to calcurate layout: 8` / `[rtld] do_load_object: ... Load error`.
So on 14.42 we use nexHEN's **ELF plugin** route (payload-sdk ELF started inside the game), not the game's PRX loader.

Files in use on console:
- `/data/nexHEN/plugins/ttpc_hello.elf`
- `/data/nexHEN/plugins.ini` → `[PPSA14002]` `/data/nexHEN/plugins/ttpc_hello.elf?autoload`
- `/data/ttpc/` (hello.log, backup of failed prx)

## Original runbook (kept for reference)

## Current state (2026-12-28, after this session's work)

Console: `192.168.1.87` (reachable; ports 9021 elfldr, 8084 Payload Manager, 2121 ftpsrv, 3232 klog all open).
Autoload chain (from `/data/pldmgr/autoload.txt`): kstuff → nexHEN v1.50 build 240 → ShadowMountPlus → nanodns → ps5upload → hearbridge.
BG3 = `PPSA14002`, version `01.800.905`, SDK 4.00 metadata. GTA VI (`PPSA01547`) was running when we started.

### Done on the Mac + deployed to the console

| Item | Where | Notes |
|---|---|---|
| SDK build container | Docker image `ttpc-ps5-sdk` (Ubuntu 24.04 x86-64, clang/lld-18, ps5-payload-sdk pinned `ca939c8`) | `ttpc-ps5/scripts/sdk-build.sh` |
| `ttpc_hello.prx` | built from `ttpc-ps5/ps5/hello_prx/` (adapted from OnionHEN `examples/sprx_hello`, GPL-3.0) | FSELF PRX, 7,763 bytes. Imports only `libkernel.prx`: getpid, sceKernelSendNotificationRequest, sceKernelDebugOutText, sceKernelUsleep, sceKernelGetProcessTime, sceKernelOpen/Write/Close, scePthreadCreate/Join |
| `/data/nexHEN/plugins/ttpc_hello.prx` | uploaded via FTP | console auto-unwrapped the FSELF container into the raw ET_SCE_DYNAMIC PRX (66,819 bytes) — normal |
| `/data/nexHEN/plugins.ini` | appended `[PPSA14002]` + `/data/nexHEN/plugins/ttpc_hello.prx?autoload` | original backed up at `ttpc-ps5/logs/nexhen_plugins.ini.bak` |
| `/data/ttpc/README.txt` | created `/data/ttpc/` on the console | plugin writes `/data/ttpc/hello.log` (fallback `/data/hello.log`) |

`ttpc_hello.prx` on start:
1. shows a PS5 toast notification: `TTPC-PS5 hello plugin loaded!\nPID: <pid>`
2. writes `[ttpc t=...ms] module_start ok pid=... build=...` + the Gate G0 line to `/data/ttpc/hello.log`
3. emits the same lines to klog (`sceKernelDebugOutText`, visible on TCP 3232)
4. spawns a worker thread with 3 heartbeats, 5 s apart.

### What remains for Gate G0 (user action)

1. Close GTA VI (if still open) and **launch Baldur's Gate 3** (PPSA14002) from the home screen.
2. Get to the title screen / into the game, wait ~15 s.
3. Watch for the toast notification on screen.
4. Then from the Mac run `ttpc-ps5/scripts/check-gate0.sh 192.168.1.87` (looks at `/data/ttpc/hello.log`, `/data/hello.log`, nexHEN daemon log, and a klog sample).

If nexHEN does not pick the plugin up (its boot-time storage scan reported "0 plugin(s)" before our upload), open the nexHEN Toolbox → Plugins page (it rescans `/data/nexHEN/plugins`) and bind/load `ttpc_hello.prx` to `PPSA14002`, or reload nexHEN. If the game reports error `0x80020063` (ESDKVERSION), rebuild `ttpc_hello.prx` with `SDK_VER/PPR_SDK/SDK_UNK` matching the game's SDK 4.00 metadata.

## Helper commands

```sh
ttpc-ps5/scripts/ps5.sh ls   192.168.1.87 /data/nexHEN/plugins
ttpc-ps5/scripts/ps5.sh get  192.168.1.87 /data/ttpc/hello.log ttpc-ps5/logs/hello.log
ttpc-ps5/scripts/ps5.sh put  192.168.1.87 ttpc-ps5/dist/ttpc_hello.prx /data/nexHEN/plugins/ttpc_hello.prx
ttpc-ps5/scripts/ps5.sh send 192.168.1.87 <payload.elf>          # elfldr :9021
ttpc-ps5/scripts/ps5.sh klog 192.168.1.87 4 'ttpc|ttpc_hello'     # klog sample
ttpc-ps5/scripts/check-gate0.sh 192.168.1.87                     # Gate G0 evidence
```

Notes:
- `/usr/bin/python3` cannot reach the LAN on this Mac (macOS Local Network privacy → `Errno 65`); use `curl`/`nc` (wrapped by `scripts/ps5.sh`), not `tools/ps5.py`.
- The console auto-converts uploaded FSELF (`54 14 f5 ee ...`) files into raw ELF on arrival; expect the stored size to differ from the uploaded size.

## Gate G1 next (after G0 passes)

1. Dump BG3 (PPSA14002) with **PS5 App Dumper** (or reuse an existing dump) and get a readable `.text` — either run an FSELF copy with kstuff-ng NOXO or check whether the installed FPKG build already has readable `.text` via a memory read test (ps5debug-NG / our own probe plugin).
2. Put the decrypted `ebin`/engine modules somewhere Ghidra can read them (see `02-ps5-port-plan.md` §6 Phase 1–2).
3. Build the diagnostics-only plugin: pattern scan + struct sanity dump, no patches.
