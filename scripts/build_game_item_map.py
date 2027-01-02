"""Build data/game_items.txt: game collectible id -> MapGenie progress key.

The ids and their names come from Save Garage (https://github.com/NotHGM/save-garage, GPL-3):
its engine lists the game's collectibles, cards, weapon kits and gang locations, and its
ui/map/places.json (jeanropke's interactive map data) gives exact positions for the doubloons and
part of the basketball hoops. Give its checkout with --save-garage; nothing of it is copied
into this repository except the ids that end up in the generated table, which is therefore
distributed under GPL-3 (see assets/data/game_items.LICENSE.md).

The link from each id to a marker of the map is made here, with the rules of game_item_rules.py.

Line format: <id as 8 hex digits> <c|w|s|p> <progress key, set name or pool name>
  c = collectible, asked to the game with _COLLECTABLE_GET_NUM_FOUND
  g = gang location, asked to the game through its "ganglocationcleared" stat
  k = weapon kit, asked to the game through the story characters' inventories
  w = item only learnt from a tracker plugin's UDP feed or a save (none at the moment)
  s = member of a set; "= <set name> <progress key>" lines give the markers to tick once every
      member of the set is found
  p = item with no name in common with the map; "@ <pool name> <progress key>" lines list the
      pool's markers. When the game starts reporting such an item as found during play, the mod
      ticks the nearest uncollected marker of the pool around the player (checked in game on
      AHOL street art: the announcement comes with the player 3 to 5 m from the right marker)
"""

import argparse
import json
import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))  # also when run with python -I
from game_item_rules import (  # noqa: E402
    activity_lines,
    atm_lines,
    build_matches,
    circuit_lines,
    extra_activity_lines,
    gym_lines,
    kenton_wrecks,
    lab_lines,
    norm,
    reading_lines,
    safe_lines,
    standout_lines,
    stranger_event_lines,
    treasure_lines,
    wyman_lines,
)

# Markers of the mixed pools (several map categories the game does not tell apart):
# MapGenie group or category names, or a callable on (group, category, marker).
MIXED_POOLS = {
    # 145 "scan targets" of the game for 108 WAiNK locations and 33 underwater discoveries
    "scan": lambda g, c, m: g == "WAiNK Locations" or c == "Underwater Discoveries",
    # books, comics and other one-off finds the game only knows by an unnamed id
    "misc": lambda g, c, m: c in ("Magazine, Book, or Comic", "Unique Playlist", "1010 Mural", "Unique Clothing")
    or (c == "Kenton's Treasure" and "Dive Site" in m["desc"]),
}

# item name prefix -> (pool name, MapGenie group or None, MapGenie category or None)
POOLS = (
    ("Scan targets #", "scan", None, None),
    ("Unidentified reading material #", "misc", None, None),
    ("Unnamed collectible #", "misc", None, None),
    ("streetartaholtrashloc", "ahol", "AHOL Street Art - Geographies of Trash", None),
    ("watchcrowex", "watch", None, "Watch"),
    ("watchblancgiroux", "watch", None, "Watch"),
    ("watchnovak", "watch", None, "Watch"),
    ("basketballhoop", "hoop", None, "Basketball Hoop"),
    ("uniquelooktattoo", "tattoo", None, "Magazine Tattoo"),
    ("uniquelookhairstylefemale", "lucia_style", None, "Lucia's Magazine Style"),
    ("uniquelookmakeup", "lucia_style", None, "Lucia's Magazine Style"),
    ("uniquelookhairstylemale", "jason_style", None, "Jason's Magazine Style"),
    ("golddoubloonlocation", "doubloon", None, "Gold Doubloon"),
    ("Meteorite #", "meteorite", None, "Meteorite"),
)


