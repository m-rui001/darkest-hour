#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""文风硬规则扫描：伪警句与对仗套式（"A 不会说谎，也不会安慰你"这一类）。

这类句子的特征：两个否定并列、或者"A 是 B，不是 C"、或者把抽象名词（表、纸、
数字、时间、历史、战争）当主语给它安上人的动作。读起来像格言，其实没有信息。

规则分三档：
  [A] 双重否定并列      不会…也不会 / 不…也不 / 既不…也不 / 不是…也不是 / 没有…也没有
  [B] 对仗反转          不是…是… / 不是…而是… / 与其…不如… / 不在于…而在于… / 是…不是…
  [C] 抽象主语拟人      表/纸/数字/时间/历史/战争/命运 + 不会/不能/不会记得/不会等你…
  [D] 口癖"账"          算账/这笔账/旧账/账面/账本/账单/生死账……一律改成代价、得失、数字、清单、记录

用法:
  python tools/style_lint.py                # 全部 .scn
  python tools/style_lint.py --fix-report   # 额外输出逐条待改清单到 tools/_style_hits.txt
退出码：有命中时为 1（可作回归门禁）。
"""
import glob
import io
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# [A] 双重否定并列：两个否定成分并列成对
RE_DOUBLE_NEG = [
    re.compile(r"不会[^，。；]{0,14}也不会"),
    re.compile(r"既不[^，。；]{0,14}也不"),
    re.compile(r"不是[^，。；]{0,14}也不是"),
    re.compile(r"没有[^，。；]{0,14}也没有"),
    re.compile(r"(?<!不)不[^，。；、]{0,10}，也不[^，。；]{0,10}"),
]

# [B] 对仗反转
RE_ANTITHESIS = [
    re.compile(r"不是[^，。；]{0,20}，而是"),
    re.compile(r"不是[^，。；]{0,20}，是"),
    re.compile(r"与其[^，。；]{0,20}不如"),
    re.compile(r"不在于[^，。；]{0,20}而在于"),
    re.compile(r"[^，。；]{0,12}是[^，。；]{0,14}，不是"),
]

# [C] 抽象主语 + 拟人动作
ABSTRACT = "表|纸|数字|时间|历史|战争|命运|地图|电报|雨|钟|夜|海|雾|雪|墙|门|窗"
RE_PERSONIFY = [
    re.compile(r"(?:" + ABSTRACT + r")[^，。；]{0,6}不会(说谎|安慰|等你|记得|回头|老去|原谅|忘记|回答|说话|沉默|哭|笑)"),
    re.compile(r"(?:" + ABSTRACT + r")[^，。；]{0,6}(不|没)有(耐心|记忆|感情|答案|尽头|尽头)"),
]

# [D] 口癖"账"（主人要求：尽量不要用"账"字；"帐篷"是"帐"，不受影响）
RE_LEDGER = [re.compile(r"账")]

ALL = [("A", r, "双重否定并列") for r in RE_DOUBLE_NEG] + \
      [("B", r, "对仗反转") for r in RE_ANTITHESIS] + \
      [("C", r, "抽象主语拟人") for r in RE_PERSONIFY] + \
      [("D", r, "口癖\"账\"") for r in RE_LEDGER]

# 允许的例外：剧本里确有史料依据的固定表述（逐条登记，避免误伤）
ALLOW = [
    ("不是三个星期，是明天", "echo_personal：丘吉尔催办的口吻，有史料语气"),
    ("法国抵抗的火焰不应熄灭，也不会熄灭", "戴高乐 6·18 呼吁书的原话（flamme de la résistance … ne doit pas s'éteindre et ne s'éteindra pas）"),
    ("不能叫\"特别行动处\"，也不能叫\"秘密处\"", "道尔顿给 SOE 起名的经过，两个名字都是具体的"),
    ("不肯把港口交给我们，也不肯让我们的军舰用", "爱尔兰港口争议（1940 年 5 月德·瓦莱拉的原话）"),
    ("不打算把它交给任何人，也不打算把它交给任何人的舰队", "德·瓦莱拉信件的转述"),
    ("不承诺时间表，也不承诺金额", "政府对贝弗里奇报告的实际立场"),
    ("你们自己打不了，也不愿意看别人打", "塔拉瓦之后美方情绪的转述，内容具体"),
    ("钥匙不能交给共产党，也不能交给一个不肯回国的国王", "雅典协议的三条底线，具体"),
    ("不加，也不减", "奥斯威辛：丘吉尔对公开信息的原话式表述"),
]


# 指令行里没有散文的键：整行跳过
DIRECTIVE_KEYS = {
    "scene", "kind", "level", "phase", "place", "cg", "music", "weight", "cooldown",
    "when", "once", "once_episode", "option", "end", "effects", "date", "priority",
    "cast", "box", "from", "text", "page", "brief_index",
}
# 带散文的键：只看值
PROSE_KEYS = {"hint", "label", "preview", "brief", "title", "tone"}
# 效果行里的散文：diary.add / diary.pick / toast 的引号内容
QUOTED = re.compile(r'"([^"]*)"')


def prose_of(line):
    """从一行里取出要检查的散文片段。"""
    s = line.strip()
    if not s or s.startswith("#"):
        return []
    if s.startswith("@"):
        parts = s[1:].split(" ", 1)
        key = parts[0]
        if key in PROSE_KEYS:
            return [parts[1].strip() if len(parts) > 1 else ""]
        if key in DIRECTIVE_KEYS:
            return []
        return [s]
    if s.startswith(">"):
        # 对白：去掉 "> 角色：" 前缀
        body = s[1:].strip()
        if "：" in body:
            body = body.split("：", 1)[1]
        return [body]
    # 效果行：只查引号里的文字
    q = QUOTED.findall(s)
    if q and (s.startswith("diary.") or s.startswith("toast")):
        return q
    return [s]


def scan_file(path):
    hits = []
    text = io.open(path, encoding="utf-8").read()
    for lineno, line in enumerate(text.split("\n"), 1):
        raw = line.rstrip("\r")
        for s in prose_of(raw):
            if not s or any(a in s for a, _ in ALLOW):
                continue
            for tag, rx, why in ALL:
                m = rx.search(s)
                if m:
                    hits.append((tag, why, path, lineno, s, m.group(0)))
                    break
    return hits


def main():
    files = sorted(glob.glob(os.path.join(ROOT, "content/**/*.scn"), recursive=True))
    hits = []
    for f in files:
        hits += scan_file(f)
    by_tag = {}
    for h in hits:
        by_tag.setdefault(h[0], []).append(h)
    print("扫描 %d 个文件，命中 %d 条" % (len(files), len(hits)))
    for tag in "ABCD":
        lst = by_tag.get(tag, [])
        print("  [%s] %s：%d 条" % (tag, lst[0][1] if lst else "-", len(lst)))
    for h in hits[:400]:
        rel = os.path.relpath(h[2], ROOT).replace("\\", "/")
        print("  [%s] %s:%d  «%s»  %s" % (h[0], rel, h[3], h[5], h[4][:70]))
    if "--fix-report" in sys.argv:
        with io.open(os.path.join(ROOT, "tools/_style_hits.txt"), "w", encoding="utf-8") as fh:
            for h in hits:
                rel = os.path.relpath(h[2], ROOT).replace("\\", "/")
                fh.write("%s\t%s\t%d\t%s\t%s\n" % (h[0], rel, h[3], h[5], h[4]))
        print("清单已写入 tools/_style_hits.txt")
    # 门禁：A（双重否定并列）、C（抽象主语拟人）、D（"账"字口癖）必须为 0。
    # B（是 A，不是 B）只报告不拦截——多数是有信息量的对比，需要人看。
    hard = len(by_tag.get("A", [])) + len(by_tag.get("C", [])) + len(by_tag.get("D", []))
    if hard:
        print("\n门禁失败：A/C/D 类共 %d 条必须清零" % hard)
        return 1
    print("\n门禁通过（A/C/D 为 0；B 类 %d 条为待人工判断的对比句）" % len(by_tag.get("B", [])))
    return 0


if __name__ == "__main__":
    sys.exit(main())
