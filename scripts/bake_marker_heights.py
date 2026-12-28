#!/usr/bin/env python3
"""Bakes 3D elevation ("wz") into mapgenie.json and gamersky.json from GTA 6's 8 m ground grid (SGGR v2).

Reads Save Garage's `ground.bin.gz` (8 m walkable navmesh grid over x: -9840..2576, y: -8184..9712, 0.1 m steps):
- Uses `upper` surface when present for Base Jumps, bridges/piers over water (non-underwater categories), and markers
  whose English/Chinese title or description explicitly places them on a rooftop, upper floor, balcony, or bridge deck
  (unless `ROAD_BIT` marks an ambiguous road deck for a non-bridge rooftop keyword, or text says "under the bridge").
- Uses `street` surface for standard land markers.
- Uses `0.0` (sea level) for open-water / underwater markers inside grid bounds; omits `"wz"` if out of bounds.

Usage:
    python scripts/bake_marker_heights.py [--data assets/data] [--ground <path/to/ground.bin.gz>] [--dry-run]
"""
import argparse
import array
import gzip
import json
import math
import os
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

NONE, WATER = 0, 1
ROAD_BIT = 0x8000

# Categories always on upper surface when available (Base Jump / 定点跳伞)
UPPER_CATEGORIES = {
    ("mapgenie", 29057),
    ("gamersky", 10317),
}

# Categories at/under water surface (Shipwreck, Underwater Discoveries / 水下发现)
WATER_CATEGORIES = {
    ("mapgenie", 29148),
    ("mapgenie", 29150),
    ("gamersky", 10295),
}

UNDER_RE = re.compile(
    r"\b(?:under|underneath|below|beneath)\s+(?:the\s+|a\s+|an\s+)?"
    r"(?:bridge|overpass|pier|highway|freeway|dock|boardwalk|stairs|staircase|ramp)\b"
    r"|\b(?:underpass|basement|underground|sewer|tunnel|submerged|underwater|seafloor|ocean\s+floor)\b"
    r"|桥下|大桥下|高架下|高架桥下|栈桥下|码头下|地下|水下|海底|隧道内|下水道",
    re.IGNORECASE,
)

ROOF_RE = re.compile(
    r"\b(?:rooftop|on\s+the\s+roof|on\s+a\s+roof|roof\s+of|top\s+of\s+the\s+(?:building|hotel|motel|tower|roof|structure|warehouse|garage|apartment|hospital|mall|casino)"
    r"|upper\s+floor|top\s+floor|second\s+floor|2nd\s+floor|third\s+floor|3rd\s+floor"
    r"|on\s+the\s+balcony|on\s+a\s+balcony|balcony\s+of|penthouse|helipad|crane|water\s+tower|catwalk)\b"
    r"|屋顶|楼顶|天台|房顶|顶楼|顶层|二楼|三楼|阳台上|停机坪|水塔顶|吊车上",
    re.IGNORECASE,
)

BRIDGE_RE = re.compile(
    r"\b(?:on\s+the\s+bridge|on\s+a\s+bridge|on\s+the\s+overpass|highway\s+overpass|freeway\s+overpass|bridge\s+deck|middle\s+of\s+the\s+bridge)\b"
    r"|高架桥上|大桥上|桥面上|天桥上|立交桥上",
    re.IGNORECASE,
)


def _planes(raw: bytes, at: int, n: int) -> array.array:
    lo, hi = raw[at:at + n], raw[at + n:at + 2 * n]
    if len(hi) != n:
        raise ValueError("Truncated SGGR plane data")
    b = bytearray(2 * n)
    b[0::2], b[1::2] = lo, hi
    a = array.array("H", bytes(b))
    if sys.byteorder == "big":
        a.byteswap()
    return a


