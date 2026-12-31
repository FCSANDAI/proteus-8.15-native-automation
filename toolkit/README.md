# 工具包：Proteus 8.15 SP1 `SchematicTool`

这是给能运行本地 Python 的 AI 编程助手用的调用层：AI 写脚本调用 `SchematicTool`，实际操作在本机自启的 Proteus 8.15 SP1 进程里完成。它不是 MCP 服务，不带模型或自己的 Agent。

只调用工具时，只需要这个目录。底层逆向笔记在仓库另一目录 `reverse-analysis/`，**运行时不必读，也不需要复制到工具包中**。

## 文件

| 文件 | 角色 |
|---|---|
| `schematic.py` | 唯一公开入口 `SchematicTool` |
| `schematicflow.py` | 原生会话、项目生命周期、受控写与读回 |
| `schematicmodel.py` | 将原生读回投影为有类别的对象、引脚、范围和接线拓扑 |
| `schematicdb.py` | SQLite 目录：稳定 ID、名称、几何、文件绑定与线账本；原生读回仍是最终依据 |
| `schematicwire.py` | 按类别分派的布线、端点方向、从已有网分接、写后核对 |
| `router_core.py` | 只读的正交 Dijkstra 布线规划；避开符号外廓，禁止线重叠 |
| `native_v86/exp3_native_client_v86.py` | Windows/ctypes 驱动：版本检查、请求发送、原始回执 |
| `native_v86/exp3_native_ctl_v86.c` | 32 位原生控制器源码；在 PDS 内执行，并把调用排到 GUI 线程 |
| `native_v86/exp3_addr32.c` | 32 位地址辅助程序源码：给出目标进程兼容的 Win32 函数地址 |
| [`docs/SCHEMATIC_API.md`](docs/SCHEMATIC_API.md) | 对外方法、前置条件、结果和已知边界 |

## 架构与调用流程

```text
SchematicTool（公开 API）
   ├─ SchematicProject：自有 PDS 进程、基线副本、生命周期、保存/重开
   ├─ SchematicSession：发送原生请求、保存回执、桥接布线层
   │    ├─ schematicmodel：按运行时类别读取/分派对象与引脚
   │    ├─ schematicwire：端点/外廓/拓扑检查、受控写
   │    │    └─ router_core：只读正交 Dijkstra 路径规划
   │    └─ 每步原始回执 + 线/端子账本
   ├─ SchematicCatalog（schematicdb）：SQLite 稳定 ID、几何、分支
   └─ exp3_native_client_v86.py：Win32/ctypes 传输、检查、等待
            │
            ▼
       自有 PDS 进程（32 位）
         ├─ worker：Exp3NativeRun，检查并投递请求
         └─ PDS GUI 线程：调用受检的原生对象/虚表槽 → 原始读回
```

- **只读路径：** 原生命令 36/45/81 等返回原始结构；模型层按运行时类别投影成对象和拓扑，再刷新 SQLite 目录。目录里的值不能盖过最新原生读回。
- **写入路径：** `SchematicTool` 参数检查 → 类型/几何/端点预检 → 只读路由或显式路径检查 → 一次原生调用 → 原始结果留存 → 按类别读回 → 更新目录。
- **持久化路径：** 另存到尚不存在的新文件；需要确认重开后仍成立时，由全新进程打开保存件复核。旧版本和失败回执不会被自动重放或覆盖。

`reverse-analysis/` 的存在只是为这些模块提供逆向依据；工具包不导入它。

## 能力与状态

下面只讲这个工具包在 8.15 SP1 上实际做到的范围，不代表 Proteus 的全部能力。

### 已实现

