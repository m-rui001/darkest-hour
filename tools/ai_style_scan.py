import glob, re, collections, os
os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
files = sorted(glob.glob('content/**/*.scn', recursive=True)) + sorted(glob.glob('content/data/*.json')) + sorted(glob.glob('frontend/src/**/*.ts', recursive=True))
pats = [
    ('A 不是…而是', r'不是[^。！？\n]{0,40}而是'),
    ('B 并非/并不是…而是', r'(?:并非|并不是)[^。！？\n]{0,40}而是'),
    ('C 不是…，是', r'不是[^。！？\n]{0,30}，是[^。！？\n]{0,30}。'),
    ('D 与其…不如', r'与其[^。！？\n]{0,30}不如'),
    ('E 不是…也不是/既不…也不', r'(?:不是[^。！？\n]{0,24}也不是|既不[^。！？\n]{0,20}也不)'),
    ('F 不在于…而在于', r'不在于[^。！？\n]{0,30}而在于'),
    ('G 没有…没有…', r'没有[^，。；！？\n]{0,14}，没有[^，。；！？\n]{0,14}，'),
    ('H 仿佛', r'[^，。；！？\n]{0,16}仿佛[^，。；！？\n]{0,20}'),
    ('I 像是', r'[^，。；！？\n]{0,16}像是[^，。；！？\n]{0,20}'),
    ('J 似乎', r'[^，。；！？\n]{0,16}似乎[^，。；！？\n]{0,20}'),
    ('K 某种', r'[^，。；！？\n]{0,12}某种[^，。；！？\n]{0,16}'),
    ('L 那一刻', r'[^，。；！？\n]{0,16}那一刻[^，。；！？\n]{0,16}'),
    ('M 忽然明白', r'[^，。；！？\n]{0,16}(?:忽然明白|突然明白|忽然懂了)[^，。；！？\n]{0,16}'),
    ('N 空气', r'[^，。；！？\n]{0,16}空气[^，。；！？\n]{0,16}'),
    ('P 从来不是', r'从来不是[^，。；！？\n]{0,20}'),
    ('Q 既…又…', r'既[^，。；！？\n]{0,14}又[^，。；！？\n]{0,14}'),
    ('R 那种', r'[^，。；！？\n]{0,10}那种[^，。；！？\n]{0,16}'),
    ('T 说不清/难以言喻/莫名', r'[^，。；！？\n]{0,12}(?:说不清|难以言喻|莫名|不由自主|情不自禁|涌上心头|油然而生)[^，。；！？\n]{0,16}'),
    ('U 顿了顿/沉吟', r'顿了顿|沉吟'),
    ('V 目光/眼神/凝视', r'[^，。；！？\n]{0,10}(?:目光|眼神|凝视)[^，。；！？\n]{0,14}'),
    ('W 静静地/默默地/缓缓地/轻轻地/悄悄地', r'[^，。；！？\n]{0,8}(?:静静地|默默地|缓缓地|轻轻地|悄悄地)[^，。；！？\n]{0,14}'),
    ('X 不是…，只是/不过', r'不是[^。！？\n]{0,30}，(?:只是|不过)'),
]
out = []
tot = collections.Counter()
seen = set()
for f in files:
    s = open(f, encoding='utf-8').read()
    hits = []
    for k, p in pats:
        for m in re.finditer(p, s):
            key = (f, m.start())
            if key in seen:
                continue
            seen.add(key)
            tot[k] += 1
            a = max(0, m.start() - 4)
            hits.append((m.start(), k, s[a:m.end()].replace('\n', '⏎')))
    if hits:
        out.append('### ' + f.replace('\\', '/'))
        for _, k, t in sorted(hits):
            out.append('  [%s] %s' % (k, t))
with open('tools/_ai_style_report.txt', 'w', encoding='utf-8') as fp:
    fp.write('\n'.join(out))
print('total hits', sum(tot.values()))
for k, v in sorted(tot.items()):
    print(k[0], v)
