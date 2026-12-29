#!/usr/bin/env python3
"""Build the published visual assets in docs/visuals/ from local captures.

Inputs (not committed; see .gitignore):
  screenshots/visuals_src/hero.jpg sources: close_rosymorn.png, stock_rosymorn.png, ...
  screenshots/rp/menu_global_rp.jpeg, menu_closecam_rp.jpeg
  screenshots/raw/toggle_raw.webm   (PS5 gallery capture, HDR10 VP9)

Outputs (committed):
  docs/visuals/hero.jpg                 4K hero still, tone-mapped from the console HDR capture
  docs/visuals/stock-vs-ttpc.jpg        side-by-side: stock camera vs True Third-Person Camera
  docs/visuals/menu-global.jpg          in-game settings menu (Global tab)
  docs/visuals/menu-close-camera.jpg    in-game settings menu (Close Camera tab)
  docs/visuals/moonrise-stairway.jpg    4K indoor look-up still (Moonrise Towers, grand staircase + statue knights)
  docs/visuals/moonrise-vault.jpg       4K indoor look-up still (Moonrise Towers, vaulted ceiling + gates)
  docs/visuals/toggle.mp4               1080p60 clip: vista in close view, Square -> stock, Square -> close
  docs/visuals/toggle.gif               960px looping preview of the switch (from the clip)
  docs/visuals/toggle-poster.jpg        poster frame for the clip

Usage:  python3 scripts/build_visuals.py
Needs:  Pillow, numpy, imageio-ffmpeg; macOS Arial for labels (falls back to DejaVu if missing).
"""
import os
import shutil
import subprocess
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
SRC = os.path.join(ROOT, "screenshots", "visuals_src")
RP = os.path.join(ROOT, "screenshots", "rp")
RAW = os.path.join(ROOT, "screenshots", "raw")
OUT = os.path.join(ROOT, "docs", "visuals")

GOLD = (242, 180, 65)
RED = (217, 83, 79)
CREAM = (255, 243, 220)
MUTED = (232, 220, 196)

FONT_CANDIDATES = [
    "/System/Library/Fonts/Supplemental/Arial Bold.ttf",
    "/System/Library/Fonts/Supplemental/Arial.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
]
FONT_REGULAR_CANDIDATES = [
    "/System/Library/Fonts/Supplemental/Arial.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
] + FONT_CANDIDATES


def font(size, bold=True):
    for p in (FONT_CANDIDATES if bold else FONT_REGULAR_CANDIDATES):
        if os.path.exists(p):
            return ImageFont.truetype(p, size)
    return ImageFont.load_default()


def ffmpeg():
    import imageio_ffmpeg
    return imageio_ffmpeg.get_ffmpeg_exe()


def save_jpeg(im, path, quality=92):
    im.convert("RGB").save(path, "JPEG", quality=quality, subsampling=0, optimize=True, progressive=True)
    print("wrote", os.path.relpath(path, ROOT), "%.1f KB" % (os.path.getsize(path) / 1024))


def tag(im, x, y, text, fill, sub=None, text_size=38, sub_size=26):
    """Draw a dark label pill with a coloured accent bar and return its right edge."""
    d = ImageDraw.Draw(im, "RGBA")
    f = font(text_size, True)
    tw = d.textlength(text, font=f)
    bar_w, pad_l, pad_r, pad_y = 10, 20, 24, 10
    tw2 = 0
    if sub:
        f2 = font(sub_size, False)
        tw2 = d.textlength(sub, font=f2)
    w = int(bar_w + pad_l + max(tw, tw2) + pad_r)
    line_h = text_size + 6
    h = pad_y * 2 + line_h + ((sub_size + 6) if sub else 0)
    d.rounded_rectangle((x, y, x + w, y + h), radius=14, fill=(10, 10, 12, 178))
    d.rounded_rectangle((x, y, x + bar_w, y + h), radius=5, fill=fill + (255,))
    d.text((x + bar_w + pad_l, y + pad_y - 3), text, font=f, fill=CREAM + (255,))
    if sub:
        d.text((x + bar_w + pad_l, y + pad_y + line_h), sub, font=f2, fill=MUTED + (255,))
    return x + w


