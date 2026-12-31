# Proteus 8.15 SP1：原生对象与底层接口地图

> **适用构建：** Windows 上的 Labcenter Proteus 8.15 SP1，`PDS.EXE` 文件版本 8.15.34318。下面所有地址都是该构建中对应 PE 模块内的 **RVA**（相对模块基址的偏移），不是可跨版本复用的绝对地址。
>
> **阅读范围：** 本文说明工具包封装的底层对象和调用路径。单纯调用 `SchematicTool` 不需要阅读；移植、审计或继续逆向时使用。

## 1. 分析方法和证据等级

先用 REA 7.1.0 与 Ghidra 12.2 对安装目录中模块的只读副本做静态分析：导出表、RTTI、字符串/立即数交叉引用、反编译和反汇编。然后用独立的测试 PDS 进程验证候选调用：先检查模块哈希和已加载模块，再核对运行期虚表、对象类别、函数所在槽位、ABI 和读回结果。

这件事的顺序很重要：

- **找到函数 ≠ 找到可调用接口。** 内部构造函数或反编译出来的 helper 可能需要未公开的不变量、特定线程或已初始化的对象图。
- **导出函数也不等于任意进程都能调用。** 这里的方法依赖已加载并进入消息循环的 PDS 应用对象。
- 工具包只对外暴露经过保存、重开或原生读回验证的路径；本文件中的研究常量不能自动视为安全入口。

## 2. 工程对象和两个核心调用

已确认的工程对象链是：

```text
APPFRAME.DLL!getapplnprocess()  (RVA 0x1F870)
  -> APPLNPROCESS* app
APPLNPROCESS + 0x1AC0 -> PDSPROJECT* proj
PDSPROJECT + 0x644    -> 内嵌的 PROXYMODULE<IPDSPROJECT> 子对象
```

`proj + 0x644` 是内嵌代理子对象，不是独立指针。创建和保存以它为 `this`：

| 方法 | RVA | 调用约定/关键参数 | 已核实的语义 |
|---|---:|---|---|
| `PDSPROJECT::createdesignproject` | `0x17490` | `__thiscall`，3 个 `int` | `(1, 0, 0)` 只建立原理图域；内部调用 `init`、`opendesign(1)` 等 |
| `PDSPROJECT::save` | `0x17600` | `__thiscall`，`this = proj + 0x644`，`const char*` | 走项目归档保存，返回成功标志；调用方仍要核对文件确实生成 |

创建的 `init` 路径会重置工作区并清掉当前文档；因此只能对自己的空白测试进程调用，绝不能在用户正在编辑的 PDS 上尝试。新建与保存的最小动态验证从这里开始：调用真实应用对象并保存全新的 `.pdsprj`，而不是手写归档。

## 3. 对象类别与虚表

读回和调用前都先比较对象首 DWORD 所指向的 RVA；同类处理逻辑不能靠名称或图标猜测。

| 类别 | 8.15 SP1 虚表 RVA | 备注 |
|---|---:|---|
| `ISISAUTODRAW` | `0x9A478` | 创建和拉线的原生服务对象 |
| `COMPONENT` | `0xA0E74` | 普通原理图器件；带引脚、几何和标签 |
| `ACTIVE` | `0x99B04` | 有源/交互器件；`LOGICSTATE`、`LOGICPROBE` 的持久名称前缀不同 |
| `GENERATOR`（DCLOCK） | `0xA2AC0` | DCLOCK 的 type id 是 `0xBB`（187）；不等同于 ACTIVE 的 `CLOCK` |
| `TERMINAL` | `0xA11A0` | POWER、GROUND 等端子；有独立创建路径与清单读取 |
| `DOT` | `0xA1604` | WIRE owners 中扣掉已知对象后的连接节点 |
| `WIRE` | `0xA3BDC` | 独立列表中的线对象，不只是端点坐标 |
| `DEVICE` | `0x9B314` | 器件元数据/前缀等相关对象 |

此外，`ISIS` 的全局对象列表指针位于 RVA `0xD0628`。读取对象数量时需先看清原生清单的计数口径：某些列表含表头，不能把返回的 `object_count` 直接当作元件数。

## 4. 创建、变换和接线用到的槽位/方法

