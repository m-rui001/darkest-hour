#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""背景图按"人工指定的 Commons 文件标题"安装（外加沿用自动挑选的结果）。

用法:
  python tools/assets/bg_install.py --spec tools/assets/bg_install.json --preview
  python tools/assets/bg_install.py --spec tools/assets/bg_install.json --apply

spec 格式:
  {"items": {
     "map_room":   {"titles": ["File:Map Room, Churchill War Rooms.jpg"]},
     "no10_study": {"from_pick": true}                      # 沿用 shots/_bg_pick 里自动挑的那张
  }}

每张图：取 1280px 缩略图 → fetch_treat.treat(kind="background") → assets/backgrounds/<id>.jpg
授权登记写进 assets/ASSETS_LICENSES.md（替换同一 id 的旧行）。
"""
from __future__ import annotations

import argparse
import html
import io
import json
import os
import re
import sys
import time
from urllib.parse import quote

import requests
from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fetch_treat as ft  # noqa: E402

API = "https://commons.wikimedia.org/w/api.php"
UA = "DarkestHourGameAssetFetcher/0.3 (educational game project; local)"
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))


def strip_html(s: str) -> str:
    return re.sub(r"\s+", " ", html.unescape(re.sub(r"<[^>]+>", "", s or ""))).strip()


def api_get(params):
    last = None
    for attempt in range(6):
        try:
            r = requests.get(API, params=params, headers={"User-Agent": UA}, timeout=25)
            r.raise_for_status()
            return r.json()
        except Exception as e:
            last = e
            time.sleep(3 + 4 * attempt)
    raise last


def safe_thumb(url: str, width: int = 1280) -> str:
    if not url or "/thumb/" in url:
        return url
    head, _, name = url.partition("/commons/")
    if not name:
        return url
    base = name.rsplit("/", 1)[-1]
    return "%s/commons/thumb/%s/%dpx-%s" % (head, name, width, quote(base))


def fetch_bytes(url: str, tries: int = 5) -> bytes:
    last = None
    for a in range(tries):
        try:
            r = requests.get(url, headers={"User-Agent": UA}, timeout=45)
            r.raise_for_status()
            return r.content
        except Exception as e:
            last = e
            time.sleep(2 + 3 * a)
    raise last


def info_for(title: str):
    data = api_get({
        "action": "query", "format": "json", "titles": title,
        "prop": "imageinfo", "iiprop": "url|size|mime|extmetadata", "iiurlwidth": 1280,
    })
    for p in (data.get("query") or {}).get("pages", {}).values():
        ii = (p.get("imageinfo") or [{}])[0]
        if not ii:
            return None
        md = ii.get("extmetadata") or {}
        return {
            "title": p.get("title", title),
            "thumb": safe_thumb(ii.get("thumburl") or ii.get("url") or "", 1280),
            "page": ii.get("descriptionurl", ""),
            "license": (md.get("LicenseShortName") or {}).get("value", "") or (md.get("License") or {}).get("value", ""),
            "author": strip_html((md.get("Artist") or {}).get("value", "")) or "未署名",
            "date": strip_html((md.get("DateTimeOriginal") or {}).get("value", ""))[:40],
        }
    return None


def search_titles(phrase: str, must: list[str], limit: int = 12) -> list[str]:
    data = api_get({
        "action": "query", "format": "json", "generator": "search",
        "gsrsearch": phrase + " filetype:bitmap", "gsrnamespace": 6, "gsrlimit": limit,
        "prop": "imageinfo", "iiprop": "size|mime",
    })
    out = []
    for p in sorted((data.get("query") or {}).get("pages", {}).values(), key=lambda x: x.get("index", 999)):
        t = p.get("title", "")
        ii = (p.get("imageinfo") or [{}])[0]
        if ii.get("width", 0) < 700:
            continue
        if must and not all(m.lower() in t.lower() for m in must):
            continue
        out.append(t)
    return out


def font(size):
    for p in ("C:/Windows/Fonts/msyh.ttc", "C:/Windows/Fonts/simhei.ttf"):
        if os.path.exists(p):
            try:
                return ImageFont.truetype(p, size)
            except Exception:
                pass
    return ImageFont.load_default()


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--spec", required=True)
    ap.add_argument("--out", default=os.path.join(ROOT, "shots", "_bg_final"))
    ap.add_argument("--apply", action="store_true")
    args = ap.parse_args()

    spec = json.load(open(args.spec, encoding="utf-8"))["items"]
    pick_dir = os.path.join(ROOT, "shots", "_bg_pick")
    picks = {}
    pj = os.path.join(pick_dir, "picks.json")
    if os.path.exists(pj):
        picks = {p["id"]: p for p in json.load(open(pj, encoding="utf-8"))}

    os.makedirs(args.out, exist_ok=True)
    done = []
    for iid, item in spec.items():
        meta = None
        img = None
        if item.get("from_pick") and iid in picks:
            p = picks[iid]
            img = Image.open(p["file"]).convert("RGB")
            meta = {k: p[k] for k in ("title", "page", "license", "author", "date")}
        elif item.get("search"):
            # 按短语搜 Commons，取标题里含该短语的第一张
            for t in search_titles(item["search"], item.get("must", [])):
                try:
                    m = info_for(t)
                    if not m:
                        continue
                    img = Image.open(io.BytesIO(fetch_bytes(m["thumb"]))).convert("RGB")
                    meta = m
                    break
                except Exception as e:
                    print("  失败", t[:50], str(e)[:50])
        else:
            for t in item.get("titles", []):
                try:
                    m = info_for(t)
                    if not m:
                        print("  找不到", t)
                        continue
                    img = Image.open(io.BytesIO(fetch_bytes(m["thumb"]))).convert("RGB")
                    meta = m
                    break
                except Exception as e:
                    print("  失败", t, str(e)[:60])
            if img is None:
                print("%-22s 没有可用图" % iid)
                continue
        if img is None:
            print("%-22s 没有可用图" % iid)
            continue
        out = ft.treat(img, "background")
        dst = os.path.join(args.out, iid + ".jpg")
        out.save(dst, quality=88)
        done.append({"id": iid, "file": dst, **meta})
        print("%-22s %-56s %s" % (iid, meta["title"][5:61], meta["license"][:18]))
        time.sleep(0.4)

    json.dump(done, open(os.path.join(args.out, "final.json"), "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    cols = 4
    rows = (len(done) + cols - 1) // cols
    sheet = Image.new("RGB", (cols * 400, rows * 260 + 30), (18, 18, 18))
    d = ImageDraw.Draw(sheet)
    d.text((8, 6), "背景图（%d 张）" % len(done), fill=(240, 230, 200), font=font(18))
    for i, p in enumerate(done):
        im = Image.open(p["file"])
        im.thumbnail((390, 220))
        x = (i % cols) * 400 + 5
        y = (i // cols) * 260 + 30
        sheet.paste(im, (x, y))
        d.text((x, y + 224), "%s | %s" % (p["id"], p["license"][:16]), fill=(220, 210, 180), font=font(15))
        d.text((x, y + 242), p["title"][5:60], fill=(150, 140, 115), font=font(15))
    sheet.save(os.path.join(args.out, "_sheet.jpg"), quality=82)
    print("总览图 ->", os.path.join(args.out, "_sheet.jpg"))

    if args.apply:
        rows_md = []
        for p in done:
            Image.open(p["file"]).save(os.path.join(ROOT, "assets", "backgrounds", p["id"] + ".jpg"), quality=88)
            rows_md.append("| %s | assets/backgrounds/%s.jpg | %s | %s | %s | %s |" %
                           (p["id"], p["id"], p["page"], p["author"], p["license"], p["date"] or "—"))
        lic_path = os.path.join(ROOT, "assets", "ASSETS_LICENSES.md")
        txt = io.open(lic_path, encoding="utf-8").read().splitlines()
        ids = {p["id"] for p in done}
        txt = [l for l in txt if not any(("| %s | assets/backgrounds/" % i) in l for i in ids)]
        txt += rows_md
        io.open(lic_path, "w", encoding="utf-8", newline="\n").write("\n".join(txt) + "\n")
        print("已写入 assets/backgrounds（%d 张）并更新授权登记" % len(done))


if __name__ == "__main__":
    main()
