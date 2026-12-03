"""Build Demon C03 flight layers from the approved body and C reactive preview ZIPs."""
import argparse
from hashlib import sha256
import io
import json
import math
from pathlib import Path
from statistics import median
from zipfile import ZipFile

from PIL import Image, ImageFilter, ImageOps

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "assets/dragons/demon"
CELL = 256
PHOTO = (608, 410)
FX_CELL = (192, 130)
FPS = 24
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


def strength(im, gain):
    alpha = im.getchannel("A").point([round(255 * (1 - (1 - a / 255)**gain)) for a in range(256)])
    out = im.copy()
    out.putalpha(alpha)
    return out


def envelope(points, time):
    time %= 1600
    for (start, a), (end, b) in zip(points, points[1:]):
        if time < end:
            x = (time - start) / (end - start)
            return a + (b - a) * x*x*(3 - 2*x)
    raise ValueError(time)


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


def transform(im, pos, alpha_gain, xscale, reaction, motion, affinity, pivot, size):
    x, y = pos
    spread = motion["horizontal_stretch"] * reaction * affinity
    dx = motion["x_px"] * reaction * affinity
    dy = motion["y_px"] * reaction * affinity
    im = strength(im, alpha_gain)
    im = im.resize((round(im.width * xscale * (1 + spread)), size[1]), RESAMPLE)
    pt = (round(x + dx - (pivot - x) * spread), round(y + dy))
    return rgba_at_origin(im, PHOTO, pt)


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

        preset_doc = json.loads(read("metadata/fx_presets.json"))
        preset = preset_doc["presets"]["C_reactive_boost"]
        align = json.loads(read("metadata/fx_alignment.json"))
        timing = json.loads(read("metadata/reactive_timing.json"))
        layers = json.loads(read("metadata/layer_order.json"))
        assert timing["common_loop_ms"] == 8000 and (align["fx_period_ms"], align["fx_fps"]) == (2000, 12)
        assert sha256(args.body.read_bytes()).hexdigest() == layers["archive_sha256"]["body"]
        src = {}
        for key in ("wide", "thin", "mid", "lightning"):
            src[key] = []
            names = sorted(layers["fx_source_hashes"][key])
            assert len(names) == 24
            for name in names:
                data = read(name)
                assert sha256(data).hexdigest() == layers["fx_source_hashes"][key][name]
                src[key].append(decode(data, (887, 444)))
        ox, oy = align["fx_absolute_origin"]
        sx, sy = align["fx_scale"]
        size = (round(887 * sx), round(444 * sy))
        points = timing["envelope_points_ms"]
        pivot = layers["pivot_fx_stretch_x"]
        edge_base, edge_reaction = preset_doc["lightning_edge_gains"][2]
        tracks = [[], [], []]
        for tick in range(FPS * 8):
            t = tick * 1000 / FPS
            index = (tick // 2) % 24
            smoke = {}
            for key in ("wide", "thin", "mid"):
                motion = timing["smoke"][key]
                k = envelope(points, t - motion["reaction_delay_ms"])
                base_gain, gain_step = preset[key]
                smoke[key] = transform(src[key][index], (ox, oy), base_gain + gain_step * k, sx,
                                       k, motion, preset["wind"], pivot, size)

            front_k = envelope(points, t - timing["front_smoke_reaction_delay_ms"])
            front_base, front_reaction = preset["front"]
            center_y = oy + size[1] * .5
            mid = smoke["mid"]
            a = mid.getchannel("A")
            front, back = bytearray(), bytearray()
            data = a.tobytes()
            for y in range(PHOTO[1]):
                weight = max(0, min(1, front_base + front_reaction * front_k +
                                    (y - center_y) * layers["mid_vertical_weight_slope_per_pixel"]))
                for total in data[y*PHOTO[0]:(y+1)*PHOTO[0]]:
                    f = round(total * weight)
                    front.append(f)
                    back.append(round((total - f) * 255 / (255 - f)) if f < 255 else 0)
            front_im, back_im = mid.copy(), mid.copy()
            front_im.putalpha(Image.frombytes("L", PHOTO, bytes(front)))
            back_im.putalpha(Image.frombytes("L", PHOTO, bytes(back)))
            rear = smoke["wide"]
            rear.alpha_composite(back_im)
            rear.alpha_composite(smoke["thin"])

            k = envelope(points, t - timing["lightning_delay_ms"])
            gain, peak = preset["bolt"]
            bolt = strength(src["lightning"][index].resize(size, RESAMPLE), gain + peak * k)
            edge = Image.new("RGBA", size, (121, 12, 34, 0))
            # Preserve the original black centers and enhance only the two-pixel rim.
            kernel = 2 * preset_doc["lightning_rim_radius_px"] + 1
            edge.putalpha(bolt.getchannel("A").filter(ImageFilter.MaxFilter(kernel)).point(
                lambda a: round(a * (edge_base + edge_reaction * k))))
            edge.alpha_composite(bolt)
            bolt = rgba_at_origin(edge, PHOTO, (ox, oy))
            for dst, im in zip(tracks, (rear, front_im, bolt)):
                dst.append(ImageOps.mirror(im).resize(FX_CELL, RESAMPLE))

        folder = OUT / "flight/c03"
        folder.mkdir(exist_ok=True)
        for name, frames in zip(("rear", "front", "lightning"), tracks):
            atlas(frames, FX_CELL, 8, folder / f"{name}.png")
        for name in ("body_animation", "fx_alignment", "fx_presets", "layer_order", "reactive_timing"):
            (folder / f"{name}.json").write_bytes(read(f"metadata/{name}.json"))
        record = {"body_archive_sha256": sha256(args.body.read_bytes()).hexdigest(),
                  "preview_archive_sha256": sha256(args.integration.read_bytes()).hexdigest(),
                  "body_cell": [256, 256], "body_preview_base_y": top, "render_scale": scale,
                  "fx_cell": list(FX_CELL), "fx_frames": FPS * 8, "fx_fps": FPS,
                  "fx_center_y_from_body_center_px": top + 173/2 - 128,
                  "note": "FX layers reconstruct preset C at 24 Hz; original APNG event timing is not baked into the body."}
        (folder / "runtime.json").write_text(json.dumps(record, indent=2) + "\n", encoding="utf-8")
        print(json.dumps(record))


if __name__ == "__main__":
    main()
