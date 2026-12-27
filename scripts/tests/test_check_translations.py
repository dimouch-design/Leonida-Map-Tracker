"""python -m unittest discover -s scripts/tests"""
import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import check_translations  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent.parent
EN = "@name = English\n@locale = en-US\nmenu.title = Menu\nsync.toast = Synced: +%d collected\nspaced = \" Pinned \"\n"
FR = "@name = Français\n@locale = fr-FR\nmenu.title = Menu\nsync.toast = Synchronisé : +%d\nspaced = \" Épinglé \"\n"
DATASET = {"groups": [], "markers": [{"id": 5, "title": "Gold watch", "desc": ""}]}


class CheckTranslationsTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.data = Path(self.tmp.name)
        (self.data / "lang").mkdir()
        self.write("lang/en.txt", EN)
        self.write("lang/fr.txt", FR)
        self.write("mapgenie.json", json.dumps(DATASET))

    def tearDown(self):
        self.tmp.cleanup()

    def write(self, name, text, encoding="utf-8"):
        (self.data / name).write_bytes(text.encode(encoding) if isinstance(text, str) else text)

    def run_check(self):
        findings = check_translations.check(self.data)
        errors = [f for f in findings if f[0] == "ERROR"]
        return findings, errors

    def assert_error(self, needle):
        _, errors = self.run_check()
        self.assertTrue(any(needle in f[2] for f in errors), f"no error with {needle!r}: {errors}")
        self.assertEqual(check_translations.main([str(self.data)]), 1)

    def test_valid_files_pass(self):
        findings, errors = self.run_check()
        self.assertEqual(errors, [])
        self.assertEqual(check_translations.main([str(self.data)]), 0)

    def test_repository_data_passes(self):
        self.assertEqual(check_translations.main([str(ROOT / "assets" / "data")]), 0)

    def test_incomplete_language_is_only_info(self):
        self.write("lang/es.txt", "﻿@name = Español\r\nmenu.title = Menú\r\n")
        findings, errors = self.run_check()
        self.assertEqual(errors, [])
        self.assertTrue(any(f[0] == "INFO" and f[1].endswith("es.txt") and "2 " in f[2] for f in findings))
        self.assertEqual(check_translations.main([str(self.data)]), 0)

    def test_gamersky_links(self):
        self.write("gamersky.json", json.dumps({"groups": [], "markers": [{"id": 7}, {"id": 8}]}))
        self.write("markers.xx.json", "{}")
        self.write("gamersky_links.txt", "# comment\n7 5\n")
        self.assertEqual(self.run_check()[1], [])
        self.write("gamersky_links.txt", "7 5\n7 5\n")
        self.assert_error("twice")
        self.write("gamersky_links.txt", "7 6\n")
        self.assert_error("a Gamersky id and a MapGenie id")

    def test_missing_name(self):
        self.write("lang/es.txt", "menu.title = Menú\n")
        self.assert_error("@name")

    def test_line_without_equals(self):
        self.write("lang/es.txt", "@name = Español\nmenu.title Menú\n")
        self.assert_error("no '='")

    def test_duplicate_key(self):
        self.write("lang/es.txt", "@name = Español\nmenu.title = A\nmenu.title = B\n")
        self.assert_error("duplicate key menu.title")

    def test_unknown_key(self):
        self.write("lang/es.txt", "@name = Español\nmenu.titel = Menú\n")
        self.assert_error("unknown key menu.titel")

    def test_empty_translation(self):
        self.write("lang/es.txt", "@name = Español\nmenu.title =\n")
        self.assert_error("menu.title")

    def test_quoted_empty_translation_is_allowed(self):
        self.write("lang/es.txt", "@name = Español\nmenu.title = \"\"\n")
        _, errors = self.run_check()
        self.assertEqual(errors, [])

    def test_format_mismatch(self):
        self.write("lang/es.txt", "@name = Español\nsync.toast = Sincronizado: +%s\n")
        self.assert_error("sync.toast")

    def test_format_order_matters(self):
        self.write("lang/en.txt", EN + "two = %d of %s\n")
        self.write("lang/fr.txt", FR + "two = %d sur %s\n")
        self.write("lang/es.txt", "@name = Español\ntwo = %s de %d\n")
        self.assert_error("two")

    def test_not_utf8(self):
        self.write("lang/es.txt", "@name = Español\n", encoding="latin-1")
        self.assert_error("UTF-8")

    def test_french_must_be_complete(self):
        self.write("lang/fr.txt", "@name = Français\nmenu.title = Menu\n")
        self.assert_error("fr.txt")

    def test_markers_invalid_json(self):
        self.write("markers.es.json", "{ not json")
        self.assert_error("JSON")

    def test_markers_unknown_id(self):
        self.write("markers.es.json", json.dumps({"language": "es", "markers": {"77": {"title": "x"}}}))
        self.assert_error("unknown marker 77")

    def test_markers_known_id_pass(self):
        self.write("markers.es.json", json.dumps({"language": "es", "markers": {"5": {"title": "Reloj de oro"}}}))
        _, errors = self.run_check()
        self.assertEqual(errors, [])

    def test_gamersky_part_has_its_own_ids(self):
        self.write("gamersky.json", json.dumps({"markers": [{"id": 900, "title": "彩蛋"}]}))
        self.write("markers.es.json", json.dumps({"language": "es", "gamersky": {"markers": {"900": {"title": "x"}}}}))
        _, errors = self.run_check()
        self.assertEqual(errors, [])
        self.write("markers.es.json", json.dumps({"language": "es", "gamersky": {"markers": {"5": {"title": "x"}}}}))
        self.assert_error("unknown marker 5 (not in gamersky.json)")
        self.write("markers.es.json", json.dumps({"language": "es", "gamersky": []}))
        self.assert_error('"gamersky" must be an object')


if __name__ == "__main__":
    unittest.main()
