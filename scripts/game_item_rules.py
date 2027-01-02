"""Matching rules between the game's collectible ids and MapGenie markers.

Shared by build_game_item_map.py (which builds data/game_items.txt) and the import scripts.
Each rule was checked in game against markers already marked by hand:
  - collectible cards: same person name, colour matched on its last word
  - unique weapon variants: marker title starts with the game name
  - cocaine flamingos: "Cocaine Flamingo N" is the N-th flamingo id, in id-name order
  - book swaps: "Book Swap N" is collectiblelibrarybook00N
  - illegal operations: same name as the marker
  - Kenton's treasures: the game numbers them 1-30 without names, but sorts them in one category per
    wreck. The sizes name two wrecks (5 and 7 treasures); the three others have 6 each and share a pool.
    Each find ticks the nearest treasure, and a pool all found ticks its wrecks too
"""

import collections
import math
import re
import unicodedata

CARD_ALIASES = {
    "rightwing": "right wing",
    "right wing": "rightwing",
    "junior taufua": "tusi taufua",
    "tusi taufua": "junior taufua",
    "maleek river": "maleek rivers",
}
CARD_TEAM_CATEGORIES = {
    "eduni": "Ed Universe",
    "hooker": "America's Next Top Hooker",
    "delights": "Delights",
    "manatees": "Vice City Manatees",
}
# Treasure names as written in the wreck descriptions -> title of the treasure marker.
TREASURE_ALIASES = {"cermonial knife": "ceremonial knife", "santa eulalia bell": "sierra santa bell"}
# Name of an illegal operation in Save Garage -> title of its marker, when they differ.
OPERATION_ALIASES = {"m7 compound": "nova auto junkyard"}


def kenton_wrecks(table, mapgenie):
    """Return (hashes of "Kenton's Treasure #N", [(wreck marker, markers of its treasures)]), no wreck when they do not add up."""
    categories = {c["id"]: c["name"] for g in mapgenie["groups"] for c in g["categories"]}
    hashes = [h for h, name in table if re.fullmatch(r"Kenton's Treasure #\d+", name)]
    treasures = collections.defaultdict(list)
    for marker in mapgenie["markers"]:
        if categories[marker["catId"]] == "Kenton's Treasure":
            treasures[norm(marker["title"])].append(marker)
    wrecks, listed = [], 0
    for wreck in mapgenie["markers"]:
        if categories[wreck["catId"]] != "Shipwreck":
            continue
        names = re.findall(r"^- (.+)$", wreck["desc"], re.M)
        if not names:
            continue
        markers = []
        for name in names:
            listed += 1
            key = norm(name)
            hits = treasures.get(TREASURE_ALIASES.get(key, key), [])
            if len(hits) != 1:
                return hashes, []
            markers.append(hits[0])
        wrecks.append((wreck, markers))
    return hashes, wrecks if listed == len(hashes) else []


def treasure_lines(hashes, wrecks, item_category):
    """Lines of the treasures, by position: one pool per number of treasures in a wreck.

    '@ <pool>_wreck' holds the wrecks: no id belongs to it, so a wreck is never taken for a treasure, and
    it is ticked with the whole pool."""
    by_category = collections.defaultdict(list)
    for item_hash in hashes:
        by_category[item_category.get("%08X" % item_hash)].append(item_hash)
    if None in by_category or sorted(map(len, by_category.values())) != sorted(len(t) for _wreck, t in wrecks):
        raise ValueError("Kenton's treasures: the game's categories are not the wrecks of the map")
    lines = []
    for size in sorted({len(t) for _wreck, t in wrecks}):
        pool = "treasure%d" % size
        lines += ["%08X p %s" % (h, pool) for h in hashes if len(by_category[item_category["%08X" % h]]) == size]
        for wreck, treasures in wrecks:
            if len(treasures) == size:
                lines += ["@ %s mg:%d" % (pool, marker["id"]) for marker in treasures]
                lines.append("@ %s_wreck mg:%d" % (pool, wreck["id"]))
    return lines


def norm(text):
    text = unicodedata.normalize("NFKD", text).encode("ascii", "ignore").decode().lower()
    return re.sub(r"[^a-z0-9]+", " ", text).strip()


