"""Internal native operations used by the public ``SchematicTool``.

The implementation is seeded from the proven ``lab3parts`` layer and pins the
isolated v86 controller: v85 allows appending an unnamed DCLOCK to a settled
schematic and reading DCLOCKs by ordinal; v86 adds guarded commands for
writing a DCLOCK stimulus text and for removing an unwired object or an
ordinary direct wire.  Callers use ``schematic.py`` and do not import this
module directly; the old ``dclockflow`` is retained evidence, not a second
public API.
Callers get stable names, typed snapshots, explicit failure phases and
immutable per-call receipts.  Proteus command numbers, ctypes structures and
raw result fields stay inside this module.

Only the operations actually verified on the installed PDS build are exposed:

* read a complete component snapshot;
* create one library component with explicit geometry;
* rotate one uniquely named COMPONENT/ACTIVE right by 90 degrees;
* hide one component's VALUE label;
* create a typed native POWER/GROUND/etc. terminal;
* add the native DEVICE/PREFIX property required for ACTIVE references to
  survive a save/reopen;
* save the current document to a new, non-existing file.

A mutation is never retried.  The request is recorded before the native call
and the full native result is recorded immediately afterwards.  A failed
readback raises NativeToolError; inspect the recorded result instead of
repeating the native call.
"""
from __future__ import annotations

import hashlib
import importlib.util
import json
import os
import shutil
import subprocess
import sys
import time
from dataclasses import asdict, dataclass
from pathlib import Path
from typing import Any


API_VERSION = "1.0"
_BASE = Path(__file__).resolve().parent
_NATIVE_DIR = _BASE / "native_v86"
_CTL_PATH = _NATIVE_DIR / "exp3_native_client_v86.py"
_CTL_DLL = _NATIVE_DIR / "exp3_native_ctl_v86.dll"
_CTL_CLIENT_SHA256 = "9e915f1ae5d8e425492b1026be2235630c86e90ed2691f37034794ae79ef4a00"
_CTL_DLL_SHA256 = "7faa779880bc01a5ce2b2f8724e2d43cb2f18eb960ec6d82b27f87edb90def29"
if not _CTL_PATH.is_file():
    raise ImportError(f"formal v86 native client is missing: {_CTL_PATH}")
if not _CTL_DLL.is_file():
    raise ImportError(f"formal v86 native DLL is missing: {_CTL_DLL}")
if hashlib.sha256(_CTL_PATH.read_bytes()).hexdigest() != _CTL_CLIENT_SHA256:
    raise ImportError(f"pinned v86 native client changed: {_CTL_PATH}")
if hashlib.sha256(_CTL_DLL.read_bytes()).hexdigest() != _CTL_DLL_SHA256:
    raise ImportError(f"pinned v86 native DLL changed: {_CTL_DLL}")
_spec = importlib.util.spec_from_file_location("_proteus815_schematic_native_v86", _CTL_PATH)
if _spec is None or _spec.loader is None:
    raise ImportError(f"cannot load formal native client: {_CTL_PATH}")
_ctl = importlib.util.module_from_spec(_spec)
sys.modules[_spec.name] = _ctl
_spec.loader.exec_module(_ctl)
if _ctl.ABI != 0x3343587A or Path(_ctl.DLL) != _CTL_DLL:
    raise ImportError("loaded native client differs from pinned v86 backend")

_COMPONENT_VTABLE_RVA = 0xA0E74
_ACTIVE_VTABLE_RVA = 0x99B04
_DEVICE_PREFIX_COMMAND = 50
_CREATE_TERMINAL_COMMAND = 44
_TERMINAL_INVENTORY_COMMAND = 45
_TERMINAL_TYPES = {
    "DEFAULT", "INPUT", "OUTPUT", "BIDIR", "POWER", "GROUND",
    "CHASSIS", "RETURN", "DYNAMIC", "BUS", "TESTPOINT", "NC",
}
_RIGHT_ANGLE_STEP = 900  # Native third CTS word: units of 0.1 degree.
_MAX_COMPONENTS = 64

_TOOLS = Path(__file__).resolve().parent
_BASELINES = Path(os.environ.get("PROTEUS815_BASELINES", str(_TOOLS / "baselines")))
BLANK_BASELINE = _BASELINES / "blank815.pdsprj"
BLANK_BASELINE_SHA256 = "6b260cdeeeda00cdb17099fc2924365f4fd0224cc2447a0eb98c5e2669109aa0"
DCLOCK_BASELINE = _BASELINES / "dclock_named.pdsprj"
DCLOCK_BASELINE_SHA256 = "bcee3ed8cc9c42bc01cd89e0737453c0f47b6ebc8dc20a61f89400ecbbbc161d"


class NativeToolError(RuntimeError):
    """A refused or unverified call.

    ``phase`` is one of ``precondition``, ``transport``, ``native`` or
    ``verification``.  ``receipt`` identifies the request/result record when
    one was written, and ``result`` holds the native response for inspection.
    This error is never handled by retrying the native operation.
    """

    def __init__(
        self,
        message: str,
        *,
        phase: str,
        receipt: str | None = None,
        result: dict[str, Any] | None = None,
    ) -> None:
        super().__init__(message)
        self.phase = phase
        self.receipt = receipt
        self.result = result


@dataclass(frozen=True)
class Pin:
    label: str
    x: int
    y: int
    attached: bool


@dataclass(frozen=True)
class Component:
    index: int
    reference: str
    device: str
    value: str
    kind: str
    cts: tuple[int, int, int]
    flags: tuple[int, int, int]
    box: tuple[int, int, int, int]
    pins: tuple[Pin, ...]

    @property
    def reference_visible(self) -> bool:
        return bool(self.flags[0] & 1)

    @property
    def value_visible(self) -> bool:
        return bool(self.flags[1] & 1)

    @property
    def subcircuit_visible(self) -> bool:
        return bool(self.flags[2] & 1)


@dataclass(frozen=True)
class Snapshot:
    pid: int
    components: tuple[Component, ...]
    wire_count: int
    # Native g_noncomponent_count counts TERMINAL + DOT + GENERATOR objects.
    # It is deliberately not named terminal_count: DCLOCK and junctions would
    # make that an unsafe claim.  Use read_terminals() for the real inventory.
    noncomponent_count: int
    object_count: int

    def unique(self, reference: str, device: str | None = None) -> Component:
        """Return the sole component matching a non-empty reference/device."""
        matches = [
            item
            for item in self.components
            if item.reference == reference
            and (device is None or item.device == device)
        ]
        if len(matches) != 1:
            raise NativeToolError(
                f"expected exactly one component for reference={reference!r}, "
                f"device={device!r}; found {len(matches)}",
                phase="precondition",
            )
        return matches[0]

    def to_dict(self) -> dict[str, Any]:
        return {
            "pid": self.pid,
            "components": [asdict(item) for item in self.components],
            "wire_count": self.wire_count,
            "noncomponent_count": self.noncomponent_count,
            "object_count": self.object_count,
        }