class GroundGrid:
    def __init__(self, path: Path):
        raw = gzip.decompress(path.read_bytes())
        if raw[:4] != b"SGGR":
            raise ValueError(f"{path}: invalid magic {raw[:4]!r}")
        ver, cell, w, h, x_min, y_max = struct.unpack_from("<HHHHii", raw, 4)
        n = w * h
        if ver != 2 or len(raw) != 20 + 6 * n:
            raise ValueError(f"{path}: unsupported SGGR version={ver} len={len(raw)}")
        self.cell = cell
        self.w = w
        self.h = h
        self.x_min = x_min
        self.y_max = y_max
        self.x_max = x_min + w * cell
        self.y_min = y_max - h * cell
        self.street = _planes(raw, 20, n)
        self.down = _planes(raw, 20 + 2 * n, n)
        self.up = _planes(raw, 20 + 4 * n, n)

    @staticmethod
    def decode_z(code: int) -> float:
        return round((code - 4000) / 10.0, 1)

    def _in_bounds(self, wx: float, wy: float) -> bool:
        return self.x_min <= wx < self.x_max and self.y_min < wy <= self.y_max

    def _resolve_upper_surface(
        self, source: str, cat_id: int, s: int, u: int, road_deck: bool, text: str
    ) -> tuple[float | None, str]:
        if u <= 0 or UNDER_RE.search(text):
            return None, ""
        upper_z = self.decode_z(s + u)
        if (source, cat_id) in UPPER_CATEGORIES:
            return upper_z, "upper_cat"
        if BRIDGE_RE.search(text):
            return upper_z, "bridge_kw"
        # For building rooftop keywords, avoid snapping onto an elevated highway overpass (ROAD_BIT)
        # unless there is no road deck flag or upper_z is modest/clearly building roof.
        if ROOF_RE.search(text) and not road_deck:
            return upper_z, "roof_kw"
        return None, ""

    def resolve_marker_z(self, source: str, cat_id: int, wx: float, wy: float, text: str) -> tuple[float | None, str]:
        if not (math.isfinite(wx) and math.isfinite(wy)):
            return None, "invalid"
        is_water_cat = (source, cat_id) in WATER_CATEGORIES
        if not self._in_bounds(wx, wy):
            # Offshore out-of-bounds ocean markers sit at sea level if underwater/water category
            return (0.0, "ocean_oob") if is_water_cat else (None, "out_of_bounds")
        if is_water_cat:
            return 0.0, "water_cat"

        c = min(self.w - 1, max(0, int((wx - self.x_min) // self.cell)))
        r = min(self.h - 1, max(0, int((self.y_max - wy) // self.cell)))
        idx = r * self.w + c
        s = self.street[idx]
        u_raw = self.up[idx]
        u = u_raw & ~ROAD_BIT

        if s == WATER:
            # In SGGR v2, a WATER cell with u > 0 holds a pier, dock, or bridge deck at absolute code u.
            if u > 0 and not UNDER_RE.search(text):
                return self.decode_z(u), "water_deck"
            return 0.0, "water"
        if s == NONE:
            return None, "no_ground"

        upper_z, upper_kind = self._resolve_upper_surface(source, cat_id, s, u, bool(u_raw & ROAD_BIT), text)
        if upper_z is not None:
            return upper_z, upper_kind
        return self.decode_z(s), "street"


def load_localized_texts(data_dir: Path) -> tuple[dict[str, str], dict[str, str]]:
    mg_extra: dict[str, list[str]] = {}
    gs_extra: dict[str, list[str]] = {}
    for code in ("zh", "en"):
        p = data_dir / f"markers.{code}.json"
        if not p.exists():
            continue
        obj = json.loads(p.read_text(encoding="utf-8-sig"))
        for mid, entry in (obj.get("markers") or {}).items():
            if isinstance(entry, dict):
                mg_extra.setdefault(mid, []).append(f"{entry.get('title', '')} {entry.get('desc', '')}")
        gs_part = (obj.get("gamersky") or {}).get("markers") or {}
        for mid, entry in gs_part.items():
            if isinstance(entry, dict):
                gs_extra.setdefault(mid, []).append(f"{entry.get('title', '')} {entry.get('desc', '')}")
    return (
        {k: " ".join(v) for k, v in mg_extra.items()},
        {k: " ".join(v) for k, v in gs_extra.items()},
    )


def bake_file(path: Path, source: str, grid: GroundGrid, extra_texts: dict[str, str], dry_run: bool) -> dict[str, int]:
    data = json.loads(path.read_text(encoding="utf-8-sig"))
    counts: dict[str, int] = {}
    for m in data.get("markers") or []:
        if m.get("exact3d") and isinstance(m.get("wz"), (int, float)) and math.isfinite(m["wz"]):
            counts["exact3d_kept"] = counts.get("exact3d_kept", 0) + 1
            continue
        mid = str(m.get("id", ""))
        text = f"{m.get('title', '')} {m.get('desc', '')} {extra_texts.get(mid, '')}"
        wz, kind = grid.resolve_marker_z(source, int(m.get("catId", 0)), float(m["wx"]), float(m["wy"]), text)
        counts[kind] = counts.get(kind, 0) + 1
        if wz is not None:
            m["wz"] = wz
        else:
            m.pop("wz", None)
    if not dry_run:
        path.write_bytes(json.dumps(data, ensure_ascii=False, separators=(",", ":")).encode("utf-8") + b"\n")
    return counts


def main() -> int:
    env_ground = os.environ.get("LEONIDA_GROUND_GRID")
    default_ground = Path(env_ground) if env_ground else None
    ap = argparse.ArgumentParser(description="Bake 3D marker elevation (wz) from SGGR v2 ground.bin.gz.")
    ap.add_argument("--data", type=Path, default=ROOT / "assets" / "data")
    ap.add_argument(
        "--ground",
        type=Path,
        default=default_ground,
        required=(default_ground is None),
        help="Path to SGGR v2 ground.bin.gz (or set LEONIDA_GROUND_GRID)",
    )
    ap.add_argument("--dry-run", action="store_true")
    args = ap.parse_args()

    if not args.ground.exists():
        print(f"ERROR: ground grid not found at {args.ground}", file=sys.stderr)
        return 1

    grid = GroundGrid(args.ground)
    mg_extra, gs_extra = load_localized_texts(args.data)
    for fn, src, extra in (
        ("mapgenie.json", "mapgenie", mg_extra),
        ("gamersky.json", "gamersky", gs_extra),
    ):
        p = args.data / fn
        counts = bake_file(p, src, grid, extra, args.dry_run)
        baked = sum(v for k, v in counts.items() if k not in ("out_of_bounds", "no_ground", "invalid"))
        total = sum(counts.values())
        print(f"{fn}: baked wz on {baked}/{total} markers -> {counts}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
