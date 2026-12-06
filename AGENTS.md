# AGENTS.md — folder-size-tagger 开发指南（AI 助手 / 新成员必读）

## 项目是什么

纯 C（Win32 API）的 Windows 小工具：批量选择文件夹，统计每个目录的大小，把 `-大小` 追加到文件夹名后面，可撤销。
单文件 exe、零第三方依赖、免安装、不需要管理员权限。

![主界面](docs/images/main-window.png)

使用说明见 [README.md](README.md)，设计说明见 [DESIGN.md](DESIGN.md)，立项分析与实施记录在 [docs/](docs/)。

## 常用命令

| 操作 | 命令（在 `folder-size-tagger/` 目录下） |
|---|---|
| 构建 | `build.bat` 或 `mingw32-make`（构建前先退出运行中的实例） |
| 清理 | `mingw32-make clean` |
| 核心层单元测试 | `mingw32-make test` |
| 命令行端到端测试 | `mingw32-make cli-test`（需先构建） |
| 重新生成文档截图 | `powershell -NoProfile -ExecutionPolicy Bypass -File docs\make-screenshots.ps1` |
| 重新生成图标 | `powershell -NoProfile -ExecutionPolicy Bypass -File res\make-icon.ps1` |

构建产物：`build\folder-size-tagger.exe`，`-static` 无运行库依赖，可直接单文件分发。

## 架构（src/）

核心层：不依赖界面，可单测，可被命令行模式复用。

