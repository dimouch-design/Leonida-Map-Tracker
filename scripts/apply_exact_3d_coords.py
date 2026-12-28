#!/usr/bin/env python3
"""Applies exact engine / RPF9 3D coordinates (wx, wy, wz, "exact3d": true) to mapgenie.json and gamersky.json.

Reads `matched_3d_coords.json` produced by the RPF9 + engine 3D matching pipeline:
  {
    "mapgenie": { "<id>": { "wx": float, "wy": float, "wz": float, "exact3d": true, ... } },
    "gamersky": { "<id>": { "wx": float, "wy": float, "wz": float, "exact3d": true, ... } },
    "stats": { ... }
  }

Invariants enforced:
- Finite world bounds check: wx in [-13000, 7000], wy in [-10000, 11000], wz in [-250, 1000].
- Recomputes normalized Web Mercator z=8 (127, 127) tile (tx, ty) via DEFAULT_CAL to 7 decimals.
- Keeps Gamersky-exclusive markers copied into mapgenie.json (via merge_gamersky.py) synchronized
  between gamersky.json and mapgenie.json so `merge_gamersky.py` remains 100% idempotent.
- Verifies no duplicate <1 m same-category/same-title collision among Gamersky-merged categories.
- Verifies all 40 Illegal Operation <-> Safe pairings (`game_item_rules.safe_lines`) remain intact.
- Preserves all marker IDs, categories, groups, regions, and localized texts.

Usage:
    python scripts/apply_exact_3d_coords.py [--matches <path>] [--data assets/data] [--dry-run]
"""
import argparse
import copy
import json
import math
import os
import sys
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "scripts"))
import game_item_rules as gir  # noqa: E402
import merge_gamersky as mg_mod  # noqa: E402

DEFAULT_CAL = {
    "ax": 3.0496009474e-05,
    "bx": 0.61589673,
    "ay": -3.0489054678e-05,
    "by": 0.52436612,
}

WX_MIN, WX_MAX = -13000.0, 7000.0
WY_MIN, WY_MAX = -10000.0, 11000.0
WZ_MIN, WZ_MAX = -250.0, 1000.0
YELLOW_BOX_CAT = 10296


def world_to_tile01(wx: float, wy: float) -> tuple[float, float]:
    tx = round(DEFAULT_CAL["ax"] * wx + DEFAULT_CAL["bx"], 7)
    ty = round(DEFAULT_CAL["ay"] * wy + DEFAULT_CAL["by"], 7)
    return tx, ty


def clean_num(val: float, ndigits: int = 2) -> float:
    r = round(float(val), ndigits)
    if r == 0.0:
        return 0.0
    return r


def _is_valid_world_coord(wx, wy, wz) -> bool:
    for v in (wx, wy, wz):
        if not isinstance(v, (int, float)) or not math.isfinite(v):
            return False
    in_x = WX_MIN <= float(wx) <= WX_MAX
    in_y = WY_MIN <= float(wy) <= WY_MAX
    in_z = WZ_MIN <= float(wz) <= WZ_MAX
    return in_x and in_y and in_z


def _parse_match_entry(raw_key, entry, prefix: str) -> tuple[int, dict] | None:
    if not isinstance(entry, dict) or not entry.get("exact3d", True):
        return None
    k = str(raw_key).strip()
    if k.startswith(prefix):
        k = k[len(prefix):]
    try:
        mid = int(k)
    except ValueError:
        return None
    wx, wy, wz = entry.get("wx"), entry.get("wy"), entry.get("wz")
    if not _is_valid_world_coord(wx, wy, wz):
        return None
    return mid, {
        "wx": clean_num(float(wx), 2),
        "wy": clean_num(float(wy), 2),
        "wz": clean_num(float(wz), 2),
        "tier": str(entry.get("tier", "exact3d")),
    }


def normalize_match_table(raw_map: dict | None, prefix: str) -> dict[int, dict]:
    out: dict[int, dict] = {}
    if not isinstance(raw_map, dict):
        return out
    for raw_key, entry in raw_map.items():
        parsed = _parse_match_entry(raw_key, entry, prefix)
        if parsed is not None:
            out[parsed[0]] = parsed[1]
    return out


def set_marker_3d(m: dict, coord: dict) -> None:
    wx, wy, wz = coord["wx"], coord["wy"], coord["wz"]
    tx, ty = world_to_tile01(wx, wy)
    m["tx"] = tx
    m["ty"] = ty
    m["wx"] = wx
    m["wy"] = wy
    m["wz"] = wz
    m["exact3d"] = True


