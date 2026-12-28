"""Safes follow their illegal operation, race circuits are ticked once every race is won (1.13)."""
import json
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))
from game_item_rules import atm_lines, build_matches, circuit_lines, joaat, lab_lines, load_item_table, safe_lines  # noqa: E402


class SafesAndCircuits(unittest.TestCase):
    def setUp(self):
        self.mapgenie = json.loads((ROOT / "assets/data/mapgenie.json").read_text(encoding="utf-8"))
        self.category = {c["id"]: c["name"] for g in self.mapgenie["groups"] for c in g["categories"]}
        self.group = {c["id"]: g["name"] for g in self.mapgenie["groups"] for c in g["categories"]}
        self.marker = {"mg:%d" % m["id"]: m for m in self.mapgenie["markers"]}

    def test_every_safe_has_its_operation(self):
        lines = [line.split() for line in safe_lines(self.mapgenie)]
        safes = {key for key, m in self.marker.items() if self.category[m["catId"]] == "Safe"}
        self.assertEqual(len(safes), 40)
        self.assertEqual({p[2] for p in lines}, safes)
        self.assertEqual(len(lines), 40)
        for plus, operation, _safe in lines:
            self.assertEqual(plus, "+")
            self.assertEqual(self.group[self.marker[operation]["catId"]], "Illegal Operations")

    def test_known_safes(self):
        owner = {p[2]: self.marker[p[1]]["title"] for p in (line.split() for line in safe_lines(self.mapgenie))}
        self.assertEqual(owner["mg:1090304"], "Industrial Weed Grow")      # the farthest from its marker, 105 m
        self.assertEqual(owner["mg:1090328"], "Brooks Boatworks")          # the only one without "Key Valuable"
        self.assertEqual(owner["mg:1090294"], "Nova Auto Junkyard")
        self.assertEqual(owner["mg:1090302"], "Illegal Goods Store")

    def test_operation_named_otherwise_by_save_garage(self):
        matched, _ = build_matches([(1, "M7 Compound")], {1: "gang_operations"}, self.mapgenie)
        self.assertEqual([m["title"] for _n, m, _c in matched], ["Nova Auto Junkyard"])

    def test_circuits(self):
        lines = [line.split() for line in circuit_lines(self.mapgenie)]
        needed = {p[2]: int(p[3]) for p in lines if p[1] == "v"}
        self.assertEqual(needed, {"vcgroup": 9, "thrillbillymudclubgroup": 8, "gellhornracewaygroup": 11,
                                  "hamletboonespeedwaygroup": 2, "ambrosiagroup": 2, "lcgroup": 8})
        self.assertEqual({int(p[0], 16) for p in lines if p[1] == "v"}, {joaat(name) for name in needed})
        markers = {}
        for p in lines:
            if p[0] == "=":
                markers.setdefault(p[1], set()).add(p[2])
        self.assertEqual({name: len(keys) for name, keys in markers.items()}, needed)
        self.assertEqual({self.category[self.marker[k]["catId"]] for k in markers["lcgroup"]}, {"Animal Crackers"})

    def test_shipped_table_has_them(self):
        path = ROOT / "assets/data/game_items.txt"
        shipped = set(path.read_text(encoding="ascii").splitlines())
        for line in safe_lines(self.mapgenie) + circuit_lines(self.mapgenie):
            self.assertIn(line, shipped)
        items, _sets, _members = load_item_table(path)
        self.assertEqual(sum(1 for kind, _key in items.values() if kind == "g"), 40)

    def test_towable_atms(self):
        lines = [line.split() for line in atm_lines(self.mapgenie)]
        self.assertEqual([p for p in lines if p[0] != "@"], [["%08X" % joaat("atmrobberylocations"), "x", "atm_tow"]])
        towable = {key for key, m in self.marker.items() if self.category[m["catId"]] == "ATM (Towable)"}
        self.assertEqual({p[2] for p in lines if p[0] == "@"}, towable)
        self.assertEqual(len(towable), 127)

    def test_labs(self):
        lines = [line.split() for line in lab_lines(self.mapgenie)]
        labs = {key for key, m in self.marker.items() if self.category[m["catId"]] == "Kitty Litter Lab"}
        self.assertEqual(len(labs), 20)
        self.assertEqual(len(lines), 20)
        self.assertTrue(all(len(p) == 3 and p[1] == "b" for p in lines))
        self.assertEqual({p[2] for p in lines}, labs)
        self.assertEqual(len({p[0] for p in lines}), 20)

    def test_probe_reads_atms_and_labs(self):
        text = (ROOT / "assets/data/stat_probe.txt").read_text(encoding="utf-8")
        self.assertIn("act.atm.robbed.atmrobberylocations int 0x%08X 0x%08X 0x%08X"
                      % (joaat("robbed"), joaat("atmrobberylocations"), joaat("story000")), text)
        self.assertIn("act.count_side_tasks int 0x%08X 0x00000000 0x%08X" % (joaat("sidetaskscompleted"), joaat("story000")), text)
        self.assertIn(" 0x%08X\n" % joaat("ao_deal_t_synth"), text)


if __name__ == "__main__":
    unittest.main()
