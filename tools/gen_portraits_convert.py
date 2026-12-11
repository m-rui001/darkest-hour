#!/usr/bin/env python3
"""把 shots/_gen/*.png（AI 生成的肖像）裁成 5:7 并缩到 600x840 JPG，存进 assets/portraits/。
用法: python tools/gen_portraits_convert.py [id ...]
"""
import glob
import os
import sys

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, 'shots', '_gen')
DST = os.path.join(ROOT, 'assets', 'portraits')


def convert(src: str, dst: str) -> None:
    im = Image.open(src).convert('L')               # 黑白
    w, h = im.size
    target = 5 / 7
    if w / h > target:                              # 太宽：裁两侧
        nw = int(h * target)
        left = (w - nw) // 2
        im = im.crop((left, 0, left + nw, h))
    else:                                           # 太高：偏上裁，保住脸
        nh = int(w / target)
        top = int((h - nh) * 0.18)
        im = im.crop((0, top, w, top + nh))
    im.resize((600, 840), Image.LANCZOS).convert('RGB').save(dst, 'JPEG', quality=88, optimize=True)


def main() -> None:
    os.makedirs(DST, exist_ok=True)
    ids = sys.argv[1:] or [os.path.splitext(os.path.basename(p))[0] for p in sorted(glob.glob(f'{SRC}/*.png'))]
    for pid in ids:
        src = f'{SRC}/{pid}.png'
        if not os.path.exists(src):
            print(f'{pid}: 没有原图')
            continue
        dst = f'{DST}/{pid}.jpg'
        convert(src, dst)
        print(f'{pid}: {os.path.getsize(dst)//1024} KB')


if __name__ == '__main__':
    main()