def _is_copied_gamersky_marker(
    gid: int, orig_mg_by_id: dict[int, dict], links: dict[int, int], skipped: set[int]
) -> bool:
    if gid in skipped or links.get(gid) != gid:
        return False
    orig_mg = orig_mg_by_id.get(gid)
    return orig_mg is not None and orig_mg.get("catId") != YELLOW_BOX_CAT


def _find_copied_gamersky_ids(
    gamersky_markers: list[dict],
    orig_mg_by_id: dict[int, dict],
    links_path: Path,
    decisions_path: Path,
) -> set[int]:
    links = mg_mod.read_links(links_path)[1] if links_path.exists() else {}
    skipped = mg_mod.read_decisions(decisions_path)[1] if decisions_path.exists() else set()
    return {
        m["id"]
        for m in gamersky_markers
        if _is_copied_gamersky_marker(m["id"], orig_mg_by_id, links, skipped)
    }


def _sync_copied_matches(
    gs_copied_ids: set[int], gs_matches: dict[int, dict], mg_matches: dict[int, dict]
) -> None:
    for gid in gs_copied_ids:
        shared = gs_matches.get(gid) or mg_matches.get(gid)
        if shared is not None:
            gs_matches[gid] = shared
            mg_matches[gid] = shared


def _apply_dataset_matches(markers: list[dict], matches: dict[int, dict]) -> dict[str, int]:
    tier_counts: dict[str, int] = defaultdict(int)
    for m in markers:
        c = matches.get(m["id"])
        if c is not None:
            set_marker_3d(m, c)
            tier_counts[c["tier"]] += 1
    return tier_counts


def _has_merged_collision(m: dict, placed_in_cat: list[dict]) -> bool:
    for other in placed_in_cat:
        if m["title"] == other["title"] and math.hypot(m["wx"] - other["wx"], m["wy"] - other["wy"]) < 1.0:
            return True
    return False


def _revert_marker_in_place(
    marker: dict, mid: int, orig_by_id: dict[int, dict], matches: dict[int, dict], tier_counts: dict[str, int]
) -> None:
    if mid in matches:
        tier_counts[matches[mid]["tier"]] -= 1
    marker.clear()
    marker.update(copy.deepcopy(orig_by_id[mid]))


def _revert_merged_collisions(
    mapgenie: dict,
    gamersky: dict,
    orig_mg_by_id: dict[int, dict],
    orig_gs_by_id: dict[int, dict],
    gs_copied_ids: set[int],
    mg_matches: dict[int, dict],
    gs_matches: dict[int, dict],
    mg_tier_counts: dict[str, int],
    gs_tier_counts: dict[str, int],
) -> int:
    gs_by_id = {m["id"]: m for m in gamersky["markers"]}
    placed_added: dict[int, list[dict]] = defaultdict(list)
    reverted = 0
    for m in mapgenie["markers"]:
        if m["catId"] not in mg_mod.CATEGORIES:
            continue
        mid = m["id"]
        if _has_merged_collision(m, placed_added[m["catId"]]) and mid in orig_mg_by_id:
            _revert_marker_in_place(m, mid, orig_mg_by_id, mg_matches, mg_tier_counts)
            if mid in gs_copied_ids and mid in gs_by_id and mid in orig_gs_by_id:
                _revert_marker_in_place(gs_by_id[mid], mid, orig_gs_by_id, gs_matches, gs_tier_counts)
            reverted += 1
        placed_added[m["catId"]].append(m)
    return reverted


def _revert_safe_endpoint(
    rid: int,
    mg_by_id: dict[int, dict],
    orig_mg_by_id: dict[int, dict],
    mg_matches: dict[int, dict],
    mg_tier_counts: dict[str, int],
) -> int:
    marker = mg_by_id.get(rid)
    if marker is None or rid not in orig_mg_by_id or not marker.get("exact3d"):
        return 0
    _revert_marker_in_place(marker, rid, orig_mg_by_id, mg_matches, mg_tier_counts)
    return 1


def _revert_broken_safes(
    mapgenie: dict,
    before_safes: list[str],
    orig_mg_by_id: dict[int, dict],
    mg_matches: dict[int, dict],
    mg_tier_counts: dict[str, int],
) -> int:
    if not before_safes:
        return 0
    after_safes = gir.safe_lines(mapgenie)
    if after_safes == before_safes:
        return 0
    mg_by_id = {m["id"]: m for m in mapgenie["markers"]}
    before_by_safe = {line.split()[2]: line.split()[1] for line in before_safes}
    after_by_safe = {line.split()[2]: line.split()[1] for line in after_safes}
    reverted = 0
    for safe_key, op_key in before_by_safe.items():
        if after_by_safe.get(safe_key) != op_key:
            reverted += _revert_safe_endpoint(int(safe_key[3:]), mg_by_id, orig_mg_by_id, mg_matches, mg_tier_counts)
            reverted += _revert_safe_endpoint(int(op_key[3:]), mg_by_id, orig_mg_by_id, mg_matches, mg_tier_counts)
    return reverted


