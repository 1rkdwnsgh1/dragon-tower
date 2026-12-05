#!/usr/bin/env python3
"""Check pose dimensions at 100% game size; needs Pillow like check_sheets.py."""
from configparser import ConfigParser
from pathlib import Path
from statistics import median

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
ASSETS = ROOT / "assets" / "dragons"
KEYS = ("shadow", "revenant", "demon", "steel_dragon")
BODY_H = 3 * 34  # cfg::kDragonRadius * 3, unscaled
ALPHA = [int(a >= 64) * 255 for a in range(256)]


def measure(path, w=256, h=256, frames=None):
    with Image.open(path) as image:
        mask = image.convert("RGBA").getchannel("A").point(ALPHA)
    assert mask.width % w == mask.height % h == 0, path
    cols = mask.width // w
    n = frames if frames is not None else cols * (mask.height // h)
    boxes = []
    for i in range(n):
        x, y = (i % cols) * w, (i // cols) * h
        box = mask.crop((x, y, x + w, y + h)).getbbox()
        if box:
            boxes.append((box[2] - box[0], box[3] - box[1]))
    assert boxes, path
    return median(x for x, _ in boxes), median(y for _, y in boxes)


def read(key):
    cfg = ConfigParser(interpolation=None, inline_comment_prefixes=(";",))
    cfg.read(ASSETS / key / "dragon.txt", encoding="utf-8-sig")
    return cfg


def scaled(stats, pixel_scale):
    return tuple(x * pixel_scale for x in stats)


def check_pair(name, value, idle, *, posture=False, width_tolerance=.075):
    x, y = value
    print(f"{name:26s} {x:6.2f} x {y:6.2f}  (idle {idle[0]:.2f} x {idle[1]:.2f})")
    assert abs(x / idle[0] - 1) < width_tolerance, f"{name}: unexpected width jump"
    if not posture:
        assert abs(y - idle[1]) < 4.5, f"{name}: unexpected height jump"


settings = {k: read(k) for k in KEYS}
base = {}
for k, cfg in settings.items():
    anim_scale = cfg.getfloat("anim.idle", "render_scale")
    base[k] = scaled(measure(ASSETS / k / "idle.png"), BODY_H * anim_scale / 256)
    print(f"{k:26s} IDLE {base[k][0]:.2f} x {base[k][1]:.2f}")
assert max(h for _, h in base.values()) - min(h for _, h in base.values()) < 2
for k in KEYS:
    move = settings[k].getfloat("anim.move", "render_scale")
    check_pair(f"{k} WALK", scaled(measure(ASSETS / k / "move.png"), BODY_H*move/256), base[k], width_tolerance=.10)
for pose in ("attack", "hit", "death", "rest"):
    k = "steel_dragon"
    scale = settings[k].getfloat("anim."+pose, "render_scale")
    check_pair("steel "+pose, scaled(measure(ASSETS/k/(pose+".png")), BODY_H*scale/256), base[k])
for k, section, name, prone in (
    ("shadow", "skill.4", "breath", True),
    ("revenant", "skill.8", "procession", True),
):
    scale = settings[k].getfloat(section, "motion_render_scale")
    check_pair(k+" "+name, scaled(measure(ASSETS/k/("skill_"+name+".png")),BODY_H*scale/256),base[k],posture=prone)
check_pair("steel Wing Gust first", scaled(measure(ASSETS/"steel_dragon/wing_gust/wingcast.png",
           288,240,1), BODY_H*settings["steel_dragon"].getfloat("anim.idle","render_scale")/225), base["steel_dragon"])
check_pair("demon Blackwind first", scaled(measure(ASSETS/"demon/blackwind/body.png",400,272,1), .40*.90),
           base["demon"], posture=True)
check_pair("demon Recall first", scaled(measure(ASSETS/"demon/recall_v6/entry.png",424,288,1), .40*1.26),
           base["demon"], posture=True)
print("PASS: idle parity, walk parity, and adjusted standing/cast transitions")
