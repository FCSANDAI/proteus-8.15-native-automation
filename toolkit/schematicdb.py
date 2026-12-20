"""Persistent, class-aware catalog for the unified schematic tool.

The SQLite catalog is the tool's memory for *named schematic objects*:

* every project branch has stable component IDs across save/reopen copies;
* references are unique, non-empty, printable ASCII names within a project;
* pins and extents are observations supplied by the class-specific readers in
  ``schematicmodel`` -- this module never invents a pin or a bounding box;
* a DCLOCK record comes from command 81 and therefore contains only its
  verified ``P0`` connection;
* geometry-changing operations replace the observation transactionally while
  retaining the stable component ID and incrementing that object's revision.

This is deliberately a catalog, not a second source of truth for native
topology.  Native readback remains authoritative.  A cached DCLOCK observation
is marked stale and is never used to overwrite a previously fresh record.
"""
from __future__ import annotations

import hashlib
import json
import re
import sqlite3
import time
import uuid
from dataclasses import dataclass, replace
from pathlib import Path
from typing import Any, Iterable

import schematicflow as flow
import schematicmodel as model


SCHEMA_VERSION = 1
_COMPONENT_ID_RE = re.compile(r"^C[0-9]{6,}$")


def _now() -> str:
    return time.strftime("%Y-%m-%dT%H:%M:%S%z")


def _norm_path(path: str | Path) -> str:
    return str(Path(path).expanduser().resolve())


def _path_key(path: str) -> str:
    return path.casefold() if __import__("os").name == "nt" else path


def _sha256_file(path: str | Path) -> tuple[str, int]:
    digest = hashlib.sha256()
    size = 0
    with Path(path).open("rb") as handle:
        while True:
            chunk = handle.read(1024 * 1024)
            if not chunk:
                break
            size += len(chunk)
            digest.update(chunk)
    return digest.hexdigest(), size


def _validate_reference(value: str) -> str:
    if not isinstance(value, str) or not value:
        raise flow.NativeToolError("组件必须有不空的位号或名称", phase="precondition")
    if not value.isascii() or any(ord(ch) < 0x20 or ord(ch) > 0x7E for ch in value):
        raise flow.NativeToolError(
            f"位号/名称必须是可辨认的可打印 ASCII 文本: {value!r}", phase="precondition"
        )
    if value != value.strip():
        raise flow.NativeToolError(
            f"位号/名称首尾不能有空白: {value!r}", phase="precondition"
        )
    if _COMPONENT_ID_RE.fullmatch(value):
        raise flow.NativeToolError(
            f"位号 {value!r} 与工具生成的元件 ID 格式冲突，请使用另一个可辨名称",
            phase="precondition",
        )
    return value


@dataclass(frozen=True)
class CatalogPin:
    label: str
    x: int
    y: int
    link: int | None
    ordinal: int

    @property
    def point(self) -> tuple[int, int]:
        return (self.x, self.y)


@dataclass(frozen=True)
class CatalogComponent:
    project_id: str
    component_id: str
    reference: str
    kind: str
    device: str
    value: str
    native_object_id: int
    cts: tuple[int, int, int] | None
    box: tuple[int, int, int, int] | None
    type_id: int | None
    pins: tuple[CatalogPin, ...]
    extents: tuple[tuple[int, int, int, int, int], ...]
    revision: int
    stale: bool
    fingerprint: str
    source_command: int | None
    last_receipt: str

    def pin(self, label: str) -> CatalogPin:
        matches = [item for item in self.pins if item.label == label]
        if len(matches) != 1:
            raise flow.NativeToolError(
                f"{self.kind} {self.reference!r} 没有唯一引脚 {label!r}; "
                f"库中记录={[item.label for item in self.pins]}",
                phase="precondition",
            )
        return matches[0]

    def extent(self, mode: int = 0) -> tuple[int, int, int, int] | None:
        for found_mode, x0, y0, x1, y1 in self.extents:
            if found_mode == mode:
                return (x0, y0, x1, y1)
        return None


@dataclass(frozen=True)
class SyncReport:
    project_id: str
    added: tuple[str, ...]
    updated: tuple[str, ...]
    unchanged: tuple[str, ...]
    removed: tuple[str, ...]
    stale: tuple[str, ...]

    @property
    def changed(self) -> bool:
        return bool(self.added or self.updated or self.removed)


