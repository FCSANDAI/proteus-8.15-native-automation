# 工具包：Proteus 8.15 SP1 `SchematicTool`

这里只是调用工具需要的内容。底层逆向笔记在仓库另一目录 `reverse-analysis/`，**运行时不必读，也不需要复制到工具包中**。

## 文件

| 文件 | 角色 |
|---|---|
| `schematic.py` | 唯一公开入口 `SchematicTool` |
| `schematicflow.py` | 原生会话、项目生命周期、受控写与读回 |
| `schematicmodel.py` | 将原生读回投影为有类别的对象、引脚、范围和接线拓扑 |
| `schematicdb.py` | SQLite 目录：稳定 ID、名称、几何、文件绑定与线账本；原生读回仍是最终依据 |
| `schematicwire.py` | 按类别分派的布线、端点方向、从已有网分接、写后核对 |
| `router_core.py` | 只读的正交 A* 布线规划；避开符号外廓，禁止线重叠 |
| `native_v84/exp3_native_client_v84.py` | Windows/ctypes 驱动：版本检查、请求发送、原始回执 |
| `native_v84/exp3_native_ctl_v84.c` | 32 位原生控制器源码；在 PDS 内执行，并把调用排到 GUI 线程 |
| `native_v84/exp3_addr32.c` | 32 位地址辅助程序源码：给出目标进程兼容的 Win32 函数地址 |
| [`docs/SCHEMATIC_API.md`](docs/SCHEMATIC_API.md) | 对外方法、前置条件、结果和已知边界 |

## 架构与调用流程

