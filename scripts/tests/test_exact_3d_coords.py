"""Unit tests for apply_exact_3d_coords.py and exact3d preservation across data pipeline scripts."""
import gzip
import json
import shutil
import struct
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))
import add_yellow_boxes as yb  # noqa: E402
import apply_exact_3d_coords as a3d  # noqa: E402
import bake_marker_heights as bmh  # noqa: E402
import merge_gamersky as mg_mod  # noqa: E402

DATA = ROOT / "assets" / "data"
DECISIONS = ROOT / "scripts" / "data" / "gamersky_merge.txt"


class TestExact3dPipeline(unittest.TestCase):
    def test_apply_and_preserve_across_merge_and_yellow_boxes(self):
        with tempfile.TemporaryDirectory() as tmp:
            data = Path(tmp) / "data"
            shutil.copytree(DATA, data)

            mg_before = json.loads((data / "mapgenie.json").read_text(encoding="utf-8"))
            gs_before = json.loads((data / "gamersky.json").read_text(encoding="utf-8"))

            # Pick 1 native MapGenie marker, 1 Gamersky-copied marker (merge_gamersky.CATEGORIES), and 1 Yellow Box
            native_mg = next(m["id"] for m in mg_before["markers"] if m["catId"] not in mg_mod.CATEGORIES and m["catId"] != 10296)
            copied_gs = next(m["id"] for m in mg_before["markers"] if m["catId"] in mg_mod.CATEGORIES)
            ybox_id = next(m["id"] for m in gs_before["markers"] if m["catId"] == 10296)

            matches = {
                "mapgenie": {
                    str(native_mg): {"wx": -512.345, "wy": 234.567, "wz": 148.25, "exact3d": True, "tier": "rpf_hash"},
                    f"mg:{ybox_id}": {"wx": 120.5, "wy": -340.25, "wz": -12.4, "exact3d": True, "tier": "rpf_spatial"},
                },
                "gamersky": {
                    str(copied_gs): {"wx": -1024.125, "wy": 4096.875, "wz": 87.5, "exact3d": True, "tier": "engine_ref"},
                    f"gs:{ybox_id}": {"wx": 120.5, "wy": -340.25, "wz": -12.4, "exact3d": True, "tier": "rpf_spatial"},
                    "999999999": {"wx": 99999.0, "wy": 0.0, "wz": 0.0, "exact3d": True},  # out-of-bounds rejected
                },
            }

            summary = a3d.apply_coords(data, matches, DECISIONS, dry_run=False)
            self.assertGreaterEqual(summary["mapgenie_exact3d"], 3)
            self.assertGreaterEqual(summary["gamersky_exact3d"], 2)

            # Re-running merge_gamersky and add_yellow_boxes must preserve exact3d & wz identically
            mg_after_apply = json.loads((data / "mapgenie.json").read_text(encoding="utf-8"))
            mg_mod.merge(data, DECISIONS)
            mg_after_merge = json.loads((data / "mapgenie.json").read_text(encoding="utf-8"))
            self.assertEqual(mg_after_apply, mg_after_merge)

            yb.add_yellow_boxes(data)
            mg_after_yb = json.loads((data / "mapgenie.json").read_text(encoding="utf-8"))
            by_id = {m["id"]: m for m in mg_after_yb["markers"]}

            self.assertTrue(by_id[native_mg]["exact3d"])
            self.assertAlmostEqual(by_id[native_mg]["wz"], 148.25)
            self.assertAlmostEqual(by_id[native_mg]["wx"], -512.35)

            self.assertTrue(by_id[copied_gs]["exact3d"])
            self.assertAlmostEqual(by_id[copied_gs]["wz"], 87.5)

            self.assertTrue(by_id[ybox_id]["exact3d"])
            self.assertAlmostEqual(by_id[ybox_id]["wz"], -12.4)

            # Verify bake_marker_heights does NOT overwrite exact3d wz using a synthetic SGGR v2 ground grid
            ground_gz = Path(tmp) / "ground.bin.gz"
            plane_count = 4 * 4
            street_lo = bytes([4050 & 0xFF]) * plane_count
            street_hi = bytes([(4050 >> 8) & 0xFF]) * plane_count
            zero_plane = bytes(2 * plane_count)
            sggr_raw = b"SGGR" + struct.pack("<HHHHii", 2, 8, 4, 4, -528, 248) + street_lo + street_hi + zero_plane + zero_plane
            ground_gz.write_bytes(gzip.compress(sggr_raw))

            grid = bmh.GroundGrid(ground_gz)
            mg_extra, _ = bmh.load_localized_texts(data)
            counts = bmh.bake_file(data / "mapgenie.json", "mapgenie", grid, mg_extra, dry_run=False)
            self.assertGreaterEqual(counts.get("exact3d_kept", 0), 3)
            mg_after_bake = {m["id"]: m for m in json.loads((data / "mapgenie.json").read_text(encoding="utf-8"))["markers"]}
            self.assertAlmostEqual(mg_after_bake[native_mg]["wz"], 148.25)
            self.assertAlmostEqual(mg_after_bake[ybox_id]["wz"], -12.4)


if __name__ == "__main__":
    unittest.main()
