#!/usr/bin/env python3
"""Adds to the MapGenie source what only the Gamersky map has, so that one map is enough.

Three things, from gamersky.json, gamersky_links.txt (the same object in both sources) and
scripts/data/gamersky_merge.txt (the decisions made by hand):
- the markers without a counterpart become MapGenie markers. They keep their Gamersky ids (none is a
  MapGenie one), so the key of their progress is mg:<Gamersky id>; what is not checked goes to a category
  of its own, away from those the game counts;
- the guides Gamersky wrote for robberies, gang operations and the like go under MapGenie's own text;
- gamersky_links.txt gets the new pairs, the added markers included (<id> <id>).
The texts are those of markers.en/fr/de.json, "gamersky" part; the other languages show English.
Run again after a sync: what an earlier run added is replaced.

    python scripts/merge_gamersky.py [--data assets/data]
"""
import argparse
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
REPEATED = {"en": ("Security:", "Take value:", "Valuables:"), "fr": ("Sécurité :", "Butin :", "Objets de valeur :")}
ROBBERIES = {10286, 10287, 10288, 10289}
GUIDE = {"en": "\n\nGuide (Gamersky):\n", "fr": "\n\nGuide (Gamersky) :\n"}

# Gamersky category -> (group, category) of the merged map. The category keeps the Gamersky id.
EVENTS, MISSIONS, ACTIVITIES, EXTRAS = "Events & Secrets", "Missions", "Activities", "Extras"
CATEGORIES = {
    10279: (EVENTS, "Random Event"), 10362: (EVENTS, "Easter Egg"),
    10308: (EVENTS, "Missing Tourist"), 10311: (EVENTS, "Protest"),
    10358: (MISSIONS, "Main Mission"), 10359: (MISSIONS, "Optional Mission"), 10360: (MISSIONS, "Side Mission"),
    10283: (MISSIONS, "Dunk's Robbery Tip"), 10280: (MISSIONS, "Safehouse"),
    10323: (ACTIVITIES, "Hunting Spot"), 10374: (ACTIVITIES, "Unique Animal"),
    10352: (EXTRAS, "Real-Life Location"), 10355: (EXTRAS, "Player Note"),
}
NOTES, OTHERS = 10355, 10354
SAME_AS_NOTES = {10354, 10356}  # miscellaneous, route notes
CATEGORIES[OTHERS] = (EXTRAS, "Other Find (unverified)")
GROUPS = {EVENTS: (900001, "ff5e7e"), MISSIONS: (900002, "c070ff"), EXTRAS: (900003, "a0b0c8")}
# Where a guide is worth having under MapGenie's text
GUIDE_CATEGORIES = {10281, 10282, 10284, 10285, 10286, 10287, 10288, 10289, 10291, 10320}

