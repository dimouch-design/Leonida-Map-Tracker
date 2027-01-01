"""Every other yellow box joins the first hundred in the Loot group, and nothing else of the map changes."""
import json
import math
import shutil
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))
import add_yellow_boxes as boxes  # noqa: E402
import merge_gamersky  # noqa: E402
import sync_map_data  # noqa: E402

DATA = ROOT / "assets" / "data"


class AllYellowBoxes(unittest.TestCase):
    def test_same_projection(self):
        for key, value in boxes.DEFAULT_CAL.items():
            self.assertEqual(sync_map_data.DEFAULT_CAL[key], value)

    def test_run_again_changes_nothing(self):
        names = ["mapgenie.json", "gamersky.json", "markers.en.json", *(f"markers.{lang}.json" for lang in boxes.LOOT_NAMES)]
        with tempfile.TemporaryDirectory() as folder:
            for name in names:
                shutil.copy(DATA / name, folder)
            shutil.copy(DATA / "gamersky_links.txt", folder)
            boxes.add_yellow_boxes(Path(folder))
            merge_gamersky.merge(Path(folder), ROOT / "scripts" / "data" / "gamersky_merge.txt")  # always after
            for name in names:
                self.assertEqual(json.loads((Path(folder) / name).read_text(encoding="utf-8")),
                                 json.loads((DATA / name).read_text(encoding="utf-8")), name)

    def test_markers(self):
        mapgenie = json.loads((DATA / "mapgenie.json").read_text(encoding="utf-8"))
        ids = [m["id"] for m in mapgenie["markers"]]
        self.assertEqual(len(ids), len(set(ids)))
        all_of_them = [m for m in mapgenie["markers"] if m["catId"] == boxes.CATEGORY_ID]
        first = [m for m in all_of_them if m["id"] < boxes.ALL_ID_BASE]
        others = [m for m in all_of_them if m["id"] >= boxes.ALL_ID_BASE]
        every = boxes.read_all_boxes(ROOT / "scripts" / "data" / "all_yellow_boxes.txt")
        self.assertEqual((len(first), len(others), len(every)), (100, 1311, 1409))
        for m in others:
            self.assertGreaterEqual(min(math.hypot(m["wx"] - k["wx"], m["wy"] - k["wy"]) for k in first), 2.98)
        for (category, name, base), count in zip(boxes.SCOOPS.values(), (133, 277)):
            scoops = [m for m in mapgenie["markers"] if m["catId"] == category]
            self.assertEqual(len(scoops), count)
            self.assertTrue(all(m["id"] >= base and m["title"].startswith(name + " – ") for m in scoops))

    def test_more_places(self):
        mapgenie = json.loads((DATA / "mapgenie.json").read_text(encoding="utf-8"))
        texts = json.loads((ROOT / "scripts" / "data" / "more_places_texts.json").read_text(encoding="utf-8"))
        self.assertEqual(set(texts), set(boxes.LOOT_NAMES))
        for _, category, name, _, base in boxes.MORE.values():
            places = [m for m in mapgenie["markers"] if m["catId"] == category]
            self.assertTrue(places)
            self.assertTrue(all(base <= m["id"] < base + 2 ** 32 for m in places))
            for lang in texts:
                self.assertIn(name, texts[lang]["categories"])
        for lang in set(texts) - {"ar"}:  # Arabic shows the encounters in English
            for m in mapgenie["markers"]:
                if m["id"] >= 40_000_000_000 and m["desc"]:
                    self.assertTrue(m["desc"] in texts[lang]["phrases"] or m["desc"].startswith("Code: "), m["desc"])


if __name__ == "__main__":
    unittest.main()