def exact_by_position(places, mapgenie, sg_category, mg_category, key_to_name, max_dist):
    """Pair Save Garage places that carry the save's own key with the map's markers, one to one,
    nearest pairs first. Returns {game name: marker}."""
    categories = {c["id"]: c["name"] for g in mapgenie["groups"] for c in g["categories"]}
    markers = [m for m in mapgenie["markers"] if categories[m["catId"]] == mg_category]
    points = places["pts"][sg_category]
    pairs = []
    for index, key in points.get("k", {}).items():
        x, y = points["p"][3 * int(index)], points["p"][3 * int(index) + 1]
        for marker in markers:
            dist = math.hypot(marker["wx"] - x, marker["wy"] - y)
            if dist <= max_dist:
                pairs.append((dist, key_to_name(key), marker["id"], marker))
    result, used = {}, set()
    for _dist, name, marker_id, marker in sorted(pairs, key=lambda p: p[:3]):
        if name not in result and marker_id not in used:
            result[name] = marker
            used.add(marker_id)
    return result


def stunt_and_meditation_lines(root, places_path, mapgenie, per_category):
    """Stunts and meditation spots, which the game records as statistics of the owner story000.
    Stunt jumps, under-the-bridge and knife flights carry the save's key in places.json: exact marker
    (kind t). Base jumps and meditation spots have no key: position pools (kinds j and m)."""
    sys.path.insert(0, str(root / "engine"))
    import activities  # noqa: E402  (Save Garage, GPL-3: only its ids are used)
    import completiondata  # noqa: E402
    categories = {c["id"]: c["name"] for g in mapgenie["groups"] for c in g["categories"]}
    out = []
    if places_path.is_file():
        places = json.loads(places_path.read_text(encoding="utf-8"))
        for sg_category, mg_category in (("stunt-jumps", "Stunt Jump"), ("under-bridges", "Under the Bridge"),
                                         ("knife-flights", "Knife Flight")):
            # By name first (the map's title is the place's name plus the stunt type), the rest by
            # position: positions alone swapped three East/West and North/South pairs
            suffix = " " + norm(mg_category)
            plain = lambda text: norm(text or "")[: -len(suffix)] if norm(text or "").endswith(suffix) else norm(text or "")
            points = places["pts"][sg_category]
            markers = [m for m in mapgenie["markers"] if categories[m["catId"]] == mg_category]
            by_title = {}
            for m in markers:
                by_title.setdefault(plain(m["title"]), []).append(m)
            names = {}
            for index, key in points.get("k", {}).items():
                names.setdefault(plain(points.get("t", {}).get(index)), []).append(int(key, 16))
            exact = {}
            for title, hashes in names.items():
                if title and len(hashes) == 1 and len(by_title.get(title, [])) == 1:
                    exact[hashes[0]] = by_title[title][0]
            used = {m["id"] for m in exact.values()}
            for h, m in exact_by_position(places, mapgenie, sg_category, mg_category, lambda k: int(k, 16), 120.0).items():
                if h not in exact and m["id"] not in used:
                    exact[h] = m
                    used.add(m["id"])
            out += ["%08X t mg:%d" % (h, m["id"]) for h, m in sorted(exact.items())]
            per_category["stunts, exact (%s)" % mg_category] = len(exact)
    for kind, pool, hashes, mg_category in (("j", "base_jump", completiondata.BASE_JUMPS, "Base Jump"),
                                            ("m", "meditation", activities.SPOTS, "Meditation Spot")):
        out += ["%08X %s %s" % (h, kind, pool) for h in hashes]
        markers = [m for m in mapgenie["markers"] if categories[m["catId"]] == mg_category]
        out += ["@ %s mg:%d" % (pool, m["id"]) for m in markers]
        per_category["pool " + pool] = len(hashes)
    return out