NAMES = {
    "fr": {EVENTS: "Événements et secrets", MISSIONS: "Missions", EXTRAS: "Suppléments", "Random Event": "Événement aléatoire",
           "Easter Egg": "Easter egg", "Missing Tourist": "Touriste disparu", "Protest": "Manifestation",
           "Main Mission": "Mission principale", "Optional Mission": "Mission facultative", "Side Mission": "Mission secondaire",
           "Dunk's Robbery Tip": "Tuyau de braquage de Dunk", "Safehouse": "Planque", "Hunting Spot": "Zone de chasse",
           "Unique Animal": "Animal unique", "Real-Life Location": "Lieu réel", "Player Note": "Note de joueur",
           "Other Find (unverified)": "Autre trouvaille (non vérifiée)"},
    "de": {EVENTS: "Ereignisse & Geheimnisse", MISSIONS: "Missionen", EXTRAS: "Extras", "Random Event": "Zufallsereignis",
           "Easter Egg": "Easter Egg", "Missing Tourist": "Vermisster Tourist", "Protest": "Protest",
           "Main Mission": "Hauptmission", "Optional Mission": "Optionale Aufgabe", "Side Mission": "Nebenmission",
           "Dunk's Robbery Tip": "Überfalltipp von Dunk", "Safehouse": "Safehouse", "Hunting Spot": "Jagdgebiet",
           "Unique Animal": "Einzigartiges Tier", "Real-Life Location": "Reales Vorbild", "Player Note": "Hinweis von Spielern",
           "Other Find (unverified)": "Weiterer Fund (ungeprüft)"},
    "es": {EVENTS: "Eventos y secretos", MISSIONS: "Misiones", EXTRAS: "Extras", "Random Event": "Evento aleatorio",
           "Easter Egg": "Easter egg", "Missing Tourist": "Turista desaparecido", "Protest": "Protesta",
           "Main Mission": "Misión principal", "Optional Mission": "Misión opcional", "Side Mission": "Misión secundaria",
           "Dunk's Robbery Tip": "Soplo de atraco de Dunk", "Safehouse": "Piso franco", "Hunting Spot": "Zona de caza",
           "Unique Animal": "Animal único", "Real-Life Location": "Lugar real", "Player Note": "Nota de jugador",
           "Other Find (unverified)": "Otro hallazgo (sin verificar)"},
    "it": {EVENTS: "Eventi e segreti", MISSIONS: "Missioni", EXTRAS: "Extra", "Random Event": "Evento casuale",
           "Easter Egg": "Easter egg", "Missing Tourist": "Turista scomparso", "Protest": "Protesta",
           "Main Mission": "Missione principale", "Optional Mission": "Missione facoltativa", "Side Mission": "Missione secondaria",
           "Dunk's Robbery Tip": "Soffiata di Dunk", "Safehouse": "Rifugio", "Hunting Spot": "Zona di caccia",
           "Unique Animal": "Animale unico", "Real-Life Location": "Luogo reale", "Player Note": "Nota di un giocatore",
           "Other Find (unverified)": "Altra scoperta (non verificata)"},
    "pl": {EVENTS: "Zdarzenia i sekrety", MISSIONS: "Misje", EXTRAS: "Dodatki", "Random Event": "Zdarzenie losowe",
           "Easter Egg": "Easter egg", "Missing Tourist": "Zaginiony turysta", "Protest": "Protest",
           "Main Mission": "Misja główna", "Optional Mission": "Misja opcjonalna", "Side Mission": "Misja poboczna",
           "Dunk's Robbery Tip": "Cynk Dunka o napadzie", "Safehouse": "Kryjówka", "Hunting Spot": "Teren łowiecki",
           "Unique Animal": "Unikatowe zwierzę", "Real-Life Location": "Prawdziwe miejsce", "Player Note": "Notatka gracza",
           "Other Find (unverified)": "Inne znalezisko (niesprawdzone)"},
    "pt-BR": {EVENTS: "Eventos e segredos", MISSIONS: "Missões", EXTRAS: "Extras", "Random Event": "Evento aleatório",
              "Easter Egg": "Easter egg", "Missing Tourist": "Turista desaparecido", "Protest": "Protesto",
              "Main Mission": "Missão principal", "Optional Mission": "Missão opcional", "Side Mission": "Missão secundária",
              "Dunk's Robbery Tip": "Dica de assalto do Dunk", "Safehouse": "Esconderijo", "Hunting Spot": "Área de caça",
              "Unique Animal": "Animal único", "Real-Life Location": "Local real", "Player Note": "Nota de jogador",
              "Other Find (unverified)": "Outro achado (não verificado)"},
    "ru": {EVENTS: "События и секреты", MISSIONS: "Задания", EXTRAS: "Дополнительно", "Random Event": "Случайное событие",
           "Easter Egg": "Пасхалка", "Missing Tourist": "Пропавший турист", "Protest": "Протест",
           "Main Mission": "Основное задание", "Optional Mission": "Дополнительное задание", "Side Mission": "Побочное задание",
           "Dunk's Robbery Tip": "Наводка Данка", "Safehouse": "Убежище", "Hunting Spot": "Охотничье угодье",
           "Unique Animal": "Уникальное животное", "Real-Life Location": "Реальное место", "Player Note": "Заметка игрока",
           "Other Find (unverified)": "Другая находка (не проверено)"},
}


