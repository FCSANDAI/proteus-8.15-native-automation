"""Class-first schematic object inventory.

Proteus does not expose every schematic object through one homogeneous table:

* COMPONENT and ACTIVE objects come from command 36's component getters;
* TERMINAL objects need the typed command-45 inventory and terminal getters;
* DCLOCK is a GENERATOR (not a component) and only command 81 knows its
  generator-specific getters, stimulus and verified connection slot;
* DOT is a graph junction inferred from WIRE owners and counted by command 45;
* WIRE lives in a separate native list, not the graph-object table.

This module classifies first, then calls the reader appropriate to that class.
It returns normalized records for the router/verifier, but never forces one
native pin table or one command to represent every class.  Unknown classes,
unsupported generator types and inconsistent counts are refused explicitly.
"""
from __future__ import annotations

from dataclasses import dataclass
from pathlib import Path
from typing import Any

import schematicflow as flow


KIND_COMPONENT = "component"
KIND_ACTIVE = "active"
KIND_DCLOCK = "dclock"
KIND_TERMINAL = "terminal"
KIND_DOT = "dot"
KIND_WIRE = "wire"

COMPONENT_VTABLE_RVA = 0xA0E74
ACTIVE_VTABLE_RVA = 0x99B04
GENERATOR_VTABLE_RVA = 0xA2AC0
TERMINAL_VTABLE_RVA = 0xA11A0
DOT_VTABLE_RVA = 0xA1604
WIRE_VTABLE_RVA = 0xA3BDC
DCLOCK_TYPE_ID = 187
DCLOCK_NAME = "CLK1"
DCLOCK_P0 = "P0"
DCLOCK_STIMULUS = "{INIT=LOW}\n{START=0}\n{COUNT=-1}\n{CLOCK=1.0}\n"
DCLOCK_SCRIPT_PREFIX = "{INIT=LOW}\n{START=0}\n{COUNT=-1}\n{CLOCK="


def _valid_dclock_script(text: Any) -> bool:
    """Accept the verified CLOCK script layout with any positive decimal value."""
    if (not isinstance(text, str) or not text.startswith(DCLOCK_SCRIPT_PREFIX)
            or not text.endswith("}\n")):
        return False
    number = text[len(DCLOCK_SCRIPT_PREFIX):-2]
    if not number or number.count(".") > 1:
        return False
    if not number.replace(".", "").isdigit():
        return False
    try:
        return float(number) > 0.0
    except ValueError:
        return False
DCLOCK_BOX_WITH_TEXT = (-1008714, -10160, 492760, 498475)
DCLOCK_BOX_SYMBOL = (-391160, -10160, 492760, 391160)
DCLOCK_BOX_MODE2 = (0, 0, 0, 0)


def _s32(value: Any) -> int:
    number = int(value) & 0xFFFFFFFF
    return number - 0x100000000 if number >= 0x80000000 else number


def _int(value: Any) -> int:
    return int(value, 0) if isinstance(value, str) else int(value)


@dataclass(frozen=True)
class PinRef:
    """One class-specific pin observation.

    ``link`` is the native pin-link word for COMPONENT/ACTIVE, the verified
    slot word for DCLOCK's P0, and ``None`` where the terminal inventory does
    not expose an attachment word.
    """

    label: str
    point: tuple[int, int]
    link: int | None


@dataclass(frozen=True)
class DClockFacts:
    object_id: int
    vtable_rva: int
    type_id: int
    label: str
    valid: int
    state: int
    cts: tuple[int, int, int]
    generic_points: tuple[tuple[int, int], tuple[int, int]]
    pin_slots: tuple[int, int]
    boxes: tuple[tuple[int, int, int, int], ...]
    stimulus: str
    receipt: str
    from_cache: bool = False
    ordinal: int = 0


@dataclass(frozen=True)
class NodeRecord:
    kind: str
    object_id: int
    name: str
    device: str
    value: str
    cts: tuple[int, int, int] | None
    box: tuple[int, int, int, int] | None
    pins: tuple[PinRef, ...]
    source_command: int
    flags: tuple[int, int, int] | None = None
    type_id: int | None = None
    dclock: DClockFacts | None = None


@dataclass(frozen=True)
class WireRecord:
    pointer: int
    owner1: int
    owner2: int
    start: tuple[int, int]
    end: tuple[int, int]
    kind: int
    vtable_rva: int