def robbery_lines(root, mapgenie, per_category):
    """Robbery locations of Save Garage (engine/robberies.py: id, type, name), which the game counts in
    the stat robbed.<location> (owner story000). Paired with the Robberies markers by name: the map
    writes banks and loan stores "<place> <brand> [Big] Bank" where the game writes "<brand> - <place>".
    A name the map uses twice becomes a position pool of its two markers (kind q); a location with no
    marker of that name is left out."""
    sys.path.insert(0, str(root / "engine"))
    import robberies  # noqa: E402  (Save Garage, GPL-3: only its ids are used)
    categories = {c["id"]: (g["name"], c["name"]) for g in mapgenie["groups"] for c in g["categories"]}
    by_title, cross_by_title = {}, {}
    extra_robbery_cats = {"Ammu-Nation", "Cafes & Takeout", "Street Food"}
    for m in mapgenie["markers"]:
        grp, cat = categories[m["catId"]]
        if grp == "Robberies":
            by_title.setdefault(norm(m["title"]), []).append(m)
        elif cat in extra_robbery_cats:
            cross_by_title.setdefault(norm(m["title"]), []).append(m)
    brands = {"fleeca": "Fleeca", "lombank": "Lombank", "shorefront": "Shorefront"}

    def names_for(typ, label, flags):
        """(names that match the location's size, other spellings), as the map may write them."""
        if typ in ("fleeca", "lombank", "shorefront", "otherbank") and " - " in label:
            brand, place = label.split(" - ", 1)
            b = brands.get(typ, brand)
            big = ["%s %s Big Bank" % (place, b), "%s %s Big Bank 1" % (place, b), "%s %s Big Bank 2" % (place, b)]
            small = ["%s %s Bank" % (place, b), "%s %s" % (place, b)]
            return (big, small + [label]) if "large" in flags else (small, big + [label])
        names = [label]
        if " - " in label:
            brand, place = label.split(" - ", 1)
            names.append("%s %s" % (place, brand))
        return names, []

    def markers_of(names, free_only):
        found = []
        for name in names:
            for m in by_title.get(norm(name), []):
                if m not in found and (not free_only or m["id"] not in used):
                    found.append(m)
            if not found and free_only:
                for m in cross_by_title.get(norm(name), []):
                    if m not in found and m["id"] not in used:
                        found.append(m)
            if found and not name.endswith(" 1"):
                break
        return found

    # First the spelling that matches the location's size, then the others among the free markers
    out, pools, used, left = [], {}, set(), []
    for free_only, entries in ((False, robberies.LOCATIONS), (True, None)):
        for h, typ, label, _name, flags in (entries if entries is not None else left):
            preferred, other = names_for(typ, label, flags)
            pool = "rob_" + "_".join(norm(label).split())[:40]
            if pool in pools:  # the second location of a name used twice joins the pair
                out.append("%08X q %s" % (h, pool))
                continue
            found = markers_of(preferred if not free_only else preferred + other, free_only)
            if len(found) == 1 and found[0]["id"] not in used:
                used.add(found[0]["id"])
                out.append("%08X r mg:%d" % (h, found[0]["id"]))
            elif len(found) > 1 and all(m["id"] not in used for m in found):
                out.append("%08X q %s" % (h, pool))
                pools[pool] = found
                if free_only or len(found) == 2:
                    used.update(m["id"] for m in found)
            elif entries is not None:
                left.append((h, typ, label, _name, flags))
    for pool, markers in pools.items():
        out += ["@ %s mg:%d" % (pool, m["id"]) for m in markers]
    per_category["robbery locations, exact"] = sum(1 for line in out if " r " in line)
    per_category["robbery locations, by position"] = sum(1 for line in out if " q " in line)
    return out


