"""Class-dispatched native wiring behind the unified ``SchematicTool``.

It is seeded from the proven ``lab3wire`` implementation and uses the pinned
v86 backend.  ``connect(src, dst, net)`` routes between two free classified
pins and ``attach(net, dst)`` adds an automatic mid-wire T.  Both plan on the
read-only orthogonal router first and then make exactly one guarded native
draw.

Wire polylines and created terminals are kept in a small JSON ledger because
the native command-36 snapshot exposes only wire endpoints.  The ledger is a
design/audit aid, never a substitute for native readback.  After reopening,
``verify_state()`` checks native wire/terminal/Junction counts against it.
"""
from __future__ import annotations

import importlib.util
import json
import os
import sys
from dataclasses import asdict, dataclass
from pathlib import Path
from typing import Any

import schematicflow as parts
import schematicmodel as model


def _load_router():
    path = Path(__file__).resolve().parent / "router_core.py"
    spec = importlib.util.spec_from_file_location("_lab3_wire_router", path)
    if spec is None or spec.loader is None:
        raise ImportError(f"missing native wire router: {path}")
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module
    spec.loader.exec_module(module)
    return module


ar = _load_router()
MIN_CELL = 254000
START_CELL = (1016000, 762000)
SYMBOL_MARGIN = 20320
PIN_ENTRY_GAP = 20320
VIEW = (
    ar.VIEW_PRESET["min_x"], ar.VIEW_PRESET["min_y"],
    ar.VIEW_PRESET["max_x"], ar.VIEW_PRESET["max_y"],
)
# The old experiment-3 view stopped at y=-3,700,000 raw.  A real 74LS153's
# ground pin is lower (y=-4,318,000 at cts 0), and even the shifted state-input
# row needs more room.  That number was a search-region setting, not a native
# drawing limit.  Keep the same x bounds and extend only the bottom to cover
# the verified component pin geometry used by the reference sheets.
VIEW = (VIEW[0], -6_500_000, VIEW[2], VIEW[3])
_PIN_ALIASES = {
    "74LS139": {"1": "E", "2": "A", "3": "B", "4": "Y0", "5": "Y1", "6": "Y2", "7": "Y3"},
}
_TERMINAL_PIN_OFFSETS = {
    "DEFAULT": (MIN_CELL, 0), "INPUT": (MIN_CELL, 0), "DYNAMIC": (MIN_CELL, 0),
    "BUS": (MIN_CELL, 0), "NC": (MIN_CELL, 0),
    "OUTPUT": (-MIN_CELL, 0), "BIDIR": (-MIN_CELL, 0),
    "POWER": (0, -MIN_CELL), "TESTPOINT": (0, -MIN_CELL),
    "GROUND": (0, MIN_CELL), "CHASSIS": (0, MIN_CELL), "RETURN": (0, MIN_CELL),
}


@dataclass(frozen=True)
class WireResult:
    action: str
    net: str
    source: str
    destination: str
    route: tuple[tuple[int, int], ...]
    wire_ids: tuple[str, ...]
    dot_id: str | None
    receipt: str
    snapshot: model.SchematicInventory


def _signed32(value: int) -> int:
    value = int(value) & 0xFFFFFFFF
    return value - 0x100000000 if value >= 0x80000000 else value


def _sign(value: int) -> int:
    return (value > 0) - (value < 0)


_POWER_PIN_LABELS = {"VCC", "GND"}


def _outward(point: tuple[int, int], box: tuple[int, int, int, int]) -> tuple[int, int]:
    """Return the side through which a pin exits its painted symbol box.

    A box is not necessarily symmetric around its pins: the native component
    range includes reference/value text and may extend far below the symbol.
    Comparing the pin with the box centre therefore misclassifies a pin near
    a corner (for example 74LS153 pin B on the left edge, just above 1E).
    Use the nearest box side instead.  Pins just outside the native range are
    handled by the ordinary outside-side branches below.
    """
    x, y = point
    x0, y0, x2, y2 = box
    if x < x0:
        return (-1, 0)
    if x > x2:
        return (1, 0)
    if y < y0:
        return (0, -1)
    if y > y2:
        return (0, 1)
    distances = [
        (abs(x - x0), (-1, 0)),
        (abs(x - x2), (1, 0)),
        (abs(y - y0), (0, -1)),
        (abs(y - y2), (0, 1)),
    ]
    nearest = min(item[0] for item in distances)
    candidates = [direction for distance, direction in distances if distance == nearest]
    if len(candidates) == 1:
        return candidates[0]
    # A pin exactly on a corner is ambiguous from geometry alone.  Keep the
    # previous major-axis tie break only in this degenerate case.
    cx = (box[0] + box[2]) / 2.0
    cy = (box[1] + box[3]) / 2.0
    dx, dy = point[0] - cx, point[1] - cy
    direction = ((_sign(dx), 0) if abs(dx) >= abs(dy) else (0, _sign(dy)))
    if direction == (0, 0):
        raise ValueError(f"cannot infer outward direction for pin at {point} in box {box}")
    return direction


