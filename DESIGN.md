# folder-size-tagger 设计文档（落地版）

> 版本：v1.0（2026-12-05）
> 完整可行性分析与设计：[docs/2026-12-05-181426-C语言文件夹大小批量标注工具-可行性与设计文档.md](docs/2026-12-05-181426-C语言文件夹大小批量标注工具-可行性与设计文档.md)
> 配套开发指南见 [AGENTS.md](AGENTS.md)

## 1. 目标与约束

| 项 | 说明 |
|---|---|
| 语言 | C（C17），纯 Win32 SDK，零第三方依赖 |
| 产物 | 单文件 `folder-size-tagger.exe`，`-static` 无运行库，免安装 |
| 权限 | 普通用户即可 |
| 兼容 | Windows 7+；路径长度不限（全程 `\\?\` 扩展前缀）；中文 / emoji / UNC 路径 |

## 2. 技术选型

- **界面**：`CreateWindowExW` + ComCtl32 v6（ListView / StatusBar），manifest 启用视觉样式与 PerMonitorV2 DPI。
- **选文件夹**：`IFileOpenDialog`（`FOS_PICKFOLDERS | FOS_ALLOWMULTISELECT`），纯 C `lpVtbl` 调用。
- **统计**：`FindFirstFileExW`（`FindExInfoBasic` + `FIND_FIRST_EX_LARGE_FETCH`），显式栈遍历。
- **改名**：`MoveFileExW`（同卷改名 = 目录项改名，被占用时系统拒绝）。
- **拖拽 / 参数**：`WM_DROPFILES` + `DragQueryFileW`；`CommandLineToArgvW`。
- **日志 / 配置**：`CreateFileW` + `WriteFile`（UTF-8 BOM）；Profile API（INI）。
- **编译**：MinGW-w64 gcc 8.1 + windres。

## 3. 架构

```
界面层   main.c  gui.c  views.c  actions.c  worker.c  cli.c
              │ 只调用、不反向依赖
核心层   item.c ── scan.c  format.c  rename.c  journal.c  config.c
              └──────────── path.c ── wstr.h
```

- `app.h` 为共享状态唯一定义点（`App g_app`），禁止跨模块 static 副本。
- `item.c` 把「一个文件夹」的完整流程收在一处（检查 → 扫描分类 → 预览名 → 改名 / 去后缀），界面与 CLI 共用同一套规则。

## 4. 数据流

1. **入列**：对话框 / 拖拽 / 启动参数 / 第二实例转交 → `ItemProbe`（规范化、存在性、是否文件夹、是否盘符根）→ 去重 → `FolderItem{ST_PENDING}`。
2. **统计**（工作线程）：`ItemEvaluate` → `ScanSize` → 安全分类 → `FormatSize` → `FormatMakeNewName` 得到预览名；`READY / READY_WARN` 默认勾选。
3. **执行**（工作线程）：仅处理勾选且可执行的行，按路径深度从深到浅 `ItemApply`，逐条写日志。
4. **撤销**（工作线程）：`JournalUndo` 读最近一份日志，逆序恢复 `OK` / `UNDO` 记录。

状态流转：`PENDING → SCANNING → READY | READY_WARN | UNCHANGED | SKIP_* | MISSING → RENAMED | FAILED`。

## 5. 线程模型

- UI 线程唯一接触控件与 `g_app.items` 的增删。
- 一条工作线程；结果通过 `WM_APP_WORK`（`lParam = WorkMsg*`）投递：`index >= 0` 单项结果、`-2` 进度（节流 200ms）、`-1` 批次结束。
- 取消：`InterlockedExchange` 置标志，扫描循环逐条目检查。
- 关闭窗口：取消并等待线程（最多 3 秒）。

## 6. 界面

```
[选择文件夹…] [导入子文件夹…] [移除] [清空]              [全部勾选] [全部取消] [开始统计]
☑ │ # │ 状态 │ 大小 │ 文件数 │ 文件夹 │ 新名称
后缀 [-{size}] 单位 [自动(G/M)] 取整 [截断] ☑下载中/刚改动的跳过 ☑跳过系统目录
只改文件夹名字，不改内容；每次执行都写日志，可撤销。      [取消(忙碌时)] [执行重命名] [撤销上次] [去掉后缀]
共 N 项 · 可重命名 a · 跳过 b · 已改名 c · 失败 d · 将执行 k │ 进度
```

菜单栏「文件 / 工具」：清空列表、退出、添加到"发送到"菜单、打开日志目录。列表右键：打开文件夹、复制路径与大小、移除选中行。双击行打开文件夹。

## 7. 与设计文档的差异（落地时的调整）

| 设计文档 | 实际落地 | 原因 |
|---|---|---|
| 模块表无 `item.c` / `worker.c` / `wstr.h` / `cli.h` | 新增 `item.c`（流程编排）、`worker.c`（线程与消息）、`wstr.h`（定长安全字符串）、`cli.h` | 界面与 CLI 必须共用同一套规则；消息协议需要独立定义点 |
| 日志名 `yyyymmdd-hhmmss.log` | `yyyymmdd-hhmmss-NNN.log` | 同一秒内多份日志时，带 `-N` 的名字字典序会排在无序号名字之前，导致"最近一份"判断错误 |
| 勾选规则在 §5.5 / §7 描述 | 集中在 `views.c` 的 `LVN_ITEMCHANGING` / `LVN_ITEMCHANGED` | 单一实现点，界面自动化与手工操作行为一致 |
| 后缀剥离"分隔符 ∈ {-, _, 空格}" | 只识别「当前模板的形式」+「`-数字单位`」 | 空格 / 下划线会误伤「手机 4G」这类名字 |
| 命令行确认方式未定 | `/apply` `/strip` 不带 `/y` 时弹确认框；脚本场景用 `/y` | GUI 子系统程序读控制台不可靠 |
| 「取消扫描」常驻 | 「取消」按钮仅忙碌时显示 | 减少常驻噪音 |
| P2 项（列排序、深色主题、多级子文件夹、占用空间口径、NTFS 极速） | 未实现 | 按计划留待后续 |

## 8. 验证

- `mingw32-make test`：核心层 155 项断言（格式化边界表、后缀剥离、路径、扫描含超长路径与目录联接循环、改名含占用场景、日志、流程）。
- `mingw32-make cli-test`：`/list` `/apply` `/strip` `/undo` 端到端 29 项断言（含中文 + emoji 名称、幂等、`/parent`）。
- 界面冒烟：带路径启动 → 自动入列统计 → 第二实例转交路径 → `WM_COMMAND` 触发执行 → 两个文件夹均改名、日志落盘、进程稳定。
