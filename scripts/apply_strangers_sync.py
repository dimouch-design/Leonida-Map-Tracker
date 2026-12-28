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
import os
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "scripts"))
import apply_exact_3d_coords as a3d  # noqa: E402
import game_item_rules as gir  # noqa: E402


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


BMF_COMMENT = (
    "# Kinds b/M/F: Discovery bit-7 tasks & labs (b), stranger/side mission medals (M), "
    "and exhausted encounter families (F)"
)


def _is_legacy_lab_rule(parts: list[str]) -> bool:
    if len(parts) != 3:
        return False
    is_y_lab = parts[1] == "y" and parts[2] == "lab"
    is_at_lab = parts[0] == "@" and parts[1] == "lab"
    return is_y_lab or is_at_lab


def _rewrite_legacy_game_items(
    raw_lines: list[str], lab_exact: list[str], drop_set: set[str]
) -> tuple[list[str], bool]:
    new_lines: list[str] = []
    inserted_labs = False
    has_bmf_comment = False
    for line in raw_lines:
        if line == BMF_COMMENT:
            has_bmf_comment = True
            new_lines.append(line)
            continue
        if line.startswith("# Kind y:"):
            new_lines.append(
                "# Kind b (labs): 20 exact Discovery syntheticslab* locations (replacing noisy global sidetaskscompleted counter)"
            )
            continue
        parts = line.split()
        if parts and not line.startswith("#"):
            if _is_legacy_lab_rule(parts):
                if not inserted_labs:
                    new_lines.extend(lab_exact)
                    inserted_labs = True
                continue
            if line in drop_set:
                continue
        new_lines.append(line)
    if not inserted_labs:
        new_lines.extend(lab_exact)
    return new_lines, has_bmf_comment


def _insert_bmf_header_comment(lines: list[str]) -> None:
    last_comment_idx = -1
    for i, line in enumerate(lines):
        if line.startswith("#"):
            last_comment_idx = i
        else:
            break
    lines.insert(last_comment_idx + 1, BMF_COMMENT)


def _collect_existing_companions(lines: list[str]) -> set[tuple[str, str]]:
    pairs: set[tuple[str, str]] = set()
    for line in lines:
        if line.startswith("+ "):
            parts = line.split()
            if len(parts) == 3:
                pairs.add((parts[1], parts[2]))
    return pairs


def _append_stranger_lines(lines: list[str], stranger_extra: list[str]) -> int:
    existing_plus = _collect_existing_companions(lines)
    appended = 0
    for line in stranger_extra:
        parts = line.split()
        if parts[0] == "+":
            pair = (parts[1], parts[2])
            if pair in existing_plus:
                continue
            existing_plus.add(pair)
        lines.append(line)
        appended += 1
    return appended


def update_game_items(data_dir: Path, strangers_table_path: Path) -> dict:
    mg_path = data_dir / "mapgenie.json"
    gi_path = data_dir / "game_items.txt"
    mapgenie = json.loads(mg_path.read_text(encoding="utf-8-sig"))
    raw_lines = gi_path.read_text(encoding="ascii").splitlines()

    lab_exact = gir.lab_lines(mapgenie)
    if len(lab_exact) != 20:
        raise ValueError(f"Expected 20 exact Kitty Litter Lab lines, got {len(lab_exact)}")
    stranger_extra = gir.stranger_event_lines(mapgenie, strangers_table_path)

    drop_set = set(lab_exact) | set(stranger_extra)
    new_lines, has_bmf_comment = _rewrite_legacy_game_items(raw_lines, lab_exact, drop_set)
    if not has_bmf_comment:
        _insert_bmf_header_comment(new_lines)
    appended = _append_stranger_lines(new_lines, stranger_extra)

    gi_path.write_text("\n".join(new_lines) + "\n", encoding="ascii", newline="\n")
    return {
        "labs_b": len(lab_exact),
        "strangers_appended": appended,
        "total_lines": len(new_lines),
    }


def main() -> int:
    env_sync = os.environ.get("LEONIDA_STRANGERS_SYNC_JSON")
    default_sync = Path(env_sync) if env_sync else None
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument(
        "--sync-json",
        type=Path,
        default=default_sync,
        required=(default_sync is None),
        help="Path to strangers_events_sync.json (or set LEONIDA_STRANGERS_SYNC_JSON)",
    )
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
