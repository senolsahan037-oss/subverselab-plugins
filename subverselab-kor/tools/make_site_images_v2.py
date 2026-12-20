#!/usr/bin/env python3
"""ALEV 2.0 site pictures, all from the 2.0 panel's own snapshots (docs/ui/v2/*_2x.png, tests/ui_snapshot.cpp at 2x).
Writes a release set into docs/v2_site/release/alev/ (copy into the site's public/plugins/alev/ with the room update, not before):
  alev_default.jpg alev_hot.jpg alev_bands.jpg alev_classic.jpg   1200x760, the room's panel views
  hero.webp 1400x887, card-bg.webp 800x507, alev_card_4x5.png 1080x1350 (og / social card)
  box.webp box-body.webp box-lid.webp (subverselab-plugin-common/tools/box_renders.py, charcoal carton, no model line)
  tour/strips.webp tour/drive.webp tour/type.webp tour/master.webp   925x805 crops
  python3 tools/make_site_images_v2.py
"""
import os, sys
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE)
UI = os.path.join(ROOT, "docs", "ui", "v2")
OUT = os.path.join(ROOT, "docs", "v2_site", "release", "alev"); os.makedirs(os.path.join(OUT, "tour"), exist_ok=True)
FONTS = os.path.join(ROOT, "Assets", "Fonts")
OSW, CIN = os.path.join(FONTS, "Oswald-Regular.ttf"), os.path.join(FONTS, "Cinzel-Bold.ttf")
BG, INK, GOLD, DIM = (8, 8, 8), (242, 239, 231), (197, 160, 89), (155, 151, 143)
S = 2  # snapshots are at 2x: 2400 x 1520 for the 1200 x 760 panel

def shot(name): return Image.open(os.path.join(UI, f"alev2_{name}_2x.png")).convert("RGB")

# 1. Panel views
for src, dst in (("default", "alev_default"), ("hot", "alev_hot"), ("bands", "alev_bands"), ("legacy", "alev_classic")):
    shot(src).resize((1200, 760), Image.LANCZOS).save(os.path.join(OUT, dst + ".jpg"), quality=90, optimize=True)
default = shot("default")

# 2. Hero and card background
default.resize((1400, 887), Image.LANCZOS).save(os.path.join(OUT, "hero.webp"), "WEBP", quality=88, method=6)
default.resize((800, 507), Image.LANCZOS).save(os.path.join(OUT, "card-bg.webp"), "WEBP", quality=85, method=6)

# 3. Social card 1080 x 1350
def tracked(d, cx, y, text, f, fill, track):
    ws = [d.textlength(c, font=f) for c in text]; x = cx - (sum(ws) + track * (len(text) - 1)) / 2
    for c, w in zip(text, ws): d.text((x, y), c, font=f, fill=fill); x += w + track

card = Image.new("RGB", (1080, 1350), BG); d = ImageDraw.Draw(card)
name = Image.new("RGBA", (900, 300), (0, 0, 0, 0)); ImageDraw.Draw(name).text((450, 150), "ALEV", font=ImageFont.truetype(CIN, 200), fill=INK, anchor="mm")
name = name.crop(name.getbbox()); name = name.resize((int(name.width * 0.78), name.height), Image.LANCZOS)
card.paste(name, ((1080 - name.width) // 2, 92), name)
tracked(d, 540, 92 + name.height + 34, "3-BAND CONSOLE SATURATOR", ImageFont.truetype(OSW, 40), GOLD, 9)
panel = default.resize((1000, 633), Image.LANCZOS)
card.paste(panel, (40, 470))
d.rectangle([40, 470, 1039, 1102], outline=(40, 38, 34), width=2)
tracked(d, 540, 1150, "Console heat, band by band.", ImageFont.truetype(OSW, 40), INK, 1)
tracked(d, 540, 1210, "VST3 · AU · macOS & Windows", ImageFont.truetype(OSW, 28), DIM, 2)
tracked(d, 540, 1262, "FREE", ImageFont.truetype(OSW, 44), GOLD, 12)
mark = Image.open(os.path.join(ROOT, "Assets", "mark_cream.png")).convert("RGBA"); mark.thumbnail((44, 44), Image.LANCZOS)
card.paste(mark, (1080 - 40 - mark.width, 1350 - 40 - mark.height), mark)
card.save(os.path.join(OUT, "alev_card_4x5.png"), optimize=True)

# 4. Tour crops (logical panel px -> 2x), 925 x 805
def crop(cx, cy, w):
    h = w * 805 / 925
    box = [int((cx - w / 2) * S), int((cy - h / 2) * S), int((cx + w / 2) * S), int((cy + h / 2) * S)]
    return default.crop(box).resize((925, 805), Image.LANCZOS)
default.resize((925, 586), Image.LANCZOS)
strips = Image.new("RGB", (925, 805), BG); strips.paste(default.resize((925, 586), Image.LANCZOS), (0, 109))
for img, nm in ((strips, "strips"), (crop(360, 300, 240), "drive"), (crop(360, 190, 220), "type"), (crop(1055, 250, 360), "master")):
    img.save(os.path.join(OUT, "tour", nm + ".webp"), "WEBP", quality=88, method=6)

# 5. Box: the shared renderer with ALEV's 2.0 panel, a charcoal carton, gold type, no model line (models only in manuals)
sys.path.insert(0, os.path.join(ROOT, "..", "subverselab-plugin-common", "tools"))
os.environ["BOX_SITE_DIR"] = os.path.join(ROOT, "docs", "v2_site", "release")
os.environ["BOX_OUT_DIR"] = os.path.join(ROOT, "docs", "v2_site", "box_src")
import box_renders as B
M = B.M
panel_png = os.path.join(ROOT, "docs", "v2_site", "box_src", "panel_2x.png"); os.makedirs(os.path.dirname(panel_png), exist_ok=True)
default.save(panel_png)
B.SITE, B.OUT = os.environ["BOX_SITE_DIR"], os.environ["BOX_OUT_DIR"]
B.PRODUCTS["alev"] = (panel_png, 0.0, "ALEV", "", "3-band console saturator")
B.BARE.discard("alev")
B.PALETTES["alev"] = dict(front=(14, 14, 14), front_hi=(40, 38, 35), front_lo=(4, 4, 4), side=(28, 26, 24), top=(22, 21, 19),
                         ink=M.GOLD, rule=M.GOLD, frame=(70, 58, 34), mark="cream", side_text=M.GOLD, bezel=(4, 4, 4))
sys.argv = [sys.argv[0], "alev"]; B.main()
print("written:", OUT)
