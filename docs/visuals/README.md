# Visuals

Real in-game captures from a PS5 running **True Third-Person Camera** (`TTPC-PS5 v1.08`) with the in-game menu
overlay. Game version `v01.800.905`, PS5 firmware 14.42. No game files are stored here — only screenshots and clips
taken while playing.

| File | What it shows |
|---|---|
| [`hero.jpg`](hero.jpg) / [`hero-1080.jpg`](hero-1080.jpg) | 4K still (3840×2160) + 1080 copy: close view on the Rosymorn Monastery Trail. |
| [`stock-vs-ttpc.jpg`](stock-vs-ttpc.jpg) | **BEFORE / AFTER** comparison, same spot on the trail: stock camera zoomed in as far as it goes (left) vs True Third-Person Camera after holding Square (right). |
| [`toggle.mp4`](toggle.mp4) / [`toggle.gif`](toggle.gif) / [`toggle-poster.jpg`](toggle-poster.jpg) | One-button toggle, 4 s 1080p60: starts in True Third-Person Camera (`AFTER`), one tap of Square returns to the stock camera (`BEFORE`). Silent. |
| [`camera-tracking.mp4`](camera-tracking.mp4) / [`camera-tracking.gif`](camera-tracking.gif) / [`camera-tracking-poster.jpg`](camera-tracking-poster.jpg) | Camera tracking, 12 s 1080p60: `BEFORE` stock camera walking (far above, soft follow) vs `AFTER` True Third-Person Camera walking (locked close behind the character). Silent. |
| [`free-look-pan.mp4`](free-look-pan.mp4) / [`free-look-pan.gif`](free-look-pan.gif) / [`free-look-pan-poster.jpg`](free-look-pan-poster.jpg) | Free-look pan across the Rosymorn Monastery vista with the right stick, 13 s 1080p60. Silent. |
| [`moonrise-stairway.jpg`](moonrise-stairway.jpg) / [`moonrise-stairway-1080.jpg`](moonrise-stairway-1080.jpg) | 4K indoor look-up still: Hera at the Moonrise Towers staircase between the two statue knights, ceiling and arches above. |
| [`moonrise-vault.jpg`](moonrise-vault.jpg) / [`moonrise-vault-1080.jpg`](moonrise-vault-1080.jpg) | 4K indoor look-up still: Moonrise Towers vaulted ceiling, teal glow and ornate gates. |
| [`shoulder-left.jpg`](shoulder-left.jpg) / [`shoulder-left-1080.jpg`](shoulder-left-1080.jpg) | 4K + 1080 still: close view over Hera's left shoulder on the trail. |
| [`shoulder-right.jpg`](shoulder-right.jpg) / [`shoulder-right-1080.jpg`](shoulder-right-1080.jpg) | 4K + 1080 still: after holding Triangle, the same spot over her right shoulder. |
| [`menu-global.png`](menu-global.png) | In-game menu (hold L3 + R3), Global tab — **native 1920×1080** capture, no upscaling. |
| [`menu-close-camera.png`](menu-close-camera.png) | In-game menu, Close Camera tab — native 1920×1080 capture. |

## How they were captured

- **Stills** — taken with the PS5's own Create button at 4K HDR, fetched from the console gallery, decoded and
  tone-mapped to SDR. Saves: Hera on the *Rosymorn Monastery Trail* (40h 37m) and *Moonrise Towers Main Floor*
  (45h 18m), Act 2. The Moonrise stills keep the normal game HUD on purpose.
- **BEFORE / AFTER comparison** — both stills were taken on the Rosymorn trail without companions in frame. `BEFORE`
  is the stock camera held on the right stick until it reached its closest zoom; `AFTER` is True Third-Person Camera
  after holding Square (1.9 close zoom). No camera tricks or different spots.
- **Toggle clip** — recorded on the Rosymorn cliff with the PS5 gallery recorder, then captioned `AFTER` /
  `BEFORE` and trimmed. It shows the real single tap: mod on first, one tap back to the stock camera.
- **Camera tracking clip** — two PS5 gallery recordings placed back to back: stock camera walking (`BEFORE`) and
  True Third-Person Camera walking (`AFTER`), with matching labels.
- **Free-look pan** — a PS5 gallery recording at the Rosymorn cliff, kept full length, re-encoded without sound.
- **Menus** — the menu is drawn by the optional overlay on the PS5 system shell. PS5 gallery screenshots do not
  include that layer, so menu stills come from the Remote Play video stream at its maximum **1920×1080**; these are
  native 1080p PNGs with no scaling or sharpening. A lossless 4K menu capture is not possible through the gallery or
  1080p Remote Play.

## Rebuilding

The helper scripts are part of the repo:

```sh
python3 scripts/visuals.py rawshot <name>      # PS5 gallery screenshot -> decode JXR -> tone-map -> screenshots/visuals_src/
python3 scripts/visuals.py ingest-jxr <name> <path/to/file.jxr>
python3 scripts/visuals.py frame <name>        # save one Remote Play frame
python3 scripts/build_visuals.py               # build every file in this folder from local captures
```

`scripts/build_visuals.py` needs Pillow, numpy and imageio-ffmpeg (for ffmpeg). Raw captures live under
`screenshots/` locally and are not committed.
