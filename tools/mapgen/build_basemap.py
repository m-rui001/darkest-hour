#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""战略区底图生成：Natural Earth 公有领域晕渲栅格 -> 地图空间（与 regions.json 同一 LCC 投影与取景）-> assets/map/basemap.jpg

输入 : tools/mapgen/cache/raster/ne2/NE2_50M_SR_W/NE2_50M_SR_W.tif   （陆地覆盖 + 晕渲 + 水体）
       tools/mapgen/cache/raster/gray/GRAY_50M_SR_OB.tif             （灰度晕渲 + 海底地形）
       tools/mapgen/cache/ne_10m_ocean.geojson                        （海陆掩膜）
输出 : assets/map/basemap.jpg（陆地 + 海），assets/map/basemap_preview.jpg（缩小预览）

用法 : python tools/mapgen/build_basemap.py [--variant ne2|gray] [--out PATH] [--scale 1.0]
授权 : Natural Earth（naturalearthdata.com）公有领域，无需署名；登记见 docs/09_素材来源与授权.md
"""
from __future__ import annotations

import argparse
import json
from pathlib import Path

import cv2
import numpy as np
import pyproj
from PIL import Image
from shapely.geometry import shape
from shapely import transform as shp_transform

Image.MAX_IMAGE_PIXELS = None

ROOT = Path(__file__).resolve().parents[2]
CACHE = ROOT / "tools" / "mapgen" / "cache"
RASTER = CACHE / "raster"
OUT_DIR = ROOT / "assets" / "map"

# ---- 与 build_map.py 完全一致的投影与取景（改这里必须同步改 build_map.py）----
W, H = 3200, 2000
LAT0, LON0 = 50.0, 20.0
LON_MIN, LON_MAX, LAT_MIN, LAT_MAX = -26.0, 72.0, 26.0, 67.0

CRS_LCC = pyproj.CRS.from_proj4(
    f"+proj=lcc +lat_0={LAT0} +lon_0={LON0} +lat_1={LAT0} +lat_2={LAT0} "
    "+datum=WGS84 +units=m +no_defs"
)
_TF = pyproj.Transformer.from_crs("EPSG:4326", CRS_LCC, always_xy=True)


def _fwd(xy: np.ndarray) -> np.ndarray:
    x, y = _TF.transform(xy[:, 0], xy[:, 1])
    return np.column_stack([x, y])


def _inv(xy: np.ndarray) -> np.ndarray:
    x, y = _TF.transform(xy[:, 0], xy[:, 1], direction="INVERSE")
    return np.column_stack([x, y])


def _fit() -> tuple[float, float, float]:
    pts = []
    for lon in np.arange(LON_MIN, LON_MAX + 1e-9, 0.25):
        pts += [(lon, LAT_MIN), (lon, LAT_MAX)]
    for lat in np.arange(LAT_MIN, LAT_MAX + 1e-9, 0.25):
        pts += [(LON_MIN, lat), (LON_MAX, lat)]
    p = _fwd(np.asarray(pts))
    minx, miny = p[:, 0].min(), p[:, 1].min()
    maxx, maxy = p[:, 0].max(), p[:, 1].max()
    s = min(W / (maxx - minx), H / (maxy - miny))
    return s, (minx + maxx) / 2, (miny + maxy) / 2


SCALE, CX0, CY0 = _fit()


def map_to_lonlat(w: int, h: int) -> tuple[np.ndarray, np.ndarray]:
    """输出栅格每个像素中心 -> 经纬度。"""
    xs = (np.arange(w, dtype=np.float64) + 0.5 - w / 2) / SCALE + CX0
    ys = CY0 - (np.arange(h, dtype=np.float64) + 0.5 - h / 2) / SCALE
    gx, gy = np.meshgrid(xs, ys)
    ll = _inv(np.column_stack([gx.ravel(), gy.ravel()]))
    return ll[:, 0].reshape(h, w), ll[:, 1].reshape(h, w)


def sample(src: np.ndarray, lon: np.ndarray, lat: np.ndarray, tfw: tuple[float, float, float, float]) -> np.ndarray:
    """按 .tfw（等距圆柱）把源栅格重采样到输出网格（双三次）。"""
    px_size, _, _, _, x0, y0 = tfw
    sx = ((lon - x0) / px_size).astype(np.float32)
    sy = ((y0 - lat) / px_size).astype(np.float32)
    return cv2.remap(src, sx, sy, interpolation=cv2.INTER_CUBIC, borderMode=cv2.BORDER_REPLICATE)


def ocean_mask(w: int, h: int) -> np.ndarray:
    """海陆掩膜：1 = 海，0 = 陆（2 倍超采样抗锯齿）。"""
    ss = 2
    img = np.zeros((h * ss, w * ss), np.uint8)
    gj = json.loads((CACHE / "ne_10m_ocean.geojson").read_text(encoding="utf-8"))
    for feat in gj["features"]:
        geom = shape(feat["geometry"])
        if geom.is_empty:
            continue
        polys = [geom] if geom.geom_type == "Polygon" else list(geom.geoms)
        for poly in polys:
            rings = []
            for ring in [poly.exterior, *poly.interiors]:
                xy = np.asarray(ring.coords)[:, :2]
                p = _fwd(xy)
                mx = (p[:, 0] - CX0) * SCALE + W / 2
                my = H / 2 - (p[:, 1] - CY0) * SCALE
                pts = np.column_stack([mx * ss, my * ss]).round().astype(np.int32)
                rings.append(pts)
            if rings:
                cv2.fillPoly(img, rings, 255)   # 奇偶填充：内环（陆地）自然留空
    m = cv2.resize(img, (w, h), interpolation=cv2.INTER_AREA)
    return m.astype(np.float32) / 255.0


def tone_land(rgb: np.ndarray, desat: float, gain: float, gamma: float, tint: tuple[float, float, float],
              lo: float = 0.0, hi: float = 1.0) -> np.ndarray:
    """陆地：去饱和 + 对比 + 压暗（gamma）+ 纸色偏色 + 压进 [lo, hi] 亮度带（政治底色叠上去才干净）。"""
    f = rgb.astype(np.float32) / 255.0
    lum = (f[..., 0] * 0.299 + f[..., 1] * 0.587 + f[..., 2] * 0.114)[..., None]
    f = lum + (f - lum) * (1.0 - desat)
    f = np.clip((f - 0.5) * gain + 0.5, 0, 1) ** gamma
    f = f * np.asarray(tint, np.float32)
    f = lo + np.clip(f, 0, 1) * (hi - lo)
    return np.clip(f, 0, 1)


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--variant", default="ne2", choices=["ne2", "gray"])
    ap.add_argument("--out", default=str(OUT_DIR / "basemap.jpg"))
    ap.add_argument("--scale", type=float, default=1.0, help=f"输出相对 {W}x{H} 的倍数")
    ap.add_argument("--desat", type=float, default=0.18)
    ap.add_argument("--gain", type=float, default=1.30)
    ap.add_argument("--gamma", type=float, default=1.55)
    ap.add_argument("--lo", type=float, default=0.0, help="陆地亮度下限（压高光）")
    ap.add_argument("--hi", type=float, default=1.0, help="陆地亮度上限")
    ap.add_argument("--sea", default="0.300,0.395,0.445", help="深海颜色 (r,g,b 0-1)")
    ap.add_argument("--shelf", default="0.455,0.555,0.585", help="近岸浅水颜色")
    ap.add_argument("--ob", type=float, default=0.85, help="海底地形明暗强度")
    args = ap.parse_args()

    w, h = int(round(W * args.scale)), int(round(H * args.scale))
    lon, lat = map_to_lonlat(w, h)
    sea = ocean_mask(w, h)

    if args.variant == "ne2":
        src = np.asarray(Image.open(RASTER / "ne2" / "NE2_50M_SR_W" / "NE2_50M_SR_W.tif").convert("RGB"))
        land = tone_land(src_sample := sample(src, lon, lat, (1 / 30, 0, 0, -1 / 30, -179.98333333333333, 89.98333333333333)),
                         args.desat, args.gain, args.gamma, (1.0, 0.955, 0.86), args.lo, args.hi)
        del src_sample
    else:
        g = np.asarray(Image.open(RASTER / "gray" / "GRAY_50M_SR_OB.tif").convert("L"))
        gs = sample(g, lon, lat, (1 / 30, 0, 0, -1 / 30, -179.98333333333333, 89.98333333333333))
        lum = np.clip((gs.astype(np.float32) / 255.0 - 0.5) * 1.25 + 0.5, 0, 1)[..., None] ** args.gamma
        land = np.clip(lum * np.asarray([0.86, 0.80, 0.66], np.float32), 0, 1)

    # 海：深石板蓝 + 海底地形明暗 + 近岸浅水提亮
    gray = np.asarray(Image.open(RASTER / "gray" / "GRAY_50M_SR_OB.tif").convert("L"))
    ob = sample(gray, lon, lat, (1 / 30, 0, 0, -1 / 30, -179.98333333333333, 89.98333333333333)).astype(np.float32) / 255.0
    shelf = cv2.GaussianBlur(1.0 - sea, (0, 0), 22 * args.scale)          # 陆地掩膜外扩：近岸
    shelf = np.clip(shelf * 1.7, 0, 1)
    sea_col = np.asarray([float(v) for v in args.sea.split(",")], np.float32)
    shallow = np.asarray([float(v) for v in args.shelf.split(",")], np.float32)
    base = sea_col[None, None, :] + (shallow - sea_col)[None, None, :] * shelf[..., None]
    shade = 1.0 + (ob - 0.5) * args.ob                                    # 海底地形明暗
    base = np.clip(base * shade[..., None], 0, 1)

    # 岸线：陆地一侧压一圈暗边，海一侧压一圈亮边（让海陆分界清楚）
    coast = cv2.GaussianBlur(sea, (0, 0), 1.2 * args.scale)
    edge = np.clip(np.abs(sea - coast) * 3.2, 0, 1)
    land_dark = 1.0 - edge[..., None] * 0.35 * (1.0 - sea[..., None])
    out = land * land_dark
    out = out * (1.0 - sea[..., None]) + base * sea[..., None]

    # 四周轻微暗角，把视线收向地图中心
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    r = np.sqrt(((xx - w / 2) / (w / 2)) ** 2 + ((yy - h / 2) / (h / 2)) ** 2)
    vig = 1.0 - np.clip((r - 0.72) / 0.55, 0, 1) * 0.22
    out = np.clip(out * vig[..., None], 0, 1)

    img = Image.fromarray((out * 255).round().astype(np.uint8))
    out_path = Path(args.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    img.save(out_path, quality=90, optimize=True, progressive=True)
    prev = img.resize((w // 2, h // 2), Image.LANCZOS)
    prev.save(out_path.with_name(out_path.stem + "_preview.jpg"), quality=85)
    print(f"[basemap] {args.variant} {w}x{h} -> {out_path} ({out_path.stat().st_size / 1e6:.2f} MB)")


if __name__ == "__main__":
    main()
