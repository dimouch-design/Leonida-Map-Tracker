"""Regression tests for save-sync root causes verified against save-garage and live runtime logs."""
import json
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))
import build_game_item_map as build  # noqa: E402
import import_save_progress as imp  # noqa: E402
from game_item_rules import joaat  # noqa: E402


class SaveSyncDataFixesTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.mapgenie = json.loads((ROOT / "assets/data/mapgenie.json").read_text(encoding="utf-8"))
        cls.categories = {c["id"]: (g["name"], c["name"]) for g in cls.mapgenie["groups"] for c in g["categories"]}
        cls.markers = {f"mg:{m['id']}": m for m in cls.mapgenie["markers"]}
        cls.rows = [
            line.split()
            for line in (ROOT / "assets/data/game_items.txt").read_text(encoding="ascii").splitlines()
            if line and not line.startswith("#")
        ]
        cls.items = {int(r[0], 16): r[1:] for r in cls.rows if r[0] not in ("=", "@", "+")}
        cls.sets = {}
        cls.pools = {}
        for r in cls.rows:
            if r[0] == "=":
                cls.sets.setdefault(r[1], []).append(r[2])
            elif r[0] == "@":
                cls.pools.setdefault(r[1], []).append(r[2])

    def test_all_480_collectible_cards_mapped_exact(self):
        """All 480 collectible cards (incl. Rightwing, Crystal x2, Junior Taufua, Maleek Rivers) must be exact 'c'."""
        card_keys = {
            k for k, m in self.markers.items() if self.categories[m["catId"]][0] == "Collectible Cards"
        }
        self.assertEqual(len(card_keys), 480)
        mapped_cards = {
            rest[1]
            for rest in self.items.values()
            if rest[0] == "c" and rest[1] in card_keys
        }
        self.assertEqual(len(mapped_cards), 480)
        # Verify the 8 previously missing cards specifically
        expected_eight = {
            0x077E70F7: "mg:1097864",  # Ed Universe: Rightwing - Silver
            0x7D4B1705: "mg:1097863",  # Ed Universe: Rightwing - Gold
            0xE2E8AD2E: "mg:1097862",  # Ed Universe: Rightwing - Bronze
            0x5300B78E: "mg:1097810",  # America's Next Top Hooker: Crystal - Standard
            0x721099CD: "mg:1091901",  # Delights: Crystal - Standard
            0x7324880E: "mg:1098182",  # Vice City Manatees: Junior Taufua - Green
            0x841CCEB8: "mg:1098183",  # Vice City Manatees: Junior Taufua - Silver
            0xD477AD69: "mg:1098185",  # Vice City Manatees: Maleek Rivers - Gold
        }
        for h, key in expected_eight.items():
            self.assertEqual(self.items.get(h), ["c", key], f"Card 0x{h:08X} expected ['c', {key!r}]")
        # None of the 4 obsolete incomplete card category fallback pools should remain
        for obsolete in ("cat_37aacdeb", "cat_391aba4a", "cat_3cd75889", "cat_55f2b609"):
            self.assertNotIn(obsolete, self.pools)

    def test_all_11_named_magazines_and_identified_books_mapped(self):
        """All 11 named magazines and 5 identified books must be in game_items.txt and collectable_categories.txt."""
        _, item_cat = build.read_categories(ROOT / "scripts/data/collectable_categories.txt")
        topics = (
            "cars", "conspiracy", "fishing", "fitness", "guns", "prepper",
            "superrich", "wealth", "maleporno", "femaleporno", "spanishgossip",
        )
        for topic in topics:
            h = joaat("collectiblemagazine" + topic)
            self.assertIn(f"{h:08X}", item_cat, f"collectiblemagazine{topic} missing from collectable_categories.txt")
            self.assertEqual(item_cat[f"{h:08X}"], "F00DFD81")
            self.assertIn(h, self.items, f"collectiblemagazine{topic} missing from game_items.txt")

        # Single-marker reading items are exact 'c'
        self.assertEqual(self.items.get(joaat("collectiblemagazinemaleporno")), ["c", "mg:1091838"])  # Manly Gaze
        self.assertEqual(self.items.get(0x970DEBE3), ["c", "mg:1101561"])  # Orca - A Whole Different Animal
        self.assertEqual(self.items.get(0x5FF750E5), ["c", "mg:1102851"])  # Lights, Camera, Affirmative Action

        # Multi-spawn magazines & identified books are 1-member sets ticking all spawn markers of that title
        for h, expected_count in (
            (joaat("collectiblemagazinecars"), 4),          # Drive Shaft 1..3 + DriveShaft
            (joaat("collectiblemagazinefishing"), 4),       # Off the Hook 1..4
            (joaat("collectiblemagazinefitness"), 4),       # Body Copy 1..4
            (joaat("collectiblemagazineguns"), 4),          # Trigger Happy 1..4
            (joaat("collectiblemagazinewealth"), 3),        # High Rollerz 1..3
            (joaat("collectiblemagazinesuperrich"), 4),     # Peche 1..4
            (joaat("collectiblemagazinespanishgossip"), 4), # Bombazo 1..4
            (joaat("collectiblemagazinefemaleporno"), 3),   # Endowed 1..3
            (0x01832C64, 3),                                # Ashes of Glory 1..3
            (0xF23C4E7E, 2),                                # Lethal by Design 1..2
            (0x71722012, 4),                                # Dicked Down in Deep Space 1..4
        ):
            entry = self.items.get(h)
            self.assertIsNotNone(entry, f"0x{h:08X} missing")
            self.assertEqual(entry[0], "s", f"0x{h:08X} expected kind 's', got {entry}")
            self.assertEqual(len(self.sets.get(entry[1], [])), expected_count, f"Set {entry[1]} wrong marker count")

        # Conspiracy + Prepper share a dedicated 5-marker sub-pool (11:59 x2 + Foiled x3)
        c_entry = self.items.get(joaat("collectiblemagazineconspiracy"))
        p_entry = self.items.get(joaat("collectiblemagazineprepper"))
        self.assertEqual(c_entry, ["p", "reading_conspiracy_prepper"])
        self.assertEqual(p_entry, ["p", "reading_conspiracy_prepper"])
        self.assertEqual(len(self.pools.get("reading_conspiracy_prepper", [])), 5)

    def test_hideout_watches_and_sniper_playlist_linked(self):
        """All 8 gang hideout luxury watches and 2 surveyed Unique Playlists map to exact 'c' markers."""
        expected_exact = {
            0xE3AC8044: "mg:1099416",  # Kingpin Bowling -> Crowex Octane 'Orca' - Platinum
            0xB24D97BB: "mg:1099412",  # Palmer Fishing Warehouse -> Crowex Octane 'Elite' 'Bobby Ambrose' - Gold
            0x13495F7D: "mg:1099414",  # Leonida Carrier Warehouse -> Crowex Octane 'Midas' - Diamonds & Gold
            0x5866552D: "mg:1099402",  # Saber Shipping Facility -> B&G Ark Royal Ashore 'Crystal Meth'
            0xD5795E0E: "mg:1099408",  # Casa Guardia -> Crowex Ambassador - Gold
            0x1D3B4C56: "mg:1099421",  # Kamar Devon Community Center -> Novak Laurent Argonaut
            0x02A4A9AB: "mg:1099401",  # Southside Trap House -> B&G Ark Royal Ashore - Rose
            0x751A8E9D: "mg:1099403",  # Watson Bay Safehouse -> B&G Ark Royal Quantum - Black
            0x6B0A8203: "mg:1091850",  # The Sniper of La Perle 1
            0x6B7782D1: "mg:1091852",  # The Sniper of La Perle 3
        }
        for h, key in expected_exact.items():
            self.assertEqual(self.items.get(h), ["c", key], f"0x{h:08X} expected ['c', {key!r}]")
        self.assertEqual(len(self.pools.get("watch", [])), 24)
        self.assertEqual(set(self.pools.get("playlist_laperle", [])), {"mg:1091851", "mg:1091853"})

    def test_cross_category_robberies_and_new_activities_mapped(self):
        """5 cross-category robberies, Wyman's Untowables, Gyms, Mini-Golf, Opponent Pool, and Arcade Machines map."""
        expected_robberies = {
            0xB489BB73: "mg:1090021",  # Vice City Gun & Pawn
            0x685C3489: "mg:1090018",  # Pawn & Gun - Port Gellhorn
            0x9DA91DEA: "mg:1091339",  # Asian Fusion
            0x155ACC78: "mg:1091353",  # La Madre Cafeteria
            0x4694FACC: "mg:1096710",  # Brodies Snack Bar - Waning Sands
        }
        for h, key in expected_robberies.items():
            self.assertEqual(self.items.get(h), ["r", key])

        # Wyman completed cars (sets)
        for car, count in (("transgressor", 3), ("riata", 3), ("mamba", 4), ("kitcar", 5)):
            h = joaat(f"wyman{car}vehicle")
            entry = self.items.get(h)
            self.assertIsNotNone(entry, f"wyman{car}vehicle missing")
            self.assertEqual(entry[0], "s")
            self.assertEqual(len(self.sets.get(entry[1], [])), count)

        # 8 paid gym memberships ('k') + Muscle Sands ('l')
        for gym_id in ("ajax", "bayside", "aichi", "majestic_hotel", "ocean_beach", "vice7", "zenith", "zenith_y_hotel"):
            h = joaat("document_membership_gym_" + gym_id)
            self.assertEqual(self.items.get(h, [None])[0], "k", f"Gym {gym_id} missing")
        self.assertEqual(self.items.get(joaat("musclesands")), ["l", "mg:1089600"])

        # 2 Adventure Mini-Golf courses ('f'), 7 Opponent Pool venues ('o'), 2 Arcade video games ('e')
        self.assertEqual(self.items.get(joaat("frontieradventuregolf")), ["f", "mg:1089559"])
        self.assertEqual(self.items.get(joaat("kinggatoradventuregolf")), ["f", "mg:1089560"])
        self.assertEqual(sum(1 for v in self.items.values() if v[0] == "o"), 7)
        self.assertEqual(sum(1 for v in self.items.values() if v[0] == "e"), 2)

    def test_strangers_random_events_and_exact_labs_synced(self):
        """All 20 Kitty Litter Labs use exact 'b' Discovery locations (no noisy 'y lab' counter),
        all 104 Stranger/Mission/Random-Event rules ('b', 'M', 'F') are valid, and 55 Tier-4 markers upgraded to exact3d."""
        # Legacy noisy sidetaskscompleted lab counter and @ lab pool are gone
        self.assertNotIn(joaat("sidetaskscompleted"), self.items)
        self.assertNotIn("lab", self.pools)

        # All 20 Kitty Litter Labs are exact 'b' Discovery content location entries
        lab_keys = {k for k, m in self.markers.items() if self.categories[m["catId"]][1] == "Kitty Litter Lab"}
        self.assertEqual(len(lab_keys), 20)
        mapped_labs = {r[2] for r in self.rows if r[0] not in ("=", "@", "+") and r[1] == "b" and r[2] in lab_keys}
        self.assertEqual(mapped_labs, lab_keys)

        # Verify counts and target integrity of 'b', 'M', and 'F' rows
        b_rows = [r for r in self.rows if r[0] not in ("=", "@", "+") and r[1] == "b"]
        m_rows = [r for r in self.rows if r[0] not in ("=", "@", "+") and r[1] == "M"]
        f_rows = [r for r in self.rows if r[0] not in ("=", "@", "+") and r[1] == "F"]
        self.assertEqual(len(b_rows), 66)
        self.assertEqual(len(m_rows), 6)
        self.assertEqual(len(f_rows), 32)
        for r in b_rows + m_rows + f_rows:
            self.assertIn(r[2], self.markers, f"Unknown progress key in {r}")

        # Verify 3 stage-indexed Dumpster Lawyer ('3A4319F1') rules carry category_filter=1 and variations 0, 1, 2
        dumpster_rows = [r for r in f_rows if r[0] == "3A4319F1"]
        self.assertEqual(
            dumpster_rows,
            [
                ["3A4319F1", "F", "mg:920249", "0", "1"],
                ["3A4319F1", "F", "mg:920250", "1", "1"],
                ["3A4319F1", "F", "mg:918072", "2", "1"],
            ],
        )

        # Verify non-'F' hashes have zero duplicates across the entire shipped table
        non_f_hashes = [r[0] for r in self.rows if r[0] not in ("=", "@", "+") and r[1] != "F"]
        self.assertEqual(len(non_f_hashes), len(set(non_f_hashes)))

        # Verify newly upgraded Stranger/Event/Vehicle + scenarioregions.rpf markers have exact3d=True
        # (4,353 MG / 4,008 GS exact3d, and Crystal mg:1091901 snapped from GTAVIMap proxy (-484.38, -161.76)
        # to exact spr_dn_21.zmt card spawn (-485.16, -157.81, 4.94)!)
        exact_mg = sum(1 for m in self.mapgenie["markers"] if m.get("exact3d") is True)
        self.assertEqual(exact_mg, 4353)
        for sample_key in ("mg:1091187", "mg:920303", "mg:918755", "mg:918575", "mg:932980", "mg:932986", "mg:915669"):
            self.assertTrue(self.markers[sample_key].get("exact3d"), f"{sample_key} expected exact3d=True")
        crystal = self.markers["mg:1091901"]
        self.assertTrue(crystal.get("exact3d"))
        self.assertAlmostEqual(crystal["wx"], -485.16, places=2)
        self.assertAlmostEqual(crystal["wy"], -157.81, places=2)
        self.assertAlmostEqual(crystal["wz"], 4.94, places=2)
        # Chastity - Standard (mg:1097809) keeps its Salton spawn (-1168.28, -702.89), NOT the 2899 m 2nd spawn
        chastity = self.markers["mg:1097809"]
        self.assertAlmostEqual(chastity["wx"], -1168.28, places=2)
        self.assertAlmostEqual(chastity["wy"], -702.89, places=2)
        gamersky = json.loads((ROOT / "assets/data/gamersky.json").read_text(encoding="utf-8"))
        exact_gs = sum(1 for m in gamersky["markers"] if m.get("exact3d") is True)
        self.assertEqual(exact_gs, 4008)
        gs_by_id = {m["id"]: m for m in gamersky["markers"]}
        # Check Crystal Gamersky twin is also at (-485.16, -157.81, 4.94)
        crystal_gs = [
            gs_by_id[int(line.split()[0])]
            for line in (ROOT / "assets/data/gamersky_links.txt").read_text(encoding="ascii").splitlines()
            if len(line.split()) == 2 and line.split()[1] == "1091901" and int(line.split()[0]) in gs_by_id
        ]
        self.assertEqual(len(crystal_gs), 1)
        self.assertAlmostEqual(crystal_gs[0]["wx"], -485.16, places=2)
        self.assertAlmostEqual(crystal_gs[0]["wy"], -157.81, places=2)


if __name__ == "__main__":
    unittest.main()
