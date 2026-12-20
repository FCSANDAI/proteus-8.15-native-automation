"""Evidence-driven orthogonal autorouter for native schematic wiring.

The router is deliberately read-only.  It consumes a persisted native/DB
snapshot plus DB-maintained footprints, chooses a route, and returns a proposal
that must still pass the DB/native one-shot flow before anything is drawn.

Search contract
---------------
* First cell = arithmetic mean of DB ``instance_geometry.ink_*`` extents.
* Global search uses at most three halvings of that cell.  After a route is
  found, later halvings only search a corridor around the last feasible path.
* If a corridor search is blocked, slightly larger replacement windows are
  opened only around blocked frontier edges.  A successful local detour is
  spliced into a source-to-destination path again; the whole view is not
  recursively refined to the minimum cell.
* The minimum cell is 254000 raw per axis.  Clearance below 254000 raw is
  reported as ``tier=narrow`` and never rejects an otherwise legal path.
* Existing wires may be crossed at isolated points, but may not be overlapped
  for a positive length.  Collinear overlap is a hard geometry error.
* Parallel runs prefer 508000 raw (two minimum cells) of separation from
  existing wires.  One cell is the accepted fallback; this is a soft cost,
  never a rejection and never applies to perpendicular crossings.

Current scope: two different, free, visible component pins.  Existing-wire
mid-span branches (native DOT junctions) are intentionally not accepted here.
"""
from __future__ import annotations

import argparse
import hashlib
import heapq
import json
import math
import sqlite3
import sys
import time
from dataclasses import dataclass, field
from pathlib import Path
from typing import Callable, Iterable, Sequence


MIN_CELL = 254_000
WIDE_REFERENCE_RAW = 254_000
PARALLEL_PREFERRED_RAW = 2 * MIN_CELL
PARALLEL_FALLBACK_RAW = MIN_CELL
# A parallel run below the preferred gap pays up to twice its overlapping
# length (scaled by the gap deficit).  The live test board showed that 1.0
# still chose a 432000-raw one-grid valley; 2.0 reaches the preferred 508000
# gap.  At or beyond the preferred gap the added cost is exactly zero.
PARALLEL_SPACING_WEIGHT = 2.0
# Observed on the isolated v46 test instance (never saved): one native
# drawWire crossing a wire at right angles, and another travelling collinearly
# over an old wire, each added only the requested WIRE.  Neither split an old
# WIRE nor created a DOT or extra pin links.  Therefore existing-wire geometry
# is allowed for routing; a deliberate T must still begin on the chosen old
# wire and is handled by the native branch flow.
WIDTH_PENALTY_WEIGHT = 0.10
VIEW_PRESET = {
    "name": "exp3_main_view_inset",
    "min_x": -22_500_000,
    "max_x": 6_200_000,
    "min_y": -3_700_000,
    "max_y": 13_000_000,
}
COARSE_GLOBAL_ATTEMPTS = 3
LOCAL_EXPANSION_ROUNDS = 3

Point = tuple[int, int]
Rect = tuple[int, int, int, int]
Seg = tuple  # ("H", y, x0, x1) or ("V", x, y0, y1)


def _signed32(v: int) -> int:
    return v - 2**32 if v >= 2**31 else v


def _canon(v) -> str:
    return json.dumps(v, ensure_ascii=False, sort_keys=True, separators=(",", ":"))


def segment(a: Point, b: Point) -> Seg:
    if a == b:
        raise ValueError(f"zero-length segment at {a}")
    if a[0] == b[0]:
        return ("V", a[0], min(a[1], b[1]), max(a[1], b[1]))
    if a[1] == b[1]:
        return ("H", a[1], min(a[0], b[0]), max(a[0], b[0]))
    raise ValueError(f"not orthogonal: {a} -> {b}")


def hits(s: Seg, t: Seg) -> bool:
    """Closed-segment intersection, including touching."""
    if s[0] == t[0]:
        return s[1] == t[1] and max(s[2], t[2]) <= min(s[3], t[3])
    v, h = (s, t) if s[0] == "V" else (t, s)
    return h[2] <= v[1] <= h[3] and v[2] <= h[1] <= v[3]


def point_on(p: Point, s: Seg) -> bool:
    return (s[0] == "V" and p[0] == s[1] and s[2] <= p[1] <= s[3]) or (
        s[0] == "H" and p[1] == s[1] and s[2] <= p[0] <= s[3]
    )


def rect_point(r: Rect, p: Point) -> bool:
    return r[0] <= p[0] <= r[2] and r[1] <= p[1] <= r[3]


def rect_hits_segment(r: Rect, a: Point, b: Point) -> bool:
    """Closed solid rectangle vs closed orthogonal segment (interior counts)."""
    if a[0] == b[0]:
        return r[0] <= a[0] <= r[2] and max(min(a[1], b[1]), r[1]) <= min(max(a[1], b[1]), r[3])
    return r[1] <= a[1] <= r[3] and max(min(a[0], b[0]), r[0]) <= min(max(a[0], b[0]), r[2])


def point_seg_dist(p: Point, s: Seg) -> float:
    if s[0] == "V":
        dx = abs(p[0] - s[1])
        dy = max(s[2] - p[1], 0, p[1] - s[3])
    else:
        dy = abs(p[1] - s[1])
        dx = max(s[2] - p[0], 0, p[0] - s[3])
    return math.hypot(dx, dy)


def seg_dist(s: Seg, t: Seg) -> float:
    if hits(s, t):
        return 0.0
    if s[0] == "V":
        return min(point_seg_dist((s[1], s[2]), t), point_seg_dist((s[1], s[3]), t))
    return min(point_seg_dist((s[2], s[1]), t), point_seg_dist((s[3], s[1]), t))


def parallel_overlap(s: Seg, t: Seg) -> tuple[int, int] | None:
    """Return (perpendicular gap, shared length) for two parallel segments.

    A perpendicular crossing, a parallel segment with disjoint projection,
    and a parallel end-to-end touch all return ``None``: they have no shared
    length and therefore are not an overlap.  The caller can distinguish a
    zero gap (collinear overlap, forbidden) from a positive parallel gap.
    """
    if s[0] != t[0]:
        return None
    overlap = min(s[3], t[3]) - max(s[2], t[2])
    if overlap <= 0:
        return None
    return abs(s[1] - t[1]), overlap


def _point_rect_dist(p: Point, r: Rect) -> float:
    dx = max(r[0] - p[0], 0, p[0] - r[2])
    dy = max(r[1] - p[1], 0, p[1] - r[3])
    return math.hypot(dx, dy)


def seg_rect_dist(a: Point, b: Point, r: Rect) -> float:
    if rect_hits_segment(r, a, b):
        return 0.0
    s = segment(a, b)
    corners = ((r[0], r[1]), (r[0], r[3]), (r[2], r[1]), (r[2], r[3]))
    return min(
        _point_rect_dist(a, r),
        _point_rect_dist(b, r),
        *(point_seg_dist(p, s) for p in corners),
    )


def _unit(a: Point, b: Point) -> tuple[int, int]:
    dx, dy = b[0] - a[0], b[1] - a[1]
    return ((dx > 0) - (dx < 0), (dy > 0) - (dy < 0))


def _simplify(points: Sequence[Point]) -> list[Point]:
    out: list[Point] = []
    for p in points:
        if out and out[-1] == p:
            continue
        while len(out) >= 2:
            a, b = out[-2], out[-1]
            cross = (b[0] - a[0]) * (p[1] - b[1]) - (b[1] - a[1]) * (p[0] - b[0])
            forward = (b[0] - a[0]) * (p[0] - b[0]) + (b[1] - a[1]) * (p[1] - b[1])
            if cross == 0 and forward > 0:
                out.pop()
            else:
                break
        out.append(p)
    return out


