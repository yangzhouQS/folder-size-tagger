# folder-size-tagger 实施计划

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**目标：** 交付 `folder-size-tagger.exe`：批量选择文件夹 → 统计大小 → 预览新名字 → 把 `-大小` 追加到文件夹名，可撤销。

**架构：** 核心层（path / scan / format / rename / journal / config / item）不依赖界面，可单测、可被无头 CLI 复用；界面层（gui / views / actions / worker）只通过 `WM_APP_WORK` 消息驱动，工作线程不碰控件。

**技术栈：** C17 + Win32 SDK，MinGW-w64 gcc 8.1（`-municode -mwindows -O2 -Wall -Wextra -static`），windres，零第三方依赖。

**设计依据：** `docs/2026-12-05-181426-C语言文件夹大小批量标注工具-可行性与设计文档.md`（决策点 D1–D8 全部按默认值）。

**项目目录：** `zcode-demo/folder-size-tagger/`

**说明：** 本计划给出任务拆分、文件职责、接口契约、测试用例与验证命令；完整源码直接落在项目目录中（随实现逐步编译验证），不在计划里重复贴全量代码。

---

## 文件结构

| 文件 | 职责 |
|---|---|
| `src/common.h` | 统一编译环境（UNICODE / WIN32_LEAN_AND_MEAN / _WIN32_WINNT） |
| `src/wstr.h` | 宽字符基础操作：定长复制/追加、ASCII 不区分大小写比较 |
| `src/path.c/.h` | 规范化、`\\?\` 扩展前缀、拆分、系统目录判定、一级子目录枚举 |
| `src/scan.c/.h` | 目录大小递归统计（显式栈、不跟随重解析点、可取消、进度回调） |
| `src/format.c/.h` | 大小格式化（整数运算）、后缀模板渲染、旧后缀识别与剥离 |
| `src/rename.c/.h` | 目录改名与错误归类 |
| `src/journal.c/.h` | 操作日志（UTF-8 BOM、制表符分隔）与读取 |
| `src/config.c/.h` | INI 配置 → 全局 `g_set` |
| `src/item.c/.h` | 数据模型 `FolderItem` 与单文件夹流程：Probe / Evaluate / Apply / Strip |
| `src/cli.c/.h` | 无头模式：`/list` `/apply` `/undo` `/strip`，UTF-8 JSON |
| `src/resource.h` | 控件 / 菜单 / 消息 ID |
| `src/app.h` | 全局 `App g_app`、`AppScale()` |
| `src/worker.c/.h` | 后台线程与 `WorkMsg` 消息协议 |
| `src/gui.c/.h` | 窗口外壳：控件、布局、DPI、菜单、拖拽、消息路由 |
| `src/views.c/.h` | 列表列、行文本、勾选规则、状态栏、按钮可用性 |
| `src/actions.c/.h` | 用户动作：选文件夹、导入子文件夹、统计、执行、撤销、去掉后缀、发送到 |
| `src/main.c` | 入口：CLI 分发、单实例参数转交、COM、消息循环 |
| `tests/test_core.c` | 核心层 assert 单测（夹具目录自动生成） |
| `tests/cli-test.ps1` | CLI 端到端：夹具 + `/list` `/apply` `/undo` 断言 |
| `res/` | `app.rc`、`manifest.xml`、`make-icon.ps1`、`app.ico` |
| `build.bat` / `Makefile` | 构建与测试入口 |
| `README.md` / `AGENTS.md` / `DESIGN.md` | 使用说明 / 开发指南 / 落地设计 |

---

## Task 1：工程骨架与构建脚本

**Files:** `build.bat`、`Makefile`、`res/app.rc`、`res/manifest.xml`、`res/make-icon.ps1`、`src/common.h`、`src/resource.h`

- [x] **Step 1** 写入构建脚本（纯 ASCII + CRLF）与资源脚本；manifest 不含 `<compatibility>` 段
- [x] **Step 2** 生成图标：`powershell -NoProfile -ExecutionPolicy Bypass -File res\make-icon.ps1`
- [x] **Step 3** 验证：`mingw32-make` 可产出 `build\folder-size-tagger.exe`（界面层完成后）

## Task 2：路径工具 path

**接口：** `PathNormalize` / `PathExtend` / `PathExtendJoin` / `PathStripPrefix` / `PathSplitLeaf` / `PathIsRoot` / `PathIsSystemDir` / `PathDepth` / `PathListChildren` / `PathFreeList`

- [x] **Step 1** 写失败测试（`tests/test_core.c` 的 Path 段）：`C:/Windows/../` → `C:\`；根目录判定；UNC 扩展前缀；拆分叶子名
- [x] **Step 2** 运行 `mingw32-make test` → 预期 FAIL（链接错误：未定义引用）
- [x] **Step 3** 实现 `path.c`
- [x] **Step 4** 运行 `mingw32-make test` → 预期 PASS

## Task 3：大小格式化与后缀 format

- [x] **Step 1** 写失败测试：边界表 `0→0M`、`1B→0.000001M`、`11570→0.01M`、`104858→0.1M`、`933000000→889.7M`、`1GiB−1→1023.9M`、`1GiB→1.0G`、`17795382272→16.5G`；四舍五入 `933000000→889.8M`；剥离 `…-16.5G`/`…【3.2M】`，不剥离 `…-4K`/`…v2.0`；末尾零宽字符清理；幂等
- [x] **Step 2** 运行测试 → FAIL
- [x] **Step 3** 实现 `format.c`
- [x] **Step 4** 运行测试 → PASS

## Task 4：目录统计 scan

- [x] **Step 1** 写失败测试：固定目录树字节数 / 文件数 / 子目录数；隐藏文件计入；`.baiduyun.downloading` 计入 partial；目录联接不入钻且不死循环；取消返回 `ERROR_CANCELLED`；超长路径（> 300 字符）可统计
- [x] **Step 2** 运行测试 → FAIL
- [x] **Step 3** 实现 `scan.c`（显式栈 + 单缓冲水位线）
- [x] **Step 4** 运行测试 → PASS

## Task 5：改名与日志 rename / journal

- [x] **Step 1** 写失败测试：改名成功；目标重名报错；新名超 255 报错；内部文件被占用时失败、释放后成功；日志写入后可读回且字段一致
- [x] **Step 2** 运行测试 → FAIL
- [x] **Step 3** 实现 `rename.c`、`journal.c`
- [x] **Step 4** 运行测试 → PASS

## Task 6：配置与流程 config / item

- [x] **Step 1** 写失败测试：`ItemProbe` 对目录/文件/不存在路径的返回值；`ItemEvaluate` 生成正确的 `newName` 与状态；`ItemApply` 后 `path` 更新、磁盘上名字已变；再次 Evaluate 为 `UNCHANGED`
- [x] **Step 2** 运行测试 → FAIL
- [x] **Step 3** 实现 `config.c`、`item.c`
- [x] **Step 4** 运行测试 → PASS

## Task 7：无头 CLI

- [x] **Step 1** 实现 `cli.c`：`/list`（JSON 预览）、`/apply [/y]`、`/undo [日志]`、`/strip`、`/parent`
- [x] **Step 2** 写 `tests/cli-test.ps1`（ASCII + CRLF）：生成夹具 → `/list` JSON 可解析且字节一致 → `/apply /y` 改名成功 → 再次 `/apply` 幂等 → `/undo` 恢复
- [x] **Step 3** 运行 `powershell -NoProfile -ExecutionPolicy Bypass -File tests\cli-test.ps1` → PASS

## Task 8：界面层 gui / views / actions / worker / main

- [x] **Step 1** `resource.h`、`app.h`、`worker.c`（线程 + `WorkMsg`：`index>=0` 单项结果、`-2` 进度、`-1` 批次结束）
- [x] **Step 2** `views.c`：列定义（序号/状态/大小/文件数/文件夹/新名称）、`LVN_GETDISPINFO` 取文本、勾选规则（系统目录/不存在/无需修改不可勾选；下载中/刚改动可强制勾选）、状态栏两部分、按钮可用性
- [x] **Step 3** `actions.c`：多选文件夹对话框（`IFileOpenDialog`，纯 C `lpVtbl`）、导入子文件夹、添加路径去重、开始统计、执行（二次确认 + 先开日志再改名）、撤销、去掉后缀、取消、右键菜单、添加到"发送到"
- [x] **Step 4** `gui.c`：控件创建、布局、字体、DPI、菜单栏、拖拽（`WM_DROPFILES`）、`WM_COPYDATA` 参数转交、关闭时取消并等待线程
- [x] **Step 5** `main.c`：CLI 分发 → 配置 → COM → 单实例（已存在则转交参数并退出）→ 创建窗口 → 消息循环
- [x] **Step 6** 构建通过（`-Wall -Wextra` 无警告）；启动不崩溃；命令行传路径可自动入列并统计

## Task 9：文档

- [x] `README.md`（用法、规则、安全说明）、`AGENTS.md`（模块职责、硬性约定、测试纪律）、`DESIGN.md`（落地设计与设计文档的差异）

---

## 验证命令

```bat
cd folder-size-tagger
mingw32-make test          :: 核心层单测，输出 PASS/FAIL 计数，期望 FAIL=0
mingw32-make               :: 产出 build\folder-size-tagger.exe
powershell -NoProfile -ExecutionPolicy Bypass -File tests\cli-test.ps1
```

## 自检清单

- 设计文档 §2.3 的 FR-101～FR-306（P0/P1）均有对应实现；P2 项（排序、深色主题、多级子文件夹、占用空间口径、NTFS 极速）不做。
- 格式规则与设计文档 §6.3、附录 B 一致。
- 安全护栏与 §8 一致：系统目录硬拦截；下载中 / 刚改动默认跳过且可强制；日志不可用则拒绝改名。

---

## 实施结果（2026-12-05）

全部任务完成，Task 1–9 均已验证。

| 验证项 | 结果 |
|---|---|
| 构建 | `build.bat` / `mingw32-make` 均通过，`-Wall -Wextra` 无警告；exe 约 240KB |
| 核心层单测 `mingw32-make test` | PASS=155 FAIL=0 |
| 命令行端到端 `mingw32-make cli-test` | PASS=29 FAIL=0 |
| 界面冒烟 | 带路径启动自动入列统计；第二实例经 `WM_COPYDATA` 转交路径后退出；`WM_COMMAND` 触发执行后两个文件夹均改名、日志落盘、进程稳定 |

实施中修复的缺陷（均已补回归断言）：

| 缺陷 | 现象 | 修复 |
|---|---|---|
| `ScanSize` 路径长度未按扩展前缀更新 | 所有扫描返回 123 / 3 | 转成 `\\?\` 后重新取 `len` |
| `FormatMakeNewName` 把"无旧后缀"当失败 | 无后缀的名字生成不了新名 | 只看剥离结果是否为空 |
| `ScanHasPartialExt` 扩展名未结尾 | 临时文件检测失效 | 补 `ext[n] = 0` |
| 取消检查节流过稀 | 小目录取消不生效 | 逐条目检查取消 |
| JSON 输出拆散代理对 | emoji 名称输出乱码 | 代理对成对转 UTF-8 |
| 日志名同秒序号字典序错误 | "最近一份日志"取错，撤销失败 | 文件名固定 `yyyymmdd-hhmmss-NNN.log` |
| `WM_COPYDATA` 分配漏乘 `sizeof(WCHAR)` | 堆损坏 0xC0000374，第二实例转交后主进程退出 | 修正分配大小 |
| `Makefile` 依赖 cmd 语法 | sh 在 PATH 时 `clean` 失败 | 固定 `SHELL = cmd.exe` |

与设计文档的差异、模块职责与设计不变量见项目内 `DESIGN.md` 与 `AGENTS.md`。

代码已推送：`https://github.com/yangzhouQS/folder-size-tagger`（分支 `main`，提交 `7165fdf`）。

## 后续调整（2026-12-05 晚）

- **界面**：列表末列「新名称」改为自动填充剩余宽度（`ViewsFitLastColumn`）。此前默认窗口宽度下该列会被截断，需要横向滚动才能看到。改后单测与命令行测试仍全部通过。
- **文档**：新增 3 张界面截图（`docs/images/`）与截图脚本 `docs/make-screenshots.ps1`；重写 `README.md`、`AGENTS.md`、`DESIGN.md`，介绍中配截图说明。
