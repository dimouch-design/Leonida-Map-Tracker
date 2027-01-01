#!/usr/bin/env python3
"""Adds the yellow boxes of the Gamersky map to the MapGenie source, which has none.

A yellow box holds random loot: cash, an item or a collectible card. Gamersky lists them in its
category 10296; the boxes keep that category id and their Gamersky ids (no clash with MapGenie's),
and take their English and French notes from scripts/data/yellow_boxes.txt. All the other boxes of the
game (scripts/data/all_yellow_boxes.txt, more than a thousand) join them, without a note and without a text
in the language files: the mod names them after "Yellow Box" and "Yellow Phone Box" there.
The category has a group of its own, Loot, which the mod leaves off at first. Run again after a sync: boxes
already there are replaced. Run merge_gamersky.py afterwards.

    python scripts/add_yellow_boxes.py [--data assets/data]
"""
import argparse
import json
import math
from pathlib import Path

# As sync_map_data.py, which imports this file
DEFAULT_CAL = {"ax": 3.0496009474e-05, "bx": 0.61589673, "ay": -3.0489054678e-05, "by": 0.52436612}

CATEGORY_ID = 10296
CATEGORY = "Yellow Box"
GROUP, GROUP_ID = "Loot", 900004  # not one the game counts
COLOR = "ffd23f"
# MapGenie's own picture for the category, used only where the mod's icons have none: its safe.
SOURCE_ICON = "Safe"
NAMES = {"fr": "Coffre jaune", "ru": "Жёлтый ящик"}

TITLES = {"box": "Yellow Box", "phone": "Yellow Phone Box"}
ALL_ID_BASE = 10_000_000_000  # + the box's own number: the same id at each run, and nobody else's
SAME_BOX_M = 3.0              # as kBoxMarkerM in box_watch.h
LOOT_NAMES = {
    "ar": ("غنائم", "صندوق هاتف أصفر"),
    "de": ("Beute", "Gelber Telefonkasten"),
    "es": ("Botín", "Caja de teléfono amarilla"),
    "fr": ("Butin", "Boîte de téléphone jaune"),
    "it": ("Bottino", "Scatola telefonica gialla"),
    "pl": ("Łupy", "Żółta skrzynka telefoniczna"),
    "pt-BR": ("Saque", "Caixa de telefone amarela"),
    "ru": ("Добыча", "Жёлтый телефонный ящик"),
    "zh": ("战利品", "黄色电话盒"),
}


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


def _prepare_yellow_box_group(mapgenie: dict) -> None:
    for g in mapgenie["groups"]:
        g["categories"] = [c for c in g["categories"] if c["id"] != CATEGORY_ID]
    mapgenie["groups"] = [g for g in mapgenie["groups"] if g["name"] != GROUP]
    icon = next((c["iconRect"] for g in mapgenie["groups"] for c in g["categories"] if c["name"] == SOURCE_ICON), [0, 0, 0, 0])
    mapgenie["groups"].append({
        "id": GROUP_ID, "name": GROUP, "color": COLOR,
        "categories": [{"id": CATEGORY_ID, "name": CATEGORY, "color": COLOR, "iconRect": icon}],
    })


def _build_yellow_box_entry(m: dict, old_exact: dict, regions: list, en: str) -> tuple[dict, str]:
    src = m if m.get("exact3d") or m["id"] not in old_exact else old_exact[m["id"]]
    region = nearest_region(regions, src["wx"], src["wy"])
    entry = {
        "id": m["id"], "catId": CATEGORY_ID, "title": f"{CATEGORY} – {region}",
        "desc": f"**Location:** {en}" if en else "",
        "tx": src["tx"], "ty": src["ty"], "wx": src["wx"], "wy": src["wy"],
    }
    if "wz" in src:
        entry["wz"] = src["wz"]
    if src.get("exact3d"):
        entry["exact3d"] = True
    return entry, region


