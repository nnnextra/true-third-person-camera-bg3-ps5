# Visuals

In-game captures from a PS5 running **True Third-Person Camera** (`TTPC-PS5 v1.08`) with the in-game menu overlay.
Game version `v01.800.905`, PS5 firmware 14.42. No game files are stored here — only screenshots and clips taken
while playing.

| File | What it shows |
|---|---|
| [`hero.jpg`](hero.jpg) / [`hero-1080.jpg`](hero-1080.jpg) | 4K still (3840×2160) + 1080 copy: Rosymorn Monastery Trail, close view. |
| [`stock-vs-ttpc.jpg`](stock-vs-ttpc.jpg) | **STOCK CAMERA** (left) vs **TRUE THIRD-PERSON CAMERA** (right), same spot on the Rosymorn Monastery Trail. |
| [`toggle.mp4`](toggle.mp4) / [`toggle.gif`](toggle.gif) / [`toggle-poster.jpg`](toggle-poster.jpg) | **Close Camera Toggle** — close view, then the wider view. 4 s, 1080p60, silent, no text overlays. |
| [`walking-comparison.mp4`](walking-comparison.mp4) / [`walking-comparison.gif`](walking-comparison.gif) / [`walking-comparison-poster.jpg`](walking-comparison-poster.jpg) | **Stock camera walking, then True Third-Person Camera walking.** 17 s, 1080p60, silent, no text overlays. The GIF preview is a 10 s cut. |
| [`moonrise-pan.mp4`](moonrise-pan.mp4) / [`moonrise-pan.gif`](moonrise-pan.gif) / [`moonrise-pan-poster.jpg`](moonrise-pan-poster.jpg) | Free look inside Moonrise Towers: Hera walks in, pans around and looks up at the ceiling. 15 s, 1080p60, silent, no text overlays. The GIF preview covers the last 6 s. |
| [`free-look-pan.mp4`](free-look-pan.mp4) / [`free-look-pan.gif`](free-look-pan.gif) / [`free-look-pan-poster.jpg`](free-look-pan-poster.jpg) | Free look pan at the Rosymorn Monastery Trail. 13 s, 1080p60, silent, no text overlays. |
| [`moonrise-stairway.jpg`](moonrise-stairway.jpg) / [`moonrise-stairway-1080.jpg`](moonrise-stairway-1080.jpg) | 4K + 1080 still: Moonrise Towers staircase, looking up at the ceiling and statue knights. |
| [`moonrise-vault.jpg`](moonrise-vault.jpg) / [`moonrise-vault-1080.jpg`](moonrise-vault-1080.jpg) | 4K + 1080 still: Moonrise Towers vaulted ceiling, teal glow and gates. |
| [`shoulder-left.jpg`](shoulder-left.jpg) / [`shoulder-left-1080.jpg`](shoulder-left-1080.jpg) | 4K + 1080 still: close view over the left shoulder. |
| [`shoulder-right.jpg`](shoulder-right.jpg) / [`shoulder-right-1080.jpg`](shoulder-right-1080.jpg) | 4K + 1080 still: close view over the right shoulder at the same spot. |
| [`menu-global.png`](menu-global.png) | In-game menu, Global tab — native 1920×1080 PNG capture, no upscaling. |
| [`menu-close-camera.png`](menu-close-camera.png) | In-game menu, Close Camera tab — native 1920×1080 PNG capture. |

## How they were captured

- **Stills** — taken with the PS5's Create button at 4K HDR, fetched from the console gallery, decoded and tone-mapped
  to SDR. Saves: Hera on the *Rosymorn Monastery Trail* and *Moonrise Towers Main Floor*, Act 2. The Moonrise stills
  keep the normal game HUD.
- **Comparison** — stock camera held on the right stick to its closest zoom, and True Third-Person Camera at the same
  trail spot. The still labels the halves `STOCK CAMERA` and `TRUE THIRD-PERSON CAMERA`; none of the videos have text
  overlays.
- **Videos** — recorded with the PS5 gallery recorder (HDR10, 1080p60), tone-mapped to SDR, re-encoded without sound.
  The Close Camera Toggle clip is one press from close view to the wider view; the walking comparison plays the stock
  camera clip first, then the True Third-Person Camera clip.
- **Menus** — the menu is drawn by the optional overlay on the PS5 system shell. PS5 gallery screenshots do not include
  that layer, so menu stills come from Remote Play at its maximum 1920×1080: native 1080p PNGs, no scaling or
  sharpening. A lossless 4K menu capture isn't possible through the gallery or 1080p Remote Play.

## Rebuilding

```sh
python3 scripts/visuals.py rawshot <name>      # PS5 gallery screenshot -> decode JXR -> tone-map -> screenshots/visuals_src/
python3 scripts/visuals.py ingest-jxr <name> <path/to/file.jxr>
python3 scripts/visuals.py frame <name>        # save one Remote Play frame
python3 scripts/build_visuals.py               # build every file in this folder from local captures
```

`scripts/build_visuals.py` needs Pillow, numpy and imageio-ffmpeg. Raw captures live under `screenshots/` locally and
are not committed.
