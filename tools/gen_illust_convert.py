#!/usr/bin/env python3
"""把 shots/_gen_illust/*.png 转成 1920x1080 JPG 存进 assets/illust/。
用法: python tools/gen_illust_convert.py [id ...]
"""
import glob
import os
import sys

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, 'shots', '_gen_illust')
DST = os.path.join(ROOT, 'assets', 'illust')


def main() -> None:
    os.makedirs(DST, exist_ok=True)
    ids = sys.argv[1:] or [os.path.splitext(os.path.basename(p))[0] for p in sorted(glob.glob(f'{SRC}/*.png'))]
    for pid in ids:
        src = f'{SRC}/{pid}.png'
        if not os.path.exists(src):
            print(f'{pid}: 没有原图')
            continue
        im = Image.open(src).convert('RGB')
        # 统一裁成 16:9 再缩放（模型给的是 1672x941，略高于 16:9）
        w, h = im.size
        target = 16 / 9
        if w / h > target:
            nw = int(h * target)
            im = im.crop(((w - nw) // 2, 0, (w - nw) // 2 + nw, h))
        else:
            nh = int(w / target)
            im = im.crop((0, (h - nh) // 2, w, (h - nh) // 2 + nh))
        dst = f'{DST}/{pid}.jpg'
        im.resize((1920, 1080), Image.LANCZOS).save(dst, 'JPEG', quality=90, optimize=True)
        print(f'{pid}: {os.path.getsize(dst)//1024} KB')


if __name__ == '__main__':
    main()
