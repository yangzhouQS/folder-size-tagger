/* actions.h - 用户动作 */
#ifndef FST_ACTIONS_H
#define FST_ACTIONS_H

#include "common.h"
#include "worker.h"
#include <stddef.h>

void ActionsAddPaths(WCHAR **paths, size_t count); /* 添加路径（接管数组内存）；空闲时自动开始统计 */
void ActionsPickFolders(HWND owner);   /* 多选文件夹对话框 */
void ActionsImportChildren(HWND owner); /* 选父目录 → 导入一级子文件夹 */
void ActionsRemoveSelected(void);
void ActionsClear(void);
void ActionsCheckAll(BOOL check);
void ActionsScan(void);
void ActionsApply(HWND owner);
void ActionsUndo(HWND owner);
void ActionsStrip(HWND owner);
void ActionsCancel(void);
void ActionsOnWorkMsg(WorkMsg *m); /* 处理完毕后释放 m */
BOOL ActionsReadOptions(HWND owner); /* 界面选项 → g_set 并保存；无效时提示并恢复控件 */
void ActionsSyncOptions(void); /* g_set → 控件 */
void ActionsSendToInstall(HWND owner);
void ActionsOpenLogs(HWND owner);
void ActionsListContextMenu(HWND owner, int x, int y);
void ActionsOpenSelectedFolder(void);
void ActionsCopySelected(HWND owner, int what); /* 0 = 路径，1 = 路径 + 大小 */

#endif