| 所属对象或模块 | 槽位/函数 | RVA | 用途 |
|---|---|---:|---|
| `ISISAUTODRAW` | vtable `+0x0C` | `0xBC00` | 创建一个库元件 |
| `ISISAUTODRAW` | vtable `+0x14` | `0xC120` | 按类型创建带名称的 TERMINAL |
| `ISISAUTODRAW` | vtable `+0x20` | `0x9BC0` | `drawWire`，由已连接的原生自动绘制对象执行一次接线 |
| `COMPONENT` | vtable `+0x1C` | `0x63F10` | 读取真实包围盒 |
| `COMPONENT` | vtable `+0x54` | `0x65D00` | 原生 map/平移旋转入口 |
| `GENERATOR` | vtable `+0x54` | `0x7BD70` | 生成器对象的 map 入口 |
| `PRIMS.DLL` | `LABEL::setvisible` | `0x59C0` | 隐藏/显示标签；工具只对已核对的 VALUE 调用 |
| `PRIMS.DLL` | `LABEL::ishidden` | `0x5B10` | 读回标签隐藏状态 |

元件引脚读取还依赖 `0x66190`（pin count）、`0x66480`（pin point）、`0x661B0`（pin label）等已确认函数。TERMINAL 走自己的 getter 组，不能用普通 COMPONENT 的 adapter；DCLOCK 也不能按双引脚器件处理。

所有写操作前，控制器会核对期待值是否与运行时 **ISIS 基址 + 上述 RVA** 一致，并检查目标对象属于相应类别。仅仅槽号相同而虚表不同的对象应拒绝。

## 5. 控制器命令（v86）

`toolkit/native_v86/exp3_native_ctl_v86.c` 是 32 位控制器，ABI 标识为 `0x3343587A`，只导出一个 `Exp3NativeRun` 入口。它用命令号分派到单独实现的读写流程。工具包装层主要使用：

| 命令 | C 常量 | 作用 |
|---:|---|---|
| 36 | `EXP3_CMD_G_INSPECT` | 只读快照：元件/引脚/几何、WIRE 列表、计数等 |
| 37 | `EXP3_CMD_G_CREATE_ONE` | 原生创建一个库元件并核对 pending/对象新增 |
| 38 | `EXP3_CMD_G_HIDE_LABEL_ONCE` | 核对目标后隐藏一个标签 |
| 39 | `EXP3_CMD_G_DRAW_ONCE` | 调用一次 `drawWire`，保留并核对 WIRE/DOT/owner 变化 |
| 40 | `EXP3_CMD_G_SAVE_COPY` | 通过原生 save 写到尚不存在的新文件 |
| 44 | `EXP3_CMD_T_CREATE_TYPED_ONCE` | 创建白名单中的 typed TERMINAL |
| 45 | `EXP3_CMD_T_INVENTORY_READONLY` | 端子专用只读清单 |
| 46 | `EXP3_CMD_G_ORIENT_ONCE` | 对未接管引脚的对象执行一次原生方向变换 |
| 50 | `EXP3_CMD_G_ADD_DEVICE_PREFIX_ONCE` | 给 ACTIVE 添加使其持久化名称所需的 `DEVICE/PREFIX` |
| 81 | `EXP3_CMD_GI_INSPECT_DCLOCK_READONLY` | DCLOCK 专用只读检查 |
| 82 | `EXP3_CMD_G_TRANSLATE_ONCE` | 原生平移并读回实际位移和角度变化 |
| 83 | `EXP3_CMD_GI_SET_DCLOCK_TEXT_ONCE` | 写入一个 DCLOCK 的持久激励文本并核对相邻字段未变 |
| 84 | `EXP3_CMD_G_REMOVE_ONCE` | 移除一个未接线对象或一条普通直连 WIRE，送回读计数 |

v85 在命令 70（创建 DCLOCK）与命令 81（读取 DCLOCK）上支持追加多个未命名对象并按对象列表序号读取。源码中还保留了编号更早的实验命令（例如 70–72 的生成器创建/命名研究和 80 的属性工具研究）。它们**没有全部进入统一公开接口**，不代表可无条件调用。

原始返回不是抽象结果对象：它保留状态码、进程状态、原生对象指针/虚表、坐标、计数和高位为有符号数的无符号字段。Python 层必须先检查状态和读回，再投影为类型对象；不能把一次 `save_result=1` 或一次 `drawWire` 返回值当作完整验收。

## 6. DCLOCK 的专门结论