- **工程：** 从空白基线新建工作副本、打开保存件、另存到新路径；关闭时只结束自己启动的 PDS。
- **元件和端子：** 添加普通/有源元件和端子，读回类别、位号、引脚、坐标与范围；隐藏 VALUE；对未接线的普通/有源元件右转 90°或平移。端子支持 `DEFAULT`、`INPUT`、`OUTPUT`、`BIDIR`、`POWER`、`GROUND`、`CHASSIS`、`RETURN`、`DYNAMIC`、`BUS`、`TESTPOINT`、`NC`。可以用器件名 `$IOSCILLOSCOPE` 创建虚拟示波器对象（ACTIVE，引脚 `A`/`B`/`C`/`D`），并像普通元件一样接线、保存和重开核对；不包含仿真控制或波形读取。
- **接线：** 接两个空闲且图上可见的引脚；可自动走正交线、传显式路径，或从已有线做 T 分支。写后核对端子、导线、结点和引脚挂接。
- **记录和核对：** SQLite 记稳定 ID、名称、几何版本与布线账本；原生读回为准。`verify()` 核对类别、数量、连接点和账本；保存后可用新进程重开确认。
- **DCLOCK：** 在已稳定的原理图上用 `add_dclock(x=…, y=…)` 从零创建未命名 DCLOCK（GENERATOR type 187，不写 `NAME`），可连续追加多个；API 用逻辑句柄 `CLK1`、`CLK2`… 表示，`set_dclock_frequency(identifier, hz)` 可改持久激励频率。具体读取规则和接法见 [API 文档](docs/SCHEMATIC_API.md)。
- **有限删除：** `remove_component(identifier)` 删除一个未接线的 COMPONENT/ACTIVE/TERMINAL/DCLOCK（唯一 DCLOCK 才可删）；`remove_wire(wire_id)` 按账本 id 删除一条普通两点直连 WIRE。

### 有限支持

- **版本：** 只针对 Proteus 8.15 SP1（`PDS.EXE` 8.15.34318）。换补丁版或模块布局后要重新定位并验证。
- **DCLOCK 和库器件：** `SchematicTool.new()` 的空白基线不含 DCLOCK，需要用 `add_dclock` 创建。当前支持多个未命名 DCLOCK（逻辑句柄按对象列表顺序编号），旧的命名基线只保留兼容读取。任意库器件、子电路或参考设计不保证适用。
- **删除：** 只支持未接线对象和普通两点直连 WIRE。DCLOCK 复合接法（stub/DOT）、T 分支/DOT 导线、已接线对象不能直接删；刚创建且仍被原生 pending 指向的对象要先保存并新进程重开；多个 DCLOCK 并存时不能删其中单个。
- **命名：** 位号唯一、可打印 ASCII；`RES`、`LOGICSTATE`、`LOGICPROBE` 受原生顺序编号约束，其他 ACTIVE 类器件不要假定任意位号都能在重开后保留。
- **移动和旋转：** 只支持未接线的 COMPONENT/ACTIVE；平移坐标要在原生网格上。已接线对象、DCLOCK、TERMINAL 不支持通用移动/旋转。
- **布线：** 自动布线只搜当前主视口的坐标范围，超界会拒绝；隐藏电源脚即使 getter 能读到坐标，也未必是图上可接的脚。
- **并发：** 一次只管理一个自启的 PDS 和目录分支；没有多用户并发、冲突合并、事务回滚或自动重试。

### 还没做

- **删除：** DOT、复合时钟接法、T 分支导线没有单条删除；复制、粘贴、选择和撤销/重做也没做。Proteus 本身能删，是这份工具没有封装。
- **编辑：** 不能改现有元件的值、属性或标注（只能隐藏 VALUE）；没有通用属性编辑器。旋转只有未接线元件的 90°右转，已接线对象和 DCLOCK/TERMINAL 不能通用移动或旋转。
- **图纸功能：** 没有自动摆位、网表生成或导入、BOM、ERC、总线、跨页/层次图、子电路、端口映射、跨工程引用、仿真控制、逻辑验证、固件/器件模型配置；虚拟仪器只验证了 `$IOSCILLOSCOPE` 的对象创建、接线和保存重开，不含波形读取或仪器参数编辑。
- **其它：** 不支持 DCLOCK 以外的 GENERATOR 类型；没有跨版本自动适配、失败自动恢复、回滚或重试。

工具读回成功只说明接口和几何状态对上了，不表示电路逻辑正确。底层 C 源码里保留的早期实验命令也不等于公开功能。

## 使用前必须准备

1. **同版本的授权 Proteus。** 实际验证为 Windows 11 上的 Proteus 8.15 SP1，`PDS.EXE` 文件版本 8.15.34318，SHA-256：
   `6f0753782f9ee29b38f456e78e24ecc413f3d57d2ceece7456e5ad115a0f5b17`。
   客户端默认路径是 `C:\Program Files (x86)\Labcenter Electronics\Proteus 8 Professional\BIN\PDS.EXE`；安装位置不同时，在自己的副本里调整 `native_v86/exp3_native_client_v86.py` 的 `PDS_EXE`。
