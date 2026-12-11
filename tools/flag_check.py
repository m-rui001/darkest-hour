#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""核对剧本 @when 里引用的 flag / flagdays 是否真实存在。

lint 只检查表达式能否求值，不会报拼写错误：一个不存在的 flagdays.<名字> 会得到 -1，
条件可能永远为假（或意外为真）。这个脚本把这类错误抓出来。

用法 : python tools/flag_check.py
"""
from __future__ import annotations

import glob
import io
import re
import sys

known: set[str] = set()
for p in glob.glob("content/**/*.scn", recursive=True):
    s = io.open(p, encoding="utf-8").read()
    for m in re.finditer(r"flag\.([a-z0-9_]+)", s):
        known.add(m.group(1))
    for m in re.finditer(r"\{flag:([a-z0-9_]+)\}", s):
        known.add(m.group(1))
for line in io.open("content/data/engine_flags.txt", encoding="utf-8"):
    line = line.strip()
    if line and not line.startswith("#"):
        known.add(line)

bad: list[tuple[str, str]] = []
for p in sorted(glob.glob("content/**/*.scn", recursive=True)):
    s = io.open(p, encoding="utf-8").read()
    for m in re.finditer(r"@when([^\n]*)", s):
        expr = m.group(1)
        for f in re.findall(r"flag\.([a-z0-9_]+)", expr):
            if f not in known:
                bad.append((p, "flag." + f))
        for f in re.findall(r"flagdays\.([a-z0-9_]+)", expr):
            if f not in known:
                bad.append((p, "flagdays." + f))

if bad:
    print("可疑 flag 引用：")
    for p, f in bad:
        print("  %s  %s" % (p, f))
    sys.exit(1)
print("flag 引用全部存在（%d 个已知 flag）" % len(known))
