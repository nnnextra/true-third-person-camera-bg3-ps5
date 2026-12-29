# Verification checklist (v1.06, 2026-12-29)

Most items from the v0.86 checklist are now verified live (see `docs/PORT_STATUS.md`). Remaining open items:

## A. Content-gated / hardware-blocked (cannot verify with current saves)
- [ ] Lv10+ druid wildshape forms (myrmidon/elemental flag, all 15-form height table) - no save.
- [ ] Planar ally detection (inactive on PS5, needs template-name RE + save) - no save.
- [ ] Steeped in Bliss unstable bounds (`COL_RESONANCESTONE_BUFF`) - no save.
- [ ] Split-screen two-controller routing (slot 1 -> pad 0, slot 2 -> pad 1) - needs 2nd physical controller.

## B. Optional polish verification
- [x] ShellUI overlay with updated rows.json (40 rows): verified live v1.04-v1.05 (menu stays open, no idle hint,
      View Mode Popup toggle default off; overlay.log `model rows=40 presets=8`).
- [x] Close-view steep up-look: floor clip works at every yaw + -45 deg up-look cap (v1.06 live verified).

## Closed since v0.86 (verified live)
- Combat entry zoom wobble / pitch preserved / stock intro + resume glide / enemy-turn glide skip.
- FTB 0->1 and 1->0 (700 ms clear debounce 701/714 ms).
- Action-window recenter (9x) + SelectMode-exit recenter.
- Real controller pad index (602x pad 0), character switch.
- Far-view floor clip with the real native floor query (v1.01): `far floor clip: zoom X -> Y (floor y=.. src=1|2
  root y=.. rot.y=.. it=N)`; verified 10 lines on PID 2282, 60 fps, camera stays >= floor+0.1.
- R3-menu custom preset manifest (`preset list: 11 entries (1 custom) from manifest`).
