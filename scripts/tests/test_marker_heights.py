import json
import math
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DATA = ROOT / "assets" / "data"


class TestMarkerHeights(unittest.TestCase):
    def test_mapgenie_and_gamersky_baked_wz(self):
        mg = json.loads((DATA / "mapgenie.json").read_text(encoding="utf-8"))
        gs = json.loads((DATA / "gamersky.json").read_text(encoding="utf-8"))

        mg_with_wz = [m for m in mg["markers"] if "wz" in m]
        gs_with_wz = [m for m in gs["markers"] if "wz" in m]

        self.assertGreaterEqual(len(mg_with_wz), 4990)
        self.assertGreaterEqual(len(gs_with_wz), 4640)

        for m in mg_with_wz + gs_with_wz:
            wz = m["wz"]
            self.assertIsInstance(wz, (int, float))
            self.assertTrue(math.isfinite(wz))
            self.assertGreaterEqual(wz, -250.0)
            self.assertLessEqual(wz, 1000.0)
            if "exact3d" in m:
                self.assertIsInstance(m["exact3d"], bool)

        # Base Jumps (29057 in MapGenie, 10317 in Gamersky) should have elevated take-off heights
        mg_bj = [m["wz"] for m in mg_with_wz if m["catId"] == 29057]
        gs_bj = [m["wz"] for m in gs_with_wz if m["catId"] == 10317]
        self.assertEqual(len(mg_bj), 25)
        self.assertEqual(len(gs_bj), 25)
        self.assertGreater(sorted(mg_bj)[len(mg_bj) // 2], 15.0)
        self.assertGreater(sorted(gs_bj)[len(gs_bj) // 2], 15.0)

        # Underwater Discoveries / Shipwrecks sit at 0.0 sea-level plane when terrain-baked, or <= 2.0 m seafloor when exact3d
        mg_uw = [m for m in mg_with_wz if m["catId"] in (29148, 29150)]
        self.assertGreater(len(mg_uw), 30)
        for m in mg_uw:
            if m.get("exact3d"):
                self.assertLessEqual(m["wz"], 2.0)
            else:
                self.assertEqual(m["wz"], 0.0)


if __name__ == "__main__":
    unittest.main()
