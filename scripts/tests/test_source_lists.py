"""CMakeLists.txt builds the same programs, from the same sources, as build-fr/compile-local.cmd.

Nobody here builds with CMake and GitHub does not either: a source missing from it would go unseen.
"""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def from_script():
    out = {}
    for line in (ROOT / "build-fr/compile-local.cmd").read_text(encoding="utf-8").splitlines():
        if not line.startswith("cl "):
            continue
        name = re.search(r"/(?:Fe:|OUT:)(\w+)\.(?:exe|asi)", line)[1]
        out[name] = set(re.findall(r"(\w+)\.(?:cpp|obj)\b", line))
    return out


def from_cmake():
    text = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
    for items, body in re.findall(r"foreach\(check IN ITEMS ([\w ]+)\)(.*?)endforeach\(\)", text, re.S):
        text += "".join(body.replace("${check}", item) for item in items.split())
    text = re.sub(r"add_executable\(\w+\$\{check\}.*?\)", "", text)
    return {name: set(re.findall(r"(\w+)\.cpp\b", sources))
            for name, sources in re.findall(r"add_(?:library|executable)\((\w+)(.*?)\)", text, re.S)}


class SourceLists(unittest.TestCase):
    def test_same_sources(self):
        script, cmake = from_script(), from_cmake()
        self.assertEqual(set(script), set(cmake))
        for name in script:
            with self.subTest(name):
                self.assertEqual(script[name], cmake[name])

    def test_the_mod_has_every_source(self):
        files = {p.stem for p in (ROOT / "native-overlay/src").glob("*.cpp")}
        self.assertEqual(files, from_script()["LeonidaNativeMap"])


if __name__ == "__main__":
    unittest.main()
