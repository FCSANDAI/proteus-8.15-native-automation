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

## 能做什么

- 从已验证的空白基线复制出新工程；从保存件开出独立分支。
- 创建元件/器件并读回类别、位号、引脚、CTS 和几何；创建带类型的电源、地等端子。
- 隐藏 VALUE、对未接线元件做原生 90° 旋转、对未接线元件平移。
- 连接两个空闲可见脚；自动避开外廓；从已有线做显式锚点的 T 分支。
- 处理经单独验证的 DCLOCK：只登记 `P0` 这个可用连接点，不把它当作普通双端元件。
- 核对端子、WIRE、DOT 和引脚挂接；另存到不存在的新路径，再由全新进程重开确认。

它不负责设计电路，也不代替仿真器来判断逻辑正误。工具读回成功只表示接口和几何状态成立，不等于电路功能验收。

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

## 已知边界

- 仅针对 8.15 SP1 的上述 `PDS.EXE`；不是跨版本自动适配器。
- 移动与旋转只支持未接管引脚的 COMPONENT/ACTIVE；DCLOCK、TERMINAL 和已接线对象不在该范围。
- 自动布线在当前主视口坐标限界内工作，超界会拒绝；外部文档或跨页连接未覆盖。
- 不包含 DCLOCK 原生创建入口；DCLOCK 从已验证的命名基线开始。旧 v82 专用接口、旧版本实验和未纳入统一入口的命令都不在本包中。
- 不包含测试套件或运行回执。接口保证来自实现里的前置/后置校验和作者环境的真实回归；换版本或重新编译后不能直接沿用结论。