def build_matches(table, found, mapgenie):
    categories = {c["id"]: (g["name"], c["name"]) for g in mapgenie["groups"] for c in g["categories"]}
    names = collections.defaultdict(list)
    for item_hash, name in table:
        names[item_hash].append(name)

    def markers_of(category_name):
        return [m for m in mapgenie["markers"] if categories[m["catId"]][1] == category_name]

    cards = collections.defaultdict(list)
    for marker in mapgenie["markers"]:
        if categories[marker["catId"]][0] == "Collectible Cards":
            person, _, variant = marker["title"].rpartition(" - ")
            cards[norm(person)].append((variant, marker))
    weapons = markers_of("Unique Weapon Variant")
    flamingo_order = [name for _hash, name in table if name.startswith("pinkflamingoslocation")]
    flamingos = {m["title"]: m for m in markers_of("Cocaine Flamingo")}
    books = {m["title"]: m for m in markers_of("Book Swap")}
    operations = collections.defaultdict(list)
    for marker in mapgenie["markers"]:
        if categories[marker["catId"]][0] == "Illegal Operations":
            operations[norm(marker["title"])].append(marker)

    matched, unmatched = [], []
    for item_hash, category in found.items():
        name = (names.get(item_hash) or [None])[0]
        if name is None:
            unmatched.append((category, hex(item_hash)))
            continue
        marker = None
        if category == "gang_operations":
            hits = operations.get(OPERATION_ALIASES.get(norm(name), norm(name)), [])
            marker = hits[0] if len(hits) == 1 else None
        elif category == "weapons":
            key = norm(name)
            hits = [m for m in weapons if norm(m["title"]) == key or norm(m["title"]).startswith(key + " ")]
            marker = hits[0] if len(hits) == 1 else None
        elif name.startswith("pinkflamingoslocation"):
            title = "Cocaine Flamingo %02d" % (flamingo_order.index(name) + 1)
            marker = flamingos.get(title)
        elif re.fullmatch(r"collectiblelibrarybook\d+", name):
            marker = books.get("Book Swap %d" % int(name[-3:]))
        elif category == "collectibles" and not re.search(r"\d+[a-d]?$", name):
            team, raw_label = name.split("\t", 1) if "\t" in name else ("", name)
            person, variant = re.fullmatch(r"(.*?)(?: \(([^)]+)\))?", raw_label).groups()
            key = norm(person)
            candidates = list(cards.get(key, []))
            alias = CARD_ALIASES.get(key, "")
            if alias and alias != key:
                candidates += cards.get(alias, [])
            if team in CARD_TEAM_CATEGORIES:
                want_cat = CARD_TEAM_CATEGORIES[team]
                filtered = [(v, m) for v, m in candidates if categories[m["catId"]][1] == want_cat]
                if filtered:
                    candidates = filtered
            wanted = norm(variant) if variant else "standard"
            hits = [m for v, m in candidates if (norm(v).split() or ["standard"])[-1] == wanted]
            if not hits and not variant and len(candidates) == 1:
                hits = [candidates[0][1]]
            marker = hits[0] if len(hits) == 1 else None
        if marker:
            matched.append((name, marker, categories[marker["catId"]]))
        else:
            unmatched.append((category, name))
    return matched, unmatched


def joaat(text):
    """The game's name hash (Jenkins one-at-a-time, lower-cased)."""
    h = 0
    for c in text.lower().encode():
        h = (h + c) & 0xFFFFFFFF
        h = (h + (h << 10)) & 0xFFFFFFFF
        h ^= h >> 6
    h = (h + (h << 3)) & 0xFFFFFFFF
    h ^= h >> 11
    return (h + (h << 15)) & 0xFFFFFFFF