@dataclass(frozen=True)
class SchematicInventory:
    pid: int
    nodes: tuple[NodeRecord, ...]
    wires: tuple[WireRecord, ...]
    pending_component: int
    component_count: int
    noncomponent_count: int
    terminal_count: int
    dot_count: int
    generator_count: int
    object_count: int
    receipts: tuple[str, ...]
    dclock_from_cache: bool

    def by_kind(self, kind: str) -> tuple[NodeRecord, ...]:
        return tuple(node for node in self.nodes if node.kind == kind)

    def get(self, object_id: int) -> NodeRecord:
        matches = [node for node in self.nodes if node.object_id == object_id]
        if len(matches) != 1:
            raise flow.NativeToolError(
                f"expected one classified object for {object_id}, found {len(matches)}",
                phase="precondition",
            )
        return matches[0]


@dataclass(frozen=True)
class ResolvedEndpoint:
    node: NodeRecord
    pin: PinRef
    point: tuple[int, int]

    @property
    def kind(self) -> str:
        return self.node.kind


class _PinAdapter:
    """How a classified object exposes user-selectable pins."""

    kind = ""

    def pin(self, node: NodeRecord, token: str) -> PinRef:
        raise NotImplementedError


class _ComponentPinAdapter(_PinAdapter):
    kind = KIND_COMPONENT

    def pin(self, node: NodeRecord, token: str) -> PinRef:
        return _one_pin(node, token)


class _ActivePinAdapter(_ComponentPinAdapter):
    kind = KIND_ACTIVE


class _DClockPinAdapter(_PinAdapter):
    kind = KIND_DCLOCK

    def pin(self, node: NodeRecord, token: str) -> PinRef:
        # P0 is the first generic pin-getter result, the only connection used
        # by the verified drawWire.  It is deliberately not called a library
        # "OUT" name and the second getter result is not exposed.
        if token != DCLOCK_P0:
            raise flow.NativeToolError(
                "DCLOCK exposes only the verified P0 connection (its second generic getter result is not a second OUT)",
                phase="precondition",
            )
        return _one_pin(node, token)


class _TerminalPinAdapter(_PinAdapter):
    kind = KIND_TERMINAL

    def pin(self, node: NodeRecord, token: str) -> PinRef:
        return _one_pin(node, token)


class _DotPinAdapter(_PinAdapter):
    kind = KIND_DOT

    def pin(self, node: NodeRecord, token: str) -> PinRef:
        raise flow.NativeToolError(
            "DOT is an internal junction, not a user-selectable endpoint",
            phase="precondition",
        )


def _one_pin(node: NodeRecord, token: str) -> PinRef:
    matches = [pin for pin in node.pins if pin.label == token]
    if len(matches) != 1:
        labels = [pin.label for pin in node.pins]
        raise flow.NativeToolError(
            f"{node.kind} {node.name!r} has no unique pin {token!r}; available={labels}",
            phase="precondition",
        )
    return matches[0]


PIN_ADAPTERS: dict[str, _PinAdapter] = {
    KIND_COMPONENT: _ComponentPinAdapter(),
    KIND_ACTIVE: _ActivePinAdapter(),
    KIND_DCLOCK: _DClockPinAdapter(),
    KIND_TERMINAL: _TerminalPinAdapter(),
    KIND_DOT: _DotPinAdapter(),
}


def resolve_endpoint(inventory: SchematicInventory, endpoint: str) -> ResolvedEndpoint:
    """Resolve after classifying: component labels, terminal 1, or DCLOCK P0."""
    if not isinstance(endpoint, str):
        raise flow.NativeToolError("endpoint must be a string 'name:pin'", phase="precondition")
    name, sep, token = endpoint.rpartition(":")
    if not sep or not name or not token:
        raise flow.NativeToolError(
            f"endpoint must look like NAME:pin, e.g. U1:A, +5V:1 or CLK1:P0: {endpoint!r}",
            phase="precondition",
        )
    matches = [node for node in inventory.nodes if node.name == name]
    if len(matches) != 1:
        kinds = [(node.kind, node.object_id) for node in matches]
        raise flow.NativeToolError(
            f"expected one classified object named {name!r}; found {len(matches)} {kinds}",
            phase="precondition",
        )
    node = matches[0]
    adapter = PIN_ADAPTERS.get(node.kind)
    if adapter is None:
        raise flow.NativeToolError(f"no endpoint adapter for native object class {node.kind!r}", phase="precondition")
    pin = adapter.pin(node, token)
    return ResolvedEndpoint(node=node, pin=pin, point=pin.point)


