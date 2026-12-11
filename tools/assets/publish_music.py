#!/usr/bin/env python3
"""把 assets/raw/music/ 里选定的配乐发布到 assets/music/，并按 LICENSES.tsv 生成署名文件。

用法：
  python tools/assets/publish_music.py            # 发布全部
  python tools/assets/publish_music.py --list     # 只列出
"""
import os, shutil, sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
RAW = os.path.join(ROOT, 'assets', 'raw', 'music')
OUT = os.path.join(ROOT, 'assets', 'music')
IDS = ['darkest_hour', 'black_dog', 'room_map', 'room_study', 'room_chartwell', 'room_cabinet', 'ending']


def main():
    os.makedirs(OUT, exist_ok=True)
    rows = []
    lic = os.path.join(RAW, 'LICENSES.tsv')
    if os.path.exists(lic):
        lines = [l for l in open(lic, encoding='utf-8').read().split('\n') if l.strip()]
        head = lines[0].split('\t')
        for l in lines[1:]:
            rows.append(dict(zip(head, l.split('\t'))))
    got = []
    for i in IDS:
        src = None
        for ext in ('.mp3', '.ogg', '.wav', '.m4a'):
            p = os.path.join(RAW, i + ext)
            if os.path.exists(p):
                src = p
                break
        if not src:
            continue
        dst = os.path.join(OUT, os.path.basename(src))
        if '--list' not in sys.argv:
            shutil.copyfile(src, dst)
        got.append((i, os.path.basename(src), os.path.getsize(src)))
    md = ['# 配乐署名', '', '由 `tools/assets/publish_music.py` 生成。授权原文见 `assets/raw/music/LICENSES.tsv`。', '',
          '| 曲目 id | 文件 | 曲名 | 作曲 | 演奏 | 授权 | 署名 |', '|---|---|---|---|---|---|---|']
    by_file = {r.get('file', ''): r for r in rows}
    for i, f, _ in got:
        r = by_file.get(f) or by_file.get(i + os.path.splitext(f)[1]) or {}
        md.append('| %s | %s | %s | %s | %s | %s | %s |' % (i, f, r.get('title', ''), r.get('composer', ''), r.get('performer', ''), r.get('license', ''), r.get('attribution', '')))
    if '--list' not in sys.argv:
        open(os.path.join(OUT, 'CREDITS.md'), 'w', encoding='utf-8').write('\n'.join(md) + '\n')
    for i, f, n in got:
        print('%-16s %-22s %8.1f MB' % (i, f, n / 1e6))
    print('missing:', [i for i in IDS if i not in [g[0] for g in got]])


if __name__ == '__main__':
    main()