class CircuitSession(parts.SchematicSession):
    """Native component operations plus tracked, obstacle-aware wiring."""

    def __init__(self, pid: int, *, receipt_dir: str | Path, state_path: str | Path,
                 timeout_ms: int = 90000, has_dclock: bool = False) -> None:
        self.has_dclock = bool(has_dclock)
        super().__init__(pid, receipt_dir=receipt_dir, timeout_ms=timeout_ms)
        self.state_path = Path(state_path).resolve()
        if self.state_path.exists():
            self.state = json.loads(self.state_path.read_text(encoding="utf-8"))
            for key in ("wires", "dots", "terminals"):
                self.state.setdefault(key, [])
            self.state["pid"] = pid
        else:
            self.state = {"pid": pid, "wires": [], "dots": [], "terminals": []}
            self._save_state()

    def _save_state(self) -> None:
        self.state_path.parent.mkdir(parents=True, exist_ok=True)
        temp = self.state_path.with_suffix(self.state_path.suffix + ".tmp")
        temp.write_text(json.dumps(self.state, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        os.replace(temp, self.state_path)

    def create_terminal(self, *, kind: str, label: str, x: int, y: int) -> parts.Terminal:
        if any(item["label"] == label for item in self.state["terminals"]):
            raise parts.NativeToolError(
                f"terminal label {label!r} already exists in this session",
                phase="precondition",
            )
        if kind in _TERMINAL_PIN_OFFSETS:
            inventory = self.inspect_inventory()
            dx, dy = _TERMINAL_PIN_OFFSETS[kind]
            wanted_pin = (x + dx, y + dy)
            occupied = {
                pin.point for node in inventory.nodes for pin in node.pins
            }
            occupied.update(tuple(item["pin"]) for item in self.state["terminals"])
            if wanted_pin in occupied:
                raise parts.NativeToolError(
                    "terminal pin would coincide with an existing pin; leave a wire gap "
                    "instead of placing directly on a pin",
                    phase="precondition",
                )
        terminal = super().create_terminal(kind=kind, label=label, x=x, y=y)
        record = asdict(terminal)
        self.state["terminals"].append(record)
        self._save_state()
        return terminal

    def _next_id(self, prefix: str, existing: list[str]) -> str:
        n = 1
        while f"{prefix}{n}" in existing:
            n += 1
        return f"{prefix}{n}"

    def _resolve(
        self, endpoint: str, inventory: model.SchematicInventory
    ) -> dict[str, Any]:
        """Resolve through the classified object's own pin adapter."""
        resolved = model.resolve_endpoint(inventory, endpoint)
        node, pin = resolved.node, resolved.pin
        if node.box is None or len(node.box) != 4:
            raise parts.NativeToolError(
                f"{endpoint}: classified {node.kind} has no usable native range",
                phase="precondition",
            )
        return {
            "text": f"{node.name}:{pin.label}",
            "endpoint": endpoint,
            "tip": pin.point,
            "outward": _outward(pin.point, node.box),
            "kind": node.kind,
            "terminal": node.kind == model.KIND_TERMINAL,
            "dclock": node.kind == model.KIND_DCLOCK,
            "node": node,
            "pin": pin,
            "link": pin.link,
            "box": node.box,
        }

    def _occupied_tips(self, inventory: model.SchematicInventory) -> set[tuple[int, int]]:
        tips: set[tuple[int, int]] = set()
        for wire in self.state["wires"]:
            tips.add(tuple(wire["route"][0]))
            tips.add(tuple(wire["route"][-1]))
        for wire in inventory.wires:
            tips.add(wire.start)
            tips.add(wire.end)
        return tips

    def _pins_information(
        self, inventory: model.SchematicInventory
    ) -> dict[str, dict[str, Any]]:
        info: dict[str, dict[str, Any]] = {}
        for node in inventory.nodes:
            if node.kind == model.KIND_DOT:
                continue
            adapter = model.PIN_ADAPTERS.get(node.kind)
            if adapter is None:
                raise parts.NativeToolError(
                    f"no pin adapter for classified object class {node.kind!r}",
                    phase="precondition",
                )
            for raw_pin in node.pins:
                # Ask the class adapter for every selectable pin.  This keeps
                # DCLOCK's only-verified-P0 rule and terminal's single pin in
                # one place instead of duplicating a wildcard table here.
                pin = adapter.pin(node, raw_pin.label)
                text = f"{node.name}:{pin.label}"
                if text in info:
                    raise parts.NativeToolError(
                        f"duplicate selectable pin name {text!r} in classified inventory",
                        phase="precondition",
                    )
                info[text] = {
                    "text": text, "tip": pin.point,
                    "outward": _outward(pin.point, node.box),
                    "kind": node.kind, "terminal": node.kind == model.KIND_TERMINAL,
                    "dclock": node.kind == model.KIND_DCLOCK,
                    "node": node, "pin": pin, "link": pin.link, "box": node.box,
                }
        return info

    def _board(
        self,
        inventory: model.SchematicInventory,
        wires: list[dict[str, Any]],
        *,
        omit_terminals: tuple[str, ...] = (),
        extra_pins: tuple[Any, ...] = (),
    ):
        rects: list[tuple[str, tuple[int, int, int, int]]] = []
        for node in inventory.nodes:
            if node.kind == model.KIND_DOT:
                continue
            if node.kind == model.KIND_TERMINAL:
                if node.name not in omit_terminals:
                    if node.box is None or node.box[0] >= node.box[2] or node.box[1] >= node.box[3]:
                        raise parts.NativeToolError(
                            f"terminal {node.name} has no usable classified box ({node.box}); "
                            "save and reopen before routing",
                            phase="precondition",
                        )
                    rects.append((f"TERMINAL:{node.name}", tuple(node.box)))
                continue
            b = node.box
            if b[0] >= b[2] or b[1] >= b[3]:
                raise parts.NativeToolError(
                    f"{node.kind} {node.name} has no usable classified range ({b}); "
                    "save and reopen before routing",
                    phase="precondition",
                )
            envelope = (
                b[0] + SYMBOL_MARGIN, b[1] + SYMBOL_MARGIN,
                b[2] - SYMBOL_MARGIN, b[3] - SYMBOL_MARGIN,
            )
            # The native component box includes painted reference text and,
            # for the open switch, the sweep of its arm beyond the top pin.
            # If a real pin lies just inside a box edge, pull that edge to the
            # pin so the normal narrow pin-entry strip can open there.  This
            # only affects a boundary when the pin is within 300000 raw of it
            # (74LS73/74LS74-style symbols can put an output pin ~0.94 grid
            # inside the painted pin-number/range box; 150000 was too tight);
            # otherwise the whole ink envelope remains a hard obstacle.
            e0, e1, e2, e3 = envelope
            for pin in node.pins:
                px, py = pin.point
                if e0 < px < e2:
                    if px - e0 <= 300000:
                        e0 = px
                    if e2 - px <= 300000:
                        e2 = px
                if e1 < py < e3:
                    if py - e1 <= 300000:
                        e1 = py
                    if e3 - py <= 300000:
                        e3 = py
            envelope = (e0, e1, e2, e3)
            touches_x = any(pin.point[0] in (envelope[0], envelope[2]) for pin in node.pins)
            touches_y = any(pin.point[1] in (envelope[1], envelope[3]) for pin in node.pins)
            rects.append((
                f"{node.name} {node.kind} range",
                (
                    envelope[0] + (PIN_ENTRY_GAP if touches_x else 0),
                    envelope[1] + (PIN_ENTRY_GAP if touches_y else 0),
                    envelope[2] - (PIN_ENTRY_GAP if touches_x else 0),
                    envelope[3] - (PIN_ENTRY_GAP if touches_y else 0),
                ),
            ))
        pins = [
            ar.Pin(rec["text"], rec["tip"], rec["outward"])
            for rec in self._pins_information(inventory).values()
        ]
        pins.extend(extra_pins)
        segments = []
        for wire_index, wire in enumerate(wires):
            pts = [tuple(map(int, point)) for point in wire["route"]]
            for start, end in zip(pts, pts[1:]):
                segments.append((wire_index, ar.segment(start, end)))
        return ar.Board(
            view=VIEW, rects=rects, pins=pins, wires=segments,
            terminal_boxes=[], allow_wire_contacts=True,
        )

    @staticmethod
    def _intersection(s, t):
        v, h = (s, t) if s[0] == "V" else (t, s)
        return (v[1], h[1])

    def _contact_findings(self, board, route, *, selected=None, anchor=None, virtual=None):
        findings: list[str] = []
        pts = [tuple(p) for p in route]
        segs = [ar.segment(a, b) for a, b in zip(pts, pts[1:])]
        if selected is not None:
            if pts[0] != tuple(anchor):
                findings.append("branch does not start at anchor")
            if virtual is not None and ar._unit(pts[0], pts[1]) != tuple(virtual.outward):
                findings.append("wrong branch departure direction")
        for si, s in enumerate(segs):
            for wi, t in board.wires:
                if not ar.hits(s, t):
                    continue
                if selected is not None and wi == selected:
                    if not (si == 0 and s[0] != t[0] and ar.point_on(tuple(anchor), t)):
                        findings.append(f"selected wire reached outside T by segment {si}")
                    continue
                if s[0] == t[0]:
                    findings.append(f"collinear contact with another wire at segment {si}")
                    continue
                p = self._intersection(s, t)
                if p in pts[1:-1]:
                    findings.append(f"route turns on another wire at {p}")
                ends = (((t[1], t[2]), (t[1], t[3])) if t[0] == "V"
                        else ((t[2], t[1]), (t[3], t[1])))
                if p in ends:
                    findings.append(f"route touches an old wire endpoint/DOT at {p}")
        for p in pts[1:-1]:
            if any(ar.point_on(p, t) for _, t in board.wires):
                findings.append(f"route vertex lies on an old wire at {p}")
        return list(dict.fromkeys(findings))

    def _draw(
        self,
        *,
        action: str,
        net: str,
        source: dict[str, Any],
        destination: dict[str, Any],
        route: list[list[int]],
        branch: dict[str, Any] | None = None,
    ) -> tuple[dict[str, Any], Path, model.SchematicInventory, dict[str, Any]]:
        before = self.inspect_inventory()
        terminal_nodes = before.by_kind(model.KIND_TERMINAL)
        if len(before.wires) != len(self.state["wires"]):
            raise parts.NativeToolError(
                "wiring ledger wire count differs from classified native WIRE list before draw",
                phase="precondition",
            )
        if len(terminal_nodes) != len(self.state["terminals"]):
            raise parts.NativeToolError(
                "wiring ledger terminal count differs from classified native terminals before draw",
                phase="precondition",
            )
        if len(self.state["dots"]) != before.dot_count:
            raise parts.NativeToolError(
                "wiring ledger DOT count differs from classified native DOTs before draw",
                phase="precondition",
            )
        if before.noncomponent_count != before.terminal_count + before.dot_count + before.generator_count:
            raise parts.NativeToolError(
                "classified native noncomponent total is inconsistent before draw",
                phase="verification",
            )
        dclock_connect = branch is None and bool(
            source.get("dclock") or destination.get("dclock")
        )
        expected_wire_add = 2 if (branch is not None or dclock_connect) else 1
        flat = [v for point in route for v in point]
        flat += [0] * (128 - len(flat))
        fields = {
            "g_in_x1": route[0][0], "g_in_y1": route[0][1],
            "g_in_x2": route[-1][0], "g_in_y2": route[-1][1],
            "g_in_route_count": len(route), "g_in_route_xy": flat, "g_in_bus_flag": 0,
        }
        raw, receipt = self._request_once(
            action, self._ctl.CMD_G_DRAW_ONCE, fields=fields
        )
        self._require_ok(raw, command=self._ctl.CMD_G_DRAW_ONCE, action=action, receipt=receipt)
        after = self.inspect_inventory()
        problems: list[str] = []
        if raw.get("draw_wire_called") != 1 or raw.get("g_draw_result") != 1:
            problems.append("native drawWire was not recorded as one successful call")
        if raw.get("g_wire_count_before") != len(before.wires):
            problems.append("native pre-draw wire count differs")
        if raw.get("g_wire_count_after") != len(before.wires) + expected_wire_add:
            problems.append("native post-draw wire count differs from tree prediction")
        if len(after.wires) != len(before.wires) + expected_wire_add:
            problems.append("native readback wire count differs")
        if raw.get("g_count") != before.component_count or after.component_count != before.component_count:
            problems.append("native component count changed")
        if raw.get("g_noncomponent_count") != after.noncomponent_count:
            problems.append("native noncomponent count differs from classified readback")
        old_by_id = {node.object_id: node for node in before.nodes}
        new_by_id = {node.object_id: node for node in after.nodes}
        if set(old_by_id) - set(new_by_id):
            problems.append("classified native objects disappeared during draw")
        for object_id, old in old_by_id.items():
            new = new_by_id.get(object_id)
            if new is None:
                continue
            # A TERMINAL's native bounds getter follows its attached wire tree:
            # after a branch is T-ed into the terminal's net the reported box
            # can grow or shrink while label, CTS, pin point and flags stay
            # fixed.  Treat that derived box as attachment evidence, not as a
            # changed symbol; every other field is still compared exactly.
            old_box = None if old.kind == model.KIND_TERMINAL else old.box
            new_box = None if new.kind == model.KIND_TERMINAL else new.box
            old_shape = (
                old.kind, old.name, old.device, old.value, old.cts, old_box,
                old.flags, old.type_id,
                tuple((pin.label, pin.point) for pin in old.pins),
            )
            new_shape = (
                new.kind, new.name, new.device, new.value, new.cts, new_box,
                new.flags, new.type_id,
                tuple((pin.label, pin.point) for pin in new.pins),
            )
            if old_shape != new_shape:
                problems.append(
                    f"classified {old.kind} {old.name!r} fields other than attachment changed"
                )
                break
        old_wires = {wire.pointer: wire for wire in before.wires}
        new_wires = {wire.pointer: wire for wire in after.wires}
        added_wires = [new_wires[key] for key in new_wires.keys() - old_wires.keys()]
        removed_wires = [old_wires[key] for key in old_wires.keys() - new_wires.keys()]
        changed_existing_wires: list[int] = []
        for key in old_wires.keys() & new_wires.keys():
            if old_wires[key] != new_wires[key]:
                changed_existing_wires.append(key)
        old_dots = {node.object_id for node in before.nodes if node.kind == model.KIND_DOT}
        new_dots = [
            node for node in after.nodes
            if node.kind == model.KIND_DOT and node.object_id not in old_dots
        ]
        expected_dot_add = 1 if (branch is not None or dclock_connect) else 0
        if len(new_dots) != expected_dot_add or after.dot_count != before.dot_count + expected_dot_add:
            problems.append("classified native DOT count did not change as expected")
        if branch is None:
            if removed_wires or len(added_wires) != expected_wire_add:
                problems.append("new native WIRE object count differs from prediction")
        else:
            # A native T splits the selected old WIRE into two pieces and
            # adds the branch (net +2).  It can replace that old pointer, so
            # three new pointers with one removed is the normal observed form.
            if len(removed_wires) not in (0, 1):
                problems.append("native T replaced an unexpected number of existing WIRE objects")
            if len(added_wires) != expected_wire_add + len(removed_wires):
                problems.append("new native WIRE object count differs from split + branch prediction")

        topology: dict[str, Any] = {
            "added_wires": tuple(added_wires), "removed_wires": tuple(removed_wires),
            "new_dots": tuple(new_dots), "stub": None, "main": None,
            "clock": None, "dot": None,
        }
        if dclock_connect and not problems:
            assert branch is None
            clock_rec = source if source.get("dclock") else destination
            other_rec = destination if source.get("dclock") else source
            clock_node = clock_rec["node"]
            other_node = other_rec["node"]
            first_pin = clock_node.pins[0]
            if tuple(pin.label for pin in clock_node.pins) != (model.DCLOCK_P0,):
                problems.append("DCLOCK classified record is not limited to its verified P0")
            if first_pin.link:
                problems.append("DCLOCK P0 was already attached before composite draw")
            if len(new_dots) == 1 and len(added_wires) == 2:
                dot = new_dots[0]
                edges = {
                    frozenset((wire.owner1, wire.owner2)): wire for wire in added_wires
                }
                clock_edge = frozenset((clock_node.object_id, dot.object_id))
                other_edge = frozenset((dot.object_id, other_node.object_id))
                if set(edges) != {clock_edge, other_edge}:
                    problems.append(
                        "DCLOCK WIRE owners are not clock -> native DOT -> destination"
                    )
                else:
                    stub = edges[clock_edge]
                    main = edges[other_edge]
                    clock_point = first_pin.point
                    other_point = other_rec["tip"]
                    if not (stub.start == stub.end == clock_point):
                        problems.append(
                            "DCLOCK clock-side WIRE is not the verified zero-length stub at P0"
                        )
                    if {main.start, main.end} != {clock_point, other_point}:
                        problems.append("DCLOCK main WIRE endpoints are not P0 and the named destination")
                    if main.pointer == stub.pointer:
                        problems.append("DCLOCK stub and main WIRE share one pointer")
                    if other_node.kind in {model.KIND_COMPONENT, model.KIND_ACTIVE}:
                        try:
                            after_other = next(
                                node for node in after.nodes
                                if node.kind == other_node.kind and node.name == other_node.name
                            )
                        except StopIteration:
                            problems.append("destination disappeared from classified readback")
                        else:
                            other_pins = [pin for pin in after_other.pins if pin.label == other_rec["pin"].label]
                            if len(other_pins) != 1 or other_pins[0].link != main.pointer:
                                problems.append("destination pin link is not the DCLOCK main WIRE")
                    topology.update(stub=stub, main=main, dot=dot, clock=clock_node)

        # Ordinary/ACTIVE pin links are compared by classified object ID.  A
        # DCLOCK slot is deliberately excluded: when pending is nonzero its
        # cached pre-wire slot is not a new observation.  Reopen verifies it
        # directly through command 81.
        def links(inventory):
            return {
                (node.object_id, pin.label): pin.link
                for node in inventory.nodes
                if node.kind in {model.KIND_COMPONENT, model.KIND_ACTIVE}
                for pin in node.pins
            }

        old_links, new_links = links(before), links(after)
        changed_links = {key for key in old_links if old_links[key] != new_links.get(key)}
        expected_link_keys: set[tuple[int, str]] = set()
        old_endpoint_pin_keys: set[tuple[int, str]] = set()
        if branch is None:
            for rec in (source, destination):
                if rec["kind"] in {model.KIND_COMPONENT, model.KIND_ACTIVE}:
                    expected_link_keys.add((rec["node"].object_id, rec["pin"].label))
        else:
            if destination["kind"] in {model.KIND_COMPONENT, model.KIND_ACTIVE}:
                expected_link_keys.add((destination["node"].object_id, destination["pin"].label))
            # Splitting an existing WIRE replaces the pointer stored in each
            # ordinary endpoint's native pin-link word, even though those
            # pins remain on the same logical net.  Only endpoint pins of the
            # selected ledger wire may change in addition to the new endpoint.
            old_wire = self.state["wires"][branch["wire_index"]]
            for endpoint_name in old_wire.get("ends", []):
                reference, sep, token = str(endpoint_name).rpartition(":")
                if not sep:
                    problems.append(f"old branch endpoint lacks name:pin form: {endpoint_name!r}")
                    continue
                old_pins = [
                    (node.object_id, pin.label)
                    for node in before.nodes
                    if node.kind in {model.KIND_COMPONENT, model.KIND_ACTIVE}
                    and node.name == reference
                    for pin in node.pins if pin.label == token
                ]
                is_terminal_endpoint = any(
                    node.kind == model.KIND_TERMINAL and node.name == reference
                    for node in before.nodes
                )
                if is_terminal_endpoint:
                    # A terminal has no pin-link word.  It can be an endpoint
                    # of the selected wire; the native T replaces that wire
                    # without reporting a terminal link change.
                    continue
                if len(old_pins) != 1:
                    problems.append(
                        f"old branch endpoint {endpoint_name!r} is not one ordinary component pin"
                    )
                else:
                    old_key = old_pins[0]
                    if old_links.get(old_key):
                        # Ordinary signal pin: split assigns it a new WIRE ptr.
                        old_endpoint_pin_keys.add(old_key)
                        expected_link_keys.add(old_key)
                    elif token not in _POWER_PIN_LABELS:
                        problems.append(
                            f"old branch endpoint {endpoint_name!r} had no native pin link"
                        )
                    # VCC/GND use a native pin-tip DOT and deliberately keep
                    # link=0.  Their DOT survives the split; no link update is
                    # expected here.
        if changed_existing_wires:
            if branch is None:
                problems.append(
                    f"existing native WIRE {changed_existing_wires[0]} changed during non-branch draw"
                )
            elif len(changed_existing_wires) > 1:
                problems.append("native T changed more than one pre-existing WIRE object")
            else:
                allowed_rewritten = {
                    old_links[key] for key in old_endpoint_pin_keys if old_links.get(key)
                }
                # Native T may reuse the selected old WIRE pointer for one of
                # the three replacement pieces.  Ordinary-pin wires pointed
                # to that old pointer through g_pin_link; a terminal-to-power
                # wire has no such pin link (its endpoint is a pin-tip DOT),
                # so admit the ledger's recorded pointer explicitly.
                if old_wire.get("native_pointer"):
                    allowed_rewritten.add(int(old_wire["native_pointer"]))
                if changed_existing_wires[0] not in allowed_rewritten:
                    problems.append(
                        "native T changed a pre-existing WIRE unrelated to the selected ledger wire"
                    )
        if changed_links != expected_link_keys:
            problems.append(
                "pin-link changes are not limited to the expected free COMPONENT/ACTIVE endpoints"
            )
        for key in expected_link_keys:
            if not new_links.get(key):
                problems.append(f"expected endpoint object/pin {key} is not linked after draw")
        if dclock_connect and topology.get("main") is not None:
            main = topology["main"]
            other_node = topology["main"].owner1 if topology["main"].owner2 == topology["dot"].object_id else topology["main"].owner2
            for rec in (source, destination):
                if rec["kind"] in {model.KIND_COMPONENT, model.KIND_ACTIVE}:
                    key = (rec["node"].object_id, rec["pin"].label)
                    if new_links.get(key) != main.pointer:
                        problems.append("ordinary endpoint link does not equal the DCLOCK main WIRE")
        if problems:
            raise parts.NativeToolError(
                f"{action}: native readback failed: " + "; ".join(problems),
                phase="verification", receipt=str(receipt), result=raw,
            )
        return raw, receipt, after, topology

    def connect(self, src: str, dst: str, *, net: str, route: list[list[int]] | None = None) -> WireResult:
        """Connect two free classified endpoints; dispatch follows their class.

        Optional ``route`` is a model-specified orthogonal polyline checked by
        the same hard-geometry board; omitted, routing is unchanged.
        """
        if not isinstance(net, str) or not net:
            raise ValueError("net must be non-empty")
        inventory = self.inspect_inventory()
        source = self._resolve(src, inventory)
        destination = self._resolve(dst, inventory)
        if source["tip"] == destination["tip"]:
            raise ValueError("source and destination are the same pin")
        for record, endpoint in ((source, src), (destination, dst)):
            if (
                record["kind"] == model.KIND_COMPONENT
                and record["pin"].label in _POWER_PIN_LABELS
                and not record["link"]
            ):
                raise parts.NativeToolError(
                    f"{endpoint}: VCC/GND is listed in native pin metadata but is not drawn "
                    "on this symbol; drawing to it only creates an unattached pin-tip DOT. "
                    "Leave the hidden supply pin unwired and use the simulator's default "
                    "power rails; connect only visible logic pins.",
                    phase="precondition",
                )
        occupied = self._occupied_tips(inventory)
        for record, endpoint in ((source, src), (destination, dst)):
            if record["tip"] in occupied or (
                record["kind"] in {model.KIND_COMPONENT, model.KIND_ACTIVE, model.KIND_DCLOCK}
                and bool(record["link"])
            ):
                raise parts.NativeToolError(
                    f"automatic connect requires two free endpoints; {endpoint} is already attached",
                    phase="precondition",
                )
        omit = tuple(record["node"].name for record in (source, destination) if record["terminal"])
        board = self._board(inventory, self.state["wires"], omit_terminals=omit)
        used_strict_fallback = False
        specified = route is not None
        if route is not None:
            route = [[int(p[0]), int(p[1])] for p in route]
            src_pin = next(p for p in board.pins if p.text == source["text"])
            dst_pin = next(p for p in board.pins if p.text == destination["text"])
            evaluation = board.evaluate(src_pin, dst_pin, route)
            extra = [f["message"] for f in evaluation["findings"]]
            extra += self._contact_findings(board, route)
            result = {"ok": evaluation["ok"], "route": route,
                      "status": "model_specified_route", "findings": evaluation["findings"]}
        else:
            result = ar.route_board(
                board, source["text"], destination["text"], START_CELL, bend_smooth=False
            )
            route = None
            if not result.get("ok"):
                extra = ["router returned no route"]
            else:
                route = [[int(p[0]), int(p[1])] for p in result["route"]]
                extra = self._contact_findings(board, route)
        if not specified and extra and self.state["wires"]:
            # Crossing old wires is legal, but turning on their bends or
            # endpoints is not.  Planning again against a stricter board is
            # read-only and often selects another free lane.  No native call
            # has occurred yet.
            strict_board = self._board(inventory, self.state["wires"], omit_terminals=omit)
            strict_board.allow_wire_contacts = False
            strict_result = ar.route_board(
                strict_board, source["text"], destination["text"], START_CELL, bend_smooth=False
            )
            if strict_result.get("ok"):
                strict_route = [[int(p[0]), int(p[1])] for p in strict_result["route"]]
                strict_extra = self._contact_findings(strict_board, strict_route)
                if not strict_extra:
                    result = strict_result
                    route = strict_route
                    extra = []
                    used_strict_fallback = True
        self._write_new_receipt("connect_plan", {
            "source": src, "destination": dst, "net": net,
            "result": result, "preflight_findings": extra,
            "strict_fallback_used": used_strict_fallback,
        })
        if route is None or extra or not result.get("ok"):
            raise parts.NativeToolError(
                f"automatic route blocked or failed contact preflight for {src} -> {dst}: {extra[:5]}",
                phase="precondition",
            )
        if route[0] != list(source["tip"]) or route[-1] != list(destination["tip"]):
            raise parts.NativeToolError(
                "router endpoints differ from named native pin tips", phase="verification"
            )
        got, receipt, after, topology = self._draw(
            action="connect_wire", net=net, source=source, destination=destination,
            route=route,
        )
        existing = [w["id"] for w in self.state["wires"]]
        if topology["stub"] is None:
            wire_id = self._next_id("W", existing)
            self.state["wires"].append({
                "id": wire_id, "net": net, "source": src, "destination": dst,
                "ends": [src, dst], "route": route, "receipt": receipt.name,
                "native_pointer": topology["added_wires"][0].pointer,
            })
            self._save_state()
            return WireResult(
                "connect_wire", net, src, dst, tuple(tuple(p) for p in route),
                (wire_id,), None, str(receipt), after,
            )
        stub_id = self._next_id("W", existing)
        existing.append(stub_id)
        main_id = self._next_id("W", existing)
        dot_id = self._next_id("D", [d["id"] for d in self.state["dots"]])
        clock_node = topology["clock"]
        clock_endpoint = f"{clock_node.name}:{model.DCLOCK_P0}"
        other = destination if source["dclock"] else source
        other_endpoint = other["text"]
        clock_point = list(source["tip"] if source["dclock"] else destination["tip"])
        main_route = route if source["dclock"] else list(reversed(route))
        if tuple(main_route[0]) != tuple(clock_point) or main_route[-1] != list(other["tip"]):
            raise parts.NativeToolError(
                "planned DCLOCK main route orientation disagrees with native classified topology",
                phase="verification", receipt=str(receipt),
            )
        self.state["wires"].extend([
            {
                "id": stub_id, "net": net, "source": clock_endpoint,
                "destination": f"@DOT:{dot_id}", "ends": [clock_endpoint],
                "route": [clock_point], "receipt": receipt.name,
                "kind": "dclock_stub", "native_pointer": topology["stub"].pointer,
            },
            {
                "id": main_id, "net": net, "source": f"@DOT:{dot_id}",
                "destination": other_endpoint, "ends": [other_endpoint],
                "route": main_route, "receipt": receipt.name,
                "kind": "wire", "native_pointer": topology["main"].pointer,
            },
        ])
        self.state["dots"].append({
            "id": dot_id, "net": net, "point": clock_point, "receipt": receipt.name,
            "kind": "dclock_junction", "native_object_id": topology["dot"].object_id,
        })
        self._save_state()
        return WireResult(
            "connect_wire", net, src, dst, tuple(tuple(p) for p in route),
            (stub_id, main_id), dot_id, str(receipt), after,
        )

    @staticmethod
    def _wire_contains(wires: list[dict[str, Any]], point: tuple[int, int]) -> list[int]:
        found = []
        for wi, wire in enumerate(wires):
            pts = [tuple(map(int, p)) for p in wire["route"]]
            if any(ar.point_on(point, ar.segment(a, b)) for a, b in zip(pts, pts[1:])):
                found.append(wi)
        return found

    def _plan_branch(self, inventory, net, destination, max_candidates=80):
        candidates = []
        for wi, wire in enumerate(self.state["wires"]):
            if wire.get("net") != net:
                continue
            pts = [tuple(map(int, p)) for p in wire["route"]]
            for si, (a, z) in enumerate(zip(pts, pts[1:])):
                if a[0] == z[0]:
                    lo, hi = sorted((a[1], z[1]))
                    anchors = [(a[0], k * MIN_CELL) for k in range(lo // MIN_CELL + 1, (hi - 1) // MIN_CELL + 1)]
                    directions = [(-1, 0), (1, 0)]
                else:
                    lo, hi = sorted((a[0], z[0]))
                    anchors = [(k * MIN_CELL, a[1]) for k in range(lo // MIN_CELL + 1, (hi - 1) // MIN_CELL + 1)]
                    directions = [(0, -1), (0, 1)]
                for anchor in anchors:
                    if self._wire_contains(self.state["wires"], anchor) != [wi]:
                        continue
                    board0 = self._board(inventory, self.state["wires"],
                                         omit_terminals=(destination["node"].name,)
                                         if destination["terminal"] else ())
                    if board0.point_blocker(anchor):
                        continue
                    target = destination["tip"]
                    for direction in directions:
                        toward = (target[0] - anchor[0]) * direction[0] + (target[1] - anchor[1]) * direction[1]
                        dist = abs(target[0] - anchor[0]) + abs(target[1] - anchor[1])
                        candidates.append((dist, 0 if toward > 0 else 1, wi, si, anchor, direction))
        candidates.sort(key=lambda c: c[:2])
        trace = []
        for idx, (dist, toward, wi, si, anchor, direction) in enumerate(candidates):
            if idx >= max_candidates:
                break
            virtual = ar.Pin(
                f"@T:{wi}:{anchor[0]},{anchor[1]}:{direction[0]},{direction[1]}",
                anchor, direction,
            )
            omit = (destination["node"].name,) if destination["terminal"] else ()
            board = self._board(inventory, self.state["wires"], omit_terminals=omit,
                                extra_pins=(virtual,))
            result = ar.route_board(
                board, virtual.text, destination["text"], START_CELL,
                corridor_radius_factor=1.0, bend_smooth=False,
            )
            rec = {"wire_index": wi, "segment_index": si, "anchor": list(anchor),
                   "direction": list(direction), "rank": idx + 1, "ok": bool(result.get("ok")),
                   "status": result.get("status")}
            if result.get("ok"):
                route = [[int(p[0]), int(p[1])] for p in result["route"]]
                extra = self._contact_findings(
                    board, route, selected=wi, anchor=anchor, virtual=virtual
                )
                rec["findings"] = extra[:8]
                if not extra:
                    rec.update(route=route, clearance_raw=result.get("clearance_raw"),
                               tier=result.get("tier"),
                               parallel_spacing=result.get("parallel_spacing"))
                    return {"ok": True, **rec, "tried": trace + [rec]}
            trace.append(rec)
        return {"ok": False, "status": "branch_route_blocked", "net": net,
                "destination": destination["endpoint"], "tried": trace}

    def attach(self, *, net: str, dst: str, explicit_plan: dict[str, Any] | None = None) -> WireResult:
        """Attach a free pin to ``net`` using one native T.

        ``explicit_plan`` may choose the existing wire, its strict interior
        anchor, departure direction and orthogonal polyline.  It passes the
        same board checks as an automatically planned branch.
        """
        if not isinstance(net, str) or not net:
            raise ValueError("net must be non-empty")
        if not any(wire.get("net") == net for wire in self.state["wires"]):
            raise parts.NativeToolError(
                f"no existing native wire belongs to net {net!r}", phase="precondition"
            )
        inventory = self.inspect_inventory()
        destination = self._resolve(dst, inventory)
        occupied = self._occupied_tips(inventory)
        if destination["tip"] in occupied or (
            destination["kind"] in {model.KIND_COMPONENT, model.KIND_ACTIVE, model.KIND_DCLOCK}
            and bool(destination["link"])
        ):
            raise parts.NativeToolError(
                f"automatic T branch requires a free destination; {dst} is already attached",
                phase="precondition",
            )
        if destination["dclock"]:
            raise parts.NativeToolError(
                "DCLOCK P0 is an endpoint, not a branch target; attach another free object to the named net",
                phase="precondition",
            )
        if (
            destination["kind"] == model.KIND_COMPONENT
            and destination["pin"].label in _POWER_PIN_LABELS
            and not destination["link"]
        ):
            raise parts.NativeToolError(
                "unlinked VCC/GND pins use the verified direct power-pin junction; "
                "do not attach them as an ordinary T branch",
                phase="precondition",
            )
        if explicit_plan is not None:
            plan = dict(explicit_plan)
            try:
                wi = plan["wire_index"]
                anchor = tuple(map(int, plan["anchor"]))
                route = [[int(p[0]), int(p[1])] for p in plan["route"]]
                old_wire = self.state["wires"][wi]
            except (KeyError, IndexError, TypeError, ValueError) as exc:
                raise parts.NativeToolError(f"invalid explicit branch plan: {exc}", phase="precondition") from exc
            if old_wire.get("net") != net:
                raise parts.NativeToolError("explicit branch selected a wire of another net", phase="precondition")
            if not route or route[0] != list(anchor) or route[-1] != list(destination["tip"]):
                raise parts.NativeToolError("explicit branch route must run from anchor to destination", phase="precondition")
            old_points = [tuple(map(int, p)) for p in old_wire["route"]]
            selected = [
                (a, z) for a, z in zip(old_points, old_points[1:])
                if ar.point_on(anchor, ar.segment(a, z)) and anchor not in (a, z)
            ]
            if len(selected) != 1 or self._wire_contains(self.state["wires"], anchor) != [wi]:
                raise parts.NativeToolError("explicit branch anchor is not strictly inside one selected wire", phase="precondition")
            try:
                direction = ar._unit(anchor, tuple(route[1]))
            except (ValueError, IndexError) as exc:
                raise parts.NativeToolError(f"explicit branch has invalid departure: {exc}", phase="precondition") from exc
            a, z = selected[0]
            if not ((a[0] == z[0] and direction[0] != 0) or (a[1] == z[1] and direction[1] != 0)):
                raise parts.NativeToolError("explicit branch must leave its selected wire perpendicularly", phase="precondition")
            virtual = ar.Pin(f"@T:{wi}:{anchor[0]},{anchor[1]}:{direction[0]},{direction[1]}", anchor, direction)
            omit = (destination["node"].name,) if destination["terminal"] else ()
            board = self._board(inventory, self.state["wires"], omit_terminals=omit, extra_pins=(virtual,))
            eval_pin = next(p for p in board.pins if p.text == destination["text"])
            evaluation = board.evaluate(virtual, eval_pin, route)
            findings = [f["message"] for f in evaluation["findings"]]
            findings += self._contact_findings(board, route, selected=wi, anchor=anchor, virtual=virtual)
            plan.update(ok=evaluation["ok"] and not findings, wire_index=wi, anchor=list(anchor),
                        direction=list(direction), route=route, findings=findings,
                        status="model_specified_branch")
        else:
            plan = self._plan_branch(inventory, net, destination)
        self._write_new_receipt("branch_plan", {"net": net, "destination": dst, "plan": plan})
        if not plan.get("ok"):
            raise parts.NativeToolError(
                f"automatic T branch blocked for {net} -> {dst}", phase="precondition"
            )
        route = plan["route"]
        wire_index = plan["wire_index"]
        anchor = tuple(plan["anchor"])
        old = self.state["wires"][wire_index]
        old_points = [tuple(map(int, p)) for p in old["route"]]
        containing = [
            i for i, (a, b) in enumerate(zip(old_points, old_points[1:]))
            if ar.point_on(anchor, ar.segment(a, b)) and anchor not in (a, b)
        ]
        if len(containing) != 1:
            raise parts.NativeToolError(
                "planned anchor is not strictly inside one existing wire segment",
                phase="verification",
            )
        q = containing[0]
        source_virtual = {
            "text": f"@T:{anchor[0]},{anchor[1]}", "tip": anchor, "terminal": True,
        }
        got, receipt, after, topology = self._draw(
            action="attach_wire_T", net=net, source=source_virtual,
            destination=destination, route=route, branch=plan,
        )
        existing = [w["id"] for w in self.state["wires"]] + [d["id"] for d in self.state["dots"]]
        ids = []
        for _ in range(3):
            wire_id = self._next_id("W", existing)
            ids.append(wire_id)
            existing.append(wire_id)
        left = old_points[: q + 1] + [anchor]
        right = [anchor] + old_points[q + 1:]
        split_ends = list(old.get("ends", [old.get("source"), old.get("destination")]))
        anchor_text = f"@T:{anchor[0]},{anchor[1]}"
        if len(split_ends) >= 2:
            left_source, left_ends = split_ends[0], [split_ends[0]]
            right_destination, right_ends = split_ends[-1], [split_ends[-1]]
        elif len(split_ends) == 1:
            # A wire that starts at an internal DOT/@T stores only its one
            # external endpoint in ``ends``.  Preserve which side is external
            # so a later split does not relabel the internal anchor.
            external = split_ends[0]
            if old.get("destination") == external:
                left_source, left_ends = old.get("source"), []
                right_destination, right_ends = external, [external]
            elif old.get("source") == external:
                left_source, left_ends = external, [external]
                right_destination, right_ends = old.get("destination"), []
            else:
                raise parts.NativeToolError(
                    "ledger wire has one external end that matches neither source nor destination",
                    phase="verification",
                )
        else:
            # A wire that runs between two internal T anchors has no external
            # pin end to carry.  Splitting it keeps the old anchors: the left
            # piece starts at the old source, the right piece ends at the old
            # destination, and neither piece gains an external end identity.
            left_source = old.get("source")
            right_destination = old.get("destination")
            left_ends = []
            right_ends = []
        # Native T replaces the selected WIRE with three pieces (or reuses
        # the old pointer for one of them).  Record each piece's native
        # pointer so a later split of an internal-anchor segment can admit
        # the legitimately rewritten old WIRE pointer.
        remaining_added = list(topology["added_wires"])

        def _piece_pointer(route_points: list[list[int]]) -> int | None:
            start = (int(route_points[0][0]), int(route_points[0][1]))
            end = (int(route_points[-1][0]), int(route_points[-1][1]))
            for index, wire in enumerate(remaining_added):
                if {tuple(wire.start), tuple(wire.end)} == {start, end}:
                    return int(remaining_added.pop(index).pointer)
            return None

        left_pointer = _piece_pointer(left)
        right_pointer = _piece_pointer(right)
        branch_pointer = _piece_pointer(route)
        old_pointer = int(old["native_pointer"]) if old.get("native_pointer") else None
        if old_pointer is not None and not topology["removed_wires"]:
            missing = [
                name for name, value in (
                    ("left", left_pointer), ("right", right_pointer),
                    ("branch", branch_pointer),
                ) if value is None
            ]
            if missing == ["left"]:
                left_pointer = old_pointer
            elif missing == ["right"]:
                right_pointer = old_pointer
            elif missing == ["branch"]:
                branch_pointer = old_pointer
        left_record = {
            "id": ids[0], "net": net, "source": left_source,
            "destination": anchor_text, "ends": left_ends,
            "route": [list(p) for p in left],
            "receipt": receipt.name, "split_of": old.get("id"),
            **({"native_pointer": left_pointer} if left_pointer is not None else {}),
        }
        right_record = {
            "id": ids[1], "net": net, "source": anchor_text,
            "destination": right_destination, "ends": right_ends,
            "route": [list(p) for p in right],
            "receipt": receipt.name, "split_of": old.get("id"),
            **({"native_pointer": right_pointer} if right_pointer is not None else {}),
        }
        branch_record = {
            "id": ids[2], "net": net, "source": anchor_text,
            "destination": dst, "ends": [dst], "route": route,
            "receipt": receipt.name, "branch_of": old.get("id"),
            **({"native_pointer": branch_pointer} if branch_pointer is not None else {}),
        }
        self.state["wires"][wire_index:wire_index + 1] = [
            left_record, right_record, branch_record,
        ]
        dot_id = self._next_id("D", existing)
        self.state["dots"].append({
            "id": dot_id, "net": net, "point": [anchor[0], anchor[1]],
            "receipt": receipt.name, "kind": "junction",
            "native_object_id": topology["new_dots"][0].object_id,
        })
        self._save_state()
        return WireResult(
            "attach_wire_T", net, f"@T:{anchor[0]},{anchor[1]}", dst,
            tuple(tuple(p) for p in route), tuple(ids), dot_id, str(receipt), after,
        )

    def verify_state(self) -> dict[str, Any]:
        """Cross-check the ledger against classified native counts and geometry."""
        inventory = self.inspect_inventory()
        terminal_nodes = inventory.by_kind(model.KIND_TERMINAL)
        dot_nodes = inventory.by_kind(model.KIND_DOT)
        clock_nodes = inventory.by_kind(model.KIND_DCLOCK)
        problems: list[str] = []
        if len(inventory.wires) != len(self.state["wires"]):
            problems.append(f"native wires {len(inventory.wires)} != ledger {len(self.state['wires'])}")
        if len(terminal_nodes) != len(self.state["terminals"]):
            problems.append(
                f"classified native terminals {len(terminal_nodes)} != ledger {len(self.state['terminals'])}"
            )
        if len(dot_nodes) != len(self.state["dots"]):
            problems.append(f"classified native DOTs {len(dot_nodes)} != ledger {len(self.state['dots'])}")
        if inventory.noncomponent_count != (
            inventory.terminal_count + inventory.dot_count + inventory.generator_count
        ):
            problems.append(
                f"native noncomponent {inventory.noncomponent_count} != terminals+DOTs+GENERATORs "
                f"{inventory.terminal_count + inventory.dot_count + inventory.generator_count}"
            )
        by_label = {node.name: node for node in terminal_nodes}
        for saved in self.state["terminals"]:
            node = by_label.get(saved["label"])
            if node is None:
                continue
            if node.cts is None or node.box is None or len(node.pins) != 1:
                problems.append(f"terminal {saved['label']} lacks its class-specific pin/range")
                continue
            if node.pins[0].point != tuple(saved["pin"]):
                problems.append(f"terminal {saved['label']} pin point differs from native")
            # The terminal's native box follows its attached wire tree and
            # legitimately changes while branches are added; the anchored
            # pin point above is the stable geometry identity.
            saved["box"] = list(node.box)
            saved["pin"] = list(node.pins[0].point)
            saved["cts"] = list(node.cts)

        stubs = [wire for wire in self.state["wires"] if wire.get("kind") == "dclock_stub"]
        if stubs:
            if inventory.dclock_from_cache:
                problems.append(
                    "DCLOCK ledger needs a fresh command-81 read after reopen; current pin slot is cached"
                )
            else:
                for saved_stub in stubs:
                    clock_name = str(saved_stub.get("source", "")).split(":", 1)[0]
                    clock = next((node for node in clock_nodes if node.name == clock_name), None)
                    if clock is None:
                        problems.append(
                            f"DCLOCK ledger stub {saved_stub.get('id')} refers to missing DCLOCK {clock_name!r}"
                        )
                        continue
                    if tuple(pin.label for pin in clock.pins) != (model.DCLOCK_P0,):
                        problems.append("classified DCLOCK is not limited to its verified P0")
                    link = clock.pins[0].link or 0
                    owned = [
                        wire for wire in inventory.wires
                        if clock.object_id in {wire.owner1, wire.owner2}
                    ]
                    if link == 0 or len(owned) != 1 or owned[0].pointer != link:
                        problems.append("fresh DCLOCK P0 slot is not exactly one clock-side native WIRE")
                    elif owned[0].start != clock.pins[0].point or owned[0].end != clock.pins[0].point:
                        problems.append("fresh DCLOCK clock-side WIRE is not the zero-length stub at P0")
                    else:
                        saved_stub["native_pointer"] = link
                        dot_id = (
                            owned[0].owner1 if owned[0].owner2 == clock.object_id else owned[0].owner2
                        )
                        matching_dots = [
                            saved for saved in self.state["dots"]
                            if saved.get("kind") == "dclock_junction"
                            and saved.get("point") == list(clock.pins[0].point)
                        ]
                        if len(matching_dots) != 1:
                            problems.append("DCLOCK ledger does not have one named junction at P0")
                        else:
                            matching_dots[0]["native_object_id"] = dot_id
        if problems:
            raise parts.NativeToolError(
                "wiring ledger verification failed: " + "; ".join(problems),
                phase="verification",
            )
        self._save_state()
        return {
            "pid": self.pid, "components": inventory.component_count,
            "wires": len(inventory.wires), "terminals": len(terminal_nodes),
            "dots": len(self.state["dots"]),
            "generators": inventory.generator_count,
            "dclock_from_cache": inventory.dclock_from_cache,
        }


__all__ = ["WireResult", "CircuitSession"]
