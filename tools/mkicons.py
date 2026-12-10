#!/usr/bin/env python3
"""Generate the project's own placeholder app art (no game assets): Android launcher icons, Vita LiveArea."""
import os
from PIL import Image, ImageDraw, ImageFont
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
FONT = '/usr/share/fonts/liberation-serif-fonts/LiberationSerif-Bold.ttf'

def art(w, h, title=True, sub=True):
    im = Image.new('RGB', (w, h)); d = ImageDraw.Draw(im)
    for y in range(h):                                   # night-sky gradient
        t = y / max(1, h - 1); d.line([(0, y), (w, y)], fill=(int(8 + 14 * t), int(14 + 30 * t), int(40 + 70 * t)))
    s = min(w, h)
    d.line([(w * 0.18, h * 0.92), (w * 0.86, h * 0.06)], fill=(170, 18, 30), width=max(2, s // 28))   # red slash
    if title:
        f = ImageFont.truetype(FONT, int(s * 0.34)); txt = 'FSN'
        bw = d.textlength(txt, font=f)
        d.text(((w - bw) / 2, h * 0.5 - s * 0.24), txt, font=f, fill=(238, 238, 245), stroke_width=max(1, s // 90), stroke_fill=(60, 0, 8))
    if sub:
        f2 = ImageFont.truetype(FONT, max(9, int(s * 0.085))); t2 = 'native port'
        bw = d.textlength(t2, font=f2); d.text(((w - bw) / 2, h * 0.5 + s * 0.15), t2, font=f2, fill=(200, 210, 235))
    return im

for name, px in [('mdpi', 48), ('hdpi', 72), ('xhdpi', 96), ('xxhdpi', 144), ('xxxhdpi', 192)]:
    art(px, px, sub=px >= 96).save(f'{ROOT}/android/app/src/main/res/mipmap-{name}/ic_launcher.png')
# ---- PS Vita LiveArea: moonlit night, a sword in the stone (original procedural art, no game assets)
import math, random
from PIL import ImageFilter
SERIF = '/usr/share/fonts/google-noto-vf/NotoSerif[wght].ttf'

def serif(size, weight):
    f = ImageFont.truetype(SERIF, size)
    try: f.set_variation_by_axes([weight])
    except Exception: pass
    return f

def lerp(a, b, t): return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(3))

def grain(im, seed):   # +-2 noise so the 8-bit palette doesn't band the gradients
    rnd = random.Random(seed); px = im.load(); w, h = im.size
    for y in range(h):
        for x in range(w):
            n = rnd.randint(-2, 2); r, g, b = px[x, y]
            px[x, y] = (max(0, min(255, r + n)), max(0, min(255, g + n)), max(0, min(255, b + n)))
    return im

def scene(w, h, moon, sword, hill_y, title=None, ss=4, stars=140, seed=7):
    W, H = w * ss, h * ss; S = min(W, H)
    im = Image.new('RGB', (W, H)); d = ImageDraw.Draw(im)
    top, mid, bot = (5, 7, 22), (20, 24, 62), (78, 46, 84)            # night sky, warm horizon
    for y in range(H):
        t = y / (H - 1)
        d.line([(0, y), (W, y)], fill=lerp(top, mid, t / 0.6) if t < 0.6 else lerp(mid, bot, (t - 0.6) / 0.4))
    rnd = random.Random(seed)                                          # stars
    for _ in range(stars):
        x, y = rnd.random() * W, rnd.random() * H * hill_y * 0.95
        r = ss * (0.35 + rnd.random() ** 3 * 1.1); b = int(120 + rnd.random() * 135)
        d.ellipse([x - r, y - r, x + r, y + r], fill=(b, b, min(255, b + 20)))
    mx, my, mr = moon[0] * W, moon[1] * H, moon[2] * S                 # moon, glow, soft maria
    glow = Image.new('L', (W, H)); ImageDraw.Draw(glow).ellipse([mx - mr * 1.9, my - mr * 1.9, mx + mr * 1.9, my + mr * 1.9], fill=120)
    im = Image.composite(Image.new('RGB', (W, H), (150, 160, 210)), im, glow.filter(ImageFilter.GaussianBlur(mr * 0.7)))
    d = ImageDraw.Draw(im); d.ellipse([mx - mr, my - mr, mx + mr, my + mr], fill=(236, 234, 222))
    maria = Image.new('L', (W, H)); m = ImageDraw.Draw(maria)
    for cx, cy, cr in [(-.30, -.20, .30), (.25, .05, .22), (-.05, .40, .16), (.12, -.42, .12), (-.45, .28, .10)]:
        m.ellipse([mx + (cx - cr) * mr, my + (cy - cr) * mr, mx + (cx + cr) * mr, my + (cy + cr) * mr], fill=46)
    im = Image.composite(Image.new('RGB', (W, H), (150, 150, 160)), im, maria.filter(ImageFilter.GaussianBlur(mr * 0.08)))
    d = ImageDraw.Draw(im)
    ink = (6, 6, 16)                                                   # hill silhouette
    hy = hill_y * H; pts = [(0, H)]
    for i in range(201):
        u = i / 200
        pts.append((W * u, hy + H * (0.05 * math.sin(u * 5.1 + 0.6) + 0.025 * math.sin(u * 13 + 2) + 0.28 * (u - sword[0]) ** 2)))
    pts.append((W, H)); d.polygon(pts, fill=ink)
    sx, L = sword[0] * W, sword[1] * S                                 # sword, tip buried in a stone
    base = hy + H * (0.05 * math.sin(sword[0] * 5.1 + 0.6) + 0.025 * math.sin(sword[0] * 13 + 2)) - L * 0.06
    ang = math.radians(sword[2] if len(sword) > 2 else -7)
    def P(q):   # sword space (x right, y up, units of L) -> image, tilted around the base
        return [(sx + (x * math.cos(ang) - y * math.sin(ang)) * L, base - (x * math.sin(ang) + y * math.cos(ang)) * L) for x, y in q]
    lit, steel = (150, 152, 190), (34, 34, 58)
    d.polygon(P([(-.05, -.1), (-.058, .60), (0, .62), (0, -.1)]), fill=steel)            # blade, shadow half
    d.polygon(P([(0, -.1), (0, .62), (.058, .60), (.05, -.1)]), fill=lit)                # blade, moonlit half
    d.line(P([(.003, -.05), (.003, .58)]), fill=(205, 208, 236), width=max(1, int(L * .008)))
    d.polygon(P([(-.24, .67), (-.20, .62), (-.03, .6), (.03, .6), (.20, .62), (.24, .67),   # crossguard, flared tips
                 (.19, .665), (.04, .655), (-.04, .655), (-.19, .665)]), fill=ink)
    d.polygon(P([(-.025, .65), (.025, .65), (.022, .85), (-.022, .85)]), fill=ink)       # grip + wrap
    for k in range(5):
        y = .67 + k * .036; d.line(P([(-.024, y), (.024, y + .016)]), fill=steel, width=max(1, int(L * .007)))
    (px, py), = P([(0, .885)]); pr = L * .045; d.ellipse([px - pr, py - pr, px + pr, py + pr], fill=ink)   # pommel
    d.polygon([(sx - L * .26, base + L * .12), (sx - L * .2, base + L * .01), (sx - L * .05, base - L * .03),   # stone
               (sx + L * .12, base - L * .01), (sx + L * .27, base + L * .12)], fill=ink)
    if title:
        tx, ty, tsize, sub = title
        f = serif(int(tsize * ss), 600); txt = 'fsnr-native'
        tw = d.textlength(txt, font=f); x0 = tx * W - tw / 2
        d.text((x0, ty * H), txt, font=f, fill=(240, 236, 224), stroke_width=ss, stroke_fill=(10, 8, 20))
        ly = ty * H + tsize * ss * 1.32
        d.line([(x0, ly), (x0 + tw, ly)], fill=(206, 40, 56), width=max(ss, int(ss * tsize / 14)))
        if sub:
            f2 = serif(int(tsize * ss * 0.36), 400); w2 = d.textlength(sub, font=f2)
            d.text((tx * W - w2 / 2, ly + tsize * ss * 0.16), sub, font=f2, fill=(196, 200, 224))
    return grain(im.resize((w, h), Image.LANCZOS), seed)

v = f'{ROOT}/engine/vita/sce_sys'
q = lambda im: im.quantize(256, method=Image.Quantize.MEDIANCUT)   # LiveArea wants 8-bit palette PNGs
q(scene(128, 128, moon=(0.5, 0.36, 0.27), sword=(0.5, 0.7, -9), hill_y=0.84, stars=40)).save(f'{v}/icon0.png')
q(scene(840, 500, moon=(0.76, 0.28, 0.17), sword=(0.2, 0.6), hill_y=0.82, title=(0.62, 0.64, 44, 'a native visual novel engine'))).save(f'{v}/livearea/contents/bg.png')
q(scene(280, 158, moon=(0.82, 0.30, 0.17), sword=(0.13, 0.7), hill_y=0.86, stars=50, title=(0.57, 0.30, 30, None))).save(f'{v}/livearea/contents/startup.png')
