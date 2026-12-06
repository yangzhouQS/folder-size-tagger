/* views.c - 列表与状态栏实现：行文本按需提供（LVN_GETDISPINFO），勾选规则在此统一执行 */
#include "common.h"
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "app.h"
#include "resource.h"
#include "gui.h"
#include "views.h"
#include "item.h"
#include "journal.h"
#include "path.h"
#include "wstr.h"

enum { COL_IDX = 0, COL_STATUS, COL_SIZE, COL_FILES, COL_PATH, COL_NEW, COL_COUNT };

static const struct {
    const WCHAR *text;
    int width;
} kCols[COL_COUNT] = {
    { L"#", 36 }, { L"状态", 150 }, { L"大小", 80 }, { L"文件数", 64 }, { L"文件夹", 300 }, { L"新名称", 320 },
};

static BOOL s_rebuilding = FALSE; /* 重建行期间忽略列表通知 */
static WCHAR s_progress[128];
static WCHAR s_cell[FST_MAX_PATH]; /* LVN_GETDISPINFO 用的临时文本（控件会立即拷贝） */

static WCHAR *PutU(WCHAR *dst, unsigned long v)
{
    WCHAR tmp[16];
    size_t k = 0, i;

    do {
        tmp[k++] = (WCHAR)(L'0' + v % 10);
        v /= 10;
    } while (v);
    for (i = 0; i < k; i++)
        dst[i] = tmp[k - 1 - i];
    dst[k] = 0;
    return dst + k;
}

static BOOL EnsureCap(size_t need)
{
    if (need <= g_app.cap)
        return TRUE;
    {
        size_t newCap = g_app.cap ? g_app.cap * 2 : 64;
        FolderItem *b;

        while (newCap < need)
            newCap *= 2;
        b = (FolderItem *)realloc(g_app.items, newCap * sizeof(FolderItem));
        if (!b)
            return FALSE;
        g_app.items = b;
        g_app.cap = newCap;
    }
    return TRUE;
}

/* ListView 行号 → items 下标（行 lParam） */
int ViewsRowToIndex(int row)
{
    LVITEMW it;

    if (row < 0 || row >= ListView_GetItemCount(g_app.hList))
        return -1;
    ZeroMemory(&it, sizeof(it));
    it.mask = LVIF_PARAM;
    it.iItem = row;
    if (!ListView_GetItem(g_app.hList, &it))
        return -1;
    if ((size_t)it.lParam >= g_app.count)
        return -1;
    return (int)it.lParam;
}

void ViewsInitColumns(void)
{
    LVCOLUMNW lvc;
    int i;

    while (ListView_DeleteColumn(g_app.hList, 0))
        ;
    ZeroMemory(&lvc, sizeof(lvc));
    lvc.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
    for (i = 0; i < COL_COUNT; i++) {
        lvc.iSubItem = i;
        lvc.cx = AppScale(kCols[i].width);
        lvc.pszText = (LPWSTR)kCols[i].text;
        ListView_InsertColumn(g_app.hList, i, &lvc);
    }
}

/* 末列（新名称）吃掉剩余宽度：窗口再窄也保证约 200 逻辑像素可见，更窄时出横向滚动条 */
void ViewsFitLastColumn(void)
{
    int others = 0, w, i;
    RECT rc;

    if (!g_app.hList || ListView_GetColumnWidth(g_app.hList, COL_COUNT - 1) == 0)
        return;
    for (i = 0; i < COL_COUNT - 1; i++)
        others += AppScale(kCols[i].width);
    GetClientRect(g_app.hList, &rc);
    w = rc.right - others - AppScale(4);
    if (w < AppScale(200))
        w = AppScale(200);
    ListView_SetColumnWidth(g_app.hList, COL_COUNT - 1, w);
}

static void InsertRow(int index)
{
    LVITEMW lvi;

    ZeroMemory(&lvi, sizeof(lvi));
    lvi.mask = LVIF_TEXT | LVIF_PARAM;
    lvi.iItem = index;
    lvi.iSubItem = 0;
    lvi.pszText = LPSTR_TEXTCALLBACKW;
    lvi.lParam = (LPARAM)index;
    ListView_InsertItem(g_app.hList, &lvi);
}

int ViewsAddItem(const WCHAR *normalizedPath)
{
    FolderItem *it;
    int row;

    if (!EnsureCap(g_app.count + 1))
        return -1;
    it = &g_app.items[g_app.count];
    if (!ItemInit(it, normalizedPath))
        return -1;
    row = (int)g_app.count;
    InsertRow(row);
    g_app.count++;
    return row;
}

void ViewsClearAll(void)
{
    size_t i;

    s_rebuilding = TRUE;
    ListView_DeleteAllItems(g_app.hList);
    s_rebuilding = FALSE;
    for (i = 0; i < g_app.count; i++)
        ItemFree(&g_app.items[i]);
    g_app.count = 0;
    g_app.curIndex = -1;
}