def _route_length(points: Sequence[Point]) -> int:
    return sum(abs(b[0] - a[0]) + abs(b[1] - a[1]) for a, b in zip(points, points[1:]))


def _bend_smooth(board: Board, source: Pin, destination: Pin,
                 route: Sequence[Point], extra_check: Callable[[list[Point]], bool] | None = None,
                 spacing_board: Board | None = None,
                 ) -> tuple[list[Point], list[dict]]:
    """Remove equal-length staircase jogs left by corridor refinement.

    Length plus the soft parallel-spacing cost is the primary objective.  A
    replacement must pass the full hard-geometry check and an optional
    branch-T check, must not add bends, and must improve that objective or
    remove bends at equal cost.  It never crosses a new obstacle or overlaps
    an old wire just to look prettier.
    """
    spacing_board = spacing_board or board
    current = [(int(p[0]), int(p[1])) for p in route]
    changes: list[dict] = []
    while True:
        old_len = _route_length(current)
        old_bends = max(0, len(current) - 2)
        old_penalty = spacing_board.parallel_spacing(current)["penalty_cost_raw"]
        old_total = old_len + old_penalty
        best = None
        for i in range(len(current) - 2):
            a = current[i]
            for j in range(i + 2, len(current)):
                b = current[j]
                paths: list[list[Point]] = []
                if a[0] == b[0] or a[1] == b[1]:
                    paths.append([b])
                else:
                    paths.extend(([(a[0], b[1]), b], [(b[0], a[1]), b]))
                for elbow in paths:
                    candidate = _simplify(current[:i + 1] + elbow + current[j + 1:])
                    cand_len = _route_length(candidate)
                    cand_bends = max(0, len(candidate) - 2)
                    cand_penalty = spacing_board.parallel_spacing(candidate)["penalty_cost_raw"]
                    cand_total = cand_len + cand_penalty
                    if cand_bends > old_bends or not (
                        cand_total < old_total or (cand_total == old_total and cand_bends < old_bends)
                    ):
                        continue
                    if not board.evaluate(source, destination, candidate)["ok"]:
                        continue
                    if extra_check is not None and not extra_check(candidate):
                        continue
                    score = (cand_total, cand_bends, cand_len, len(candidate))
                    if best is None or score < best[0]:
                        best = (score, candidate, cand_len, cand_bends, cand_penalty, cand_total)
        if best is None:
            break
        _, new, new_len, new_bends, new_penalty, new_total = best
        changes.append({"before_points": len(current), "after_points": len(new),
                        "length_before": old_len, "length_after": new_len,
                        "bends_before": old_bends, "bends_after": new_bends,
                        "parallel_penalty_before": old_penalty,
                        "parallel_penalty_after": new_penalty,
                        "soft_cost_before": old_total, "soft_cost_after": new_total})
        current = new
    return current, changes


def _single_point_intersection(s: Seg, t: Seg, p: Point) -> bool:
    if not hits(s, t):
        return False
    if s[0] == t[0]:
        if s[1] != t[1]:
            return False
        lo, hi = max(s[2], t[2]), min(s[3], t[3])
        if lo != hi:
            return False
        return (p == (s[1], lo)) if s[0] == "V" else (p == (lo, s[1]))
    v, h = (s, t) if s[0] == "V" else (t, s)
    return p == (v[1], h[1])


@dataclass(frozen=True)
class Pin:
    text: str
    tip: Point
    outward: tuple[int, int]