# Race challenges: marker title -> the game's name (stat highestmedal.<name>). Dirt Track Trial checked in game;
# the names Save Garage lists by hash only were found by hashing (make_stat_probe.py).
RACE_CHALLENGES = {
    "Ambrosia Raceway - Raceway Trial": "ambrosiaambienttimetrial",
    "Gellhorn Raceway - Dragway Trial": "gellhornracewaydragstrip",
    "Gellhorn Raceway - Raceway Trial": "gellhornracewayambienttimetrial",
    "Hamlet - BMX Stunt Run": "hamletbackyardbmx",
    "Boone Speedway - Speedway Trial": "hamletambienttimetrial",
    "Mount Kalaga - Cycling Trial": "mountkalagadownhillmtb",
    "Thrillbilly Mud Club - Hill Climb Trial": "mudclubhillclimb",
    "Thrillbilly Mud Club - Swamp Run Trial": "mudclubswamprun",
    "Thrillbilly Mud Club - Drag Trial": "mudclubdragstrip",
    "Thrillbilly Mud Club - Oval Trial": "mudclubmudovalambienttimetrial",
    "Thrillbilly Mud Club - Air Time Stunt Run": "mudclubairtime",
    "Thrillbilly Mud Club - Dirt Track Trial": "mudclubmxambienttimetrial",
    "Waning Sands - Motocross Stunt Run": "waningsandsmx",
}
# Shooting ranges: marker title -> (the game's name, its courses). The two entrances and the free fire range have none.
_GRIFFIN_OPEN = ("beginner", "intermediate", "advanced")
_GRIFFIN_HOUSE = ("intermediate", "advanced", "master")
_RODGERS = ("beginner", "intermediate", "advanced", "master")
SHOOTING_RANGES = {
    "Griffin 3-Point Range": ("griffin3pointrange", _GRIFFIN_OPEN),
    "Griffin Hook Range": ("griffinhookrange", _GRIFFIN_OPEN),
    "Griffin Loop Range": ("griffinlooprange", _GRIFFIN_OPEN),
    "Griffin Maze Range": ("griffinmazerange", _GRIFFIN_HOUSE),
    "Griffin Compound Range": ("griffincompoundrange", _GRIFFIN_HOUSE),
    "Griffin Villa Range": ("griffinvillarange", _GRIFFIN_HOUSE),
    "Rodgers Ranch Saloon Range": ("rodgerssaloonrange", _RODGERS),
    "Rodgers Ranch Hunting Range": ("rodgershuntingrange", _RODGERS),
    "Rodgers Ranch Zombie Range": ("rodgersundeadrange", _RODGERS),
    "Rodgers Ranch Cops & Robbers Range": ("rodgerscopsandrobbersrange", _RODGERS),
    "Rodgers Ranch Market Range": ("rodgersmarketrange", _RODGERS),
    "Rodgers Ranch Alien Range": ("rodgersalienrange", _RODGERS),
}
# Venue written by the map in the drone markers -> the game's name, when removing the spaces is not enough
DRONE_VENUES = {"moreau": "moreausawmill"}


def activity_lines(mapgenie):
    """Drone routes (kind d: the marker's venue and race number are the game's venue and route a, b, c),
    race challenges (kind h) and shooting range courses (kind a, sets of one marker)."""
    categories = {c["id"]: c["name"] for g in mapgenie["groups"] for c in g["categories"]}
    drones, challenges, courses, sets = [], [], [], []
    for marker in mapgenie["markers"]:
        category, key = categories[marker["catId"]], "mg:%d" % marker["id"]
        if category == "Top Fun Drones":
            venue = re.search(r"\*\*Type:\*\* (.+)", marker["desc"]).group(1)
            number = int(re.search(r"\*\*Race Number:\*\* (\d)", marker["desc"]).group(1))
            owner = norm(venue).replace(" ", "")
            owner = DRONE_VENUES.get(owner, owner)
            route = "route" + "abc"[number - 1]
            drones.append("%08X d %s %08X %08X" % (joaat(owner + "." + route), key, joaat(owner), joaat(route)))
        elif category == "Racing Challenge":
            challenges.append("%08X h %s" % (joaat(RACE_CHALLENGES[marker["title"]]), key))
        elif category == "Shooting Range" and marker["title"] in SHOOTING_RANGES:
            name, tiers = SHOOTING_RANGES[marker["title"]]
            courses += ["%08X a %s %08X %08X" % (joaat(name + "." + tier), name, joaat(name), joaat(tier)) for tier in tiers]
            sets.append("= %s %s" % (name, key))
    return drones + challenges + courses + sets