void ViewsRemoveSelected(void)
{
    FolderItem *keep;
    size_t i, n = 0;
    int row;

    if (!g_app.count)
        return;
    keep = (FolderItem *)calloc(g_app.count, sizeof(FolderItem));
    if (!keep)
        return;
    for (row = 0; row < ListView_GetItemCount(g_app.hList); row++) {
        UINT st = ListView_GetItemState(g_app.hList, row, LVIS_SELECTED);

        if (st & LVIS_SELECTED) {
            int idx = ViewsRowToIndex(row);

            if (idx >= 0)
                ItemFree(&g_app.items[idx]);
        } else {
            int idx = ViewsRowToIndex(row);

            if (idx >= 0)
                keep[n++] = g_app.items[idx];
        }
    }
    s_rebuilding = TRUE;
    ListView_DeleteAllItems(g_app.hList);
    s_rebuilding = FALSE;
    memcpy(g_app.items, keep, n * sizeof(FolderItem)); /* cap 足够：n <= count */
    free(keep);
    g_app.count = n;
    g_app.curIndex = -1;
    for (i = 0; i < n; i++)
        InsertRow((int)i);
}

void ViewsRefreshRow(int index)
{
    if (index < 0 || index >= ListView_GetItemCount(g_app.hList))
        return;
    ListView_RedrawItems(g_app.hList, index, index);
    UpdateWindow(g_app.hList);
}

void ViewsRefreshAll(void)
{
    ListView_RedrawItems(g_app.hList, 0, ListView_GetItemCount(g_app.hList) - 1);
    UpdateWindow(g_app.hList);
}

void ViewsSetCheck(int index, BOOL checked)
{
    if (index < 0 || (size_t)index >= g_app.count)
        return;
    g_app.items[index].checked = checked;
    ListView_SetItemState(g_app.hList, index, INDEXTOSTATEIMAGEMASK(checked ? 2 : 1), LVIS_STATEIMAGEMASK);
}

int ViewsCountChecked(void)
{
    size_t i;
    int n = 0;

    for (i = 0; i < g_app.count; i++)
        if (g_app.items[i].checked && ItemCanCheck(&g_app.items[i]))
            n++;
    return n;
}

void ViewsUpdateStatus(const WCHAR *progress)
{
    RECT rc;
    int parts[2];
    WCHAR sum[200], *p = sum;
    size_t i;
    unsigned long ready = 0, skip = 0, renamed = 0, failed = 0, willRun = 0;

    if (!g_app.hStatus)
        return;
    if (progress)
        WcsCopy(s_progress, 128, progress);
    else
        s_progress[0] = 0;
    if (!g_app.count && !s_progress[0])
        WcsCopy(s_progress, 128, L"把文件夹拖到这里，或点击『选择文件夹…』");
    for (i = 0; i < g_app.count; i++) {
        const FolderItem *it = &g_app.items[i];

        if (it->checked && ItemCanCheck(it))
            willRun++;
        if (it->status == ST_SKIP_PARTIAL || it->status == ST_SKIP_RECENT || it->status == ST_SKIP_SYSTEM)
            skip++;
        else if (it->status == ST_RENAMED)
            renamed++;
        else if (it->status == ST_FAILED || it->status == ST_MISSING)
            failed++;
        else if (ItemCanCheck(it))
            ready++;
    }
    sum[0] = 0;
    if (!WcsAppend(sum, 200, L"共 "))
        return;
    p = sum + wcslen(sum);
    p = PutU(p, (unsigned long)g_app.count);
    if (!WcsAppend(p, 200 - (size_t)(p - sum), L" 项 · 可重命名 "))
        return;
    p = sum + wcslen(sum);
    p = PutU(p, ready);
    if (!WcsAppend(p, 200 - (size_t)(p - sum), L" · 跳过 "))
        return;
    p = sum + wcslen(sum);
    p = PutU(p, skip);
    if (!WcsAppend(p, 200 - (size_t)(p - sum), L" · 已改名 "))
        return;
    p = sum + wcslen(sum);
    p = PutU(p, renamed);
    if (!WcsAppend(p, 200 - (size_t)(p - sum), L" · 失败 "))
        return;
    p = sum + wcslen(sum);
    p = PutU(p, failed);
    if (!WcsAppend(p, 200 - (size_t)(p - sum), L" · 将执行 "))
        return;
    p = sum + wcslen(sum);
    PutU(p, willRun);

    GetClientRect(g_app.hStatus, &rc);
    parts[0] = rc.right - AppScale(300);
    if (parts[0] < AppScale(200))
        parts[0] = AppScale(200);
    parts[1] = -1;
    SendMessageW(g_app.hStatus, SB_SETPARTS, 2, (LPARAM)parts);
    SendMessageW(g_app.hStatus, SB_SETTEXTW, 0, (LPARAM)sum);
    SendMessageW(g_app.hStatus, SB_SETTEXTW, 1, (LPARAM)s_progress);
}

