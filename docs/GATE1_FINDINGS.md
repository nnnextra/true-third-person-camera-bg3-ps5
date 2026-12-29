# Gate G1 — RE findings (PS5 BG3 PPSA14002 v01.800.905, eboot.bin build 4.1.1.7398727)

Image base in file: VAs below are **module-relative** (image base 0). Runtime base on console was
`0x51268000` (ASLR; `kernel_dynlib_handle(pid,"eboot.bin")` + `kernel_dynlib_mapbase_addr` work from an
ELF plugin injected by nexHEN).

## ELF layout (no section headers)

| segment | file off | VA | size | flags |
|---|---|---|---|---|
| text | 0x4000 | 0x0 | 0x6e52f3c | X (execute-only in memory on 14.42) |
| rodata | 0x6e58000 | 0x6e54000 | 0x17944e4 | R |
| relro | 0x85f0000 | 0x85ec000 | 0x2fddf8 (+memsz 0x300000) | RW |
| data/bss | 0x88f0000 | 0x88ec000 | 0x46370 / memsz 0x309480 | RW |
| dynlib blob | 0x8939480 | 0x8bf5480 | 0x7148b0 | (flags 0) |
| dynamic | 0x904cc60 | 0x9308c60 | 0x10d0 | |

Relocations: 305,692 (296,437 RELATIVE, 7,575 R_X86_64_64, 27 GLOB_DAT, 1,653 JUMP_SLOT). DT_INIT 0x10, DT_FINI 0x6e52ef0.
Dynsym at 0x8bfc6d0, dynstr 0x8bf5480 (0x7250 bytes), SysV hash 0x9305780.

Tooling in `ttpc-ps5/tools/`: `elfimg.py` (minimal ELF reader), `xrefs.py` (RIP-rel xref scan),
`find_calls.py`, `find_funcs_range.py`, `va_disasm.py` (objdump slice), `_dumpf.py`, `_dumprel.py`.

## Camera system singleton (live, heap)

- Factory/accessor at **0xef5dd0** (lazy-init): `operator new(0x14c0, 0x20)` → ctor **0x1d0d1d0(this)** → store to
  global slot **0x8bf0098** (`mov [rip+...], rbx` at 0xef5e41).
- Object size **0x14c0**, vtable **0x8706028** (RELRO, RELATIVE relocs): `[0]=0x1d10650, [1]=0x1d10af0, [2]=0x1d0f770`
  (0x1d0f770 is a big *re-initialise camera definitions* routine also called from ctor path 0x1d0f2de),
  then 0x1d19c90, 0x1d19d10, 0x1d15dc0, 0x1d19da0, 0x1d19db0, 0x1d19de0, 0x1d1a620, 0x1d1a770, 0x1d1a900, 0x1d1a910,
  0x1d1a990, 0x1d1ad20, 0x1d1b080, 0x1d16550, 0x1d17f60, 0x1d1b3d0, 0x1d1b3e0, ...
- **1,502 RIP-relative xrefs to slot 0x8bf0098** (~700 function groups) — this is the camera-system code surface.

### Verified PS5 singleton offsets (camera definitions), from code at 0x313848e

```
mov rdx, [0x8bf0098]        ; singleton
cmpb $0, 0x13d2(%rdx)       ; cameraBool  (PC 0x1332 -> PS5 0x13d2)
je ...
lea rcx, [rdx+0xcf0]        ; alt/override def   (PC 0xC58 -> PS5 0xCF0)
...
test $1, %sil               ; cameraObject->cameraModeFlags (0xA8) & kCombat
lea rcx, [rdx+0x9c8]        ; combat def        (PC 0x930 -> PS5 0x9C8)
lea rcx, [rdx+0x834]        ; exploration def   (PC 0x79C -> PS5 0x834)
```