# --------------------------------------------------------------------------- stills

def build_hero():
    im = Image.open(os.path.join(SRC, "close_rosymorn.png"))
    save_jpeg(im, os.path.join(OUT, "hero.jpg"), 93)
    save_jpeg(im.resize((1920, 1080), Image.LANCZOS), os.path.join(OUT, "hero-1080.jpg"), 92)


def build_comparison():
    stock = Image.open(os.path.join(SRC, "stock_rosymorn.png")).resize((1280, 720), Image.LANCZOS)
    mod = Image.open(os.path.join(SRC, "close_rosymorn.png")).resize((1280, 720), Image.LANCZOS)
    canvas = Image.new("RGB", (2560, 720), (8, 8, 10))
    canvas.paste(stock, (0, 0))
    canvas.paste(mod, (1280, 0))
    tag(canvas, 36, 32, "STOCK CAMERA", RED, text_size=38)
    tag(canvas, 1280 + 36, 32, "TRUE THIRD-PERSON CAMERA", GOLD,
        sub="Same spot, same moment. Press Square to switch.", text_size=38, sub_size=25)
    d = ImageDraw.Draw(canvas)
    d.rectangle((1277, 0, 1282, 720), fill=(8, 8, 10))
    save_jpeg(canvas, os.path.join(OUT, "stock-vs-ttpc.jpg"), 92)


def upscale_menu(src, dst):
    im = Image.open(src).convert("RGB")
    im = im.resize((1920, 1080), Image.LANCZOS)
    im = im.filter(ImageFilter.UnsharpMask(radius=1.4, percent=55, threshold=2))
    a = np.asarray(im).astype(np.float32) / 255.0
    a = np.clip((a - 0.5) * 1.035 + 0.5, 0, 1)
    im = Image.fromarray((a * 255 + 0.5).astype(np.uint8))
    save_jpeg(im, dst, 92)


def build_menus():
    upscale_menu(os.path.join(RP, "menu_global_rp.jpeg"), os.path.join(OUT, "menu-global.jpg"))
    upscale_menu(os.path.join(RP, "menu_closecam_rp.jpeg"), os.path.join(OUT, "menu-close-camera.jpg"))


def build_indoor():
    """Indoor look-up stills captured in Moonrise Towers Main Floor (HUD left in on purpose)."""
    for src, name in (("user_shot2.png", "moonrise-stairway"), ("user_shot1.png", "moonrise-vault")):
        path = os.path.join(SRC, src)
        if not os.path.exists(path):
            print("skip", name, "(missing %s)" % os.path.relpath(path, ROOT))
            continue
        im = Image.open(path)
        save_jpeg(im, os.path.join(OUT, name + ".jpg"), 93)
        save_jpeg(im.resize((1920, 1080), Image.LANCZOS), os.path.join(OUT, name + "-1080.jpg"), 92)


# --------------------------------------------------------------------------- video

AUDIO = None


def _f(path):
    # escape for ffmpeg filter option values
    return path.replace("\\", "/").replace(":", "\\:").replace("'", "\\'")


