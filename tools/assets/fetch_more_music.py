#!/usr/bin/env python3
"""Download 8 additional Kevin MacLeod (CC BY 4.0) tracks from Archive.org
to expand assets/music/ from 11 to 19 tracks, and update LICENSES.tsv + CREDITS.md.
"""
import os
import urllib.parse
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
MUSIC_DIR = os.path.join(ROOT, "assets", "music")
LIC_TSV = os.path.join(ROOT, "assets", "raw", "music", "LICENSES.tsv")
CREDITS_MD = os.path.join(MUSIC_DIR, "CREDITS.md")
UA = {"User-Agent": "DarkestHourGameAssetFetcher/1.0 (local game)"}

TRACKS = [
    ("crisis.mp3", "Crisis", "Kevin-Macleod_Action-Cuts_2014_FullAlbum", "Action Cuts/Kevin MacLeod - 07 - Crisis.mp3"),
    ("war_advance.mp3", "Movement Proposition", "Kevin-Macleod_Action-Cuts_2014_FullAlbum", "Action Cuts/Kevin MacLeod - 18 - Movement Proposition.mp3"),
    ("war_blitz.mp3", "Black Vortex", "Kevin-Macleod_Action-Cuts_2014_FullAlbum", "Action Cuts/Kevin MacLeod - 04 - Black Vortex.mp3"),
    ("victory_dawn.mp3", "Heroic Age", "Kevin-Macleod_Action-Cuts_2014_FullAlbum", "Action Cuts/Kevin MacLeod - 12 - Heroic Age.mp3"),
    ("cabinet_tense.mp3", "Machinations", "Kevin-Macleod_Action-Cuts_2014_FullAlbum", "Action Cuts/Kevin MacLeod - 14 - Machinations.mp3"),
    ("melancholy.mp3", "For the Fallen", "Kevin-MacLeod_Sadness_2014_FullAlbum", "Sadness/Kevin MacLeod - 09 - For the Fallen.mp3"),
    ("study_night.mp3", "Pensif", "Kevin-MacLeod_Sadness_2014_FullAlbum", "Sadness/Kevin MacLeod - 15 - Pensif.mp3"),
    ("grief_elegy.mp3", "Death of Kings", "Kevin-MacLeod_Sadness_2014_FullAlbum", "Sadness/Kevin MacLeod - 04 - Death of Kings.mp3"),
]

LIC_TEXT = "Creative Commons: By Attribution 4.0 (CC BY 4.0), http://creativecommons.org/licenses/by/4.0/"


def download(col: str, remote_name: str, dst: str) -> int:
    url = f"https://archive.org/download/{col}/{urllib.parse.quote(remote_name)}"
    req = urllib.request.Request(url, headers=UA)
    with urllib.request.urlopen(req, timeout=60) as r:
        data = r.read()
    tmp = dst + ".tmp"
    with open(tmp, "wb") as f:
        f.write(data)
    os.replace(tmp, dst)
    return len(data)


def main() -> None:
    os.makedirs(MUSIC_DIR, exist_ok=True)
    added = []
    for fname, title, col, remote in TRACKS:
        dst = os.path.join(MUSIC_DIR, fname)
        url = f"https://archive.org/download/{col}/{urllib.parse.quote(remote)}"
        if os.path.exists(dst) and os.path.getsize(dst) > 100_000:
            print(f"[skip] {fname} ({os.path.getsize(dst)/1048576:.2f} MB)")
            added.append((fname, title, url))
            continue
        sz = download(col, remote, dst)
        print(f"[ok]   {fname} ({sz/1048576:.2f} MB) <- {title}")
        added.append((fname, title, url))

    # Update LICENSES.tsv idempotently
    existing_tsv = open(LIC_TSV, encoding="utf-8").read() if os.path.exists(LIC_TSV) else ""
    new_lines = []
    for fname, title, url in added:
        if f"{fname}\t" not in existing_tsv:
            attr = f'"{title}" / Kevin MacLeod (incompetech.com) / Licensed under Creative Commons: By Attribution 4.0 / http://creativecommons.org/licenses/by/4.0/'
            new_lines.append(f"{fname}\t{title}\tKevin MacLeod\tKevin MacLeod (incompetech.com)\t{url}\t{LIC_TEXT}\t{attr}")
    if new_lines:
        with open(LIC_TSV, "a", encoding="utf-8") as f:
            if existing_tsv and not existing_tsv.endswith("\n"):
                f.write("\n")
            f.write("\n".join(new_lines) + "\n")

    # Update CREDITS.md idempotently
    credits = open(CREDITS_MD, encoding="utf-8").read() if os.path.exists(CREDITS_MD) else ""
    if "## 2026-12-09 曲库扩充" not in credits:
        section = ["", "## 2026-12-09 曲库扩充（CC BY 4.0，需署名）", ""]
        for fname, title, _ in added:
            section.append(
                f'- `{fname}` — "{title}" / Kevin MacLeod (incompetech.com) / Licensed under Creative Commons: By Attribution 4.0 / http://creativecommons.org/licenses/by/4.0/'
            )
        with open(CREDITS_MD, "a", encoding="utf-8") as f:
            if credits and not credits.endswith("\n"):
                f.write("\n")
            f.write("\n".join(section) + "\n")
    print(f"Done. Total tracks now: {len([x for x in os.listdir(MUSIC_DIR) if x.endswith('.mp3')])}")


if __name__ == "__main__":
    main()
