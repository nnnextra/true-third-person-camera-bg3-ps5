#!/usr/bin/env python3
"""Build the published visual assets in docs/visuals/ from local captures.

Inputs (not committed; see .gitignore), all under screenshots/:
  visuals_src/close_rosymorn.png, user_shot1.png   4K tone-mapped stills (hero, Moonrise vault)
  visuals_src/menu_global_hd.png, menu_close_hd.png  native 1080p Remote Play frames of the in-game menu
  visuals_src/sel_*.jpg, sel_*.mp4                 user-selected stills/clips (review/photos/selection)
  visuals_src/user_shot1.png                       Moonrise vault still

Outputs (committed in docs/visuals/):
  hero.jpg / hero-1080.jpg                 hero vista (unchanged)
  stock-vs-ttpc.jpg                        BEFORE (stock camera, closest zoom) vs AFTER (True Third-Person Camera)
  toggle.mp4 / toggle.gif / toggle-poster.jpg   one-tap toggle clip (AFTER -> BEFORE), labelled, silent
  camera-tracking.mp4 / .gif / -poster.jpg BEFORE stock walking vs AFTER TTPC walking, labelled
  free-look-pan.mp4 / .gif / -poster.jpg   free-look pan at the Rosymorn cliff, silent
  moonrise-vault*.jpg, moonrise-stairway*.jpg     Moonrise look-up stills (stairway from the selected ceiling shot)
  shoulder-left*.jpg, shoulder-right*.jpg  shoulder-swap pair (4K + 1080)
  menu-global.png, menu-close-camera.png   native 1920x1080 captures of the in-game menu (no upscaling)

Usage:  python3 scripts/build_visuals.py
Needs:  Pillow, numpy, imageio-ffmpeg; macOS Arial fonts for BEFORE/AFTER labels.
"""
import os
import shutil
import subprocess
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
SRC = os.path.join(ROOT, "screenshots", "visuals_src")
OUT = os.path.join(ROOT, "docs", "visuals")

ARIAL_BLACK = "/System/Library/Fonts/Supplemental/Arial Black.ttf"
ARIAL_BOLD = "/System/Library/Fonts/Supplemental/Arial Bold.ttf"
ARIAL = "/System/Library/Fonts/Supplemental/Arial.ttf"


def font(size, kind="bold"):
    p = {"black": ARIAL_BLACK, "bold": ARIAL_BOLD, "regular": ARIAL}.get(kind, ARIAL_BOLD)
    if not os.path.exists(p):
        return ImageFont.load_default()
    return ImageFont.truetype(p, size)


def ffmpeg():
    import imageio_ffmpeg
    return imageio_ffmpeg.get_ffmpeg_exe()


def _f(path):
    return path.replace("\\", "/").replace(":", "\\:").replace("'", "\\'")


F_BLACK = _f(ARIAL_BLACK)
F_BOLD = _f(ARIAL_BOLD)


def save_jpeg(im, path, quality=92):
    im.convert("RGB").save(path, "JPEG", quality=quality, subsampling=0, optimize=True, progressive=True)
    print("wrote %-34s %6.1f KB" % (os.path.relpath(path, ROOT), os.path.getsize(path) / 1024))


def save_pair(im, name, quality=93):
    """Save a 4K JPEG + a 1920x1080 JPEG from a 3840x2160 image."""
    im = im.convert("RGB")
    save_jpeg(im, os.path.join(OUT, name + ".jpg"), quality)
    save_jpeg(im.resize((1920, 1080), Image.LANCZOS), os.path.join(OUT, name + "-1080.jpg"), 92)