def save_garage_names(engine_dir):
    """(collectibles, weapons, operations, wyman_info) as lists of (id, name), names in the form the rules expect."""
    sys.path.insert(0, str(engine_dir))
    import carddata  # noqa: E402
    import collectibles2 as coll  # noqa: E402
    import gamelabels  # noqa: E402
    import gangs  # noqa: E402
    import weapontypes  # noqa: E402

    items = [(key, "%s\t%s" % (team, label)) for key, _item, team, _player, label in carddata.CARDS]
    items += [(key, "pinkflamingoslocation" + suffix) for suffix, key in coll.FLAMINGOS.items()]
    items += [(key, "collectiblelibrarybook" + number) for number, key in coll.BOOKSWAPS.items()]
    items += [(key, "Kenton's Treasure #%d" % n) for n, key in enumerate(coll.KENTON_TREASURES, 1)]
    items += [(key, "streetartaholtrashloc%03d" % n) for n, key in enumerate(coll.AHOL, 1)]
    items += [(key, "basketballhoop%d" % n) for n, key in enumerate(coll.HOOPS)]
    items += [(key, "golddoubloonlocation%03d" % n) for n, key in enumerate(coll.GOLD_DOUBLOONS, 1)]
    items += [(key, "watch" + name) for name, key in coll.WATCHES.items()]
    items += [(key, "uniquelook" + name) for name, key in coll.MAGSTYLES.items()]
    items += [(key, "Meteorite #%d" % n) for n, key in enumerate(coll.INF303, 1)]
    items += [(key, "Scan targets #%d" % n) for n, key in enumerate(coll.SCAN146, 1)]
    items += [(key, "Ocio doubloons #%d" % n) for n, key in enumerate(coll.DOUBLOONS_OCIO, 1)]
    items += [(key, "Unidentified reading material #%d" % n) for n, key in enumerate(coll.MAGAZINE_UNNAMED.values(), 1)]
    weapons = [(key, gamelabels.QUALIFIER_LABELS[key]) for key in weapontypes.KITS if key in gamelabels.QUALIFIER_LABELS]
    operations = [(key, value[1] if isinstance(value, (tuple, list)) else str(value)) for key, value in gangs._MAP.items()]
    # Not one of the 39 that count for 100 %, but a place of the map with the same statistic
    operations += [(key, value[0]) for key, value in gangs._NOT.items() if value[0] == "Illegal Goods Store"]
    wyman_info = (dict(getattr(coll, "WYMAN", {})), dict(getattr(coll, "WYMAN_SHELLS", {})), tuple(getattr(coll, "WYMAN_SHELLS_ALL", ())))
    return items, weapons, operations, wyman_info


# Game category of the magazines, books and comics (45 collectables, most of them without a known id)
READING_CATEGORY = "F00DFD81"
READING_MAP_CATEGORY = "Magazine, Book, or Comic"
# Game category of Unique Playlist: The Sniper of La Perle (4 tapes; 2 already linked via collectable_markers.txt)
LAPERLE_PLAYLIST_CATEGORY = "595A1E75"


def read_categories(path):
    """({game category: number of collectables}, {item id: game category}) of collectable_categories.txt."""
    totals, item_category = {}, {}
    for raw in path.read_text(encoding="ascii").splitlines():
        parts = raw.split()
        if len(parts) == 3 and parts[0] == "T":
            totals[parts[1]] = int(parts[2])
        elif len(parts) == 3 and parts[0] == "I":
            item_category[parts[1]] = parts[2]
    return totals, item_category


def pool_misc_by_category(lines, item_category):
    """Move (in place) the unnamed ids of the 'misc' pool to the pool of their game category, when all
    the other ids of that category belong to one position pool: 6 of Jason's 13 magazine styles have no
    name, and were looked for among the books and clothes. Returns how many were moved."""
    others = {}  # game category -> set of (kind, target) of its ids outside 'misc'
    for line in lines:
        parts = line.split()
        if len(parts) == 3 and len(parts[1]) == 1 and parts[0] in item_category and parts[1:] != ["p", "misc"]:
            others.setdefault(item_category[parts[0]], set()).add((parts[1], parts[2]))
    moved = 0
    for index, line in enumerate(lines):
        parts = line.split()
        if len(parts) != 3 or parts[1:] != ["p", "misc"]:
            continue
        targets = others.get(item_category.get(parts[0]), set())
        if len(targets) == 1 and next(iter(targets))[0] == "p":
            lines[index] = "%s p %s" % (parts[0], next(iter(targets))[1])
            moved += 1
    return moved