2. **自行构建 32 位原生控制器。** 本仓库不传 DLL 或 EXE。作者环境使用 TDM-GCC 9.2.0 构建 32 位产物；需生成 `native_v86/exp3_native_ctl_v86.dll` 和 `native_v86/exp3_addr32.exe`。`schematicflow.py` 固定了 v86 客户端和 DLL 的 SHA-256，DLL 期望值是 `7faa779880bc01a5ce2b2f8724e2d43cb2f18eb960ec6d82b27f87edb90def29`。重新编译通常会得到不同哈希：只有在核对源码与产物后，才在自己的私有副本中更新此门禁；不要从不明来源下载同名 DLL。
3. **准备基线工程文件。** 仓库不附带 `.pdsprj`。在 `toolkit/baselines/` 放置：
   - `blank815.pdsprj`：SHA-256 `6b260cdeeeda00cdb17099fc2924365f4fd0224cc2447a0eb98c5e2669109aa0`（`new()` 使用的普通空白图）；
   - `dclock_named.pdsprj`（可选）：SHA-256 `bcee3ed8cc9c42bc01cd89e0737453c0f47b6ebc8dc20a61f89400ecbbbc161d`（含已在 8.15 SP1 命名并验证的 DCLOCK，只供旧命名基线兼容入口）。

   也可设置 `PROTEUS815_BASELINES` 指向另一个目录。基线中的名称与哈希不能随便用其他版本或自制文件替换。
4. **Python 3.14.2 64 位，只用标准库。** 从 `toolkit/` 目录运行，使同目录模块可被导入。数据库默认写到 `toolkit/schematic_catalog.sqlite3`。

> 当前包是源码快照：缺少上面的 DLL/EXE 与基线时，`import schematicflow` 或创建工程会拒绝运行，这是有意的门禁，不是已静默忽略的错误。

## 最小示例

```python
from pathlib import Path
import schematic as unified

K = 254000
run_dir = Path("runs").resolve() / "demo_create"

with unified.SchematicTool.new(run_dir) as tool:
    u1 = tool.add_component("U1:A", "74LS04", x=-10 * K, y=0)
    p1 = tool.add_component("P1", "LOGICPROBE", x=-2 * K, y=0)
    tool.save_copy(run_dir / "parts.pdsprj")

next_dir = run_dir.parent / "demo_wired"
with unified.SchematicTool.open(run_dir / "parts.pdsprj", next_dir) as tool:
    tool.connect(u1.component_id + ":A", "P1:D0", net="N_A")
    tool.verify()
    tool.save_copy(next_dir / "wired.pdsprj")
```

`run_dir` 必须不存在；接口和错误状态以 [`docs/SCHEMATIC_API.md`](docs/SCHEMATIC_API.md) 为准。

## 受控调用的硬规则

- 只操作**自己启动并记录 PID** 的 PDS；不要挂到别人的或正在编辑未保存内容的进程。
- 从已批准基线或保存件的新副本开始；输出只写到尚不存在的 `.pdsprj`。
- 写前先核对对象类型、虚表、端点/范围、真实符号外廓和账本计数。隐藏电源脚元数据不代表图上画出了可接的脚。
- 一次写操作只发一次。结果不明、读回不符或超时都停下保留回执，不自动重放。
- 需要确认持久化时，先保存新文件，再由全新进程重开读回；同进程缓存不是持久化证据。
- DCLOCK 写入后按接口要求重新打开再验证；它不能当普通双端元件用，具体接点见 [API 文档](docs/SCHEMATIC_API.md)。

## 交付与运行限制

- 本发布不附 Proteus、Ghidra、REA 等软件，也不附编译后的 DLL/EXE 或 `.pdsprj` 基线；不能当成开箱即用安装包。
- 不包含测试套件、测试回执、截图、课程报告或交接进度记录。接口保证来自实现里的前置/后置校验和作者环境的真实回归；换版本或重新编译后不能直接沿用结论。
- 旧版专用 DCLOCK 接口、旧版本实验和未纳入统一入口的命令都不在本包中；只保留统一 `SchematicTool` 及其 v86 后端。