# Race circuits: map category -> the game's group (stat uniqueraceswon.<group>, different races won there).
RACE_CIRCUITS = {
    "Hit 'n' Run VC": "vcgroup",
    "Thrillbilly Mud Club": "thrillbillymudclubgroup",
    "Gellhorn Raceway": "gellhornracewaygroup",
    "Hamlet Boone Speedway": "hamletboonespeedwaygroup",
    "Ambrosia Raceway": "ambrosiagroup",
    "Animal Crackers": "lcgroup",
}
SAFE_MAX_DIST = 120.0  # the farthest safe is 105 m from the marker of its operation


def circuit_lines(mapgenie):
    """Race circuits (kind v): the game's group, how many races it has, and their markers (a set). The game
    does not tell which race is which marker, so a circuit is ticked once all its races are won."""
    categories = {c["id"]: c["name"] for g in mapgenie["groups"] for c in g["categories"]}
    out = []
    for category, group in RACE_CIRCUITS.items():
        keys = ["mg:%d" % m["id"] for m in mapgenie["markers"] if categories[m["catId"]] == category]
        out.append("%08X v %s %d" % (joaat(group), group, len(keys)))
        out += ["= %s %s" % (group, key) for key in keys]
    return out


def safe_lines(mapgenie):
    """"+ <operation> <safe>": the map's safes are key valuables of illegal operations, and the game only calls
    an operation cleared once its key valuables are looted. Each safe goes with the nearest operation."""
    categories = {c["id"]: (g["name"], c["name"]) for g in mapgenie["groups"] for c in g["categories"]}
    operations = [m for m in mapgenie["markers"] if categories[m["catId"]][0] == "Illegal Operations"]
    out = []
    for safe in mapgenie["markers"]:
        if categories[safe["catId"]][1] != "Safe":
            continue
        dist = lambda m: math.hypot(m["wx"] - safe["wx"], m["wy"] - safe["wy"])  # noqa: E731
        nearest = min(operations, key=dist)
        if dist(nearest) <= SAFE_MAX_DIST:
            out.append("+ mg:%d mg:%d" % (nearest["id"], safe["id"]))
    return out


def atm_lines(mapgenie):
    """Towable ATMs (kind x): the game counts the towed ones (robbed.atmrobberylocations, checked in game) without
    saying where, so the mod ticks the one the player was at. The ordinary ATMs of the map are services."""
    categories = {c["id"]: c["name"] for g in mapgenie["groups"] for c in g["categories"]}
    return ["%08X x atm_tow" % joaat("atmrobberylocations")] + [
        "@ atm_tow mg:%d" % m["id"] for m in mapgenie["markers"] if categories[m["catId"]] == "ATM (Towable)"]


KITTY_LITTER_LAB_LOCATIONS = {
    "East La Perle Trailer – Kitty Litter Labs Introduction": 0x0FF67528,  # syntheticslabeastlaperletrailer
    "Crosstown Condo Lab": 0xCD211559,          # syntheticslabcrosstowncondo
    "Rockridge Lockup Lab": 0x097C1C6B,         # syntheticslabrockridgelockup
    "Rockridge Condo Lab": 0x091AE05F,          # syntheticslabrockridgecondo
    "West La Perle Trailer Lab": 0xC2343101,    # syntheticslabwestlaperletrailer
    "Balsero Trailer Lab": 0x40253DF7,          # syntheticslabbalserotrailer
    "South Balsero Lockup Lab": 0x3AB5A176,     # syntheticslabsouthbalserolockup
    "North Balsero Lockup Lab": 0x8565561C,     # syntheticslabnorthbalserolockup
    "Decor District Lab": 0x56B7E1BA,           # syntheticslabdecordistrict
    "Little Cuba Condo Lab": 0x0FEC2270,        # syntheticslablittlecubacondo
    "Salton Condo Lab": 0x480B310B,             # syntheticslabsaltoncondo
    "Salton Lockup Lab": 0x03254783,            # syntheticslabsaltonlockup
    "Tequesta Condo Lab": 0x7E622A74,           # syntheticslabtequestacondo
    "Vice City Lockup Lab": 0xC8BA9F48,         # syntheticslabvicecitylockup
    "Vice-Dale Trailer Lab": 0xE3A0DD4C,        # syntheticslabvicedaletrailer
    "Central Crosstown Lockup Lab": 0xF71397DC, # syntheticslabcentralcrosstownlockup
    "Central Rockridge Lockup Lab": 0x2E23D67A, # syntheticslabcentralrockridgelockup
    "East Rockridge Condo Lab": 0x9F66E473,     # syntheticslabeastrockridgecondo
    "North Crosstown Condo Lab": 0x6FD436C1,    # syntheticslabnorthcrosstowncondo
    "North Crosstown Lockup Lab": 0xE6F825A6,   # syntheticslabnorthcrosstownlockup
}


