#!/usr/bin/env python3
"""Build the published visual assets in docs/visuals/ from local captures.

Inputs (not committed; see .gitignore), all under screenshots/:
  visuals_src/close_rosymorn.png, user_shot1.png   4K tone-mapped stills (hero, Moonrise vault)
  visuals_src/menu_global_hd.png, menu_close_hd.png  native 1080p Remote Play frames of the in-game menu
  visuals_src/sel_*.jpg, sel_*.mp4                 user-selected stills/clips (review/photos/selection)
  visuals_src/user_shot1.png                       Moonrise vault still

Outputs (committed in docs/visuals/):
  hero.jpg / hero-1080.jpg                 hero vista (unchanged)
  stock-vs-ttpc.jpg                        stock camera vs True Third-Person Camera still, labelled STOCK CAMERA / TRUE THIRD-PERSON CAMERA
  toggle.mp4 / toggle.gif / toggle-poster.jpg   Close Camera Toggle clip, no overlay text, silent
  walking-comparison.mp4 / .gif / -poster.jpg   stock camera walking, then True Third-Person Camera walking, no text
  free-look-pan.mp4 / .gif / -poster.jpg   free-look pan at the Rosymorn cliff, no text, silent
  moonrise-pan.mp4 / .gif / -poster.jpg    Moonrise Towers interior pan / look-up clip, tone-mapped, no text, silent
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


def big_label(im, text, cx, top=30, big_size=76):
    """PC-mod-style BEFORE/AFTER label: big white Arial Black with black outline, centred."""
    d = ImageDraw.Draw(im)
    fb = font(big_size, "black")
    wb = d.textlength(text, font=fb)
    d.text((cx - wb / 2, top), text, font=fb, fill=(255, 255, 255), stroke_width=7, stroke_fill=(0, 0, 0))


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
    big_label(canvas, "STOCK CAMERA", 640, top=26, big_size=58)
    big_label(canvas, "TRUE THIRD-PERSON CAMERA", 1280 + 640, top=26, big_size=58)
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
    """Close Camera Toggle: raw selected clip (True Third-Person Camera close view -> one press -> wider view). No text."""
    ff = ffmpeg()
    src = os.path.join(SRC, "sel_single_tap_toggle.mp4")
    mp4 = os.path.join(OUT, "toggle.mp4")
    subprocess.run([ff, "-y", "-hide_banner", "-loglevel", "error", "-i", src,
                    "-vf", "fps=60,scale=1920:1080:flags=lanczos,setsar=1",
                    "-c:v", "libx264", "-preset", "slow", "-crf", "19", "-pix_fmt", "yuv420p",
                    "-movflags", "+faststart", "-an", mp4], check=True)
    print("wrote %-34s %6.1f MB" % (os.path.relpath(mp4, ROOT), os.path.getsize(mp4) / 1e6))
    poster_from(mp4, os.path.join(OUT, "toggle-poster.jpg"), 0.75)
    make_gif(mp4, os.path.join(OUT, "toggle.gif"), width=640, fps=12, colors=144)


def build_walking_comparison():
    """Stock camera walking (full clip), then True Third-Person Camera walking (full clip). No text overlays."""
    ff = ffmpeg()
    a = os.path.join(SRC, "sel_stock_walking.mp4")   # 10.34 s stock camera walking
    b = os.path.join(SRC, "sel_ttpc_walking.mp4")    # 6.87 s True Third-Person Camera walking
    mp4 = os.path.join(OUT, "walking-comparison.mp4")
    fc = (
        "[0:v]fps=60,scale=1920:1080:flags=lanczos,setsar=1,setpts=PTS-STARTPTS[a];"
        "[1:v]fps=60,scale=1920:1080:flags=lanczos,setsar=1,setpts=PTS-STARTPTS[b];"
        "[a][b]concat=n=2:v=1:a=0[v]"
    )
    subprocess.run([ff, "-y", "-hide_banner", "-loglevel", "error", "-i", a, "-i", b,
                    "-filter_complex", fc, "-map", "[v]", "-an",
                    "-c:v", "libx264", "-preset", "slow", "-crf", "21", "-pix_fmt", "yuv420p",
                    "-movflags", "+faststart", mp4], check=True)
    print("wrote %-34s %6.1f MB" % (os.path.relpath(mp4, ROOT), os.path.getsize(mp4) / 1e6))
    poster_from(mp4, os.path.join(OUT, "walking-comparison-poster.jpg"), 12.5)
    # GIF preview: 5 s stock walking + 5 s TTPC walking (the full MP4 keeps both full clips)
    short = os.path.join(ROOT, "screenshots", "visuals_src", "_walking_gif_src.mp4")
    subprocess.run([ff, "-y", "-hide_banner", "-loglevel", "error", "-i", mp4, "-filter_complex",
                    "[0:v]trim=start=0.8:end=5.8,setpts=PTS-STARTPTS[a];"
                    "[0:v]trim=start=11.0:end=16.0,setpts=PTS-STARTPTS[b];"
                    "[a][b]concat=n=2:v=1:a=0[v]", "-map", "[v]", "-an",
                    "-c:v", "libx264", "-preset", "veryfast", "-crf", "18", "-pix_fmt", "yuv420p", short], check=True)
    make_gif(short, os.path.join(OUT, "walking-comparison.gif"), width=560, fps=7, colors=96, bayer=3)
    for old in ("camera-tracking.mp4", "camera-tracking.gif", "camera-tracking-poster.jpg"):
        q = os.path.join(OUT, old)
        if os.path.exists(q):
            os.remove(q)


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


def build_moonrise_pan():
    """Moonrise Towers interior clip (HDR10 gallery recording): tone-map to SDR, silent, no text overlays."""
    ff = ffmpeg()
    src = os.path.join(SRC, "sel_moonrise_pan.webm")
    mp4 = os.path.join(OUT, "moonrise-pan.mp4")
    vf = ("zscale=t=linear:npl=100,format=gbrpf32le,zscale=p=bt709,"
          "tonemap=tonemap=hable:desat=0,zscale=t=bt709:m=bt709:r=tv,format=yuv420p,"
          "crop=1920:1080:0:0,eq=saturation=1.12:contrast=1.04")
    subprocess.run([ff, "-y", "-hide_banner", "-loglevel", "error", "-i", src, "-vf", vf,
                    "-c:v", "libx264", "-preset", "slow", "-crf", "20", "-pix_fmt", "yuv420p",
                    "-movflags", "+faststart", "-an", mp4], check=True)
    print("wrote %-34s %6.1f MB" % (os.path.relpath(mp4, ROOT), os.path.getsize(mp4) / 1e6))
    poster_from(mp4, os.path.join(OUT, "moonrise-pan-poster.jpg"), 12.2)
    make_gif(mp4, os.path.join(OUT, "moonrise-pan.gif"), start=8.0, dur=6.4, width=600, fps=8, colors=128)


def build_all():
    os.makedirs(OUT, exist_ok=True)
    build_hero()
    build_comparison()
    build_moonrise_and_shoulders()
    build_menus()
    build_toggle()
    build_walking_comparison()
    build_free_look_pan()
    build_moonrise_pan()


if __name__ == "__main__":
    build_all()
