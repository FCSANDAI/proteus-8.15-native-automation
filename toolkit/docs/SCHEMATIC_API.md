# Proteus 8.15 原理图工具：SchematicTool 接口

> **适用版本：** Labcenter Proteus 8.15 SP1（PDS.EXE 文件版本 8.15.34318），Windows。对象布局、调用地址和校验值均绑定此版本，不保证适用于 8.14、8.16 或其他补丁。
>
> **用途：** 记录公开入口、参数、返回值语义、前置条件和实际边界。  
> 对外只有一个工具入口：`toolkit/schematic.py` 的 **`SchematicTool`**。`schematicflow.py`、`schematicmodel.py`、`schematicdb.py`、`schematicwire.py` 和 `router_core.py` 是实现层，调用方不要分别调用。

## 最短用法

```python
import schematic as unified

K = 254000
with unified.SchematicTool.new(run_dir) as tool:          # 新空白工程
    u1 = tool.add_component("U1:A", "74LS04", x=-10 * K, y=0)
    probe = tool.add_component("P1", "LOGICPROBE", x=-2 * K, y=0)
    # 位号或稳定 ID 都从同一数据库记录取引脚/范围：
    same = tool.get(u1.component_id)
    tool.save_copy(run_dir / "parts.pdsprj")

# 全新进程从已保存工程开独立分支；工具找回同一项目分支的稳定 ID 和布线账本。
with unified.SchematicTool.open(run_dir / "parts.pdsprj", next_run_dir) as tool:
    tool.connect(u1.component_id + ":Y", "P1:D0", net="Y")
    tool.verify()
    tool.save_copy(next_run_dir / "wired.pdsprj")
```

- 不传 `catalog_path` 时使用 `toolkit/schematic_catalog.sqlite3`；也可传独立路径。
- `new` 从普通空白基线创建，**不含 DCLOCK**。需要 DCLOCK 时，在空白工程上用 `add_dclock(x=…, y=…)` 从零创建真正的 GENERATOR（type 187，不写 `NAME`，保持未命名 `gi_valid=0`）；可连续创建多个。
- 未命名 DCLOCK 在元件库/端点里用**逻辑句柄** `CLK1`、`CLK2`…（按对象列表顺序，1 起）表示，例如 `CLK1:P0`；句柄不写入工程，不代表项目里有 `NAME=CLK1`。
- `new` 使用已验证的空白基线 `toolkit/baselines/blank815.pdsprj`（SHA-256 已钉住）。仓库不附带 `.pdsprj`：把该文件放到 `toolkit/baselines/`，或用环境变量 `PROTEUS815_BASELINES` 指向其他目录；文件名与哈希不能随便替换。旧命名基线只保留兼容读取。
- 虚拟示波器是 ISIS 系统器件 `$IOSCILLOSCOPE`，用 `add_component("OSC1", "$IOSCILLOSCOPE", x=…, y=…)` 即可原生创建（ACTIVE，引脚 `A`/`B`/`C`/`D`），保存/重开后仍是同一器件，可直接用普通 `connect` 接到 `OSC1:A` 等输入脚；不需要单独的仪器创建命令。

## 统一入口的方法