@dataclass
class Board:
    view: Rect
    rects: list[tuple[str, Rect]] = field(default_factory=list)
    pins: list[Pin] = field(default_factory=list)
    wires: list[tuple[int, Seg]] = field(default_factory=list)
    terminal_boxes: list[tuple[str, Rect]] = field(default_factory=list)
    allow_wire_contacts: bool = False

    def in_view(self, p: Point) -> bool:
        r = self.view
        return r[0] <= p[0] <= r[2] and r[1] <= p[1] <= r[3]

    def point_blocker(self, p: Point) -> str | None:
        for name, r in self.rects:
            if rect_point(r, p):
                return f"inside {name} enclosure"
        for pin in self.pins:
            if p == pin.tip:
                return f"on {pin.text}"
        if not self.allow_wire_contacts:
            for wi, w in self.wires:
                if point_on(p, w):
                    return f"on existing wire[{wi}]"
        return None

    def edge_blocker(self, a: Point, b: Point, allowed: Iterable[Point] = ()) -> str | None:
        """Hard obstacle for a single edge; allowed pins are allowed only at its ends."""
        try:
            s = segment(a, b)
        except ValueError as e:
            return str(e)
        for name, r in self.rects:
            if rect_hits_segment(r, a, b):
                return f"touches {name} enclosure"
        allowed_set = set(allowed)
        for pin in self.pins:
            if pin.tip in allowed_set and pin.tip in (a, b):
                continue
            if point_on(pin.tip, s):
                return f"touches {pin.text}"
        for wi, w in self.wires:
            relation = parallel_overlap(s, w)
            if relation is not None and relation[0] == 0:
                return f"overlaps existing wire[{wi}] for {relation[1]} raw"
            if not self.allow_wire_contacts:
                if hits(s, w):
                    return f"touches existing wire[{wi}]"
        return None

    def overlapping_wire(self, a: Point, b: Point) -> dict | None:
        """Return the first positive-length collinear overlap, if any."""
        s = segment(a, b)
        for wi, w in self.wires:
            relation = parallel_overlap(s, w)
            if relation is not None and relation[0] == 0:
                return {"wire_index": wi, "overlap_raw": relation[1], "wire": w}
        return None

    def _parallel_edge(self, a: Point, b: Point) -> dict:
        """Soft spacing cost for one route edge against parallel old wires."""
        s = segment(a, b)
        penalty_numerator = 0
        relations: list[dict] = []
        for wi, w in self.wires:
            relation = parallel_overlap(s, w)
            if relation is None:
                continue
            gap, overlap = relation
            deficit = max(0, PARALLEL_PREFERRED_RAW - gap)
            if deficit:
                penalty_numerator += overlap * deficit
            relations.append({"wire_index": wi, "gap_raw": gap, "overlap_raw": overlap,
                              "preferred_raw": PARALLEL_PREFERRED_RAW})
        penalty = int(round(PARALLEL_SPACING_WEIGHT * penalty_numerator / PARALLEL_PREFERRED_RAW))
        return {"penalty_raw": penalty, "relations": relations}

    def parallel_spacing(self, route: Sequence[Point]) -> dict:
        """Summarize parallel-run spacing; perpendicular crossings are ignored."""
        route = [(int(p[0]), int(p[1])) for p in route]
        relations: list[dict] = []
        penalty = 0
        for index, (a, b) in enumerate(zip(route, route[1:])):
            if a == b:
                continue
            try:
                edge = self._parallel_edge(a, b)
            except ValueError:
                continue
            penalty += edge["penalty_raw"]
            for item in edge["relations"]:
                relations.append({"route_segment": index, **item})
        if relations:
            closest = min(relations, key=lambda x: (x["gap_raw"], -x["overlap_raw"], x["wire_index"]))
            minimum_gap = closest["gap_raw"]
            if minimum_gap >= PARALLEL_PREFERRED_RAW:
                tier = "two_or_more_grids"
            elif minimum_gap >= PARALLEL_FALLBACK_RAW:
                tier = "one_grid"
            else:
                tier = "below_one_grid"
        else:
            closest = None
            minimum_gap = None
            tier = "no_parallel_run"
        return {
            "preferred_gap_raw": PARALLEL_PREFERRED_RAW,
            "fallback_gap_raw": PARALLEL_FALLBACK_RAW,
            "minimum_gap_raw": minimum_gap,
            "tier": tier,
            "penalty_cost_raw": penalty,
            "below_preferred_overlap_raw": sum(
                x["overlap_raw"] for x in relations if x["gap_raw"] < PARALLEL_PREFERRED_RAW
            ),
            "closest": closest,
            "relations": relations,
            "only_parallel_same_axis_segments": True,
            "soft_preference_not_a_rejection": True,
        }

    def stub_blocker(self, pts: Sequence[Point], allowed_pin: Point) -> str | None:
        for a, b in zip(pts, pts[1:]):
            if a == b:
                continue
            why = self.edge_blocker(a, b, (allowed_pin,))
            if why:
                return why
        return None

    def edge_clearance(self, a: Point, b: Point) -> float:
        """Approximate clearance used only for soft width preference, in raw."""
        best = float("inf")
        for _, r in self.rects:
            best = min(best, seg_rect_dist(a, b, r))
        s = segment(a, b)
        for pin in self.pins:
            best = min(best, point_seg_dist(pin.tip, s))
        for _, w in self.wires:
            best = min(best, seg_dist(s, w))
        return best

    def evaluate(self, source: Pin, destination: Pin, route: Sequence[Point]) -> dict:
        findings: list[dict] = []

        def bad(code: str, message: str):
            findings.append({"code": code, "severity": "ERROR", "message": message})

        route = [tuple(p) for p in route]
        if not route or len(route) < 2:
            return {"ok": False, "findings": [{"code": "ROUTE_TOO_SHORT", "severity": "ERROR",
                                                "message": "At least two points are required"}],
                    "clearance_raw": None, "tier": None}
        if route[0] != source.tip or route[-1] != destination.tip:
            bad("ENDPOINTS", f"route must run exactly {source.tip} -> {destination.tip}")
        for p in route:
            if not self.in_view(p):
                bad("OUTSIDE_MAIN_VIEW", str(p))
                break
        segs: list[Seg] = []
        for a, b in zip(route, route[1:]):
            try:
                segs.append(segment(a, b))
            except ValueError as e:
                bad("NOT_ORTHOGONAL", str(e))
        if len(segs) == len(route) - 1:
            if _unit(route[0], route[1]) != source.outward:
                bad("WRONG_EXIT_DIRECTION", f"{source.text} must leave outward {source.outward}")
            if _unit(route[-2], route[-1]) != (-destination.outward[0], -destination.outward[1]):
                bad("WRONG_APPROACH_DIRECTION", f"{destination.text} must enter from its outward side")
            for i, (a, b) in enumerate(zip(route, route[1:])):
                allowed: set[Point] = set()
                if i == 0:
                    allowed.add(source.tip)
                if i == len(segs) - 1:
                    allowed.add(destination.tip)
                overlap = self.overlapping_wire(a, b)
                if overlap is not None:
                    bad("WIRE_OVERLAP", f"segment {i} {a}->{b}: overlaps existing wire"
                        f"[{overlap['wire_index']}] for {overlap['overlap_raw']} raw")
                    continue
                why = self.edge_blocker(a, b, allowed)
                if why:
                    bad("HARD_GEOMETRY", f"segment {i} {a}->{b}: {why}")
            for i in range(len(segs)):
                for j in range(i + 2, len(segs)):
                    if hits(segs[i], segs[j]):
                        bad("SELF_CONTACT", f"segments {i} and {j}")

        clearance = None
        nearest = None
        if len(segs) == len(route) - 1:
            candidates: list[tuple[float, str, str]] = []
            for name, r in self.rects:
                d = min(seg_rect_dist(a, b, r) for a, b in zip(route, route[1:]))
                candidates.append((d, "enclosure", name))
            for pin in self.pins:
                if pin.text in (source.text, destination.text):
                    continue
                candidates.append((min(point_seg_dist(pin.tip, s) for s in segs), "pin", pin.text))
            for wi, w in self.wires:
                candidates.append((min(seg_dist(s, w) for s in segs), "existing_wire", f"wire[{wi}]"))
            if candidates:
                clearance, kind, name = min(candidates, key=lambda x: x[0])
                clearance = round(clearance, 3)
                nearest = {"kind": kind, "name": name}
        tier = None if clearance is None else ("comfortable" if clearance >= WIDE_REFERENCE_RAW else "narrow")
        return {
            "ok": not findings,
            "findings": findings,
            "clearance_raw": clearance,
            "tier": tier,
            "comfort_reference_raw": WIDE_REFERENCE_RAW,
            "clearance_is_information_only": True,
            "parallel_spacing": self.parallel_spacing(route),
            "nearest": nearest,
            "endpoints": {
                "source": {"text": source.text, "tip": source.tip},
                "destination": {"text": destination.text, "tip": destination.tip},
            },
            "route": [list(p) for p in route],
        }


def _nearby_grid_lines(coord: int, step: int) -> list[int]:
    k = coord // step
    return sorted({k * step, (k + 1) * step})


