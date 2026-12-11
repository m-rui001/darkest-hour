#!/usr/bin/env python3
"""Batch-compress live game JPEG images in assets/{illust,backgrounds,portraits}.

Keeps filenames/extensions untouched, converts via Lanczos resize when exceeding
the target width, writes progressive optimized JPEG (4:2:0), and only replaces
a file when the compressed output is strictly smaller.
"""
import io
import os
import sys
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

TARGETS = [
    ("assets/illust", 1440, 76),
    ("assets/backgrounds", 1280, 72),
    ("assets/portraits", 360, 74),
]


def compress_dir(rel_dir: str, max_w: int, quality: int) -> tuple[int, int, int]:
    folder = os.path.join(ROOT, rel_dir)
    if not os.path.isdir(folder):
        return (0, 0, 0)
    before_total = 0
    after_total = 0
    changed = 0
    for name in sorted(os.listdir(folder)):
        fp = os.path.join(folder, name)
        if not os.path.isfile(fp):
            continue
        ext = os.path.splitext(name)[1].lower()
        if ext not in (".jpg", ".jpeg"):
            continue
        orig_sz = os.path.getsize(fp)
        before_total += orig_sz
        with Image.open(fp) as im:
            im = im.convert("RGB")
            w, h = im.size
            if w > max_w:
                nh = max(1, round(h * max_w / w))
                im = im.resize((max_w, nh), Image.Resampling.LANCZOS)
            buf = io.BytesIO()
            im.save(
                buf,
                format="JPEG",
                quality=quality,
                optimize=True,
                progressive=True,
                subsampling="4:2:0",
            )
            data = buf.getvalue()
        if len(data) < orig_sz:
            tmp = fp + ".tmp"
            with open(tmp, "wb") as f:
                f.write(data)
            os.replace(tmp, fp)
            after_total += len(data)
            changed += 1
        else:
            after_total += orig_sz
    print(
        f"{rel_dir:22s} changed={changed:3d}  "
        f"{before_total / 1048576:6.2f} MB -> {after_total / 1048576:6.2f} MB "
        f"({(1 - after_total / max(1, before_total)) * 100:4.1f}% saved)"
    )
    return (before_total, after_total, changed)


def main() -> None:
    tb = ta = tc = 0
    for rel_dir, max_w, q in TARGETS:
        b, a, c = compress_dir(rel_dir, max_w, q)
        tb += b
        ta += a
        tc += c
    print(
        f"TOTAL                  changed={tc:3d}  "
        f"{tb / 1048576:6.2f} MB -> {ta / 1048576:6.2f} MB "
        f"({(1 - ta / max(1, tb)) * 100:4.1f}% saved)"
    )


if __name__ == "__main__":
    main()