→ base shift **+0x98** for the 3 camera-definition members (stride 0x194); cameraBool sits at **0x13d2**.
The function containing this is `GetCurrentCameraDefinition`-equivalent logic embedded in a larger
camera ECS function (function start 0x3137d30; clamp of `cameraObject->desiredZoom` 0x5C with min()).
Def sub-offsets used: +0x24, +0x54, +0x60, +0xC4 (at 0x31384d3..0x31384fa).

### CameraDefinition defaults (rodata) — same layout as PC `RE::CameraDefinition`

| field offset | value | rodata source |
|---|---|---|
| 0x158 / 0x15C | 12 / 2.5 | vector @0x80363c0 |
| 0x160 pitchFar | 40.71 | @0x80363c8 |
| 0x164 pitchClose | 19.05 | @0x80363cc |
| 0x168 combatFar | 49.16 | @0x80363d0 |
| 0x16C combatClose | 32.73 | @0x80363d4 |
| 0x170 / 0x174 tactical | 85.55 / 85.55 | @0x80363d8 |
| 0x178 altFar / 0x17C altClose | 39.7 / 32.69 (xmm @0x802b2d0, stored at def+0x178) | |
| 0x84..0x90 FOVs | 55, 55, 45, 45 (+0x80=0.45) | vector @0x80363e0, stored at def+0x80 |
| 0x60..0x68 (vec @0x8031160) | 12, 2.5, 45.8, -3.67, 49.16, 32.73, 85.55, 85.55 | stored at def+0x60 |

`CameraObject` offsets in PS5 code so far: `cameraModeFlags` 0xA8 (bits 1 = combat, 4 = tactical),
`desiredZoom` 0x5C, other fields referenced: 0x13C (mode enum compared to 2), 0x168/0x169 bytes on another
struct. PC `CameraObject` offsets are likely still valid (0x18/0x24/0x3C/0x48/0x54/0x58/0x5C/0x70/0x7C/0x94..0xA4/0xA8/0xC0/0xC4/0xD0/0x160/0x164).

Statics `.bss` object at 0x8a13638 (pointer slot 0x8a135b8, +0x28 slot 0x8a135c0, etc.) is a **template /
registration object**: zero at runtime in main menu/gameplay (probe confirmed). The live camera singleton
is the heap object above.

## Live probe results (ttpc_probe.elf, 2026-12-28)

- `kernel_dynlib_handle(eboot.bin) rc=0`, `base=0x51268000`.
- Static template object at base+0x8a13638: all zeros (as expected).
- 61 pointers into it from RW/.bss (registration structures around 0x8a13xxx..0x8a16xxx).
- **.text read test crashed the game** → `.text` is execute-only in userland on 14.42 (retail FPKG);
  guarded SIGSEGV+siglongjmp did not recover (game crashed). Do NOT read/patch `.text` live in this setup;
  hooks need FSELF+NOXO route (or kernel-side patch) later.

## Live probe v2 results (ttpc_probe.elf, 2026-12-28, PID 454, base 0x6854000) — CONFIRMED

`logs/probe2.log`, `logs/singleton.bin` (5,312 bytes = 0x14C0):

- `*(base+0x8bf0098) = 0x27fcd7820` → live camera singleton heap object; `singleton[0] = base+0x8706028` (vtable ✓).
- Live CameraDefinition values (identical layout to PC):
  - `def@0x834` (exploration): FOV 55/55/45/45; pitches 40.71, 19.05, 49.16, 32.73, 85.55, 85.55, 39.70, 32.69;
    zoom@5c 3.5, @60 32.0, h@64 0.0, v@68 0.8, tactFOV@d0 25.0.
  - `def@0x9c8` (combat): same except pitch@164 = 25.43, pitch@168 = 52.42.
  - `def@0xb5c`: same as def@834.
  - `def@0xcf0` (alt/free): FOV 55/55/55/55; pitches 45.8, -3.67, 49.16, 32.73, 85.55, 85.55, 39.70, -3.4; zoom 17/19, h 0.4, v 0.85, tactFOV 35.
  - `cameraBool@0x13d2 = 0`; bytes 0x13c8.. = `00 00 80 3e 00 01 01 01 01 00 00 01 01 00 00 00`.