def link_known_markers(lines, path):
    """Give (in place) their marker to the position items of collectable_markers.txt: 'p <pool>' becomes
    'c <progress key>', ticked at load even when found before the mod. The marker leaves its pool, where it
    could only be taken for another item's. Returns how many were linked."""
    marker_of = {}
    for raw in path.read_text(encoding="ascii").splitlines():
        parts = raw.split()
        if len(parts) == 2 and not raw.startswith("#"):
            marker_of[parts[0]] = parts[1]
    if len(set(marker_of.values())) != len(marker_of):
        raise ValueError("%s: a marker is given to two ids" % path)
    pool_of = {tuple(line.split()[1:]) for line in lines if line.startswith("@ ")}
    gone, linked = set(), 0
    for index, line in enumerate(lines):
        parts = line.split()
        if len(parts) == 3 and parts[1] == "p" and (parts[2], marker_of.get(parts[0])) in pool_of:
            lines[index] = "%s c %s" % (parts[0], marker_of[parts[0]])
            gone.add("@ %s %s" % (parts[2], marker_of[parts[0]]))
            linked += 1
    used = {line.split()[2] for line in lines if len(line.split()) == 3 and line.split()[1] in ("p", "n")}
    lines[:] = [line for line in lines if line not in gone and (not line.startswith("@ ") or line.split()[1] in used
                or not any(g.startswith("@ %s " % line.split()[1]) for g in gone))]
    return linked


