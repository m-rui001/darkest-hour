#!/usr/bin/env python3
"""扫描 C++ 源码里 set_flag("...") / flag("...") 用到的 flag，写到 content/data/engine_flags.txt。

剧本的 {flag:x} 文本块引用的 flag 必须"在某处被设置"（lint 规则）。战役脚本在 C++ 里设置的 flag
不算在剧本里，所以用这份清单告诉 lint。改过 war_*.cpp 后重新跑一遍。
"""
import glob, os, re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
flags = set()
for f in glob.glob(os.path.join(ROOT, 'core', 'src', '*.cpp')):
    s = open(f, encoding='utf-8').read()
    flags |= set(re.findall(r'set_flag\("([a-zA-Z0-9_]+)"', s))
    flags |= set(re.findall(r'w\.flag\("([a-zA-Z0-9_]+)"\)', s))
# 国策（focuses.json）完成时写入的 flag：剧本里也可以用 {flag:branch_*} 做分支文本
import json
fp = os.path.join(ROOT, 'content', 'data', 'focuses.json')
if os.path.exists(fp):
    for f in json.load(open(fp, encoding='utf-8')).get('focuses', []):
        for e in f.get('effects', []):
            m = re.match(r'\s*flag\.([a-zA-Z0-9_]+)\s*=', e)
            if m:
                flags.add(m.group(1))

out = os.path.join(ROOT, 'content', 'data', 'engine_flags.txt')
with open(out, 'w', encoding='utf-8') as fp:
    fp.write('# 由 tools/gen_engine_flags.py 生成：战役脚本在 C++ 里设置的 flag\n')
    for x in sorted(flags):
        fp.write(x + '\n')
print(len(flags), 'flags ->', out)