def _next_strict_grid(coord: int, step: int, sign: int) -> int:
    if sign > 0:
        return (coord // step + 1) * step
    return ((coord - 1) // step) * step


def _gateways(board: Board, pin: Pin, sx: int, sy: int) -> tuple[list[dict], list[dict]]:
    gates: list[dict] = []
    rejected: list[dict] = []
    dx, dy = pin.outward
    if dx:
        gx = _next_strict_grid(pin.tip[0], sx, dx)
        for gy in _nearby_grid_lines(pin.tip[1], sy):
            pts = [pin.tip, (gx, pin.tip[1])]
            if gy != pin.tip[1]:
                pts.append((gx, gy))
            node = pts[-1]
            why = None
            if not board.in_view(node):
                why = "outside main view"
            else:
                why = board.stub_blocker(pts, pin.tip) or board.point_blocker(node)
            if why:
                rejected.append({"pin": pin.text, "node": list(node), "why": why})
                continue
            gates.append({"node": node, "stub": pts, "incoming": _unit(pts[-2], pts[-1])})
    elif dy:
        gy = _next_strict_grid(pin.tip[1], sy, dy)
        for gx in _nearby_grid_lines(pin.tip[0], sx):
            pts = [pin.tip, (pin.tip[0], gy)]
            if gx != pin.tip[0]:
                pts.append((gx, gy))
            node = pts[-1]
            why = None
            if not board.in_view(node):
                why = "outside main view"
            else:
                why = board.stub_blocker(pts, pin.tip) or board.point_blocker(node)
            if why:
                rejected.append({"pin": pin.text, "node": list(node), "why": why})
                continue
            gates.append({"node": node, "stub": pts, "incoming": _unit(pts[-2], pts[-1])})
    else:
        raise ValueError(f"{pin.text}: pin outward direction is not axis aligned")
    return gates, rejected


def _grid_axes(view: Rect, sx: int, sy: int) -> tuple[list[int], list[int]]:
    min_x, min_y, max_x, max_y = view
    x0 = -((-min_x) // sx) * sx  # ceil(min_x/sx)*sx
    x1 = (max_x // sx) * sx
    y0 = -((-min_y) // sy) * sy
    y1 = (max_y // sy) * sy
    return list(range(x0, x1 + 1, sx)), list(range(y0, y1 + 1, sy))


def _corridor(nodes: Sequence[Point], radius: int) -> Callable[[Point], bool]:
    nodes = list(nodes)
    if len(nodes) == 1:
        c = nodes[0]
        return lambda p: max(abs(p[0] - c[0]), abs(p[1] - c[1])) <= radius
    pairs = list(zip(nodes, nodes[1:]))

    def allowed(p: Point) -> bool:
        for a, b in pairs:
            if a[0] == b[0]:
                dx = abs(p[0] - a[0])
                dy = max(min(a[1], b[1]) - p[1], 0, p[1] - max(a[1], b[1]))
            else:
                dy = abs(p[1] - a[1])
                dx = max(min(a[0], b[0]) - p[0], 0, p[0] - max(a[0], b[0]))
            if max(dx, dy) <= radius:
                return True
        return False

    return allowed


def _search(
    board: Board,
    sx: int,
    sy: int,
    source: Pin,
    destination: Pin,
    allowed: Callable[[Point], bool] | None = None,
) -> dict:
    """Dijkstra on the lattice; returns the shortest bend-penalized route."""
    t0 = time.perf_counter()
    xs, ys = _grid_axes(board.view, sx, sy)
    if allowed is None:
        allowed = lambda p: True
    (start_all, start_rej), (goal_all, goal_rej) = (
        _gateways(board, source, sx, sy),
        _gateways(board, destination, sx, sy),
    )
    # Port gateways are always kept: a corridor/window bounds the interior of
    # the search, not the measured pin entry.  Membership is enforced on every
    # onward move below.
    starts = start_all
    goals = goal_all
    record = {
        "cell_wh_raw": [sx, sy],
        "grid_nodes_in_view": len(xs) * len(ys),
        "source_gateways": len(starts),
        "goal_gateways": len(goals),
    }
    if not starts or not goals:
        why = []
        if not starts:
            why.append({"end": "source", "rejected": start_rej})
        if not goals:
            why.append({"end": "target", "rejected": goal_rej})
        return {"found": False, "status": "no_valid_port_gateway", "why": why, "record": record,
                "blocked_attempts": [], "visited_states": 0}

    goal_by_node = {g["node"]: g for g in goals}
    goal_stub_segs = [segment(a, b) for g in goals for a, b in zip(g["stub"], g["stub"][1:])]
    turn_penalty = max(1, min(sx, sy) // 4)
    blocked_attempts: list[tuple[Point, Point, str]] = []
    best_found: dict | None = None
    total_visited = 0
    directions = ((1, 0), (0, 1), (-1, 0), (0, -1))
    clearance_cache: dict[tuple[Point, Point], float] = {}
    parallel_cache: dict[tuple[Point, Point], int] = {}

    for start in starts:
        start_node = start["node"]
        start_dir = start["incoming"]
        start_state = (start_node, start_dir)
        best = {start_state: 0}
        parent: dict[tuple[Point, tuple[int, int]], tuple[Point, tuple[int, int]] | None] = {start_state: None}
        pq: list[tuple[int, int, Point, tuple[int, int]]] = [(0, 0, start_node, start_dir)]
        serial = 0
        popped = 0
        start_stub_segs = [segment(a, b) for a, b in zip(start["stub"], start["stub"][1:])]

        def touches_stub(
            a: Point, b: Point, stub_segs: list[Seg], gateway: Point | None, *,
            gateway_at_start: bool,
        ) -> bool:
            s = segment(a, b)
            for ss in stub_segs:
                if not hits(s, ss):
                    continue
                shared_ok = gateway is not None and (
                    (gateway_at_start and a == gateway)
                    or (not gateway_at_start and b == gateway)
                )
                if shared_ok and _single_point_intersection(s, ss, gateway):
                    continue
                return True
            return False

        local_goal = None
        while pq:
            cost, _, node, incoming = heapq.heappop(pq)
            state = (node, incoming)
            if cost != best.get(state):
                continue
            popped += 1
            if node in goal_by_node:
                local_goal = node
                break
            ix, iy = node[0] // sx, node[1] // sy
            for ndir in directions:
                nxt = ((ix + ndir[0]) * sx, (iy + ndir[1]) * sy)
                if not board.in_view(nxt):
                    continue  # the fixed main-view rectangle is a hard bound
                if not allowed(nxt):
                    blocked_attempts.append((node, nxt, "outside_region"))
                    continue
                if board.point_blocker(nxt):
                    blocked_attempts.append((node, nxt, board.point_blocker(nxt) or "point blocked"))
                    continue
                why = board.edge_blocker(node, nxt)
                if why:
                    blocked_attempts.append((node, nxt, why))
                    continue
                if touches_stub(node, nxt, start_stub_segs, start_node, gateway_at_start=True):
                    blocked_attempts.append((node, nxt, "touches own source stub"))
                    continue
                if touches_stub(node, nxt, goal_stub_segs, nxt if nxt in goal_by_node else None,
                                gateway_at_start=False):
                    blocked_attempts.append((node, nxt, "touches a target stub"))
                    continue
                nstate = (nxt, ndir)
                step_len = sx if ndir[0] else sy
                key = (node, nxt) if node < nxt else (nxt, node)
                edge_clearance = clearance_cache.get(key)
                if edge_clearance is None:
                    edge_clearance = board.edge_clearance(node, nxt)
                    clearance_cache[key] = edge_clearance
                parallel_penalty = parallel_cache.get(key)
                if parallel_penalty is None:
                    parallel_penalty = board._parallel_edge(node, nxt)["penalty_raw"]
                    parallel_cache[key] = parallel_penalty
                # Width is a very weak tie-breaker.  The user's priority is a
                # short, clear route rather than a multi-million-unit detour
                # merely to turn a narrow-but-legal passage into 254k.  Even a
                # zero-clearance edge now costs at most 1.10x; a 254k+ edge is
                # exactly 1x.  Component bodies and non-target pins stay hard.
                ratio = min(1.0, edge_clearance / WIDE_REFERENCE_RAW)
                width_multiplier = 1.0 + WIDTH_PENALTY_WEIGHT * (1.0 - ratio)
                ncost = cost + int(round(step_len * width_multiplier)) + parallel_penalty + (
                    0 if ndir == incoming else turn_penalty
                )
                if ncost < best.get(nstate, 1 << 100):
                    best[nstate] = ncost
                    parent[nstate] = state
                    serial += 1
                    heapq.heappush(pq, (ncost, serial, nxt, ndir))
        total_visited += popped
        if local_goal is None:
            continue
        goal_gate = goal_by_node[local_goal]
        # Reconstruct the grid-node chain.
        nodes: list[Point] = []
        state = (local_goal, None)
        # Find the incoming-direction state that reached this goal.
        candidates = [s for s in parent if s[0] == local_goal]
        if not candidates:
            continue
        # Every goal state has a parent; choose the cheapest valid one.
        gdir = min(candidates, key=lambda s: best.get(s, 1 << 100))[1]
        state = (local_goal, gdir)
        while state is not None:
            nodes.append(state[0])
            state = parent[state]
        nodes.reverse()
        raw_pts = list(start["stub"]) + nodes[1:] + list(reversed(goal_gate["stub"]))[1:]
        simple = _simplify(raw_pts)
        ev = board.evaluate(source, destination, simple)
        if ev["ok"]:
            candidate = {
                "found": True,
                "status": "path_found",
                "route": simple,
                "grid_nodes": nodes,
                "start_gateway": start["node"],
                "goal_gateway": local_goal,
                "cost": best[(local_goal, gdir)],
                "record": record,
                "evaluation": ev,
                "blocked_attempts": blocked_attempts,
                "visited_states": total_visited,
            }
            if best_found is None or candidate["cost"] < best_found["cost"]:
                best_found = candidate
        else:
            record.setdefault("rejected_routes", []).append(ev["findings"][:4])

    if best_found is None:
        records = []
        for a, b, why in blocked_attempts[:12]:
            records.append({"from": list(a), "to": list(b), "why": why})
        return {
            "found": False,
            "status": "no_path",
            "record": record,
            "blocked_attempts": blocked_attempts,
            "blocked_examples": records,
            "visited_states": total_visited,
            "elapsed_ms": round((time.perf_counter() - t0) * 1000, 3),
        }
    best_found["record"] = record
    best_found["visited_states"] = total_visited
    best_found["local_elapsed_ms"] = round((time.perf_counter() - t0) * 1000, 3)
    best_found["elapsed_ms"] = best_found["local_elapsed_ms"]
    return best_found


def _window_union(view: Rect, centers: Sequence[Point], half: int) -> tuple[list[Rect], Callable[[Point], bool]]:
    boxes: list[Rect] = []
    for x, y in centers:
        boxes.append((max(view[0], x - half), max(view[1], y - half),
                      min(view[2], x + half), min(view[3], y + half)))
    # Merge overlapping/adjacent boxes to keep membership checks short.
    merged: list[Rect] = []
    for r in sorted(set(boxes)):
        if merged and r[0] <= merged[-1][2] and r[1] <= merged[-1][3] and r[2] >= merged[-1][0] and r[3] >= merged[-1][1]:
            q = merged[-1]
            merged[-1] = (min(q[0], r[0]), min(q[1], r[1]), max(q[2], r[2]), max(q[3], r[3]))
        else:
            merged.append(r)

    def inside(p: Point) -> bool:
        return any(r[0] <= p[0] <= r[2] and r[1] <= p[1] <= r[3] for r in merged)

    return merged, inside


def _local_centers(attempts: Sequence[tuple[Point, Point, str]], cell: int) -> list[Point]:
    """One local window per coarse cluster of blocked frontier edges."""
    bucket = max(1, cell * 4)
    groups: dict[tuple[int, int], Point] = {}
    for a, b, why in attempts:
        mid = ((a[0] + b[0]) // 2, (a[1] + b[1]) // 2)
        key = (mid[0] // bucket, mid[1] // bucket)
        groups.setdefault(key, mid)
    return [groups[k] for k in sorted(groups)]


def _short_attempt(rec: dict) -> dict:
    out = {k: rec[k] for k in (
        "attempt", "stage", "cell_wh_raw", "grid_nodes_in_view", "source_gateways",
        "goal_gateways", "status", "visited_states", "elapsed_ms", "path_node_count",
        "parent_cell_wh_raw", "corridor_radius_raw", "allowed_nodes", "window_count",
        "expansion_round",
    ) if k in rec}
    if "why" in rec:
        out["why"] = rec["why"]
    if "rejected_routes" in rec:
        out["rejected_routes"] = rec["rejected_routes"]
    return out


def route_board(
    board: Board,
    source_text: str,
    destination_text: str,
    initial_cell: tuple[int, int],
    min_cell: int = MIN_CELL,
    global_attempts: int = COARSE_GLOBAL_ATTEMPTS,
    local_rounds: int = LOCAL_EXPANSION_ROUNDS,
    corridor_radius_factor: float = 0.25,
    bend_smooth: bool = True,
) -> dict:
    src = next((p for p in board.pins if p.text == source_text), None)
    dst = next((p for p in board.pins if p.text == destination_text), None)
    if src is None or dst is None:
        missing = source_text if src is None else destination_text
        return {"ok": False, "status": "blocked", "findings": [{"code": "PIN_NOT_FOUND", "message": missing}],
                "route": None, "attempts": []}
    if source_text == destination_text or (src.tip == dst.tip):
        return {"ok": False, "status": "blocked", "findings": [{"code": "SAME_PIN", "message": "source and destination are the same pin"}],
                "route": None, "attempts": []}
    attempts: list[dict] = []
    chosen: dict | None = None
    sx, sy = initial_cell
    level = 0
    while level < global_attempts:
        t0 = time.perf_counter()
        res = _search(board, sx, sy, src, dst)
        rec = res["record"]
        rec.update(attempt=len(attempts) + 1, stage="global_coarse", status=res["status"],
                   visited_states=res["visited_states"], elapsed_ms=round((time.perf_counter() - t0) * 1000, 3))
        if res.get("why"):
            rec["why"] = res["why"]
        if res.get("blocked_examples"):
            rec["blocked_examples"] = res["blocked_examples"]
        attempts.append(rec)
        if res["found"]:
            chosen = res
            chosen["attempt"] = rec["attempt"]
            break
        level += 1
        sx, sy = max(min_cell, sx >> 1), max(min_cell, sy >> 1)

    local_used = False
    refinement_stopped = False
    refine_reason = None
    if chosen is not None:
        while True:
            nsx, nsy = max(min_cell, sx >> 1), max(min_cell, sy >> 1)
            if (nsx, nsy) == (sx, sy):
                break
            # Keep the source-to-destination chain order rather than sort order.
            parent_chain = list(chosen["grid_nodes"])
            radius = max(1, int(max(nsx, nsy) * corridor_radius_factor))
            corridor = _corridor(parent_chain, radius)
            t0 = time.perf_counter()
            res = _search(board, nsx, nsy, src, dst, corridor)
            rec = res["record"]
            rec.update(attempt=len(attempts) + 1, stage="corridor_refinement", status=res["status"],
                       parent_cell_wh_raw=[sx, sy], corridor_radius_raw=radius,
                       visited_states=res["visited_states"], elapsed_ms=round((time.perf_counter() - t0) * 1000, 3))
            if res.get("why"):
                rec["why"] = res["why"]
            if res.get("blocked_examples"):
                rec["blocked_examples"] = res["blocked_examples"]
            attempts.append(rec)
            if res["found"]:
                chosen = res
                chosen["attempt"] = rec["attempt"]
                sx, sy = nsx, nsy
                continue

            # Refine only local replacement windows around the blocked frontier.
            centers = _local_centers(res["blocked_attempts"], max(nsx, nsy))
            local_success = None
            for rnd in range(local_rounds):
                half = max(nsx, nsy) * (2 << rnd)
                boxes, inside_windows = _window_union(board.view, centers, half)
                union_allowed = lambda p, c=corridor, w=inside_windows: c(p) or w(p)
                axes_x, axes_y = _grid_axes(board.view, nsx, nsy)
                local_allowed_nodes = sum(1 for x in axes_x for y in axes_y if union_allowed((x, y)))
                t1 = time.perf_counter()
                lres = _search(board, nsx, nsy, src, dst, union_allowed)
                lrec = lres["record"]
                lrec.update(attempt=len(attempts) + 1, stage="local_escape", status=lres["status"],
                            parent_cell_wh_raw=[sx, sy], corridor_radius_raw=radius,
                            allowed_nodes=local_allowed_nodes, window_count=len(boxes),
                            expansion_round=rnd + 1,
                            visited_states=lres["visited_states"],
                            elapsed_ms=round((time.perf_counter() - t1) * 1000, 3))
                if lres.get("blocked_examples"):
                    lrec["blocked_examples"] = lres["blocked_examples"]
                if lres["found"]:
                    lrec["local_windows"] = [list(r) for r in boxes]
                    local_used = True
                    local_success = lres
                attempts.append(lrec)
                if lres["found"]:
                    chosen = lres
                    chosen["attempt"] = lrec["attempt"]
                    break
            if local_success is None:
                refinement_stopped = True
                refine_reason = "no path in corridor or bounded local escape windows; previous feasible route retained"
                break
            sx, sy = nsx, nsy

    if chosen is None:
        return {
            "ok": False,
            "status": "blocked",
            "findings": [{"code": "NO_ROUTE_FOUND", "severity": "INTERVENTION",
                          "message": "No legal route in bounded global coarse attempts; model decision required."}],
            "route": None,
            "attempts": attempts,
            "local_detour_used": local_used,
        }

    route = [tuple(p) for p in chosen["route"]]
    ev = chosen["evaluation"]
    smoothing: list[dict] = []
    if bend_smooth:
        smoothed, smoothing = _bend_smooth(board, src, dst, route)
        if smoothed != route:
            sev = board.evaluate(src, dst, smoothed)
            if sev["ok"]:
                route, ev = smoothed, sev
        else:
            smoothing = []
    return {
        "ok": ev["ok"],
        "status": "route_found",
        "route": [list(p) for p in route],
        "source": src.text,
        "destination": dst.text,
        "source_tip": list(src.tip),
        "destination_tip": list(dst.tip),
        "source_outward": list(src.outward),
        "destination_outward": list(dst.outward),
        "initial_cell_wh_raw": list(initial_cell),
        "minimum_cell_wh_raw": [min_cell, min_cell],
        "view_world": list(board.view),
        "attempts": attempts,
        "selected_attempt": chosen["attempt"],
        "refinement": {
            "stopped": refinement_stopped,
            "reason": refine_reason,
            "last_cell_wh_raw": [sx, sy],
            "local_detour_used": local_used,
        },
        "local_detour_used": local_used,
        "findings": ev["findings"],
        "clearance": {
            "clearance_raw": ev["clearance_raw"],
            "tier": ev["tier"],
            "comfort_reference_raw": WIDE_REFERENCE_RAW,
            "clearance_is_information_only": True,
            "nearest": ev["nearest"],
        },
        "clearance_raw": ev["clearance_raw"],
        "tier": ev["tier"],
        "nearest": ev["nearest"],
        "parallel_spacing": board.parallel_spacing(route),
        "bend_smoothing": smoothing,
    }


def load_board(root: Path, circuit: int, pid: int) -> tuple[Board, dict, dict]:
    """Read the latest reopened persisted state; never opens or calls Proteus."""
    root = Path(root).resolve()
    db = root / "operations.sqlite3"
    c = sqlite3.connect(f"file:{db.as_posix()}?mode=ro", uri=True)
    c.row_factory = sqlite3.Row
    st = c.execute("select * from w39_native_states where circuit_id=? order by id desc limit 1", (circuit,)).fetchone()
    if st is None:
        raise ValueError("no persisted w39 state for circuit")
    st = dict(st)
    if st["pid"] != pid:
        raise ValueError(f"latest DB PID {st['pid']} does not match requested {pid}")
    if st["phase"] not in ("reopened_persisted","draw_unsaved","label_unsaved","part_unsaved","terminal_unsaved") or \
       (st["persisted"] != 0 and st["phase"] != "reopened_persisted"):
        raise ValueError(f"latest phase {st['phase']} is not a verified editable state")
    geom = json.loads(st["geometry_json"])
    raw = json.loads(st["raw_json"])
    if hashlib.sha256(_canon(geom).encode()).hexdigest() != st["geometry_sha256"]:
        raise ValueError("geometry snapshot hash mismatch")
    if hashlib.sha256(_canon(raw).encode()).hexdigest() != st["raw_sha256"]:
        raise ValueError("raw snapshot hash mismatch")
    if geom.get("pid") != pid or raw.get("pid") != pid:
        raise ValueError("persisted snapshot status/PID mismatch")
    if raw["wire_count"] != st["wire_count"] or len(raw["wires"]) != raw["wire_count"]:
        raise ValueError("wire count differs from persisted snapshot")
    all_raw_flags = ("report_objects_match_dlist", "all_records_match_owner_links",
                     "all_routes_match_ends")
    if any(raw.get(k) is not True for k in all_raw_flags):
        raise ValueError("raw baseline is not self-consistent")
    # Older stored v45 raw evidence predates the summary flag but still has
    # owner_kind on every endpoint; derive the same check without rewriting it.
    endpoints_known = raw.get("all_wire_endpoints_known")
    if endpoints_known is None:
        endpoints_known = all(e.get("owner_kind") in ("component", "terminal", "dot")
                              for w in raw["wires"] for e in w["endpoints"])
    if endpoints_known is not True:
        raise ValueError("raw baseline has unknown wire endpoint owners")
    dot_count = int(raw.get("dot_count", 0) or 0)
    geom_status = geom.get("status")
    # The shipped v36d DLL's command 43 predates a native terminal+DOT
    # schematic.  On v46 it fills g_count/g_noncomponent_count/g_wire_count
    # and the independent raw list correctly, but returns status 57 from its
    # old "exactly one terminal" guard.  Accept that observation only when
    # every raw flag is true and the independent counts agree.  Older status0
    # snapshots remain accepted unchanged.  The stored native report is never
    # edited to pretend it returned 0.
    if geom_status not in (0, 57):
        raise ValueError(f"persisted geometry report has unsupported status {geom_status}")
    if geom.get("g_inspect_ok") != 1 or geom.get("g_count") != st["component_count"]:
        raise ValueError("geometry component count does not match persisted state")
    if geom.get("g_wire_count") != raw["wire_count"]:
        raise ValueError("geometry wire count does not match independent raw list")
    terminal_ends = [(e["x"], e["y"]) for w in raw["wires"] for e in w["endpoints"]
                     if e.get("owner_kind") == "terminal"]
    terminal_objects = {e["owner"] for w in raw["wires"] for e in w["endpoints"]
                        if e.get("owner_kind") == "terminal"}
    if len(terminal_objects) > 1:
        raise ValueError("loader scope currently supports at most one terminal object")
    expected_noncomponent = dot_count + len(terminal_objects)
    if geom.get("g_noncomponent_count") != expected_noncomponent:
        raise ValueError("geometry noncomponent count does not match raw DOT/terminal objects")
    if geom_status == 57 and dot_count == 0:
        raise ValueError("status 57 is accepted only for a raw-verified terminal+DOT state")

    instances = [dict(r) for r in c.execute(
        "select i.*,d.name as device_name from instances i left join devices d on d.id=i.device_id where i.circuit_id=? order by i.id",
        (circuit,),
    )]
    rects: list[tuple[str, Rect]] = []
    footprints: list[dict] = []
    pins: list[Pin] = []
    for r in instances:
        g = c.execute("select * from instance_geometry where instance_id=?", (r["id"],)).fetchone()
        if g is None:
            raise ValueError(f"missing DB footprint for {r['ref']}:{r['unit_label']}")
        g = dict(g)
        rects.append((f"{r['ref']}:{r['unit_label']} body",
                      (g["body_min_x"], g["body_min_y"], g["body_max_x"], g["body_max_y"])))
        w, h = g["ink_max_x"] - g["ink_min_x"], g["ink_max_y"] - g["ink_min_y"]
        footprints.append({"instance_id": r["id"], "name": f"{r['ref']}:{r['unit_label']}",
                           "ink_wh": [w, h]})
        for pr in c.execute("select * from instance_pins where instance_id=? order by rowid", (r["id"],)):
            pr = dict(pr)
            if not pr["is_hidden"]:
                out = ((pr["tip_x"] > pr["root_x"]) - (pr["tip_x"] < pr["root_x"]),
                       (pr["tip_y"] > pr["root_y"]) - (pr["tip_y"] < pr["root_y"]))
                pins.append(Pin(f"{r['ref']}:{r['unit_label']}.{pr['pin_name']}", (pr["tip_x"], pr["tip_y"]), out))
    terminals: list[tuple[str, Rect]] = []
    terminal_box_source = None
    if int(geom.get("tg_box_called", 0) or 0):
        t = tuple(_signed32(geom[f"tg_box{i}"]) for i in range(4))
        if t[0] > t[2] or t[1] > t[3]:
            raise ValueError("invalid terminal getter box")
        label = geom.get("t_new_label") or "+5V"
        terminals.append((f"{label} terminal", t))
        terminal_box_source = {"state_id": st["id"], "method": "stored native terminal getters"}
    elif terminal_objects:
        # v46's reopened record came from command43 status57, which stopped
        # before its getter fields were populated.  Reuse a previously
        # observed terminal box only when the native connection point is the
        # same as in that earlier report.  Prefer the current circuit's own
        # history; otherwise search earlier states of this isolated database.
        if len(set(terminal_ends)) != 1:
            raise ValueError("no-getter terminal has multiple distinct connection points")
        want = set(terminal_ends)
        fallback = None
        for old in c.execute("select * from w39_native_states where id<? order by id desc", (st["id"],)):
            og = json.loads(old["geometry_json"])
            if not int(og.get("tg_box_called", 0) or 0):
                continue
            if (og.get("tg_pin_x"), og.get("tg_pin_y")) not in want:
                continue
            fb = tuple(_signed32(og[f"tg_box{i}"]) for i in range(4))
            if fb[0] > fb[2] or fb[1] > fb[3]:
                continue
            oraw = json.loads(old["raw_json"])
            if not any(e.get("owner_kind") == "terminal" and (e["x"], e["y"]) in want
                       for ow in oraw["wires"] for e in ow["endpoints"]):
                continue
            fallback = (old["id"], og.get("t_new_label") or "+5V", fb)
            break
        if fallback is None:
            raise ValueError("terminal enclosure was not measured and no matching prior getter box exists")
        old_sid, label, t = fallback
        terminals.append((f"{label} terminal", t))
        terminal_box_source = {"state_id": old_sid,
                               "method": "prior native getter box reused for same measured terminal connection point"}
    rects.extend(terminals)
    wires: list[tuple[int, Seg]] = []
    for wi, w in enumerate(raw["wires"]):
        pts = [(p["x"], p["y"]) for p in w["route_points"]]
        for a, b in zip(pts, pts[1:]):
            wires.append((wi, segment(a, b)))
    view_tuple = (VIEW_PRESET["min_x"], VIEW_PRESET["min_y"], VIEW_PRESET["max_x"], VIEW_PRESET["max_y"])
    # All v45/v46 routing is for a new ordinary wire.  Native probes established
    # that crossing or overlapping old geometry does not auto-split/create DOT.
    # The explicit branch path below still requires its first perpendicular
    # contact to be the chosen old wire at its interior T anchor.
    board = Board(view=view_tuple, rects=rects, pins=pins, wires=wires,
                  terminal_boxes=terminals, allow_wire_contacts=True)
    attached = {(p["ref"], p["pin_label"]) for p in raw["attached_slots"]}
    # Free-pin router only.  Occupancy is still checked by Board.evaluate.
    occupied = sorted(f"{ref}.{label}" for ref, label in attached)
    meta = {
        "root": str(root),
        "db_sha256": hashlib.sha256(db.read_bytes()).hexdigest(),
        "state_id": st["id"],
        "phase": st["phase"],
        "pid": pid,
        "circuit": circuit,
        "wire_count": raw["wire_count"],
        "attached_pins": occupied,
        "dot_count": dot_count,
        "geometry_status": geom_status,
        "terminal_box_source": terminal_box_source,
        "wire_contact_policy": "geometric crossings/overlap allowed; no automatic DOT from probes",
        "footprints": footprints,
    }
    result = (board, {"geom": geom, "raw": raw, "state": st, "occupied": occupied}, meta)
    c.close()
    return result


def route_from_root(root: Path, circuit: int, pid: int, source: str, destination: str) -> dict:
    board, context, meta = load_board(root, circuit, pid)
    src = next((p for p in board.pins if p.text == source), None)
    dst = next((p for p in board.pins if p.text == destination), None)
    if src is None or dst is None:
        return {"ok": False, "status": "blocked", "findings": [{"code": "PIN_NOT_FOUND",
                "message": source if src is None else destination}], "route": None, "attempts": [], "baseline": meta}
    if source in meta["attached_pins"] or destination in meta["attached_pins"]:
        occ = [x for x in (source, destination) if x in meta["attached_pins"]]
        return {"ok": False, "status": "blocked",
                "findings": [{"code": "PIN_OCCUPIED", "message": "existing pin already linked: " + ", ".join(occ)}],
                "route": None, "attempts": [], "baseline": meta}
    widths = [x["ink_wh"][0] for x in meta["footprints"]]
    heights = [x["ink_wh"][1] for x in meta["footprints"]]
    if not widths:
        raise ValueError("no DB-maintained component footprints")
    cell = (max(1, round(sum(widths) / len(widths))), max(1, round(sum(heights) / len(heights))))
    result = route_board(board, source, destination, cell)
    result["baseline"] = meta
    result["average_cell_first_raw"] = list(cell)
    result["average_method"] = "arithmetic mean of current DB instance_geometry.ink widths/heights"
    result["minimum_cell_wh_raw"] = [MIN_CELL, MIN_CELL]
    result["view_world"] = list(board.view)
    result["view_preset"] = VIEW_PRESET["name"]
    result["scope"] = "free visible component pin -> different free visible component pin; no mid-wire branch/DOT"
    return result


def _wire_key(points: Sequence[Point]) -> tuple[Point, ...]:
    seq = tuple((int(p[0]), int(p[1])) for p in points)
    return min(seq, tuple(reversed(seq)))


def branch_route_from_root(root: Path, circuit: int, pid: int, source_net: str, destination: str) -> dict:
    """Automatically choose an existing-wire T anchor and route its new branch.

    The topology choice is the model's: tie the free destination pin to this
    existing net.  This function chooses the wire, legal interior lattice
    anchor and perpendicular departure direction, then reuses the same grid
    search.  The proposed native operation is one drawWire call from anchor to
    destination, which creates a native DOT and splits the old WIRE.  This
    function is read-only and does not itself approve a native DOT operation.
    """
    root = Path(root).resolve()
    board, context, meta = load_board(root, circuit, pid)
    dst = next((p for p in board.pins if p.text == destination), None)
    if dst is None:
        return {"ok": False, "status": "blocked", "findings": [{"code": "PIN_NOT_FOUND", "message": destination}],
                "route": None, "baseline": meta}
    if destination in meta["attached_pins"]:
        return {"ok": False, "status": "blocked",
                "findings": [{"code": "PIN_OCCUPIED", "message": "destination pin already linked: " + destination}],
                "route": None, "baseline": meta}
    db = root / "operations.sqlite3"
    c = sqlite3.connect(f"file:{db.as_posix()}?mode=ro", uri=True)
    c.row_factory = sqlite3.Row
    net = c.execute("select id,name from nets where circuit_id=? and name=?", (circuit, source_net)).fetchone()
    if net is None:
        c.close()
        return {"ok": False, "status": "blocked",
                "findings": [{"code": "NET_NOT_FOUND", "message": source_net}], "route": None, "baseline": meta}
    raw = context["raw"]
    raw_by_key = {_wire_key([(q["x"], q["y"]) for q in w["route_points"]]): (i, w)
                  for i, w in enumerate(raw["wires"])}
    initial_cell = (
        max(1, round(sum(x["ink_wh"][0] for x in meta["footprints"]) / len(meta["footprints"]))),
        max(1, round(sum(x["ink_wh"][1] for x in meta["footprints"]) / len(meta["footprints"]))),
    )
    candidates: list[tuple[dict, dict, int, tuple[int, int]]] = []
    rejected: list[dict] = []
    for wr in c.execute("select id,purpose from wires where circuit_id=? and net_id=? order by id", (circuit, net["id"])):
        pts_rows = list(c.execute("select x,y from wire_points where wire_id=? order by seq", (wr["id"],)))
        pts = [(q["x"], q["y"]) for q in pts_rows]
        match = raw_by_key.get(_wire_key(pts))
        if match is None:
            rejected.append({"wire_id": wr["id"], "why": "DB route does not match a raw WIRE"})
            continue
        raw_idx, raw_wire = match
        for si, (a, b) in enumerate(zip(pts, pts[1:])):
            try:
                old_seg = segment(a, b)
            except ValueError as e:
                rejected.append({"wire_id": wr["id"], "why": str(e)})
                continue
            # Lattice points strictly inside a straight segment, at the final
            # minimum pitch.  Segment endpoints are never anchor candidates.
            if a[0] == b[0]:
                lo, hi = sorted((a[1], b[1]))
                anchors = [(a[0], k * MIN_CELL) for k in range(lo // MIN_CELL + 1, (hi - 1) // MIN_CELL + 1)
                           if lo < k * MIN_CELL < hi]
                directions = [(-1, 0), (1, 0)]
            else:
                lo, hi = sorted((a[0], b[0]))
                anchors = [(k * MIN_CELL, a[1]) for k in range(lo // MIN_CELL + 1, (hi - 1) // MIN_CELL + 1)
                           if lo < k * MIN_CELL < hi]
                directions = [(0, -1), (0, 1)]
            for anchor in anchors:
                without = Board(view=board.view, rects=board.rects, pins=board.pins,
                                wires=[w for w in board.wires if w[0] != raw_idx])
                if without.point_blocker(anchor):
                    rejected.append({"wire_id": wr["id"], "anchor": list(anchor),
                                     "why": without.point_blocker(anchor)})
                    continue
                for direction in directions:
                    virtual = Pin(f"@branch:{wr['id']}@{anchor[0]},{anchor[1]}", anchor, direction)
                    trial = Board(view=board.view, rects=board.rects, pins=list(board.pins) + [virtual],
                                  wires=board.wires,
                                  terminal_boxes=board.terminal_boxes, allow_wire_contacts=True)
                    # Keep the selected old wire in the trial.  Perpendicular
                    # T contact is allowed, collinear overlap is a hard error,
                    # and its parallel runs now participate in spacing cost.
                    # The exact T-only re-check below remains authoritative
                    # for any other contact with this particular old wire.
                    res = route_board(trial, virtual.text, destination, initial_cell,
                                      corridor_radius_factor=1.0, bend_smooth=False)
                    short = {"wire_id": wr["id"], "raw_wire_index": raw_idx, "old_segment_index": si,
                             "anchor": list(anchor), "outward": list(direction), "ok": bool(res.get("ok")),
                             "status": res.get("status"), "clearance_raw": res.get("clearance_raw"),
                             "tier": res.get("tier"), "route": res.get("route")}
                    if not res.get("ok"):
                        short["findings"] = res.get("findings")
                        rejected.append(short)
                        continue
                    route = [tuple(p) for p in res["route"]]
                    selected_old_segs = [w for wi, w in board.wires if wi == raw_idx]

                    # Re-introduce the selected old wire only at its allowed T:
                    # exactly the first, perpendicular segment at the interior anchor.
                    def old_wire_bad(candidate: Sequence[Point]) -> list[dict]:
                        bad = []
                        for i, (u, v) in enumerate(zip(candidate, candidate[1:])):
                            s = segment(u, v)
                            for t in selected_old_segs:
                                if not hits(s, t):
                                    continue
                                allowed = (i == 0 and s[0] != t[0] and
                                           _single_point_intersection(s, t, anchor))
                                if not allowed:
                                    bad.append({"new_segment": i, "old_segment": list(t)})
                        return bad

                    bad_old = old_wire_bad(route)
                    if not bad_old:
                        smoothed, smoothing = _bend_smooth(
                            trial, virtual, dst, route,
                            extra_check=lambda candidate: not old_wire_bad(candidate),
                            spacing_board=board)
                        if smoothed != route:
                            sev = trial.evaluate(virtual, dst, smoothed)
                            if sev["ok"] and not old_wire_bad(smoothed):
                                res = dict(res)
                                res["route"] = [list(p) for p in smoothed]
                                res["evaluation"] = sev
                                res["findings"] = sev["findings"]
                                res["clearance_raw"] = sev["clearance_raw"]
                                res["tier"] = sev["tier"]
                                res["nearest"] = sev["nearest"]
                                res["parallel_spacing"] = board.parallel_spacing(smoothed)
                                res["bend_smoothing"] = smoothing
                                route, short["route"] = smoothed, [list(p) for p in smoothed]
                    if bad_old:
                        short.update(ok=False, status="touches_old_wire_away_from_T", findings=bad_old)
                        rejected.append(short)
                        continue
                    length = sum(abs(x2 - x1) + abs(y2 - y1) for (x1, y1), (x2, y2) in zip(route, route[1:]))
                    comfort = res.get("tier") == "comfortable"
                    spacing = board.parallel_spacing(route)
                    soft_cost = length + spacing["penalty_cost_raw"]
                    # Length plus the bounded soft parallel-spacing cost is
                    # the primary preference.  It stops paying once a parallel
                    # run reaches two grids; comfort only breaks remaining ties.
                    score = (soft_cost, length, 0 if comfort else 1,
                             -(res.get("clearance_raw") or 0.0))
                    candidates.append(({"score": list(score), "length_raw": length,
                                        "soft_cost_raw": soft_cost, "parallel_spacing": spacing,
                                        "result": res},
                                       short, wr["id"], tuple(direction)))
    c.close()
    if not candidates:
        return {"ok": False, "status": "blocked", "findings": [{"code": "NO_BRANCH_ROUTE_FOUND",
                "message": "No legal interior lattice anchor/route; model decision required."}],
                "route": None, "net": net["name"], "rejected": rejected[:80], "baseline": meta}
    candidate, short, wire_id, direction = min(candidates, key=lambda x: tuple(x[0]["score"]))
    res = candidate["result"]
    return {
        "ok": True,
        "status": "branch_route_found",
        "net": net["name"],
        "old_wire_id": wire_id,
        "old_wire_raw_index": short["raw_wire_index"],
        "anchor": short["anchor"],
        "outward": short["outward"],
        "destination": destination,
        "destination_tip": list(dst.tip),
        "route": res["route"],
        "clearance_raw": res.get("clearance_raw"),
        "tier": res.get("tier"),
        "nearest": res.get("nearest"),
        "parallel_spacing": candidate["parallel_spacing"],
        "soft_cost_raw": candidate["soft_cost_raw"],
        "route_attempt_count": len(res.get("attempts", [])),
        "local_detour_used": res.get("local_detour_used"),
        "refinement": res.get("refinement"),
        "bend_smoothing": res.get("bend_smoothing"),
        "attempts": res.get("attempts"),
        "candidates_tried": len(candidates),
        "score": candidate["score"],
        "length_raw": candidate["length_raw"],
        "average_cell_first_raw": list(initial_cell),
        "baseline": meta,
        "scope": "interior perpendicular T anchor on an existing WIRE in source_net -> free component pin; native DOT/split semantics, not yet a native write",
    }


def _main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--root", type=lambda p: Path(p).resolve(), required=True)
    ap.add_argument("--circuit", type=int, required=True)
    ap.add_argument("--pid", type=int, required=True)
    group = ap.add_mutually_exclusive_group(required=True)
    group.add_argument("--source")
    group.add_argument("--source-net")
    ap.add_argument("--destination", required=True)
    ap.add_argument("--out", type=lambda p: Path(p).resolve())
    args = ap.parse_args()
    if args.source_net:
        res = branch_route_from_root(args.root, args.circuit, args.pid, args.source_net, args.destination)
    else:
        res = route_from_root(args.root, args.circuit, args.pid, args.source, args.destination)
    if args.out:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(json.dumps(res, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    summary = {k: res.get(k) for k in (
        "ok", "status", "source", "destination", "route", "selected_attempt",
        "clearance_raw", "tier", "nearest", "local_detour_used", "refinement",
        "average_cell_first_raw", "findings", "net", "old_wire_id", "anchor", "outward",
    )}
    summary["attempts"] = _short_attempts(res.get("attempts", []))
    print(json.dumps(summary, ensure_ascii=False, indent=2))
    return 0 if res.get("ok") else 2


def _short_attempts(items: Sequence[dict]) -> list[dict]:
    return [_short_attempt(x) for x in items]


if __name__ == "__main__":
    raise SystemExit(_main())
