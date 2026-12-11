#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
fetch_treat.py — 从 Wikimedia Commons 抓取公有领域照片，做统一的"手工上色档案照片"处理。

用法:
  python tools/assets/fetch_treat.py --manifest tools/assets/manifest_people.json
  python tools/assets/fetch_treat.py --manifest tools/assets/manifest_places.json --kind background

清单格式 (JSON):
  {"items":[{"id":"churchill","queries":["Winston Churchill 1940","Winston Churchill portrait 1941"],
             "pick":0, "crop":[x,y,w,h], "local":"path/to/file.jpg", "note":"..."}]}

只接受公有领域 / CC0 授权；每张图的来源、作者、授权写入 assets/ASSETS_LICENSES.md。
"""
import argparse, io, json, os, re, sys, time, html
import numpy as np
import requests
from PIL import Image, ImageOps, ImageEnhance, ImageFilter, ImageDraw

API = "https://commons.wikimedia.org/w/api.php"
UA = "DarkestHourGameAssetFetcher/0.1 (educational game project; contact: local)"
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
LIC_PATH = os.path.join(ROOT, "assets", "ASSETS_LICENSES.md")

OK_LICENSE = re.compile(r"^(pd|cc0|public domain|no restrictions)", re.I)
BAD_LICENSE = re.compile(r"(cc-by|cc by|gfdl|attribution|fair use|copyrighted)", re.I)


THUMB_SIZES = (1280, 960, 500, 330, 250, 120)


def safe_thumb(url, w):
    """把「原图直链」改写成 Commons 标准尺寸缩略图。

    upload.wikimedia.org 对原图直链（thumbnail_unscaled）限流很严（429），
    标准缩略尺寸（见 THUMB_SIZES）则可正常取用。
    """
    if not url or "/thumb/" in url:
        return url
    for size in THUMB_SIZES:
        if size < w:
            head, _, name = url.partition("/commons/")
            return f"{head}/commons/thumb/{name}/{size}px-{name.rsplit('/', 1)[-1]}"
    return url


def api_get(params):
    """带退避的 Commons API 请求（429 限流时不直接失败）。"""
    last = None
    for attempt in range(6):
        try:
            r = requests.get(API, params=params, headers={"User-Agent": UA}, timeout=15)
            r.raise_for_status()
            return r
        except Exception as e:
            last = e
            time.sleep(4 + 5 * attempt)
    raise last


def strip_html(s):
    return re.sub(r"\s+", " ", html.unescape(re.sub(r"<[^>]+>", "", s or ""))).strip()


def search_commons(query, limit=14):
    params = {
        "action": "query", "format": "json", "generator": "search",
        "gsrsearch": query + " filetype:bitmap", "gsrnamespace": 6, "gsrlimit": limit,
        "prop": "imageinfo", "iiprop": "url|size|mime|extmetadata", "iiurlwidth": 1280,
    }
    r = api_get(params)
    pages = (r.json().get("query") or {}).get("pages") or {}
    out = []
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
        if BAD_LICENSE.search(lic) or BAD_LICENSE.search(short):
            continue
        if not (OK_LICENSE.match(lic) or OK_LICENSE.match(short)):
            continue
        out.append({
            "title": p.get("title", ""), "index": p.get("index", 999),
            "url": safe_thumb(ii.get("thumburl") or ii.get("url"), ii.get("width", 0) or 1), "page": ii.get("descriptionurl", ""),
            "license": short or lic, "license_id": lic,
            "author": strip_html((md.get("Artist") or {}).get("value", "")) or "未署名",
            "credit": strip_html((md.get("Credit") or {}).get("value", "")),
            "date": strip_html((md.get("DateTimeOriginal") or {}).get("value", "")),
            "w": w, "h": h,
        })
    out.sort(key=lambda d: d["index"])
    return out


def fetch_titles(titles):
    """按精确文件标题（可写 "File:xxx.jpg" 或 "xxx.jpg"）取元数据，不经搜索。"""
    params = {
        "action": "query", "format": "json",
        "titles": "|".join(t if t.lower().startswith("file:") else "File:" + t for t in titles),
        "prop": "imageinfo", "iiprop": "url|size|mime|extmetadata", "iiurlwidth": 1280,
    }
    r = api_get(params)
    pages = (r.json().get("query") or {}).get("pages") or {}
    out = []
    for p in pages.values():
        ii = (p.get("imageinfo") or [{}])[0]
        if not ii:
            continue
        md = ii.get("extmetadata") or {}
        lic = (md.get("License") or {}).get("value", "") or ""
        short = (md.get("LicenseShortName") or {}).get("value", "") or ""
        out.append({
            "title": p.get("title", ""), "index": 0,
            "url": safe_thumb(ii.get("thumburl") or ii.get("url"), ii.get("width", 0) or 1), "page": ii.get("descriptionurl", ""),
            "license": short or lic, "license_id": lic,
            "author": strip_html((md.get("Artist") or {}).get("value", "")) or "未署名",
            "credit": strip_html((md.get("Credit") or {}).get("value", "")),
            "date": strip_html((md.get("DateTimeOriginal") or {}).get("value", "")),
            "w": ii.get("width", 0), "h": ii.get("height", 0),
        })
    # 授权硬校验：只保留 PD / CC0
    out = [c for c in out
           if not (BAD_LICENSE.search(c["license_id"]) or BAD_LICENSE.search(c["license"]))
           and (OK_LICENSE.match(c["license_id"]) or OK_LICENSE.match(c["license"]))]
    return out


def rank(cands, require=None, prefer_portrait=True):
    """按标题是否含关键词、是否像单人肖像排序。"""
    req = [r.lower() for r in (require or [])]
    def score(c):
        t = c["title"].lower()
        s = 0
        for r in req:
            s += 6 if r in t else -12
        ratio = c["w"] / max(1, c["h"])
        if prefer_portrait:
            s += 3 if 0.62 <= ratio <= 1.35 else (-4 if ratio > 1.7 else 0)
        s += min(2.0, c["w"] / 1600.0)
        return -s
    return sorted(cands, key=score)


def download(url):
    last = None
    for attempt in range(6):
        try:
            r = requests.get(url, headers={"User-Agent": UA}, timeout=30)
            r.raise_for_status()
            return Image.open(io.BytesIO(r.content)).convert("RGB")
        except Exception as e:
            last = e
            time.sleep(3 + 4 * attempt)   # 429 / 限流退避
    raise last


# ---------- 统一处理：手工上色档案照片 ----------
def duotone(gray, shadow=(26, 21, 18), mid=(138, 106, 72), high=(239, 226, 196)):
    g = np.asarray(gray, dtype=np.float32) / 255.0
    sh, md, hi = [np.array(c, dtype=np.float32) for c in (shadow, mid, high)]
    lo = sh[None, None, :] + (md - sh)[None, None, :] * np.clip(g / 0.5, 0, 1)[..., None]
    hi_ = md[None, None, :] + (hi - md)[None, None, :] * np.clip((g - 0.5) / 0.5, 0, 1)[..., None]
    out = np.where(g[..., None] < 0.5, lo, hi_)
    return out


def hand_tint(rgb, face=None, kind="portrait"):
    """rgb: float array 0..255 (H,W,3) 已 duotone。在其上叠加低饱和手工上色。"""
    h, w, _ = rgb.shape
    g = rgb.mean(axis=2) / 255.0
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    out = rgb.copy()

    def blend(color, mask, strength):
        nonlocal out
        m = np.clip(mask, 0, 1)[..., None] * strength
        out = out * (1 - m) + np.array(color, dtype=np.float32)[None, None, :] * m

    # 暗部：冷（海军蓝 / 墨绿）
    blend((30, 44, 58), np.clip((0.32 - g) / 0.32, 0, 1), 0.30)
    # 亮部：暖奶油
    blend((248, 238, 212), np.clip((g - 0.70) / 0.30, 0, 1), 0.42)
    if kind == "portrait":
        if face is not None:
            fx, fy, fw, fh = face
            cx, cy = fx + fw / 2, fy + fh / 2
            rad = max(fw, fh) * 1.15
            d = np.sqrt(((xx - cx) / rad) ** 2 + ((yy - cy) / (rad * 1.25)) ** 2)
            skin = np.clip(1.15 - d, 0, 1) ** 1.6
            midmask = np.clip(1 - np.abs(g - 0.55) / 0.38, 0, 1)
            blend((222, 156, 120), skin * midmask, 0.46)          # 肤色
            lip = np.clip(1 - (np.sqrt(((xx - cx) / (fw * 0.30)) ** 2 +
                                       ((yy - (fy + fh * 0.86)) / (fh * 0.13)) ** 2)), 0, 1)
            blend((156, 64, 54), lip * midmask, 0.38)              # 唇色
        # 背景：轻微蓝灰
        blend((96, 112, 120), np.clip((0.55 - g) / 0.55, 0, 1) * 0.5, 0.14)
    else:
        # 背景：天空偏蓝，地面偏暖
        top = np.clip(1 - yy / (h * 0.55), 0, 1)
        blend((120, 146, 166), top * np.clip((g - 0.55) / 0.45, 0, 1), 0.34)
        blend((150, 120, 84), np.clip((yy / h - 0.45) / 0.55, 0, 1) * np.clip((g - 0.25) / 0.5, 0, 1), 0.22)
        blend((198, 150, 96), np.clip((g - 0.80) / 0.2, 0, 1), 0.20)   # 灯光 / 火光
    return out


def finish(img, size, kind, seed=7):
    img = img.resize(size, Image.LANCZOS)
    w, h = size
    # 暗角
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    d = np.sqrt(((xx - w / 2) / (w / 2)) ** 2 + ((yy - h / 2) / (h / 2)) ** 2)
    vig = np.clip(1 - 0.34 * np.clip(d - 0.5, 0, 1) ** 1.5 * 2.2, 0.45, 1)
    a = np.asarray(img, dtype=np.float32) * vig[..., None]
    # 颗粒
    rng = np.random.default_rng(seed)
    grain = rng.normal(0, 2.6, size=(h, w, 1)).astype(np.float32)
    a = np.clip(a + grain, 0, 255)
    # 纸纹（低频）
    small = rng.normal(0, 1, size=(h // 24 + 1, w // 24 + 1)).astype(np.float32)
    paper = np.asarray(Image.fromarray(((small - small.min()) / (small.max() - small.min()) * 255)
                                       .astype(np.uint8)).resize((w, h), Image.BICUBIC), dtype=np.float32)
    a = np.clip(a * (0.965 + 0.07 * (paper[..., None] / 255.0)), 0, 255)
    return Image.fromarray(a.astype(np.uint8))


def treat(src, kind, crop=None, seed=7):
    import cv2
    img = src
    if kind == "portrait":
        W, H = 512, 640
        gray0 = np.asarray(img.convert("L"))
        face = None
        if crop is None:
            casc = cv2.CascadeClassifier(cv2.data.haarcascades + "haarcascade_frontalface_default.xml")
            faces = casc.detectMultiScale(gray0, 1.08, 5, minSize=(max(40, img.width // 22),) * 2)
            if len(faces) == 0:
                casc2 = cv2.CascadeClassifier(cv2.data.haarcascades + "haarcascade_profileface.xml")
                faces = casc2.detectMultiScale(gray0, 1.08, 4, minSize=(max(40, img.width // 22),) * 2)
            if len(faces):
                face = max(faces, key=lambda f: f[2] * f[3])
        if crop is not None:
            x, y, cw, ch = crop
            img = img.crop((x, y, x + cw, y + ch))
            face = None
        else:
            iw, ih = img.size
            if face is not None:
                fx, fy, fw, fh = [float(v) for v in face]
                cw = min(iw, fw * 2.7)
                ch = cw * H / W
                if ch > ih:
                    ch = ih; cw = ch * W / H
                x = fx + fw / 2 - cw / 2
                y = fy - fh * 0.52
                x = max(0, min(iw - cw, x)); y = max(0, min(ih - ch, y))
                img = img.crop((int(x), int(y), int(x + cw), int(y + ch)))
                face = (fx - x, fy - y, fw, fh)
            else:
                cw = min(iw, ih * W / H); ch = cw * H / W
                x = (iw - cw) / 2; y = (ih - ch) * 0.28
                img = img.crop((int(x), int(y), int(x + cw), int(y + ch)))
        gray = ImageOps.autocontrast(img.convert("L"), cutoff=1)
        gray = ImageEnhance.Contrast(gray).enhance(1.06)
        rgb = duotone(gray)
        rgb = hand_tint(rgb, face, "portrait")
        out = finish(Image.fromarray(np.clip(rgb, 0, 255).astype(np.uint8)), (W, H), kind, seed)
    else:
        W, H = 1920, 1080
        if crop is not None:
            x, y, cw, ch = crop
            img = img.crop((x, y, x + cw, y + ch))
        else:
            iw, ih = img.size
            if iw / ih > W / H:
                cw = ih * W / H; x = (iw - cw) / 2; img = img.crop((int(x), 0, int(x + cw), ih))
            else:
                ch = iw * H / W; y = (ih - ch) * 0.4; img = img.crop((0, int(y), iw, int(y + ch)))
        gray = ImageOps.autocontrast(img.convert("L"), cutoff=1)
        gray = ImageEnhance.Contrast(gray).enhance(1.04)
        rgb = duotone(gray)
        rgb = hand_tint(rgb, None, "background")
        out = finish(Image.fromarray(np.clip(rgb, 0, 255).astype(np.uint8)), (W, H), kind, seed)
    return out


def append_license(rows):
    if not rows:
        return
    exists = os.path.exists(LIC_PATH)
    with open(LIC_PATH, "a", encoding="utf-8") as f:
        if not exists:
            f.write("# 资产授权登记\n\n本文件由 tools/assets/fetch_treat.py 自动追加。\n"
                    "所有图像均来自 Wikimedia Commons，仅接受公有领域 / CC0 授权。\n\n"
                    "| 资产 | 文件 | 来源页 | 作者 | 授权 | 原始日期 |\n|---|---|---|---|---|---|\n")
        for r in rows:
            f.write("| {id} | {file} | {page} | {author} | {license} | {date} |\n".format(**r))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--manifest", required=True)
    ap.add_argument("--kind", default="portrait", choices=["portrait", "background"])
    ap.add_argument("--out", default=None)
    ap.add_argument("--only", default=None, help="逗号分隔的 id，只处理这些")
    ap.add_argument("--force", action="store_true")
    args = ap.parse_args()

    outdir = args.out or os.path.join(ROOT, "assets", "portraits" if args.kind == "portrait" else "backgrounds")
    os.makedirs(outdir, exist_ok=True)
    os.makedirs(os.path.join(ROOT, "assets", "_contact"), exist_ok=True)
    man = json.load(open(args.manifest, encoding="utf-8"))["items"]
    only = set(args.only.split(",")) if args.only else None
    rows, report, thumbs = [], [], []
    for it in man:
        iid = it["id"]
        if only and iid not in only:
            continue
        dst = os.path.join(outdir, iid + ".jpg")
        if os.path.exists(dst) and not args.force and "local" not in it and "crop" not in it and "pick" not in it:
            report.append((iid, "skip-exists", "")); continue
        try:
            # 手动投放：assets/raw/<portraits|backgrounds>/<id>.(jpg|png) 存在则直接使用
            raw_dir = os.path.join(ROOT, "assets", "raw", "portraits" if args.kind == "portrait" else "backgrounds")
            raw = None
            for ext in (".jpg", ".jpeg", ".png", ".JPG", ".PNG"):
                cand = os.path.join(raw_dir, iid + ext)
                if os.path.exists(cand):
                    raw = cand
                    break
            if it.get("local") or raw:
                path = os.path.join(ROOT, it["local"]) if it.get("local") else raw
                src = Image.open(path).convert("RGB")
                page, author, licname, date = it.get("page", "手动投放"), it.get("author", "—"), it.get("license", "PD"), it.get("date", "—")
                lic = os.path.join(raw_dir, "LICENSES.tsv")
                if raw and os.path.exists(lic):
                    for line in open(lic, encoding="utf-8"):
                        parts = line.rstrip("\n").split("\t")
                        if len(parts) >= 5 and parts[0] == iid:
                            page, author, licname, date = parts[1], parts[2], parts[3], parts[4]
                meta = {"page": page, "author": author, "license": licname, "date": date}
            else:
                cands = []
                if it.get("file"):
                    cands += fetch_titles([it["file"]])
                    if not cands:
                        report.append((iid, "FILE-NOT-FOUND-OR-NOT-PD", it["file"])); continue
                for q in ([] if it.get("file") else it["queries"]):
                    try:
                        cands += search_commons(q)
                    except Exception as e:
                        report.append((iid, "search-fail", f"{q}: {e}"))
                    time.sleep(0.4)
                    if len(cands) >= 8:
                        break
                # 去重 + 排序（标题含关键词、像单人肖像的优先）
                seen, uniq = set(), []
                for c in cands:
                    if c["title"] in seen:
                        continue
                    seen.add(c["title"]); uniq.append(c)
                uniq = rank(uniq, it.get("require"), args.kind == "portrait")
                if not uniq:
                    report.append((iid, "NO-PD-CANDIDATE", "")); continue
                pick = it.get("pick", 0)
                meta = uniq[min(pick, len(uniq) - 1)]
                time.sleep(1.5)
                src = download(meta["url"])
            img = treat(src, args.kind, it.get("crop"), seed=(abs(hash(iid)) % 9973))
            img.save(dst, "JPEG", quality=88, optimize=True)
            thumbs.append((iid, img))
            rows.append({"id": iid, "file": os.path.relpath(dst, ROOT).replace("\\", "/"),
                         "page": meta["page"], "author": meta["author"], "license": meta["license"],
                         "date": meta["date"]})
            report.append((iid, "ok", meta["page"]))
        except Exception as e:
            report.append((iid, "ERROR", repr(e)))
    append_license(rows)
    # 联系表
    if thumbs:
        cols = 8 if args.kind == "portrait" else 4
        tw, th = (160, 200) if args.kind == "portrait" else (480, 270)
        rowsn = (len(thumbs) + cols - 1) // cols
        sheet = Image.new("RGB", (cols * tw, rowsn * (th + 18)), (30, 26, 22))
        d = ImageDraw.Draw(sheet)
        for i, (iid, im) in enumerate(thumbs):
            x, y = (i % cols) * tw, (i // cols) * (th + 18)
            sheet.paste(im.resize((tw, th), Image.LANCZOS), (x, y))
            d.text((x + 3, y + th + 3), iid, fill=(230, 220, 200))
        sheet.save(os.path.join(ROOT, "assets", "_contact", f"{args.kind}_sheet.jpg"), quality=85)
    with open(os.path.join(ROOT, "assets", "_contact", f"{args.kind}_report.txt"), "a", encoding="utf-8") as f:
        for r in report:
            f.write("\t".join(r) + "\n")
    for r in report:
        print(" | ".join(r).encode("ascii", "backslashreplace").decode())


if __name__ == "__main__":
    main()
