#!/usr/bin/env python3
"""Generate Miitopia paper-craft storybook UI assets and banner audio.

Pass --icon-src and --banner-src to composite icon.png, gfx/banner.png, and
gfx/ui/banner_emblem.png from original generated master illustrations.
Without those flags, existing icon/banner/emblem PNGs are preserved while
backgrounds, icons, badges, widgets, banner.wav, and sprites.t3s are rebuilt.
"""

import argparse
import math
import os
import random
import struct
import wave
from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GFX = os.path.join(ROOT, "gfx")
FONT_BOLD_PATH = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"

# Authentic Miitopia paper-craft palette (sage, lavender, turquoise-teal, cream)
C_TRANS      = (0, 0, 0, 0)
C_OUTLINE    = (44, 52, 60, 255)
C_TEXT_DARK  = (44, 50, 58, 255)
C_WHITE      = (255, 253, 246, 255)
C_CREAM      = (251, 246, 222, 255)
C_CREAM_SH   = (232, 223, 192, 255)
C_TEAL       = (44, 140, 156, 255)
C_TEAL_LT    = (86, 182, 196, 255)
C_TEAL_DK    = (24, 86, 98, 255)
C_SLATE      = (75, 79, 92, 255)
C_SLATE_LT   = (108, 114, 130, 255)
C_SAGE_BG    = (174, 213, 163)
C_LAV_BG     = (189, 176, 220)
C_GREEN      = (46, 146, 82, 255)
C_GREEN_LT   = (104, 196, 126, 255)
C_GREEN_DK   = (28, 102, 54, 255)
C_GOLD       = (234, 182, 56, 255)
C_GOLD_LT    = (252, 224, 126, 255)
C_POUCH      = (110, 90, 40, 255)
C_POUCH_LT   = (146, 122, 62, 255)
C_POUCH_DK   = (74, 58, 24, 255)
C_BANANA     = (250, 216, 66, 255)
C_BANANA_ORG = (247, 122, 30, 255)
C_BANANA_LT  = (255, 242, 146, 255)
C_MINT       = (60, 224, 146, 255)
C_MINT_LT    = (146, 246, 198, 255)
C_MINT_DK    = (26, 152, 96, 255)
C_TICKET     = (42, 123, 155, 255)
C_TICKET_LT  = (98, 182, 210, 255)
C_TICKET_DK  = (24, 78, 102, 255)
C_CORAL      = (226, 76, 54, 255)
C_CORAL_LT   = (246, 126, 102, 255)
C_ORANGE     = (232, 136, 52, 255)
C_ORANGE_LT  = (248, 178, 96, 255)
C_CHEST      = (127, 106, 168, 255)
C_CHEST_LT   = (164, 144, 202, 255)
C_BERRY      = (186, 78, 102, 255)
C_INDIGO     = (86, 98, 162, 255)
C_SILVER     = (204, 210, 220, 255)
C_SILVER_DK  = (132, 142, 158, 255)
C_SKIN       = (250, 222, 194, 255)
C_BLUSH      = (244, 162, 152, 255)
C_RED_TUNIC  = (202, 66, 62, 255)


def load_font(size):
    try:
        return ImageFont.truetype(FONT_BOLD_PATH, size)
    except OSError:
        return ImageFont.load_default()


def ensure_dirs():
    for sub in ("bg", "ui", "icons", "badges"):
        os.makedirs(os.path.join(GFX, sub), exist_ok=True)


def save_png(img, rel_path):
    full = os.path.join(ROOT, rel_path)
    os.makedirs(os.path.dirname(full), exist_ok=True)
    img.save(full, "PNG")


def crop_cover(img, target_w, target_h, center_y=0.5):
    sw, sh = img.size
    target_ratio = target_w / target_h
    src_ratio = sw / sh
    if src_ratio > target_ratio:
        new_w = int(sh * target_ratio)
        x0 = (sw - new_w) // 2
        box = (x0, 0, x0 + new_w, sh)
    else:
        new_h = int(sw / target_ratio)
        y0 = int((sh - new_h) * center_y)
        y0 = max(0, min(sh - new_h, y0))
        box = (0, y0, sw, y0 + new_h)
    return img.crop(box).resize((target_w, target_h), Image.LANCZOS)