| 方法 | 作用与前置条件 |
|---|---|
| `SchematicTool.new(run_dir)` | 从已验证的空白基线创建自有工作副本和项目库记录。 |
| `SchematicTool.open(saved, run_dir)` | 新进程从已保存工程开独立分支，自动用同一 SQLite 库、继承稳定 ID、恢复账本；没有库记录的旧件按新任务登记。 |
| `add_component(reference, device, *, x, y, value=None)` | 原生创建一次，成功读回后登记类别、唯一名称、引脚、CTS、范围；已知 ACTIVE 显示前缀自动持久化。 |
| `add_terminal(kind, label, *, x, y)` | 创建带名称端子的原生对象并登记专用读取结果。 |
| `add_dclock(*, x, y)` | 在已稳定的原理图上原生创建并追加一个未命名 DCLOCK GENERATOR；登记为逻辑句柄 `CLK<n>`，只暴露 `P0`。不写 NAME；可多次调用。 |
| `set_dclock_frequency(identifier, hz)` | 修改一个 DCLOCK 的持久激励文本 `{CLOCK=<正小数>}`（Hz）；其它三行不变。原生写后读回文本、flags、valid、state、两个引脚槽，要求不变；随后 `refresh()`。`hz` 为正数；脚本文本上限 48 字符。 |
| `get(identifier)` / `list(kind=None)` | 只从当前项目数据库按位号或稳定 ID 读记录，不会偷偷发原生读。 |
| `refresh()` | 分类读取当前工程并原子刷新数据库；用于工具外原生几何变更后的对账。 |
| `hide_value(identifier)` | 只对 COMPONENT/ACTIVE 隐藏 VALUE，操作后刷新范围/版本。 |
| `rotate_right_90(identifier)` | 对未接管引脚的 COMPONENT/ACTIVE 调用原生右转，成功后刷新。 |
| `move_to(identifier, *, x, y)` / `move_by(identifier, *, dx, dy)` | 只对**未接任何引脚**的 COMPONENT/ACTIVE 做纯平移；保留旋转字，成功后刷新。已接线、DCLOCK、TERMINAL 不支持。 |
| `connect(src, dst, *, net, route=None)` | 接两个自由可见脚；`src`/`dst` 接受位号:引脚或稳定ID:引脚。`route` 为 raw 坐标点组成的显式正交折线；省略时接口自动选路。 |
| `attach(net=..., dst=...)` | 让自由端点自动选已有网络并沿正交 T 分支接入。DCLOCK P0 只能作端点，不能作分支目标。 |
| `attach_via(net=..., dst=..., wire_index=..., anchor=..., route=...)` | 从指定旧线（`wire_index`）的严格内部 `anchor` 沿显式正交 `route` 接自由脚，创建 T 分支。同样做引脚方向、真实外廓、重叠、接触预检，原生写后读回。 |
| `verify()` | 按分类后的原生对象、WIRE/DOT/端子及 DCLOCK 槽核对账本，然后刷新数据库。DCLOCK 写入后按下方缓存规则改用新进程 `open` 再 verify。 |
| `save_copy(path)` | 原生另存到尚不存在的新文件，并把新文件绑定到同一工程项目分支。 |
| `remove_component(identifier)` | 删除一个**未接线**的 COMPONENT/ACTIVE/TERMINAL/DCLOCK 对象，并从数据库/端子账本移除；仍带 WIRE 或任一 pin link 非零的对象拒绝（先用 `remove_wire`）。刚创建且仍是原生 pending 目标的对象拒绝，先保存并新进程重开后再删。多个 DCLOCK 时按序句柄会重排，当前只允许删除唯一的 DCLOCK。 |
| `remove_wire(wire_id)` | 按账本 id（如 `W1`）删除一条普通两点直连 WIRE：校验两端 owner 不是 DOT，清除两端 pin link，再用原生链表移除；同时从账本删除该 WIRE 记录。DCLOCK 复合接法（stub/DOT）、T 分支/DOT 导线拒绝。 |
| `ledger_state()` | 返回只供审计的端子/WIRE/DOT 账本副本；修改它不会改工程。 |

对外用位号或稳定 ID 均可。ID 如 `C000001` 在同一工程分支的保存/重开间保留；每次打开已跟踪文件建立独立分支，不与另一分支共用可变状态。

## 名称、几何和数据库