- Singleton body 0x000–0x834 = settings (zoom/FOV/input multipliers/flags etc.), 0x834–0xe84 = 4 CameraDefinitions,
  0xe84–0x14c0 = more settings/flags. No CameraObject embedded; CameraObject/CameraContext instances live elsewhere
  (heap, owned by the camera behavior/ECS side).

## Hook target candidates (static, 2026-12-28)

### Camera helper cluster 0x38e11e0–0x38e1f00 (all read singleton 0x8bf0098; confirmed PS5 semantics)

| VA | Role (inferred from code) |
|---|---|
| `0x38e11e0` | **GetCurrentCameraDefinition(cameraObject)**: singleton+0x13d2 (bool) → +0xcf0; else `[rdi+0xA8]&1` → +0x9c8 else +0x834 |
| `0x38e1210` | **GetDefaultPitch(cameraObject, sil, dl)**: picks def by cameraBool / mode flags (`&4` tactical → +0x170/0x174; combat `&1` → +0x168/0x16c; alt (global 0x8bf0128 && singleton+0x717) → +0x178/0x17c; else +0x160/0x164); blends via +0x1e4/+0x1e0 if set |
| `0x38e1400` | min zoom / zoom scalar from def (+0x5c / +0x2c / +0x34 / tactical +0xc8) |
| `0x38e1490` | max zoom (def +0xcc / +0x58 / +0x30 / +0x28, `vmaxss` with global 0x8a6a5d0+0x20) |
| `0x38e1520` | default zoom selection (def +0x54/+0x5c/+0x60/+0xc4 etc.), uses `[rdi+0x58]`, `[rdi+0x13c]` |
| `0x38e1790` | `min(def+0xd4, def+0xd8)` (camera distance clamp) |
| `0x38e17d0`, `0x38e17f0` | small predicates on `[rdi+0x144]`, `[rdi+0x148]` |

### Hook #1: `UpdateCamera` candidate = **0x38b22d0**

