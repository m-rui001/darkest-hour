#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""rawsheet.py — 只读核验工具：把候选原图（未经处理）拼成联系表，供人工确认身份/裁切。

用法:
  python tools/assets/rawsheet.py --out assets/_contact/raw1.jpg --q "Winston Churchill 1941" --n 8
  python tools/assets/rawsheet.py --out assets/_contact/raw2.jpg --t "File:A.jpg,File:B.jpg"
  python tools/assets/rawsheet.py --out assets/_contact/raw3.jpg --ids churchill,sarah   # 用清单里的 queries/file
"""
import argparse, io, json, os, sys, time
from PIL import Image, ImageDraw
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fetch_treat import search_commons, rank, fetch_titles, download, ROOT


def sheet(items, out, cols=6, tw=300, th=300):
    rows = (len(items) + cols - 1) // cols
    im = Image.new("RGB", (cols * tw, rows * (th + 16)), (24, 24, 24))
    d = ImageDraw.Draw(im)
    for i, (label, pil) in enumerate(items):
        x, y = (i % cols) * tw, (i // cols) * (th + 16)
        p = pil.copy()
        p.thumbnail((tw, th), Image.LANCZOS)
        im.paste(p, (x + (tw - p.width) // 2, y + (th - p.height) // 2))
        d.text((x + 3, y + th + 2), label[:48], fill=(235, 225, 200))
    im.save(out, quality=85)
    print("saved", out, len(items))


ap = argparse.ArgumentParser()
ap.add_argument("--out", required=True)
ap.add_argument("--q", action="append")
ap.add_argument("--t")
ap.add_argument("--ids")
ap.add_argument("--manifest", default=os.path.join(ROOT, "tools", "assets", "manifest_people.json"))
ap.add_argument("--n", type=int, default=8)
args = ap.parse_args()

cands = []
if args.t:
    for t in args.t.split(","):
        cands += fetch_titles([t.strip()])
elif args.q:
    for q in args.q:
        cands += search_commons(q, limit=args.n + 4)
        time.sleep(0.4)
elif args.ids:
    man = {it["id"]: it for it in json.load(open(args.manifest, encoding="utf-8"))["items"]}
    for iid in args.ids.split(","):
        it = man[iid]
        if it.get("file"):
            c = fetch_titles([it["file"]])
        else:
            cc = []
            for q in it["queries"]:
                cc += search_commons(q)
                time.sleep(0.4)
                if len(cc) >= 8:
                    break
            seen, u = set(), []
            for x in cc:
                if x["title"] not in seen:
                    seen.add(x["title"]); u.append(x)
            c = rank(u, it.get("require"))[:args.n]
        for x in c[:args.n]:
            cands.append((iid, x))

seen, items = set(), []
if args.t:
    uniq = [("", c) for c in cands]
else:
    uniq = []
    for lab, c in cands:
        if c["title"] in seen:
            continue
        seen.add(c["title"]); uniq.append((lab, c))
for i, (lab, c) in enumerate(uniq[:24]):
    try:
        pil = download(c["url"])
    except Exception as e:
        print("dl-fail", c["title"], e); continue
    tag = f"{lab}:{i}" if lab else str(i)
    print(tag, "|", c["title"], "|", c["license"], "|", c["w"], "x", c["h"])
    items.append((f"{tag} {c['title'][5:40]}", pil))
    time.sleep(1.2)
sheet(items, args.out)