def _stable_component(item: Component) -> tuple[Any, ...]:
    """Fields that must not drift across unrelated native operations.

    ``box`` is a native-recomputed bounds cache (label text metrics included);
    the installed build can briefly return a slightly different box without
    moving the object.  CTS, pins and flags are the real identity checks.
    """
    return (
        item.index, item.reference, item.device, item.value, item.kind,
        item.cts, item.flags, item.pins,
    )


@dataclass(frozen=True)
class ChangeResult:
    action: str
    pid: int
    before: Snapshot
    after: Snapshot
    target: Component
    receipt: str


@dataclass(frozen=True)
class SaveResult:
    pid: int
    path: str
    size_bytes: int
    sha256: str
    snapshot: Snapshot
    receipt: str


@dataclass(frozen=True)
class Terminal:
    index: int
    label: str
    type_name: str
    cts: tuple[int, int, int]
    box: tuple[int, int, int, int]
    pin: tuple[int, int]


def _signed32(value: int) -> int:
    value = int(value) & 0xFFFFFFFF
    return value - 0x100000000 if value >= 0x80000000 else value


def _timestamp() -> str:
    return time.strftime("%Y-%m-%dT%H:%M:%S%z")


class SchematicSession:
    """One process-bound component tool with immutable call receipts.

    ``pid`` must identify an already running Proteus PDS.EXE process.  Opening
    or closing the application process is the caller's responsibility.  A
    zero-based component index is valid only for the snapshot that produced
    it; call ``inspect()`` again after every mutation.
    """

    def __init__(self, pid: int, *, receipt_dir: str | Path, timeout_ms: int = 90000) -> None:
        if isinstance(pid, bool) or not isinstance(pid, int) or pid <= 0:
            raise ValueError("pid must be a positive integer")
        if isinstance(timeout_ms, bool) or not isinstance(timeout_ms, int) or timeout_ms <= 0:
            raise ValueError("timeout_ms must be a positive integer")
        self.pid = pid
        self.receipt_dir = Path(receipt_dir).resolve()
        self.receipt_dir.mkdir(parents=True, exist_ok=True)
        self.timeout_ms = timeout_ms
        self._ctl = _ctl
        # A new SchematicSession instance may continue in the same receipt directory
        # (for example after an application reopen).  Continue after the
        # highest existing numeric prefix so receipts from sessions never
        # interleave or reuse the same sequence number.
        existing_numbers = []
        for item in self.receipt_dir.iterdir():
            if item.is_file():
                leading = item.name.split("_", 1)[0]
                if leading.isdigit():
                    existing_numbers.append(int(leading))
        self._sequence = max(existing_numbers, default=0)

    def _write_new_receipt(self, label: str, payload: dict[str, Any]) -> Path:
        while True:
            self._sequence += 1
            path = self.receipt_dir / f"{self._sequence:04d}_{label}.json"
            try:
                with path.open("x", encoding="utf-8") as handle:
                    json.dump(payload, handle, ensure_ascii=False, indent=2)
                    handle.write("\n")
                return path
            except FileExistsError:
                continue

    def _request_once(
        self,
        action: str,
        command: int,
        *,
        path: str = "",
        fields: dict[str, Any] | None = None,
    ) -> tuple[dict[str, Any], Path]:
        fields = fields or {}
        request = self._write_new_receipt(
            f"{action}_request",
            {
                "api_version": API_VERSION,
                "time": _timestamp(),
                "pid": self.pid,
                "action": action,
                "command": command,
                "path": path,
                "fields": fields,
            },
        )
        try:
            raw = _ctl.run_request(
                self.pid,
                command,
                path,
                self.timeout_ms,
                extra_fields=fields,
            )
        except Exception as exc:
            error_receipt = self._write_new_receipt(
                f"{action}_error",
                {
                    "api_version": API_VERSION,
                    "time": _timestamp(),
                    "pid": self.pid,
                    "action": action,
                    "phase": "transport",
                    "error_type": type(exc).__name__,
                    "error": str(exc),
                },
            )
            raise NativeToolError(
                f"{action}: native transport failed without retry: {type(exc).__name__}: {exc}",
                phase="transport",
                receipt=str(error_receipt),
            ) from exc
        # Persist the full native response before any local assertion.  A local
        # bug can therefore never result in an automatic repeat of this call.
        result_receipt = self._write_new_receipt(f"{action}_result", raw)
        return raw, result_receipt

    @staticmethod
    def _require_ok(raw: dict[str, Any], *, command: int, action: str, receipt: Path) -> None:
        if raw.get("status") != 0 or raw.get("command") != command:
            raise NativeToolError(
                f"{action}: native refused or returned another command; "
                f"status={raw.get('status_name')} command={raw.get('command')} note={raw.get('note')!r}",
                phase="native",
                receipt=str(receipt),
                result=raw,
            )
        if raw.get("process_after") != "STILL_ACTIVE":
            raise NativeToolError(
                f"{action}: target process ended after the native call; do not retry",
                phase="native",
                receipt=str(receipt),
                result=raw,
            )

    @staticmethod
    def _snapshot_from(raw: dict[str, Any]) -> Snapshot:
        if raw.get("status") != 0 or raw.get("g_inspect_ok") != 1:
            raise NativeToolError(
                "native snapshot is incomplete or reads back as failed",
                phase="verification",
                result=raw,
            )
        count = raw.get("g_count")
        if isinstance(count, bool) or not isinstance(count, int) or not (0 <= count <= _MAX_COMPONENTS):
            raise NativeToolError(
                f"native snapshot has an invalid component count: {count!r}",
                phase="verification",
                result=raw,
            )
        components: list[Component] = []
        for index in range(count):
            kind_rva = raw["g_vtable_rva"][index]
            if kind_rva == _COMPONENT_VTABLE_RVA:
                kind = "component"
            elif kind_rva == _ACTIVE_VTABLE_RVA:
                kind = "active"
            else:
                kind = "unrecognized"
            pins = tuple(
                Pin(
                    label=str(raw["g_pin_labels"][index][pin]),
                    x=int(raw["g_pin_x"][index][pin]),
                    y=int(raw["g_pin_y"][index][pin]),
                    attached=bool(raw["g_pin_link"][index][pin]),
                )
                for pin in range(int(raw["g_pin_count"][index]))
            )
            components.append(
                Component(
                    index=index,
                    reference=str(raw["g_ref_text"][index]),
                    device=str(raw["g_device_name"][index]),
                    value=str(raw["g_value_text"][index]),
                    kind=kind,
                    cts=(
                        _signed32(raw["g_cts0"][index]),
                        _signed32(raw["g_cts1"][index]),
                        _signed32(raw["g_cts2"][index]),
                    ),
                    flags=(
                        int(raw["g_ref_flags"][index]),
                        int(raw["g_value_flags"][index]),
                        int(raw["g_sub_flags"][index]),
                    ),
                    box=tuple(_signed32(raw[f"g_box{axis}"][index]) for axis in range(4)),
                    pins=pins,
                )
            )
        return Snapshot(
            pid=int(raw["pid"]),
            components=tuple(components),
            wire_count=int(raw["g_wire_count"]),
            noncomponent_count=int(raw["g_noncomponent_count"]),
            object_count=int(raw["object_count"]),
        )

    def _read_raw(self, label: str) -> tuple[dict[str, Any], Path, Snapshot]:
        raw, receipt = self._request_once(label, _ctl.CMD_G_INSPECT)
        self._require_ok(raw, command=_ctl.CMD_G_INSPECT, action=label, receipt=receipt)
        try:
            snapshot = self._snapshot_from(raw)
        except NativeToolError as exc:
            exc.receipt = str(receipt)
            raise
        return raw, receipt, snapshot

    def inspect(self) -> Snapshot:
        """Read only: return a typed snapshot and keep its native receipt."""
        return self._read_raw("inspect")[2]

    def inspect_inventory(self):
        """Classify native objects first, then use each class's own reader."""
        from schematicmodel import inspect_inventory

        return inspect_inventory(self)

    def read_terminals(self) -> tuple[Terminal, ...]:
        """Read the native terminal inventory (coordinates, box and single pin)."""
        raw, receipt = self._request_once(
            "terminal_inventory", _TERMINAL_INVENTORY_COMMAND
        )
        self._require_ok(
            raw, command=_TERMINAL_INVENTORY_COMMAND,
            action="terminal_inventory", receipt=receipt,
        )
        if raw.get("tt_ok") != 1:
            raise NativeToolError(
                "terminal_inventory: native terminal inventory is not complete",
                phase="verification", receipt=str(receipt), result=raw,
            )
        result = []
        for index in range(int(raw.get("tt_terminal_count", 0))):
            result.append(Terminal(
                index=index,
                label=str(raw["tt_label"][index]),
                type_name="",
                cts=(
                    _signed32(raw["tt_cts0"][index]),
                    _signed32(raw["tt_cts1"][index]),
                    _signed32(raw["tt_cts2"][index]),
                ),
                box=tuple(_signed32(raw[f"tt_box{axis}"][index]) for axis in range(4)),
                pin=(int(raw["tt_pin_x"][index]), int(raw["tt_pin_y"][index])),
            ))
        return tuple(result)

    def create_terminal(self, *, kind: str, label: str, x: int, y: int) -> Terminal:
        """Create one typed native terminal at a grid-aligned CTS position.

        The 12 catalogue type names and 0-degree orientation were validated by
        the prior v68 isolated regression; this formal call exposes the same
        native TERMINAL creator.  POWER with label ``+5V`` and GROUND with
        ``GND`` are the report-level supply terminals.  No wire is drawn here.
        """
        if kind not in _TERMINAL_TYPES:
            raise self._precondition(f"kind must be one of {sorted(_TERMINAL_TYPES)}")
        if not isinstance(label, str) or not label or not label.isascii():
            raise self._precondition("terminal label must be non-empty printable ASCII")
        if any(ord(char) < 0x20 or ord(char) > 0x7E for char in label):
            raise self._precondition("terminal label must be non-empty printable ASCII")
        for name, value in (("x", x), ("y", y)):
            if isinstance(value, bool) or not isinstance(value, int):
                raise self._precondition(f"{name} must be a grid-aligned integer")
            if value % 254000 != 0:
                raise self._precondition(f"{name} must be a multiple of the 254000 native grid")
        fields = {
            "g_in_device": kind,
            "g_in_value": label,
            "g_in_x": x,
            "g_in_y": y,
            "g_in_z": 0,
        }
        raw, receipt = self._request_once(
            "create_terminal", _CREATE_TERMINAL_COMMAND, fields=fields
        )
        self._require_ok(
            raw, command=_CREATE_TERMINAL_COMMAND,
            action="create_terminal", receipt=receipt,
        )
        problems: list[str] = []
        if raw.get("t_called") != 1 or raw.get("g_op_called") != 1:
            problems.append("native terminal creator was not recorded exactly once")
        if raw.get("t_new_label") != label or raw.get("t_type_name") != kind:
            problems.append("native creator echo differs from requested label/type")
        if problems:
            raise NativeToolError(
                "create_terminal: native readback failed: " + "; ".join(problems),
                phase="verification", receipt=str(receipt), result=raw,
            )
        # Command 44 reports the creator return immediately; the full terminal
        # geometry is obtained through the read-only inventory command 45.
        matches = [item for item in self.read_terminals() if item.label == label]
        if len(matches) != 1:
            raise NativeToolError(
                "create_terminal: new terminal label is not unique in native inventory",
                phase="verification", receipt=str(receipt), result=raw,
            )
        found = matches[0]
        if found.cts != (x, y, 0):
            raise NativeToolError(
                "create_terminal: terminal CTS does not match requested position",
                phase="verification", receipt=str(receipt), result=raw,
            )
        if found.pin == (0, 0) or found.box == (0, 0, 0, 0):
            raise NativeToolError(
                "create_terminal: native terminal inventory returned no geometry",
                phase="verification", receipt=str(receipt), result=raw,
            )
        return Terminal(
            index=found.index,
            label=label,
            type_name=kind,
            cts=found.cts,
            box=found.box,
            pin=found.pin,
        )

    @staticmethod
    def _expect_unchanged_except(
        before: Snapshot,
        after: Snapshot,
        *,
        changed_index: int,
        action: str,
        receipt: Path,
        raw: dict[str, Any],
    ) -> None:
        problems: list[str] = []
        if len(before.components) != len(after.components):
            problems.append("component count changed")
        if before.wire_count != after.wire_count:
            problems.append("wire count changed")
        if before.noncomponent_count != after.noncomponent_count:
            problems.append("terminal count changed")
        if not problems and not (0 <= changed_index < len(after.components)):
            problems.append("target index is no longer present")
        if not problems:
            for index, (old, new) in enumerate(zip(before.components, after.components)):
                if index != changed_index and _stable_component(old) != _stable_component(new):
                    problems.append(f"unrelated component index {index} changed")
                    break
        if problems:
            raise NativeToolError(
                f"{action}: native readback was not limited to the target ({'; '.join(problems)})",
                phase="verification",
                receipt=str(receipt),
                result=raw,
            )

    @staticmethod
    def _precondition(message: str) -> NativeToolError:
        return NativeToolError(message, phase="precondition")

    def create_dclock(self, *, x: int, y: int) -> dict[str, Any]:
        """Create one unnamed native DCLOCK GENERATOR at an explicit CTS.

        The controller creates the real GENERATOR (type 187) in its default
        unnamed state (label-valid word 0) and appends it to the verified
        object list.  No NAME property is written; higher layers register it
        under a logical catalog handle only.
        """
        for name, number in (("x", x), ("y", y)):
            if isinstance(number, bool) or not isinstance(number, int) or not (-(2**31) <= number < 2**31):
                raise self._precondition(f"{name} must be a signed 32-bit native coordinate")
        if x % 254000 != 0 or y % 254000 != 0:
            raise self._precondition("DCLOCK position must be a whole grid coordinate")
        before_raw, _, _ = self._read_raw("inspect_before_create_dclock")
        pending_raw = before_raw.get("pending_component", 0)
        pending = int(pending_raw, 0) if isinstance(pending_raw, str) else int(pending_raw)
        if pending != 0:
            raise self._precondition(
                "create_dclock requires no pending native autodraw object"
            )
        fields: dict[str, Any] = {"g_in_x": x, "g_in_y": y, "g_in_z": 0}
        raw, receipt = self._request_once(
            "create_dclock", _ctl.CMD_GG_CREATE_DCLOCK_ONCE, fields=fields
        )
        self._require_ok(
            raw, command=_ctl.CMD_GG_CREATE_DCLOCK_ONCE, action="create_dclock",
            receipt=receipt,
        )
        problems: list[str] = []
        vtable = raw.get("gg_vtable_rva")
        try:
            vtable_value = int(vtable, 0) if isinstance(vtable, str) else vtable
        except (TypeError, ValueError):
            vtable_value = None
        if vtable_value != 0xA2AC0 or raw.get("gg_type_id") != 187:
            problems.append("native object is not the verified GENERATOR/DCLOCK class")
        if raw.get("gg_list_add_called") != 1:
            problems.append("native object list append was not confirmed")
        if (raw.get("gg_cts_after_x"), raw.get("gg_cts_after_y"), raw.get("gg_cts_after_z")) != (x, y, 0):
            problems.append("native DCLOCK CTS differs from the requested position")
        if not isinstance(raw.get("gg_object"), int) or raw.get("gg_object", 0) <= 0:
            problems.append("native DCLOCK object address is missing")
        if problems:
            raise NativeToolError(
                "create_dclock: native readback failed: " + "; ".join(problems),
                phase="verification", receipt=str(receipt), result=raw,
            )
        return {
            "object_id": int(raw["gg_object"]), "x": x, "y": y,
            "receipt": str(receipt), "raw": raw,
        }

    def set_dclock_stimulus(self, *, ordinal: int, text: str) -> dict[str, Any]:
        """Replace one unnamed DCLOCK's persisted stimulus text (frequency).

        ``text`` must be the complete script using the verified
        {INIT=LOW}/{START=0}/{COUNT=-1}/{CLOCK=<decimal>} layout.  The native
        command writes the bounded inline string, then proves readback plus
        unchanged flags/valid/state/pin slots.  Changes are not saved here.
        """
        if isinstance(ordinal, bool) or not isinstance(ordinal, int) or ordinal < 0:
            raise self._precondition("ordinal must be a non-negative integer")
        if (not isinstance(text, str) or not text or len(text) > 48
                or not text.isascii() or "\x00" in text):
            raise self._precondition("DCLOCK stimulus text must be a short NUL-free ASCII script")
        raw, receipt = self._request_once(
            "set_dclock_stimulus", _ctl.CMD_GI_SET_DCLOCK_TEXT_ONCE,
            fields={"g_in_label_kind": ordinal, "g_in_value": text},
        )
        self._require_ok(
            raw, command=_ctl.CMD_GI_SET_DCLOCK_TEXT_ONCE,
            action="set_dclock_stimulus", receipt=receipt,
        )
        problems: list[str] = []
        if raw.get("gs_requested") != 1 or raw.get("gs_guard_ok") != 1:
            problems.append("native DCLOCK text guard/readback was not confirmed")
        if raw.get("gs_text_after") != text:
            problems.append("native persisted DCLOCK text differs from the requested text")
        for base in ("flags", "valid", "state"):
            if raw.get(f"gs_{base}_before") != raw.get(f"gs_{base}_after"):
                problems.append(f"adjacent DCLOCK field {base} changed")
        if problems:
            raise NativeToolError(
                "set_dclock_stimulus: " + "; ".join(problems),
                phase="verification", receipt=str(receipt), result=raw,
            )
        return {
            "object_id": raw.get("gs_object"),
            "text_before": raw.get("gs_text_before"),
            "text_after": raw.get("gs_text_after"),
            "written": raw.get("gs_called") == 1,
            "receipt": str(receipt), "raw": raw,
        }

    def remove_native(self, *, kind: str, target: int) -> dict[str, Any]:
        """Remove one unwired object (kind='object') or direct wire (kind='wire').

        Only a free object whose native pins carry no link and an ordinary
        direct pin-to-pin wire without a DOT junction can be removed.  The
        controller unlinks through the installed LXLCORE DLIST remove and
        proves the resulting list counts.  Changes are not saved here.
        """
        if kind not in ("object", "wire"):
            raise self._precondition("kind must be 'object' or 'wire'")
        if isinstance(target, bool) or not isinstance(target, int) or target <= 0:
            raise self._precondition("target must be a positive native object address")
        raw, receipt = self._request_once(
            "remove_native", _ctl.CMD_G_REMOVE_ONCE,
            fields={"gr_in_kind": 0 if kind == "object" else 1, "gr_in_target": target},
        )
        self._require_ok(
            raw, command=_ctl.CMD_G_REMOVE_ONCE, action="remove_native", receipt=receipt,
        )
        problems: list[str] = []
        if raw.get("gr_requested") != 1 or raw.get("gr_guard_ok") != 1:
            problems.append("native removal guard/list readback was not confirmed")
        if raw.get("gr_called") != 1:
            problems.append("native DLIST remove was not called")
        if raw.get("gr_still_listed") != 0:
            problems.append("target is still listed after removal")
        before_obj, after_obj = raw.get("gr_object_count_before"), raw.get("gr_object_count_after")
        before_wire, after_wire = raw.get("gr_wire_count_before"), raw.get("gr_wire_count_after")
        if kind == "object":
            if (not isinstance(before_obj, int) or not isinstance(after_obj, int)
                    or after_obj != before_obj - 1):
                problems.append("object list did not shrink by exactly one")
            if before_wire != after_wire:
                problems.append("wire list changed while removing an object")
        else:
            if (not isinstance(before_wire, int) or not isinstance(after_wire, int)
                    or after_wire != before_wire - 1):
                problems.append("wire list did not shrink by exactly one")
            if before_obj != after_obj:
                problems.append("object list changed while removing a wire")
            if raw.get("gr_links_cleared") != 2:
                problems.append("both wire endpoint links were not cleared")
        if problems:
            raise NativeToolError(
                "remove_native: " + "; ".join(problems),
                phase="verification", receipt=str(receipt), result=raw,
            )
        return {
            "kind": kind, "target": target, "receipt": str(receipt), "raw": raw,
        }

    def create_component(
        self,
        *,
        reference: str,
        device: str,
        x: int,
        y: int,
        value: str | None = None,
    ) -> ChangeResult:
        """Create one component at explicit native CTS coordinates.

        Omit ``value`` to use the installed library's default value; provide a
        non-empty string to pass an explicit value.  The returned target is
        identified by the native pending object, not by array position alone.
        """
        if not isinstance(reference, str) or not reference:
            raise self._precondition("reference must be a non-empty string")
        if not isinstance(device, str) or not device:
            raise self._precondition("device must be a non-empty library device name")
        if value is not None and (not isinstance(value, str) or not value):
            raise self._precondition("value must be None (library default) or a non-empty string")
        for name, number in (("x", x), ("y", y)):
            if isinstance(number, bool) or not isinstance(number, int) or not (-(2**31) <= number < 2**31):
                raise self._precondition(f"{name} must be a signed 32-bit native coordinate")
        before_raw, _, before = self._read_raw("inspect_before_create")
        if len(before.components) >= _MAX_COMPONENTS:
            raise self._precondition(f"native snapshot capacity is {_MAX_COMPONENTS} components")
        if any(item.reference == reference for item in before.components):
            raise self._precondition(f"a component with reference {reference!r} already exists")
        fields: dict[str, Any] = {
            "g_in_ref": reference,
            "g_in_device": device,
            "g_in_use_library_value": 1 if value is None else 0,
            "g_in_x": x,
            "g_in_y": y,
            "g_in_z": 0,
        }
        if value is not None:
            fields["g_in_value"] = value
        raw, receipt = self._request_once("create_component", _ctl.CMD_G_CREATE_ONE, fields=fields)
        self._require_ok(raw, command=_ctl.CMD_G_CREATE_ONE, action="create_component", receipt=receipt)
        after = self._snapshot_from(raw)
        pending = raw.get("g_new_pending")
        indexes = [i for i in range(len(after.components)) if raw["g_object"][i] == pending]
        problems: list[str] = []
        if len(after.components) != len(before.components) + 1:
            problems.append("component count did not increase by exactly one")
        if after.wire_count != before.wire_count:
            problems.append("wire count changed")
        if after.noncomponent_count != before.noncomponent_count:
            problems.append("terminal count changed")
        if len(indexes) != 1 or indexes[0] != len(before.components):
            problems.append("new native pending object is not the sole appended component")
        if ([_stable_component(item) for item in after.components[: len(before.components)]]
                != [_stable_component(item) for item in before.components]):
            problems.append("an existing component changed")
        if not problems:
            target = after.components[indexes[0]]
            if target.device != device or target.cts != (x, y, 0) or not target.pins:
                problems.append("new component does not match requested device/geometry/pins")
        if problems:
            raise NativeToolError(
                "create_component: native readback failed: " + "; ".join(problems),
                phase="verification",
                receipt=str(receipt),
                result=raw,
            )
        target = after.components[indexes[0]]
        return ChangeResult("create_component", self.pid, before, after, target, str(receipt))

    def rotate_right_90(self, *, reference: str, expected_device: str) -> ChangeResult:
        """Rotate one uniquely named component right by 90 degrees.

        This first public orientation operation is deliberately limited to the
        angle verified for the installed build.  It is validated on RES and
        SW-SPST; the controller itself also checks the native map slot for the
        selected COMPONENT/ACTIVE class before calling it.
        """
        if not isinstance(reference, str) or not reference:
            raise self._precondition("reference must be a non-empty string")
        if not isinstance(expected_device, str) or not expected_device:
            raise self._precondition("expected_device must be a non-empty string")
        before_raw, _, before = self._read_raw("inspect_before_rotate")
        target_before = before.unique(reference, expected_device)
        if target_before.kind not in {"component", "active"}:
            raise self._precondition("target is not a native COMPONENT or ACTIVE")
        if len(before.components) > len(before_raw["g_object"]):
            raise self._precondition("native snapshot does not contain target index")
        fields = {
            "g_in_label_kind": target_before.index,
            "g_in_ref": reference,
            "g_in_z": _RIGHT_ANGLE_STEP,
        }
        raw, receipt = self._request_once("rotate_right_90", 46, fields=fields)
        self._require_ok(raw, command=46, action="rotate_right_90", receipt=receipt)
        after = self._snapshot_from(raw)
        self._expect_unchanged_except(
            before, after, changed_index=target_before.index,
            action="rotate_right_90", receipt=receipt, raw=raw,
        )
        target_after = after.components[target_before.index]
        problems: list[str] = []
        if raw.get("g_op_called") != 1:
            problems.append("native map was not called exactly once")
        if before_raw["g_object"][target_before.index] != raw["g_object"][target_before.index]:
            problems.append("native object identity changed")
        if raw.get("g_hide_before") != target_before.cts[2]:
            problems.append("prior orientation readback differs")
        if raw.get("g_hide_after") != _RIGHT_ANGLE_STEP or target_after.cts[2] != _RIGHT_ANGLE_STEP:
            problems.append("third CTS word is not the requested right-angle value")
        if target_after.device != expected_device:
            problems.append("device changed")
        if problems:
            raise NativeToolError(
                "rotate_right_90: native readback failed: " + "; ".join(problems),
                phase="verification",
                receipt=str(receipt),
                result=raw,
            )
        return ChangeResult("rotate_right_90", self.pid, before, after, target_after, str(receipt))

    def translate_component(
        self, *, reference: str, expected_device: str, dx: int, dy: int
    ) -> ChangeResult:
        """Translate one unattached COMPONENT/ACTIVE by signed native deltas.

        This is the v84 guarded translation command: one native ``map`` call
        with the requested x/y displacement and zero rotation increment,
        after checking that every native pin-link word of the target is zero.
        Native getters must report old CTS + delta and all target pin/range
        coordinates shifted by that delta, with the old third rotation word;
        every other object and both wire/noncomponent counts must stay
        unchanged.  A failed call is never retried.
        """
        if not isinstance(reference, str) or not reference:
            raise self._precondition("reference must be a non-empty string")
        if not isinstance(expected_device, str) or not expected_device:
            raise self._precondition("expected_device must be a non-empty string")
        for name, value in (("dx", dx), ("dy", dy)):
            if isinstance(value, bool) or not isinstance(value, int) or not (-(2**31) <= value < 2**31):
                raise self._precondition(f"{name} must be a signed 32-bit integer")
        if dx == 0 and dy == 0:
            raise self._precondition("translation displacement cannot be zero")
        before_raw, _, before = self._read_raw("inspect_before_translate")
        target_before = before.unique(reference, expected_device)
        if target_before.kind not in {"component", "active"}:
            raise self._precondition("translation is verified only for COMPONENT/ACTIVE objects")
        if any(pin.attached for pin in target_before.pins):
            raise self._precondition("translation refuses a target with any attached pin")
        old_x, old_y, old_z = target_before.cts
        target_x, target_y = old_x + dx, old_y + dy
        if not (-(2**31) <= target_x < 2**31 and -(2**31) <= target_y < 2**31):
            raise self._precondition("translation result overflows signed native coordinates")
        fields = {
            "g_in_label_kind": target_before.index, "g_in_ref": reference,
            "g_in_x": dx, "g_in_y": dy, "g_in_z": 0,
        }
        raw, receipt = self._request_once("translate_component", 82, fields=fields)
        self._require_ok(raw, command=82, action="translate_component", receipt=receipt)
        after = self._snapshot_from(raw)
        target_after = after.components[target_before.index] if len(after.components) == len(before.components) else None
        problems: list[str] = []
        if raw.get("g_op_requested") != 1 or raw.get("g_op_called") != 1:
            problems.append("native map translation was not requested/called exactly once")
        if len(before.components) != len(after.components):
            problems.append("component count changed")
        if before.wire_count != after.wire_count or before.noncomponent_count != after.noncomponent_count:
            problems.append("WIRE/noncomponent count changed")
        if before_raw["g_object"][target_before.index] != raw["g_object"][target_before.index]:
            problems.append("native object identity changed")
        if len(before.components) == len(after.components):
            for index, (old, new) in enumerate(zip(before.components, after.components)):
                if index != target_before.index and old != new:
                    problems.append(f"unrelated component index {index} changed")
                    break
        if target_after is None:
            problems.append("target index disappeared")
        else:
            if target_after.cts != (target_x, target_y, old_z):
                problems.append(
                    f"CTS {target_after.cts} differs from old CTS plus displacement {(target_x, target_y, old_z)}"
                )
            if target_after.cts[2] != old_z:
                problems.append("native translation changed the rotation/mirror third CTS word")
            if target_after.device != expected_device or target_after.reference != reference:
                problems.append("target reference/device changed")
            old_pins = [(p.label, p.x, p.y, p.attached) for p in target_before.pins]
            new_pins = [(p.label, p.x, p.y, p.attached) for p in target_after.pins]
            wanted_pins = [(label, px + dx, py + dy, attached) for label, px, py, attached in old_pins]
            if new_pins != wanted_pins:
                problems.append(f"target pins {new_pins} are not the exact translated pins {wanted_pins}")
            wanted_box = (
                target_before.box[0] + dx, target_before.box[1] + dy,
                target_before.box[2] + dx, target_before.box[3] + dy,
            )
            if target_after.box != wanted_box:
                problems.append(f"target range {target_after.box} is not exactly shifted to {wanted_box}")
            if any(pin.attached for pin in target_after.pins):
                problems.append("translated target acquired a pin link")
        if problems:
            raise NativeToolError(
                "translate_component: native readback failed: " + "; ".join(problems),
                phase="verification", receipt=str(receipt), result=raw,
            )
        assert target_after is not None
        return ChangeResult("translate_component", self.pid, before, after, target_after, str(receipt))

    def hide_value(self, *, reference: str, expected_device: str) -> ChangeResult:
        """Hide only one component's VALUE label using native LABEL visibility."""
        if not isinstance(reference, str) or not reference:
            raise self._precondition("reference must be a non-empty string")
        if not isinstance(expected_device, str) or not expected_device:
            raise self._precondition("expected_device must be a non-empty string")
        before_raw, _, before = self._read_raw("inspect_before_hide_value")
        target_before = before.unique(reference, expected_device)
        if not target_before.value_visible:
            raise self._precondition("target VALUE label is already hidden")
        fields = {
            "g_in_ref": reference,
            "g_in_device": expected_device,
            "g_in_label_kind": 0,
        }
        raw, receipt = self._request_once("hide_value", _ctl.CMD_G_HIDE_LABEL_ONCE, fields=fields)
        self._require_ok(raw, command=_ctl.CMD_G_HIDE_LABEL_ONCE, action="hide_value", receipt=receipt)
        after = self._snapshot_from(raw)
        self._expect_unchanged_except(
            before, after, changed_index=target_before.index,
            action="hide_value", receipt=receipt, raw=raw,
        )
        target_after = after.components[target_before.index]
        problems: list[str] = []
        if raw.get("g_op_called") != 1 or raw.get("g_hide_was_hidden") != 0:
            problems.append("native setvisible call was not recorded exactly once")
        if raw.get("g_hide_before") != target_before.flags[1]:
            problems.append("prior VALUE flags differ")
        if raw.get("g_hide_after") != target_after.flags[1] or target_after.value_visible:
            problems.append("VALUE label still reads as visible")
        if before_raw["g_object"][target_before.index] != raw["g_object"][target_before.index]:
            problems.append("native object identity changed")
        if problems:
            raise NativeToolError(
                "hide_value: native readback failed: " + "; ".join(problems),
                phase="verification",
                receipt=str(receipt),
                result=raw,
            )
        return ChangeResult("hide_value", self.pid, before, after, target_after, str(receipt))

    def enable_reference_prefix(
        self, *, reference: str, expected_device: str, prefix: str
    ) -> ChangeResult:
        """Add native ``DEVICE/PREFIX`` so an ACTIVE reference survives reopen.

        The installed ACTIVE.LIB definitions for LOGICSTATE and LOGICPROBE do
        not declare PREFIX; their COMPONENT ID text is cleared when a project
        is reopened.  This method makes one native PROPTEXT::add call on the
        selected instance's in-memory DEVICE definition.  That property is
        device-wide: it applies to every instance of the same device, not only
        to the instance used to locate it.

        The operation is verified on LOGICSTATE with prefix ``S`` and
        LOGICPROBE with prefix ``P``, followed by native save/reopen.  A
        repeated call with the same existing prefix is a read-only no-op; a
        different existing prefix is refused without calling the mutator.
        """
        if not isinstance(reference, str) or not reference:
            raise self._precondition("reference must be a non-empty string")
        if not isinstance(expected_device, str) or not expected_device:
            raise self._precondition("expected_device must be a non-empty string")
        if (
            not isinstance(prefix, str)
            or not prefix
            or len(prefix) > 8
            or not prefix.isascii()
            or not prefix.isalpha()
            or not prefix.isupper()
        ):
            raise self._precondition("prefix must be 1..8 uppercase ASCII letters")
        before_raw, _, before = self._read_raw("inspect_before_reference_prefix")
        target_before = before.unique(reference, expected_device)
        if target_before.kind != "active":
            raise self._precondition("DEVICE/PREFIX is only available for an ACTIVE component")
        fields = {
            "g_in_label_kind": target_before.index,
            "g_in_device": expected_device,
            "g_in_value": prefix,
        }
        raw, receipt = self._request_once(
            "enable_reference_prefix", _DEVICE_PREFIX_COMMAND, fields=fields
        )
        self._require_ok(
            raw, command=_DEVICE_PREFIX_COMMAND,
            action="enable_reference_prefix", receipt=receipt,
        )
        after = self._snapshot_from(raw)
        problems: list[str] = []
        if raw.get("px_requested") != 1:
            problems.append("native prefix experiment request was not recorded")
        if raw.get("px_after_exists") != 1 or raw.get("px_after") != prefix:
            problems.append("DEVICE/PREFIX did not read back as requested")
        before_exists = raw.get("px_before_exists")
        if before_exists == 0:
            if raw.get("g_op_called") != 1:
                problems.append("absent prefix was not added exactly once")
        elif before_exists == 1:
            if raw.get("px_before") != prefix:
                problems.append("a different existing prefix was reported")
            if raw.get("g_op_called") != 0:
                problems.append("already matching prefix unexpectedly called the mutator")
        else:
            problems.append("prefix pre-state flag is invalid")
        if before_raw["g_object"][target_before.index] != raw["g_object"][target_before.index]:
            problems.append("native object identity changed")
        if before.components != after.components:
            problems.append("component snapshot changed unexpectedly during device-prefix setup")
        if before.wire_count != after.wire_count or before.noncomponent_count != after.noncomponent_count:
            problems.append("wire or terminal count changed")
        if problems:
            raise NativeToolError(
                "enable_reference_prefix: native readback failed: " + "; ".join(problems),
                phase="verification",
                receipt=str(receipt),
                result=raw,
            )
        return ChangeResult(
            "enable_reference_prefix", self.pid, before, after,
            after.components[target_before.index], str(receipt),
        )

    def save_copy(self, path: str | Path) -> SaveResult:
        """Save to a new absolute ``.pdsprj`` path; never overwrite."""
        target = Path(path).expanduser().resolve()
        if target.suffix.lower() != ".pdsprj":
            raise self._precondition("save target must end in .pdsprj")
        if target.exists():
            raise self._precondition(f"save target already exists: {target}")
        if not target.parent.is_dir():
            raise self._precondition(f"save target directory does not exist: {target.parent}")
        before = self._read_raw("inspect_before_save")[2]
        raw, receipt = self._request_once("save_copy", _ctl.CMD_G_SAVE_COPY, path=str(target))
        self._require_ok(raw, command=_ctl.CMD_G_SAVE_COPY, action="save_copy", receipt=receipt)
        problems: list[str] = []
        if raw.get("save_result") != 1 or raw.get("save_attempted") != 1:
            problems.append("native save was not reported as completed")
        if not target.is_file():
            problems.append("output file is missing")
            actual_hash = None
        else:
            actual_hash = hashlib.sha256(target.read_bytes()).hexdigest()
            if raw.get("target_bytes") != target.stat().st_size:
                problems.append("output size differs from native report")
            if raw.get("target_sha256") != actual_hash:
                problems.append("output SHA-256 differs from native report")
            if target.stat().st_size <= 0:
                problems.append("output file is empty")
        if raw.get("g_count") != len(before.components) or raw.get("g_wire_count") != before.wire_count:
            problems.append("readback count differs from pre-save snapshot")
        if problems:
            raise NativeToolError(
                "save_copy: saved file could not be verified: " + "; ".join(problems),
                phase="verification",
                receipt=str(receipt),
                result=raw,
            )
        return SaveResult(
            pid=self.pid,
            path=str(target),
            size_bytes=target.stat().st_size,
            sha256=actual_hash,
            snapshot=before,
            receipt=str(receipt),
        )


