#!/usr/bin/env python3
"""Applies exact 0.00 m RPF9 `scenarioregions.rpf` (`spr_*.zmt`) 3D coordinates to `mapgenie.json` and `gamersky.json`.

Upgrades three scenario-placed collectible families from `rpf_scenario_collectibles.json`:
1. Collectible Cards (`collectible_card`, 342 unique hashes in `levdes_collectible_cards.zmt`):
   - Direct `collectable_hash` join via `assets/data/game_items.txt` (`kind == 'c'`).
   - Picks the nearest scenario candidate within a strict `<= 45.0 m` 2D sanity cap (correctly handling
     multi-spawn cards like `0x20440A6A`, `0x5300B78E`, `0x6BA59690` and skipping `0xE1E95D20` `Chastity - Standard`
     whose second spawn is 2,899 m away).
2. Meteorites (`meteorite`, `prop_am_collect_meteorite_alien_01a` in `levdes.zmt`):
   - Category-constrained 1-to-1 mutual-nearest-neighbor (`<= 25.0 m` 2D cap) against `Meteorite` markers.
3. Gold Doubloons (`doubloon`, `prop_am_ld_dis_goldcoin_01a` in `levdes.zmt`):
   - Category-constrained 1-to-1 mutual-nearest-neighbor (`<= 25.0 m` 2D cap) against `Gold Doubloon` markers.

Mirrors every upgraded MapGenie marker to consistent `gamersky.json` twins (`gamersky_links.txt`) within `45.0 m`.
"""
import argparse
import json
import math
import os
import sys
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "scripts"))
import apply_exact_3d_coords as a3d  # noqa: E402
import merge_gamersky as mg_mod  # noqa: E402


def _nearest_marker_for_points(pts: list[dict], markers: list[dict], max_dist_m: float) -> dict[int, tuple[int, float]]:
    best_m_for_p: dict[int, tuple[int, float]] = {}
    for pi, p in enumerate(pts):
        best_mid = -1
        best_d = max_dist_m + 1.0
        for m in markers:
            d = math.hypot(p["x"] - m["wx"], p["y"] - m["wy"])
            if d < best_d:
                best_d = d
                best_mid = m["id"]
        if best_mid >= 0 and best_d <= max_dist_m:
            best_m_for_p[pi] = (best_mid, best_d)
    return best_m_for_p


def _nearest_point_for_markers(pts: list[dict], markers: list[dict], max_dist_m: float) -> dict[int, tuple[int, float]]:
    best_p_for_m: dict[int, tuple[int, float]] = {}
    for m in markers:
        best_pi = -1
        best_d = max_dist_m + 1.0
        for pi, p in enumerate(pts):
            d = math.hypot(p["x"] - m["wx"], p["y"] - m["wy"])
            if d < best_d:
                best_d = d
                best_pi = pi
        if best_pi >= 0 and best_d <= max_dist_m:
            best_p_for_m[m["id"]] = (best_pi, best_d)
    return best_p_for_m


def mutual_nearest_neighbors(
    pts: list[dict], markers: list[dict], max_dist_m: float
) -> list[tuple[int, dict, float]]:
    if not pts or not markers:
        return []
    best_m_for_p = _nearest_marker_for_points(pts, markers, max_dist_m)
    best_p_for_m = _nearest_point_for_markers(pts, markers, max_dist_m)
    out: list[tuple[int, dict, float]] = []
    for pi, (mid, d2) in best_m_for_p.items():
        if best_p_for_m.get(mid, (-1, 0.0))[0] == pi:
            out.append((mid, pts[pi], d2))
    return out


def _is_exact_mg_collectible_row(ps: list[str]) -> bool:
    if len(ps) != 3 or ps[0] in ("=", "@", "+"):
        return False
    return ps[1] == "c" and ps[2].startswith("mg:")


def _load_exact_collectible_map(game_items_path: Path) -> dict[int, int]:
    gi_exact: dict[int, int] = {}
    for line in game_items_path.read_text(encoding="ascii").splitlines():
        if line.startswith("#"):
            continue
        ps = line.split()
        if _is_exact_mg_collectible_row(ps):
            gi_exact[int(ps[0], 16)] = int(ps[2][3:])
    return gi_exact


def _apply_card_scenario_upgrades(
    scenario_records: list[dict],
    gi_exact: dict[int, int],
    mg_by_id: dict[int, dict],
    card_max_dist_m: float,
    mg_upgrades: dict[str, dict],
    stats: dict[str, int],
) -> None:
    cards_by_mg: dict[int, list[dict]] = defaultdict(list)
    for rec in scenario_records:
        if rec.get("category") != "collectible_card":
            continue
        mid = gi_exact.get(int(str(rec["collectable_hash"]), 16))
        if mid is not None and mid in mg_by_id:
            cards_by_mg[mid].append(rec)

    for mid, cands in sorted(cards_by_mg.items()):
        m = mg_by_id[mid]
        best = min(cands, key=lambda r: math.hypot(r["x"] - m["wx"], r["y"] - m["wy"]))
        d2 = math.hypot(best["x"] - m["wx"], best["y"] - m["wy"])
        if d2 > card_max_dist_m:
            stats["cards_skipped_far"] += 1
            continue
        dz = abs(best["z"] - float(m.get("wz", best["z"])))
        mg_upgrades[str(mid)] = {
            "wx": best["x"],
            "wy": best["y"],
            "wz": best["z"],
            "exact3d": True,
            "tier": "rpf_scenario_card",
        }
        stats["cards_applied"] += 1
        if math.hypot(d2, dz) > 0.5:
            stats["cards_shifted_gt_05m"] += 1


