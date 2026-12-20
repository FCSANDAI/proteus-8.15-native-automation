"""The unified schematic tool, verified against Proteus 8.15 SP1.

This module is the caller-facing front door.  The other schematic modules are
implementation layers behind it:

* ``schematicmodel`` reads and classifies native objects;
* ``schematicwire`` plans and draws native wires;
* ``schematicdb`` stores named components, their pins/ranges and ledgers.

Callers address a project once, then use references or stable catalog IDs::

    with SchematicTool.new(run_dir) as tool:
        u1 = tool.add_component("U1:A", "74LS04", x=-10 * K, y=0)
        u1_by_id = tool.get(u1.component_id)
        tool.rotate_right_90(u1.component_id)
        tool.connect(u1.component_id + ":A", "S1:Q0", net="N_A")
        tool.save_copy(output)

Raw command numbers, class dispatch flags and database paths are internal.
"""
from __future__ import annotations

import hashlib
import json
import re
from pathlib import Path
from typing import Any

import schematicflow as flow
import schematicmodel as model
from schematicdb import CatalogComponent, SchematicCatalog, SyncReport


_TOOLS = Path(__file__).resolve().parent
DEFAULT_CATALOG = _TOOLS / "schematic_catalog.sqlite3"
_ACTIVE_PREFIXES = {"LOGICSTATE": "S", "LOGICPROBE": "P"}
_AUTO_NUMBERED = {"RES": "R"}