def lab_lines(mapgenie):
    """Kitty Litter Labs (kind b): each lab has an exact Discovery content location hash (syntheticslab*,
    FlagState bit 7 = Done), ticked retroactively at load time without relying on sidetaskscompleted."""
    categories = {c["id"]: c["name"] for g in mapgenie["groups"] for c in g["categories"]}
    out = []
    for m in mapgenie["markers"]:
        if categories[m["catId"]] != "Kitty Litter Lab":
            continue
        loc_hash = KITTY_LITTER_LAB_LOCATIONS.get(m["title"])
        if loc_hash is not None:
            out.append("%08X b mg:%d" % (loc_hash, m["id"]))
    return out


def stranger_event_lines(mapgenie, table_path=None):
    """Verified Strangers, Side/Optional Missions, Contact Deliveries, Missing Tourists, Protests, and Random Events:
    - Kind b: Discovery FlagState bit 7 (MISC::_IS_STATE_FLAG_OF_CONTENT_LOCATION_SET(locHash, 7u))
    - Kind M: Mission highestmedal >= 1 (qual=0, owner=missionHash)
    - Kind F: Exhausted street encounter family (Cooldowns.FamilyCooldowns expireTime == 0xFFFFFFFF)"""
    from pathlib import Path
    path = Path(table_path) if table_path else Path(__file__).resolve().parent / "data" / "strangers_events.txt"
    if not path.is_file():
        return []
    valid_keys = {"mg:%d" % m["id"] for m in mapgenie["markers"]}
    out = []
    for raw in path.read_text(encoding="ascii").splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        parts = line.split()
        if parts[0] == "+" and len(parts) == 3:
            if parts[1] in valid_keys and parts[2] in valid_keys:
                out.append(line)
        elif len(parts) >= 3 and parts[1] in ("b", "M", "F") and parts[2] in valid_keys:
            out.append(line)
    return out


def standout_lines(mapgenie):
    """Standout vehicles (kind u): the game's compendium counts every vehicle met (studied.vehicles) and the base
    models among them (studied.<2b12592f>); the rest are the standout vehicles (Save Garage, engine/compendium.py).
    Nothing says which one, so the mod ticks the nearest unticked one around the player at each rise."""
    groups = {c["id"]: g["name"] for g in mapgenie["groups"] for c in g["categories"]}
    return ["%08X u standout" % joaat("vehicles")] + [
        "@ standout mg:%d" % m["id"] for m in mapgenie["markers"] if groups[m["catId"]] == "Standout Vehicles"]


# Game magazine topic (collectiblemagazine<topic>) -> titles of its markers on the map.
MAGAZINE_TITLES = {
    "cars": ("Drive Shaft", "DriveShaft"),
    "fishing": ("Off the Hook",),
    "fitness": ("Body Copy",),
    "guns": ("Trigger Happy",),
    "wealth": ("High Rollerz",),
    "superrich": ("Pêche",),
    "spanishgossip": ("¡Bombazo!",),
    "femaleporno": ("Endowed",),
    "maleporno": ("Manly Gaze",),
}
CONSPIRACY_PREPPER_TOPICS = ("conspiracy", "prepper")
CONSPIRACY_PREPPER_TITLES = ("11:59", "Foiled")
# Identified book titles in UniqueCollectibles (Save Garage collectibles2.MAGAZINE_BOOK_TITLES + runtime survey).
BOOK_TITLES = {
    0x970DEBE3: ("Orca - A Whole Different Animal",),
    0x01832C64: ("Ashes of Glory",),
    0xF23C4E7E: ("Lethal by Design",),
    0x71722012: ("Dicked Down in Deep Space",),
}


