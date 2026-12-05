/* app.h - 全局应用状态与共享定义（唯一全局实例 g_app）
 * 界面层（gui/views/actions/worker）共享的句柄与数据集中于此，
 * 避免跨文件 static 副本。
 */
#ifndef FST_APP_H
#define FST_APP_H

#include "common.h"
#include "item.h"
#include <stddef.h>

typedef struct {
    HINSTANCE hInst;
    int dpi;

    /* 控件句柄（WM_CREATE 后有效） */
    HWND hMain, hList, hStatus;
    HWND hBtnPick, hBtnImport, hBtnRemove, hBtnClear, hBtnCheckAll, hBtnUncheckAll, hBtnScan;
    HWND hEdPattern, hCbUnit, hCbRound, hChkSkip, hChkProtect;
    HWND hBtnCancel, hBtnApply, hBtnUndo, hBtnStrip;
    HFONT hFont;

    /* 列表数据：下标与 ListView 行号一一对应 */
    FolderItem *items;
    size_t count, cap;
    int curIndex; /* 正在处理的下标（进度显示），-1 = 无 */

    BOOL busy;                   /* 工作线程运行中 */
    WCHAR logPath[MAX_PATH * 2]; /* 本次执行使用的日志 */
} App;

extern App g_app;

#define MAIN_WINDOW_CLASS L"FolderSizeTaggerMainWindow"

/* DPI 缩放（以 96 为基准） */
static inline int AppScale(int v)
{
    return MulDiv(v, g_app.dpi, 96);
}

#endif