- 名称必须非空、首尾无空白、可打印 ASCII，同一工程唯一；空名、重复位号、与生成 ID 形式冲突在原生调用前拒绝。
- `LOGICSTATE` 的持久前缀是 `S`，`LOGICPROBE` 是 `P`。通过 `add_component("S1", "LOGICSTATE", ...)` 会原生设前缀再入库；重开验证的是持久位号，不是临时显示。`RES`、`LOGICSTATE`、`LOGICPROBE` 只开放原生可持久的规范顺序号，不能要求空工程重开后变成别号。
- SQLite 保存项目分支、文件哈希绑定、当前元件/名称/稳定 ID/CTS/范围/指纹/版本、引脚/链接、端子范围和接线账本；每次读回清单在一个事务中替换，失败整事务回滚。
- 新 ACTIVE 创建后的对象缓存可能返回 `(1,1,-1,-1)` 哨兵，不能当真实外框；`refresh()`/重开后的分类读回才是几何依据。同 ID 引脚/范围变化时 `revision` 加一。
- `pins` 里的条目可能包含符号未画出的隐藏电源脚元数据。**可接的可见脚以真实符号/接线预检为准，不能只凭 getter 有坐标就拉线**。
- `stale=1` 仅用于 DCLOCK 的缓存槽，不能当作新接线证据；新进程 `open` 后的专用读回才把槽更新为持久值并清除 `stale`。不要在刚创建或刚写入的同一进程依赖该槽；先保存，再新进程重开验证。通用 `verify()` 在全新重开进程使用最稳妥。

## 支持类别

| 类别 | 识别/读取 | 规范化端点示例 | 可做操作 |
|---|---|---|---|
| COMPONENT | 原生器件/引脚/box | `U1:A:A`、`R1:1` | 创建、隐藏值、未接线时旋转/平移、普通 connect/attach |
| ACTIVE | 原生器件/引脚/box | `S1:Q0`、`P1:D0` | 同上；已知前缀可持久命名 |
| ACTIVE（虚拟仪器） | 原生器件/引脚/box | `OSC1:A`…`OSC1:D` | 用器件名 `$IOSCILLOSCOPE` 创建；创建/接线/保存重开已验证；无专属前缀规则也能保留 `OSC1` 位号 |
| DCLOCK（未命名） | GENERATOR，type187，专用槽0，按序号读取 | 逻辑句柄 `CLK1:P0`、`CLK2:P0`… | 只登记已验证的 pin0 和范围；用 `connect` 的 DCLOCK 复合接法；多个 DCLOCK 各自独立 |
| TERMINAL | 专用清单 | `+5V:1`、`GND:1` | 端子专用创建/读取，可作普通线端点 |
| DOT | WIRE owners 扣除已知对象 | 不是可选端点 | 只作连接节点/计数 |
| WIRE | 独立 WIRE 列表，不在对象表 | 不直接作为用户端点 | 端点、owners、拓扑验收与账本 |

DCLOCK 通用 pin-label getter 不返回真实脚名，两槽也不代表两个输出；库/API 只接受已证实的槽0为 `P0`，槽1必须保持0。未命名对象的 `gi_valid=0`；它的 P0 点就是对象 CTS，symbol/point 盒随 CTS 平移，带文字盒的宽度在新建与重开之间会变化（不按固定宽度校验）。逻辑句柄与原生对象地址无关，保存重开后仍按列表顺序对应同一个 DCLOCK。其余类别由各自 adapter 分派，调用方不维护额外的通配引脚表。

## 接线结果与边界

- 普通两自由脚 `connect`：新增恰1条普通 WIRE，两端 pin link 指向它。
- DCLOCK `connect`：新增恰2 WIRE +1 DOT，其中时钟侧是 `(0,0)` 到 `(0,0)` 的零长度短线；owners 必须为 DCLOCK↔新DOT 和 新DOT↔目标；目标脚 link 指向主 WIRE。物理短线记作 `dclock_stub`，另记 junction；内部路由不把零长短线送进 `segment()`。DCLOCK `attach` 可在主线段上找分支锚点。
- 多个未命名 DCLOCK 可以同时存在；每个已接线的 DCLOCK 有自己的 `dclock_stub` 与 junction，校验按账本的时钟句柄逐个匹配，不再要求整图只有一个 DCLOCK。
- 普通合法 T `attach_via`：通常原线被替换/切分并增一分腿，WIRE 与原网拓扑重绑，DOT净增1、新脚挂上同一网。具体 WIRE净增数依原生复用旧段方式而变，以读回归属/挂脚/拓扑为准，不能只看计数。
- 所有路径先对照当前分类清单和账本计数，再只发一次原生写；读回不符立即报 verification，不自动重发。离线/原生已成功但本地断言误报时先按回执对账。
- 当前受控路由搜索/主视口以 raw 坐标限界（约 x∈[−22.5M,6.2M]、y∈[−6.5M,13M]）；端子创建还有自己的边界。布局应留在可布范围，超界由接口报错，不能靠改检查通过。

