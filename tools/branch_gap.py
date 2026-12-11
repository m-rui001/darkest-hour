#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""分支对话缺口报告：找出"剧本设置了、却没有任何场景读它"的 flag（玩家做了决定但没有回响）。

用法 : python tools/branch_gap.py [--out docs/17_分支对话缺口.md]
输出 : Markdown 报告（按主题分组）+ 终端摘要
"""
from __future__ import annotations

import argparse
import collections
import io
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

THEMES: list[tuple[str, list[str]]] = [
    ("人事与将领", ["dowding", "park", "wavell", "auchinleck", "montgomery", "alexander", "reith", "harris", "torch",
                "sack", "kept", "promoted", "dismissed", "commander", "airborne", "chiefs"]),
    ("战略与战役", ["bombing", "sealion", "crete", "greece", "singapore", "java", "guadalcanal", "pacific", "overlord",
                "second_front", "balkans", "husky", "salerno", "anzio", "dodecanese", "berlin", "nuremberg", "dresden",
                "schweinfurt", "ploesti", "dams", "tube_alloys", "quebec", "atomic", "tarawa", "arakan", "chindit",
                "burma", "cairo", "kursk", "stalingrad", "uranus", "alamein", "tobruk", "gazala", "crusader", "compass",
                "madagascar", "iran", "iraq", "syria", "v_campaign", "naples", "rome", "cassino", "gomorrah", "leors",
                "leros", "dieppe", "st_nazaire", "channel_dash", "bismarck", "uboat", "escort", "convoy", "pq"]),
    ("外交", ["moscow", "molotov", "roosevelt", "atlantic_charter", "ultra", "mers", "de_gaulle", "gaulle", "giraud",
            "darlan", "eire", "quit_india", "india", "yugoslav", "wilhelmina", "badoglio", "mussolini", "italy",
            "french", "petain", "reynaud", "bordeaux", "leopold", "belgian", "dutch", "med_", "iran", "iraq"]),
    ("内政与社会", ["beveridge", "detention", "national_service", "imperial", "labour", "union", "soe", "reith",
                "direction_of_labour", "percentages", "unconditional", "force_z", "conscription", "ration"]),
    ("个人与家庭", ["christmas", "year_end", "st_pauls", "blitz", "east_end", "coast_visit", "athens", "marrakech",
                "prologue", "barbiturate", "amphetamine", "rest_ordered", "promise_to_moran", "moran", "red_box"]),
    ("结局与元", ["resigned", "halifax_pm", "peace", "stayed_until_polls", "election", "churchill_out", "surrender"]),
]


def theme_of(name: str) -> str:
    for zh, keys in THEMES:
        for k in keys:
            if k in name:
                return zh
    return "其他"


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=str(ROOT / "docs" / "17_分支对话缺口.md"))
    args = ap.parse_args()

    set_flags: collections.Counter[str] = collections.Counter()
    used: collections.Counter[str] = collections.Counter()
    for p in sorted(ROOT.glob("content/**/*.scn")):
        s = io.open(p, encoding="utf-8").read()
        for m in re.finditer(r"^\s*flag\.([a-z0-9_]+)\s*=", s, re.M):
            set_flags[m.group(1)] += 1
        for m in re.finditer(r"@when([^\n]*)", s):
            for f in re.findall(r"flag\.([a-z0-9_]+)", m.group(1)):
                used[f] += 1
        for m in re.finditer(r"\{flag:([a-z0-9_]+)\}", s):
            used[m.group(1)] += 1

    gaps = [(f, n) for f, n in set_flags.items() if used.get(f, 0) == 0]
    thin = [(f, n) for f, n in set_flags.items() if used.get(f, 0) == 1]
    by_theme: dict[str, list[tuple[str, int]]] = collections.defaultdict(list)
    for f, n in gaps:
        by_theme[theme_of(f)].append((f, n))

    lines: list[str] = []
    lines.append("# 17 分支对话缺口")
    lines.append("")
    lines.append("> 由 `python tools/branch_gap.py` 生成。**" + str(len(gaps)) + "** 个 flag 被剧本设置过，却没有任何场景读它——")
    lines.append("> 也就是玩家做了决定，但没有任何后续对话。已补的分支回响见 `content/scenes/echo/`。")
    lines.append("")
    lines.append(f"- 被设置的 flag 总数：{len(set_flags)}")
    lines.append(f"- 完全没有后续对话：{len(gaps)}")
    lines.append(f"- 只有 1 个场景读到：{len(thin)}")
    lines.append("")
    for zh, _ in THEMES + [("其他", [])]:
        rows = sorted(by_theme.get(zh, []), key=lambda x: -x[1])
        if not rows:
            continue
        lines.append(f"## {zh}（{len(rows)}）")
        lines.append("")
        lines.append("| flag | 被设置次数 |")
        lines.append("|---|---|")
        for f, n in rows:
            lines.append(f"| `{f}` | {n} |")
        lines.append("")
    Path(args.out).write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"[branch_gap] {len(set_flags)} 个 flag，{len(gaps)} 个没有后续对话，{len(thin)} 个只有一处 -> {args.out}")


if __name__ == "__main__":
    main()