def _new_wired_session(pid: int, receipt_dir: Path, state_path: Path, *, has_dclock: bool):
    # Lazy import: schematicwire extends SchematicSession, so the base module
    # must be fully defined before importing its wiring extension.
    from schematicwire import CircuitSession

    return CircuitSession(
        pid, receipt_dir=receipt_dir, state_path=state_path, has_dclock=has_dclock
    )


def _wait_schematic_ready(proc: subprocess.Popen, timeout_s: int = 45) -> dict[str, Any]:
    last: Any = None
    for _ in range(timeout_s):
        time.sleep(1)
        if proc.poll() is not None:
            raise NativeToolError(
                f"owned PDS exited before inspect-ready: {proc.poll()}", phase="native"
            )
        try:
            raw = _ctl.run_request(int(proc.pid), 3, "", 30000)
            if raw.get("status") == 0 and raw.get("pending_component") in (0, "0x0"):
                return raw
            last = raw.get("status_name") or raw.get("status")
        except Exception as exc:
            last = repr(exc)
    raise NativeToolError(f"owned PDS never became inspect-ready: {last!r}", phase="transport")


class SchematicProject:
    """Owned PDS process opened on a fresh, hash-checked copy.

    ``from_blank`` is for ordinary components and terminals.  The named
    DCLOCK baseline is exposed separately; DCLOCK-aware routing is validated
    separately and is not silently implied by this class.  ``from_saved_copy``
    never edits its source and is intended for independent reopen acceptance.
    """

    def __init__(
        self,
        proc: subprocess.Popen,
        log_handle,
        run_dir: Path,
        work_path: Path,
        source: Path,
        source_sha: str,
        *,
        has_dclock: bool,
        ledger_path: Path,
    ) -> None:
        self.proc = proc
        self.pid = proc.pid
        self._log = log_handle
        self.run_dir = run_dir
        self.work_path = work_path
        self.source = source
        self.source_sha = source_sha
        self.has_dclock = has_dclock
        self.session = _new_wired_session(
            self.pid, run_dir / "receipts", ledger_path,
            has_dclock=has_dclock,
        )
        self.closed = False

    @classmethod
    def _open_copy(
        cls,
        source: Path,
        run_dir: str | Path,
        *,
        copy_name: str,
        expected_sha: str | None,
        has_dclock: bool,
        ledger_path: str | Path | None = None,
        settle_s: float = 2.0,
    ) -> "SchematicProject":
        source = Path(source).resolve()
        run_dir = Path(run_dir).resolve()
        if not source.is_file():
            raise NativeToolError(f"source project is missing: {source}", phase="precondition")
        source_sha = hashlib.sha256(source.read_bytes()).hexdigest()
        if expected_sha is not None and source_sha != expected_sha:
            raise NativeToolError(
                f"source hash {source_sha} differs from pinned {expected_sha}",
                phase="precondition",
            )
        if run_dir.exists():
            raise NativeToolError(
                f"run directory already exists; refusing to reuse: {run_dir}",
                phase="precondition",
            )
        if isinstance(settle_s, bool) or not isinstance(settle_s, (int, float)) or settle_s < 0:
            raise NativeToolError("settle_s must be nonnegative", phase="precondition")
        run_dir.mkdir(parents=True)
        ledger = Path(ledger_path).resolve() if ledger_path is not None else run_dir / "wiring_state.json"
        if ledger.exists() and not ledger.is_file():
            raise NativeToolError("ledger_path must be a file or absent", phase="precondition")
        if ledger_path is not None and not ledger.exists():
            raise NativeToolError("existing ledger_path is missing", phase="precondition")
        work = run_dir / copy_name
        shutil.copy2(source, work)
        if hashlib.sha256(work.read_bytes()).hexdigest() != source_sha:
            raise NativeToolError("fresh working copy hash differs from source", phase="precondition")
        log_handle = (run_dir / "pds.log").open("wb")
        proc: subprocess.Popen | None = None
        try:
            proc = subprocess.Popen(
                [str(_ctl.PDS_EXE), str(work)], cwd=str(run_dir),
                stdout=log_handle, stderr=subprocess.STDOUT,
                creationflags=subprocess.DETACHED_PROCESS | subprocess.CREATE_NEW_PROCESS_GROUP,
            )
            _wait_schematic_ready(proc)
            time.sleep(settle_s)
            if proc.poll() is not None:
                raise NativeToolError("owned PDS exited while settling", phase="native")
            return cls(
                proc, log_handle, run_dir, work, source, source_sha,
                has_dclock=has_dclock, ledger_path=ledger,
            )
        except BaseException:
            if proc is not None and proc.poll() is None:
                subprocess.run(["taskkill", "/PID", str(proc.pid), "/F"], capture_output=True)
                try:
                    proc.wait(timeout=5)
                except Exception:
                    pass
            log_handle.close()
            raise

    @classmethod
    def from_blank(cls, run_dir: str | Path, *, settle_s: float = 2.0) -> "SchematicProject":
        return cls._open_copy(
            BLANK_BASELINE, run_dir, copy_name="work.pdsprj",
            expected_sha=BLANK_BASELINE_SHA256, has_dclock=False, settle_s=settle_s,
        )

    @classmethod
    def from_dclock_baseline(
        cls, run_dir: str | Path, *, settle_s: float = 2.0
    ) -> "SchematicProject":
        return cls._open_copy(
            DCLOCK_BASELINE, run_dir, copy_name="work.pdsprj",
            expected_sha=DCLOCK_BASELINE_SHA256, has_dclock=True, settle_s=settle_s,
        )

    @classmethod
    def from_saved_copy(
        cls,
        saved_path: str | Path,
        run_dir: str | Path,
        *,
        has_dclock: bool = False,
        ledger_path: str | Path | None = None,
        settle_s: float = 2.0,
    ) -> "SchematicProject":
        return cls._open_copy(
            Path(saved_path), run_dir, copy_name="reopened.pdsprj",
            expected_sha=None, has_dclock=has_dclock, settle_s=settle_s,
            ledger_path=ledger_path,
        )

    def __enter__(self) -> "SchematicProject":
        return self

    def close(self) -> None:
        if self.closed:
            return
        if self.proc.poll() is None:
            subprocess.run(["taskkill", "/PID", str(self.pid), "/F"], capture_output=True)
            try:
                self.proc.wait(timeout=5)
            except Exception:
                pass
        self._log.close()
        self.closed = True

    def __exit__(self, exc_type, exc, tb) -> None:
        self.close()


__all__ = [
    "API_VERSION",
    "NativeToolError",
    "Pin",
    "Component",
    "Snapshot",
    "ChangeResult",
    "SaveResult",
    "Terminal",
    "SchematicSession",
    "SchematicProject",
    "BLANK_BASELINE",
    "BLANK_BASELINE_SHA256",
    "DCLOCK_BASELINE",
    "DCLOCK_BASELINE_SHA256",
]