- Prologue `push rbp; mov rbp,rsp; push r15..rbx; and rsp,-32; sub rsp,0x520` (big aligned frame, mirrors PC caller's 0x4F8 locals).
- Signature: `(rdi, rsi, rdx, rcx = cameraContext)`; uses `[rcx+0x10]` (currentPlayer), `[rcx+0x30]` (currentCameraObject) — matches PC `UnkObject::{currentPlayer +0x10, currentCameraObject +0x30}`.
- Body: reads singleton; reads/sets `cameraObject->cameraModeFlags` 0xA8 (`or/and 4` tactical bit at 0x38b23cf–0x38b2400), resolves def
  (+0xcf0/+0x834/+0x9c8), reads/writes `currentZoom_160` (0x38b3316 / 0x38b3350), calls `0x38e1210` default-pitch and writes
  `currentPitch_164` (0x38b3c66/0x38b3c6b), sin/cos → `cameraRotation` 0x70..0x78, copies prev rotation 0x7C..0x84.
- **Exactly one direct caller**: `call 0x38b22d0` at **0x38af9bf** (inside big loop function; after call it continues loop:
  `mov rdi,r12; call 0x6c06180; cmp dword [rsp+0x294],0; je ...`) — the PS5 analogue of the PC call-site hook.
- Disassembly head saved in `logs/updatecamera_head.asm`.

### Still to locate

- `HandleCameraInput(cameraContext, inputEvent)` (input action ids: registration code at 0x34206c0+ maps id 0x68 → "CameraZoomIn",
  0x69 → "CameraZoomOut", etc.), caller checks result.
- `CalculateCameraPitch`, `UpdateCameraPitch`, `AfterUpdateCameraZoom`, `SetDefaultZoom` (likely in/near 0x38e11e0 cluster or
  invoked from 0x38b22d0), `HandleToggleInputMode`, mouse-Y hook.

## Console plumbing gotchas (2026-12-28, learned the hard way)

- **FTPSRV decrypts ELFs on read**: downloading `eboot.bin`/`*.prx` from `ftpsrv` serves a *virtual plain ELF*
  (`7f 45 4c 46`, plain size) even when the file on disk is FSELF (`54 14 f5 ee`). To inspect raw files use
  `PS5Upload /api/ps5/fs/get` (or the helper shell `xxd`/`stat`). The FSELF app on disk:
  `eboot.bin` 151,562,215 bytes `54 14 f5 ee` sha256 `bae1c2bb…3aae5`; `libOsiris.prx` 772,955 bytes; `sce_module/libc.prx` 1,875,266 bytes;
  15 converted executables.
- `/data/kstuff_p3.log` is stale (mtime Dec 27 22:14 UTC) and not updated by the current kstuff — don't use it to judge the current boot.

## BREAKTHROUGH: text pages unlocked + autonomous plugin loading (2026-12-28 ~13:27)

### probe4 (page protections, FSELF launch PID 882, base 0x2da0000)
- All eboot `.text` pages report `prot=4` (execute-only) — kstuff NOXO did NOT change them for this title.
- `kernel_set_vmem_protection(pid, page, 0x1000, 7)` → `ret=0`, `prot_after=7` (accepted from inside the game).

### probe5 (after setting prot=7 on the two text pages)
- `READ @ +0xea19be OK: 35e8d73907ba37000000e8934bf90548` (matches eboot file bytes).
- `READ @ +0x38b22d0 OK: 554889e54157415641554154534883e4` = `push rbp; mov rbp,rsp; push r15..rbx; and rsp,-32` ✓
- 64 bytes dumped to `/data/ttpc/code_sample.bin` (matches static disassembly).
- `WRITE (same bytes) @ +0x38b22d0 OK: 554889e541574156 -> 554889e541574156 match=1`.
- → **`kernel_set_vmem_protection(page, 7)` is our hooking enabler** (per 4 KiB page; call before patching; code pages
  only; restore prot=4 afterwards or keep RWX).

### Autonomous plugin loading (no toolbox presses needed)

`nexload.elf` (ps5-payload-sdk payload, source `ps5/nexload/main.c`) is sent from the Mac to the PS5 ELF loader
(`nc -w 4 <ip> 9021 < dist/nexload.elf`; NOTE Apple `nc -N` fails here, use `-w 4`). It connects to nexHEN's local
IPC `127.0.0.1:9030`, sends `SET_PLUGIN (5)` with args `int pid=-1 (open game)`, `string path`, `bool true`, and logs
the reply to `/data/ttpc/nexload.log` + klog `[nexload]`. Path is read from `/data/ttpc/plugin_to_load.txt`.
Wrapper: `ttpc-ps5/scripts/load-plugin.sh <ip> <plugin_path_on_console>`. Verified: loaded `ttpc_hello.elf` and
`ttpc_probe.elf` into running PID 882 remotely (`SET_PLUGIN -> 0 1`, daemon `[PASS] ... injected`).
nexHEN IPC wire format: request = u32be command; args type byte (0=int be32, 2=bool u8, 3=string be32 len+bytes);
reply = u32be status (0=OK) + text. SET_PLUGIN is local-only (port 9030); network port 9028 exposes only
UNJAIL/REJAIL/APP_INFO/PRX_LOAD/PRX_UNLOAD/EXIT_APP/INSTALL_PKG.

## Open questions / next steps

1. Identify the 8 PS5 hook targets among singleton xref groups:
   - groups touching camera definitions: 0x387d2b2.., 0x38b23e6, 0x38b49f5, 0x38b68cc.., 0x38b81ef.., 0x38b8f85.., 0x38ba333.. (cluster 0x38b2xxxx–0x38baaxxx)
   - big users: 0x3452f1e.., 0x345c2a5.., 0x34621f8.., 0x3901dfc.., 0x3b6f574.., 0xef4d66.., 0xef0311..
   - `HandleCameraInput`: look for input-event handler (InputID dispatch; PC enum 104/105/107/108/109/110/0xC0) —
     not found via simple imm16/imm32 compare cluster scan yet.
   - `UpdateCamera`: per-frame function with cameraContext (UnkObject: currentPlayer +0x10, currentCameraObject +0x30,
     +0x40). PC caller pattern: large stack frame (0x4F8+), call UpdateCamera then `lea rcx,[rbp+...]`.
   - `CalculateCameraPitch` / `UpdateCameraPitch` / `AfterUpdateCameraZoom` / `SetDefaultZoom` / `HandleToggleInputMode` / SDL mouse.
2. Probe v2 (safe, no .text touch): read singleton pointer from base+0x8bf0098, dump 0x14c0 bytes to
   `/data/ttpc/singleton.bin`, log definition values; optionally snapshot camera object (find via singleton
   pointer fields) while moving camera. Also verify offsets 0x13d2/0x834/0x9c8/0xcf0 live.
3. To actually install hooks on 14.42 retail: `.text` is XO → need FSELF backup + kstuff NOXO (Gate G1b),
   or test whether kernel R/W write to XO text works safely (ps5debug-NG docs say NOXO needed on 14.xx).

## Hook v3 crash root cause + fix (2026-12-28 ~13:37)

During New Game (PID 1043), hook v3 fired **once** at `0x38b22d0` (`call #1 ...`) and the game then crashed.
Root cause was in our hand-assembled asm stub (`ps5/hook/main.c` `build_stub()`), NOT the trampolines:

- `sub rsp, 0x88` was emitted with the **imm8** form `48 83 EC 88`. x86-64 sign-extends imm8, so
  `0x88` = **-120** → `sub rsp,-120` = **add rsp,120**! The paired `add rsp,0x88` (`48 83 C4 88`) became
  `sub rsp,120`. Net: saved `xmm0..7` were written 120 bytes ABOVE the entry rsp (smashing the caller's stack
  frame), the logger got garbage args, and the pop sequence restored corrupted registers/return address.
- Fix: use **imm32** encodings `48 81 EC 88 00 00 00` / `48 81 C4 88 00 00 00` (stub len 199 → 205).
- Validated on real x86-64 hardware with `host_tests/test_hook_stub.c` (run in the SDK Docker container):
  target with the exact 12-byte `0x38b22d0` prologue, stub logger observed `rsp%16==8`, all six GPR args
  (rdi..r9), xmm0+xmm1 intact at the original, int return in rax and float return in xmm0 correct across
  repeated calls → `RESULT: ALL PASS`.
- Re-loaded as `/data/nexHEN/plugins/ttpc_hook4.elf` into PID 1161 (base `0x11178000`); all 5 hooks installed
  with slen=205. Waiting for gameplay to confirm live hits.

Lessons: never use imm8 forms for stack adjustments in hand-assembled code; always objdump + host-test stubs.

## Hook v3 crash #2 (PID 1161): stub slot overlap — fixed in ttpc_hook5 (2026-12-28 ~13:40)

After the imm32 fix, hook fired with **real arguments**:
`[38b22d0(UpdateCam?)] call #1 a1=0x201011040 a2=0x7eeaace58 a3=0x201133e40 a4=0x7eeaacce0 a5=0x204424398`
(a4 = rcx = cameraContext on the caller's stack, plausible). Game still crashed right after.
Cause: `g_stubs[NHOOKS][192]` slots are **192 bytes apart**, but the stub is **205 bytes** (199 before imm32 fix).
Slot 0 @0x4f90d0080 ends at +205 = 0x4f90d014d; slot 1 starts @0x4f90d0140 and overwrote slot 0's final
`jmp [rip+0]` + trampoline pointer with its own prologue pushes → stub 0 jumped to garbage after logging call #1.
Fix: `#define STUB_SLOT 256` + runtime guard `if (sl > STUB_SLOT) abort`. Host test extended to 5 stubs x 5 rounds
in 256-byte slots (`RESULT: ALL PASS`). Built + uploaded `/data/nexHEN/plugins/ttpc_hook5.elf`.

Also added `scripts/autoload-when-up.sh <ip> <plugin> <old_pid> [timeout]`: polls daemon.txt via FTP and injects
the plugin into the new PID as soon as BG3 comes up (so the user only relaunches + starts New Game).

## MILESTONE (2026-12-28 ~14:20): all 5 hooks live in gameplay, crash root cause fixed

### The `38e1210` hook crash = rel32 trampoline overflow (trampoline is ~19 GB from eboot)

Raw `ucontext` dump from the signal handler (hook9) showed fault jump target `0x545911227`, while the
relocated `je` should go to `entry+0x17 = 0x45911227`. E.g. PID 2106: entry `0x45911210`, trampoline
`0x4f87dc680` → distance = **-18.8 GB**, far outside rel32 (±2 GB). `(int32_t)(want-next)` truncated to
`0x4d134b9a`, landing 0x500000000 above the target. Host harness (fn at real VA, trampoline at `0x7fff...`)
had accidentally been within range before? No: it only passed once trampoline was placed within range;
after fixing the trampoline it passes with a far trampoline.

Fix (`ps5/hook/main.c`, i==4 trampoline, 36 bytes, no rel32):
```
cmp byte [rdi+0x1e4], 0
jne .notzero          ; 75 0c  (skip 12-byte abs jmp)
mov rax, entry+0x17 ; jmp rax      ; je-taken path
.notzero:
test sil, sil
mov rax, entry+12 ; jmp rax        ; flags preserved -> entry+12 (jne +9) works
```
Host test `host_tests/test_hook_38e1210.c` (real eboot bytes mapped at VA 0x38e1210, far trampoline):
direct = hooked = 19.148272, RESULT: PASS.
Live: mask=4 only (ttpc_hook10) survived into gameplay (#9600+ calls logged); then mask `01234` (all 5)
injected at menu → PID 2343 alive in gameplay (Jupiter, Nautiloid), screenshot `full_gameplay.jpg`.
Hook log pid 2343: `38b22d0` every frame (`cam=0x21e90eac0`, `desiredZoom=10`, `currentZoom=10`,
`pitch=31.716`, `root=(41.8,18.6,-421.4)`, `rot=(0.293,0.526,-0.799)`), `38e1210` ~every 600 calls,
`38bcd60` called too (a1=0x200e11040, a3=stack 0x7ee3c8c2c, a4 alternates heap ptrs); `38ab860`/`38aa760`
not called yet in exploration idle.

### PS5 Create overlay gotcha (screenshot automation)

Pressing `create` opens the PS5 create bar; `cross` then takes a screenshot but the bar **stays open**,
swallows game input, and every further `cross` takes another screenshot (this was filling the gallery
and making menu presses flaky). After `cross` we must press `circle` to close the bar.
`scripts/ps5ctl.py` updated: take_shot = create → wait 2.2s → cross → wait 0.8s → **circle** → poll list;
fetch_shot deletes the remote photo + thumbnail right after download; cleanup loop (4 rounds) removes
any duplicates (list lags a few seconds). Gallery verified back at the user's original 90 photos after runs.

### Automation toolbox (all via local ps5upload engine http://127.0.0.1:19113, no PSN needed)
- `ps5ctl.py launch`, `state`, `inject`, `pad/ hold`, `shot <name>`, `fetch <name>`
- `exp_hook.py <mask> <plugin> <tag>` (kill → mask → launch → menu shot → inject → Continue/Jupiter → popups → shots + log)
- launch lands on the "Press X to continue" title screen: cross → menu (Continue highlighted) → cross → loading (~25-35s) → "tampering" warning + 3 party-limit popups → cross to accept → gameplay.
- Remote Play pairing (`/api/ps5/power/pair` no PIN) worked, but session start needs PSN → blocked (user blocks PSN). Use screenshots + delete.