def _dclock_facts(raw: dict[str, Any], receipt: str, *, ordinal: int = 0) -> DClockFacts:
    problems: list[str] = []
    if raw.get("status") != 0 or raw.get("command") != flow._ctl.CMD_GI_INSPECT_DCLOCK_READONLY:
        problems.append(f"status={raw.get('status_name')} command={raw.get('command')} note={raw.get('note')!r}")
    if raw.get("process_after") != "STILL_ACTIVE":
        problems.append(f"PDS not active: {raw.get('process_after')!r}")
    wanted = {
        "gi_requested": 1, "gi_guard_ok": 1, "gi_vtable_rva": GENERATOR_VTABLE_RVA,
        "gi_type_id": DCLOCK_TYPE_ID, "gi_pin_count": 2,
    }
    for key, expected in wanted.items():
        got = raw.get(key)
        if key == "gi_vtable_rva" and got is not None:
            try:
                got = _int(got)
            except (TypeError, ValueError):
                pass
        if got != expected:
            problems.append(f"{key}={got!r}, expected {expected!r}")
    valid = raw.get("gi_valid")
    if valid not in (0, 1):
        problems.append(f"gi_valid={valid!r}, expected 0 (unnamed) or 1 (named)")
    if not isinstance(raw.get("gi_object"), int) or raw.get("gi_object", 0) <= 0:
        problems.append("DCLOCK object ID is invalid")
    cts = (_s32(raw.get("gi_cts_x")), _s32(raw.get("gi_cts_y")), _s32(raw.get("gi_cts_z")))
    if cts[2] != 0:
        problems.append(f"DCLOCK rotation CTS z={cts[2]}, expected 0")
    points = (
        (_s32(raw.get("gi_point0_x")), _s32(raw.get("gi_point0_y"))),
        (_s32(raw.get("gi_point1_x")), _s32(raw.get("gi_point1_y"))),
    )
    if points != ((cts[0], cts[1]), (cts[0], cts[1])):
        problems.append(
            f"DCLOCK generic pin points={points}, expected both at its CTS {(cts[0], cts[1])}"
        )
    boxes = tuple(tuple(_int(v) for v in raw.get(key, [])) for key in ("gi_box0", "gi_box1", "gi_box2"))
    if len(boxes) != 3 or any(len(box) != 4 for box in boxes):
        problems.append("DCLOCK boxes are incomplete")
    else:
        def shifted(box):
            return (box[0] + cts[0], box[1] + cts[1], box[2] + cts[0], box[3] + cts[1])

        symbol_expected = shifted(DCLOCK_BOX_SYMBOL)
        text_expected = shifted(DCLOCK_BOX_WITH_TEXT)
        if boxes[1] != symbol_expected or boxes[2] != (cts[0], cts[1], cts[0], cts[1]):
            problems.append(f"DCLOCK symbol/point boxes={boxes[1:]} do not match CTS-shifted fixtures")
        # Mode 0 includes the visible label text.  A freshly created unnamed
        # object and the same object after reopen can have different text width,
        # so only its fixed edges are checked.  The installed renderer rounds
        # text-metric edges by a few thousand native units at some positions
        # (observed up to 16520), so allow a quarter-grid tolerance there.
        box_tolerance = 63500
        box0 = boxes[0]
        if (len(box0) != 4 or box0[0] >= box0[2] or box0[1] >= box0[3]
                or any(abs(box0[i] - text_expected[i]) > box_tolerance for i in (1, 2, 3))
                or box0[0] > symbol_expected[0] + box_tolerance):
            problems.append(f"DCLOCK text-mode box={box0!r} is not a CTS-relative label range")
    if not _valid_dclock_script(raw.get("gi_text")):
        problems.append("DCLOCK persisted stimulus text is not the verified CLOCK script shape")
    slots = (_int(raw.get("gi_pin_slot0", 0)), _int(raw.get("gi_pin_slot1", 0)))
    if slots[1] != 0:
        problems.append("DCLOCK second pin slot is nonzero; topology is not the verified fixture")
    if (raw.get("gi_label0", ""), raw.get("gi_label1", "")) != ("", ""):
        problems.append("generic pin-label getter unexpectedly returned text; those are not the object name")
    if problems:
        raise flow.NativeToolError(
            "DCLOCK-specific inspection: " + "; ".join(problems),
            phase="verification", receipt=receipt, result=raw,
        )
    return DClockFacts(
        object_id=int(raw["gi_object"]), vtable_rva=GENERATOR_VTABLE_RVA,
        type_id=DCLOCK_TYPE_ID, label=f"CLK{ordinal + 1}", valid=int(valid),
        state=int(raw["gi_state"]), cts=cts, generic_points=points, pin_slots=slots,
        boxes=boxes, stimulus=str(raw["gi_text"]), receipt=receipt, ordinal=ordinal,
    )


