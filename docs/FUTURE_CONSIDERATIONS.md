# Future considerations / remaining polish

Status as of port **v1.06** (2026-12-29). The core camera mod, floor clipping and all non-content-gated parity items
are implemented and live-verified on PS5. Everything listed here is either blocked by missing save content, blocked
by hardware (second controller), or optional polish / parked upstream features.

---

## 1. Not verifiable with available saves (code complete)

- **Wildshape table / elemental flag** (`WILDSHAPE_*_PLAYER`, myrmidon flag): all-15-form height table + zoom/vert
  push table + `WILDSHAPE_MYRMIDON_*_PLAYER` elemental detection are implemented (v0.79-v0.86); only cat/bear/owlbear
  heights were observed live because no Lv10+ druid save exists. Needs a Lv10+ druid save for live verification.
- **Planar ally detection** (Cambion/Deva/Djinni `*_PlanarAlly` template push): detection is **inactive** on PS5 —
  client probes (v0.87-v0.94) did not find a FixedString template name in the `ecl::Character` object (only status
  names resolve). Code path harmless (stays 0). Needs both a RE finding for the PS5 template name and a save with a
  controlled planar ally.
- **Unstable bounds** (`COL_RESONANCESTONE_BUFF`, "Steeped in Bliss"): client status detection implemented
  (v0.86), no save with the status exists to verify live.

## 2. Split-screen with two physical controllers

- Single physical DualSense verified (pad index 602x `pad index: slot 1 (native=1) -> pad 0`, character switch,
  L3+R3 overlay capture). Two-pad routing (slot 1 -> pad 0, slot 2 -> pad 1, separate per-slot close view) needs a
  second controller on the console. Code is in place (`core/player_slots.h`, per-slot state).

## 3. Polish / housekeeping items (all done by v1.06)

- DONE v1.04-v1.06: ShellUI overlay live-checked with 39/40 rows (new Camera & Input rows incl. Close Up-Look Limit
  and View Mode Popup), close-view floor clip + -45 deg up-look cap (port-side improvements beyond upstream),
  autoStatus2 log noise removed, log_period default 0, overlay unload/reload + heartbeat/stale-lease watchdog,
  console cleanup (old test plugins/logs removed), release packaging + docs (v1.06).

## 4. Parked engine behaviours / port-side experiments (not upstream PC-mod features, not parity gaps)

Neither of these is a feature of the PC mod (True Third-Person Camera also leaves the stock intro and enemy-turn
cameras untouched); both are stock game behaviour, plus one port-only experiment. Default behaviour approved by user.

- **Combat-intro camera hold ("Modded hold", port-only experiment)**: option exists (config `combat_intro_hold`, fallback menu row, overlay
  `CombatIntroHold`, 31+ rows) but is inactive/default 0: v0.90 diagnostics showed the rendered "Commence Battle!"
  intro camera is not driven by the `GameCameraBehavior` fields we can write (separate cinematic camera path). Default
  = stock intro + 0.55 s continuous resume glide (user approved). Suppressing the intro would need RE of the
  cinematic/intro camera update or camera selection.
- **Enemy-turn camera selection (spider -> spider cuts)**: left as stock engine behaviour (user agreed); enemy
  cameras are bypassed and return to the player camera with one glide (enemy-turn consecutive bypasses skip glide).

## 5. Experimental: self-injecting watcher (HEN-free autoload)

**Status: not started — needs explicit go-ahead.** The shipped one-payload installer, game-start watcher and overlay
autoload require **nexHEN v1.50 build 240**. Other HENs are manual-use only (inject `ttpc.elf` into the running game
each launch, send `ttpc_overlay_host.elf` for the menu); see README "Using another HEN (not nexHEN)". A self-injecting
watcher could remove the nexHEN dependency.

**Idea:** extend `ps5/ttpc_watch/main.c` to ptrace-inject `ttpc.elf` into `PPSA14002` itself when the game starts,
instead of calling nexHEN IPC `SET_PLUGIN` (port 9030). The watcher already detects the game process, and working
ptrace ELF-injection code exists in the overlay host loader. The overlay host could be started the same way or still
sent once per boot by a payload loader.

**Honest confidence assessment:**

- **That it can work on our console: fairly high.** Process detection and ELF injection are both proven pieces; the
  main work is adapting the injector to target the game process. Likely a handful of live iterations.
- **That it will be robust for the majority of users right away: not something to promise.** Risks:
  - Injecting into the game process is riskier than injecting the ShellUI overlay. Timing during game
    startup/loading matters; a badly timed attach can slow or crash the game.
  - Module/symbol resolution for the plugin inside `eboot.bin` differs from the overlay's target and needs live
    testing on every game build.
  - Testing is limited to one PS5 (firmware 14.42) and game `PPSA14002 v01.800.905`; other firmware or loader
    setups are unverified.
  - Each bootloader has its own autoload list format (ElNino `autoload.txt`, Payload Manager, etc.), so "automatic
    for everyone" also needs per-loader handling or documented one-time setup.

**Rollout plan:** keep nexHEN as the supported install path. Ship the self-injecting watcher as an **experimental /
beta** path only after repeated cold launches and a no-nexHEN boot test, then collect feedback from other HEN setups
before treating it as a default. Requires live console iteration and permission to relaunch the game for launch-path
testing.

## 6. Reference

- `docs/PORT_STATUS.md` - full per-version evidence log (v1.01 at the end: floor query RE + live verification).
- `docs/VERIFY_CHECKLIST.md` - current open verification items.
- `ps5/ttpc/main.cpp` - `hook_cam_query`, `native_floor_query`, `far_floor_clip_update`, `ttpc_after_zoom_update`.
- `shellui_overlay/rows.json` - 38 overlay rows.
