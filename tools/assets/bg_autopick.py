#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""背景图自动挑选：按地点搜 Commons → 过滤（现代人物 / 无关题材 / 人脸）→ 复用 fetch_treat 的做旧处理 → 装进 assets/backgrounds。

用法:
  python tools/assets/bg_autopick.py --spec tools/assets/bg_spec.json --preview          # 只出预览总览图
  python tools/assets/bg_autopick.py --spec tools/assets/bg_spec.json --apply            # 真的写进 assets/backgrounds 并登记授权

规则:
  · 标题/描述里出现现代政治人物或现代事件关键词的候选直接淘汰（特朗普、奥巴马、卡梅伦、G7…）
  · 用 OpenCV 人脸检测淘汰"画面里有可辨认人物"的候选（背景图不要人）
  · 优先公有领域 / CC0，其次 CC BY / CC BY-SA（需要署名，会登记）
  · 处理流程与 fetch_treat.py 完全一致（1920×1080、双色调、手工上色、纸纹），保证全游戏观感统一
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
import fetch_treat as ft  # noqa: E402  复用做旧处理

API = "https://commons.wikimedia.org/w/api.php"
UA = "DarkestHourGameAssetFetcher/0.3 (educational game project; local)"
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))

# 现代人物 / 现代事件 / 明显跑题的关键词：命中就淘汰
BANNED = re.compile(
    r"(trump|obama|biden|putin|cameron|blair|bush|thatcher|johnson|sunak|starmer|may\b|macron|merkel|"
    r"g7|g8|g20|nato|brexit|covid|selfie|protest|rally|airport|modern|hotel|restaurant|"
    r"visa|passport|letter|manuscript|map of|plot plan|census|enumeration|plaque|sign\b|"
    r"nursing home|hospital bed|school|university|stadium|mall|shopping)",
    re.I,
)
OK_LIC = re.compile(r"^(pd|cc0|public domain|no restrictions|cc by|cc-by|attribution)", re.I)
BAD_LIC = re.compile(r"(non-?commercial|nc-|nd-|no derivatives|fair use|copyrighted|all rights)", re.I)


def strip_html(s: str) -> str:
    return re.sub(r"\s+", " ", html.unescape(re.sub(r"<[^>]+>", "", s or ""))).strip()


def api_get(params):
    last = None
    for attempt in range(5):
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


def fetch_bytes(url: str, tries: int = 4) -> bytes:
    last = None
    for a in range(tries):
        try:
            r = requests.get(url, headers={"User-Agent": UA}, timeout=40)
            r.raise_for_status()
            return r.content
        except Exception as e:
            last = e
            time.sleep(2 + 3 * a)
    raise last


def candidates_for(queries, cats, limit, relaxed):
    out, seen = [], set()
    for cat in cats:
        params = {
            "action": "query", "format": "json", "generator": "categorymembers",
            "gcmtitle": "Category:" + cat, "gcmtype": "file", "gcmlimit": limit,
            "prop": "imageinfo", "iiprop": "url|size|mime|extmetadata", "iiurlwidth": 500,
        }
        for p in (api_get(params).get("query") or {}).get("pages", {}).values():
            ii = (p.get("imageinfo") or [{}])[0]
            if p.get("title") in seen:
                continue
            seen.add(p.get("title"))
            out.append((p, ii))
    for q in queries:
        params = {
            "action": "query", "format": "json", "generator": "search",
            "gsrsearch": q + " filetype:bitmap", "gsrnamespace": 6, "gsrlimit": limit,
            "prop": "imageinfo", "iiprop": "url|size|mime|extmetadata", "iiurlwidth": 500,
        }
        for p in (api_get(params).get("query") or {}).get("pages", {}).values():
            ii = (p.get("imageinfo") or [{}])[0]
            if p.get("title") in seen:
                continue
            seen.add(p.get("title"))
            out.append((p, ii))
    res = []
    for p, ii in out:
        md = ii.get("extmetadata") or {}
        lic = (md.get("License") or {}).get("value", "") or ""
        short = (md.get("LicenseShortName") or {}).get("value", "") or ""
        mime = ii.get("mime", "")
        w, h = ii.get("width", 0), ii.get("height", 0)
        if not mime.startswith("image/") or "svg" in mime or "gif" in mime:
            continue
        if w < 700 or h < 500:
            continue
        if BAD_LIC.search(lic) or BAD_LIC.search(short):
            continue
        if not (OK_LIC.match(lic) or OK_LIC.match(short)):
            continue
        title = p.get("title", "")
        desc = strip_html((md.get("ImageDescription") or {}).get("value", ""))
        if BANNED.search(title) or BANNED.search(desc):
            continue
        res.append({
            "title": title,
            "thumb": safe_thumb(ii.get("thumburl") or ii.get("url") or "", 1280),
            "page": ii.get("descriptionurl", ""),
            "license": short or lic,
            "author": strip_html((md.get("Artist") or {}).get("value", "")) or "未署名",
            "date": strip_html((md.get("DateTimeOriginal") or {}).get("value", ""))[:40],
            "desc": desc[:120],
            "w": w, "h": h,
        })
    return res


