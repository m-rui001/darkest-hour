#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""扫描"AI 腔"句式：不是…而是 / 不是…是 / 最…的一点 等。输出逐条待改清单。"""
import glob, re, os, sys, collections
os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
files = (sorted(glob.glob('content/**/*.scn', recursive=True))
         + sorted(glob.glob('content/data/*.json'))
         + sorted(glob.glob('core/src/*.cpp')) + sorted(glob.glob('core/src/*.hpp'))
         + sorted(glob.glob('frontend/src/**/*.ts', recursive=True)))
pats = [
    ('A 不是…而是', r'不是[^。！？\n]{0,40}而是'),
    ('B 并非/并不是…而是', r'(?:并非|并不是)[^。！？\n"]{0,40}而是'),
    ('C 不是…，是', r'不是[^。！？\n]{0,30}，是[^。！？\n]{0,30}'),
    ('D 与其…不如', r'与其[^。！？\n"]{0,30}不如'),
    ('E 不是…也不是/既不…也不', r'(?:不是[^。！？\n"]{0,24}也不是|既不[^。！？\n"]{0,20}也不)'),
    ('F 不在于…而在于', r'不在于[^。！？\n"]{0,30}而在于'),
    ('G 从来不是', r'从来不是[^，。；！？\n]{0,24}'),
    ('H 不是…，只是/不过', r'不是[^。！？\n]{0,30}，(?:只是|不过)'),
    ('I 是…不是', r'[^，。；！？\n]{0,14}是[^，。；！？\n]{0,14}，不是'),
    ('J 最…的一点', r'最[^，。；！？\n]{0,12}的一点'),
    ('K 最…的是', r'最[^，。；！？\n]{0,10}的是[^，。；！？\n]{0,20}'),
    ('L 的一点', r'[^，。；！？\n"]{0,10}的一点[^，。；！？\n"]{0,12}'),
    ('M 没有…没有…', r'没有[^，。；！？\n]{0,14}，没有[^，。；！？\n"]{0,14}'),
]
out = []
tot = collections.Counter()
for f in files:
    s = open(f, encoding='utf-8').read()
    lines = s.split('\n')
    is_src = f.endswith(('.json', '.ts'))
    for ln, line in enumerate(lines, 1):
        for k, p in pats:
            if is_src and '"' in line:
                p = p.replace('[^。！？\\n]', '[^。！？\\n"]').replace('[^，。；！？\\n]', '[^，。；！？\\n"]')
            for m in re.finditer(p, line):
                tot[k] += 1
                out.append('%s:%d [%s] %s' % (f.replace('\\', '/'), ln, k, line.strip()[:160]))
open('tools/_pattern_hits.txt', 'w', encoding='utf-8').write('\n'.join(out))
print('total', sum(tot.values()))
for k, v in sorted(tot.items()):
    print(' ', k, v)
