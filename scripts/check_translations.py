"""Checks the translation files, as the mod reads them (same rules as native-overlay/src/ui_strings.cpp).

    python scripts/check_translations.py [assets/data]

Exit code 0 when there is no error. One line per finding:
  ERROR <file>: <problem>            the file must be fixed
  INFO  <file>: <n> keys missing     those texts are shown in English
Standard library only, so GitHub can run it on every pull request (.github/workflows/translations.yml).
"""

import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
MAINTAINED_COMPLETE = ("fr",)  # languages that must have every key
SPEC_CHARS = set("-+ #0123456789.*hlLzjt")


def format_specs(text):
    """Ordered printf conversions of a text, "%%" left out (as lmap::formatSpecs)."""
    specs, i = [], 0
    while i < len(text):
        if text[i] != "%":
            i += 1
            continue
        if i + 1 < len(text) and text[i + 1] == "%":
            i += 2
            continue
        j = i + 1
        while j < len(text) and text[j] in SPEC_CHARS:
            j += 1
        if j < len(text):
            j += 1
        specs.append(text[i:j])
        i = j
    return specs


def unescape(text):
    return re.sub(r"\\([n\\])", lambda m: "\n" if m[1] == "n" else "\\", text)


def parse_language_file(path):
    """Returns (name, entries, problems) or raises ValueError when the file is not UTF-8."""
    raw = path.read_bytes()
    try:
        text = raw.decode("utf-8-sig")
    except UnicodeDecodeError as error:
        raise ValueError(f"not UTF-8 ({error.reason} at byte {error.start})") from None
    name, entries, problems = None, {}, []
    for number, line in enumerate(text.split("\n"), 1):
        line = line.strip(" \t\r")
        if not line or line.startswith("#"):
            continue
        if "=" not in line:
            problems.append(f"line {number}: no '='")
            continue
        key, value = line.split("=", 1)
        key, value = key.strip(" \t"), value.strip(" \t")
        quoted = len(value) >= 2 and value[0] == '"' and value[-1] == '"'
        if quoted:
            value = value[1:-1]
        value = unescape(value)
        if key and not key.startswith("@") and not value and not quoted:
            problems.append(f"line {number}: {key} is empty (write \"\" for an empty text on purpose)")
            continue
        if not key:
            problems.append(f"line {number}: empty key")
        elif key == "@name":
            name = value
        elif key == "@locale":
            pass
        elif key in entries:
            problems.append(f"line {number}: duplicate key {key}")
            entries[key] = value
        else:
            entries[key] = value
    return name, entries, problems


def check_marker_texts(findings, path, data, known_ids, source):
    """The names and texts of one source (mapgenie.json or gamersky.json) in a markers.<code>.json."""
    for part in ("groups", "categories"):
        if not isinstance(data.get(part, {}), dict):
            findings.append(("ERROR", str(path), f"\"{part}\" must be an object"))
    markers = data.get("markers", {})
    if not isinstance(markers, dict):
        findings.append(("ERROR", str(path), "\"markers\" must be an object"))
        return
    for marker_id, entry in markers.items():
        if known_ids is not None and marker_id not in known_ids:
            findings.append(("ERROR", str(path), f"unknown marker {marker_id} (not in {source})"))
        if not isinstance(entry, dict):
            findings.append(("ERROR", str(path), f"marker {marker_id}: must be an object"))


def check(data_dir):
    """List of (level, file, message), level "ERROR" or "INFO"."""
    data_dir = Path(data_dir)
    lang_dir = data_dir / "lang"
    findings = []
    reference_path = lang_dir / "en.txt"
    try:
        _, reference, ref_problems = parse_language_file(reference_path)
    except (OSError, ValueError) as error:
        return [("ERROR", str(reference_path), f"cannot read the reference file: {error}")]
    findings += [("ERROR", str(reference_path), p) for p in ref_problems]

    for path in sorted(lang_dir.glob("*.txt")):
        if path.name == "en.txt":
            continue
        try:
            name, entries, problems = parse_language_file(path)
        except ValueError as error:
            findings.append(("ERROR", str(path), str(error)))
            continue
        findings += [("ERROR", str(path), p) for p in problems]
        if not name:
            findings.append(("ERROR", str(path), "@name is missing (the name shown in the language menu)"))
        for key, value in entries.items():
            if key not in reference:
                findings.append(("ERROR", str(path), f"unknown key {key} (not in en.txt)"))
            elif format_specs(value) != format_specs(reference[key]):
                findings.append(("ERROR", str(path), f"{key}: the %-codes must be {format_specs(reference[key])} "
                                                     f"in this order, found {format_specs(value)}"))
        missing = [k for k in reference if k not in entries]
        if missing and path.stem in MAINTAINED_COMPLETE:
            findings.append(("ERROR", str(path), f"{path.name} must have every key: {len(missing)} missing "
                                                 f"({', '.join(missing[:5])})"))
        elif missing:
            findings.append(("INFO", str(path), f"{len(missing)} keys missing, English shown"))

    marker_files = sorted(data_dir.glob("markers.*.json"))
    known_ids = gamersky_ids = None
    if marker_files and (data_dir / "gamersky.json").exists():
        try:
            dataset = json.loads((data_dir / "gamersky.json").read_text(encoding="utf-8-sig"))
            gamersky_ids = {str(m["id"]) for m in dataset.get("markers", [])}
        except (OSError, ValueError) as error:
            findings.append(("ERROR", str(data_dir / "gamersky.json"), f"cannot read the marker data: {error}"))
    if marker_files:
        try:
            dataset = json.loads((data_dir / "mapgenie.json").read_text(encoding="utf-8-sig"))
            known_ids = {str(m["id"]) for m in dataset.get("markers", [])}
        except (OSError, ValueError) as error:
            findings.append(("ERROR", str(data_dir / "mapgenie.json"), f"cannot read the marker data: {error}"))
    links = data_dir / "gamersky_links.txt"
    if links.exists() and known_ids is not None and gamersky_ids is not None:
        seen = set()
        for number, line in enumerate(links.read_text(encoding="utf-8-sig").splitlines(), 1):
            fields = line.split()
            if not fields or line.startswith("#"):
                continue
            if len(fields) != 2 or fields[0] not in gamersky_ids or fields[1] not in known_ids:
                findings.append(("ERROR", str(links), f"line {number}: must be a Gamersky id and a MapGenie id"))
            elif fields[0] in seen:
                findings.append(("ERROR", str(links), f"line {number}: {fields[0]} is there twice"))
            seen.add(fields[0])
    for path in marker_files:
        try:
            data = json.loads(path.read_text(encoding="utf-8-sig"))
        except (UnicodeDecodeError, ValueError) as error:
            findings.append(("ERROR", str(path), f"invalid JSON: {error}"))
            continue
        if not isinstance(data, dict):
            findings.append(("ERROR", str(path), "invalid JSON: the file must be one object"))
            continue
        check_marker_texts(findings, path, data, known_ids, "mapgenie.json")
        if "gamersky" in data:
            if isinstance(data["gamersky"], dict):
                check_marker_texts(findings, path, data["gamersky"], gamersky_ids, "gamersky.json")
            else:
                findings.append(("ERROR", str(path), "\"gamersky\" must be an object"))
    return findings


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    data_dir = Path(argv[0]) if argv else ROOT / "assets" / "data"
    findings = check(data_dir)
    for level, path, message in findings:
        print(f"{level:<5} {path}: {message}")
    errors = sum(1 for f in findings if f[0] == "ERROR")
    print(f"{errors} error(s)")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
