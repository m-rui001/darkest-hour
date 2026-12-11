#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""1940 战略区地图生成器。

输入 : tools/mapgen/regions_spec.json + tools/mapgen/cache/ne_10m_*.geojson
输出 : assets/map/regions.json / regions_report.txt / preview.png

用法 : python tools/mapgen/build_map.py
"""
from __future__ import annotations

import json
import math
import re
import sys
from pathlib import Path

import geopandas as gpd
import numpy as np
import pyproj
import shapely
from shapely import transform as shp_transform
from shapely.geometry import MultiPoint, Point, Polygon, box, shape
from shapely.ops import unary_union, voronoi_diagram
from shapely.strtree import STRtree

ROOT = Path(__file__).resolve().parents[2]
CACHE = ROOT / "tools" / "mapgen" / "cache"
SPEC_PATH = ROOT / "tools" / "mapgen" / "regions_spec.json"
OUT_DIR = ROOT / "assets" / "map"
OUT_JSON = OUT_DIR / "regions.json"
OUT_REPORT = OUT_DIR / "regions_report.txt"
OUT_PNG = OUT_DIR / "preview.png"

W, H = 3200, 2000
LAT0, LON0 = 50.0, 20.0
LON_MIN, LON_MAX, LAT_MIN, LAT_MAX = -26.0, 72.0, 26.0, 67.0
TOL_M = 1200.0            # 简化容差（米）≈ 1.2km
MIN_ISLAND_KM2 = 60.0     # 小于该面积的岛屿丢弃（保留清单除外）
ADJ_BUF = 1200.0          # 邻接判定缓冲（米），抵消简化造成的缝隙
KEEP_ALL_PARTS = {"mt", "gi", "fo", "gr_dodecanese", "cy"}

APPROX: list[str] = []   # meta.approximations

# ---------------------------------------------------------------- 投影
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


def to_m(geom):
    """经纬度 -> 投影米"""
    return shp_transform(geom, _fwd)


def to_map(xy: np.ndarray) -> np.ndarray:
    """投影米 -> 地图空间（y 向下）"""
    return np.column_stack(
        [(xy[:, 0] - CX0) * SCALE + W / 2, H / 2 - (xy[:, 1] - CY0) * SCALE]
    )


def to_ll(geom):
    """投影米 -> 经纬度"""
    return shp_transform(geom, _inv)


def to_map_geom(geom):
    return shp_transform(geom, to_map)


def m_to_map_xy(x: float, y: float) -> tuple[float, float]:
    return (x - CX0) * SCALE + W / 2, H / 2 - (y - CY0) * SCALE


def lonlat_to_map(lon: float, lat: float) -> tuple[float, float]:
    p = _fwd(np.asarray([[lon, lat]]))[0]
    return m_to_map_xy(p[0], p[1])


MAPBOX = box(LON_MIN, LAT_MIN, LON_MAX, LAT_MAX)


def fix(geom):
    """修复拓扑（简化/裁剪后可能出现自相交）"""
    if geom is None or geom.is_empty:
        return geom
    if not geom.is_valid:
        geom = shapely.make_valid(geom)
    return geom


_QUOTES = str.maketrans({"’": "'", "‘": "'", "`": "'", "´": "'",
                         "–": "-", "—": "-", "−": "-"})


def squash(s) -> str:
    """忽略空格/连字符/撇号的宽松键（Provence-Alpes-Côte d'Azur vs -Côte-d'Azur）"""
    return re.sub(r"[^a-z0-9]", "", norm(s))


def norm(s) -> str:
    s = str(s or "").translate(_QUOTES)
    return re.sub(r"\s+", " ", s).strip().lower()


# ---------------------------------------------------------------- 数据
print("[1/7] 读取 Natural Earth ...", flush=True)
A0 = gpd.read_file(CACHE / "ne_10m_admin_0_countries.geojson")
A1 = gpd.read_file(CACHE / "ne_10m_admin_1_states_provinces.geojson")
OCEAN = gpd.read_file(CACHE / "ne_10m_ocean.geojson")
SPEC = json.loads(SPEC_PATH.read_text(encoding="utf-8"))

A0G: dict[str, any] = {}
A0NAME: dict[str, set[str]] = {}
for _, r in A0.iterrows():
    code = r["ADM0_A3"]
    g = r.geometry
    if g is None or g.is_empty:
        continue
    A0G[code] = g if code not in A0G else unary_union([A0G[code], g])
    A0NAME.setdefault(code, set()).update(
        {norm(r.get("NAME")), norm(r.get("NAME_EN")), norm(r.get("ADMIN")),
         norm(r.get("NAME_LONG")), norm(r.get("FORMAL_EN"))}
    )
A0NAME = {k: {v for v in vs if v} for k, vs in A0NAME.items()}


def country(code: str):
    g = A0G.get(code)
    if g is None:
        APPROX.append(f"admin_0 缺少国家多边形: {code}")
    return g


# admin_1 索引: (adm0_a3, key) -> [row idx]
A1_KEYS: dict[tuple[str, str], list[int]] = {}
A1_GEOM: dict[int, any] = {}
A1_ADM0: dict[int, str] = {}
for i, r in A1.iterrows():
    g = r.geometry
    if g is None or g.is_empty:
        continue
    c = r["adm0_a3"]
    A1_GEOM[i] = g
    A1_ADM0[i] = c
    for k in {norm(r.get("name")), norm(r.get("name_en")), norm(r.get("region"))}:
        if k and k != "none":
            A1_KEYS.setdefault((c, k), []).append(i)
            A1_KEYS.setdefault((c, squash(k)), []).append(i)


def a1_rows(srcs: list[str], key: str) -> list[int]:
    out = []
    for c in srcs:
        out += A1_KEYS.get((c, norm(key)), []) or A1_KEYS.get((c, squash(key)), [])
    return out


# ---------------------------------------------------------------- 规格补丁
# 规格里的 parts 名称与 NE 字段对不上时，用这里覆盖（key 可为 admin_1 的
# name / name_en / region 字段）。英国用 region 字段（NUTS1）。
ALIASES: dict[str, list[str]] = {
    "uk_london": ["greater london"],
    "uk_southeast": ["south east"],
    "uk_southwest": ["south west"],
    "uk_east": ["east"],
    "uk_midlands": ["west midlands", "east midlands"],
    "uk_north": ["north west", "yorkshire and the humber"],
    "uk_northeast": ["north east"],
    "uk_wales": ["east wales", "west wales and the valleys"],
    "uk_scotland": ["eastern", "highlands and islands", "north eastern", "south western"],
    "uk_northern_ireland": ["northern ireland"],
    "nl_west": ["north holland", "south holland", "utrecht", "zeeland",
                "noord-brabant", "flevoland"],
    "nl_east": ["gelderland", "overijssel", "drenthe", "groningen", "friesland", "limburg"],
    "be_flanders": ["west flanders", "east flanders", "antwerp", "limburg",
                    "flemish brabant", "brussels capital"],
    "be_wallonia": ["hainaut", "namur", "luxembourg", "liège", "walloon brabant"],
    "de_silesia": ["lower silesian voivodeship", "opole voivodeship", "silesian voivodeship"],
    "de_wartheland": ["greater poland voivodeship", "pomeranian voivodeship",
                      "west pomeranian voivodeship", "lubusz voivodeship"],
    "pl_gov": ["masovian voivodeship", "lesser poland voivodeship", "łódź voivodeship",
               "lublin voivodeship", "kuyavian-pomeranian voivodeship",
               "świętokrzyskie voivodeship"],
    "pl_east": ["podlaskie voivodeship", "podkarpackie voivodeship",
                "warmian-masurian voivodeship"],
    "ua_west": ["lviv", "volyn", "rivne", "ternopil", "ivano-frankivsk", "zakarpattia",
                "chernivtsi", "khmelnytskyi"],
    "ua_east": ["kyiv", "kharkiv", "dnipropetrovsk", "donetsk", "luhansk", "zaporizhzhia",
                "odessa", "poltava", "chernihiv", "sumy", "crimea", "sevastopol"],
    "es_north": ["galicia", "asturias", "cantabria", "país vasco", "foral de navarra",
                 "castilla y león", "la rioja", "aragón"],
    "es_south": ["andalucía", "extremadura", "murcia", "castilla-la mancha", "madrid"],
    "es_east": ["cataluña", "valenciana", "islas baleares"],
    "it_north": ["piemonte", "lombardia", "veneto", "emilia-romagna", "liguria",
                 "trentino-alto adige", "friuli-venezia giulia", "valle d'aosta"],
    "it_central": ["toscana", "umbria", "marche", "lazio", "abruzzo", "sardegna"],
    "it_south": ["campania", "apulia", "basilicata", "calabria", "sicily", "molise"],
    "gr_north": ["centre macedonia", "east macedonia and thrace", "west macedonia",
                 "epirus", "thessalia", "central greece", "west greece", "mount athos"],
    "gr_south": ["attica", "peloponnese", "crete", "ionian islands", "north aegean"],
    "gr_dodecanese": ["south aegean"],
    "eg_canal": ["north sinai", "south sinai", "suez", "port said", "ismailia"],
    "tr_west": [
        # Marmara
        "edirne", "kırklareli", "tekirdağ", "istanbul", "çanakkale", "kocaeli", "yalova",
        "bursa", "balıkesir", "sakarya", "bilecik",
        # Aegean
        "izmir", "aydın", "muğla", "manisa", "denizli", "kütahya", "uşak", "afyonkarahisar",
        # Central Anatolia
        "ankara", "eskişehir", "çankırı", "kırıkkale", "aksaray", "nevşehir", "yozgat",
        "kırşehir", "karaman", "konya", "sivas", "kayseri", "niğde",
        # Black Sea
        "rize", "trabzon", "giresun", "ordu", "samsun", "sinop", "kastamonu", "bartın",
        "zonguldak", "düzce", "bolu", "tokat", "çorum", "amasya", "gümüşhane", "artvin",
    ],
    "tr_east": [
        # Eastern Anatolia
        "ardahan", "kars", "iğdır", "ağrı", "van", "hakkâri", "şırnak", "erzurum",
        "erzincan", "tunceli", "elazığ", "malatya", "bitlis", "bingöl", "muş",
        # Southeastern Anatolia
        "mardin", "şanlıurfa", "kilis", "gaziantep", "adıyaman", "diyarbakır", "batman", "siirt",
        # Mediterranean
        "hatay", "antalya", "mersin", "adana", "isparta", "burdur", "osmaniye",
        "kahramanmaraş",
    ],
}

SRC_OVERRIDE: dict[str, str] = {
    "yu_north": "SRB,SVN,HRV,BIH",
    "yu_south": "MKD,MNE,KOS",
    "sy": "SYR,LBN",
    "pa": "ISR,JOR,PSX",
    "ua_east": "UKR,RUS",
    "baltic": "LTU,LVA,EST",
}

# 没有被任何 region 认领的 admin_1 单元 -> 归入该国默认 region
LEFTOVER: dict[str, str] = {
    "NLD": "nl_west", "POL": "pl_gov", "UKR": "ua_east", "GRC": "gr_north",
    "ITA": "it_north", "ESP": "es_south", "TUR": "tr_east", "EGY": "eg_nile",
    "BEL": "be_flanders", "DEU": "de_central", "FRA": "fr_west", "GBR": "uk_midlands",
}

DIR_RE = re.compile(
    r"\b(north|south|west|east)\s+of\s+(-?\d+(?:\.\d+)?)\s*([nsew])\b", re.I
)


def clip_dir(geom, direction: str, val: float, hemi: str):
    d = direction.lower()
    if d == "north":
        return geom.intersection(box(LON_MIN - 5, val, LON_MAX + 5, 90))
    if d == "south":
        return geom.intersection(box(LON_MIN - 5, -90, LON_MAX + 5, val))
    if d == "west":
        return geom.intersection(box(-180, -90, val, 90))
    return geom.intersection(box(val, -90, 180, 90))


# ---------------------------------------------------------------- 构建 region
print("[2/7] 合并 admin_1 单元 ...", flush=True)
claimed: set[int] = set()
pending_leftover: dict[str, list] = {}


def union_all(geoms):
    geoms = [g for g in geoms if g is not None and not g.is_empty]
    if not geoms:
        return None
    return unary_union(geoms)


def build_generic(reg: dict):
    rid = reg["id"]
    srcs = [s.strip() for s in SRC_OVERRIDE.get(rid, reg["src"]).split(",") if s.strip()]
    keys = ALIASES.get(rid)
    parts = keys if keys is not None else reg.get("parts", [])
    geoms, missing = [], []
    for part in parts:
        m = DIR_RE.search(part)
        if m:  # "Norway south of 62N" 之类：按经纬度切国家多边形
            base = union_all([country(c) for c in srcs])
            if base is None:
                missing.append(part)
                continue
            geoms.append(clip_dir(base, m.group(1), float(m.group(2)), m.group(3)))
            continue
        # 国家级：part 就是国家名 -> 直接用 admin_0 多边形
        hits = [c for c in srcs if norm(part) in A0NAME.get(c, set())]
        if hits:
            geoms += [country(c) for c in hits]
            continue
        rows = a1_rows(srcs, part)
        if rows:
            claimed.update(rows)
            geoms += [A1_GEOM[i] for i in rows]
            continue
        missing.append(part)
    g = union_all(geoms)
    if g is None:  # 退回该国 polygon
        base = union_all([country(c) for c in srcs])
        if base is not None:
            g = base
            APPROX.append(f"{rid}: parts 全部未匹配（{', '.join(parts)}），退回国家多边形 {srcs}")
    elif missing:
        APPROX.append(f"{rid}: 未匹配的 parts {', '.join(missing)}（已用其余单元近似）")
    return g


def build_sudeten_bohemia(reg: dict, all_geom: dict):
    """捷克整体按“距德奥边境 30km 缓冲”切分；失败则各取一半。"""
    cz = country("CZE")
    if cz is None:
        return None
    cz = cz.intersection(MAPBOX)
    de = country("DEU")
    at = country("AUT")
    strip = None
    if de is not None and at is not None:
        czm = to_m(cz)
        border = czm.boundary.intersection(unary_union([to_m(de), to_m(at)]).buffer(1500))
        if not border.is_empty:
            strip = czm.intersection(border.buffer(30000))
            if strip.is_empty or strip.area < 1e8:
                strip = None
    if strip is None:
        APPROX.append(f"{reg['id']}: 30km 边境缓冲切分失败，按纬度各取一半")
        minx, miny, maxx, maxy = cz.bounds
        mid = (miny + maxy) / 2
        return cz.intersection(box(minx - 1, miny - 1, maxx + 1, mid)) if reg["id"] == "de_sudeten" \
            else cz.intersection(box(minx - 1, mid, maxx + 1, maxy + 1))
    APPROX.append(f"{reg['id']}: 由捷克整体按距德/奥边境 30km 缓冲切分（近似）")
    return to_ll(strip if reg["id"] == "de_sudeten" else to_m(cz).difference(strip))


def build_regions():
    out: dict[str, any] = {}
    raw: dict[str, dict] = {r["id"]: r for r in SPEC["regions"]}

    # 先跑通用规则
    for reg in SPEC["regions"]:
        if "bounds" in reg:
            base = union_all([country(code) for code in reg["src"].split(",")])
            out[reg["id"]] = base.intersection(box(*reg["bounds"]))
        else:
            out[reg["id"]] = build_generic(reg)

    partitions = [out[reg["id"]] for reg in SPEC["regions"] if reg["id"].startswith("su_") and "bounds" in reg]
    out["su_russia"] = out["su_russia"].difference(union_all(partitions))
    for rid in ("su_caucasus", "su_russia"):
        out[rid] = out[rid].difference(out["ua_east"])
    out["su_russia"] = out["su_russia"].difference(out["de_east_prussia"])

    # 剩余 admin_1 单元归入默认 region
    for i, c in A1_ADM0.items():
        if i in claimed or c not in LEFTOVER:
            continue
        rid = LEFTOVER[c]
        if rid in out:
            out[rid] = union_all([out[rid], A1_GEOM[i]])

    # 捷克
    for rid in ("de_sudeten", "de_bohemia"):
        out[rid] = build_sudeten_bohemia(raw[rid], out)
    # 埃及：尼罗河 = 28N 以北 - 运河区
    eg = country("EGY")
    if eg is not None:
        canal = out.get("eg_canal")
        north = eg.intersection(box(LON_MIN - 5, 28.0, LON_MAX + 5, 90)).intersection(MAPBOX)
        out["eg_nile"] = north.difference(canal) if canal is not None and not canal.is_empty else north
        south = eg.intersection(box(LON_MIN - 5, -90.0, LON_MAX + 5, 28.0)).intersection(MAPBOX)
        out["eg_south"] = south
    # 波罗的海三国
    out["baltic"] = union_all([country(c) for c in ("LTU", "LVA", "EST")])
    # 塞浦路斯：NE 把北塞（TRNC）单独列为 CYN，1940 年应属英国
    out["cy"] = union_all([country(c) for c in ("CYP", "CYN")])
    if out["cy"] is not None:
        APPROX.append("cy: 由 admin_0 的 CYP + CYN（北塞浦路斯）合并而成")

    # 去重（de_sudeten 与 de_bohemia 互斥，运河区与尼罗河互斥）
    return out


RAW = build_regions()

# ---------------------------------------------------------------- 裁剪/投影/简化
print("[3/7] 投影 + 简化 ...", flush=True)


def clean_parts(geom_m, rid: str):
    """丢弃 <60km² 的小岛（保留清单除外）"""
    if geom_m is None or geom_m.is_empty:
        return None
    polys = [geom_m] if geom_m.geom_type == "Polygon" else getattr(geom_m, "geoms", [])
    keep = []
    for p in polys:
        if p.geom_type != "Polygon":
            continue
        if rid in KEEP_ALL_PARTS or p.area >= MIN_ISLAND_KM2 * 1e6:
            keep.append(p)
    if not keep:
        return None
    return unary_union(keep)


REG_M: dict[str, any] = {}
REG_MAP: dict[str, any] = {}
for reg in SPEC["regions"]:
    rid = reg["id"]
    g = RAW.get(rid)
    if g is None or g.is_empty:
        APPROX.append(f"{rid}: 几何为空（严重）")
        continue
    g = g.intersection(MAPBOX)
    if g.is_empty:
        APPROX.append(f"{rid}: 裁剪到地图范围后为空（严重）")
        continue
    gm = clean_parts(fix(to_m(g.segmentize(0.15) if rid.startswith("su_") else g)), rid)
    if gm is None:
        APPROX.append(f"{rid}: 过滤小岛后为空（严重）")
        continue
    gm = fix(gm.simplify(TOL_M, preserve_topology=True))
    if gm.is_empty:
        APPROX.append(f"{rid}: 简化后为空（严重）")
        continue
    REG_M[rid] = gm
    REG_MAP[rid] = to_map_geom(gm)

print(f"    有效 region: {len(REG_M)}/{len(SPEC['regions'])}", flush=True)
print("    缺失:", [r["id"] for r in SPEC["regions"] if r["id"] not in REG_M], flush=True)


# ---------------------------------------------------------------- 海区
print("[4/7] 海区 Voronoi 划分 ...", flush=True)
SEA_CENTERS = {   # (lon, lat) —— 最近中心划分，中心点位置直接决定海区范围
    "sea_channel": (-0.5, 50.2), "sea_north_sea": (2.0, 55.0),
    "sea_norwegian": (2.0, 65.0), "sea_arctic": (30.0, 74.0),
    "sea_atlantic_north": (-10.0, 53.0), "sea_atlantic_west": (-24.0, 46.0),
    "sea_atlantic_south": (-20.0, 33.0), "sea_baltic": (19.0, 57.5),
    "sea_med_west": (3.0, 38.0), "sea_med_central": (12.0, 39.8),
    "sea_med_east": (27.0, 34.5), "sea_adriatic": (16.5, 43.8),
    "sea_aegean": (25.2, 38.5), "sea_black": (34.5, 43.5),
    "sea_red": (36.0, 25.0), "sea_indian_north": (62.0, 15.0),
    "sea_indian_bay": (88.0, 15.0), "sea_pacific_north": (-170.0, 40.0),
    "sea_pacific_south": (-140.0, -20.0), "sea_south_china": (114.0, 14.0),
    "sea_caribbean": (-75.0, 15.0),
}

ocean_ll = OCEAN.geometry.iloc[0]
ocean_ll = ocean_ll.intersection(MAPBOX)
# 里海不是海区（NE 的 ocean 含里海），剔除
caspian = box(46.0, 36.0, 56.0, 48.0)
ocean_ll = ocean_ll.difference(caspian)
ocean_m = fix(to_m(ocean_ll).simplify(TOL_M, preserve_topology=True))

pts, ids = [], []
for z in SPEC["sea_zones"]:
    lon, lat = SEA_CENTERS[z["id"]]
    x, y = lonlat_to_map(lon, lat)
    pts.append(Point(min(max(x, -5000), W + 5000), min(max(y, -5000), H + 5000)))
    ids.append(z["id"])
cells = voronoi_diagram(MultiPoint(pts), envelope=box(-6000, -6000, W + 6000, H + 6000))
# voronoi_diagram 不保证顺序 -> 用最近中心匹配
cell_of = {}
for c in cells.geoms:  # Voronoi 单元必然包含其生成点
    for k, pt in enumerate(pts):
        if c.contains(pt):
            cell_of[ids[k]] = c
            break

SEA_MAP: dict[str, any] = {}
SEA_M: dict[str, any] = {}
inv_tf = pyproj.Transformer.from_crs(CRS_LCC, "EPSG:4326", always_xy=True)
for z in SPEC["sea_zones"]:
    zid = z["id"]
    cell = cell_of.get(zid)
    poly = None
    if cell is not None:
        cell_m = shp_transform(cell, lambda xy: np.column_stack(
            [(xy[:, 0] - W / 2) / SCALE + CX0, (H / 2 - xy[:, 1]) / SCALE + CY0]))
        inter = fix(ocean_m.intersection(cell_m))
        if not inter.is_empty and inter.area > 1e9:
            inter = clean_parts(inter, "sea")
            if inter is not None and not inter.is_empty:
                poly = to_map_geom(inter)
    if poly is None:
        # 地图范围外的海区：给一个贴边的小占位多边形，保证 schema 非空
        x, y = lonlat_to_map(*SEA_CENTERS[zid])
        x = min(max(x, 6.0), W - 6.0)
        y = min(max(y, 6.0), H - 6.0)
        poly = box(x - 6, y - 6, x + 6, y + 6)
        APPROX.append(f"{zid}: 位于地图范围外，poly 为贴边占位方块")
    SEA_MAP[zid] = poly
    SEA_M[zid] = shp_transform(poly, lambda xy: np.column_stack(
        [(xy[:, 0] - W / 2) / SCALE + CX0, (H / 2 - xy[:, 1]) / SCALE + CY0]))


# ---------------------------------------------------------------- 几何工具
def rings_of(geom) -> list[list[list[float]]]:
    polys = list(geom.geoms) if geom.geom_type.startswith("Multi") else [geom]
    out = []
    for p in polys:
        if p.geom_type != "Polygon" or p.is_empty or p.area < 0.3:
            continue
        c = np.round(np.asarray(p.exterior.coords), 1)
        keep = np.ones(len(c), bool)
        keep[1:] = np.any(np.diff(c, axis=0) != 0, axis=1)
        c = c[keep]
        if len(c) < 4:
            continue
        out.append([[int(v) if float(v).is_integer() else float(v) for v in pt] for pt in c])
    return out


def centroid_xy(geom) -> tuple[float, float]:
    polys = list(geom.geoms) if geom.geom_type.startswith("Multi") else [geom]
    polys = [p for p in polys if p.geom_type == "Polygon"] or polys
    big = max(polys, key=lambda p: p.area)
    c = big.centroid
    if not big.contains(c):
        c = big.representative_point()
    return round(c.x, 1), round(c.y, 1)


def num(v):
    v = round(float(v), 1)
    return int(v) if v.is_integer() else v


# ---------------------------------------------------------------- 邻居
print("[5/7] 邻接 + 城市 + 标签 ...", flush=True)
rids = list(REG_M)
buf = {r: REG_M[r].buffer(ADJ_BUF) for r in rids}
tree = STRtree([buf[r] for r in rids])
nb: dict[str, set[str]] = {r: set() for r in rids}
for i, r in enumerate(rids):
    for j in tree.query(buf[r]):
        if j <= i:
            continue
        o = rids[j]
        if buf[r].intersects(buf[o]):
            nb[r].add(o)
            nb[o].add(r)

sea_ids = list(SEA_M)
sea_tree = STRtree([SEA_M[s].buffer(600) for s in sea_ids])
sea_nb: dict[str, set[str]] = {s: set() for s in sea_ids}
for r in rids:
    for j in sea_tree.query(buf[r]):
        s = sea_ids[j]
        if buf[r].intersects(SEA_M[s].buffer(600)):
            nb[r].add(s)
            sea_nb[s].add(r)

# ---------------------------------------------------------------- 城市
# (id, 中文名, lon, lat, kind)
CITIES = [
    ("london", "伦敦", -0.128, 51.507, "capital"),
    ("paris", "巴黎", 2.352, 48.857, "capital"),
    ("berlin", "柏林", 13.405, 52.520, "capital"),
    ("rome", "罗马", 12.496, 41.903, "capital"),
    ("liverpool", "利物浦", -2.991, 53.408, "port"),
    ("glasgow", "格拉斯哥", -4.251, 55.864, "port"),
    ("newcastle", "纽卡斯尔", -1.617, 54.978, "port"),
    ("portsmouth", "朴茨茅斯", -1.088, 50.805, "port"),
    ("plymouth", "普利茅斯", -4.142, 50.376, "port"),
    ("dover", "多佛", 1.313, 51.128, "port"),
    ("calais", "加来", 1.858, 50.951, "port"),
    ("dunkirk", "敦刻尔克", 2.376, 51.035, "port"),
    ("le_havre", "勒阿弗尔", 0.108, 49.494, "port"),
    ("cherbourg", "瑟堡", -1.620, 49.633, "port"),
    ("brest", "布雷斯特", -4.486, 48.390, "port"),
    ("bordeaux", "波尔多", -0.579, 44.838, "port"),
    ("marseille", "马赛", 5.369, 43.296, "port"),
    ("toulon", "土伦", 5.928, 43.124, "port"),
    ("amsterdam", "阿姆斯特丹", 4.900, 52.378, "capital"),
    ("rotterdam", "鹿特丹", 4.478, 51.924, "port"),
    ("antwerp", "安特卫普", 4.400, 51.219, "port"),
    ("brussels", "布鲁塞尔", 4.351, 50.850, "capital"),
    ("hamburg", "汉堡", 9.993, 53.551, "port"),
    ("bremen", "不来梅", 8.802, 53.079, "port"),
    ("kiel", "基尔", 10.123, 54.322, "port"),
    ("cologne", "科隆", 6.960, 50.938, "city"),
    ("essen", "埃森", 7.012, 51.456, "city"),
    ("frankfurt", "法兰克福", 8.682, 50.110, "city"),
    ("munich", "慕尼黑", 11.582, 48.135, "city"),
    ("vienna", "维也纳", 16.373, 48.208, "capital"),
    ("prague", "布拉格", 14.420, 50.088, "capital"),
    ("warsaw", "华沙", 21.012, 52.230, "capital"),
    ("leningrad", "列宁格勒", 30.316, 59.934, "capital"),
    ("moscow", "莫斯科", 37.617, 55.756, "capital"),
    ("smolensk", "斯摩棱斯克", 32.045, 54.782, "city"),
    ("stalingrad", "斯大林格勒", 44.514, 48.708, "city"),
    ("saratov", "萨拉托夫", 46.034, 51.533, "city"),
    ("rostov", "顿河畔罗斯托夫", 39.701, 47.235, "city"),
    ("baku", "巴库", 49.868, 40.409, "port"),
    ("sverdlovsk", "斯维尔德洛夫斯克", 60.605, 56.838, "city"),
    ("chelyabinsk", "车里雅宾斯克", 61.402, 55.160, "city"),
    ("kiev", "基辅", 30.523, 50.450, "capital"),
    ("odessa", "敖德萨", 30.723, 46.483, "port"),
    ("sevastopol", "塞瓦斯托波尔", 33.525, 44.616, "port"),
    ("madrid", "马德里", -3.703, 40.417, "capital"),
    ("barcelona", "巴塞罗那", 2.173, 41.385, "port"),
    ("lisbon", "里斯本", -9.139, 38.722, "capital"),
    ("gibraltar", "直布罗陀", -5.354, 36.141, "port"),
    ("malta", "马耳他", 14.514, 35.899, "port"),
    ("alexandria", "亚历山大", 29.919, 31.200, "port"),
    ("cairo", "开罗", 31.236, 30.044, "capital"),
    ("port_said", "塞得港", 32.302, 31.256, "port"),
    ("suez", "苏伊士", 32.550, 29.967, "port"),
    ("tobruk", "图卜鲁格", 23.962, 32.084, "port"),
    ("benghazi", "班加西", 20.068, 32.116, "port"),
    ("tripoli", "的黎波里", 13.191, 32.888, "port"),
    ("tunis", "突尼斯", 10.182, 36.807, "capital"),
    ("algiers", "阿尔及尔", 3.059, 36.753, "port"),
    ("oran", "奥兰", -0.641, 35.697, "port"),
    ("casablanca", "卡萨布兰卡", -7.590, 33.573, "port"),
    ("istanbul", "伊斯坦布尔", 28.979, 41.008, "capital"),
    ("athens", "雅典", 23.727, 37.984, "capital"),
    ("piraeus", "比雷埃夫斯", 23.645, 37.943, "port"),
    ("belgrade", "贝尔格莱德", 20.457, 44.787, "capital"),
    ("bucharest", "布加勒斯特", 26.103, 44.427, "capital"),
    ("sofia", "索非亚", 23.321, 42.698, "capital"),
    ("budapest", "布达佩斯", 19.040, 47.498, "capital"),
    ("oslo", "奥斯陆", 10.752, 59.913, "capital"),
    ("narvik", "纳尔维克", 17.427, 68.438, "port"),
    ("bergen", "卑尔根", 5.322, 60.391, "port"),
    ("copenhagen", "哥本哈根", 12.568, 55.676, "capital"),
    ("stockholm", "斯德哥尔摩", 18.069, 59.329, "capital"),
    ("helsinki", "赫尔辛基", 24.938, 60.170, "capital"),
    ("reykjavik", "雷克雅未克", -21.942, 64.147, "capital"),
    ("torshavn", "托尔斯港", -6.772, 62.008, "port"),
    ("dublin", "都柏林", -6.260, 53.350, "capital"),
    ("belfast", "贝尔法斯特", -5.930, 54.597, "port"),
    ("washington", "华盛顿", -77.036, 38.897, "capital"),
    ("new_york", "纽约", -74.006, 40.713, "port"),
    ("norfolk", "诺福克", -76.290, 36.850, "port"),
]

cities = []
region_tree = STRtree([REG_MAP[r] for r in rids])
CITY_TOL_PX = 4.0   # 沿海城市常落在简化后的岸线外，允许 4px(≈11km) 容差
for cid, zh, lon, lat, kind in CITIES:
    inside = LON_MIN <= lon <= LON_MAX and LAT_MIN <= lat <= LAT_MAX
    if not inside:  # 地图外：按经纬度贴边后投影（LCC 远处会翘到画面角落）
        kind = "approx"
        lon = min(max(lon, LON_MIN + 0.15), LON_MAX - 0.15)
        lat = min(max(lat, LAT_MIN + 0.15), LAT_MAX - 0.15)
        APPROX.append(f"city {cid}: 位于地图范围外，按经纬度贴边近似")
    x, y = lonlat_to_map(lon, lat)
    hit = None
    p = Point(x, y)
    for j in region_tree.query(p.buffer(CITY_TOL_PX)):
        if REG_MAP[rids[j]].intersects(p.buffer(CITY_TOL_PX)):
            hit = rids[j]
            break
    if inside and hit is None:
        APPROX.append(f"city {cid}: 不在任何 region 内（规格未覆盖该地区）")
    cities.append({"id": cid, "name": zh, "x": num(x), "y": num(y), "kind": kind})

# ---------------------------------------------------------------- 标签
LABELS = [
    ("不列颠", -2.0, 53.6, 30, -8),
    ("法兰西", 2.5, 46.8, 32, 0),
    ("德意志", 10.5, 51.3, 30, 0),
    ("意大利", 12.8, 43.4, 26, -45),
    ("西班牙", -4.0, 40.0, 28, 0),
    ("斯堪的纳维亚", 15.0, 63.5, 26, -25),
    ("苏联", 34.0, 54.5, 34, 0),
    ("巴尔干", 21.5, 43.6, 24, 0),
    ("小亚细亚", 33.0, 39.0, 24, 0),
    ("北非", 10.0, 33.5, 30, 0),
]
labels = []
for text, lon, lat, size, angle in LABELS:
    x, y = lonlat_to_map(lon, lat)
    labels.append({"text": text, "x": num(x), "y": num(y), "size": size, "angle": angle})

# ---------------------------------------------------------------- 输出
print("[6/7] 写 regions.json ...", flush=True)
regions_out = []
for reg in SPEC["regions"]:
    rid = reg["id"]
    if rid not in REG_MAP:
        continue
    cx, cy = centroid_xy(REG_MAP[rid])
    regions_out.append({
        "id": rid, "name": reg["zh"], "name_en": reg["en"],
        "owner": reg["owner"], "controller": reg["controller"],
        "terrain": reg["terrain"], "vp": reg["vp"], "port": reg["port"],
        "airbase": reg["airbase"], "fort": reg["fort"], "infra": reg["infra"],
        "cx": num(cx), "cy": num(cy),
        "poly": rings_of(REG_MAP[rid]),
        "neighbors": sorted(nb[rid]),
    })

sea_out = []
for z in SPEC["sea_zones"]:
    zid = z["id"]
    cx, cy = centroid_xy(SEA_MAP[zid])
    sea_out.append({
        "id": zid, "name": z["zh"], "cx": num(cx), "cy": num(cy),
        "poly": rings_of(SEA_MAP[zid]), "neighbors": sorted(sea_nb[zid]),
    })

meta = {
    "width": W, "height": H, "projection": "lambert_conformal_conic",
    "lat0": LAT0, "lon0": LON0, "approximations": APPROX,
}
doc = {"meta": meta, "regions": regions_out, "sea_zones": sea_out,
       "cities": cities, "labels": labels}
OUT_DIR.mkdir(parents=True, exist_ok=True)
txt = json.dumps(doc, ensure_ascii=False, separators=(",", ":"))
OUT_JSON.write_text(txt, encoding="utf-8")
size_kb = OUT_JSON.stat().st_size / 1024
print(f"    regions.json: {size_kb:.1f} KB", flush=True)

# ---------------------------------------------------------------- 校验 + 报告
print("[7/7] 校验 + 报告 + 预览 ...", flush=True)
errs, warns = [], []
ids = [r["id"] for r in regions_out]
if len(ids) != len(set(ids)):
    errs.append("region id 重复")
missing = [r["id"] for r in SPEC["regions"] if r["id"] not in ids]
if missing:
    errs.append(f"缺失 region: {missing}")
for r in regions_out:
    if not r["poly"]:
        errs.append(f"{r['id']}: 空多边形")
    for n in r["neighbors"]:
        if n not in ids and n not in sea_ids:
            errs.append(f"{r['id']}: 未知邻居 {n}")
for z in sea_out:
    if not z["poly"]:
        errs.append(f"{z['id']}: 空多边形")
if size_kb > 4096:
    errs.append(f"文件过大: {size_kb:.0f} KB > 4MB")
for c in cities:
    if not (0 <= c["x"] <= W and 0 <= c["y"] <= H):
        errs.append(f"city {c['id']} 越界")

# 显著重叠（投影米空间）
overlaps = []
rtree = STRtree([REG_M[r] for r in rids])
for i, r in enumerate(rids):
    for j in rtree.query(REG_M[r]):
        if j <= i:
            continue
        o = rids[j]
        a = REG_M[r].intersection(REG_M[o]).area / 1e6
        small = min(REG_M[r].area, REG_M[o].area) / 1e6
        if small > 0 and a / small > 0.01:
            overlaps.append((r, o, a, a / small))

lines = []
lines.append("regions.json 校验报告")
lines.append("=" * 60)
lines.append(f"region 数: {len(regions_out)} / 规格 {len(SPEC['regions'])}")
lines.append(f"海区数  : {len(sea_out)} / 规格 {len(SPEC['sea_zones'])}")
lines.append(f"城市数  : {len(cities)}    标签数: {len(labels)}")
lines.append(f"文件大小: {size_kb:.1f} KB")
lines.append(f"投影    : LCC lat0={LAT0} lon0={LON0}, 地图 {W}x{H}, "
             f"覆盖 lon {LON_MIN}..{LON_MAX} lat {LAT_MIN}..{LAT_MAX}")
lines.append(f"比例尺  : {1 / SCALE / 1000:.3f} km/px   简化容差 {TOL_M / 1000:.1f} km")
lines.append("")
lines.append(f"错误 ({len(errs)}):")
lines += [f"  - {e}" for e in errs] or ["  (无)"]
lines.append("")
lines.append(f"显著重叠 (>1% 较小区域面积, {len(overlaps)}):")
lines += [f"  - {a} x {b}: {ar:.0f} km² ({p * 100:.1f}%)" for a, b, ar, p in overlaps] or ["  (无)"]
lines.append("")
lines.append("逐区明细:")
lines.append(f"{'id':22s} {'owner':6s} {'面积km²':>10s} {'环数':>4s} {'邻居':>4s}  邻居列表")
for r in regions_out:
    gm = REG_M[r["id"]]
    area = gm.area / 1e6
    lines.append(f"{r['id']:22s} {r['owner']:6s} {area:10.0f} {len(r['poly']):4d} "
                 f"{len(r['neighbors']):4d}  {','.join(r['neighbors'])}")
lines.append("")
lines.append("海区明细:")
lines.append(f"{'id':22s} {'面积km²':>10s} {'环数':>4s} {'沿海region':>10s}")
for z in sea_out:
    area = SEA_M[z["id"]].area / 1e6
    lines.append(f"{z['id']:22s} {area:10.0f} {len(z['poly']):4d} {len(z['neighbors']):10d}")
lines.append("")
lines.append("说明:")
lines.append("  * poly 为“环数组”：poly[i] 是一条闭合外环 [[x,y],...]（多岛/多块区域有多个环，")
lines.append("    不含内环/孔洞）。单块区域也是 poly=[ring]，前端遍历 poly 逐环绘制即可。")
lines.append("  * neighbors 已包含陆上相邻 region 与接触的海区 id（对称）。")
lines.append("  * 规格未覆盖的陆地（苏联本土、斯洛伐克、丹麦海峡对岸等）在 regions.json 中没有对象。")
lines.append("")
lines.append(f"近似记录 ({len(APPROX)}):")
lines += [f"  - {a}" for a in APPROX]
OUT_REPORT.write_text("\n".join(lines) + "\n", encoding="utf-8")
print("\n".join(lines[:40]))

# ---------------------------------------------------------------- 预览
try:
    from PIL import Image, ImageDraw, ImageFont

    COLORS = {
        "GBR": (244, 160, 190), "GER": (140, 160, 140), "FRA": (90, 130, 210),
        "ITA": (90, 170, 90), "SOV": (150, 30, 40), "USA": (160, 200, 235),
    }
    BEIGE = (225, 215, 185)
    img = Image.new("RGB", (W, H), (120, 165, 205))
    d = ImageDraw.Draw(img)
    for z in sea_out:
        for ring in z["poly"]:
            d.polygon([tuple(p) for p in ring], fill=(150, 190, 225), outline=(95, 135, 180))
    # 规格未覆盖的陆地（苏联本土等）画成浅灰，便于识别空白
    for code, g in A0G.items():
        gg = g.intersection(MAPBOX)
        if gg.is_empty:
            continue
        for ring in rings_of(to_map_geom(fix(to_m(gg).simplify(4000, preserve_topology=True)))):
            d.polygon([tuple(q) for q in ring], fill=(205, 205, 200))
    for r in regions_out:
        col = COLORS.get(r["owner"], BEIGE)
        for ring in r["poly"]:
            d.polygon([tuple(p) for p in ring], fill=col, outline=(40, 40, 40))
    font_path = None
    for fp in (r"C:\Windows\Fonts\msyh.ttc", r"C:\Windows\Fonts\simhei.ttf",
               r"C:\Windows\Fonts\simsun.ttc"):
        if Path(fp).exists():
            font_path = fp
            break
    f_small = ImageFont.truetype(font_path, 13) if font_path else ImageFont.load_default()
    for c in cities:
        x, y = c["x"], c["y"]
        col = (20, 20, 20) if c["kind"] != "approx" else (200, 60, 60)
        d.ellipse([x - 3, y - 3, x + 3, y + 3], fill=col)
        d.text((x + 5, y - 7), c["name"], fill=(10, 10, 10), font=f_small)
    for lb in labels:
        f = ImageFont.truetype(font_path, lb["size"]) if font_path else ImageFont.load_default()
        d.text((lb["x"], lb["y"]), lb["text"], fill=(30, 30, 60), font=f, anchor="mm")
    img.save(OUT_PNG)
    print(f"preview: {OUT_PNG}")
except Exception as e:  # pragma: no cover
    print(f"预览生成失败: {e}", file=sys.stderr)

print("DONE")