def _apply_mnn_category_upgrades(
    scenario_records: list[dict],
    mapgenie_markers: list[dict],
    mg_cats: dict[int, str],
    mg_by_id: dict[int, dict],
    mnn_max_dist_m: float,
    mg_upgrades: dict[str, dict],
    stats: dict[str, int],
) -> None:
    specs = (
        ("meteorite", "Meteorite", "rpf_scenario_meteorite", "meteorites_applied", "meteorites_shifted_gt_05m"),
        ("doubloon", "Gold Doubloon", "rpf_scenario_doubloon", "doubloons_applied", "doubloons_shifted_gt_05m"),
    )
    for scen_cat, mg_cat_name, tier_tag, count_key, shift_key in specs:
        pts = [r for r in scenario_records if r.get("category") == scen_cat]
        markers = [m for m in mapgenie_markers if mg_cats[m["catId"]] == mg_cat_name]
        for mid, pt, d2 in mutual_nearest_neighbors(pts, markers, mnn_max_dist_m):
            m = mg_by_id[mid]
            dz = abs(pt["z"] - float(m.get("wz", pt["z"])))
            mg_upgrades[str(mid)] = {
                "wx": pt["x"],
                "wy": pt["y"],
                "wz": pt["z"],
                "exact3d": True,
                "tier": tier_tag,
            }
            stats[count_key] += 1
            if math.hypot(d2, dz) > 0.5:
                stats[shift_key] += 1


def _mirror_gamersky_twins(
    mg_upgrades: dict[str, dict],
    mg_to_gs: dict[int, list[int]],
    gs_by_id: dict[int, dict],
    twin_max_dist_m: float,
    stats: dict[str, int],
) -> dict[str, dict]:
    gs_upgrades: dict[str, dict] = {}
    for mid_str, entry in mg_upgrades.items():
        for gid in mg_to_gs.get(int(mid_str), []):
            gm = gs_by_id[gid]
            if math.hypot(gm["wx"] - entry["wx"], gm["wy"] - entry["wy"]) <= twin_max_dist_m:
                gs_upgrades[str(gid)] = dict(entry)
                stats["gs_twins_synced"] += 1
    return gs_upgrades


def build_scenario_upgrades(
    data_dir: Path,
    scenario_records: list[dict],
    card_max_dist_m: float = 45.0,
    mnn_max_dist_m: float = 25.0,
    twin_max_dist_m: float = 45.0,
) -> tuple[dict, dict]:
    mapgenie = json.loads((data_dir / "mapgenie.json").read_text(encoding="utf-8-sig"))
    gamersky = json.loads((data_dir / "gamersky.json").read_text(encoding="utf-8-sig"))
    mg_cats = {c["id"]: c["name"] for g in mapgenie["groups"] for c in g["categories"]}
    mg_by_id = {m["id"]: m for m in mapgenie["markers"]}
    gs_by_id = {m["id"]: m for m in gamersky["markers"]}

    links_path = data_dir / "gamersky_links.txt"
    _, gs_to_mg = mg_mod.read_links(links_path) if links_path.exists() else ([], {})
    mg_to_gs: dict[int, list[int]] = defaultdict(list)
    for gid, mid in gs_to_mg.items():
        if gid in gs_by_id:
            mg_to_gs[mid].append(gid)

    gi_exact = _load_exact_collectible_map(data_dir / "game_items.txt")
    mg_upgrades: dict[str, dict] = {}
    stats = {
        "cards_applied": 0,
        "cards_shifted_gt_05m": 0,
        "cards_skipped_far": 0,
        "meteorites_applied": 0,
        "meteorites_shifted_gt_05m": 0,
        "doubloons_applied": 0,
        "doubloons_shifted_gt_05m": 0,
        "gs_twins_synced": 0,
    }

    _apply_card_scenario_upgrades(scenario_records, gi_exact, mg_by_id, card_max_dist_m, mg_upgrades, stats)
    _apply_mnn_category_upgrades(
        scenario_records, mapgenie["markers"], mg_cats, mg_by_id, mnn_max_dist_m, mg_upgrades, stats
    )
    gs_upgrades = _mirror_gamersky_twins(mg_upgrades, mg_to_gs, gs_by_id, twin_max_dist_m, stats)
    return {"mapgenie": mg_upgrades, "gamersky": gs_upgrades}, stats


def main() -> int:
    env_scenario = os.environ.get("LEONIDA_SCENARIO_3D_JSON")
    default_scenario = Path(env_scenario) if env_scenario else None
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument(
        "--scenario-json",
        type=Path,
        default=default_scenario,
        required=(default_scenario is None),
        help="Path to rpf_scenario_collectibles.json (or set LEONIDA_SCENARIO_3D_JSON)",
    )
    ap.add_argument("--data", type=Path, default=ROOT / "assets" / "data")
    ap.add_argument("--dry-run", action="store_true")
    args = ap.parse_args()

    records = json.loads(args.scenario_json.read_text(encoding="utf-8"))
    matches_obj, stats = build_scenario_upgrades(args.data, records)
    summary = a3d.apply_coords(args.data, matches_obj, dry_run=args.dry_run)
    print("Scenario stats:", stats)
    print("Apply summary:", summary)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