def big_label(im, big, sub, cx, top=30, big_size=76, sub_size=34):
    """PC-mod-style BEFORE/AFTER label: big white Arial Black with black outline, small subline below, centred."""
    d = ImageDraw.Draw(im)
    fb = font(big_size, "black")
    wb = d.textlength(big, font=fb)
    d.text((cx - wb / 2, top), big, font=fb, fill=(255, 255, 255), stroke_width=7, stroke_fill=(0, 0, 0))
    fs = font(sub_size, "bold")
    ws = d.textlength(sub, font=fs)
    d.text((cx - ws / 2, top + big_size + 14), sub, font=fs, fill=(255, 255, 255), stroke_width=4, stroke_fill=(0, 0, 0))


# --------------------------------------------------------------------------- stills

def build_hero():
    im = Image.open(os.path.join(SRC, "close_rosymorn.png"))
    save_jpeg(im, os.path.join(OUT, "hero.jpg"), 93)
    save_jpeg(im.resize((1920, 1080), Image.LANCZOS), os.path.join(OUT, "hero-1080.jpg"), 92)


def build_comparison():
    left = Image.open(os.path.join(SRC, "sel_stock_closest.jpg")).convert("RGB").resize((1280, 720), Image.LANCZOS)
    right = Image.open(os.path.join(SRC, "sel_ttpc_closest.jpg")).convert("RGB").resize((1280, 720), Image.LANCZOS)
    canvas = Image.new("RGB", (2560, 720), (8, 8, 10))
    canvas.paste(left, (0, 0))
    canvas.paste(right, (1280, 0))
    big_label(canvas, "BEFORE", "Stock camera - zoomed in as far as it goes", 640, top=22, big_size=76, sub_size=32)
    big_label(canvas, "AFTER", "True Third-Person Camera - hold Square", 1280 + 640, top=22, big_size=76, sub_size=32)
    ImageDraw.Draw(canvas).rectangle((1277, 0, 1282, 720), fill=(8, 8, 10))
    save_jpeg(canvas, os.path.join(OUT, "stock-vs-ttpc.jpg"), 92)


def build_moonrise_and_shoulders():
    # Moonrise vault stays on the original capture; the stairway still comes from the selected "ceiling shot".
    save_pair(Image.open(os.path.join(SRC, "user_shot1.png")), "moonrise-vault")
    save_pair(Image.open(os.path.join(SRC, "sel_ceiling.jpg")), "moonrise-stairway")
    # Shoulder-swap pair: keep the original selected JPEGs as the 4K files, add 1080 previews.
    for src_name, name in (("sel_shoulder_left.jpg", "shoulder-left"), ("sel_shoulder_right.jpg", "shoulder-right")):
        src = os.path.join(SRC, src_name)
        im = Image.open(src).convert("RGB")
        shutil.copyfile(src, os.path.join(OUT, name + ".jpg"))
        print("wrote %-34s %6.1f KB (copied 4K)" % ("docs/visuals/" + name + ".jpg", os.path.getsize(os.path.join(OUT, name + ".jpg")) / 1024))
        save_jpeg(im.resize((1920, 1080), Image.LANCZOS), os.path.join(OUT, name + "-1080.jpg"), 92)


def build_menus():
    """Native 1920x1080 PNGs captured from the 1080p60 Remote Play stream - no scaling, no sharpening."""
    for src_name, name in (("menu_global_hd.png", "menu-global.png"), ("menu_close_hd.png", "menu-close-camera.png")):
        src = os.path.join(SRC, src_name)
        im = Image.open(src).convert("RGB")
        if im.size != (1920, 1080):
            raise SystemExit("%s is %s, expected 1920x1080" % (src_name, im.size))
        dst = os.path.join(OUT, name)
        im.save(dst, "PNG", optimize=True)
        print("wrote %-34s %6.1f KB (native 1080p)" % ("docs/visuals/" + name, os.path.getsize(dst) / 1024))
    for old in ("menu-global.jpg", "menu-close-camera.jpg"):
        p = os.path.join(OUT, old)
        if os.path.exists(p):
            os.remove(p)


# --------------------------------------------------------------------------- video helpers