def read_json(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def read_links(path):
    """(comment lines, {Gamersky id: MapGenie id}) of gamersky_links.txt."""
    head, links = [], {}
    for line in path.read_text(encoding="utf-8-sig").splitlines():
        if line.startswith("#"):
            head.append(line)
        elif line.strip():
            a, b = line.split()
            links[int(a)] = int(b)
    return head, links


def read_decisions(path):
    links, skipped = {}, set()
    for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        fields = line.split("|")[0].split()
        if not fields or line.startswith("#"):
            continue
        if fields[0] == "link" and len(fields) == 3:
            links[int(fields[1])] = int(fields[2])
        elif fields[0] == "skip" and len(fields) == 2:
            skipped.add(int(fields[1]))
        else:
            raise SystemExit(f"{path}:{number}: cannot read: {line}")
    return links, skipped


def without_guide(text, lang):
    if text.startswith(GUIDE[lang].lstrip()):
        return ""
    return text.split(GUIDE[lang])[0]


def with_guide(text, guide, lang):
    return text + GUIDE[lang] + guide if text else GUIDE[lang].lstrip() + guide


def guide_only(text, lang, robbery):
    """The guide without what MapGenie's text says already: the security, the value and, for a robbery, the loot."""
    known = REPEATED[lang] if robbery else REPEATED[lang][:2]
    kept, dropping = [], False
    for line in text.split("\n"):
        if any(line.startswith(k) for k in known):
            dropping = True
        elif dropping and re.match(r"\d+\s*\.|.{2,60}:", line):
            dropping = False
        if not dropping:
            kept.append(line)
    return "\n".join(kept).strip()


def write_marker_file(path, data):
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        json.dump(data, f, ensure_ascii=False, indent=1, sort_keys=True)
        f.write("\n")


def _remove_merged_entries(mapgenie: dict, added_categories: set) -> set:
    before = {m["id"] for m in mapgenie["markers"] if m["catId"] in added_categories}
    mapgenie["markers"] = [m for m in mapgenie["markers"] if m["catId"] not in added_categories]
    for group in mapgenie["groups"]:
        group["categories"] = [c for c in group["categories"] if c["id"] not in added_categories]
    mapgenie["groups"] = [g for g in mapgenie["groups"] if g["name"] not in GROUPS]
    return before


def _strip_previous_merge(mapgenie: dict, links: dict, more: dict) -> tuple[set, dict, dict]:
    before = _remove_merged_entries(mapgenie, set(CATEGORIES))
    cleaned_links = {a: b for a, b in links.items() if b not in before}
    cleaned_links.update(more)
    by_id = {m["id"]: m for m in mapgenie["markers"]}
    wrong = [(a, b) for a, b in cleaned_links.items() if b not in by_id]
    if wrong:
        raise SystemExit(f"pairs whose MapGenie marker is gone: {wrong}")
    return before, cleaned_links, by_id


def _add_merged_groups_and_categories(gamersky: dict, mapgenie: dict) -> None:
    colors = {c["id"]: c["color"] for g in gamersky["groups"] for c in g["categories"]}
    pictures = {c["name"]: c["iconRect"] for g in mapgenie["groups"] for c in g["categories"]}
    groups = {g["name"]: g for g in mapgenie["groups"]}
    for name, (group_id, color) in GROUPS.items():
        groups[name] = {"id": group_id, "name": name, "color": color, "categories": []}
        mapgenie["groups"].append(groups[name])
    for category_id, (group, name) in CATEGORIES.items():
        groups[group]["categories"].append({
            "id": category_id,
            "name": name,
            "color": colors[category_id],
            "iconRect": pictures["Curiosity"],
        })


def _resolve_merged_category(cat_id: int) -> int:
    if cat_id in SAME_AS_NOTES:
        return NOTES
    return cat_id if cat_id in CATEGORIES else OTHERS


def _build_merged_marker_entry(m: dict, english: dict) -> dict:
    entry = {
        "id": m["id"],
        "catId": _resolve_merged_category(m["catId"]),
        "title": english["title"],
        "desc": english.get("desc", ""),
        "tx": m["tx"],
        "ty": m["ty"],
        "wx": m["wx"],
        "wy": m["wy"],
    }
    if "wz" in m:
        entry["wz"] = m["wz"]
    if m.get("exact3d"):
        entry["exact3d"] = True
    return entry


def _append_unlinked_gamersky_markers(
    gamersky: dict, mapgenie: dict, by_id: dict, before: set, links: dict, skipped: set, files: dict, texts: dict
) -> int:
    for lang in ("fr", "de"):
        for marker_id in before:
            files[lang].setdefault("markers", {}).pop(str(marker_id), None)
    count = 0
    for m in sorted(gamersky["markers"], key=lambda item: item["id"]):
        if m["id"] in links or m["id"] in skipped:
            continue
        if m["id"] in by_id:
            raise SystemExit(f"Gamersky id already used by a MapGenie marker: {m['id']}")
        key = str(m["id"])
        english = texts["en"].get(key)
        if not english or not english.get("title"):
            raise SystemExit(f"no English text for the Gamersky marker {key}")
        mapgenie["markers"].append(_build_merged_marker_entry(m, english))
        for lang in ("fr", "de"):
            if key in texts[lang]:
                files[lang]["markers"][key] = dict(texts[lang][key])
        links[m["id"]] = m["id"]
        count += 1
    return count


def _strip_existing_guides(by_id: dict, files: dict) -> None:
    for m in by_id.values():
        m["desc"] = without_guide(m["desc"], "en")
    for entry in files["fr"]["markers"].values():
        if "desc" in entry:
            entry["desc"] = without_guide(entry["desc"], "fr")


def _apply_french_guide(files: dict, texts: dict, gs_id: int, target_id: int, own: str, robbery: bool) -> None:
    french = texts["fr"].get(str(gs_id), {}).get("desc", "")
    if own:
        french = guide_only(french, "fr", robbery)
    if french:
        entry = files["fr"]["markers"].setdefault(str(target_id), {})
        base = entry.get("desc") or own.replace("**", "").replace("||", "")
        entry["desc"] = with_guide(base, french, "fr")


def _apply_gamersky_guides(gamersky: dict, by_id: dict, links: dict, files: dict, texts: dict) -> int:
    _strip_existing_guides(by_id, files)
    category_of = {m["id"]: m["catId"] for m in gamersky["markers"]}
    guides = 0
    done = set()
    ordered = sorted(links, key=lambda a: -len(texts["en"].get(str(a), {}).get("desc", "")))
    for a in ordered:
        target = by_id.get(links[a])
        english = texts["en"].get(str(a), {}).get("desc", "")
        if target is None or not english or target["id"] in done:
            continue
        if category_of[a] not in GUIDE_CATEGORIES and target["desc"]:
            continue
        robbery = category_of[a] in ROBBERIES
        own = target["desc"]
        if own:
            english = guide_only(english, "en", robbery)
        if not english:
            continue
        done.add(target["id"])
        guides += 1
        target["desc"] = with_guide(own, english, "en")
        _apply_french_guide(files, texts, a, target["id"], own, robbery)
    return guides


def _write_localized_merged_names(data: Path, files: dict) -> None:
    for lang, names in NAMES.items():
        for group in (EVENTS, MISSIONS, EXTRAS):
            files[lang].setdefault("groups", {})[group] = names[group]
        for _, category in CATEGORIES.values():
            files[lang].setdefault("categories", {})[category] = names[category]
        write_marker_file(data / f"markers.{lang}.json", files[lang])


def merge(data: Path, decisions: Path):
    gamersky, mapgenie = read_json(data / "gamersky.json"), read_json(data / "mapgenie.json")
    head, links = read_links(data / "gamersky_links.txt")
    more, skipped = read_decisions(decisions)

    before, links, by_id = _strip_previous_merge(mapgenie, links, more)
    files = {lang: read_json(data / f"markers.{lang}.json") for lang in ["en", *NAMES]}
    texts = {lang: files[lang].get("gamersky", {}).get("markers", {}) for lang in ("en", "fr", "de")}

    _add_merged_groups_and_categories(gamersky, mapgenie)
    count = _append_unlinked_gamersky_markers(gamersky, mapgenie, by_id, before, links, skipped, files, texts)
    guides = _apply_gamersky_guides(gamersky, by_id, links, files, texts)

    (data / "mapgenie.json").write_bytes(
        json.dumps(mapgenie, ensure_ascii=False, separators=(",", ":")).encode("utf-8") + b"\n")
    order = {m["id"]: i for i, m in enumerate(gamersky["markers"])}
    lines = head + [f"{a} {links[a]}" for a in sorted(links, key=order.__getitem__)]
    (data / "gamersky_links.txt").write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")

    _write_localized_merged_names(data, files)
    print(f"{count} markers added to mapgenie.json, {guides} guides, {len(links)} pairs, {len(skipped)} left out")
    return count, guides


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--data", type=Path, default=ROOT / "assets" / "data")
    ap.add_argument("--decisions", type=Path, default=ROOT / "scripts" / "data" / "gamersky_merge.txt")
    args = ap.parse_args()
    merge(args.data, args.decisions)


if __name__ == "__main__":
    main()