def build_video():
    ff = ffmpeg()
    raw = os.path.join(RAW, "toggle_raw.webm")
    mp4 = os.path.join(OUT, "toggle.mp4")
    poster = os.path.join(OUT, "toggle-poster.jpg")
    if not os.path.exists(raw):
        raise SystemExit("missing %s (export the PS5 clip to screenshots/raw/toggle_raw.webm)" % raw)

    fb = _f(font(32, True).path)
    fr = _f(font(23, False).path)

    # layout (1080p): pills at top-left; accent bar 10px, two-line pill = 92px tall
    def pill(y, w):
        return "drawbox=x=44:y=%d:w=%d:h=92:color=black@0.62:t=fill" % (y, w)

    def accent(y, w, color, t0, t1):
        return ("drawbox=x=44:y=%d:w=10:h=92:color=0x%s@1:t=fill:enable='between(t,%s,%s)'"
                % (y, color, t0, t1))

    def text(expr, y, color, t0, t1, f=fb, size=32, x=74):
        return ("drawtext=fontfile=%s:text='%s':fontsize=%d:fontcolor=0x%s:x=%d:y=%d"
                ":enable='between(t,%s,%s)'" % (f, expr, size, color, x, y, t0, t1))

    W2 = 666  # width of the two-line TTPC pill
    y0 = 44
    # 1st label: 0.55 .. 8.10  (close view)
    l1 = ",".join([
        pill(y0, W2) + ":enable='between(t,0.55,8.12)'",
        accent(y0, W2, "f2b441", 0.55, 8.12),
        text("TRUE THIRD-PERSON CAMERA", y0 + 12, "fff3dc", 0.55, 8.12),
        text("Press Square to switch views", y0 + 52, "e8dcc4", 0.55, 8.12, f=fr, size=23),
    ])
    # 2nd label: 8.52 .. 9.38  (stock far camera)
    W3 = 330
    l2 = ",".join([
        pill(y0, W3) + ":enable='between(t,8.52,9.40)'",
        accent(y0, W3, "d9534f", 8.52, 9.40),
        text("STOCK CAMERA", y0 + 28, "fff3dc", 8.52, 9.40),
    ])
    # 3rd label: 9.84 .. 10.55  (back to close view)
    l3 = ",".join([
        pill(y0, W2) + ":enable='between(t,9.84,10.60)'",
        accent(y0, W2, "f2b441", 9.84, 10.60),
        text("TRUE THIRD-PERSON CAMERA", y0 + 28, "fff3dc", 9.84, 10.60),
    ])

    vf = (
        "zscale=t=linear:npl=100,format=gbrpf32le,zscale=p=bt709,"
        "tonemap=tonemap=hable:desat=0,zscale=t=bt709:m=bt709:r=tv,format=yuv420p,"
        "crop=1920:1080:0:0,eq=saturation=1.12:contrast=1.04,"
        + l1 + "," + l2 + "," + l3 + ","
        "fade=t=in:st=0:d=0.35,fade=t=out:st=10.35:d=0.35"
    )
    cmd = [ff, "-y", "-hide_banner", "-loglevel", "error", "-i", raw,
           "-t", "10.72", "-vf", vf,
           "-c:v", "libx264", "-preset", "slow", "-crf", "22", "-pix_fmt", "yuv420p",
           "-movflags", "+faststart", "-an", mp4]
    subprocess.run(cmd, check=True)
    print("wrote", os.path.relpath(mp4, ROOT), "%.1f MB" % (os.path.getsize(mp4) / 1e6))

    # poster frame (around t=1.5s, clean hero vista with the opening label)
    subprocess.run([ff, "-y", "-hide_banner", "-loglevel", "error", "-ss", "1.5", "-i", mp4,
                    "-frames:v", "1", "-q:v", "2", poster], check=True)
    print("wrote", os.path.relpath(poster, ROOT))

    # looping GIF preview: just the switch (7.1s .. 10.7s of the clip), 800px, 10 fps
    gif = os.path.join(OUT, "toggle.gif")
    gf = ("fps=9,scale=720:-1:flags=lanczos,split[s0][s1];[s0]palettegen=max_colors=128:stats_mode=diff[p];"
          "[s1][p]paletteuse=dither=bayer:bayer_scale=3:diff_mode=rectangle")
    subprocess.run([ff, "-y", "-hide_banner", "-loglevel", "error", "-ss", "7.1", "-t", "3.6",
                    "-i", mp4, "-filter_complex", gf, "-loop", "0", gif], check=True)
    print("wrote", os.path.relpath(gif, ROOT), "%.1f MB" % (os.path.getsize(gif) / 1e6))

    # a compact copy of the 1080p clip for GitHub/Nexus upload limits is the same file; no-op


def main():
    os.makedirs(OUT, exist_ok=True)
    build_hero()
    build_comparison()
    build_menus()
    build_indoor()
    build_video()


if __name__ == "__main__":
    main()
