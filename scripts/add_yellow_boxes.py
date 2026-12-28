#!/usr/bin/env python3
"""Adds the yellow boxes of the Gamersky map to the MapGenie source, which has none.

A yellow box holds random loot: cash, an item or a collectible card. Gamersky lists them in its
category 10296; the boxes keep that category id and their Gamersky ids (no clash with MapGenie's),
go in MapGenie's Exploration group, and take their English and French notes from
scripts/data/yellow_boxes.txt. Run again after a sync: boxes already there are replaced.

    python scripts/add_yellow_boxes.py [--data assets/data]
"""
import argparse
import json
import math
from pathlib import Path

CATEGORY_ID = 10296
CATEGORY = "Yellow Box"
GROUP = "Exploration"
COLOR = "ffd23f"
# MapGenie's own picture for the category, used only where the mod's icons have none: its safe.
SOURCE_ICON = "Safe"
NAMES = {"fr": "Coffre jaune", "ru": "Жёлтый ящик"}


def read_notes(path):
    notes = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        if not line.strip() or line.startswith("#"):
            continue
        parts = [p.strip() for p in line.split("|")]
        if len(parts) != 3:
            raise SystemExit(f"{path}: three fields expected: {line}")
        notes[int(parts[0])] = (parts[1], parts[2])
    return notes


def nearest_region(regions, wx, wy):
    return min(regions, key=lambda r: math.hypot(r["wx"] - wx, r["wy"] - wy))["name"]


def add_yellow_boxes(data: Path):
    notes = read_notes(Path(__file__).resolve().parent / "data" / "yellow_boxes.txt")

    gamersky = json.loads((data / "gamersky.json").read_text(encoding="utf-8"))
    boxes = sorted((m for m in gamersky["markers"] if m["catId"] == CATEGORY_ID), key=lambda m: m["id"])
    missing = [m["id"] for m in boxes if m["id"] not in notes]
    if missing:
        raise SystemExit(f"no note in yellow_boxes.txt for Gamersky boxes {missing}")

    mg_path = data / "mapgenie.json"
    mapgenie = json.loads(mg_path.read_text(encoding="utf-8"))
    taken = {m["id"] for m in mapgenie["markers"] if m["catId"] != CATEGORY_ID}
    clash = [m["id"] for m in boxes if m["id"] in taken]
    if clash:
        raise SystemExit(f"Gamersky ids already used by MapGenie markers: {clash}")

    icon = [0, 0, 0, 0]
    group = None
    for g in mapgenie["groups"]:
        g["categories"] = [c for c in g["categories"] if c["id"] != CATEGORY_ID]
        for c in g["categories"]:
            if c["name"] == SOURCE_ICON:
                icon = c["iconRect"]
        if g["name"] == GROUP:
            group = g
    if group is None:
        raise SystemExit(f"no {GROUP} group in mapgenie.json")
    group["categories"].append({"id": CATEGORY_ID, "name": CATEGORY, "color": COLOR, "iconRect": icon})

    french = {}
    old_exact = {m["id"]: m for m in mapgenie["markers"] if m["catId"] == CATEGORY_ID and m.get("exact3d")}
    markers = [m for m in mapgenie["markers"] if m["catId"] != CATEGORY_ID]
    for m in boxes:
        src = m if m.get("exact3d") or m["id"] not in old_exact else old_exact[m["id"]]
        region = nearest_region(mapgenie["regions"], src["wx"], src["wy"])
        en, fr = notes[m["id"]]
        entry = {
            "id": m["id"], "catId": CATEGORY_ID, "title": f"{CATEGORY} – {region}",
            "desc": f"**Location:** {en}" if en else "",
            "tx": src["tx"], "ty": src["ty"], "wx": src["wx"], "wy": src["wy"],
        }
        if "wz" in src:
            entry["wz"] = src["wz"]
        if src.get("exact3d"):
            entry["exact3d"] = True
        markers.append(entry)
        french[str(m["id"])] = {"desc": f"Emplacement : {fr}" if fr else "", "title": f"{NAMES['fr']} – {region}"}
    mapgenie["markers"] = markers
    mg_path.write_bytes(json.dumps(mapgenie, ensure_ascii=False, separators=(",", ":")).encode("utf-8") + b"\n")

    for lang, name in NAMES.items():
        path = data / f"markers.{lang}.json"
        texts = json.loads(path.read_text(encoding="utf-8"))
        texts["categories"][CATEGORY] = name
        texts["categories"] = dict(sorted(texts["categories"].items()))
        if lang == "fr":
            texts["markers"].update(french)
            texts["markers"] = dict(sorted(texts["markers"].items()))
        # Same layout as the file had: indent 1, its own order of groups kept.
        with open(path, "w", encoding="utf-8", newline="\n") as f:
            json.dump(texts, f, ensure_ascii=False, indent=1)
            f.write("\n")

    print(f"{len(boxes)} yellow boxes added to the {GROUP} group of mapgenie.json")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--data", type=Path, default=Path(__file__).resolve().parent.parent / "assets" / "data")
    add_yellow_boxes(ap.parse_args().data)


if __name__ == "__main__":
    main()