| 文件 | 职责 |
|---|---|
| `common.h` | UNICODE / WIN32_LEAN_AND_MEAN / _WIN32_WINNT、应用标题、`FST_CD_ADD_PATH` |
| `wstr.h` | 宽字符基础操作：`WcsCopy` / `WcsAppend`（定长安全）、ASCII 不区分大小写比较 |
| `path.c/.h` | 规范化（`PathNormalize`）、`\\?\` 扩展前缀（`PathExtend` / `PathExtendJoin`）、拆分、系统目录判定、一级子目录枚举 |
| `scan.c/.h` | 目录大小递归统计：显式栈、单缓冲拼路径、不跟随重解析点、可取消、进度回调 |
| `format.c/.h` | 大小格式化（全整数运算）、模板渲染、旧后缀识别与剥离 |
| `rename.c/.h` | 目录改名（`MoveFileExW`）与错误归类（短名 + 中文提示） |
| `journal.c/.h` | 操作日志（UTF-8 BOM、制表符分隔）、读取、按日志撤销 |
| `config.c/.h` | INI → 全局 `g_set`（exe 目录优先，`%APPDATA%` 回退） |
| `item.c/.h` | 数据模型 `FolderItem` / `ItemStatus`，以及单个文件夹的流程：`ItemProbe` → `ItemEvaluate` → `ItemApply` / `ItemStrip` |

界面层：

| 文件 | 职责 |
|---|---|
| `main.c` | 入口：命令行模式分发、COM、单实例（已存在则用 `WM_COPYDATA` 转交启动参数）、消息循环 |
| `app.h` | 全局 `App g_app`（控件句柄、`items` 列表、`busy`、`logPath`）+ `AppScale()`，**跨模块共享状态唯一入口** |
| `resource.h` | 控件 / 菜单 / 消息 ID |
| `gui.c/.h` | 窗口外壳：控件、布局、字体、DPI、菜单栏、拖拽、`WM_COPYDATA`、消息路由 |
| `views.c/.h` | 列表列与行文本（`LVN_GETDISPINFO`）、勾选规则、状态栏、按钮可用性 |
| `actions.c/.h` | 用户动作：选文件夹、导入子文件夹、统计、执行、撤销、去掉后缀、发送到 |
| `worker.c/.h` | 后台线程与 `WorkMsg` 消息协议（`WM_APP_WORK`） |
| `cli.c/.h` | 无头模式：`/list` `/apply` `/strip` `/undo`，UTF-8 JSON |

依赖方向：`gui / views / actions → item → scan / format / rename / journal → path`。
两处例外的反向引用都有明确用途：`views.c` 为了重新布局调用 `gui.h` 的 `GuiRelayout()`；`worker.c` 为了刷新按钮调用 `views.h` 的 `ViewsUpdateControls()`。

**模块规则**

- 新增纯数据逻辑 → 核心层对应模块；列表怎么显示 → views；用户操作 → actions；窗口、控件、消息路由 → gui。
- 控件句柄与列表数据一律走 `g_app`，禁止新增文件级 static 副本。
- 界面与命令行必须是同一套规则：任何会影响"大小文本、新名字、是否跳过"的改动只能写在核心层。

## 硬性约定（沿用 kill-process-type，全部踩过坑）

1. **`.bat` / `.ps1` / `.rc` 必须纯 ASCII + CRLF**：中文注释在 GBK 码页下会导致解析错乱。中文只能写在 `.c/.h/.md` 里；测试与截图脚本里的中文、emoji 名称用 `[char]` 码构造。
2. **`res/manifest.xml` 不得包含 `<compatibility>/<supportedOS>` 段**：本机 SxS 加载器会拒绝并报 side-by-side 错误。
3. **windres 用 Strawberry 2.42**：`C:\Strawberry\c\bin\windres.exe`（`build.bat` 已内置回退）。
4. **含中文的 UI 一律在 C 源码运行时构建**（`AppendMenuW`、`CreateWindowExW` 等），不要放 `.rc`。
5. **`WIN32_LEAN_AND_MEAN` 排除了 `shellapi.h`、`shlobj.h`、`ole2.h`**：用拖拽、`CommandLineToArgvW`、`SHGetFolderPathW` 需显式包含对应头文件；用 `CoInitializeEx` 需 `<objbase.h>`。
6. **COM 在纯 C 中统一走 `lpVtbl` 显式调用**，不依赖 `COBJMACROS` 便利宏；所需 CLSID / IID 通过 `actions.c` 顶部的 `#define INITGUID` 就地定义，不链接 `-luuid`。MinGW 的类型名是 `FILEOPENDIALOGOPTIONS`（没有下划线分隔）。
7. **所有文件 API 一律使用 `\\?\` 扩展长度路径**（经 `PathExtend` / `PathExtendJoin`）；`ShellExecuteW` 例外，用显示路径。改用扩展路径后要重新取长度（`ScanSize` 曾因沿用转换前的 `len` 而全部返回 123）。
8. 命名遵循项目规范：文件 kebab-case、变量 / 函数 camelCase、类型 PascalCase；用户可见字符串一律宽字符 `L""`。
9. 核心层不使用任何 `*printf`，数字手工拼接，不依赖 `%f`、`%llu`。
10. **禁止用 `Get-Content` / `Set-Content` 改写 `.c/.h`**：PS5.1 按 GBK 误读 UTF-8 源码会不可逆损坏中文。用编辑工具或 `[System.IO.File]::ReadAllText/WriteAllText`。
11. **禁止跨进程 `SendMessage` 携带指针参数的 `LVM_*` 消息**；自动化只发无指针消息（`PostMessage(hwnd, WM_COMMAND, 控件ID, 0)`）。
12. **分配宽字符缓冲别忘了 `* sizeof(WCHAR)`**：曾因 `malloc(n + 1)` 漏乘导致堆损坏，进程以 `0xC0000374` 退出。
13. **`Makefile` 固定 `SHELL = cmd.exe`**：PATH 里有 `sh.exe` 时，`if exist …`、`rmdir /s /q` 这类 cmd 语法会失败。
14. 构建 / 覆盖 exe 前必须退出正在运行的实例。

## 设计不变量（改动前先读）

- **工作线程规则**：`busy` 期间 UI 线程不得增删 `g_app.items`（`ActionsAddPaths` 直接拒绝并提示）；工作线程把结果写入对应项后用 `PostMessage(WM_APP_WORK)` 通知，行的重绘与状态栏只由 UI 线程更新。`WorkMsg.index`：`>= 0` 单项结果、`-2` 进度、`-1` 批次结束。
- **勾选规则**（`views.c` 集中执行）：`READY / READY_WARN / SKIP_PARTIAL / SKIP_RECENT` 可勾选；`SKIP_SYSTEM / MISSING / UNCHANGED / RENAMED / FAILED` 在 `LVN_ITEMCHANGING` 中拒绝。勾选 `SKIP_*` 行会经 `ItemForce` 转为 `READY_WARN` 并标注"已强制"。
- **执行顺序**：可执行行按路径深度从深到浅改名，先改内层，避免外层改名后内层路径失效。
- **没有日志不改名**：`JournalOpen` 失败时命令行与界面都拒绝执行。
- **后缀剥离**：只识别「当前模板的形式」与「`-数字单位`」；单位表默认 `G,M,GB,MB`，不含 K；分隔符不接受空格和下划线。剥离后名字为空时保留原名。追加前去掉末尾空白与零宽字符（U+200B–U+200D、U+FEFF）。
- **大小格式化**：全整数运算，默认截断；不足 0.1 个单位时逐位加精度直到非零（最多 `MaxDecimals` 位，默认 6），到顶仍为 0 按最小刻度显示。
- **日志文件名** `yyyymmdd-hhmmss-NNN.log`：同一秒内序号递增，字典序即时间序，`JournalLatest` 依赖这一点。
- **撤销**：`JournalUndo` 逆序处理 `OK` 与 `UNDO` 记录，新路径还在且旧路径空缺才恢复；撤销本身也写日志，可再被撤销。
- **列表末列自适应**：`ViewsFitLastColumn` 让「新名称」列吃掉剩余宽度（最小 200 逻辑像素），窗口尺寸与 DPI 变化后都要调用。

## 测试纪律

- 改 `path / scan / format / rename / journal / config / item` → `mingw32-make test`。夹具在 `%TEMP%\fst-test-<pid>` 自动生成并清理，覆盖超长路径与目录联接循环。
- 改 `cli.c` 或核心层接口 → `mingw32-make cli-test`（`/list` `/apply` `/strip` `/undo` 全链路，JSON 可解析）。
- 改 `gui / views / actions / worker` → 构建后手工冒烟：启动 → 多选文件夹 → 核对预览名 → 取消勾选一行 → 执行 → 仅勾选行改名 → 撤销恢复；拖拽入列；扫描中点"取消"；100% / 150% / 200% 缩放各看一遍布局。
- 界面改动后运行 `docs\make-screenshots.ps1` 重新生成截图，保证文档与界面一致。
- 夹具文件要回拨修改时间（至少 2 小时前），否则会被"最近有改动"规则跳过；大文件用稀疏文件（`FSCTL_SET_SPARSE`），不占真实磁盘空间。
- 界面自动化只能用无指针消息：`PostMessage(hwnd, WM_COMMAND, 控件ID, 0)`，例如 2007 开始统计、2015 执行重命名。需要跳过确认时在 exe 目录 INI 写 `[Behavior] ConfirmBeforeApply=0`，测试完删掉该 INI。
- 进程以 `0xC0000374` 退出即堆损坏，优先检查缓冲区字节数；以 `0xC0000005` 退出看 exe 旁的 `crash.txt`。

## 维护本文档

以下情况必须同步更新本文件与 `DESIGN.md`：

- 新增 / 删除源码文件，或模块职责变化；
- 发现新的"硬性约定"级踩坑；
- 构建、测试命令变化；
- 设计不变量被修改。
