#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""把日常片段的固定日记行换成 diary.pick 变体，并给重复触发的片段加 @brief 短版正文。

用法：python tools/apply_daily_variants.py <variants.json>
JSON：{"file": "content/daily/1940_daily.scn",
       "scenes": {"daily_bath": {"briefs": ["…", "…"], "diary": {"linger": ["…", "…"]}}}}
规则：
  - briefs 插在 @text 之前（最后一个头部指令之后），每个一行 @brief "…"
  - diary[选项 id] 替换该选项 @effects 里的 diary.add "…"（没有就追加一行 diary.pick）
  - 变体里不能出现 | 和 "（引号用「」）
"""
import json
import re
import sys


def main() -> int:
    spec = json.load(open(sys.argv[1], encoding="utf-8"))
    path = spec["file"]
    src = open(path, encoding="utf-8").read()
    lines = src.split("\n")
    out = []
    cur = None
    opt = None
    in_effects = False
    replaced = 0
    added = 0
    briefed = 0
    seen_brief = set()
    for raw in lines:
        s = raw.strip()
        if s.startswith("@scene "):
            cur = s.split(None, 1)[1].strip()
            opt = None
            in_effects = False
        elif s.startswith("@option "):
            opt = s.split(None, 1)[1].strip()
            in_effects = False
        elif s == "@effects":
            in_effects = True
        elif s == "@end":
            in_effects = False
        elif s == "@text":
            sc = spec["scenes"].get(cur or "", {})
            for b in sc.get("briefs", []):
                assert "|" not in b and '"' not in b, f"{cur}: brief 里不能有 | 或 \""
                out.append(f'@brief "{b}"')
                briefed += 1
            seen_brief.add(cur)
        if s.startswith("diary.add ") and opt:
            variants = spec["scenes"].get(cur or "", {}).get("diary", {}).get(opt)
            if variants:
                for v in variants:
                    assert "|" not in v and '"' not in v, f"{cur}/{opt}: 变体里不能有 | 或 \""
                out.append('  diary.pick "' + "|".join(variants) + '"')
                replaced += 1
                continue
        out.append(raw)
        if in_effects and opt and s.startswith("diary.add "):
            pass
    # 给没有 diary.add 的选项追加 diary.pick
    text = "\n".join(out)
    for sid, sc in spec["scenes"].items():
        for oid, variants in sc.get("diary", {}).items():
            if not variants:
                continue
            # 找到该选项的 @effects 块
            m = re.search(r"(@option\s+" + re.escape(oid) + r"\b.*?@effects\n)(.*?)(@end)", text, re.S)
            if not m:
                print(f"[warn] 找不到选项 {sid}/{oid}")
                continue
            body = m.group(2)
            if "diary.pick" in body or "diary.add" in body:
                continue
            ins = '  diary.pick "' + "|".join(variants) + '"\n'
            text = text[: m.start(3)] + ins + text[m.start(3):]
            added += 1
    open(path, "w", encoding="utf-8", newline="\n").write(text)
    print(f"[ok] {path}: 替换 {replaced} 条日记，新增 {added} 条日记，插入 {briefed} 条 @brief")
    return 0


if __name__ == "__main__":
    sys.exit(main())