def dt(text, fnt, size, y, t0=None, t1=None, borderw=6, x="(w-text_w)/2"):
    s = ("drawtext=fontfile=%s:text='%s':fontsize=%d:fontcolor=white:borderw=%d:bordercolor=black:x=%s:y=%d"
         % (fnt, text, size, borderw, x, y))
    if t0 is not None:
        s += ":enable='between(t,%s,%s)'" % (t0, t1)
    return s


def pc_labels(big, sub, t0, t1, big_size=78, sub_size=32, top=28):
    return ",".join([
        dt(big, F_BLACK, big_size, top, t0, t1, borderw=7),
        dt(sub, F_BOLD, sub_size, top + big_size + 16, t0, t1, borderw=4),
    ])


def make_gif(mp4, gif, start=0.0, dur=None, width=720, fps=10, colors=144, bayer=3):
    ff = ffmpeg()
    gf = ("fps=%d,scale=%d:-1:flags=lanczos,split[s0][s1];[s0]palettegen=max_colors=%d:stats_mode=diff[p];"
          "[s1][p]paletteuse=dither=bayer:bayer_scale=%d:diff_mode=rectangle" % (fps, width, colors, bayer))
    cmd = [ff, "-y", "-hide_banner", "-loglevel", "error", "-ss", str(start)]
    if dur is not None:
        cmd += ["-t", str(dur)]
    cmd += ["-i", mp4, "-filter_complex", gf, "-loop", "0", gif]
    subprocess.run(cmd, check=True)
    print("wrote %-34s %6.1f MB" % (os.path.relpath(gif, ROOT), os.path.getsize(gif) / 1e6))


def poster_from(mp4, jpg, t):
    ff = ffmpeg()
    subprocess.run([ff, "-y", "-hide_banner", "-loglevel", "error", "-ss", str(t), "-i", mp4,
                    "-frames:v", "1", "-q:v", "2", jpg], check=True)
    print("wrote %-34s %6.1f KB" % (os.path.relpath(jpg, ROOT), os.path.getsize(jpg) / 1024))


def build_toggle():
    """Single tap of Square: AFTER (True Third-Person Camera) -> one tap -> BEFORE (stock camera)."""
    ff = ffmpeg()
    src = os.path.join(SRC, "sel_single_tap_toggle.mp4")
    mp4 = os.path.join(OUT, "toggle.mp4")
    # switch in the source happens between 1.70 and 1.83 s
    vf = ",".join([
        "fps=60", "scale=1920:1080:flags=lanczos", "setsar=1",
        pc_labels("AFTER", "True Third-Person Camera - one-button toggle", 0.12, 1.64),
        pc_labels("BEFORE", "Stock camera", 1.98, 3.72),
        "fade=t=in:st=0:d=0.15", "fade=t=out:st=3.72:d=0.14",
    ])
    subprocess.run([ff, "-y", "-hide_banner", "-loglevel", "error", "-i", src, "-t", "3.86", "-vf", vf,
                    "-c:v", "libx264", "-preset", "slow", "-crf", "19", "-pix_fmt", "yuv420p",
                    "-movflags", "+faststart", "-an", mp4], check=True)
    print("wrote %-34s %6.1f MB" % (os.path.relpath(mp4, ROOT), os.path.getsize(mp4) / 1e6))
    poster_from(mp4, os.path.join(OUT, "toggle-poster.jpg"), 0.75)
    make_gif(mp4, os.path.join(OUT, "toggle.gif"), width=640, fps=12, colors=144)