def _emit_reading_group(h, set_name, markers, out, claimed_hashes, claimed_markers):
    if not markers:
        return
    claimed_hashes.add(h)
    claimed_markers.update(m["id"] for m in markers)
    if len(markers) == 1:
        out.append("%08X c mg:%d" % (h, markers[0]["id"]))
        return
    out.append("%08X s %s" % (h, set_name))
    out += ["= %s mg:%d" % (set_name, m["id"]) for m in markers]


def _markers_for_titles(by_base, titles):
    return [m for t in titles for m in by_base.get(t, [])]


def reading_lines(mapgenie):
    """Identified books and magazines in Magazine, Book, or Comic (category F00DFD81).
    Books: single-marker titles become exact 'c' items; multi-location titles become 1-member sets 's' because
    picking up any copy marks that title found in UniqueCollectibles.
    Magazines: the game knows the 11 collectiblemagazine<topic> ids but answers 0 found for them, even while the
    count of their category holds finds no id explains (asked in game, 29 December 2026). They stay in the 'reading'
    position pool: ticked where the player picks one up, never unticked by a resync."""
    categories = {c["id"]: c["name"] for g in mapgenie["groups"] for c in g["categories"]}
    by_base = collections.defaultdict(list)
    for m in mapgenie["markers"]:
        if categories[m["catId"]] == "Magazine, Book, or Comic":
            by_base[re.sub(r"\s+\d+$", "", m["title"])].append(m)

    out, claimed_markers, claimed_hashes = [], set(), set()
    for topic in sorted(MAGAZINE_TITLES) + list(CONSPIRACY_PREPPER_TOPICS):
        h = joaat("collectiblemagazine" + topic)
        claimed_hashes.add(h)
        out.append("%08X p reading" % h)

    for h, titles in sorted(BOOK_TITLES.items()):
        _emit_reading_group(
            h,
            "book_" + "_".join(norm(titles[0]).split()[:3]),
            _markers_for_titles(by_base, titles),
            out,
            claimed_hashes,
            claimed_markers,
        )

    return out, claimed_hashes, claimed_markers


WYMAN_CAR_PREFIXES = {
    "transgressor": "Untowable '67 Transgressor",
    "riata": "Untowable '70 Riata",
    "mamba": "Untowable '64 Mamba GT",
    "kitcar": "Untowable Reynolds Kit Car",
}


def _wyman_pool_lines(pool_name, hashes, markers):
    if not hashes or not markers:
        return []
    return (
        ["%08X p %s" % (h, pool_name) for h in hashes]
        + ["@ %s mg:%d" % (pool_name, m["id"]) for m in markers]
    )


def wyman_lines(mapgenie, wyman_cars, wyman_shells, wyman_shells_all):
    """Wyman's Untowables: completed car collectibles ('s' 1-member sets) and individual shell collectibles ('p' pools)."""
    categories = {c["id"]: c["name"] for g in mapgenie["groups"] for c in g["categories"]}
    markers = [m for m in mapgenie["markers"] if categories[m["catId"]] == "Wyman's Untowables"]
    out = []
    for car, prefix in WYMAN_CAR_PREFIXES.items():
        h = wyman_cars.get(car)
        car_markers = [m for m in markers if m["title"].startswith(prefix)]
        if h and car_markers:
            set_name = "wyman_car_" + car
            out.append("%08X s %s" % (h, set_name))
            out += ["= %s mg:%d" % (set_name, m["id"]) for m in car_markers]

    trans_prefix = WYMAN_CAR_PREFIXES["transgressor"]
    trans_shells = tuple(wyman_shells.get("transgressor", ()))
    trans_markers = [m for m in markers if m["title"].startswith(trans_prefix)]
    if trans_shells and len(trans_shells) == len(trans_markers):
        out += _wyman_pool_lines("wyman_transgressor", trans_shells, trans_markers)
        other_shells = [h for h in wyman_shells_all if h not in trans_shells]
        other_markers = [m for m in markers if not m["title"].startswith(trans_prefix)]
    else:
        other_shells = list(wyman_shells_all)
        other_markers = markers
    out += _wyman_pool_lines("wyman_shells", other_shells, other_markers)
    return out