def has_face(img: Image.Image) -> bool:
    import cv2
    import numpy as np
    g = np.asarray(img.convert("L"))
    for name in ("haarcascade_frontalface_default.xml", "haarcascade_profileface.xml"):
        casc = cv2.CascadeClassifier(cv2.data.haarcascades + name)
        faces = casc.detectMultiScale(g, 1.1, 5, minSize=(max(24, img.width // 40),) * 2)
        if len(faces):
            return True
    return False


def score(c: dict, prefer_words: list[str]) -> float:
    s = 0.0
    lic = c["license"].lower()
    if lic.startswith(("pd", "cc0", "public domain", "no restrictions")):
        s += 3.0
    blob = (c["title"] + " " + c["desc"]).lower()
    for w in prefer_words:
        if w.lower() in blob:
            s += 1.5
    if c["w"] >= 1600:
        s += 0.5
    return s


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
    ap.add_argument("--out", default=os.path.join(ROOT, "shots", "_bg_pick"))
    ap.add_argument("--apply", action="store_true", help="写进 assets/backgrounds 并登记授权")
    ap.add_argument("--limit", type=int, default=14)
    args = ap.parse_args()

    spec = json.load(open(args.spec, encoding="utf-8"))["items"]
    os.makedirs(args.out, exist_ok=True)
    f = font(15)
    picks = []
    for iid, item in spec.items():
        queries = item.get("queries", [])
        cats = item.get("categories", [])
        prefer = item.get("prefer", [])
        cands = candidates_for(queries, cats, args.limit, True)
        cands.sort(key=lambda c: -score(c, prefer))
        chosen = None
        for c in cands[:8]:
            try:
                img = Image.open(io.BytesIO(fetch_bytes(c["thumb"]))).convert("RGB")
            except Exception as e:
                print("  下载失败", iid, str(e)[:50])
                continue
            if has_face(img):
                continue
            chosen = (c, img)
            break
        if not chosen:
            print("%-22s 没有合格候选" % iid)
            continue
        c, img = chosen
        out = ft.treat(img, "background")
        dst = os.path.join(args.out, iid + ".jpg")
        out.save(dst, quality=88)
        picks.append({"id": iid, "title": c["title"], "page": c["page"], "license": c["license"],
                      "author": c["author"], "date": c["date"], "file": dst})
        print("%-22s %-52s %s" % (iid, c["title"][5:57], c["license"][:18]))
        time.sleep(0.5)

    json.dump(picks, open(os.path.join(args.out, "picks.json"), "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    # 总览图
    cols = 4
    rows = (len(picks) + cols - 1) // cols
    sheet = Image.new("RGB", (cols * 400, rows * 260 + 30), (18, 18, 18))
    d = ImageDraw.Draw(sheet)
    d.text((8, 6), "背景图自动挑选结果（%d 张）" % len(picks), fill=(240, 230, 200), font=font(18))
    for i, p in enumerate(picks):
        im = Image.open(p["file"])
        im.thumbnail((390, 220))
        x = (i % cols) * 400 + 5
        y = (i // cols) * 260 + 30
        sheet.paste(im, (x, y))
        d.text((x, y + 224), "%s | %s" % (p["id"], p["license"][:16]), fill=(220, 210, 180), font=f)
        d.text((x, y + 242), p["title"][5:60], fill=(150, 140, 115), font=f)
    sheet.save(os.path.join(args.out, "_sheet.jpg"), quality=82)
    print("总览图 ->", os.path.join(args.out, "_sheet.jpg"))

    if args.apply:
        lic_rows = []
        for p in picks:
            src = p["file"]
            dst = os.path.join(ROOT, "assets", "backgrounds", p["id"] + ".jpg")
            Image.open(src).save(dst, quality=88)
            lic_rows.append("| %s | assets/backgrounds/%s.jpg | %s | %s | %s | %s |" %
                            (p["id"], p["id"], p["page"], p["author"], p["license"], p["date"] or "—"))
        lic_path = os.path.join(ROOT, "assets", "ASSETS_LICENSES.md")
        txt = io.open(lic_path, encoding="utf-8").read().splitlines()
        ids = {p["id"] for p in picks}
        txt = [l for l in txt if not any(("| %s | assets/backgrounds/" % i) in l for i in ids)]
        txt += lic_rows
        io.open(lic_path, "w", encoding="utf-8", newline="\n").write("\n".join(txt) + "\n")
        print("已写入 assets/backgrounds 并更新授权登记（%d 条）" % len(lic_rows))


if __name__ == "__main__":
    main()
