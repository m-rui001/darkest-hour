#!/usr/bin/env python3
"""对已有肖像做人脸检测裁切（5:7 半身像，600x840），并生成联系表。

原图先备份到 assets/_backup/portraits_uncropped/，裁切结果写回 assets/portraits/。
检测不到人脸的保持原样并在报告里列出（这些多半是雕像、风景、文件之类的误匹配，需要重抓）。

用法：
  python tools/assets/crop_portraits.py            # 裁切 + 联系表
  python tools/assets/crop_portraits.py --sheet    # 只生成联系表
"""
import os, shutil, sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.path.join(ROOT, 'assets', 'portraits')
BACKUP = os.path.join(ROOT, 'assets', '_backup', 'portraits_uncropped')
sys.path.insert(0, os.path.join(ROOT, 'tools', 'assets'))
from fetch_wikidata import crop_face, make_sheet  # noqa: E402


def main():
    os.makedirs(BACKUP, exist_ok=True)
    noface, done, kept = [], 0, 0
    for f in sorted(os.listdir(OUT)):
        if not f.endswith('.jpg'):
            continue
        p = os.path.join(OUT, f)
        bak = os.path.join(BACKUP, f)
        # 优先用抓取脚本存下的最新原图（assets/raw/portraits），其次是旧备份
        raw = os.path.join(ROOT, 'assets', 'raw', 'portraits', f)
        src = raw if os.path.exists(raw) else (bak if os.path.exists(bak) else p)
        data = open(src, 'rb').read()
        crop, n = crop_face(data)
        if not crop:
            noface.append(f[:-4])
            if src != p:
                shutil.copyfile(src, p)
            kept += 1
            continue
        if not os.path.exists(bak):
            shutil.copyfile(p, bak)
        open(p, 'wb').write(crop)
        done += 1
    print('cropped', done, 'kept', kept)
    print('no-face:', ' '.join(noface))
    make_sheet()


if __name__ == '__main__':
    main()
