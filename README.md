# Proteus 8.15 SP1 原生自动化

**面向 Proteus 原理图的原生接口工具包，以及对应的底层函数分析。**

> **版本锁定：** Labcenter Proteus 8.15 SP1，Windows 桌面版。已验证的 `PDS.EXE` 文件版本为 **8.15.34318**，SHA-256 为 `6f0753782f9ee29b38f456e78e24ecc413f3d57d2ceece7456e5ad115a0f5b17`。对象布局、虚表、函数地址和校验值均针对这一个构建；不是通用的 Proteus 8.x API。

本仓库分为两条互不依赖的交付线：

| 目录 | 内容 | 什么时候需要 |
|---|---|---|
| [`toolkit/`](toolkit/README.md) | 可调用的 Python 包装层、SQLite 目录、正交布线器、32 位 C 控制器源码和公开 API 说明 | **只想调用工具时，只看这里。** |
| [`reverse-analysis/`](reverse-analysis/README.md) | Proteus 8.15 SP1 的对象模型、虚表、槽位、导出函数、调用链和命令表分析 | 需要理解、移植或复核底层实现时再看，调用工具不需要先读。 |

## 8.15 版适用软件

| 组件 | 版本 | 在本工作中怎么用 |
|---|---|---|
| Labcenter Proteus | **8.15 SP1**，`PDS.EXE` **8.15.34318** | 被自动化的目标；仅支持此构建 |
| Windows | Windows 11 x64，build 26300 | 实际验证环境 |
| Python | 3.14.2，64 位 | 运行工具包装层和 `ctypes` 传输层；只用标准库 |
| TDM-GCC | 9.2.0 | 编译 32 位原生控制器与 32 位地址辅助程序 |
| REA（`rea-agents`） | 7.1.0（MIT，`morluto/rea`） | 静态逆向、反编译与交叉引用，不是运行时依赖 |
| Node.js | 24.22.1 | 运行 REA；不是工具包的运行时依赖 |
| Ghidra | 12.2 PUBLIC | REA 使用的反编译后端；不是运行时依赖 |

只在这组版本上验证。换到其他 Proteus 补丁版或其他 Windows 环境，必须重新定位并实测，不能直接沿用地址或假定行为一致。

## 不包含什么

- 不包含 Proteus、REA、Ghidra、Node.js、Python、TDM-GCC 或其他软件安装包。
- 不包含编译得到的 DLL、EXE，也不包含 `.pdsprj` 基线、测试套件、测试回执、截图、课程报告、交接记录或阶段进度记录。
- 不包含账号、邮箱、个人姓名、学号、本机用户名、主机名、本地绝对路径、token、API key 或 AI API 配置。

因此这是一个**源码与方法发布**，不是一键安装包。代码里保留了作者环境构建产物的 SHA-256 门禁；没有对应 DLL 时，导入 `schematicflow` 会明确失败，不会静默降级。

## 工作流程

这套工作按“先证明接口，再封装调用，最后发布源码”的顺序完成。

1. **锁定对象与证据边界。** 固定 Proteus 版本和 `PDS.EXE` 哈希，只在自己的测试进程和工程副本上工作。把静态结论、运行时读回和尚未验证的猜测分开。
2. **静态定位入口。** 用 REA 7.1.0 + Ghidra 12.2 分析导出表、RTTI、字符串引用和虚拟调用。先追到真实的调用者、目标对象和虚表槽，不把“找到某个内部函数”直接当成可安全调用的接口。
3. **用最小动态实验确认。** 为一项能力增加一个单独命名的控制器命令，保留旧版本；核对模块基址、虚表、对象类型、参数 ABI 和前置计数。失败只保留回执，不自动重试或换捷径。
4. **只在自有进程里调用原生能力。** Python 启动自己的 `PDS.EXE`，把请求送进目标进程；32 位 DLL 的 worker 把真正调用转到 PDS 的 GUI 线程。创建、连线、保存都由 Proteus 自己的对象方法完成，不手改 `.pdsprj` 归档，也不伪造内存对象。
5. **做一次受控写并读回。** 写前检查类型、几何、端点和账本；一次请求只发一次原生的创建、布线或另存调用，立即保存原始结果。写后按对象类型重新读取；需要持久化结论时，由**全新进程**打开保存件再核对。
6. **封装成 `SchematicTool`。** 把已验证的底层命令收进 Python 层：按类别分派 COMPONENT、ACTIVE、DCLOCK、TERMINAL、DOT、WIRE，维护稳定 ID、引脚、几何和布线账本；布线先离线规划，再做真实外廓与重叠检查。
7. **只发布可读源码和稳定结论。** 留下接口表、核心源码和底层分析；去掉软件、二进制、实验中的临时计划和含个人信息的材料。

更细的调用流程见 [`toolkit/README.md`](toolkit/README.md)，底层依据见 [`reverse-analysis/NATIVE_INTERFACES.md`](reverse-analysis/NATIVE_INTERFACES.md)。

## 一条调用链

```text
SchematicTool (toolkit/schematic.py)
  -> SchematicProject / SchematicSession (schematicflow.py)
  -> typed inventory, native wire plan, SQLite catalog
  -> exp3_native_client_v84.py  [Windows / ctypes / request and readback]
  -> exp3_native_ctl_v84.dll   [32-bit, single exported entry Exp3NativeRun]
  -> PDS GUI thread            [subclassed window + registered message]
  -> Proteus native object / virtual slot / project save
```

底层控制器中保留的是逐个验证过的命令，不是对所有操作开放的通配接口。公开包装层只使用其中有读回、哈希和状态守卫的部分。

## 许可与署名

- 本仓库原创代码与文档采用 [MIT License](LICENSE)。
- 逆向研究使用了 **REA 7.1.0**（Copyright © 2026 morluto，MIT）和 **Ghidra 12.2**（Apache-2.0）；详见 [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md)。
- Proteus 是 Labcenter Electronics 的专有软件和商标，本项目与其无隶属或背书关系，也不分发其软件。