- 8.15 SP1 中 DCLOCK 是 type `0xBB` 的 `GENERATOR`；它的公共引脚 getter 不能可靠给出连接脚名称。
- 只有槽 0 的连接点经过确认，映射为 `P0`；槽 1 必须保持 0，不能对外宣称有两个输出。
- `SchematicTool` 现在支持用 `add_dclock` 从零创建未命名 DCLOCK（不写 `NAME`），也可向已稳定的图追加多个；读取按对象列表序号进行，逻辑句柄为 `CLK1`、`CLK2`…，`valid=0` 的未命名对象与 `valid=1` 的命名对象都可读取。旧的已验证命名基线仍可打开兼容。界面刚新建的 DCLOCK 可能显示 `?`，这更像未设置 `NAME` 的占位，不能仅凭 `?` 判定创建失败。
- 2026-12-21 的 scratch 复核确认：从空白图原生创建未命名 DCLOCK，接上一个 `LOGICPROBE`，保存后由新进程重开（2 WIRE、1 DOT，连线仍有效）；经界面动画按钮启动后，探针以 0.25 秒间隔读到 0/1 交替。命名对照 `CLK1` 用同样方法也交替。因此 `?`/标签有效位 0 不表示 DCLOCK 不能输出时钟；后续 v85 的按序号读取与 v86 的激励文本写入已接入公开接口。
- DCLOCK 与探针的合法连接形状是 `DCLOCK ↔ 新 DOT ↔ 目标脚`，对应两条 WIRE，时钟侧可能是零长度短线。验收依据是原生 owner、槽和挂脚链，不是“每段都必须非零长度”。
- 同进程缓存或新创建后的临时几何不能替代保存并重开后的读回；DCLOCK 的缓存槽在重新打开前可能标记为 stale。

这些结论是针对 8.15 SP1 的实测与静态对照。其他版本或其他类型的 GENERATOR 必须重新核对 RTTI、虚表、type id 和连接槽。

## 7. 几何和拓扑判定

原生 getter 可以返回器件的引脚和包围盒，但“有引脚元数据”不等于图上画出了可接的脚：

- 一个器件的隐藏 VCC/GND 等数据可能也出现在引脚 getter 中；若符号并未画出该脚，按坐标拉线会留下孤立点或废线。
- 写线和放置元件前用当前工程真实 `box` 做外廓/间距检查，不能只按中心点或旧版模板。
- 原有 WIRE 可以十字相交，但不能作实长共线覆盖。显式 T 分支要从指定旧线的严格内部锚点开始，写后核对 owners/挂脚/账本。
- 端子有独立范围和自己的可创边界；自动布线的搜索主视口不是任意坐标都可用。

这些都是 `schematicwire.py`、`router_core.py` 和 `schematicflow.py` 中写前 guard 与写后读回的依据。

## 8. 线程和进程边界

工具只操作自己启动的 PDS：

1. Python 64 位进程用 `ctypes`/Win32 API 找到目标 PDS，比较分析版本的 `PDS.EXE` 哈希，并检查其加载模块。
2. 32 位 `exp3_addr32` 给出目标进程可用的 `LoadLibraryA`/`LoadLibraryW` 等地址；控制器 DLL 只在这个目标进程内加载。
3. `Exp3NativeRun` 的 worker 不直接碰 GUI。它临时子类化目标进程的顶层窗口，向该窗口投递注册消息，再把真正的调用放到 PDS GUI 线程；进入回调后先恢复原窗口过程。
4. 回执记录 `worker_tid`、`gui_tid`、`api_thread_tid`，驱动程序核对调用确实发生在 GUI 线程。

因此这里不是“任意注入并调用任意导出”：版本哈希、模块基址、虚表、对象数、前置状态、超时和目标文件存在性都是拒绝条件。失败不自动重试，不把本地校验失败误报为 Proteus 拒绝。

## 9. 换版本时从哪里重查

不能把 RVA 当成跨补丁版常量。对另一构建，至少重新确认：

1. `PDS.EXE` 和 `ISIS.DLL`/`APPFRAME.DLL` 等的版本、哈希与模块基址；
2. `getapplnprocess`、`PDSPROJECT` 代理和 `create/save` 导出或调用链是否仍在；
3. 各类对象的 RTTI、虚表 RVA、type id 和字段偏移；
4. 候选槽是否指向预期的函数 RVA，ABI（`thiscall` 的 `this` 与参数弹栈）是否一致；
5. 用只读清单确认新构建的计数口径，再对单个新工程副本做一次最小写、读回和全新进程重开。

只有第 5 步通过后，才应把该能力接入高层包装。静态反编译只能提供候选，不能替代这一顺序。
