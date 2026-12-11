#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""probe.py — 列出某个 id 在清单里的搜索词所返回的 PD/CC0 候选（只读，不写资产）。

用法: python tools/assets/probe.py --manifest tools/assets/manifest_people.json --only churchill,sarah
      python tools/assets/probe.py --q "Winston Churchill 1941"
"""
import argparse, json, sys, time
sys.path.insert(0, __file__.rsplit("\\", 1)[0].rsplit("/", 1)[0])
from fetch_treat import search_commons, rank, fetch_titles


def show(iid, cands):
    print("=" * 100)
    print(iid, len(cands))
    for i, c in enumerate(cands[:12]):
        print(f"  [{i}] {c['title'][:110]} | {c['license'][:18]} | {c['w']}x{c['h']}")


ap = argparse.ArgumentParser()
ap.add_argument("--manifest")
ap.add_argument("--only")
ap.add_argument("--q", action="append")
args = ap.parse_args()

if args.q:
    cands = []
    for q in args.q:
        cands += search_commons(q)
        time.sleep(0.4)
    seen, uniq = set(), []
    for c in cands:
        if c["title"] not in seen:
            seen.add(c["title"]); uniq.append(c)
    show(args.only or args.q[0], rank(uniq))
    sys.exit(0)

man = json.load(open(args.manifest, encoding="utf-8"))["items"]
only = set(args.only.split(",")) if args.only else None
for it in man:
    if only and it["id"] not in only:
        continue
    if it.get("file"):
        show(it["id"], fetch_titles([it["file"]]))
        continue
    cands = []
    for q in it["queries"]:
        try:
            cands += search_commons(q)
        except Exception as e:
            print(it["id"], "search-fail", q, e)
        time.sleep(0.4)
        if len(cands) >= 8:
            break
    seen, uniq = set(), []
    for c in cands:
        if c["title"] not in seen:
            seen.add(c["title"]); uniq.append(c)
    show(it["id"], rank(uniq, it.get("require")))