static BOOL HaveUndoLog(void)
{
    WCHAR log[MAX_PATH * 2];

    return JournalLatest(log, MAX_PATH * 2);
}

void ViewsUpdateControls(void)
{
    BOOL busy = g_app.busy, any = g_app.count > 0;
    int willRun = ViewsCountChecked();

    EnableWindow(g_app.hBtnPick, !busy);
    EnableWindow(g_app.hBtnImport, !busy);
    EnableWindow(g_app.hBtnRemove, !busy && any);
    EnableWindow(g_app.hBtnClear, !busy && any);
    EnableWindow(g_app.hBtnCheckAll, !busy && any);
    EnableWindow(g_app.hBtnUncheckAll, !busy && any);
    EnableWindow(g_app.hBtnScan, !busy && any);
    EnableWindow(g_app.hBtnCancel, busy);
    EnableWindow(g_app.hBtnApply, !busy && willRun > 0);
    EnableWindow(g_app.hBtnStrip, !busy && willRun > 0);
    EnableWindow(g_app.hBtnUndo, !busy && HaveUndoLog());
    EnableWindow(g_app.hEdPattern, !busy);
    EnableWindow(g_app.hCbUnit, !busy);
    EnableWindow(g_app.hCbRound, !busy);
    EnableWindow(g_app.hChkSkip, !busy);
    EnableWindow(g_app.hChkProtect, !busy);

    /* 仅在 busy 状态变化时重新布局（显示/隐藏"取消"按钮） */
    {
        static BOOL laidBusy = FALSE;

        if (laidBusy != busy) {
            laidBusy = busy;
            GuiRelayout();
        }
    }
}

void ViewsOnGetDispInfo(NMLVDISPINFOW *di)
{
    int index = ViewsRowToIndex(di->item.iItem);
    const FolderItem *it;

    if (!(di->item.mask & LVIF_TEXT))
        return;
    if (index < 0) {
        s_cell[0] = 0;
        di->item.pszText = s_cell;
        return;
    }
    it = &g_app.items[index];
    s_cell[0] = 0;
    switch (di->item.iSubItem) {
    case COL_IDX:
        PutU(s_cell, (unsigned long)(di->item.iItem + 1));
        break;
    case COL_STATUS:
        if (g_app.busy && index == g_app.curIndex)
            WcsCopy(s_cell, FST_MAX_PATH, L"处理中…");
        else {
            ItemStatusText(it, s_cell, 200);
            if (it->status == ST_FAILED && it->message[0] &&
                WcsAppend(s_cell, FST_MAX_PATH, L"："))
                WcsAppend(s_cell, FST_MAX_PATH, it->message);
        }
        break;
    case COL_SIZE:
        WcsCopy(s_cell, FST_MAX_PATH, it->sizeText);
        break;
    case COL_FILES:
        if (it->sizeText[0] || it->bytes)
            PutU(s_cell, it->files);
        break;
    case COL_PATH:
        WcsCopy(s_cell, FST_MAX_PATH, it->path ? it->path : L"");
        break;
    case COL_NEW:
        WcsCopy(s_cell, FST_MAX_PATH, it->newName);
        break;
    default:
        break;
    }
    di->item.pszText = s_cell;
}

BOOL ViewsOnItemChanging(NMLISTVIEW *lv)
{
    int index;
    BOOL willCheck;

    if (s_rebuilding)
        return FALSE;
    if (!(lv->uChanged & LVIF_STATE) || !((lv->uNewState ^ lv->uOldState) & LVIS_STATEIMAGEMASK))
        return FALSE;
    index = ViewsRowToIndex(lv->iItem);
    if (index < 0)
        return FALSE;
    willCheck = ((lv->uNewState & LVIS_STATEIMAGEMASK) >> 12) == 2;
    /* 系统目录 / 路径不存在 / 无需修改 / 已改名 / 失败：不允许勾选 */
    if (willCheck && !ItemCanCheck(&g_app.items[index]))
        return TRUE;
    return FALSE;
}

void ViewsOnItemChanged(NMLISTVIEW *lv)
{
    int index;
    BOOL checked;

    if (s_rebuilding)
        return;
    if (!(lv->uChanged & LVIF_STATE) || !((lv->uNewState ^ lv->uOldState) & LVIS_STATEIMAGEMASK))
        return;
    index = ViewsRowToIndex(lv->iItem);
    if (index < 0)
        return;
    checked = ((lv->uNewState & LVIS_STATEIMAGEMASK) >> 12) == 2;
    g_app.items[index].checked = checked;
    if (checked && (g_app.items[index].status == ST_SKIP_PARTIAL ||
                    g_app.items[index].status == ST_SKIP_RECENT)) {
        ItemForce(&g_app.items[index]); /* 用户确认无风险：转可执行并标注"已强制" */
        ViewsRefreshRow(index);
    }
    if (!g_app.busy) {
        ViewsUpdateControls();
        ViewsUpdateStatus(NULL);
    }
}
