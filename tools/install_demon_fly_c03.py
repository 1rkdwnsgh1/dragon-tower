"""Build only the Demon C03 flight body from the approved body and integrated preview ZIPs."""
import argparse
from hashlib import sha256
import io
import json
import math
from pathlib import Path
from statistics import median
from zipfile import ZipFile

from PIL import Image, ImageOps

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "assets/dragons/demon"
PHOTO = (608, 410)
DURATIONS = [100, 60, 60, 70, 60, 70, 70, 70, 150, 170, 100, 120, 130, 120, 130, 120]
RESAMPLE = Image.Resampling.LANCZOS


def reader(archive):
    prefix = archive.namelist()[0].split("/")[0] + "/"
    return lambda name: archive.read(prefix + name)


def decode(data, size):
    im = Image.open(io.BytesIO(data))
    assert im.mode == "RGBA" and im.size == size
    im.load()
    return im


def atlas(frames, cell, columns, path):
    w, h = cell
    out = Image.new("RGBA", (w * columns, h * math.ceil(len(frames) / columns)))
    for i, frame in enumerate(frames):
        assert frame.size == cell
        out.paste(frame, (w * (i % columns), h * (i // columns)))
    out.save(path)


def rgba_at_origin(im, size, point):
    canvas = Image.new("RGBA", size)
    canvas.alpha_composite(im, point)
    return canvas


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("body", type=Path)
    parser.add_argument("integration", type=Path)
    args = parser.parse_args()
    with ZipFile(args.body) as bz, ZipFile(args.integration) as iz:
        assert bz.testzip() is None and iz.testzip() is None
        base, read = reader(bz), reader(iz)
        body = json.loads(read("metadata/body_animation.json"))
        assert body["frame_duration_ms"] == DURATIONS and sum(DURATIONS) == 1600
        assert json.loads(base("metadata/animation.json"))["frame_duration_ms"] == DURATIONS
        assert body["direction"] == "left" and body["preview_canvas"] == list(PHOTO)
        original_atlas = decode(base("spritesheet/demon_dragon_fly_v4_3_16f_c03.png"), (536*4, 370*4))
        track = []
        for i, name in enumerate(body["frame_order"]):
            path = f"source/body/{name}.png"
            data = read(path)
            assert sha256(data).hexdigest() == body["source_frame_hashes"][path]
            im = decode(data, (536, 370))
            x, y = (i % 4) * 536, (i // 4) * 370
            assert original_atlas.crop((x, y, x+536, y+370)).tobytes() == im.tobytes()
            # Original art is not retouched. Only fit the shared preview canvas into a game cell.
            view = rgba_at_origin(im, PHOTO, tuple(body["preview_origin"]))
            fitted = ImageOps.mirror(view).resize((256, 173), RESAMPLE)
            track.append(fitted)
        boxes = [im.getchannel("A").point(lambda a: 255 if a >= 64 else 0).getbbox() for im in track]
        top = 228 - round(median(box[3] for box in boxes))
        atlas([rgba_at_origin(im, (256, 256), (0, top)) for im in track], (256, 256), 16, OUT / "fly.png")
        idle = Image.open(OUT / "idle.png").getchannel("A").point(lambda a: 255 if a >= 64 else 0).getbbox()
        scale = (idle[3] - idle[1]) * 1.308 / median(box[3] - box[1] for box in boxes)
        config = OUT / "dragon.txt"
        text = config.read_text(encoding="utf-8")
        start, end = text.index("[anim.fly]"), text.index("[anim.attack]")
        text = text[:start] + f"[anim.fly]\nfile=fly.png\nrender_scale={scale:.6f}\nfps=10\nloop=yes\nframe_w=256\n\n" + text[end:]
        config.write_text(text, encoding="utf-8")

        folder = OUT / "flight/c03"
        folder.mkdir(exist_ok=True)
        manifest = json.loads(read("metadata/layer_order.json"))
        body_hash = sha256(args.body.read_bytes()).hexdigest()
        assert body_hash == manifest["archive_sha256"]["body"]
        (folder / "body_animation.json").write_bytes(read("metadata/body_animation.json"))
        record = {"body_archive_sha256": body_hash,
                  "preview_archive_sha256": sha256(args.integration.read_bytes()).hexdigest(),
                  "body_cell": [256, 256], "body_preview_base_y": top, "render_scale": scale,
                  "fx": "Legacy flight/smoke.png and flight/lightning.png are retained unchanged."}
        (folder / "runtime.json").write_text(json.dumps(record, indent=2) + "\n", encoding="utf-8")
        print(json.dumps(record))


if __name__ == "__main__":
    main()