class SchematicTool:
    """One owned PDS process, one catalog project, one public API."""

    def __init__(
        self,
        project: flow.SchematicProject,
        catalog: SchematicCatalog,
        project_id: str,
        *,
        owns_catalog: bool = True,
    ) -> None:
        self._project = project
        self.catalog = catalog
        self.project_id = project_id
        self._owns_catalog = owns_catalog
        self._closed = False
        self._last_sync: SyncReport | None = None

    # ---- construction -----------------------------------------------------

    @classmethod
    def new(
        cls, run_dir: str | Path, *, catalog_path: str | Path | None = None,
        settle_s: float = 2.0,
    ) -> "SchematicTool":
        project = flow.SchematicProject.from_blank(run_dir, settle_s=settle_s)
        catalog: SchematicCatalog | None = None
        try:
            catalog = SchematicCatalog(catalog_path or DEFAULT_CATALOG)
            project_id = catalog.new_project()
            catalog.bind_file(project_id, project.work_path, role="work")
            catalog.save_ledger(project_id, project.session.state)
            tool = cls(project, catalog, project_id)
            tool.refresh()
            return tool
        except BaseException:
            if catalog is not None:
                catalog.close()
            project.close()
            raise

    @classmethod
    def open(
        cls, saved_path: str | Path, run_dir: str | Path, *,
        catalog_path: str | Path | None = None, settle_s: float = 2.0,
    ) -> "SchematicTool":
        """Open a saved project and resume its stable IDs and wiring ledger.

        An untracked old file is accepted as a new catalog branch.  A file that
        was previously saved through a tracked tool gets a fresh branch with
        the same component IDs, so two independently opened copies cannot
        mutate one catalog record.
        """
        source = Path(saved_path).expanduser().resolve()
        if not source.is_file():
            raise flow.NativeToolError(f"工程文件不存在: {source}", phase="precondition")
        source_sha = hashlib.sha256(source.read_bytes()).hexdigest()
        # No caller-supplied has_dclock flag: object classes are discovered by
        # the class-specific readers after the copy is open.
        project = flow.SchematicProject.from_saved_copy(
            source, run_dir, has_dclock=False, settle_s=settle_s
        )
        catalog: SchematicCatalog | None = None
        try:
            catalog = SchematicCatalog(catalog_path or DEFAULT_CATALOG)
            source_project = catalog.find_file_project(source, source_sha)
            if source_project is not None:
                project_id = catalog.branch_project(source_project)
            else:
                project_id = catalog.new_project()
            ledger = catalog.load_ledger(project_id, pid=project.pid)
            if ledger is not None:
                project.session.state = ledger
                project.session._save_state()
            catalog.bind_file(project_id, project.work_path, role="work")
            catalog.save_ledger(project_id, project.session.state)
            tool = cls(project, catalog, project_id)
            tool.refresh()
            return tool
        except BaseException:
            if catalog is not None:
                catalog.close()
            project.close()
            raise

    def __enter__(self) -> "SchematicTool":
        return self

    def __exit__(self, exc_type, exc, tb) -> None:
        self.close()

    def close(self) -> None:
        if self._closed:
            return
        try:
            if hasattr(self, "_project"):
                self._project.close()
        finally:
            if self._owns_catalog and hasattr(self, "catalog"):
                self.catalog.close()
            self._closed = True

    @property
    def pid(self) -> int:
        return self._project.pid

    @property
    def run_dir(self) -> Path:
        return self._project.run_dir

    @property
    def work_path(self) -> Path:
        return self._project.work_path

    @property
    def session(self) -> flow.SchematicSession:
        # The concrete object is CircuitSession, a private implementation
        # detail.  Public callers use this tool's methods.
        return self._project.session

    @property
    def last_sync(self) -> SyncReport | None:
        return self._last_sync

    # ---- catalog and native reconciliation --------------------------------

    def refresh(self) -> SyncReport:
        """Read the live project by class, then atomically refresh the catalog."""
        return self._refresh_with_box_overrides()

    def _refresh_with_box_overrides(
        self, box_overrides: dict[str, tuple[int, int, int, int]] | None = None
    ) -> SyncReport:
        inventory = self.session.inspect_inventory()
        report = self.catalog.sync(
            self.project_id, inventory, box_overrides=box_overrides
        )
        self.catalog.save_ledger(self.project_id, self.session.state)
        self._last_sync = report
        return report

    def ledger_state(self) -> dict[str, Any]:
        """Return a copy of the audited terminal/wire/DOT ledger."""
        import copy

        return copy.deepcopy(self.session.state)

    def get(self, identifier: str) -> CatalogComponent:
        """Read pins and ranges from the catalog by reference or stable ID."""
        return self.catalog.get(self.project_id, identifier)

    def list(self, kind: str | None = None) -> tuple[CatalogComponent, ...]:
        values = self.catalog.list(self.project_id)
        return values if kind is None else tuple(item for item in values if item.kind == kind)

    # ---- creation ---------------------------------------------------------

    @staticmethod
    def _active_prefix(reference: str, device: str) -> str:
        match = re.fullmatch(r"([A-Z]+)[0-9]+", reference)
        expected = _ACTIVE_PREFIXES.get(device)
        if expected is not None:
            if match is None or match.group(1) != expected:
                raise flow.NativeToolError(
                    f"{device} 的可辨位号须为 {expected} 后接数字（例如 {expected}1），收到 {reference!r}",
                    phase="precondition",
                )
            return expected
        if match is None:
            raise flow.NativeToolError(
                f"ACTIVE 元件需要可重开保存的位号；{reference!r} 无法推导唯一前缀",
                phase="precondition",
            )
        return match.group(1)

    @staticmethod
    def _next_numbered(prefix: str, used: set[str]) -> str:
        number = 1
        while f"{prefix}{number}" in used:
            number += 1
        return f"{prefix}{number}"

    def add_component(
        self, reference: str, device: str, *, x: int, y: int,
        value: str | None = None,
    ) -> CatalogComponent:
        """Create a named component, persist ACTIVE names, and register it.

        The native creator is called exactly once.  A title with surrounding
        whitespace, a duplicate reference or a name reserved for generated IDs
        is refused before any native call.  Known ACTIVE display prefixes are
        persisted automatically so the registered name is the one that
        survives save/reopen.
        """
        if not isinstance(device, str) or not device:
            raise flow.NativeToolError("device 必须是非空器件名", phase="precondition")
        name = self.catalog.expect_unique_name(self.project_id, reference)
        used_names = {item.reference for item in self.list()}
        auto_prefix = _AUTO_NUMBERED.get(device)
        if auto_prefix is not None:
            expected = self._next_numbered(auto_prefix, used_names)
            if name != expected:
                raise flow.NativeToolError(
                    f"{device} 的原生编号只保证按顺序持久：下一个可登记位号是 {expected!r}，"
                    f"不能用 {name!r}（Proteus 重开时会重新编号）",
                    phase="precondition",
                )
        prefix = None
        if device in _ACTIVE_PREFIXES:
            prefix = self._active_prefix(name, device)
            expected = self._next_numbered(prefix, used_names)
            if name != expected:
                raise flow.NativeToolError(
                    f"{device} 的原生编号只保证按顺序持久：下一个可登记位号是 {expected!r}，"
                    f"不能用 {name!r}（Proteus 重开时会重新编号）",
                    phase="precondition",
                )
        made = self.session.create_component(
            reference=name, device=device, x=x, y=y, value=value
        )
        overrides: dict[str, tuple[int, int, int, int]] = {}
        raw = json.loads(Path(made.receipt).read_text(encoding="utf-8"))
        factory_box = tuple(
            flow._signed32(raw[f"g_create_box{axis}"]) for axis in range(4)
        )
        if factory_box[0] < factory_box[2] and factory_box[1] < factory_box[3]:
            overrides[name] = factory_box
        if made.target.kind == "active":
            prefix = prefix or self._active_prefix(name, device)
            try:
                self.session.enable_reference_prefix(
                    reference=name, expected_device=device, prefix=prefix
                )
            except BaseException:
                # Creation already happened.  Preserve that fact in the
                # catalog before surfacing the naming failure; never recreate.
                self._refresh_with_box_overrides(overrides)
                raise
        try:
            self._refresh_with_box_overrides(overrides)
            return self.get(name)
        except BaseException:
            raise

    def add_terminal(self, kind: str, label: str, *, x: int, y: int) -> CatalogComponent:
        """Create one uniquely named terminal and register its typed pin/range."""
        name = self.catalog.expect_unique_name(self.project_id, label)
        self.session.create_terminal(kind=kind, label=name, x=x, y=y)
        self.refresh()
        return self.get(name)

    # ---- geometry changes -------------------------------------------------

    def hide_value(self, identifier: str) -> CatalogComponent:
        """Hide one ordinary component's VALUE label and refresh its record."""
        before = self.get(identifier)
        if before.kind not in {model.KIND_COMPONENT, model.KIND_ACTIVE}:
            raise flow.NativeToolError(
                f"{before.kind} 不提供通用 VALUE 标签隐藏；拒绝跨类别套用",
                phase="precondition",
            )
        self.session.hide_value(
            reference=before.reference, expected_device=before.device
        )
        self.refresh()
        return self.get(before.component_id)

    def rotate_right_90(self, identifier: str) -> CatalogComponent:
        """Rotate a uniquely identified ordinary/ACTIVE object, then refresh."""
        before = self.get(identifier)
        if before.kind not in {model.KIND_COMPONENT, model.KIND_ACTIVE}:
            raise flow.NativeToolError(
                f"{before.kind} 的通用右转 90° 尚无已验证实现；拒绝把其他类硬套普通元件方法",
                phase="precondition",
            )
        self.session.rotate_right_90(
            reference=before.reference, expected_device=before.device
        )
        report = self.refresh()
        after = self.get(before.component_id)
        if after.revision < before.revision + 1:
            raise flow.NativeToolError(
                "旋转后数据库没有记录新的引脚/范围版本；停止后续操作并核对原生读回",
                phase="verification",
            )
        return after

    def move_to(self, identifier: str, *, x: int, y: int) -> CatalogComponent:
        """Move one unattached COMPONENT/ACTIVE to absolute grid coordinates."""
        before = self.get(identifier)
        if before.kind not in {model.KIND_COMPONENT, model.KIND_ACTIVE}:
            raise flow.NativeToolError(
                f"{before.kind} 的通用平移尚无已验证实现；拒绝把普通 map 硬套到其他类别",
                phase="precondition",
            )
        if before.cts is None:
            raise flow.NativeToolError("数据库记录缺少 CTS，先刷新再移动", phase="precondition")
        if any(pin.link for pin in before.pins if pin.link is not None):
            raise flow.NativeToolError(
                "目标已有导线/引脚挂接；通用平移只允许未接线的 COMPONENT/ACTIVE",
                phase="precondition",
            )
        for name, value in (("x", x), ("y", y)):
            if isinstance(value, bool) or not isinstance(value, int):
                raise flow.NativeToolError(f"{name} 必须是整数原生坐标", phase="precondition")
            if not (-(2**31) <= value < 2**31) or value % 254000 != 0:
                raise flow.NativeToolError(
                    f"{name} 必须是对齐 254000 原生网格的有符号 32 位坐标",
                    phase="precondition",
                )
        if (x, y) == before.cts[:2]:
            raise flow.NativeToolError("目标坐标与数据库中当前位置相同", phase="precondition")
        self.session.translate_component(
            reference=before.reference, expected_device=before.device,
            dx=x - before.cts[0], dy=y - before.cts[1],
        )
        self.refresh()
        after = self.get(before.component_id)
        if after.revision < before.revision + 1 or after.cts is None or after.cts[:2] != (x, y):
            raise flow.NativeToolError(
                "移动后数据库没有记录新的引脚/范围版本，或 CTS 不是请求位置",
                phase="verification",
            )
        return after

    def move_by(self, identifier: str, *, dx: int, dy: int) -> CatalogComponent:
        """Move an unattached component/ACTIVE by a signed grid delta."""
        for name, value in (("dx", dx), ("dy", dy)):
            if isinstance(value, bool) or not isinstance(value, int):
                raise flow.NativeToolError(f"{name} 必须是整数原生坐标增量", phase="precondition")
            if value % 254000 != 0:
                raise flow.NativeToolError(f"{name} 必须对齐 254000 原生网格", phase="precondition")
        before = self.get(identifier)
        if before.cts is None:
            raise flow.NativeToolError("数据库记录缺少 CTS，先刷新再移动", phase="precondition")
        if dx == 0 and dy == 0:
            raise flow.NativeToolError("dx/dy 不能同时为 0", phase="precondition")
        return self.move_to(
            before.component_id, x=before.cts[0] + dx, y=before.cts[1] + dy
        )

    # ---- wiring and save --------------------------------------------------

    def _canonical_endpoint(self, endpoint: str) -> tuple[CatalogComponent, str]:
        component, _, canonical = self.catalog.resolve_endpoint(self.project_id, endpoint)
        return component, canonical

    def connect(self, src: str, dst: str, *, net: str, route: list[list[int]] | None = None) -> Any:
        """Connect two named endpoints; optional route is one checked polyline."""
        before_src, canonical_src = self._canonical_endpoint(src)
        before_dst, canonical_dst = self._canonical_endpoint(dst)
        result = self.session.connect(canonical_src, canonical_dst, net=net, route=route)
        self.refresh()
        return result

    def attach(self, *, net: str, dst: str) -> Any:
        """Attach a supported free endpoint to an existing named net."""
        _, canonical = self._canonical_endpoint(dst)
        result = self.session.attach(net=net, dst=canonical)
        self.refresh()
        return result

    def attach_via(self, *, net: str, dst: str, wire_index: int,
                   anchor: list[int], route: list[list[int]]) -> Any:
        """Attach one endpoint by an explicitly chosen, board-checked T."""
        _, canonical = self._canonical_endpoint(dst)
        result = self.session.attach(
            net=net, dst=canonical,
            explicit_plan={"wire_index": wire_index, "anchor": anchor, "route": route},
        )
        self.refresh()
        return result

    def verify(self) -> dict[str, Any]:
        """Cross-check the ledger with native counts, then refresh the catalog."""
        result = self.session.verify_state()
        self.refresh()
        return result

    def save_copy(self, path: str | Path) -> flow.SaveResult:
        """Save once to a new file and bind that file to the same project."""
        saved = self.session.save_copy(path)
        self.catalog.bind_file(
            self.project_id, saved.path, role="saved", sha256=saved.sha256
        )
        self.catalog.save_ledger(self.project_id, self.session.state)
        return saved


__all__ = ["DEFAULT_CATALOG", "SchematicTool"]
