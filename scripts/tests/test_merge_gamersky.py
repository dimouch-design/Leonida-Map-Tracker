"""python -m unittest discover -s scripts/tests"""
import json
import math
import shutil
import sys
import tempfile
import unittest
from collections import defaultdict
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import merge_gamersky as mg  # noqa: E402

DATA = mg.ROOT / "assets" / "data"
DECISIONS = mg.ROOT / "scripts" / "data" / "gamersky_merge.txt"
TOUCHED = ["mapgenie.json", "gamersky_links.txt", *(f"markers.{lang}.json" for lang in mg.NAMES)]


class MergeGamerskyTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.gamersky, cls.mapgenie = mg.read_json(DATA / "gamersky.json"), mg.read_json(DATA / "mapgenie.json")
        cls.links = mg.read_links(DATA / "gamersky_links.txt")[1]
        cls.skipped = mg.read_decisions(DECISIONS)[1]
        cls.added = [m for m in cls.mapgenie["markers"] if m["catId"] in mg.CATEGORIES]

    def test_nothing_is_lost(self):
        """Every Gamersky marker is paired, added, or left out on purpose."""
        ids = {m["id"] for m in self.mapgenie["markers"]}
        for m in self.gamersky["markers"]:
            self.assertTrue((m["id"] in self.links) != (m["id"] in self.skipped), m["id"])
            if m["id"] in self.links:
                self.assertIn(self.links[m["id"]], ids)

    def test_ids_are_unique(self):
        ids = [m["id"] for m in self.mapgenie["markers"]]
        self.assertEqual(len(ids), len(set(ids)))
        categories = [c["id"] for g in self.mapgenie["groups"] for c in g["categories"]]
        self.assertEqual(len(categories), len(set(categories)))

    def test_every_added_marker_can_be_shown(self):
        icons = {line.split()[1] for line in (DATA / "arcade_icons.txt").read_text(encoding="utf-8").splitlines()
                 if line.startswith("mg ")}
        for category in mg.CATEGORIES:
            self.assertIn(str(category), icons)
        for m in self.added:
            self.assertTrue(m["title"])
            self.assertFalse(any(0x2E80 <= ord(c) < 0xA000 for c in m["title"] + m["desc"]), m["id"])

    def test_no_double_at_the_same_place(self):
        """An added marker is not on top of another of its category."""
        places = defaultdict(list)
        for m in self.added:
            for other in places[m["catId"]]:
                if math.hypot(m["wx"] - other["wx"], m["wy"] - other["wy"]) < 1 and m["title"] == other["title"]:
                    self.fail(f"{m['id']} and {other['id']}: {m['title']}")
            places[m["catId"]].append(m)

    def test_running_again_changes_nothing(self):
        with tempfile.TemporaryDirectory() as tmp:
            data = Path(tmp) / "data"
            shutil.copytree(DATA, data)
            mg.merge(data, DECISIONS)
            for name in TOUCHED:
                read = (lambda p: json.loads(p.read_text(encoding="utf-8"))) if name.endswith("json") else mg.read_links
                self.assertEqual(read(DATA / name), read(data / name), name)

    def test_guide_leaves_out_what_mapgenie_says(self):
        guide = "Security:\nHigh\nTake value: $5\nValuables:\nSafe\nWalkthrough:\n1. Go in."
        self.assertEqual(mg.guide_only(guide, "en", True), "Walkthrough:\n1. Go in.")
        self.assertEqual(mg.guide_only(guide, "en", False), "Valuables:\nSafe\nWalkthrough:\n1. Go in.")
        for own in ("", "**Security:** High"):
            text = mg.with_guide(own, "Go in.", "en")
            self.assertEqual(mg.without_guide(text, "en"), own)


if __name__ == "__main__":
    unittest.main()
