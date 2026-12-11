#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""背景图候选抓取 + 总览图：按地点搜 Wikimedia Commons，下载前 N 个候选并拼成一张总览图供人工挑选。

用法:
  python tools/assets/bg_candidates.py --spec tools/assets/bg_spec.json --out shots/_bg_cand [--n 8] [--allow-cc-by]

spec 格式:
  {"items": {"no10_study": ["10 Downing Street study", "Downing Street drawing room 1930s"], ...}}

输出:
  shots/_bg_cand/<id>/NN.jpg      候选缩略图
  shots/_bg_cand/<id>.json        每个候选的标题 / 来源页 / 作者 / 授权
  shots/_bg_cand/_sheet_<id>.jpg  拼好的总览图（带序号）
"""
from __future__ import annotations

import argparse
import html
import io
import json
import os
import re
import time

import requests
from PIL import Image, ImageDraw, ImageFont

API = "https://commons.wikimedia.org/w/api.php"
UA = "DarkestHourGameAssetFetcher/0.2 (educational game project; local)"
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))

OK_STRICT = re.compile(r"^(pd|cc0|public domain|no restrictions)", re.I)
OK_RELAXED = re.compile(r"^(pd|cc0|public domain|no restrictions|cc by|cc-by|attribution)", re.I)
BAD = re.compile(r"(non-?commercial|nc-|nd-|no derivatives|fair use|copyrighted|all rights)", re.I)


def strip_html(s: str) -> str:
    return re.sub(r"\s+", " ", html.unescape(re.sub(r"<[^>]+>", "", s or ""))).strip()


def api_get(params):
    last = None
    for attempt in range(5):
        try:
            r = requests.get(API, params=params, headers={"User-Agent": UA}, timeout=20)
            r.raise_for_status()
            return r.json()
        except Exception as e:  # 429 限流时退避
            last = e
            time.sleep(3 + 4 * attempt)
    raise last


THUMB_SIZES = (960, 500, 330, 250, 120)


def safe_thumb(url: str) -> str:
    """原图直链（thumbnail_unscaled）限流很严；改写成标准尺寸缩略图。"""
    if not url or "/thumb/" in url:
        return url
    head, _, name = url.partition("/commons/")
    if not name:
        return url
    from urllib.parse import quote
    base = name.rsplit("/", 1)[-1]
    return "%s/commons/thumb/%s/500px-%s" % (head, name, quote(base))


def fetch(url: str, tries: int = 4):
    last = None
    for a in range(tries):
        try:
            r = requests.get(url, headers={"User-Agent": UA}, timeout=30)
            r.raise_for_status()
            return r.content
        except Exception as e:
            last = e
            time.sleep(2 + 3 * a)
    raise last


def by_category(cat: str, limit: int, relaxed: bool, depth: int = 2):
    """按 Commons 分类枚举文件（比关键词搜索可靠得多）；会递归进子分类。"""
    params = {
        "action": "query", "format": "json", "generator": "categorymembers",
        "gcmtitle": "Category:" + cat, "gcmtype": "file|subcat", "gcmlimit": limit,
        "prop": "imageinfo", "iiprop": "url|size|mime|extmetadata", "iiurlwidth": 500,
    }
    data = api_get(params)
    pages = (data.get("query") or {}).get("pages") or {}
    out = []
    subs = []
    for p in pages.values():
        if p.get("title", "").startswith("Category:"):
            subs.append(p["title"][9:])
            continue
    for p in pages.values():
        ii = (p.get("imageinfo") or [{}])[0]
        md = ii.get("extmetadata") or {}
        lic = (md.get("License") or {}).get("value", "") or ""
        short = (md.get("LicenseShortName") or {}).get("value", "") or ""
        mime = ii.get("mime", "")
        w, h = ii.get("width", 0), ii.get("height", 0)
        if not mime.startswith("image/") or "svg" in mime or "gif" in mime:
            continue
        if w < 500 or h < 400:
            continue
        if BAD.search(lic) or BAD.search(short):
            continue
        ok = OK_RELAXED if relaxed else OK_STRICT
        if not (ok.match(lic) or ok.match(short)):
            continue
        out.append({
            "title": p.get("title", ""),
            "thumb": safe_thumb(ii.get("thumburl") or ii.get("url") or ""),
            "page": ii.get("descriptionurl", ""),
            "license": short or lic,
            "author": strip_html((md.get("Artist") or {}).get("value", "")) or "未署名",
            "date": strip_html((md.get("DateTimeOriginal") or {}).get("value", ""))[:40],
            "desc": strip_html((md.get("ImageDescription") or {}).get("value", ""))[:120],
        })
    if depth > 0 and len(out) < limit:
        for sub in subs[:12]:
            out.extend(by_category(sub, limit - len(out), relaxed, depth - 1))
            if len(out) >= limit:
                break
    return out


def search(query: str, limit: int, relaxed: bool):
    params = {
        "action": "query", "format": "json", "generator": "search",
        "gsrsearch": query + " filetype:bitmap", "gsrnamespace": 6, "gsrlimit": limit,
        "prop": "imageinfo", "iiprop": "url|size|mime|extmetadata", "iiurlwidth": 500,   # 只用 Commons 允许的标准缩略尺寸
    }
    data = api_get(params)
    pages = (data.get("query") or {}).get("pages") or {}
    out = []
    for p in sorted(pages.values(), key=lambda x: x.get("index", 999)):
        ii = (p.get("imageinfo") or [{}])[0]
        md = ii.get("extmetadata") or {}
        lic = (md.get("License") or {}).get("value", "") or ""
        short = (md.get("LicenseShortName") or {}).get("value", "") or ""
        mime = ii.get("mime", "")
        w, h = ii.get("width", 0), ii.get("height", 0)
        if not mime.startswith("image/") or "svg" in mime or "gif" in mime:
            continue
        if w < 500 or h < 400:
            continue
        if BAD.search(lic) or BAD.search(short):
            continue
        ok = OK_RELAXED if relaxed else OK_STRICT
        if not (ok.match(lic) or ok.match(short)):
            continue
        out.append({
            "title": p.get("title", ""),
            "thumb": safe_thumb(ii.get("thumburl") or ii.get("url") or ""),
            "page": ii.get("descriptionurl", ""),
            "license": short or lic,
            "author": strip_html((md.get("Artist") or {}).get("value", "")) or "未署名",
            "date": strip_html((md.get("DateTimeOriginal") or {}).get("value", ""))[:40],
            "desc": strip_html((md.get("ImageDescription") or {}).get("value", ""))[:120],
        })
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
    ap.add_argument("--out", default=os.path.join(ROOT, "shots", "_bg_cand"))
    ap.add_argument("--n", type=int, default=8)
    ap.add_argument("--allow-cc-by", action="store_true", help="允许 CC BY / CC BY-SA（仍拒绝 NC / ND）")
    args = ap.parse_args()

    spec = json.load(open(args.spec, encoding="utf-8"))["items"]
    os.makedirs(args.out, exist_ok=True)
    f_small = font(14)
    f_title = font(18)

    for iid, spec_item in spec.items():
        d = os.path.join(args.out, iid)
        os.makedirs(d, exist_ok=True)
        cands: list[dict] = []
        seen: set[str] = set()
        cats = spec_item.get("categories", []) if isinstance(spec_item, dict) else []
        queries = spec_item.get("queries", []) if isinstance(spec_item, dict) else spec_item
        for cat in cats:
            for c in by_category(cat, args.n * 2, args.allow_cc_by):
                if c["title"] in seen:
                    continue
                seen.add(c["title"])
                cands.append(c)
            if len(cands) >= args.n:
                break
        if len(cands) < args.n:
            for q in queries:
                for c in search(q, args.n, args.allow_cc_by):
                    if c["title"] in seen:
                        continue
                    seen.add(c["title"])
                    cands.append(c)
                if len(cands) >= args.n:
                    break
        cands = cands[: args.n]
        ok = []
        for i, c in enumerate(cands):
            try:
                im = Image.open(io.BytesIO(fetch(c["thumb"]))).convert("RGB")
                im.thumbnail((420, 300))
                im.save(os.path.join(d, "%02d.jpg" % i), quality=85)
                c["index"] = i
                ok.append(c)
            except Exception as e:
                print("  下载失败", iid, i, str(e)[:60])
            time.sleep(0.5)
        json.dump(ok, open(os.path.join(d, "cands.json"), "w", encoding="utf-8"), ensure_ascii=False, indent=1)
        # 总览图
        cols = 4
        rows = (len(ok) + cols - 1) // cols
        sheet = Image.new("RGB", (cols * 430, rows * 340 + 34), (18, 18, 18))
        dr = ImageDraw.Draw(sheet)
        dr.text((8, 6), "%s  （%d 个候选）" % (iid, len(ok)), fill=(240, 230, 200), font=f_title)
        for k, c in enumerate(ok):
            i = c.get("index", k)
            im = Image.open(os.path.join(d, "%02d.jpg" % i))
            x = (k % cols) * 430 + 5
            y = (k // cols) * 340 + 34
            sheet.paste(im, (x, y))
            dr.text((x, y + 304), "%02d  %s" % (i, c["title"][5:60]), fill=(220, 210, 180), font=f_small)
            dr.text((x, y + 322), "%s | %s" % (c["license"][:22], c["date"][:16]), fill=(160, 150, 120), font=f_small)
        sheet.save(os.path.join(args.out, "_sheet_%s.jpg" % iid), quality=82)
        print("%-22s %d 个候选 -> %s" % (iid, len(ok), os.path.join(args.out, "_sheet_%s.jpg" % iid)))


if __name__ == "__main__":
    main()
