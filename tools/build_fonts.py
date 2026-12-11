#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""把字体子集化后放进 assets/fonts/。

游戏只用到几千个汉字，没必要带 20MB 的全量字库：
  1. 扫一遍 content/、frontend/src/、core/src/ 里出现过的所有字符；
  2. 再加上 GB2312 全部 6763 个汉字与常用标点，保证以后写新剧本也不缺字；
  3. 用 fonttools 子集化并压成 woff2。
拉丁字体（Playfair / Special Elite）只保留 ASCII + Latin-1 + 常用标点。

用法：python tools/build_fonts.py [--src shots/_fontsrc]
"""
import io
import os
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
SRC = os.path.join(ROOT, 'shots', '_fontsrc')
OUT = os.path.join(ROOT, 'assets', 'fonts')
CORPUS_DIRS = ['content', os.path.join('frontend', 'src'), os.path.join('core', 'src')]
TEXT_EXT = {'.scn', '.md', '.txt', '.json', '.ts', '.css', '.hpp', '.cpp', '.yaml', '.yml'}


def corpus_chars() -> set:
    chars = set()
    for d in CORPUS_DIRS:
        base = os.path.join(ROOT, d)
        if not os.path.isdir(base):
            continue
        for dirpath, _dirs, files in os.walk(base):
            for fn in files:
                if os.path.splitext(fn)[1].lower() not in TEXT_EXT:
                    continue
                try:
                    with io.open(os.path.join(dirpath, fn), encoding='utf-8', errors='ignore') as f:
                        chars.update(f.read())
                except OSError:
                    pass
    return chars


def gb2312_chars() -> set:
    chars = set()
    for hi in range(0xB0, 0xF8):
        for lo in range(0xA1, 0xFF):
            try:
                chars.add(bytes([hi, lo]).decode('gb2312'))
            except UnicodeDecodeError:
                pass
    return chars


def cjk_charset() -> str:
    chars = corpus_chars() | gb2312_chars()
    # ASCII + Latin-1 + 常用符号 + CJK 标点 + 全角
    for cp in range(0x20, 0x7F):
        chars.add(chr(cp))
    for cp in range(0xA0, 0x100):
        chars.add(chr(cp))
    for cp in list(range(0x2010, 0x2028)) + list(range(0x2030, 0x203C)) + [0x20AC, 0x2122, 0x2190, 0x2192, 0x2191, 0x2193, 0x25B2, 0x25BC, 0x25C6, 0x2605, 0x2606]:
        chars.add(chr(cp))
    for cp in list(range(0x3000, 0x3040)) + list(range(0xFF00, 0xFFF0)):
        chars.add(chr(cp))
    chars.discard('\n')
    chars.discard('\r')
    chars.discard('\t')
    return ''.join(sorted(chars))


def latin_charset() -> str:
    chars = {chr(cp) for cp in range(0x20, 0x7F)}
    chars |= {chr(cp) for cp in range(0xA0, 0x100)}
    chars |= set('–—‘’“”•…·×÷°±§¶†‡№™€£¥')
    return ''.join(sorted(chars))


JOBS = [
    # (源文件, 输出文件, 字符集, 额外参数)
    ('NotoSerifSC-Regular.otf', 'SourceHanSerifSC-Regular.woff2', 'cjk', []),
    ('NotoSerifSC-Bold.otf', 'SourceHanSerifSC-Bold.woff2', 'cjk', []),
    ('NotoSansSC-VF.ttf', 'SourceHanSansSC-VF.woff2', 'cjk', []),
    ('LXGWWenKai-Regular.ttf', 'LXGWWenKai-Regular.woff2', 'cjk', []),
    ('PlayfairDisplay-VF.ttf', 'PlayfairDisplay-VF.woff2', 'latin', []),
    ('SpecialElite-Regular.ttf', 'SpecialElite-Regular.woff2', 'latin', []),
]


def main() -> int:
    src = SRC
    if '--src' in sys.argv:
        src = os.path.abspath(sys.argv[sys.argv.index('--src') + 1])
    os.makedirs(OUT, exist_ok=True)
    sets = {'cjk': cjk_charset(), 'latin': latin_charset()}
    print(f'字符集：CJK {len(sets["cjk"])} 字，拉丁 {len(sets["latin"])} 字')
    total = 0
    for src_name, out_name, which, extra in JOBS:
        src_path = os.path.join(src, src_name)
        if not os.path.isfile(src_path):
            print(f'  跳过（缺源文件）：{src_name}')
            continue
        out_path = os.path.join(OUT, out_name)
        text_file = os.path.join(src, f'.charset_{which}.txt')
        with io.open(text_file, 'w', encoding='utf-8') as f:
            f.write(sets[which])
        cmd = [sys.executable, '-m', 'fontTools.subset', src_path,
               f'--text-file={text_file}', f'--output-file={out_path}', '--flavor=woff2',
               '--layout-features=*', '--no-hinting', '--desubroutinize',
               '--notdef-outline', '--name-IDs=*', '--drop-tables+=DSIG'] + extra
        r = subprocess.run(cmd, capture_output=True, text=True)
        if r.returncode != 0:
            print(f'  失败：{src_name}\n{r.stderr[-600:]}')
            continue
        size = os.path.getsize(out_path)
        total += size
        print(f'  {out_name}  {size / 1024:.0f} KB')
    print(f'合计 {total / 1024 / 1024:.2f} MB → {OUT}')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