## 当前验证边界

- `connect` 的普通与 DCLOCK 路径、普通/DCLOCK 网上的 `attach`、未接线 COMPONENT/ACTIVE 的旋转/平移均有真实保存后新进程重开记录；这些是工具能力，不是任何具体电路的逻辑验收。
- 未命名 DCLOCK 从零创建/追加多个、按序号读回、`add_dclock`→`connect`→`verify`→`save_copy`→全新进程 `open`→`verify` 已实测通过（2 个未命名 DCLOCK + 2 个 LOGICPROBE，4 WIRE/2 DOT）；旧命名基线只保留兼容读取。
- 已实测：`new()` 用空白基线正常；`add_dclock` 两个 + `set_dclock_frequency` 5 Hz/20 Hz → 保存 → 全新进程重开，`CLK1`/`CLK2` 的激励文本仍为 `{CLOCK=5.0}`/`{CLOCK=20.0}`；`remove_wire`、`remove_component`（R1、pending 之外的 R2、重开后的 VCC 端子）后 `verify()` 与再次重开一致；pending 指向刚创建 VCC 时删除 VCC 被拒绝，先保存重开后可删。
- `$IOSCILLOSCOPE` 已实测：`add_component` 创建 ACTIVE（引脚 A/B/C/D）、保存、全新进程重开仍是 `$IOSCILLOSCOPE`/`OSC1`；`connect("S1:Q0","OSC1:A")`→`verify`（2 components,1 wire）→保存重开一致。注意：只验证了原生对象/接线/持久化，未跑真实仿真核对波形显示。
- `set_dclock_frequency` 只改了持久文本；在原生 `pending_component` 非零的同一进程里，通用 inventory 仍按既有规则复用缓存的 DCLOCK 几何/文本，`get()` 返回的 `value` 可能仍显示旧脚本（此时返回记录会带 `stale=1` 并写入已验证的新文本）；保存并新进程重开后数据库/`list()` 显示新脚本。
- 删除范围是**未接线对象**和**两点直连 WIRE**；DCLOCK 复合连接（stub/main/DOT）及 T 分支导线不能单条删除，需从早先保存的副本重做；`remove_component` 不支持 DOT；刚创建、仍是原生 pending 指向的对象不能立即删除，需保存重开（或先完成使 pending 结算的操作）。
- 当前 `native_v86` 后端包含命令 83（写 DCLOCK 激励文本）和 84（对象/WIRE 移除），ABI `0x3343587A`；`native_v85` 及更早版本保持冻结。
- `move_to/move_by` 只允许未接引脚的 COMPONENT/ACTIVE；对已接线、DCLOCK、TERMINAL 未提供通用移动能力。旋转也只对未接引脚的 COMPONENT/ACTIVE。
- 原生 map 的 x/y 是位移，第三 CTS 字是旋转增量，不是绝对 CTS/角度；`move_to` 已封装换算，调用方不直接用 map。
- 工具回归通过只说明接口行为；某张题图是否完成看逐线读回、新进程重开、同一交互图的真实仿真及用户验收记录。详细历史证据不抄进本文件。
- 旧版专用 DCLOCK 实验接口不在本发布中；对外一律使用本文件的 `SchematicTool`。
