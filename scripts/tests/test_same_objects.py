"""same_objects.txt: the standout vehicles with several places and the safes with two spots, and only them."""
import json
import re
import unittest
from collections import defaultdict
from pathlib import Path

DATA = Path(__file__).resolve().parents[2] / "assets/data"


class SameObjects(unittest.TestCase):
    def test_vehicles_with_the_same_number(self):
        data = json.loads((DATA / "mapgenie.json").read_text(encoding="utf-8"))
        standout = {c["id"] for g in data["groups"] if g["name"] == "Standout Vehicles" for c in g["categories"]}
        places = defaultdict(set)
        for m in data["markers"]:
            if m["catId"] in standout:
                number = re.search(r"Collection[:*\s]*[^\n]*?#0*(\d+)", m["desc"])  # "#03" and "#3" are the same
                self.assertTrue(number, m["title"])
                places[m["catId"], int(number[1])].add(m["id"])
        lines = (DATA / "same_objects.txt").read_text(encoding="utf-8").splitlines()
        groups = [{int(i) for i in line.split("#")[0].split()} for line in lines if not line.startswith("#")]
        safes = [g for g in groups if min(g) >= 40_000_000_000]
        groups = [g for g in groups if g not in safes]
        self.assertEqual(len(safes), 12)
        on_map = {m["id"] for m in data["markers"]}
        for spots in safes:  # one marker for the two spots
            self.assertEqual((len(spots), len(spots & on_map)), (2, 1))
        self.assertEqual(sorted(map(sorted, groups)), sorted(sorted(p) for p in places.values() if len(p) > 1))


if __name__ == "__main__":
    unittest.main()
