# Visuals

Real in-game captures from a PS5 running **True Third-Person Camera** (`TTPC-PS5 v1.08`) with the in-game menu
overlay. Game version `v01.800.905`, PS5 firmware 14.42. No game files are stored here — only screenshots and clips
taken while playing.

| File | What it shows |
|---|---|
| [`hero.jpg`](hero.jpg) | 4K still (3840×2160): close view looking down the Rosymorn Monastery Trail. |
| [`hero-1080.jpg`](hero-1080.jpg) | 1920×1080 copy of the same shot, used at the top of the README. |
| [`stock-vs-ttpc.jpg`](stock-vs-ttpc.jpg) | Side-by-side comparison, same save and spot: stock far camera (left) vs close view after pressing Square (right). |
| [`toggle.mp4`](toggle.mp4) | 10-second 1080p60 clip: vista in close view, Square → stock camera, Square → back to close view. No audio. |
| [`toggle.gif`](toggle.gif) | 3.6-second looping preview of the switch (720px, 9 fps), embedded in the README. |
| [`toggle-poster.jpg`](toggle-poster.jpg) | Opening frame of the clip with the caption overlay. |
| [`menu-global.jpg`](menu-global.jpg) | In-game menu (hold L3 + R3), Global tab. |
| [`menu-close-camera.jpg`](menu-close-camera.jpg) | In-game menu, Close Camera tab. |
| [`moonrise-stairway.jpg`](moonrise-stairway.jpg) | 4K indoor look-up still: Hera at the Moonrise Towers staircase between the two statue knights, ceiling and arches above. |
| [`moonrise-stairway-1080.jpg`](moonrise-stairway-1080.jpg) | 1920×1080 copy, used in the README. |
| [`moonrise-vault.jpg`](moonrise-vault.jpg) | 4K indoor look-up still: Moonrise Towers vaulted ceiling, teal glow and ornate gates. |
| [`moonrise-vault-1080.jpg`](moonrise-vault-1080.jpg) | 1920×1080 copy. |

The two Moonrise stills keep the normal game HUD on purpose (captured with the PS5 Create button on Hera's *Moonrise
Towers Main Floor* save, 45h 18m).

## How they were captured

- **Stills** — taken with the PS5's own Create button at 4K HDR, fetched from the console's gallery, decoded and
  tone-mapped to SDR. The save is Hera's *Rosymorn Monastery Trail* (Act 2) on the 40h 37m playthrough.
- **Comparison** — the stock frame was taken with *Use Vanilla Camera in Far View* enabled while close view was off
  (Square toggled off), then the stock camera was turned back on with Square. No character movement in between.
- **Clip** — recorded with the PS5 gallery recorder (HDR10, 1080p60), trimmed, tone-mapped to SDR and captioned.
- **Menu** — the menu is drawn by the optional overlay on the PS5 system shell. PS5 gallery screenshots do not include
  that layer, so menu stills come from the Remote Play video stream (1280×720) and are cleanly upscaled to 1920×1080.

## Rebuilding

The helper scripts are part of the repo:

```sh
python3 scripts/visuals.py rawshot <name>      # PS5 gallery screenshot -> decode JXR -> tone-map -> screenshots/visuals_src/
python3 scripts/visuals.py ingest-jxr <name> <path/to/file.jxr>
python3 scripts/visuals.py frame <name>        # save one Remote Play frame (720p)
python3 scripts/build_visuals.py               # build every file in this folder from local captures
```

`scripts/build_visuals.py` needs Pillow, numpy and imageio-ffmpeg (for ffmpeg). Raw captures live under
`screenshots/` locally and are not committed.