def _write_yellow_box_translations(data: Path, french: dict) -> None:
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


def _load_and_validate_boxes(data: Path, notes: dict) -> tuple[list, dict, Path]:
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
    return boxes, mapgenie, mg_path


def read_all_boxes(path):
    boxes = []
    for line in path.read_text(encoding="utf-8").splitlines():
        if not line.strip() or line.startswith("#"):
            continue
        kind, number, x, y, z = line.split()
        boxes.append((TITLES[kind], ALL_ID_BASE + int(number, 16), float(x), float(y), float(z)))
    return boxes


def _add_other_boxes(mapgenie: dict, boxes: list) -> int:
    known = [(m["wx"], m["wy"]) for m in mapgenie["markers"] if m["catId"] == CATEGORY_ID]
    added = 0
    for title, box_id, x, y, z in boxes:
        if any(math.hypot(x - kx, y - ky) < SAME_BOX_M for kx, ky in known):
            continue
        wx, wy = round(x, 2), round(y, 2)
        mapgenie["markers"].append({
            "id": box_id, "catId": CATEGORY_ID,
            "title": f"{title} – {nearest_region(mapgenie['regions'], wx, wy)}", "desc": "",
            "tx": round(DEFAULT_CAL["ax"] * wx + DEFAULT_CAL["bx"], 7),
            "ty": round(DEFAULT_CAL["ay"] * wy + DEFAULT_CAL["by"], 7),
            "wx": wx, "wy": wy, "wz": round(z, 2), "exact3d": True,
        })
        added += 1
    return added


def _write_loot_names(data: Path) -> None:
    for lang, (group, phone) in LOOT_NAMES.items():
        path = data / f"markers.{lang}.json"
        raw = path.read_text(encoding="utf-8")
        second = raw.split("\n")[1]
        indent = len(second) - len(second.lstrip())  # the file keeps its layout: 1 or 2, sorted or not
        texts = json.loads(raw)
        for part, names in (("groups", {GROUP: group}), ("categories", {TITLES["phone"]: phone})):
            in_order = list(texts[part]) == sorted(texts[part])
            texts[part].update(names)
            if in_order:
                texts[part] = dict(sorted(texts[part].items()))
        with open(path, "w", encoding="utf-8", newline="\n") as f:
            json.dump(texts, f, ensure_ascii=False, indent=indent)
            f.write("\n")


def add_yellow_boxes(data: Path):
    notes = read_notes(Path(__file__).resolve().parent / "data" / "yellow_boxes.txt")
    boxes, mapgenie, mg_path = _load_and_validate_boxes(data, notes)

    _prepare_yellow_box_group(mapgenie)

    french = {}
    old_exact = {m["id"]: m for m in mapgenie["markers"] if m["catId"] == CATEGORY_ID and m.get("exact3d")}
    markers = [m for m in mapgenie["markers"] if m["catId"] != CATEGORY_ID]
    for m in boxes:
        en, fr = notes[m["id"]]
        entry, region = _build_yellow_box_entry(m, old_exact, mapgenie["regions"], en)
        markers.append(entry)
        french[str(m["id"])] = {"desc": f"Emplacement : {fr}" if fr else "", "title": f"{NAMES['fr']} – {region}"}
    mapgenie["markers"] = markers
    others = _add_other_boxes(mapgenie, read_all_boxes(Path(__file__).resolve().parent / "data" / "all_yellow_boxes.txt"))
    mg_path.write_bytes(json.dumps(mapgenie, ensure_ascii=False, separators=(",", ":")).encode("utf-8") + b"\n")

    _write_yellow_box_translations(data, french)
    _write_loot_names(data)
    print(f"{len(boxes)} yellow boxes and {others} others added to the {GROUP} group of mapgenie.json")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--data", type=Path, default=Path(__file__).resolve().parent.parent / "assets" / "data")
    add_yellow_boxes(ap.parse_args().data)


if __name__ == "__main__":
    main()