def make_paper_noise_layer(width, height, base_rgb, amp=10, seed=42):
    """Subtle organic mottled craft-paper fiber texture matching image_2.png."""
    rng = random.Random(seed)
    # Multi-scale noise: coarse blotches + medium grain + fine fiber speckles
    gw, gh = max(4, width // 10), max(4, height // 10)
    coarse = Image.new("L", (gw, gh))
    coarse.putdata([128 + rng.randint(-amp * 3, amp * 3) for _ in range(gw * gh)])
    coarse = coarse.resize((width, height), Image.BICUBIC).filter(ImageFilter.GaussianBlur(1.5))

    mw, mh = max(8, width // 3), max(8, height // 3)
    med = Image.new("L", (mw, mh))
    med.putdata([128 + rng.randint(-amp * 2, amp * 2) for _ in range(mw * mh)])
    med = med.resize((width, height), Image.BILINEAR)

    fine = Image.new("L", (width, height))
    fine.putdata([128 + rng.randint(-amp, amp) for _ in range(width * height)])

    cp, mp, fp = coarse.load(), med.load(), fine.load()
    img = Image.new("RGBA", (width, height), base_rgb + (255,))
    px = img.load()
    br, bg, bb = base_rgb
    for y in range(height):
        for x in range(width):
            delta = (cp[x, y] - 128) * 0.45 + (mp[x, y] - 128) * 0.35 + (fp[x, y] - 128) * 0.35
            r = max(0, min(255, int(br + delta)))
            g = max(0, min(255, int(bg + delta)))
            b = max(0, min(255, int(bb + delta * 0.92)))
            px[x, y] = (r, g, b, 255)
    return img


def generate_backgrounds():
    # Top screen: pastel sage craft paper with delicate cream edge trim
    top = make_paper_noise_layer(400, 240, C_SAGE_BG, amp=9, seed=101)
    d = ImageDraw.Draw(top)
    d.line([(0, 238), (399, 238)], fill=(255, 253, 246, 120))
    d.line([(0, 239), (399, 239)], fill=(122, 160, 114, 255))
    d.line([(0, 0), (0, 239)], fill=(140, 178, 130, 180))
    d.line([(399, 0), (399, 239)], fill=(140, 178, 130, 180))
    save_png(top, "gfx/bg/top_bg.png")

    # Bottom screen: pastel lavender craft paper with delicate edge trim
    bot = make_paper_noise_layer(320, 240, C_LAV_BG, amp=9, seed=202)
    d = ImageDraw.Draw(bot)
    d.line([(0, 0), (319, 0)], fill=(255, 253, 246, 110))
    d.line([(0, 238), (319, 238)], fill=(255, 253, 246, 110))
    d.line([(0, 239), (319, 239)], fill=(140, 126, 174, 255))
    d.line([(0, 0), (0, 239)], fill=(154, 140, 188, 180))
    d.line([(319, 0), (319, 239)], fill=(154, 140, 188, 180))
    save_png(bot, "gfx/bg/bottom_bg.png")


def composite_icon_and_emblem(icon_src_path):
    src = Image.open(icon_src_path).convert("RGBA")

    # 1. icon.png (48x48) with crisp cream inner bevel and teal hairline
    icon = crop_cover(src, 48, 48, center_y=0.45)
    d = ImageDraw.Draw(icon)
    d.rectangle([0, 0, 47, 47], outline=C_TEAL_DK)
    d.rectangle([1, 1, 46, 46], outline=C_WHITE)
    save_png(icon, "icon.png")

    # 2. gfx/ui/banner_emblem.png (296x42) supersampled 2x for clean smooth curves
    s = 2
    W, H = 296 * s, 42 * s
    base = Image.new("RGBA", (W, H), C_TRANS)
    paper = make_paper_noise_layer(W, H, (44, 140, 156), amp=6, seed=303)
    overlay = Image.new("RGBA", (W, H), C_TRANS)
    od = ImageDraw.Draw(overlay)
    # Soft top sheen + subtle bottom shade (alpha-composited, preserving opacity)
    od.rectangle([0, 0, W, 11 * s], fill=(120, 210, 222, 48))
    od.rectangle([0, 32 * s, W, H], fill=(18, 66, 78, 56))
    paper = Image.alpha_composite(paper, overlay)

    mask = Image.new("L", (W, H), 0)
    md = ImageDraw.Draw(mask)
    md.rounded_rectangle([0, 0, W - 1, H - 1], radius=8 * s, fill=255)
    base.paste(paper, (0, 0), mask)

    bd = ImageDraw.Draw(base)
    bd.rounded_rectangle([0, 0, W - 1, H - 1], radius=8 * s, outline=C_TEAL_DK, width=2)
    bd.rounded_rectangle([2, 2, W - 3, H - 3], radius=7 * s, outline=C_WHITE, width=2)

    # Cameo circular portrait cropped from icon_src on the left (x=5..39)
    cam_sz = 32 * s
    cameo = crop_cover(src, cam_sz, cam_sz, center_y=0.40)
    cmask = Image.new("L", (cam_sz, cam_sz), 0)
    ImageDraw.Draw(cmask).ellipse([0, 0, cam_sz - 1, cam_sz - 1], fill=255)
    cx, cy = 6 * s, 5 * s
    bd.ellipse([cx - 3, cy - 3, cx + cam_sz + 2, cy + cam_sz + 2], fill=C_GOLD, outline=C_WHITE, width=2)
    base.paste(cameo, (cx, cy), cmask)

    # Soft vertical divider separating cameo from text area (text starts cleanly at x=54)
    bd.line([(44 * s, 7 * s), (44 * s, 35 * s)], fill=(255, 253, 246, 120), width=2)

    emblem = base.resize((296, 42), Image.LANCZOS)
    save_png(emblem, "gfx/ui/banner_emblem.png")


def composite_banner(banner_src_path):
    src = Image.open(banner_src_path).convert("RGBA")
    # 3x supersample for crisp typography and borders
    s = 3
    W, H = 256 * s, 128 * s
    art = crop_cover(src, W, H, center_y=0.58)
    d = ImageDraw.Draw(art)

    # Subtle bright storybook title in the open upper-right sky
    font_title = load_font(28 * s)
    font_sub = load_font(10 * s)

    tx, ty = 114 * s, 18 * s
    # Soft drop shadow + teal outline so white lettering pops cleanly over turquoise sky
    d.text((tx + 2 * s, ty + 2 * s), "Miitopia", font=font_title, fill=(24, 92, 108, 190))
    d.text((tx, ty), "Miitopia", font=font_title, fill=C_WHITE,
           stroke_width=2 * s, stroke_fill=(36, 124, 140, 255))

    # Cute tiny gold diamond sparkle above the title
    sx, sy = 234 * s, 15 * s
    d.polygon([(sx, sy - 6 * s), (sx + 2 * s, sy - 2 * s), (sx + 6 * s, sy),
               (sx + 2 * s, sy + 2 * s), (sx, sy + 6 * s), (sx - 2 * s, sy + 2 * s),
               (sx - 6 * s, sy), (sx - 2 * s, sy - 2 * s)],
              fill=(255, 244, 166, 255), outline=(210, 156, 44, 255))

    # Teal pill subtitle right underneath
    sub_text = "3DS Save Editor"
    sb = d.textbbox((0, 0), sub_text, font=font_sub)
    sw = sb[2] - sb[0]
    sh = sb[3] - sb[1]
    px0, py0 = 128 * s, 54 * s
    pw, ph = sw + 18 * s, sh + 10 * s
    d.rounded_rectangle([px0 + 2, py0 + 3, px0 + pw + 2, py0 + ph + 3],
                        radius=ph // 2, fill=(24, 72, 82, 120))
    d.rounded_rectangle([px0, py0, px0 + pw, py0 + ph],
                        radius=ph // 2, fill=C_TEAL, outline=C_WHITE, width=max(2, s))
    d.text((px0 + (pw - sw) // 2 - sb[0], py0 + (ph - sh) // 2 - sb[1]),
           sub_text, font=font_sub, fill=C_WHITE)

    # Clean ivory inner bevel + subtle teal border
    d.rectangle([0, 0, W - 1, H - 1], outline=C_TEAL_DK, width=s)
    d.rectangle([s, s, W - 1 - s, H - 1 - s], outline=(255, 253, 246, 220), width=s)

    banner = art.resize((256, 128), Image.LANCZOS)
    save_png(banner, "gfx/banner.png")


def generate_banner_wav():
    """Synthesize a bouncy whimsical ~1.5s 22050 Hz 16-bit PCM mono inn chime."""
    sr = 22050
    dur = 1.48
    n_samples = int(sr * dur)
    samples = [0.0] * n_samples

    notes = [
        (0.00, 0.14, 523.25, 0.34, "marimba"),
        (0.11, 0.14, 659.25, 0.34, "marimba"),
        (0.22, 0.14, 783.99, 0.36, "marimba"),
        (0.34, 0.11, 987.77, 0.28, "bell"),
        (0.45, 0.11, 880.00, 0.24, "chirp"),
        (0.56, 0.65, 1046.50, 0.40, "bell"),
        (0.56, 0.55, 523.25, 0.22, "marimba"),
        (0.56, 0.55, 659.25, 0.18, "marimba"),
        (0.86, 0.48, 1567.98, 0.14, "sparkle"),
    ]

    for start_t, length, freq, amp, voice in notes:
        i0 = int(start_t * sr)
        i1 = min(n_samples, int((start_t + length) * sr))
        for i in range(i0, i1):
            t = (i - i0) / sr
            u = t / max(length, 1e-4)
            attack = min(1.0, t / 0.008)
            if voice == "marimba":
                env = attack * math.exp(-t * 11.0)
                val = math.sin(2 * math.pi * freq * t) + 0.28 * math.sin(2 * math.pi * freq * 3.0 * t) * math.exp(-t * 25.0)
            elif voice == "chirp":
                env = attack * math.exp(-t * 14.0)
                glide = freq * (1.0 + 0.18 * (1.0 - u))
                val = math.sin(2 * math.pi * glide * t)
            elif voice == "sparkle":
                env = attack * math.exp(-t * 6.5)
                val = math.sin(2 * math.pi * freq * t) * (0.7 + 0.3 * math.sin(2 * math.pi * 12.0 * t))
            else:
                env = attack * math.exp(-t * 4.8)
                val = (
                    0.75 * math.sin(2 * math.pi * freq * t)
                    + 0.25 * math.sin(2 * math.pi * freq * 2.0 * t) * math.exp(-t * 8.0)
                    + 0.12 * math.sin(2 * math.pi * freq * 4.0 * t) * math.exp(-t * 16.0)
                )
            samples[i] += amp * env * val

    out_path = os.path.join(GFX, "banner.wav")
    with wave.open(out_path, "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(sr)
        frames = bytearray()
        for s in samples:
            s = max(-0.92, min(0.92, s * 0.78))
            frames += struct.pack("<h", int(s * 32767.0))
        wf.writeframes(bytes(frames))


def ss_icon(draw_fn, rel_path, size=16, scale=4):
    hi = Image.new("RGBA", (size * scale, size * scale), C_TRANS)
    draw_fn(hi, ImageDraw.Draw(hi), scale)
    save_png(hi.resize((size, size), Image.LANCZOS), rel_path)


def generate_icons():
    # 1. Gold money pouch (olive-brown pouch tied at neck with cream G, like image_2.png)
    def gold(im, d, s):
        d.polygon([(5 * s, 2 * s), (11 * s, 2 * s), (9 * s, 5 * s), (7 * s, 5 * s)],
                  fill=C_POUCH_LT, outline=C_POUCH_DK)
        d.ellipse([2 * s, 4.5 * s, 14 * s, 14.8 * s], fill=C_POUCH, outline=C_POUCH_DK, width=s)
        d.ellipse([3.5 * s, 5.5 * s, 9 * s, 9.5 * s], fill=C_POUCH_LT)
        d.rectangle([5.5 * s, 4.2 * s, 10.5 * s, 5.6 * s], fill=C_GOLD, outline=C_POUCH_DK, width=max(1, s // 2))
        f = load_font(7 * s)
        b = d.textbbox((0, 0), "G", font=f)
        tw, th = b[2] - b[0], b[3] - b[1]
        d.text((8 * s - tw // 2 - b[0], 10 * s - th // 2 - b[1]), "G", font=f, fill=C_GOLD_LT)
    ss_icon(gold, "gfx/icons/icon_gold.png")

    # 2. HP Banana (golden-yellow with warm sunset-orange belly shading, like image_2.png)
    def banana(im, d, s):
        d.polygon([
            (3 * s, 10 * s), (5 * s, 13 * s), (10 * s, 13.5 * s), (13.5 * s, 10 * s),
            (13 * s, 6 * s), (10.5 * s, 2.5 * s), (9 * s, 3 * s), (10.5 * s, 6.5 * s),
            (9.5 * s, 10 * s), (6 * s, 10.5 * s)
        ], fill=C_BANANA, outline=C_OUTLINE)
        # Bold rounded banana curve with orange lower belly
        d.arc([2 * s, 2 * s, 14 * s, 13 * s], 10, 175, fill=C_OUTLINE, width=int(5.2 * s))
        d.arc([2 * s, 2 * s, 14 * s, 13 * s], 15, 170, fill=C_BANANA_ORG, width=int(3.6 * s))
        d.arc([2.4 * s, 1.5 * s, 13.6 * s, 12.1 * s], 18, 165, fill=C_BANANA, width=int(2.6 * s))
        d.arc([3 * s, 1.4 * s, 13 * s, 11 * s], 30, 140, fill=C_BANANA_LT, width=max(2, s))
        d.rectangle([10 * s, 1.6 * s, 12.5 * s, 4 * s], fill=C_POUCH, outline=C_OUTLINE, width=max(1, s // 2))
    # Cleaner crescent banana drawn via clean polygon layering
    def banana_clean(im, d, s):
        outer = [
            (2.2 * s, 9.2 * s), (3.5 * s, 12.2 * s), (7.2 * s, 14.0 * s),
            (11.4 * s, 12.6 * s), (13.8 * s, 8.6 * s), (13.6 * s, 4.2 * s),
            (11.6 * s, 2.4 * s), (10.4 * s, 3.2 * s), (10.6 * s, 6.2 * s),
            (8.6 * s, 9.4 * s), (5.2 * s, 10.2 * s), (2.8 * s, 8.6 * s),
        ]
        d.polygon(outer, fill=C_BANANA, outline=C_OUTLINE, width=max(2, int(0.8 * s)))
        belly = [
            (3.4 * s, 11.2 * s), (7.0 * s, 13.0 * s), (10.8 * s, 11.8 * s),
            (12.6 * s, 8.6 * s), (11.2 * s, 8.6 * s), (8.8 * s, 10.9 * s), (5.4 * s, 11.1 * s),
        ]
        d.polygon(belly, fill=C_BANANA_ORG)
        d.line([(4.8 * s, 10.4 * s), (8.6 * s, 9.5 * s), (10.8 * s, 6.2 * s)],
               fill=C_BANANA_LT, width=max(2, int(0.9 * s)))
        d.polygon(outer, outline=C_OUTLINE, width=max(2, int(0.8 * s)))
        d.rectangle([10.3 * s, 1.5 * s, 12.6 * s, 3.6 * s], fill=C_POUCH, outline=C_OUTLINE, width=max(1, s // 2))
    ss_icon(banana_clean, "gfx/icons/icon_bananas.png")

    # 3. MP Candy (mint-green swirly wrapped bonbon, matching image_2.png!)
    def candy(im, d, s):
        d.polygon([(1.2 * s, 4.2 * s), (5.2 * s, 7.6 * s), (1.2 * s, 11.6 * s)],
                  fill=C_MINT, outline=C_OUTLINE, width=max(2, int(0.75 * s)))
        d.polygon([(14.8 * s, 4.2 * s), (10.8 * s, 7.6 * s), (14.8 * s, 11.6 * s)],
                  fill=C_MINT, outline=C_OUTLINE, width=max(2, int(0.75 * s)))
        d.ellipse([3.8 * s, 3.8 * s, 12.2 * s, 12.2 * s],
                  fill=C_MINT, outline=C_OUTLINE, width=max(2, int(0.8 * s)))
        d.arc([4.8 * s, 4.8 * s, 11.2 * s, 11.2 * s], 180, 340, fill=C_MINT_LT, width=int(1.6 * s))
        d.arc([5.0 * s, 5.4 * s, 11.0 * s, 11.4 * s], 15, 165, fill=C_MINT_DK, width=int(1.1 * s))
        d.ellipse([5.4 * s, 5.4 * s, 7.4 * s, 7.4 * s], fill=C_WHITE)
    ss_icon(candy, "gfx/icons/icon_candies.png")

    # 4. Game Ticket (teal-blue notched arcade ticket, matching image_2.png!)
    def ticket(im, d, s):
        d.rounded_rectangle([1.0 * s, 3.2 * s, 15.0 * s, 12.8 * s], radius=1.2 * s,
                            fill=C_TICKET, outline=C_OUTLINE, width=max(2, int(0.75 * s)))
        d.rounded_rectangle([2.4 * s, 4.5 * s, 13.6 * s, 11.5 * s], radius=0.8 * s,
                            outline=C_TICKET_LT, width=max(1, int(0.55 * s)))
        # Side ticket notches
        d.ellipse([-0.5 * s, 6.2 * s, 2.5 * s, 9.8 * s], fill=C_TRANS)
        d.ellipse([13.5 * s, 6.2 * s, 16.5 * s, 9.8 * s], fill=C_TRANS)
        # Cute pale-cyan controller/star emblem inside
        d.rounded_rectangle([4.8 * s, 6.2 * s, 11.2 * s, 9.8 * s], radius=1.4 * s,
                            fill=C_TICKET_LT, outline=C_TICKET_DK, width=max(1, s // 2))
        d.ellipse([6.0 * s, 7.2 * s, 7.4 * s, 8.6 * s], fill=C_WHITE)
        d.ellipse([8.6 * s, 7.2 * s, 10.0 * s, 8.6 * s], fill=C_WHITE)
    ss_icon(ticket, "gfx/icons/icon_tickets.png")

    # 5. Target Save (cozy orange-roofed Inn cottage, like image_2.png!)
    def inn_target(im, d, s):
        d.rectangle([3 * s, 7.2 * s, 13 * s, 14.2 * s],
                    fill=C_CREAM, outline=C_OUTLINE, width=max(2, int(0.75 * s)))
        d.polygon([(1.2 * s, 8.2 * s), (8 * s, 1.8 * s), (14.8 * s, 8.2 * s)],
                  fill=C_ORANGE, outline=C_OUTLINE, width=max(2, int(0.75 * s)))
        d.polygon([(3.2 * s, 7.2 * s), (8 * s, 3.0 * s), (11 * s, 5.8 * s)], fill=C_ORANGE_LT)
        d.rounded_rectangle([6.3 * s, 9.6 * s, 9.7 * s, 14.2 * s], radius=0.8 * s,
                            fill=C_POUCH, outline=C_OUTLINE, width=max(1, s // 2))
        d.rectangle([4.2 * s, 9.2 * s, 5.6 * s, 11.0 * s], fill=C_GOLD_LT, outline=C_OUTLINE, width=max(1, s // 3))
        d.rectangle([10.4 * s, 9.2 * s, 11.8 * s, 11.0 * s], fill=C_GOLD_LT, outline=C_OUTLINE, width=max(1, s // 3))
    ss_icon(inn_target, "gfx/icons/icon_target.png")

    # 6. Party (cute friendly chibi Warrior Mii face in silver visor helm!)
    def party(im, d, s):
        d.ellipse([2.5 * s, 2.2 * s, 13.5 * s, 14.2 * s],
                  fill=C_SKIN, outline=C_OUTLINE, width=max(2, int(0.75 * s)))
        d.pieslice([2.2 * s, 1.2 * s, 13.8 * s, 10.6 * s], 180, 360,
                   fill=C_SILVER, outline=C_OUTLINE, width=max(2, int(0.75 * s)))
        # Helmet visor ribs
        for rx in (5.2 * s, 8.0 * s, 10.8 * s):
            d.line([(rx, 2.6 * s), (rx, 5.6 * s)], fill=C_SILVER_DK, width=max(1, int(0.6 * s)))
        d.line([(3.0 * s, 6.0 * s), (13.0 * s, 6.0 * s)], fill=C_OUTLINE, width=max(1, int(0.55 * s)))
        # Cute normal dot eyes, rosy cheeks, cheerful smile
        d.ellipse([5.0 * s, 7.6 * s, 6.6 * s, 9.4 * s], fill=C_OUTLINE)
        d.ellipse([9.4 * s, 7.6 * s, 11.0 * s, 9.4 * s], fill=C_OUTLINE)
        d.ellipse([3.8 * s, 9.6 * s, 5.2 * s, 10.8 * s], fill=C_BLUSH)
        d.ellipse([10.8 * s, 9.6 * s, 12.2 * s, 10.8 * s], fill=C_BLUSH)
        d.chord([6.0 * s, 9.2 * s, 10.0 * s, 12.6 * s], 0, 180, fill=C_RED_TUNIC, outline=C_OUTLINE)
    ss_icon(party, "gfx/icons/icon_party.png")

    # 7. Backup (cozy lavender-wood Inn chest with sunny gold clasp + green save dot)
    def backup(im, d, s):
        d.rounded_rectangle([1.8 * s, 5.2 * s, 14.2 * s, 14.2 * s], radius=1.2 * s,
                            fill=C_CHEST, outline=C_OUTLINE, width=max(2, int(0.75 * s)))
        d.rounded_rectangle([1.8 * s, 4.2 * s, 14.2 * s, 8.2 * s], radius=1.2 * s,
                            fill=C_CHEST_LT, outline=C_OUTLINE, width=max(2, int(0.75 * s)))
        d.rectangle([6.4 * s, 7.2 * s, 9.6 * s, 10.6 * s],
                    fill=C_GOLD, outline=C_OUTLINE, width=max(1, s // 2))
        d.polygon([(8 * s, 4.4 * s), (5.2 * s, 1.8 * s), (10.8 * s, 1.8 * s)],
                  fill=C_GREEN_LT, outline=C_OUTLINE, width=max(1, s // 2))
    ss_icon(backup, "gfx/icons/icon_backup.png")

    # 8. Restore (turquoise-teal circular rewind arrow)
    def restore(im, d, s):
        d.arc([2.4 * s, 2.4 * s, 13.6 * s, 13.6 * s], -40, 235,
              fill=C_OUTLINE, width=int(3.6 * s))
        d.arc([2.4 * s, 2.4 * s, 13.6 * s, 13.6 * s], -35, 230,
              fill=C_TEAL_LT, width=int(2.2 * s))
        d.polygon([(1.8 * s, 7.0 * s), (5.8 * s, 1.6 * s), (8.2 * s, 6.8 * s)],
                  fill=C_TEAL, outline=C_OUTLINE, width=max(1, s // 2))
    ss_icon(restore, "gfx/icons/icon_restore.png")

    # 9. Files (stacked cream paper-craft sheets)
    def files(im, d, s):
        d.rounded_rectangle([4.2 * s, 1.8 * s, 13.6 * s, 12.6 * s], radius=0.8 * s,
                            fill=C_CREAM_SH, outline=C_OUTLINE, width=max(2, int(0.7 * s)))
        d.rounded_rectangle([2.2 * s, 3.6 * s, 11.8 * s, 14.4 * s], radius=0.8 * s,
                            fill=C_CREAM, outline=C_OUTLINE, width=max(2, int(0.7 * s)))
        for ly in (6.6 * s, 9.0 * s, 11.4 * s):
            d.line([(4.2 * s, ly), (9.8 * s, ly)], fill=C_TEAL, width=max(2, int(0.9 * s)))
    ss_icon(files, "gfx/icons/icon_files.png")

    # 10. Log (cream notebook + coral pen)
    def log_icon(im, d, s):
        d.rounded_rectangle([1.8 * s, 2.4 * s, 10.8 * s, 14.0 * s], radius=0.8 * s,
                            fill=C_CREAM, outline=C_OUTLINE, width=max(2, int(0.7 * s)))
        for ly in (5.6 * s, 8.2 * s, 10.8 * s):
            d.line([(3.6 * s, ly), (8.6 * s, ly)], fill=C_SLATE_LT, width=max(2, int(0.7 * s)))
        d.line([(7.6 * s, 12.2 * s), (13.8 * s, 2.6 * s)], fill=C_OUTLINE, width=int(2.8 * s))
        d.line([(7.6 * s, 12.2 * s), (13.8 * s, 2.6 * s)], fill=C_CORAL, width=int(1.6 * s))
    ss_icon(log_icon, "gfx/icons/icon_log.png")

    # 11. Switch Save Source (teal + coral opposing arrows)
    def switch_icon(im, d, s):
        d.line([(2.0 * s, 5.2 * s), (10.8 * s, 5.2 * s)], fill=C_TEAL, width=int(2.2 * s))
        d.polygon([(14.4 * s, 5.2 * s), (9.8 * s, 1.8 * s), (9.8 * s, 8.6 * s)],
                  fill=C_TEAL_LT, outline=C_OUTLINE, width=max(1, s // 2))
        d.line([(5.2 * s, 11.0 * s), (14.0 * s, 11.0 * s)], fill=C_CORAL, width=int(2.2 * s))
        d.polygon([(1.6 * s, 11.0 * s), (6.2 * s, 7.6 * s), (6.2 * s, 14.4 * s)],
                  fill=C_CORAL_LT, outline=C_OUTLINE, width=max(1, s // 2))
    ss_icon(switch_icon, "gfx/icons/icon_switch.png")

    # 12. OK check seal (fresh Miitopia leaf green circle + white check)
    def ok_icon(im, d, s):
        d.ellipse([1.8 * s, 1.8 * s, 14.2 * s, 14.2 * s],
                  fill=C_GREEN, outline=C_OUTLINE, width=max(2, int(0.75 * s)))
        d.ellipse([3.2 * s, 3.2 * s, 12.8 * s, 12.8 * s],
                  outline=C_GREEN_LT, width=max(1, int(0.6 * s)))
        d.line([(4.8 * s, 8.2 * s), (7.2 * s, 10.6 * s), (11.4 * s, 5.4 * s)],
               fill=C_WHITE, width=int(1.8 * s))
    ss_icon(ok_icon, "gfx/icons/icon_ok.png")


def generate_ui_widgets():
    # Clean paper-craft pointer triangle (14x14)
    def cursor(im, d, s):
        d.polygon([(2.4 * s, 2.2 * s), (12.2 * s, 7.6 * s), (2.4 * s, 13.0 * s)],
                  fill=(24, 72, 82, 110))
        d.polygon([(1.6 * s, 1.4 * s), (11.6 * s, 6.8 * s), (1.6 * s, 12.2 * s)],
                  fill=C_WHITE, outline=C_TEAL_DK, width=max(2, int(0.9 * s)))
        d.polygon([(3.2 * s, 3.6 * s), (9.2 * s, 6.8 * s), (3.2 * s, 10.0 * s)],
                  fill=C_TEAL_LT)
    ss_icon(cursor, "gfx/ui/cursor_pointer.png", size=14, scale=4)

    # Coral-red speech-bubble "!" pin matching image_2.png
    def alert_pin(im, d, s):
        d.ellipse([2.4 * s, 1.2 * s, 15.6 * s, 13.4 * s],
                  fill=C_CORAL, outline=C_WHITE, width=max(2, int(0.8 * s)))
        d.polygon([(7.0 * s, 12.4 * s), (9.0 * s, 17.0 * s), (11.0 * s, 12.4 * s)],
                  fill=C_CORAL, outline=C_WHITE, width=max(1, s // 2))
        d.ellipse([3.2 * s, 2.0 * s, 14.8 * s, 12.6 * s], fill=C_CORAL)
        d.rectangle([7.9 * s, 3.6 * s, 10.1 * s, 8.8 * s], fill=C_WHITE)
        d.ellipse([7.8 * s, 9.7 * s, 10.2 * s, 11.9 * s], fill=C_WHITE)
    ss_icon(alert_pin, "gfx/ui/alert_shield.png", size=18, scale=4)


def make_badge(label, w, h, bg, hi, border, text_col, lock=False, rel_path=""):
    s = 4
    hi_img = Image.new("RGBA", (w * s, h * s), C_TRANS)
    d = ImageDraw.Draw(hi_img)
    d.rounded_rectangle([0, 0, w * s - 1, h * s - 1], radius=4 * s,
                        fill=bg, outline=border, width=s)
    hi_ov = Image.new("RGBA", (w * s, h * s), C_TRANS)
    ImageDraw.Draw(hi_ov).rounded_rectangle([s, s, w * s - 1 - s, (h // 2) * s],
                                            radius=3 * s, fill=(255, 255, 255, 52))
    hi_img = Image.alpha_composite(hi_img, hi_ov)
    d = ImageDraw.Draw(hi_img)
    d.rounded_rectangle([0, 0, w * s - 1, h * s - 1], radius=4 * s,
                        outline=border, width=s)
    (hi,)  # keep arg signature clean

    font = load_font(int((8.5 if len(label) <= 5 else 7.6) * s))
    b = d.textbbox((0, 0), label, font=font)
    tw, th = b[2] - b[0], b[3] - b[1]

    if lock:
        # Clean mini white padlock on left
        d.arc([4.5 * s, 4.2 * s, 9.5 * s, 9.6 * s], 180, 360, fill=C_WHITE, width=s)
        d.rounded_rectangle([3.8 * s, 8.2 * s, 10.2 * s, 13.8 * s], radius=s, fill=C_WHITE)
        d.ellipse([6.3 * s, 10.0 * s, 7.7 * s, 11.8 * s], fill=bg)
        tx = 12 * s + ((w - 14) * s - tw) // 2 - b[0]
    else:
        tx = (w * s - tw) // 2 - b[0]
    ty = (h * s - th) // 2 - b[1]
    d.text((tx, ty), label, font=font, fill=text_col)
    save_png(hi_img.resize((w, h), Image.LANCZOS), rel_path)


def generate_badges():
    make_badge("US",       42, 18, C_SLATE,  (98, 102, 118, 90),  C_WHITE,   C_WHITE,     rel_path="gfx/badges/badge_us.png")
    make_badge("EU",       42, 18, C_INDIGO, (124, 136, 198, 90), C_WHITE,   C_WHITE,     rel_path="gfx/badges/badge_eu.png")
    make_badge("JP",       42, 18, C_BERRY,  (214, 112, 134, 90), C_WHITE,   C_WHITE,     rel_path="gfx/badges/badge_jp.png")
    make_badge("US/EU",    42, 18, C_CHEST,  (164, 144, 202, 90), C_WHITE,   C_WHITE,     rel_path="gfx/badges/badge_useu.png")
    make_badge("CART",     42, 18, C_CREAM,  (255, 255, 255, 90), C_TEAL,    C_TEXT_DARK, rel_path="gfx/badges/badge_cart.png")
    make_badge("SD",       42, 18, C_TEAL,   (86, 182, 196, 90),  C_WHITE,   C_WHITE,     rel_path="gfx/badges/badge_sd.png")
    make_badge("CHK",      42, 18, C_GREEN,  (104, 196, 126, 90), C_WHITE,   C_WHITE,     rel_path="gfx/badges/badge_chk.png")
    make_badge("TEST",     42, 18, C_GOLD,   (252, 224, 126, 90), C_OUTLINE, C_TEXT_DARK, rel_path="gfx/badges/badge_test.png")
    make_badge("LOCKED",   58, 18, C_SLATE,  (108, 114, 130, 90), C_WHITE,   C_WHITE,     lock=True, rel_path="gfx/badges/badge_ro.png")


def generate_t3s():
    entries = [
        "--atlas -f rgba8888 -z auto",
        "bg/top_bg.png",
        "bg/bottom_bg.png",
        "ui/banner_emblem.png",
        "ui/cursor_pointer.png",
        "ui/alert_shield.png",
        "icons/icon_gold.png",
        "icons/icon_tickets.png",
        "icons/icon_bananas.png",
        "icons/icon_candies.png",
        "icons/icon_backup.png",
        "icons/icon_restore.png",
        "icons/icon_party.png",
        "icons/icon_files.png",
        "icons/icon_log.png",
        "icons/icon_switch.png",
        "icons/icon_target.png",
        "icons/icon_ok.png",
        "badges/badge_us.png",
        "badges/badge_eu.png",
        "badges/badge_jp.png",
        "badges/badge_useu.png",
        "badges/badge_cart.png",
        "badges/badge_sd.png",
        "badges/badge_chk.png",
        "badges/badge_test.png",
        "badges/badge_ro.png",
    ]
    with open(os.path.join(GFX, "sprites.t3s"), "w", encoding="ascii", newline="\n") as f:
        f.write("\n".join(entries) + "\n")


def main():
    parser = argparse.ArgumentParser(description="Generate Miitopia paper-craft UI assets.")
    parser.add_argument("--icon-src", help="Master square portrait image for icon.png & banner_emblem.png")
    parser.add_argument("--banner-src", help="Master 16:9 illustration image for gfx/banner.png")
    args = parser.parse_args()

    ensure_dirs()
    generate_backgrounds()
    if args.icon_src:
        composite_icon_and_emblem(args.icon_src)
    if args.banner_src:
        composite_banner(args.banner_src)
    generate_banner_wav()
    generate_ui_widgets()
    generate_icons()
    generate_badges()
    generate_t3s()
    print("Generated Miitopia paper-craft UI assets and banner.wav successfully.")


if __name__ == "__main__":
    main()
