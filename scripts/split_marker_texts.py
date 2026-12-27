"""Moves the French texts of a MapGenie dataset (nameFr, titleFr, descFr) to markers.fr.json and
rewrites the dataset without them, in the same compact form.

    python scripts/split_marker_texts.py [assets/data]

markers.<code>.json: {"language": code, "groups": {English name: text}, "categories": {English name: text},
"markers": {MapGenie id: {"title": text, "desc": text}}}, every part optional.
"""

import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def write_markers_file(path, language, groups, categories, markers, gamersky=None):
    """Without gamersky, the "gamersky" part already in the file is kept."""
    if gamersky is None and Path(path).exists():
        gamersky = json.loads(Path(path).read_text(encoding="utf-8-sig")).get("gamersky")
    data = {"language": language, "groups": groups, "categories": categories, "markers": markers}
    if gamersky:  # the same three parts, for the texts of gamersky.json
        data["gamersky"] = gamersky
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        json.dump(data, f, ensure_ascii=False, indent=1, sort_keys=True)
        f.write("\n")


def extract_french(dataset):
    """Removes nameFr/titleFr/descFr from the dataset; returns (groups, categories, markers)."""
    groups, categories, markers = {}, {}, {}

    def take_name(item, out):
        name_fr = item.pop("nameFr", None)
        if name_fr:
            out[item["name"]] = name_fr

    for group in dataset.get("groups", []):
        take_name(group, groups)
        for category in group.get("categories", []):
            take_name(category, categories)
    for category in dataset.get("categories", []):
        take_name(category, categories)
    for marker in dataset.get("markers", []):
        entry = {}
        title, desc = marker.pop("titleFr", None), marker.pop("descFr", None)
        if title:
            entry["title"] = title
        if desc:
            entry["desc"] = desc
        if entry:
            markers[str(marker["id"])] = entry
    return groups, categories, markers


def main():
    data_dir = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "assets" / "data"
    source = data_dir / "mapgenie.json"
    dataset = json.loads(source.read_bytes())
    groups, categories, markers = extract_french(dataset)
    if not (groups or categories or markers):
        print("nothing to move: mapgenie.json has no French fields")
        return 0
    write_markers_file(data_dir / "markers.fr.json", "fr", groups, categories, markers)
    source.write_bytes(json.dumps(dataset, ensure_ascii=False, separators=(",", ":")).encode("utf-8") + b"\n")
    print(f"markers.fr.json: {len(groups)} groups, {len(categories)} categories, {len(markers)} markers")
    return 0


if __name__ == "__main__":
    sys.exit(main())