```text
SchematicTool（公开 API）
   ├─ SchematicProject：自有 PDS 进程、基线副本、生命周期、保存/重开
   ├─ SchematicSession：发送原生请求、保存回执、桥接布线层
   │    ├─ schematicmodel：按运行时类别读取/分派对象与引脚
   │    ├─ schematicwire：端点/外廓/拓扑检查、受控写
   │    │    └─ router_core：只读正交 A* 路径规划
   │    └─ 每步原始回执 + 线/端子账本
   ├─ SchematicCatalog（schematicdb）：SQLite 稳定 ID、几何、分支
   └─ exp3_native_client_v84.py：Win32/ctypes 传输、检查、等待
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

状态只描述本仓库 8.15 SP1 的实现，不代表 Proteus 或 Labcenter 官方能力。表中“已实现”是作者环境对相应接口做过读回、保存/重开或最小动态验证的范围。

### 已实现

- **工程生命周期：** 从哈希锁定的空白基线创建自有工作副本；从保存件开独立分支；关闭工具时只结束自己启动的 PDS；另存到不存在的新路径。
- **读回和目录：** 按类别识别 COMPONENT、ACTIVE、DCLOCK、TERMINAL、DOT、WIRE；读取位号、引脚、CTS、包围盒、挂接和线；SQLite 保存稳定 ID、名称、几何版本、文件绑定与接线账本。
- **普通/有源元件：** `add_component` 调用一次原生创建，读回类别/引脚/范围；隐藏 VALUE；对未接线对象做原生 90° 右转与平移；已知 ACTIVE 前缀可持久化。
- **端子：** `add_terminal` 支持 `DEFAULT`、`INPUT`、`OUTPUT`、`BIDIR`、`POWER`、`GROUND`、`CHASSIS`、`RETURN`、`DYNAMIC`、`BUS`、`TESTPOINT`、`NC` 这些已核对类型，读取范围和连接点。
- **普通接线：** 连接两个空闲可见脚；支持自动正交路径或传入显式路径；从已有网自动分接或指定旧线/锚点的 T 分支；写后核对 WIRE、DOT、owners、引脚挂接与账本。
- **DCLOCK 的受限处理：** 从经核验的命名基线打开；登记已验证的 `P0` 和范围；支持 DCLOCK 复合接线形状（DCLOCK—DOT—目标，两条 WIRE）。
- **一致性检查：** `verify()` 对账对象类别、原生数量、连接点和账本；错误分为 precondition、transport、native、verification 阶段；一次写失败不重试。

### 有限支持

- **版本：** 只针对 Proteus 8.15 SP1（`PDS.EXE` 8.15.34318）。换补丁版或模块布局后必须重新定位并验证。
- **基线与原生创建：** DCLOCK 不能由公开接口从零创建，必须提供已验证的命名基线；`SchematicTool.new()` 产生的普通空白基线不含 DCLOCK。任意库器件、子电路或参考设计的创建/命名不保证适用。
- **命名：** 位号/名称必须是唯一、可打印 ASCII；`RES`、`LOGICSTATE`、`LOGICPROBE` 受原生持久顺序编号约束，未普遍验证的 ACTIVE 类器件不要假定重开后能保持任意位号。
- **几何操作：** 旋转仅 90° 右转且只对未接管引脚的 COMPONENT/ACTIVE；平移仅对未接线 COMPONENT/ACTIVE，坐标须落在原生网格。已接线对象、DCLOCK、TERMINAL 不支持通用移动/旋转。
- **布线范围：** 自动路由在 `router_core.py` 的主视口坐标限界内搜索；超界拒绝。隐藏电源脚即使 getter 有坐标，也不一定是图上可接的可见脚。
- **DCLOCK 形状：** 只认已证实的 `P0`、范围和复合接线形状；通用引脚标签 getter 不能当真实脚名，另一槽必须保持 0。
- **并发和恢复：** 一次只管理自有上下文中的 PDS 和目录分支；没有多用户并发、冲突合并、自动恢复或自动重试机制。

### 未实现 / 不提供

- 删除元件、端子、导线、DOT；通用的复制、粘贴、选择、撤销/重做。
- 通用修改现有元件的值、属性、标注文本；除隐藏 VALUE 外的通用标签/属性编辑器。
- 任意角度旋转、已接线对象的移动，以及 DCLOCK/TERMINAL 的通用几何变换。
- 元件自动布局/摆位、自动网表生成、从网表导入原理图。
- 总线、跨页/层次化原理图、子电路、端口映射和跨工程引用。
- 网表/物料清单（BOM）导出、电气规则检查（ERC）、仿真控制、逻辑验证、固件或器件模型配置。
- DCLOCK 的原生创建、其他 GENERATOR 类型、任意虚拟仪器的操作。
- 跨 Proteus 版本的自动发现或适配、失败自动恢复、回滚事务或重试。

因此，这个工具包是**受控的原理图编辑与接线层**，不是完整 EDA 流程，也不负责判断电路逻辑正确性。工具读回成功只表示接口和几何状态成立，不等于电路功能验收。底层 C 源码中保留的早期实验命令同样不等于公开支持。

## 使用前必须准备

1. **同版本的授权 Proteus。** 实际验证为 Windows 11 上的 Proteus 8.15 SP1，`PDS.EXE` 文件版本 8.15.34318，SHA-256：
   `6f0753782f9ee29b38f456e78e24ecc413f3d57d2ceece7456e5ad115a0f5b17`。
   客户端默认路径是 `C:\Program Files (x86)\Labcenter Electronics\Proteus 8 Professional\BIN\PDS.EXE`；安装位置不同时，在自己的副本里调整 `native_v84/exp3_native_client_v84.py` 的 `PDS_EXE`。
2. **自行构建 32 位原生控制器。** 本仓库不传 DLL 或 EXE。作者环境使用 TDM-GCC 9.2.0 构建 32 位产物；需生成 `native_v84/exp3_native_ctl_v84.dll` 和 `native_v84/exp3_addr32.exe`。`schematicflow.py` 固定了 v84 客户端和 DLL 的 SHA-256，其中一个期望值是 `7e9e82fee698b9682fae0dad37e297393113a0039b24c7982dd8844eee2a6248`。重新编译通常会得到不同哈希：只有在核对源码与产物后，才在自己的私有副本中更新此门禁；不要从不明来源下载同名 DLL。
3. **准备基线工程文件。** 仓库不附带 `.pdsprj`。在 `toolkit/baselines/` 放置：
   - `fresh_blank.pdsprj`：SHA-256 `6ff1455724ab3f27edd63331191e0234cd04318d42f24ce7547d1bc4408577e0`（普通空白图）；
   - `dclock_named.pdsprj`：SHA-256 `bcee3ed8cc9c42bc01cd89e0737453c0f47b6ebc8dc20a61f89400ecbbbc161d`（含已在 8.15 SP1 命名并验证的 DCLOCK）。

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
- DCLOCK 写入后按接口要求重新打开再验证；DCLOCK 只支持已证实的 `P0`、范围和复合接线形状。

## 交付与运行限制

- 本发布不附 Proteus、Ghidra、REA 等软件，也不附编译后的 DLL/EXE 或 `.pdsprj` 基线；不能当成开箱即用安装包。
- 不包含测试套件、测试回执、截图、课程报告或交接进度记录。接口保证来自实现里的前置/后置校验和作者环境的真实回归；换版本或重新编译后不能直接沿用结论。
- 旧 v82 专用 DCLOCK 接口、旧版本实验和未纳入统一入口的命令都不在本包中；只保留统一 `SchematicTool` 及其 v84 后端。
