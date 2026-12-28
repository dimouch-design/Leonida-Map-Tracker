#!/usr/bin/env python3
"""Applies verified Strangers / Side Missions / Optional Missions / Random Events / Kitty Litter Labs
load-time sync rules (Kinds 'b', 'M', 'F') and 55 Tier-4 exact 3D coordinate upgrades.

Inputs:
- `strangers_events_sync.json` (`leonida-strangers-events-sync/1`)
- `assets/data/{game_items.txt, mapgenie.json, gamersky.json}`

Outputs:
- `scripts/data/strangers_events.txt` (canonical non-lab 'b'/'M'/'F' + companion lines)
- `assets/data/game_items.txt` (replaces noisy `2494118A y lab` + `@ lab` pool with 20 exact `b` labs + 84 stranger/event rules)
- `assets/data/mapgenie.json` & `assets/data/gamersky.json` (55 Tier-4 markers upgraded to `exact3d: true`)
"""
import argparse
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "scripts"))
import apply_exact_3d_coords as a3d  # noqa: E402
import game_item_rules as gir  # noqa: E402

DEFAULT_SYNC_JSON = Path(
    r"C:\Users\56562\.gemini\antigravity\brain\7078e622-da7c-45b0-89e8-8d4ef43aab5b\scratch\rpf_3d\strangers_events_sync.json"
)


def write_strangers_table(sync_data: dict, out_path: Path) -> list[str]:
    header = [
        "# Verified Strangers, Side/Optional Missions, Contact Deliveries, Missing Tourists, Protests, and Random Events.",
        "# Zero generic hubs/pools/safehouses/shops/main-missions; verified zero false positives against SARC0015.",
        "# Kind b: Discovery FlagState bit 7 (MISC::_IS_STATE_FLAG_OF_CONTENT_LOCATION_SET(locHash, 7u))",
        "# Kind M: Mission medal stat (highestmedal, qualifier=0, owner=missionHash, minimum=1)",
        "# Kind F: Exhausted street encounter family (Cooldowns.FamilyCooldowns expireTime == 0xFFFFFFFF): <hash> F <key> [<var> <cat>]",
    ]
    body: list[str] = []
    seen_lines: set[str] = set()
    for section in ("discovery_done", "mission_medal", "family_cooldowns"):
        for row in sync_data.get(section, []):
            if section == "discovery_done" and row.get("category") == "Kitty Litter Lab":
                continue  # emitted by game_item_rules.lab_lines(mapgenie)
            for line in row.get("game_items_lines", []):
                clean = " ".join(line.strip().split())
                if clean and clean not in seen_lines:
                    seen_lines.add(clean)
                    body.append(clean)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text("\n".join(header + body) + "\n", encoding="ascii", newline="\n")
    return body


def update_game_items(data_dir: Path, strangers_table_path: Path) -> dict:
    mg_path = data_dir / "mapgenie.json"
    gi_path = data_dir / "game_items.txt"
    mapgenie = json.loads(mg_path.read_text(encoding="utf-8-sig"))
    raw_lines = gi_path.read_text(encoding="ascii").splitlines()

    lab_exact = gir.lab_lines(mapgenie)
    if len(lab_exact) != 20:
        raise ValueError(f"Expected 20 exact Kitty Litter Lab lines, got {len(lab_exact)}")
    stranger_extra = gir.stranger_event_lines(mapgenie, strangers_table_path)

    # Filter out legacy `y lab` counter, `@ lab` pool, and any prior `b`/`M`/`F` stranger block for idempotency
    drop_set = set(lab_exact) | set(stranger_extra)
    new_lines: list[str] = []
    inserted_labs = False
    has_bmf_comment = False
    bmf_comment = (
        "# Kinds b/M/F: Discovery bit-7 tasks & labs (b), stranger/side mission medals (M), "
        "and exhausted encounter families (F)"
    )

    for line in raw_lines:
        if line == bmf_comment:
            has_bmf_comment = True
            new_lines.append(line)
            continue
        if line.startswith("# Kind y:"):
            new_lines.append("# Kind b (labs): 20 exact Discovery syntheticslab* locations (replacing noisy global sidetaskscompleted counter)")
            continue
        parts = line.split()
        if parts and not line.startswith("#"):
            if (len(parts) == 3 and parts[1] == "y" and parts[2] == "lab") or (
                len(parts) == 3 and parts[0] == "@" and parts[1] == "lab"
            ):
                if not inserted_labs:
                    new_lines.extend(lab_exact)
                    inserted_labs = True
                continue
            if line in drop_set:
                continue
        new_lines.append(line)

    if not inserted_labs:
        new_lines.extend(lab_exact)

    # Insert header comment right after the last leading `#` line if not yet present
    if not has_bmf_comment:
        last_comment_idx = -1
        for i, l in enumerate(new_lines):
            if l.startswith("#"):
                last_comment_idx = i
            else:
                break
        new_lines.insert(last_comment_idx + 1, bmf_comment)

    # Deduplicate `+ <primary> <companion>` lines while preserving order
    existing_plus = {
        (l.split()[1], l.split()[2])
        for l in new_lines
        if not l.startswith("#") and l.startswith("+ ") and len(l.split()) == 3
    }
    appended = 0
    for line in stranger_extra:
        parts = line.split()
        if parts[0] == "+":
            pair = (parts[1], parts[2])
            if pair in existing_plus:
                continue
            existing_plus.add(pair)
        new_lines.append(line)
        appended += 1

    gi_path.write_text("\n".join(new_lines) + "\n", encoding="ascii", newline="\n")
    return {
        "labs_b": len(lab_exact),
        "strangers_appended": appended,
        "total_lines": len(new_lines),
    }


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--sync-json", type=Path, default=DEFAULT_SYNC_JSON)
    ap.add_argument("--data", type=Path, default=ROOT / "assets" / "data")
    ap.add_argument("--strangers-out", type=Path, default=ROOT / "scripts" / "data" / "strangers_events.txt")
    args = ap.parse_args()

    sync_data = json.loads(args.sync_json.read_text(encoding="utf-8"))
    table_lines = write_strangers_table(sync_data, args.strangers_out)
    gi_summary = update_game_items(args.data, args.strangers_out)

    matches_obj = {"mapgenie": {}, "gamersky": {}}
    for c in sync_data.get("coord_upgrades", []):
        entry = {
            "wx": c["wx"],
            "wy": c["wy"],
            "wz": c["wz"],
            "exact3d": True,
            "tier": "rpf_stranger",
        }
        matches_obj["mapgenie"][str(c["mg_id"])] = entry
        for gid in c.get("gs_ids", []):
            matches_obj["gamersky"][str(gid)] = entry

    coord_summary = a3d.apply_coords(args.data, matches_obj, dry_run=False)
    print(f"strangers_events.txt: {len(table_lines)} lines")
    print(f"game_items.txt: {gi_summary}")
    print(f"coord_upgrades: {coord_summary}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