def category_counters(path, lines, mapgenie, categories, claimed_reading_markers=()):
    """Lines to append for the game categories that hold more collectables than ids are known.

    The game counts what is found per category, so a find whose id is unknown still shows up there:
    '<category> n <pool>' tells the mod to tick the nearest uncollected marker of the pool when the
    counter rises by more than its known ids explain. Also moves (in place) the unnamed reading ids
    from the mixed 'misc' pool to a 'reading' pool made of the unlinked reading markers only, and
    isolates The Sniper of La Perle (595A1E75) into its own 4-marker playlist pool.
    """
    totals, item_category = read_categories(path)
    pool_misc_by_category(lines, item_category)
    marker_category = {"mg:%d" % m["id"]: categories[m["catId"]][1] for m in mapgenie["markers"]}
    pools_present = {line.split()[1] for line in lines if line.startswith("@ ")}

    laperle_markers = {
        "mg:%d" % m["id"]
        for m in mapgenie["markers"]
        if categories[m["catId"]][1] == "Unique Playlist" and m["title"].startswith("The Sniper of La Perle")
    }
    reading_all_markers = {
        "mg:%d" % m["id"]
        for m in mapgenie["markers"]
        if categories[m["catId"]][1] == READING_MAP_CATEGORY
    }
    has_laperle = False
    for index, line in enumerate(lines):
        parts = line.split()
        if len(parts) == 3 and parts[1] == "p" and parts[2] == "misc":
            if item_category.get(parts[0]) == READING_CATEGORY:
                lines[index] = "%s p reading" % parts[0]
            elif item_category.get(parts[0]) == LAPERLE_PLAYLIST_CATEGORY:
                lines[index] = "%s p playlist_laperle" % parts[0]
                has_laperle = True

    # Remove reading markers and La Perle playlist markers from generic @ misc
    lines[:] = [
        line for line in lines
        if not (line.startswith("@ misc ") and (line.split()[2] in reading_all_markers or line.split()[2] in laperle_markers))
    ]

    known = {}  # game category -> list of (kind, target) of its ids in the table
    for line in lines:
        parts = line.split()
        if len(parts) == 3 and len(parts[1]) == 1 and parts[0] in item_category:
            known.setdefault(item_category[parts[0]], []).append((parts[1], parts[2]))

    out = []
    reading = [
        m for m in mapgenie["markers"]
        if categories[m["catId"]][1] == READING_MAP_CATEGORY and m["id"] not in claimed_reading_markers
    ]
    out += ["@ reading mg:%d" % m["id"] for m in reading]
    if has_laperle:
        out += [
            "@ playlist_laperle mg:%d" % m["id"]
            for m in mapgenie["markers"]
            if "mg:%d" % m["id"] in laperle_markers
        ]
    for category, total in sorted(totals.items()):
        entries = known.get(category, [])
        if not entries or total <= len(entries):
            continue
        kinds = {kind for kind, _target in entries}
        if category == READING_CATEGORY and any(k == "p" and t == "reading" for k, t in entries):
            pool = "reading"
        elif kinds == {"p"} and len({target for _kind, target in entries}) == 1:
            pool = entries[0][1]  # an existing position pool
        elif kinds == {"c"}:
            map_categories = {marker_category.get(target) for _kind, target in entries}
            if len(map_categories) != 1 or None in map_categories:
                continue
            pool = "cat_" + category.lower()
            if pool not in pools_present:
                pools_present.add(pool)
                name = next(iter(map_categories))
                out += ["@ %s mg:%d" % (pool, m["id"]) for m in mapgenie["markers"] if categories[m["catId"]][1] == name]
        else:
            continue
        out.append("%s n %s" % (category, pool))
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--save-garage", required=True, help="checkout of Save Garage (its engine/ and ui/map/)")
    parser.add_argument("--mapgenie", required=True, help="mapgenie.json")
    parser.add_argument("--out", required=True, help="game_items.txt to write")
    parser.add_argument("--unnamed-ids", help="JSON list of hex ids of collectibles nobody has named yet "
                        "(server/unnamed_collectibles.json of LootGoblinTracker by Matotoru): added to the "
                        "'misc' position pool")
    parser.add_argument("--categories", help="scripts/data/collectable_categories.txt: game category of each id and "
                        "size of each category, as answered by the game. Adds the 'reading' pool and the category "
                        "counters (kind n) of the families whose ids are not all known")
    args = parser.parse_args()

    root = Path(args.save_garage)
    collectibles, weapons, operations, wyman_info = save_garage_names(root / "engine")
    known = {item_hash for item_hash, _name in collectibles}
    known.update(wyman_info[0].values())
    known.update(wyman_info[2])
    if args.unnamed_ids:
        for number, hex_id in enumerate(json.loads(Path(args.unnamed_ids).read_text(encoding="utf-8")), 1):
            if int(hex_id, 16) not in known:
                known.add(int(hex_id, 16))
                collectibles.append((int(hex_id, 16), "Unnamed collectible #%d" % number))
    elif args.categories:
        _totals, item_cat = read_categories(Path(args.categories))
        number = 0
        for hex_id in sorted(item_cat):
            val = int(hex_id, 16)
            if val not in known:
                number += 1
                known.add(val)
                collectibles.append((val, "Unnamed collectible #%d" % number))
    mapgenie = json.loads(Path(args.mapgenie).read_text(encoding="utf-8"))

    places_path = root / "ui" / "map" / "places.json"
    lines, seen_keys, per_category = [], set(), {}
    passes = (
        ("c", "collectibles", collectibles),
        ("k", "weapons", weapons),
        ("g", "gang_operations", operations),
    )
    for kind, category, entries in passes:
        found = {item_hash: category for item_hash, _name in entries}
        matched, _unmatched = build_matches(entries, found, mapgenie)
        by_name = {}
        for name, marker, cat in matched:
            by_name.setdefault(name, (marker, cat))
        for item_hash, name in entries:
            if name not in by_name:
                continue
            marker, cat = by_name[name]
            key = "mg:%d" % marker["id"]
            if key in seen_keys:
                continue
            seen_keys.add(key)
            lines.append("%08X %s %s" % (item_hash, kind, key))
            per_category[cat[1]] = per_category.get(cat[1], 0) + 1

    treasure_hashes, wrecks = kenton_wrecks(collectibles, mapgenie)
    if wrecks:
        item_category = read_categories(Path(__file__).resolve().parent / "data" / "collectable_categories.txt")[1]
        lines += treasure_lines(treasure_hashes, wrecks, item_category)
        per_category["Kenton's treasures (by position, with their wrecks)"] = len(treasure_hashes)

    if places_path.is_file():
        places = json.loads(places_path.read_text(encoding="utf-8"))
        exact = {}
        exact.update(exact_by_position(places, mapgenie, "doubloons", "Gold Doubloon",
                                       lambda k: "golddoubloonlocation%03d" % int(k), 60.0))
        exact.update(exact_by_position(places, mapgenie, "hoops", "Basketball Hoop",
                                       lambda k: "basketballhoop%d" % int(k), 30.0))
        for item_hash, name in collectibles:
            marker = exact.get(name)
            if marker and "mg:%d" % marker["id"] not in seen_keys:
                seen_keys.add("mg:%d" % marker["id"])
                lines.append("%08X c mg:%d" % (item_hash, marker["id"]))
                per_category["exact position (doubloons, hoops)"] = per_category.get("exact position (doubloons, hoops)", 0) + 1

    categories = {c["id"]: (g["name"], c["name"]) for g in mapgenie["groups"] for c in g["categories"]}
    # Named magazines and identified books (Magazine, Book, or Comic)
    reading_mapped, claimed_reading_hashes, claimed_reading_markers = reading_lines(mapgenie)
    lines += reading_mapped
    for rline in reading_mapped:
        parts = rline.split()
        if parts[0] not in ("=", "@", "+") and parts[1] == "c":
            seen_keys.add(parts[2])
    per_category["magazines and books, by their id"] = len(claimed_reading_hashes)
    # The four doubloon finds of the Nuestra Señora del Ocio wreck: unnamed, by position like the other wrecks'.
    ocio_ids = [item_hash for item_hash, name in collectibles if name.startswith("Ocio doubloons #")]
    ocio_markers = [m for m in mapgenie["markers"]
                    if (categories[m["catId"]][1] == "Kenton's Treasure" and m["title"].startswith("Gold Doubloon"))
                    or (categories[m["catId"]][1] == "Shipwreck" and m["title"].endswith("del Ocio"))]
    if len(ocio_ids) == 4 and len(ocio_markers) == 5:
        lines += ["%08X p ocio" % item_hash for item_hash in ocio_ids]
        lines += ["@ %s mg:%d" % ("ocio_wreck" if categories[marker["catId"]][1] == "Shipwreck" else "ocio", marker["id"])
                  for marker in ocio_markers]
        per_category["Ocio wreck (by position)"] = len(ocio_markers)
    used_hashes = {int(line.split()[0], 16) for line in lines if line.split()[0] not in ("=", "@", "+")}
    pool_markers = {}
    for item_hash, name in collectibles:
        for prefix, pool, group, category in POOLS:
            if not name.startswith(prefix) or item_hash in used_hashes:
                continue
            used_hashes.add(item_hash)
            lines.append("%08X p %s" % (item_hash, pool))
            mixed = MIXED_POOLS.get(pool)
            pool_markers.setdefault(pool, [
                m for m in mapgenie["markers"]
                if (mixed and mixed(categories[m["catId"]][0], categories[m["catId"]][1], m))
                or (group and categories[m["catId"]][0] == group) or (category and categories[m["catId"]][1] == category)
            ])
            per_category["pool " + pool] = per_category.get("pool " + pool, 0) + 1
            break
    for pool, markers in pool_markers.items():
        lines += ["@ %s mg:%d" % (pool, marker["id"]) for marker in markers]

    lines += stunt_and_meditation_lines(root, places_path, mapgenie, per_category)
    lines += robbery_lines(root, mapgenie, per_category)
    activities = activity_lines(mapgenie)
    lines += activities
    for kind, label in (("d", "drone routes"), ("h", "race challenges"), ("a", "shooting range courses")):
        per_category[label] = sum(1 for line in activities if line.split()[1] == kind)

    circuits = circuit_lines(mapgenie)
    safes = safe_lines(mapgenie)
    atms = atm_lines(mapgenie)
    standouts = standout_lines(mapgenie)
    wymans = wyman_lines(mapgenie, *wyman_info)
    gyms = gym_lines(mapgenie)
    extra_acts = extra_activity_lines(mapgenie)
    labs = lab_lines(mapgenie)
    strangers = stranger_event_lines(mapgenie)
    lines += circuits + safes + atms + labs + standouts + wymans + gyms + extra_acts + strangers
    per_category["pool atm_tow"] = len(atms) - 1
    per_category["pool standout"] = len(standouts) - 1
    per_category["Kitty Litter Labs (exact Discovery bit 7)"] = len(labs)
    per_category["Strangers, missions & random events (b/M/F)"] = sum(
        1 for line in strangers if not line.startswith("+ ")
    )
    per_category["race circuits"] = sum(1 for line in circuits if line.split()[1] == "v")
    per_category["safes, with their operation"] = len(safes)
    per_category["Wyman's Untowables (cars + shells)"] = sum(1 for line in wymans if line.split()[0] not in ("=", "@"))
    per_category["gyms (memberships + Muscle Sands)"] = len(gyms)
    per_category["mini-golf, opponent pool, arcade games"] = sum(1 for line in extra_acts if line.split()[0] != "=")

    if args.categories:
        counters = category_counters(Path(args.categories), lines, mapgenie, categories, claimed_reading_markers)
        lines += counters
        per_category["category counters (families with unknown ids)"] = sum(1 for c in counters if " n " in c)

    # Last: the category counters look at which families still go by position
    per_category["found by their place in the game's files"] = link_known_markers(
        lines, Path(__file__).resolve().parent / "data" / "collectable_markers.txt")

    header = [
        "# Generated by scripts/build_game_item_map.py. Game ids from Save Garage (NotHGM, GPL-3);",
        "# positions of doubloons and hoops from jeanropke's interactive map; unnamed ids of the 'misc' pool",
        "# listed by LootGoblinTracker (Matotoru). GPL-3: see game_items.LICENSE.md",
        "# Kind n: game category counter -> position pool (own research, scripts/data/collectable_categories.txt)",
        "# Kinds t/j: stunts (stat completionstate), m: meditation spots (stat 0xA74BEE3D), read by the mod (1.7)",
        "# Kinds r/q: robbery locations (stat robbed), r: exact marker, q: name used twice, by position (1.8)",
        "# Kinds d/h/a: drone routes, race challenges, shooting range courses (1.12; d and a: owner and qualifier of the stat)",
        "# Kind v: race circuit and its number of races (stat uniqueraceswon), all won = its markers, a set (1.13)",
        "# Kind x: counter without places, towed ATMs (stat robbed), by position at each rise (1.13)",
        "# Kind b (labs): 20 exact Discovery syntheticslab* locations (replacing noisy global sidetaskscompleted counter)",
        "# Lines +: marker ticked with another one, the safes of an illegal operation (1.13)",
        "# Kind u: counter of standout vehicles (stats studied.vehicles less studied.<base models>), by position (1.39)",
        "# Kind c, street art, scans, hoops, tattoos and styles: marker by its place in the game (own research, scripts/data/collectable_markers.txt)",
        "# Kinds b/M/F: Discovery bit-7 tasks & labs (b), stranger/side mission medals (M), and exhausted encounter families (F)",
    ]
    Path(args.out).write_text("\n".join(header + lines) + "\n", encoding="ascii")
    print("%d items written to %s" % (len(lines), args.out))
    for category, count in sorted(per_category.items()):
        print("  %4d  %s" % (count, category))


if __name__ == "__main__":
    main()
