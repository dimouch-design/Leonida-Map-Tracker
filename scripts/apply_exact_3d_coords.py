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
import sys
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "scripts"))
import game_item_rules as gir  # noqa: E402
import merge_gamersky as mg_mod  # noqa: E402

DEFAULT_MATCHES = Path(
    r"C:\Users\56562\.gemini\antigravity\brain\7078e622-da7c-45b0-89e8-8d4ef43aab5b\scratch\rpf_3d\matched_3d_coords.json"
)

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


def normalize_match_table(raw_map: dict | None, prefix: str) -> dict[int, dict]:
    out: dict[int, dict] = {}
    if not isinstance(raw_map, dict):
        return out
    for raw_key, entry in raw_map.items():
        if not isinstance(entry, dict):
            continue
        if not entry.get("exact3d", True):
            continue
        k = str(raw_key).strip()
        if k.startswith(prefix):
            k = k[len(prefix):]
        try:
            mid = int(k)
        except ValueError:
            continue
        wx = entry.get("wx")
        wy = entry.get("wy")
        wz = entry.get("wz")
        if not all(isinstance(v, (int, float)) and math.isfinite(v) for v in (wx, wy, wz)):
            continue
        wx_f, wy_f, wz_f = float(wx), float(wy), float(wz)
        if not (WX_MIN <= wx_f <= WX_MAX and WY_MIN <= wy_f <= WY_MAX and WZ_MIN <= wz_f <= WZ_MAX):
            continue
        out[mid] = {
            "wx": clean_num(wx_f, 2),
            "wy": clean_num(wy_f, 2),
            "wz": clean_num(wz_f, 2),
            "tier": str(entry.get("tier", "exact3d")),
        }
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

    # Identify Gamersky-exclusive markers copied directly into mapgenie.json by merge_gamersky.py
    # (same ID in both files, excluding Yellow Boxes catId=10296 which add_yellow_boxes.py manages).
    links = mg_mod.read_links(links_path)[1] if links_path.exists() else {}
    skipped = mg_mod.read_decisions(decisions_path)[1] if decisions_path.exists() else set()
    mg_ids = set(orig_mg_by_id)
    gs_copied_ids = {
        m["id"]
        for m in gamersky["markers"]
        if m["id"] not in skipped
        and links.get(m["id"]) == m["id"]
        and m["id"] in mg_ids
        and orig_mg_by_id[m["id"]].get("catId") != YELLOW_BOX_CAT
    }

    # Keep copied Gamersky-exclusive markers strictly identical across gamersky.json and mapgenie.json
    for gid in gs_copied_ids:
        shared = gs_matches.get(gid) or mg_matches.get(gid)
        if shared is not None:
            gs_matches[gid] = shared
            mg_matches[gid] = shared

    mg_tier_counts: dict[str, int] = defaultdict(int)
    gs_tier_counts: dict[str, int] = defaultdict(int)

    for m in gamersky["markers"]:
        c = gs_matches.get(m["id"])
        if c is not None:
            set_marker_3d(m, c)
            gs_tier_counts[c["tier"]] += 1

    for m in mapgenie["markers"]:
        c = mg_matches.get(m["id"])
        if c is not None:
            set_marker_3d(m, c)
            mg_tier_counts[c["tier"]] += 1

    # Guard 1: Ensure no <1 m same-category/same-title collision among Gamersky-merged categories
    gs_by_id = {m["id"]: m for m in gamersky["markers"]}
    placed_added: dict[int, list[dict]] = defaultdict(list)
    reverted_collisions = 0
    for m in mapgenie["markers"]:
        if m["catId"] not in mg_mod.CATEGORIES:
            continue
        collided = any(
            math.hypot(m["wx"] - other["wx"], m["wy"] - other["wy"]) < 1.0 and m["title"] == other["title"]
            for other in placed_added[m["catId"]]
        )
        if collided and m["id"] in orig_mg_by_id:
            mid = m["id"]
            if mid in mg_matches:
                mg_tier_counts[mg_matches[mid]["tier"]] -= 1
            m.clear()
            m.update(copy.deepcopy(orig_mg_by_id[mid]))
            if mid in gs_copied_ids and mid in gs_by_id and mid in orig_gs_by_id:
                if mid in gs_matches:
                    gs_tier_counts[gs_matches[mid]["tier"]] -= 1
                gs_by_id[mid].clear()
                gs_by_id[mid].update(copy.deepcopy(orig_gs_by_id[mid]))
            reverted_collisions += 1
        placed_added[m["catId"]].append(m)

    # Guard 2: Ensure all 40 Illegal Operation <-> Safe pairings in game_items.txt remain unchanged
    reverted_safes = 0
    if before_safes:
        after_safes = gir.safe_lines(mapgenie)
        if after_safes != before_safes:
            mg_by_id = {m["id"]: m for m in mapgenie["markers"]}
            before_by_safe = {line.split()[2]: line.split()[1] for line in before_safes}
            after_by_safe = {line.split()[2]: line.split()[1] for line in after_safes}
            for safe_key, op_key in before_by_safe.items():
                if after_by_safe.get(safe_key) != op_key:
                    sid = int(safe_key[3:])
                    oid = int(op_key[3:])
                    for rid in (sid, oid):
                        if rid in mg_by_id and rid in orig_mg_by_id and mg_by_id[rid].get("exact3d"):
                            if rid in mg_matches:
                                mg_tier_counts[mg_matches[rid]["tier"]] -= 1
                            mg_by_id[rid].clear()
                            mg_by_id[rid].update(copy.deepcopy(orig_mg_by_id[rid]))
                            reverted_safes += 1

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
    ap = argparse.ArgumentParser(description="Apply exact 3D coordinates (wx, wy, wz, exact3d) to map datasets.")
    ap.add_argument("--matches", type=Path, default=DEFAULT_MATCHES)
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