class SchematicCatalog:
    """One SQLite file; project branches and file copies remain separated."""

    def __init__(self, path: str | Path) -> None:
        self.path = Path(path).expanduser().resolve()
        self.path.parent.mkdir(parents=True, exist_ok=True)
        self._connection = sqlite3.connect(str(self.path), timeout=15, isolation_level=None)
        self._connection.row_factory = sqlite3.Row
        self._connection.execute("PRAGMA foreign_keys=ON")
        self._connection.execute("PRAGMA journal_mode=WAL")
        self._connection.execute("PRAGMA synchronous=NORMAL")
        self._create_schema()
        result = self._connection.execute("PRAGMA integrity_check").fetchone()[0]
        if result != "ok":
            raise flow.NativeToolError(
                f"元件数据库完整性检查失败: {result}", phase="verification"
            )

    def close(self) -> None:
        self._connection.close()

    def __enter__(self) -> "SchematicCatalog":
        return self

    def __exit__(self, exc_type, exc, tb) -> None:
        self.close()

    def _create_schema(self) -> None:
        c = self._connection
        c.executescript(
            """
            BEGIN IMMEDIATE;
            CREATE TABLE IF NOT EXISTS meta(
                key TEXT PRIMARY KEY,
                value TEXT NOT NULL
            );
            INSERT OR IGNORE INTO meta(key,value) VALUES('schema_version', '1');
            CREATE TABLE IF NOT EXISTS projects(
                project_id TEXT PRIMARY KEY,
                created_at TEXT NOT NULL,
                parent_project_id TEXT,
                next_component_seq INTEGER NOT NULL DEFAULT 1,
                last_file_sha256 TEXT,
                last_sync_at TEXT
            );
            CREATE TABLE IF NOT EXISTS files(
                file_id INTEGER PRIMARY KEY AUTOINCREMENT,
                project_id TEXT NOT NULL REFERENCES projects(project_id),
                path TEXT NOT NULL,
                path_key TEXT NOT NULL,
                sha256 TEXT NOT NULL,
                size_bytes INTEGER NOT NULL,
                role TEXT NOT NULL,
                bound_at TEXT NOT NULL,
                UNIQUE(path_key, sha256)
            );
            CREATE TABLE IF NOT EXISTS components(
                project_id TEXT NOT NULL REFERENCES projects(project_id),
                component_id TEXT NOT NULL,
                reference TEXT NOT NULL,
                kind TEXT NOT NULL,
                device TEXT NOT NULL,
                value_text TEXT NOT NULL,
                native_object_id INTEGER NOT NULL,
                cts_x INTEGER,
                cts_y INTEGER,
                cts_z INTEGER,
                box0 INTEGER,
                box1 INTEGER,
                box2 INTEGER,
                box3 INTEGER,
                type_id INTEGER,
                source_command INTEGER,
                revision INTEGER NOT NULL DEFAULT 1,
                present INTEGER NOT NULL DEFAULT 1,
                stale INTEGER NOT NULL DEFAULT 0,
                fingerprint TEXT NOT NULL,
                last_receipt TEXT NOT NULL,
                PRIMARY KEY(project_id, component_id),
                UNIQUE(project_id, reference)
            );
            CREATE TABLE IF NOT EXISTS pins(
                project_id TEXT NOT NULL,
                component_id TEXT NOT NULL,
                ordinal INTEGER NOT NULL,
                label TEXT NOT NULL,
                x INTEGER NOT NULL,
                y INTEGER NOT NULL,
                link INTEGER,
                source_command INTEGER,
                PRIMARY KEY(project_id, component_id, ordinal),
                UNIQUE(project_id, component_id, label),
                FOREIGN KEY(project_id, component_id)
                    REFERENCES components(project_id, component_id) ON DELETE CASCADE
            );
            CREATE TABLE IF NOT EXISTS extents(
                project_id TEXT NOT NULL,
                component_id TEXT NOT NULL,
                mode INTEGER NOT NULL,
                x0 INTEGER NOT NULL,
                y0 INTEGER NOT NULL,
                x1 INTEGER NOT NULL,
                y1 INTEGER NOT NULL,
                PRIMARY KEY(project_id, component_id, mode),
                FOREIGN KEY(project_id, component_id)
                    REFERENCES components(project_id, component_id) ON DELETE CASCADE
            );
            CREATE TABLE IF NOT EXISTS wire_ledgers(
                project_id TEXT PRIMARY KEY REFERENCES projects(project_id),
                payload_json TEXT NOT NULL,
                updated_at TEXT NOT NULL
            );
            CREATE INDEX IF NOT EXISTS ix_files_lookup ON files(path_key,sha256);
            COMMIT;
            """
        )
        version = c.execute("SELECT value FROM meta WHERE key='schema_version'").fetchone()[0]
        if int(version) != SCHEMA_VERSION:
            raise flow.NativeToolError(
                f"不支持的元件数据库版本 {version!r}; expected {SCHEMA_VERSION}",
                phase="precondition",
            )

    # ---- project branches and files -------------------------------------

    def new_project(self, *, parent_project_id: str | None = None) -> str:
        project_id = uuid.uuid4().hex
        self._connection.execute("BEGIN IMMEDIATE")
        try:
            self._connection.execute(
                "INSERT INTO projects(project_id,created_at,parent_project_id) VALUES(?,?,?)",
                (project_id, _now(), parent_project_id),
            )
            self._connection.execute("COMMIT")
        except BaseException:
            self._connection.execute("ROLLBACK")
            raise
        return project_id

    def find_file_project(self, path: str | Path, sha256: str | None = None) -> str | None:
        full = _norm_path(path)
        if sha256 is None:
            sha256, _ = _sha256_file(full)
        row = self._connection.execute(
            "SELECT project_id FROM files WHERE path_key=? AND sha256=?",
            (_path_key(full), sha256),
        ).fetchone()
        return None if row is None else str(row["project_id"])

    def bind_file(
        self, project_id: str, path: str | Path, *, role: str, sha256: str | None = None
    ) -> int:
        full = _norm_path(path)
        if not Path(full).is_file():
            raise flow.NativeToolError(f"要绑定的工程文件不存在: {full}", phase="precondition")
        if sha256 is None:
            sha256, size = _sha256_file(full)
        else:
            actual, size = _sha256_file(full)
            if actual != sha256:
                raise flow.NativeToolError(
                    f"绑定文件哈希与观察不符: {full}", phase="verification"
                )
        if not isinstance(role, str) or not role:
            raise flow.NativeToolError("文件绑定 role 不能为空", phase="precondition")
        c = self._connection
        c.execute("BEGIN IMMEDIATE")
        try:
            c.execute(
                "INSERT INTO files(project_id,path,path_key,sha256,size_bytes,role,bound_at) "
                "VALUES(?,?,?,?,?,?,?) "
                "ON CONFLICT(path_key,sha256) DO UPDATE SET "
                "role=excluded.role,bound_at=excluded.bound_at,size_bytes=excluded.size_bytes "
                "WHERE files.project_id=excluded.project_id",
                (project_id, full, _path_key(full), sha256, size, role, _now()),
            )
            row = c.execute(
                "SELECT file_id,project_id FROM files WHERE path_key=? AND sha256=?",
                (_path_key(full), sha256),
            ).fetchone()
            if row is None or row["project_id"] != project_id:
                raise flow.NativeToolError(
                    f"文件 {full} 已由另一项目记录绑定，拒绝混用", phase="precondition"
                )
            c.execute(
                "UPDATE projects SET last_file_sha256=? WHERE project_id=?",
                (sha256, project_id),
            )
            c.execute("COMMIT")
            return int(row["file_id"])
        except BaseException:
            c.execute("ROLLBACK")
            raise

    def branch_project(self, source_project_id: str) -> str:
        """Create an independent working branch, preserving component IDs."""
        source = self.project(source_project_id)
        project_id = uuid.uuid4().hex
        c = self._connection
        c.execute("BEGIN IMMEDIATE")
        try:
            c.execute(
                "INSERT INTO projects(project_id,created_at,parent_project_id,next_component_seq,"
                "last_file_sha256,last_sync_at) VALUES(?,?,?,?,?,?)",
                (
                    project_id, _now(), source_project_id, source["next_component_seq"],
                    source["last_file_sha256"], source["last_sync_at"],
                ),
            )
            c.execute(
                "INSERT INTO components(project_id,component_id,reference,kind,device,value_text,"
                "native_object_id,cts_x,cts_y,cts_z,box0,box1,box2,box3,type_id,source_command,"
                "revision,present,stale,fingerprint,last_receipt) "
                "SELECT ?,component_id,reference,kind,device,value_text,native_object_id,"
                "cts_x,cts_y,cts_z,box0,box1,box2,box3,type_id,source_command,revision,present,"
                "stale,fingerprint,last_receipt FROM components WHERE project_id=?",
                (project_id, source_project_id),
            )
            c.execute(
                "INSERT INTO pins(project_id,component_id,ordinal,label,x,y,link,source_command) "
                "SELECT ?,component_id,ordinal,label,x,y,link,source_command "
                "FROM pins WHERE project_id=?",
                (project_id, source_project_id),
            )
            c.execute(
                "INSERT INTO extents(project_id,component_id,mode,x0,y0,x1,y1) "
                "SELECT ?,component_id,mode,x0,y0,x1,y1 FROM extents WHERE project_id=?",
                (project_id, source_project_id),
            )
            c.execute(
                "INSERT INTO wire_ledgers(project_id,payload_json,updated_at) "
                "SELECT ?,payload_json,updated_at FROM wire_ledgers WHERE project_id=?",
                (project_id, source_project_id),
            )
            c.execute("COMMIT")
        except BaseException:
            c.execute("ROLLBACK")
            raise
        return project_id

    def project(self, project_id: str) -> sqlite3.Row:
        row = self._connection.execute(
            "SELECT * FROM projects WHERE project_id=?", (project_id,)
        ).fetchone()
        if row is None:
            raise flow.NativeToolError(f"未知元件项目 ID: {project_id}", phase="precondition")
        return row

    # ---- wire ledger ------------------------------------------------------

    @staticmethod
    def _ledger_payload(state: dict[str, Any]) -> dict[str, Any]:
        # PID and receipt/file names are local to a process.  The persistent
        # wiring model contains only the audited terminal/wire/DOT ledger.
        return {
            "wires": list(state.get("wires", [])),
            "dots": list(state.get("dots", [])),
            "terminals": list(state.get("terminals", [])),
        }

    def save_ledger(self, project_id: str, state: dict[str, Any]) -> None:
        payload = json.dumps(
            self._ledger_payload(state), ensure_ascii=False, sort_keys=True,
            separators=(",", ":"),
        )
        c = self._connection
        c.execute("BEGIN IMMEDIATE")
        try:
            c.execute(
                "INSERT INTO wire_ledgers(project_id,payload_json,updated_at) VALUES(?,?,?) "
                "ON CONFLICT(project_id) DO UPDATE SET "
                "payload_json=excluded.payload_json,updated_at=excluded.updated_at",
                (project_id, payload, _now()),
            )
            c.execute("COMMIT")
        except BaseException:
            c.execute("ROLLBACK")
            raise

    def load_ledger(self, project_id: str, *, pid: int) -> dict[str, Any] | None:
        row = self._connection.execute(
            "SELECT payload_json FROM wire_ledgers WHERE project_id=?", (project_id,)
        ).fetchone()
        if row is None:
            return None
        payload = json.loads(row["payload_json"])
        return {"pid": pid, **self._ledger_payload(payload)}

    # ---- observations ----------------------------------------------------

    @staticmethod
    def _fingerprint(node: model.NodeRecord) -> str:
        value = {
            "kind": node.kind,
            "reference": node.name,
            "device": node.device,
            "value": node.value,
            "cts": node.cts,
            "box": node.box,
            "type_id": node.type_id,
            "pins": [
                {"label": pin.label, "point": pin.point, "link": pin.link}
                for pin in node.pins
            ],
        }
        encoded = json.dumps(value, ensure_ascii=False, sort_keys=True, separators=(",", ":"))
        return hashlib.sha256(encoded.encode("utf-8")).hexdigest()

    @staticmethod
    def _node_extents(node: model.NodeRecord) -> tuple[tuple[int, int, int, int, int], ...]:
        found: list[tuple[int, int, int, int, int]] = []
        if node.kind == model.KIND_DCLOCK:
            if node.dclock is None:
                raise flow.NativeToolError(
                    f"DCLOCK {node.name!r} 缺少类别专用几何", phase="verification"
                )
            for mode, box in enumerate(node.dclock.boxes):
                if mode == 2:
                    continue  # verified zero sentinel, not a usable range
                if len(box) != 4 or any(not isinstance(value, int) for value in box):
                    raise flow.NativeToolError(
                        f"DCLOCK {node.name!r} 的 mode {mode} 范围无效: {box!r}",
                        phase="verification",
                    )
                found.append((mode, *box))
            return tuple(found)
        if node.box is not None:
            if len(node.box) != 4 or any(not isinstance(value, int) for value in node.box):
                raise flow.NativeToolError(
                    f"{node.kind} {node.name!r} 的范围无效: {node.box!r}",
                    phase="verification",
                )
            found.append((0, *node.box))
        return tuple(found)

    def sync(
        self, project_id: str, inventory: model.SchematicInventory, *,
        box_overrides: dict[str, tuple[int, int, int, int]] | None = None,
    ) -> SyncReport:
        """Atomically replace current pins/extents with one class-aware read."""
        self.project(project_id)
        overrides = dict(box_overrides or {})
        nodes = [node for node in inventory.nodes if node.kind != model.KIND_DOT]
        seen_names: set[str] = set()
        for node in nodes:
            name = _validate_reference(node.name)
            if name in seen_names:
                raise flow.NativeToolError(
                    f"工程内有重复名称 {name!r}，无法自动登记到元件数据库",
                    phase="precondition",
                )
            seen_names.add(name)
            labels: set[str] = set()
            for pin in node.pins:
                if not pin.label or pin.label in labels:
                    raise flow.NativeToolError(
                        f"{node.kind} {name!r} 的引脚名称为空或重复: {pin.label!r}",
                        phase="verification",
                    )
                labels.add(pin.label)
            if node.kind == model.KIND_DCLOCK:
                if tuple(pin.label for pin in node.pins) != (model.DCLOCK_P0,):
                    raise flow.NativeToolError(
                        f"DCLOCK {name!r} 只能登记已验证的 P0，实际={[p.label for p in node.pins]}",
                        phase="verification",
                    )

        c = self._connection
        c.execute("BEGIN IMMEDIATE")
        added: list[str] = []
        updated: list[str] = []
        unchanged: list[str] = []
        removed: list[str] = []
        stale: list[str] = []
        try:
            old_rows = c.execute(
                "SELECT * FROM components WHERE project_id=?", (project_id,)
            ).fetchall()
            old_by_ref = {row["reference"]: row for row in old_rows}
            next_seq = int(self.project(project_id)["next_component_seq"])
            seen_ids: set[str] = set()
            for node in nodes:
                name = node.name
                old = old_by_ref.get(name)
                if old is not None and old["kind"] != node.kind:
                    raise flow.NativeToolError(
                        f"名称 {name!r} 的类别从 {old['kind']} 变为 {node.kind}，拒绝覆盖库记录",
                        phase="verification",
                    )
                if old is None:
                    component_id = f"C{next_seq:06d}"
                    next_seq += 1
                else:
                    component_id = str(old["component_id"])
                if component_id in seen_ids:
                    raise flow.NativeToolError(
                        f"元件 ID {component_id!r} 不唯一，拒绝写库", phase="verification"
                    )
                seen_ids.add(component_id)
                from_cache = bool(
                    node.kind == model.KIND_DCLOCK and node.dclock is not None
                    and node.dclock.from_cache
                )
                receipt = node.dclock.receipt if node.dclock is not None else ""
                if from_cache:
                    stale.append(component_id)
                effective_node = node
                override = overrides.get(name)
                if override is not None:
                    if len(override) != 4 or any(not isinstance(v, int) for v in override):
                        raise flow.NativeToolError(
                            f"{name!r} 的工厂返回范围无效: {override!r}", phase="verification"
                        )
                    effective_node = replace(node, box=tuple(override))
                elif node.box is not None and (
                    node.box[0] >= node.box[2] or node.box[1] >= node.box[3]
                ):
                    # Immediately after creating an ACTIVE object the native
                    # cache may still be the temporary (1,1,-1,-1) box.  Keep
                    # the last valid/factory range rather than storing a
                    # sentinel as if it were real geometry.
                    if old is not None and old["box0"] is not None:
                        prior = (
                            int(old["box0"]), int(old["box1"]),
                            int(old["box2"]), int(old["box3"]),
                        )
                        if prior[0] < prior[2] and prior[1] < prior[3]:
                            effective_node = replace(node, box=prior)
                node = effective_node
                fp = self._fingerprint(node)
                if old is not None and from_cache:
                    # Command 81 cannot run while pending is nonzero.  The
                    # cached slot word is not a new observation: retain the
                    # last fresh pin/range values and mark the record stale.
                    c.execute(
                        "UPDATE components SET present=1,stale=1,native_object_id=?,"
                        "last_receipt=? WHERE project_id=? AND component_id=?",
                        (node.object_id, receipt, project_id, component_id),
                    )
                    unchanged.append(component_id)
                    continue
                extents = self._node_extents(node)
                cts = node.cts
                box = node.box
                if old is not None and old["fingerprint"] == fp:
                    c.execute(
                        "UPDATE components SET present=1,stale=?,native_object_id=?,"
                        "last_receipt=? WHERE project_id=? AND component_id=?",
                        (
                            1 if from_cache else 0, node.object_id, receipt,
                            project_id, component_id,
                        ),
                    )
                    unchanged.append(component_id)
                    continue
                if old is None:
                    revision = 1
                else:
                    revision = int(old["revision"]) + 1
                if old is None:
                    c.execute(
                        "INSERT INTO components(project_id,component_id,reference,kind,device,"
                        "value_text,native_object_id,cts_x,cts_y,cts_z,box0,box1,box2,box3,"
                        "type_id,source_command,revision,present,stale,fingerprint,last_receipt) "
                        "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
                        (
                            project_id, component_id, name, node.kind, node.device, node.value,
                            node.object_id,
                            None if cts is None else cts[0], None if cts is None else cts[1],
                            None if cts is None else cts[2],
                            None if box is None else box[0], None if box is None else box[1],
                            None if box is None else box[2], None if box is None else box[3],
                            node.type_id, node.source_command, revision, 1,
                            1 if from_cache else 0, fp, receipt,
                        ),
                    )
                    added.append(component_id)
                else:
                    c.execute(
                        "UPDATE components SET device=?,value_text=?,native_object_id=?,"
                        "cts_x=?,cts_y=?,cts_z=?,box0=?,box1=?,box2=?,box3=?,type_id=?,"
                        "source_command=?,revision=?,present=1,stale=?,fingerprint=?,"
                        "last_receipt=? WHERE project_id=? AND component_id=?",
                        (
                            node.device, node.value, node.object_id,
                            None if cts is None else cts[0], None if cts is None else cts[1],
                            None if cts is None else cts[2],
                            None if box is None else box[0], None if box is None else box[1],
                            None if box is None else box[2], None if box is None else box[3],
                            node.type_id, node.source_command, revision,
                            1 if from_cache else 0, fp, receipt, project_id, component_id,
                        ),
                    )
                    updated.append(component_id)
                c.execute(
                    "DELETE FROM pins WHERE project_id=? AND component_id=?",
                    (project_id, component_id),
                )
                c.execute(
                    "DELETE FROM extents WHERE project_id=? AND component_id=?",
                    (project_id, component_id),
                )
                c.executemany(
                    "INSERT INTO pins(project_id,component_id,ordinal,label,x,y,link,"
                    "source_command) VALUES(?,?,?,?,?,?,?,?)",
                    [
                        (
                            project_id, component_id, ordinal, pin.label, pin.point[0],
                            pin.point[1], pin.link, node.source_command,
                        )
                        for ordinal, pin in enumerate(node.pins)
                    ],
                )
                c.executemany(
                    "INSERT INTO extents(project_id,component_id,mode,x0,y0,x1,y1) "
                    "VALUES(?,?,?,?,?,?,?)",
                    [(project_id, component_id, *entry) for entry in extents],
                )

            for row in old_rows:
                if row["reference"] in seen_names:
                    continue
                if row["present"]:
                    c.execute(
                        "UPDATE components SET present=0 WHERE project_id=? AND component_id=?",
                        (project_id, row["component_id"]),
                    )
                removed.append(str(row["component_id"]))
            c.execute(
                "UPDATE projects SET next_component_seq=?,last_sync_at=? WHERE project_id=?",
                (next_seq, _now(), project_id),
            )
            c.execute("COMMIT")
        except BaseException:
            c.execute("ROLLBACK")
            raise
        return SyncReport(
            project_id=project_id, added=tuple(added), updated=tuple(updated),
            unchanged=tuple(unchanged), removed=tuple(removed), stale=tuple(stale),
        )

    # ---- lookups ---------------------------------------------------------

    def _record(self, row: sqlite3.Row) -> CatalogComponent:
        pins = tuple(
            CatalogPin(
                label=str(pin["label"]), x=int(pin["x"]), y=int(pin["y"]),
                link=None if pin["link"] is None else int(pin["link"]),
                ordinal=int(pin["ordinal"]),
            )
            for pin in self._connection.execute(
                "SELECT * FROM pins WHERE project_id=? AND component_id=? ORDER BY ordinal",
                (row["project_id"], row["component_id"]),
            )
        )
        extents = tuple(
            (
                int(ext["mode"]), int(ext["x0"]), int(ext["y0"]),
                int(ext["x1"]), int(ext["y1"]),
            )
            for ext in self._connection.execute(
                "SELECT * FROM extents WHERE project_id=? AND component_id=? ORDER BY mode",
                (row["project_id"], row["component_id"]),
            )
        )
        cts = None
        if row["cts_x"] is not None:
            cts = (int(row["cts_x"]), int(row["cts_y"]), int(row["cts_z"]))
        box = None
        if row["box0"] is not None:
            box = (int(row["box0"]), int(row["box1"]), int(row["box2"]), int(row["box3"]))
        return CatalogComponent(
            project_id=str(row["project_id"]), component_id=str(row["component_id"]),
            reference=str(row["reference"]), kind=str(row["kind"]),
            device=str(row["device"]), value=str(row["value_text"]),
            native_object_id=int(row["native_object_id"]), cts=cts, box=box,
            type_id=None if row["type_id"] is None else int(row["type_id"]),
            pins=pins, extents=extents, revision=int(row["revision"]),
            stale=bool(row["stale"]), fingerprint=str(row["fingerprint"]),
            source_command=(
                None if row["source_command"] is None else int(row["source_command"])
            ),
            last_receipt=str(row["last_receipt"]),
        )

    def get(self, project_id: str, identifier: str) -> CatalogComponent:
        if not isinstance(identifier, str) or not identifier:
            raise flow.NativeToolError("元件标识/位号必须是非空字符串", phase="precondition")
        c = self._connection
        matches = c.execute(
            "SELECT * FROM components WHERE project_id=? AND component_id=? AND present=1",
            (project_id, identifier),
        ).fetchall()
        lookup = "ID"
        if not matches:
            matches = c.execute(
                "SELECT * FROM components WHERE project_id=? AND reference=? AND present=1",
                (project_id, identifier),
            ).fetchall()
            lookup = "位号"
        if len(matches) != 1:
            raise flow.NativeToolError(
                f"数据库中没有唯一可用的{lookup} {identifier!r}: found {len(matches)}",
                phase="precondition",
            )
        return self._record(matches[0])

    def list(self, project_id: str) -> tuple[CatalogComponent, ...]:
        rows = self._connection.execute(
            "SELECT * FROM components WHERE project_id=? AND present=1 "
            "ORDER BY kind,reference",
            (project_id,),
        ).fetchall()
        return tuple(self._record(row) for row in rows)

    def resolve_endpoint(
        self, project_id: str, endpoint: str
    ) -> tuple[CatalogComponent, CatalogPin, str]:
        """Resolve either ``NAME:pin`` or ``C000001:pin`` from the catalog."""
        if not isinstance(endpoint, str):
            raise flow.NativeToolError("端点必须是 '位号/ID:引脚' 字符串", phase="precondition")
        identifier, sep, token = endpoint.rpartition(":")
        if not sep or not identifier or not token:
            raise flow.NativeToolError(
                f"端点须形如 CLK1:P0、P1:D0 或 C000001:P0: {endpoint!r}",
                phase="precondition",
            )
        component = self.get(project_id, identifier)
        pin = component.pin(token)
        return component, pin, f"{component.reference}:{pin.label}"

    def expect_unique_name(self, project_id: str, reference: str, kind: str | None = None) -> str:
        name = _validate_reference(reference)
        row = self._connection.execute(
            "SELECT kind,present FROM components WHERE project_id=? AND reference=?",
            (project_id, name),
        ).fetchone()
        if row is not None and row["present"]:
            raise flow.NativeToolError(
                f"本工程已有元件或端子使用名称 {name!r} ({row['kind']})，名称必须唯一",
                phase="precondition",
            )
        if row is not None and kind is not None and row["kind"] != kind:
            raise flow.NativeToolError(
                f"已归档名称 {name!r} 属于 {row['kind']}，不能改登记为 {kind}",
                phase="precondition",
            )
        return name


__all__ = [
    "SCHEMA_VERSION", "CatalogPin", "CatalogComponent", "SyncReport", "SchematicCatalog",
]