def build_tracking():
    """BEFORE stock walking (far above, soft follow) -> AFTER TTPC close walking (locked behind)."""
    ff = ffmpeg()
    a = os.path.join(SRC, "sel_stock_walking.mp4")   # 10.34 s stock camera walking
    b = os.path.join(SRC, "sel_ttpc_walking.mp4")    # 6.87 s TTPC close walking
    mp4 = os.path.join(OUT, "camera-tracking.mp4")
    fc = (
        "[0:v]trim=start=0.8:end=6.8,setpts=PTS-STARTPTS,fps=60,scale=1920:1080:flags=lanczos,setsar=1[a];"
        "[1:v]trim=start=0.4:end=6.4,setpts=PTS-STARTPTS,fps=60,scale=1920:1080:flags=lanczos,setsar=1[b];"
        "[a][b]concat=n=2:v=1:a=0[c];"
        "[c]" + ",".join([
            dt("CAMERA TRACKING", F_BOLD, 28, 38, borderw=5, x="48"),
            pc_labels("BEFORE", "Stock camera - far above, soft follow", 0.18, 5.82, sub_size=36, top=92),
            pc_labels("AFTER", "True Third-Person Camera - locked behind you", 6.18, 11.80, sub_size=36, top=92),
            "fade=t=in:st=0:d=0.2", "fade=t=out:st=11.78:d=0.2",
        ]) + "[v]"
    )
    subprocess.run([ff, "-y", "-hide_banner", "-loglevel", "error", "-i", a, "-i", b,
                    "-filter_complex", fc, "-map", "[v]", "-an",
                    "-c:v", "libx264", "-preset", "slow", "-crf", "21", "-pix_fmt", "yuv420p",
                    "-movflags", "+faststart", mp4], check=True)
    print("wrote %-34s %6.1f MB" % (os.path.relpath(mp4, ROOT), os.path.getsize(mp4) / 1e6))
    poster_from(mp4, os.path.join(OUT, "camera-tracking-poster.jpg"), 8.2)
    # GIF preview: a tighter 7.8 s cut (BEFORE 0.5-3.9 s + AFTER 6.2-10.6 s) keeps the file around 7 MB
    short = os.path.join(ROOT, "screenshots", "visuals_src", "_tracking_gif_src.mp4")
    subprocess.run([ff, "-y", "-hide_banner", "-loglevel", "error", "-i", mp4, "-filter_complex",
                    "[0:v]trim=start=0.5:end=3.9,setpts=PTS-STARTPTS[a];"
                    "[0:v]trim=start=6.2:end=10.6,setpts=PTS-STARTPTS[b];"
                    "[a][b]concat=n=2:v=1:a=0[v]", "-map", "[v]", "-an",
                    "-c:v", "libx264", "-preset", "veryfast", "-crf", "18", "-pix_fmt", "yuv420p", short], check=True)
    make_gif(short, os.path.join(OUT, "camera-tracking.gif"), width=640, fps=8, colors=96, bayer=4)


def build_free_look_pan():
    """Free-look pan at the Rosymorn cliff (selected 'landscape demo of free camera' clip), silent, full length."""
    ff = ffmpeg()
    src = os.path.join(SRC, "sel_free_look_pan.mp4")   # 12.89 s, 1920x1080 59.94, SDR H.264
    mp4 = os.path.join(OUT, "free-look-pan.mp4")
    subprocess.run([ff, "-y", "-hide_banner", "-loglevel", "error", "-i", src,
                    "-vf", "scale=1920:1080:flags=lanczos,setsar=1",
                    "-c:v", "libx264", "-preset", "slow", "-crf", "21", "-pix_fmt", "yuv420p",
                    "-movflags", "+faststart", "-an", mp4], check=True)
    print("wrote %-34s %6.1f MB" % (os.path.relpath(mp4, ROOT), os.path.getsize(mp4) / 1e6))
    poster_from(mp4, os.path.join(OUT, "free-look-pan-poster.jpg"), 3.4)
    make_gif(mp4, os.path.join(OUT, "free-look-pan.gif"), start=0.8, dur=4.6, width=640, fps=9, colors=128)


def build_all():
    os.makedirs(OUT, exist_ok=True)
    build_hero()
    build_comparison()
    build_moonrise_and_shoulders()
    build_menus()
    build_toggle()
    build_tracking()
    build_free_look_pan()


if __name__ == "__main__":
    build_all()
