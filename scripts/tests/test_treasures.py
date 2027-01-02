"""Kenton's treasures are ticked one by one, and the table holds what the generator makes (#53)."""
import json
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))
import build_game_item_map as build  # noqa: E402
import game_item_rules as rules  # noqa: E402


class Treasures(unittest.TestCase):
    def setUp(self):
        self.mapgenie = json.loads((ROOT / "assets/data/mapgenie.json").read_text(encoding="utf-8"))
        self.category = build.read_categories(ROOT / "scripts/data/collectable_categories.txt")[1]
        self.table = (ROOT / "assets/data/game_items.txt").read_text(encoding="ascii").splitlines()
        ids = [line.split()[0] for line in self.table if " p treasure" in line]
        self.items = [(int(h, 16), "Kenton's Treasure #%d" % n) for n, h in enumerate(ids, 1)]

    def test_table_is_what_the_generator_makes(self):
        hashes, wrecks = rules.kenton_wrecks(self.items, self.mapgenie)
        self.assertEqual((len(hashes), sorted(len(t) for _w, t in wrecks)), (30, [5, 6, 6, 6, 7]))
        self.assertEqual(sorted(rules.treasure_lines(hashes, wrecks, self.category)),
                         sorted(line for line in self.table if "treasure" in line and not line.startswith("#")))

    def test_categories_that_do_not_fit_are_refused(self):
        hashes, wrecks = rules.kenton_wrecks(self.items, self.mapgenie)
        with self.assertRaises(ValueError):
            rules.treasure_lines(hashes, wrecks[1:], self.category)


if __name__ == "__main__":
    unittest.main()
