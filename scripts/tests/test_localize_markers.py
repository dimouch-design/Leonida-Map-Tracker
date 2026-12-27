import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from bpe_tokenizer import BpeTokenizer  # noqa: E402
from localize_markers import localized_title, loops  # noqa: E402
from marker_labels import LANGUAGES  # noqa: E402
from split_marker_texts import write_markers_file  # noqa: E402


class LocalizeMarkersTest(unittest.TestCase):
    def test_titles(self):
        es = LANGUAGES["es"]
        self.assertEqual(localized_title("Otis Adams - Teal", True, es), "Otis Adams – Verde azulado")
        self.assertEqual(localized_title("Otis Adams - Teal", False, es), "Otis Adams - Teal")
        self.assertEqual(localized_title("Basketball Hoop 12 - Vice-Dale County", False, es),
                         "Canasta de baloncesto 12 - Vice-Dale County")
        self.assertEqual(localized_title("Mattresses 3", False, LANGUAGES["pl"]), "Materac 3")
        self.assertEqual(localized_title("ATM (Towable) 4", False, LANGUAGES["it"]), "Bancomat trainabile 4")
        self.assertEqual(localized_title("Aline's Thrift Store", False, es), "Aline's Thrift Store")

    def test_every_language_has_every_part(self):
        keys = set(LANGUAGES["es"])
        for code, tables in LANGUAGES.items():
            self.assertEqual(set(tables), keys, code)
            self.assertEqual(set(tables["HEADINGS"]), set(LANGUAGES["es"]["HEADINGS"]), code)
            self.assertEqual(set(tables["LABELS"]), set(LANGUAGES["es"]["LABELS"]), code)
            self.assertIn("{a}", tables["ROUTE"])

    def test_rewriting_keeps_the_gamersky_part(self):
        import json
        import tempfile
        with tempfile.TemporaryDirectory() as d:
            path = Path(d) / "markers.xx.json"
            write_markers_file(path, "xx", {}, {}, {}, {"groups": {"重要": "Key"}})
            write_markers_file(path, "xx", {"Style": "Stil"}, {}, {})
            data = json.loads(path.read_text(encoding="utf-8"))
            self.assertEqual(data["groups"], {"Style": "Stil"})
            self.assertEqual(data["gamersky"], {"groups": {"重要": "Key"}})

    def test_loops(self):
        self.assertTrue(loops("Tipo: Van Van Van Van"))
        self.assertTrue(loops("salon Celosa Hair Hair Hair Nail"))
        self.assertFalse(loops("Dentro del lote de Slater Towing Inc"))

    def test_bpe(self):
        import tempfile
        with tempfile.TemporaryDirectory() as d:
            codes = Path(d) / "bpe.model"
            codes.write_text("#version: 0.2\nt h\nth e</w>\na n</w>\n", encoding="utf-8")
            bpe = BpeTokenizer(codes)
            self.assertEqual(bpe.encode("the man."), ["the", "m@@", "an", "."])
            self.assertEqual(BpeTokenizer.decode(["Na", "kr@@", "ześle", "."]), "Na krześle.")


if __name__ == "__main__":
    unittest.main()
