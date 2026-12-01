"""Verify and convert the three approved Demon FLY tracks."""
import argparse
import hashlib
import io
import json
from pathlib import Path
from statistics import median
from zipfile import ZipFile

from PIL import Image, ImageChops, ImageFilter, ImageOps

OUT = Path(__file__).resolve().parents[1] / "assets/dragons/demon"


def read(archive, suffix):
    return archive.read(next(n for n in archive.namelist() if n.endswith("/" + suffix)))


def frames(archive, folder, name, count, size, columns):
    sheet = Image.open(io.BytesIO(read(archive, name)))
    w, h = size
    assert sheet.mode == "RGBA" and sheet.size == (columns * w, count // columns * h)
    result = []
    for i in range(count):
        image = Image.open(io.BytesIO(read(archive, f"{folder}/frame_{i + 1:02d}.png")))
        x, y = (i % columns) * w, (i // columns) * h
        assert image.size == size and image.mode == "RGBA"
        assert image.tobytes() == sheet.crop((x, y, x + w, y + h)).tobytes()
        result.append(image)
    return result


def atlas(track, name, columns, body=False):
    height = 256 if body else 128
    sheet = Image.new("RGBA", (columns * 256, len(track) // columns * height))
    for i, original in enumerate(track):
        reference = original
        if original.size != (887, 444):
            reference = original.resize((887, 444), Image.Resampling.LANCZOS)
        sprite = ImageOps.mirror(reference).resize((256, 128), Image.Resampling.LANCZOS)
        if name == "flight/smoke.png":
            sprite.putalpha(sprite.getchannel("A").point(lambda a: min(255, a * 3)))
        elif name == "flight/lightning.png":
            # One pixel of dark red expanded alpha per cell. Keep the original core above it.
            rim = Image.new("RGBA", sprite.size, (121, 12, 34, 0))
            rim.putalpha(sprite.getchannel("A").filter(ImageFilter.MaxFilter(3)).point(lambda a: min(230, a)))
            rim.alpha_composite(sprite)
            sprite = rim
        sheet.paste(sprite, (i % columns * 256, i // columns * height + (112 if body else 0)))
    sheet.save(OUT / name)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    args = parser.parse_args()
    paths = [next(args.directory.glob(f"*{key}*.zip"))
             for key in ("KEYFRAMES_C", "CRIMSON_SMOKE", "LIGHTNING_OVERLAY", "INTEGRATED_PREVIEW")]
    hashes = [hashlib.sha256(path.read_bytes()).hexdigest() for path in paths]
    (OUT / "flight").mkdir(exist_ok=True)
    with ZipFile(paths[0]) as body, ZipFile(paths[1]) as smoke, ZipFile(paths[2]) as bolt, ZipFile(paths[3]) as preview:
        body_frames = frames(body, "assets/frames", "assets/fly_keyframes_8f.png", 8, (1774, 887), 4)
        smoke_data = read(smoke, "metadata/crimson_smoke.json")
        bolt_data = read(bolt, "metadata/lightning_overlay.json")
        preview_data = read(preview, "metadata/integration.json")
        for raw in [smoke_data, bolt_data]:
            data = json.loads(raw)
            assert (data["canvas"], data["fps"], data["frame_count"], data["sheet_grid"]) == ([887, 444], 12, 24, [6, 4])
        approval = json.loads(preview_data)
        assert approval["body_original_fps"] == 8
        assert [source["sha256"] for source in approval["sources"]] == hashes[:3]
        smoke_frames = frames(smoke, "assets/combined_smoke_layer/frames", "assets/combined_smoke_layer/combined_smoke_layer_24f.png", 24, (887, 444), 6)
        bolt_frames = frames(bolt, "assets/frames", "assets/fly_black_crimson_lightning_overlay_24f.png", 24, (887, 444), 6)
        preview_differences = 0
        for i, frame in enumerate(approval["frames"]):
            assert frame["body_source_frame"] == (i * 8 // 12) % 8 + 1
            image = body_frames[frame["body_source_frame"] - 1].resize((887, 444), Image.Resampling.LANCZOS)
            image.alpha_composite(smoke_frames[i])
            image.alpha_composite(bolt_frames[i])
            approved = Image.open(io.BytesIO(read(preview, f"frames/frame_{i + 1:02d}.png")))
            assert approved.mode == "RGBA" and approved.size == image.size
            preview_differences += any(channel.getbbox() for channel in ImageChops.difference(image, approved).split())
        print(f"Preview composite differences: {preview_differences}/24 frames")
        atlas(body_frames, "fly.png", 8, body=True)
        atlas(smoke_frames, "flight/smoke.png", 4)
        atlas(bolt_frames, "flight/lightning.png", 4)
        for name, content in [("crimson_smoke", smoke_data), ("lightning_overlay", bolt_data), ("integration", preview_data)]:
            (OUT / f"flight/{name}.json").write_bytes(content)
    image = Image.open(OUT / "fly.png")
    boxes = [image.crop((i*256, 0, (i+1)*256, 256)).getchannel("A").point(lambda a: 255 if a >= 64 else 0).getbbox() for i in range(8)]
    print("Flight silhouette scale:", 137 * 1.308 / median(b[3] - b[1] for b in boxes))
    for path, digest in zip(paths, hashes):
        print(path.name, digest)


if __name__ == "__main__":
    main()
