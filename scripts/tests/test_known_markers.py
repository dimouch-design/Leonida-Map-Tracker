"""Items the game places itself have their own marker, so those found before the mod are ticked."""
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))
import build_game_item_map as build  # noqa: E402


class KnownMarkers(unittest.TestCase):
    def link(self, lines, text):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "markers.txt"
            path.write_text(text, encoding="ascii")
            return build.link_known_markers(lines, path)

    def test_rule(self):
        lines = ["AAAAAAA1 p art", "AAAAAAA2 p art", "BBBBBBB1 p hoop", "CCCCCCC1 p art", "DDDDDDD1 c mg:9",
                 "@ art mg:1", "@ art mg:2", "@ hoop mg:3", "@ hoop mg:4", "@ atm mg:5"]
        # CCCCCCC1: a marker of another family is refused; DDDDDDD1 is not a position item
        self.assertEqual(self.link(lines, "# note\nAAAAAAA1 mg:1\nBBBBBBB1 mg:3\nCCCCCCC1 mg:4\nDDDDDDD1 mg:2\n"), 2)
        self.assertEqual(lines, ["AAAAAAA1 c mg:1", "AAAAAAA2 p art", "BBBBBBB1 c mg:3", "CCCCCCC1 p art", "DDDDDDD1 c mg:9",
                                 "@ art mg:2", "@ atm mg:5"])

    def test_marker_given_twice(self):
        with self.assertRaises(ValueError):
            self.link(["AAAAAAA1 p art", "@ art mg:1"], "AAAAAAA1 mg:1\nAAAAAAA2 mg:1\n")

    def test_table(self):
        rows = [line.split() for line in (ROOT / "assets/data/game_items.txt").read_text(encoding="ascii").splitlines()
                if not line.startswith("#")]
        kind = {r[0]: r[1:] for r in rows if len(r[0]) == 8}
        pairs = [line.split() for line in (ROOT / "scripts/data/collectable_markers.txt").read_text(encoding="ascii").splitlines()
                 if not line.startswith("#")]
        self.assertEqual(len(pairs), 349)
        for item, marker in pairs:
            self.assertEqual(kind[item], ["c", marker])
        exact = [r[2] for r in rows if len(r) == 3 and r[1] == "c"]
        self.assertEqual(len(exact), len(set(exact)))
        linked = {marker for _item, marker in pairs}
        self.assertEqual([r for r in rows if r[0] == "@" and r[2] in linked], [])


if __name__ == "__main__":
    unittest.main()