GYM_MEMBERSHIP_TITLES = {
    "zenith": "Zenith",
    "vice7": "Vice Seven Condominiums Gym",
    "majestic_hotel": "Grand Majestic Gym",
    "bayside": "Dynamix Fitness",
    "ocean_beach": "Venus Fitness",
    "ajax": "Ajax Gym / Lawton Theater",
    "zenith_y_hotel": "Y Hotel Fitness Club",
    "aichi": "Aichi Condominiums Outdoor Gym",
}


def gym_lines(mapgenie):
    """Gyms: 8 paid membership document items in character inventories (kind k) + Muscle Sands (kind l: stat gymused)."""
    categories = {c["id"]: c["name"] for g in mapgenie["groups"] for c in g["categories"]}
    by_title = {m["title"]: m for m in mapgenie["markers"] if categories[m["catId"]] == "Gym"}
    out = []
    for gym_id, title in GYM_MEMBERSHIP_TITLES.items():
        if title in by_title:
            out.append("%08X k mg:%d" % (joaat("document_membership_gym_" + gym_id), by_title[title]["id"]))
    if "Muscle Sands" in by_title:
        out.append("%08X l mg:%d" % (joaat("musclesands"), by_title["Muscle Sands"]["id"]))
    return out


MINIGOLF_TITLES = {
    "Frontier Adventure Golf": "frontieradventuregolf",
    "King Gator Adventure Golf": "kinggatoradventuregolf",
}
OPPONENT_POOL_VENUES = {
    "Opponent Pool - Delights": joaat("pooldelights"),
    "Opponent Pool - Jacob's Tavern": 0x02EE1E5A,
    "Opponent Pool - Kowaachobee": joaat("poolkowaachobee"),
    "Opponent Pool - Rusty Anchor": joaat("poolrustyanchor"),
    "Opponent Pool - Skeeter's Bar": joaat("poolskeetersbar"),
    "Opponent Pool - The Thirsty Wolf": joaat("poolthethirstywolf"),
    "Opponent Pool - Zotico's": joaat("poolzoticos"),
}
ARCADE_GAMES = {
    "Street Trash 3: Dezombifier": ("arcadegamesurvivor", "arcade_survivor"),
    "Bang For Your Buck": ("arcadegamebangforyourbuck", "arcade_bang"),
}


def extra_activity_lines(mapgenie):
    """Adventure Mini-Golf (kind f: coursecompleted), Opponent Pool (kind o: 0x68EA5B9F.<venue>),
    and Arcade Machines (kind e: started, 1-member sets per cabinet game)."""
    categories = {c["id"]: c["name"] for g in mapgenie["groups"] for c in g["categories"]}
    out, arcade_markers = [], collections.defaultdict(list)
    for m in mapgenie["markers"]:
        cat, key = categories[m["catId"]], "mg:%d" % m["id"]
        if cat == "Mini-Golf Course" and m["title"] in MINIGOLF_TITLES:
            out.append("%08X f %s" % (joaat(MINIGOLF_TITLES[m["title"]]), key))
        elif cat == "Pool Table" and m["title"] in OPPONENT_POOL_VENUES:
            out.append("%08X o %s" % (OPPONENT_POOL_VENUES[m["title"]], key))
        elif cat == "Arcade Machine" and m["title"] in ARCADE_GAMES:
            arcade_markers[m["title"]].append(key)
    for title, (owner_name, set_name) in ARCADE_GAMES.items():
        keys = arcade_markers.get(title, [])
        if keys:
            out.append("%08X e %s" % (joaat(owner_name), set_name))
            out += ["= %s %s" % (set_name, k) for k in keys]
    return out


def load_item_table(path):
    """data/game_items.txt -> ({hash: (kind, key or set/pool name)}, {set: [keys]}, {set: [member hashes]})."""
    from pathlib import Path
    items, sets, set_members = {}, collections.defaultdict(list), collections.defaultdict(list)
    for line in Path(path).read_text(encoding="ascii").splitlines():
        parts = line.split()
        if len(parts) < 3 or parts[0].startswith("#"):
            continue
        if parts[0] == "=":
            sets[parts[1]].append(parts[2])
        elif parts[0] not in ("@", "+"):
            items[int(parts[0], 16)] = (parts[1], parts[2])
            if parts[1] in ("s", "a", "v", "e"):
                set_members[parts[2]].append(int(parts[0], 16))
    return items, sets, set_members