def apply_coords(
    data_dir: Path,
    matches_obj: dict,
    decisions_path: Path = ROOT / "scripts" / "data" / "gamersky_merge.txt",
    dry_run: bool = False,
) -> dict:
    mg_path = data_dir / "mapgenie.json"
    gs_path = data_dir / "gamersky.json"
    links_path = data_dir / "gamersky_links.txt"

    mapgenie = json.loads(mg_path.read_text(encoding="utf-8-sig"))
    gamersky = json.loads(gs_path.read_text(encoding="utf-8-sig"))
    orig_mg_by_id = {m["id"]: copy.deepcopy(m) for m in mapgenie["markers"]}
    orig_gs_by_id = {m["id"]: copy.deepcopy(m) for m in gamersky["markers"]}

    before_safes = gir.safe_lines(mapgenie)

    mg_matches = normalize_match_table(matches_obj.get("mapgenie"), "mg:")
    gs_matches = normalize_match_table(matches_obj.get("gamersky"), "gs:")

    gs_copied_ids = _find_copied_gamersky_ids(gamersky["markers"], orig_mg_by_id, links_path, decisions_path)
    _sync_copied_matches(gs_copied_ids, gs_matches, mg_matches)

    gs_tier_counts = _apply_dataset_matches(gamersky["markers"], gs_matches)
    mg_tier_counts = _apply_dataset_matches(mapgenie["markers"], mg_matches)

    reverted_collisions = _revert_merged_collisions(
        mapgenie, gamersky, orig_mg_by_id, orig_gs_by_id, gs_copied_ids,
        mg_matches, gs_matches, mg_tier_counts, gs_tier_counts,
    )
    reverted_safes = _revert_broken_safes(mapgenie, before_safes, orig_mg_by_id, mg_matches, mg_tier_counts)

    if not dry_run:
        mg_path.write_bytes(json.dumps(mapgenie, ensure_ascii=False, separators=(",", ":")).encode("utf-8") + b"\n")
        gs_path.write_bytes(json.dumps(gamersky, ensure_ascii=False, separators=(",", ":")).encode("utf-8") + b"\n")

    mg_exact_total = sum(1 for m in mapgenie["markers"] if m.get("exact3d"))
    gs_exact_total = sum(1 for m in gamersky["markers"] if m.get("exact3d"))
    return {
        "mapgenie_total": len(mapgenie["markers"]),
        "mapgenie_exact3d": mg_exact_total,
        "mapgenie_tiers": {k: v for k, v in sorted(mg_tier_counts.items()) if v > 0},
        "gamersky_total": len(gamersky["markers"]),
        "gamersky_exact3d": gs_exact_total,
        "gamersky_tiers": {k: v for k, v in sorted(gs_tier_counts.items()) if v > 0},
        "reverted_collisions": reverted_collisions,
        "reverted_safes": reverted_safes,
    }


def main() -> int:
    env_matches = os.environ.get("LEONIDA_MATCHED_3D_JSON")
    default_matches = Path(env_matches) if env_matches else None
    ap = argparse.ArgumentParser(description="Apply exact 3D coordinates (wx, wy, wz, exact3d) to map datasets.")
    ap.add_argument(
        "--matches",
        type=Path,
        default=default_matches,
        required=(default_matches is None),
        help="Path to matched_3d_coords.json (or set LEONIDA_MATCHED_3D_JSON)",
    )
    ap.add_argument("--data", type=Path, default=ROOT / "assets" / "data")
    ap.add_argument("--decisions", type=Path, default=ROOT / "scripts" / "data" / "gamersky_merge.txt")
    ap.add_argument("--dry-run", action="store_true")
    args = ap.parse_args()

    if not args.matches.exists():
        print(f"ERROR: matched 3D coordinates file not found: {args.matches}", file=sys.stderr)
        return 1

    matches_obj = json.loads(args.matches.read_text(encoding="utf-8-sig"))
    summary = apply_coords(args.data, matches_obj, args.decisions, dry_run=args.dry_run)
    print(
        f"Applied exact3d coordinates (dry_run={args.dry_run}): "
        f"mapgenie={summary['mapgenie_exact3d']}/{summary['mapgenie_total']} {summary['mapgenie_tiers']}, "
        f"gamersky={summary['gamersky_exact3d']}/{summary['gamersky_total']} {summary['gamersky_tiers']} "
        f"(reverted_collisions={summary['reverted_collisions']}, reverted_safes={summary['reverted_safes']})"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