def inspect_inventory(session: flow.SchematicSession) -> SchematicInventory:
    """Call the right reader for each class, then return one normalized view.

    Command 81 refuses a nonzero pending object.  A settled first read is
    therefore cached on the process-bound session for subsequent routing while
    pending is nonzero; that cached record is only geometry/identity, never a
    claim that the pin slots are still current.  A fresh process/reopen reads
    command 81 again and replaces the cache.
    """
    receipts: list[str] = []
    raw36, receipt36 = session._request_once("model_components_wires", flow._ctl.CMD_G_INSPECT)
    session._require_ok(raw36, command=flow._ctl.CMD_G_INSPECT, action="model_components_wires", receipt=Path(receipt36))
    receipts.append(str(receipt36))
    pending_raw = raw36.get("pending_component", 0)
    pending_component = int(pending_raw, 0) if isinstance(pending_raw, str) else int(pending_raw)
    try:
        snapshot = session._snapshot_from(raw36)
    except flow.NativeToolError as exc:
        exc.receipt = receipt36
        raise

    nodes: list[NodeRecord] = []
    component_ids: set[int] = set()
    for index, item in enumerate(snapshot.components):
        # The command-36 adapter already classified the vtable before creating
        # its typed record; dispatch on that, not on a field it does not carry.
        kind = KIND_ACTIVE if item.kind == "active" else KIND_COMPONENT
        object_id = int(raw36["g_object"][index])
        component_ids.add(object_id)
        nodes.append(NodeRecord(
            kind=kind, object_id=object_id, name=item.reference, device=item.device,
            value=item.value, cts=item.cts, box=item.box,
            pins=tuple(
                PinRef(p.label, (p.x, p.y), int(raw36["g_pin_link"][index][pin_index]))
                for pin_index, p in enumerate(item.pins)
            ),
            source_command=flow._ctl.CMD_G_INSPECT, flags=item.flags,
        ))

    raw45, receipt45 = session._request_once("model_terminal_inventory", flow._ctl.CMD_T_INVENTORY_READONLY)
    session._require_ok(raw45, command=flow._ctl.CMD_T_INVENTORY_READONLY, action="model_terminal_inventory", receipt=Path(receipt45))
    receipts.append(str(receipt45))
    if raw45.get("tt_ok") != 1 or raw45.get("tt_overflow") != 0:
        raise flow.NativeToolError(
            "terminal-specific reader did not return a complete bounded inventory",
            phase="verification", receipt=receipt45, result=raw45,
        )
    terminal_count = int(raw45.get("tt_terminal_count", 0))
    dot_count = int(raw45.get("tt_dot_count", 0))
    terminal_ids: set[int] = set()
    for index in range(terminal_count):
        object_id = int(raw45["tt_object"][index])
        terminal_ids.add(object_id)
        nodes.append(NodeRecord(
            kind=KIND_TERMINAL, object_id=object_id, name=str(raw45["tt_label"][index]),
            device="", value="", cts=tuple(_s32(raw45[f"tt_cts{k}"][index]) for k in range(3)),
            box=tuple(_s32(raw45[f"tt_box{k}"][index]) for k in range(4)),
            pins=(PinRef("1", (_int(raw45["tt_pin_x"][index]), _int(raw45["tt_pin_y"][index])), None),),
            source_command=flow._ctl.CMD_T_INVENTORY_READONLY,
            type_id=int(raw45["tt_type_id"][index]),
        ))

    wires: list[WireRecord] = []
    for index in range(snapshot.wire_count):
        wires.append(WireRecord(
            pointer=int(raw36["g_wire_ptr"][index]),
            owner1=int(raw36["g_wire_owner1"][index]), owner2=int(raw36["g_wire_owner2"][index]),
            start=(_s32(raw36["g_wire_x1"][index]), _s32(raw36["g_wire_y1"][index])),
            end=(_s32(raw36["g_wire_x2"][index]), _s32(raw36["g_wire_y2"][index])),
            kind=int(raw36["g_wire_kind"][index]), vtable_rva=_int(raw36["g_wire_vtable_rva"][index]),
        ))

    generator_count = int(raw36["g_noncomponent_count"]) - terminal_count - dot_count
    if generator_count < 0 or generator_count > 16:
        raise flow.NativeToolError(
            f"unsupported generator count {generator_count} after class-specific terminal/DOT accounting",
            phase="verification", receipt=receipt36, result=raw36,
        )

    dclock_from_cache = False
    dclock_facts_list: list[DClockFacts] = []
    dclock_ids: set[int] = set()
    if generator_count >= 1:
        if pending_component == 0:
            for ordinal in range(generator_count):
                raw81, receipt81 = session._request_once(
                    "model_dclock_inspection", flow._ctl.CMD_GI_INSPECT_DCLOCK_READONLY,
                    fields={"g_in_label_kind": ordinal},
                )
                receipts.append(str(receipt81))
                dclock_facts_list.append(_dclock_facts(raw81, str(receipt81), ordinal=ordinal))
            session._dclock_model_cache = tuple(dclock_facts_list)
        else:
            cached = getattr(session, "_dclock_model_cache", None)
            if isinstance(cached, DClockFacts):
                cached = (cached,)
            if not cached or len(cached) != generator_count:
                raise flow.NativeToolError(
                    "DCLOCK info requires one settled class-specific read per generator before pending becomes nonzero",
                    phase="precondition", receipt=receipt36,
                )
            dclock_facts_list = [
                DClockFacts(**{**item.__dict__, "from_cache": True}) for item in cached
            ]
            dclock_from_cache = True
        for facts in dclock_facts_list:
            dclock_ids.add(facts.object_id)
            nodes.append(NodeRecord(
                kind=KIND_DCLOCK, object_id=facts.object_id, name=facts.label,
                device="GENERATOR/DCLOCK(type 187)", value=facts.stimulus,
                cts=facts.cts, box=facts.boxes[0],
                pins=(PinRef(DCLOCK_P0, facts.generic_points[0], facts.pin_slots[0]),),
                source_command=flow._ctl.CMD_GI_INSPECT_DCLOCK_READONLY,
                type_id=facts.type_id, dclock=facts,
            ))

    known = component_ids | terminal_ids | dclock_ids
    residual_owners = sorted({owner for wire in wires for owner in (wire.owner1, wire.owner2)} - known)
    for object_id in residual_owners:
        nodes.append(NodeRecord(
            kind=KIND_DOT, object_id=object_id, name=f"@DOT:{object_id}", device="DOT",
            value="", cts=None, box=None, pins=(), source_command=flow._ctl.CMD_G_INSPECT,
        ))
    if len(residual_owners) != dot_count:
        raise flow.NativeToolError(
            f"class-specific DOT count {dot_count} differs from residual WIRE owners {len(residual_owners)}",
            phase="verification", receipt=receipt36, result=raw36,
        )
    if int(raw36["object_count"]) != len(nodes) + 1:
        raise flow.NativeToolError(
            f"native object count {raw36['object_count']} differs from classified nodes plus list header {len(nodes) + 1}",
            phase="verification", receipt=receipt36, result=raw36,
        )

    # Stable order: command-36 objects first, then terminals, DCLOCK, residual DOTs.
    ordered = (
        tuple(n for n in nodes if n.kind in {KIND_COMPONENT, KIND_ACTIVE}),
        tuple(n for n in nodes if n.kind == KIND_TERMINAL),
        tuple(n for n in nodes if n.kind == KIND_DCLOCK),
        tuple(n for n in nodes if n.kind == KIND_DOT),
    )
    return SchematicInventory(
        pid=session.pid, nodes=tuple(n for group in ordered for n in group), wires=tuple(wires),
        pending_component=pending_component,
        component_count=int(raw36["g_count"]), noncomponent_count=int(raw36["g_noncomponent_count"]),
        terminal_count=terminal_count, dot_count=dot_count, generator_count=generator_count,
        object_count=int(raw36["object_count"]), receipts=tuple(receipts),
        dclock_from_cache=dclock_from_cache,
    )


__all__ = [
    "KIND_COMPONENT", "KIND_ACTIVE", "KIND_DCLOCK", "KIND_TERMINAL", "KIND_DOT", "KIND_WIRE",
    "DCLOCK_P0", "PinRef", "DClockFacts", "NodeRecord", "WireRecord", "SchematicInventory",
    "ResolvedEndpoint", "PIN_ADAPTERS", "resolve_endpoint", "inspect_inventory",
]
