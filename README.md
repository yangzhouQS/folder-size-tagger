# folder-size-tagger

批量选择文件夹 → 统计每个目录的大小 → 预览新名字 → 把 `-大小` 追加到文件夹名后面；可撤销。

纯 C（Win32 SDK）、单文件 exe、零第三方依赖、免安装、不需要管理员权限。

设计与实施文档见 [`docs/`](docs/)（可行性分析与设计文档、实施计划）。

## 使用

| 方式 | 操作 |
|---|---|
| 界面 | 双击启动 → 「选择文件夹…」（可 Ctrl / Shift 多选）或「导入子文件夹…」（选父目录，导入其一级子文件夹）→ 自动统计 → 核对「新名称」→「执行重命名」 |
| 拖拽 | 把文件夹拖进窗口，或拖到 exe 图标上 |
| 发送到 | 菜单「工具 → 添加到资源管理器"发送到"菜单」，之后在资源管理器多选文件夹 → 右键 → 发送到 → folder-size-tagger |
| 命令行 | 见下表 |

只改所选文件夹自身的名字，不复制、不移动、不删除任何内容，不改子文件夹名。

## 命名规则

| 条件 | 显示 | 示例 |
|---|---|---|
| 大小 ≥ 1 GiB | G，1 位小数，截断 | 17,795,382,272 B → `16.5G` |
| 0.1 MiB ≤ 大小 < 1 GiB | M，1 位小数，截断 | 933,000,000 B → `889.7M` |
| 大小 < 0.1 MiB | M，逐位加精度直到非零（最多 6 位） | 11,570 B → `0.01M` |

- 大小 = 目录内全部文件（含隐藏 / 系统文件）的逻辑大小之和；1G = 1024³ 字节。
- 名字末尾已有旧大小后缀时先去掉再追加，重复执行不会叠加。
- 界面可调整后缀模板（默认 `-{size}`）、单位（自动 / 始终 G / 始终 M / 字节）、取整方式（截断 / 四舍五入），保存在 exe 同目录的 `folder-size-tagger.ini`。
- 剥离旧后缀只识别「当前模板的形式」与「`-数字单位`」两种；单位默认为 G / M / GB / MB，不含 K，避免误伤 `…-4K` 这类分辨率后缀。

## 安全护栏

- 系统目录（盘符根、Windows、Program Files、ProgramData、System32、用户根、`C:\Users`）直接拒绝，不可勾选。
- 疑似下载未完成（存在 `.baiduyun.downloading` / `.crdownload` / `.part` / `.!qB` / `.td` 等临时文件）或最近 10 分钟内有文件改动的目录默认跳过；确认无风险后可手动勾选强制执行。
- 执行前二次确认；文件夹内有文件被占用时系统拒绝改名，逐条给出原因。
- 每次执行写日志（exe 目录 `logs\`，UTF-8，制表符分隔），「撤销上次」按日志逆序恢复；日志无法创建时拒绝改名。

## 命令行

```bat
folder-size-tagger.exe                                  启动界面
folder-size-tagger.exe "D:\a" "D:\b"                    启动界面，入列并自动统计（不自动改名）
folder-size-tagger.exe /list  "D:\a" /parent "L:\dir"   预览，输出 UTF-8 JSON
folder-size-tagger.exe /apply "D:\a" "D:\b" /y          改名并写日志（/y 跳过确认）
folder-size-tagger.exe /strip "D:\a" /y                 去掉大小后缀
folder-size-tagger.exe /undo [/log 日志路径]             撤销（默认最近一次操作）
```

退出码：`0` 成功，`1` 部分失败，`2` 参数错误。`/list` 输出示例：

```json
{"ok":true,"mode":"list","count":1,"items":[
  {"path":"L:\\bilibili\\xxx","bytes":17795382272,"size":"16.5G","files":22,"dirs":1,
   "denied":0,"linksSkipped":0,"partial":0,"status":"ready","newName":"xxx-16.5G","message":""}
]}
```

## 构建与测试

需要 MinGW-w64 gcc（本机 8.1）与 windres。

```bat
build.bat                                                   构建 → build\folder-size-tagger.exe
mingw32-make test                                           核心层单测（约 155 项断言）
mingw32-make cli-test                                       命令行端到端测试
powershell -NoProfile -ExecutionPolicy Bypass -File res\make-icon.ps1   重新生成图标
```

## 已知限制

- 改名会让外部程序记录的旧路径失效（下载工具任务列表、播放器历史、IDE 最近项目、快捷方式），数据不受影响。
- 硬链接按多份计，压缩 / 稀疏文件按逻辑大小计（与资源管理器"大小"一致）；目录联接与符号链接不下钻。
- 深色主题、列排序、多级子文件夹批量标注、NTFS 极速扫描未实现。
