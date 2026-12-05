/* actions.c - 用户动作实现：选文件夹、导入子文件夹、统计、执行、撤销、去掉后缀、发送到
 * 本文件定义 INITGUID：所需 COM 的 CLSID/IID 在此处直接生成定义，无需链接 -luuid。
 */
#define INITGUID
#include "common.h"
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "app.h"
#include "resource.h"
#include "actions.h"
#include "views.h"
#include "worker.h"
#include "config.h"
#include "format.h"
#include "item.h"
#include "journal.h"
#include "path.h"
#include "wstr.h"

static WorkKind s_lastKind = WK_SCAN;

/* ---------- 文本拼接小工具 ---------- */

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

static void Cat(WCHAR *out, size_t outCch, const WCHAR *s)
{
    WcsAppend(out, outCch, s);
}

static void CatU(WCHAR *out, size_t outCch, unsigned long v)
{
    size_t used = wcslen(out);

    if (outCch > used + 16)
        PutU(out + used, v);
}

/* "文本 数字 文本 数字 文本" */
static void Msg2(WCHAR *out, size_t outCch, const WCHAR *a, unsigned long n1, const WCHAR *b,
                 unsigned long n2, const WCHAR *c)
{
    out[0] = 0;
    if (a)
        Cat(out, outCch, a);
    CatU(out, outCch, n1);
    if (b)
        Cat(out, outCch, b);
    CatU(out, outCch, n2);
    if (c)
        Cat(out, outCch, c);
}

static BOOL IsChecked(HWND chk)
{
    return chk && SendMessageW(chk, BM_GETCHECK, 0, 0) == BST_CHECKED;
}

/* ---------- 添加 ---------- */

void ActionsAddPaths(WCHAR **paths, size_t count)
{
    size_t i, added = 0, ignored = 0;
    WCHAR *norm;
    WCHAR msg[200];

    if (g_app.busy) {
        MessageBoxW(g_app.hMain, L"正在处理上一批文件夹，请等它结束后再添加。",
                    FST_APP_TITLE, MB_OK | MB_ICONINFORMATION);
        for (i = 0; i < count; i++)
            free(paths[i]);
        free(paths);
        return;
    }
    norm = (WCHAR *)malloc(FST_MAX_PATH * sizeof(WCHAR));
    for (i = 0; i < count; i++) {
        if (!paths[i])
            continue;
        if (!norm || ItemProbe(paths[i], norm, FST_MAX_PATH) != 0 ||
            ItemListContains(g_app.items, g_app.count, norm) || ViewsAddItem(norm) < 0) {
            ignored++; /* 不存在 / 不是文件夹 / 盘符根 / 重复 / 内存不足 */
            continue;
        }
        added++;
    }
    free(norm);
    for (i = 0; i < count; i++)
        free(paths[i]);
    free(paths);

    if (added)
        ActionsScan(); /* 入列即统计 */
    else {
        ViewsUpdateControls();
        ViewsUpdateStatus(NULL);
        if (ignored) {
            Msg2(msg, 200, L"已忽略 ", (unsigned long)ignored,
                 L" 个路径（不存在、不是文件夹、是盘符根目录或已在列表中）", 0, NULL);
            MessageBoxW(g_app.hMain, msg, FST_APP_TITLE, MB_OK | MB_ICONINFORMATION);
        }
    }
}

/* 系统文件夹选择对话框（纯 C 调 COM）。*out 为 malloc 数组、元素为 _wcsdup（调用方 free） */
static HRESULT PickFolders(HWND owner, BOOL multi, WCHAR ***out, DWORD *count)
{
    IFileDialog *dlg = NULL;
    IShellItemArray *arr = NULL;
    FILEOPENDIALOGOPTIONS opts = 0;
    HRESULT hr;

    *out = NULL;
    *count = 0;
    hr = CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER,
                          &IID_IFileOpenDialog, (void **)&dlg);
    if (FAILED(hr))
        return hr;
    dlg->lpVtbl->GetOptions(dlg, &opts);
    opts |= FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST;
    if (multi)
        opts |= FOS_ALLOWMULTISELECT;
    dlg->lpVtbl->SetOptions(dlg, opts);
    hr = dlg->lpVtbl->Show(dlg, owner);
    if (SUCCEEDED(hr))
        hr = ((IFileOpenDialog *)dlg)->lpVtbl->GetResults((IFileOpenDialog *)dlg, &arr);
    if (SUCCEEDED(hr))
        hr = arr->lpVtbl->GetCount(arr, count);
    if (SUCCEEDED(hr) && *count > 0) {
        DWORD i;

        *out = (WCHAR **)calloc(*count, sizeof(WCHAR *));
        if (!*out)
            hr = E_OUTOFMEMORY;
        for (i = 0; i < *count && SUCCEEDED(hr); i++) {
            IShellItem *item = NULL;
            PWSTR name = NULL;

            hr = arr->lpVtbl->GetItemAt(arr, i, &item);
            if (SUCCEEDED(hr)) {
                hr = item->lpVtbl->GetDisplayName(item, SIGDN_FILESYSPATH, &name);
                if (SUCCEEDED(hr)) {
                    (*out)[i] = _wcsdup(name);
                    CoTaskMemFree(name);
                    if (!(*out)[i])
                        hr = E_OUTOFMEMORY;
                }
                item->lpVtbl->Release(item);
            }
        }
    }
    if (arr)
        arr->lpVtbl->Release(arr);
    dlg->lpVtbl->Release(dlg);
    return hr;
}

void ActionsPickFolders(HWND owner)
{
    WCHAR **list = NULL;
    DWORD n = 0;
    HRESULT hr;

    if (g_app.busy)
        return;
    hr = PickFolders(owner, TRUE, &list, &n);
    if (FAILED(hr)) {
        if (hr != HRESULT_FROM_WIN32(ERROR_CANCELLED))
            MessageBoxW(owner, L"无法打开文件夹选择对话框。", FST_APP_TITLE, MB_OK | MB_ICONERROR);
        return;
    }
    ActionsAddPaths(list, n);
}

void ActionsImportChildren(HWND owner)
{
    WCHAR **list = NULL;
    DWORD n = 0;
    HRESULT hr;
    FolderItem *kids = NULL;
    size_t count, i;

    if (g_app.busy)
        return;
    hr = PickFolders(owner, FALSE, &list, &n);
    if (FAILED(hr)) {
        if (hr != HRESULT_FROM_WIN32(ERROR_CANCELLED))
            MessageBoxW(owner, L"无法打开文件夹选择对话框。", FST_APP_TITLE, MB_OK | MB_ICONERROR);
        return;
    }
    if (n == 1 && list[0]) {
        WCHAR *norm = (WCHAR *)malloc(FST_MAX_PATH * sizeof(WCHAR));

        if (norm && ItemProbe(list[0], norm, FST_MAX_PATH) == 0) {
            count = ItemExpandChildren(norm, &kids);
            for (i = 0; i < count; i++)
                if (!ItemListContains(g_app.items, g_app.count, kids[i].path))
                    ViewsAddItem(kids[i].path);
            for (i = 0; i < count; i++)
                ItemFree(&kids[i]);
            free(kids);
        } else {
            MessageBoxW(owner, L"所选路径不可用。", FST_APP_TITLE, MB_OK | MB_ICONWARNING);
        }
        free(norm);
    }
    for (i = 0; i < n; i++)
        free(list[i]);
    free(list);
    if (g_app.count && !g_app.busy)
        ActionsScan();
    else {
        ViewsUpdateControls();
        ViewsUpdateStatus(NULL);
    }
}

void ActionsRemoveSelected(void)
{
    if (g_app.busy)
        return;
    ViewsRemoveSelected();
    ViewsUpdateControls();
    ViewsUpdateStatus(NULL);
}

void ActionsClear(void)
{
    if (g_app.busy)
        return;
    ViewsClearAll();
    ViewsUpdateControls();
    ViewsUpdateStatus(NULL);
}

void ActionsCheckAll(BOOL check)
{
    size_t i;

    if (g_app.busy)
        return;
    for (i = 0; i < g_app.count; i++) {
        if (check && !ItemCanCheck(&g_app.items[i]))
            continue; /* 系统目录 / 不存在 / 无需修改的行不可勾选 */
        ViewsSetCheck((int)i, check);
    }
    ViewsUpdateControls();
    ViewsUpdateStatus(NULL);
}

/* ---------- 统计 / 执行 ---------- */

void ActionsScan(void)
{
    if (g_app.busy || !g_app.count)
        return;
    ActionsReadOptions(NULL);
    s_lastKind = WK_SCAN;
    ViewsUpdateControls();
    ViewsUpdateStatus(L"正在统计…");
    WorkerStart(WK_SCAN);
}

void ActionsApply(HWND owner)
{
    int n = ViewsCountChecked();
    size_t i, skipped = 0;
    WCHAR msg[400];

    if (g_app.busy || n == 0)
        return;
    if (!ActionsReadOptions(owner))
        return;
    for (i = 0; i < g_app.count; i++)
        if (!g_app.items[i].checked &&
            (g_app.items[i].status == ST_SKIP_PARTIAL || g_app.items[i].status == ST_SKIP_RECENT ||
             g_app.items[i].status == ST_SKIP_SYSTEM))
            skipped++;
    if (g_set.confirmBeforeApply) {
        Msg2(msg, 400, L"将重命名 ", (unsigned long)n,
             L" 个文件夹（只改名字，不改内容）。\n\n已自动跳过 ", (unsigned long)skipped,
             L" 个（系统目录 / 疑似下载未完成 / 刚有改动）。\n\n是否继续？");
        if (MessageBoxW(owner, msg, FST_APP_TITLE, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
            return;
    }
    s_lastKind = WK_APPLY;
    ViewsUpdateControls();
    ViewsUpdateStatus(L"正在重命名…");
    WorkerStart(WK_APPLY);
}

void ActionsUndo(HWND owner)
{
    WCHAR log[MAX_PATH * 2];

    if (g_app.busy)
        return;
    if (!JournalLatest(log, MAX_PATH * 2)) {
        MessageBoxW(owner, L"没有可撤销的操作日志。", FST_APP_TITLE, MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (MessageBoxW(owner,
                    L"将按最近一次操作的日志把文件夹名恢复原样"
                    L"（新路径还在且原路径空缺的才会恢复）。\n\n是否继续？",
                    FST_APP_TITLE, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
        return;
    s_lastKind = WK_UNDO;
    ViewsUpdateControls();
    ViewsUpdateStatus(L"正在撤销…");
    WorkerStart(WK_UNDO);
}

void ActionsStrip(HWND owner)
{
    int n = ViewsCountChecked();
    WCHAR msg[200];

    if (g_app.busy || n == 0)
        return;
    if (!ActionsReadOptions(owner))
        return;
    Msg2(msg, 200, L"将去掉所选 ", (unsigned long)n,
         L" 个文件夹名字末尾的大小后缀（没有后缀的不变）。\n\n是否继续？", 0, NULL);
    if (MessageBoxW(owner, msg, FST_APP_TITLE, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
        return;
    s_lastKind = WK_STRIP;
    ViewsUpdateControls();
    ViewsUpdateStatus(L"正在去掉后缀…");
    WorkerStart(WK_STRIP);
}

void ActionsCancel(void)
{
    if (g_app.busy) {
        WorkerCancel();
        ViewsUpdateStatus(L"正在取消…");
    }
}

void ActionsOnWorkMsg(WorkMsg *m)
{
    WCHAR msg[400];

    if (!m)
        return;
    if (m->index == -2) { /* 进度 */
        WCHAR size[32];

        g_app.curIndex = m->total;
        if (m->total < 0 || m->total >= (int)g_app.count) {
            free(m);
            return;
        }
        FormatSize(m->scan.bytes, g_set.unit, g_set.round, g_set.maxDecimals, size, 32);
        msg[0] = 0;
        Cat(msg, 400, L"正在统计 ");
        CatU(msg, 400, (unsigned long)(m->total + 1));
        Cat(msg, 400, L"/");
        CatU(msg, 400, (unsigned long)g_app.count);
        Cat(msg, 400, L"：已扫描 ");
        CatU(msg, 400, m->scan.files);
        Cat(msg, 400, L" 个文件 / ");
        Cat(msg, 400, size);
        Cat(msg, 400, L"…");
        ViewsUpdateStatus(msg);
        ViewsRefreshRow(m->total);
    } else if (m->index == -1) { /* 批次结束 */
        WorkerFinish();
        g_app.curIndex = -1;
        ViewsRefreshAll();
        ViewsUpdateControls();
        ViewsUpdateStatus(NULL);
        if (m->message[0]) {
            MessageBoxW(g_app.hMain, m->message, FST_APP_TITLE, MB_OK | MB_ICONERROR);
        } else if (s_lastKind != WK_SCAN) {
            msg[0] = 0;
            if (s_lastKind == WK_APPLY) {
                Cat(msg, 400, L"重命名完成：成功 ");
                CatU(msg, 400, (unsigned long)m->ok);
                Cat(msg, 400, L"，失败 ");
                CatU(msg, 400, (unsigned long)m->fail);
                Cat(msg, 400, L"，未处理 ");
                CatU(msg, 400, (unsigned long)m->skip);
                Cat(msg, 400, L"。详见列表中的状态列。");
            } else if (s_lastKind == WK_STRIP) {
                Cat(msg, 400, L"已去掉 ");
                CatU(msg, 400, (unsigned long)m->ok);
                Cat(msg, 400, L" 个后缀，失败 ");
                CatU(msg, 400, (unsigned long)m->fail);
                Cat(msg, 400, L"，无后缀或未勾选 ");
                CatU(msg, 400, (unsigned long)m->skip);
                Cat(msg, 400, L" 个。");
            } else {
                Cat(msg, 400, L"撤销完成：恢复 ");
                CatU(msg, 400, (unsigned long)m->ok);
                Cat(msg, 400, L"，跳过 ");
                CatU(msg, 400, (unsigned long)m->skip);
                Cat(msg, 400, L"，失败 ");
                CatU(msg, 400, (unsigned long)m->fail);
                Cat(msg, 400, L"。");
            }
            MessageBoxW(g_app.hMain, msg, FST_APP_TITLE,
                        m->fail ? MB_OK | MB_ICONWARNING : MB_OK | MB_ICONINFORMATION);
        }
    } else if (m->index >= 0 && m->index < (int)g_app.count) { /* 单项结果 */
        FolderItem *it = &g_app.items[m->index];

        WcsCopy(it->message, FST_MSG_LEN, m->message);
        ViewsSetCheck(m->index, it->checked);
        g_app.curIndex = m->index;
        ViewsRefreshRow(m->index);
        if (s_lastKind != WK_SCAN) {
            msg[0] = 0;
            Cat(msg, 400, s_lastKind == WK_APPLY ? L"正在重命名 " : L"正在处理 ");
            CatU(msg, 400, (unsigned long)(m->index + 1));
            Cat(msg, 400, L"/");
            CatU(msg, 400, (unsigned long)g_app.count);
            Cat(msg, 400, L"…");
            ViewsUpdateStatus(msg);
        }
    }
    free(m);
}

/* ---------- 选项 ---------- */

BOOL ActionsReadOptions(HWND owner)
{
    WCHAR pat[64];
    int sel;

    if (!g_app.hEdPattern)
        return TRUE;
    GetWindowTextW(g_app.hEdPattern, pat, 64);
    if (!FormatPatternValid(pat)) {
        if (owner)
            MessageBoxW(owner, L"后缀模板无效：需要包含 {size}，长度 1～24 个字符，且不含反斜杠和制表符。",
                        FST_APP_TITLE, MB_OK | MB_ICONWARNING);
        ActionsSyncOptions();
        return FALSE;
    }
    WcsCopy(g_set.pattern, 32, pat);
    sel = (int)SendMessageW(g_app.hCbUnit, CB_GETCURSEL, 0, 0);
    g_set.unit = (UnitRule)(sel == CB_ERR ? 0 : SendMessageW(g_app.hCbUnit, CB_GETITEMDATA, (WPARAM)sel, 0));
    sel = (int)SendMessageW(g_app.hCbRound, CB_GETCURSEL, 0, 0);
    g_set.round = (RoundMode)(sel == CB_ERR ? 0 : SendMessageW(g_app.hCbRound, CB_GETITEMDATA, (WPARAM)sel, 0));
    if (IsChecked(g_app.hChkSkip)) {
        g_set.skipPartial = TRUE;
        if (g_set.skipRecentMinutes <= 0)
            g_set.skipRecentMinutes = 10;
    } else {
        g_set.skipPartial = FALSE;
        g_set.skipRecentMinutes = 0;
    }
    g_set.protectSystemDirs = IsChecked(g_app.hChkProtect);
    ConfigSave();
    return TRUE;
}

void ActionsSyncOptions(void)
{
    int i, n;

    if (g_app.hEdPattern)
        SetWindowTextW(g_app.hEdPattern, g_set.pattern);
    if (g_app.hCbUnit) {
        n = (int)SendMessageW(g_app.hCbUnit, CB_GETCOUNT, 0, 0);
        for (i = 0; i < n; i++)
            if ((int)SendMessageW(g_app.hCbUnit, CB_GETITEMDATA, (WPARAM)i, 0) == (int)g_set.unit) {
                SendMessageW(g_app.hCbUnit, CB_SETCURSEL, (WPARAM)i, 0);
                break;
            }
    }
    if (g_app.hCbRound) {
        n = (int)SendMessageW(g_app.hCbRound, CB_GETCOUNT, 0, 0);
        for (i = 0; i < n; i++)
            if ((int)SendMessageW(g_app.hCbRound, CB_GETITEMDATA, (WPARAM)i, 0) == (int)g_set.round) {
                SendMessageW(g_app.hCbRound, CB_SETCURSEL, (WPARAM)i, 0);
                break;
            }
    }
    SendMessageW(g_app.hChkSkip, BM_SETCHECK, g_set.skipPartial ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(g_app.hChkProtect, BM_SETCHECK, g_set.protectSystemDirs ? BST_CHECKED : BST_UNCHECKED, 0);
}

/* ---------- 工具菜单 ---------- */

void ActionsSendToInstall(HWND owner)
{
    WCHAR exe[MAX_PATH], dir[MAX_PATH], lnk[MAX_PATH * 2];
    IShellLinkW *sl = NULL;
    IPersistFile *pf = NULL;
    HRESULT hr;

    if (!GetModuleFileNameW(NULL, exe, MAX_PATH)) {
        MessageBoxW(owner, L"无法定位本程序路径。", FST_APP_TITLE, MB_OK | MB_ICONERROR);
        return;
    }
    hr = SHGetFolderPathW(owner, CSIDL_SENDTO, NULL, 0, dir);
    if (FAILED(hr) || !WcsCopy(lnk, MAX_PATH * 2, dir) ||
        !WcsAppend(lnk, MAX_PATH * 2, L"\\folder-size-tagger.lnk")) {
        MessageBoxW(owner, L"无法定位\"发送到\"目录。", FST_APP_TITLE, MB_OK | MB_ICONERROR);
        return;
    }
    hr = CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&sl);
    if (SUCCEEDED(hr)) {
        sl->lpVtbl->SetPath(sl, exe);
        sl->lpVtbl->SetDescription(sl, L"统计文件夹大小并写入文件夹名");
        hr = sl->lpVtbl->QueryInterface(sl, &IID_IPersistFile, (void **)&pf);
        if (SUCCEEDED(hr)) {
            hr = pf->lpVtbl->Save(pf, lnk, TRUE);
            pf->lpVtbl->Release(pf);
        }
        sl->lpVtbl->Release(sl);
    }
    if (SUCCEEDED(hr))
        MessageBoxW(owner, L"已添加到\"发送到\"菜单。\n\n"
                            L"在资源管理器中多选文件夹 → 右键 → 发送到 → folder-size-tagger。",
                    FST_APP_TITLE, MB_OK | MB_ICONINFORMATION);
    else
        MessageBoxW(owner, L"创建快捷方式失败。", FST_APP_TITLE, MB_OK | MB_ICONERROR);
}

void ActionsOpenLogs(HWND owner)
{
    WCHAR dir[MAX_PATH * 2];

    if (JournalDir(dir, MAX_PATH * 2))
        ShellExecuteW(owner, L"open", dir, NULL, NULL, SW_SHOWNORMAL);
    else
        MessageBoxW(owner, L"无法定位日志目录。", FST_APP_TITLE, MB_OK | MB_ICONERROR);
}

/* ---------- 列表右键 ---------- */

void ActionsOpenSelectedFolder(void)
{
    int row = ListView_GetNextItem(g_app.hList, -1, LVNI_SELECTED);
    int idx = ViewsRowToIndex(row);

    if (idx >= 0 && g_app.items[idx].path)
        ShellExecuteW(g_app.hMain, L"open", g_app.items[idx].path, NULL, NULL, SW_SHOWNORMAL);
}

void ActionsCopySelected(HWND owner, int what)
{
    WCHAR *buf;
    size_t cap = 4096;
    int row;
    HGLOBAL h;
    void *dst;

    buf = (WCHAR *)malloc(cap * sizeof(WCHAR));
    if (!buf)
        return;
    buf[0] = 0;
    for (row = ListView_GetNextItem(g_app.hList, -1, LVNI_SELECTED); row >= 0;
         row = ListView_GetNextItem(g_app.hList, row, LVNI_SELECTED)) {
        int idx = ViewsRowToIndex(row);
        const FolderItem *it;
        size_t need;

        if (idx < 0)
            continue;
        it = &g_app.items[idx];
        need = wcslen(buf) + wcslen(it->path) + 64 + 4;
        if (need + 1 > cap) {
            WCHAR *nb;

            while (cap < need + 1)
                cap *= 2;
            nb = (WCHAR *)realloc(buf, cap * sizeof(WCHAR));
            if (!nb)
                break;
            buf = nb;
        }
        wcscat(buf, it->path);
        if (what == 1 && it->sizeText[0]) {
            wcscat(buf, L"\t");
            wcscat(buf, it->sizeText);
        }
        wcscat(buf, L"\r\n");
    }
    if (!buf[0]) {
        free(buf);
        return;
    }
    h = GlobalAlloc(GMEM_MOVEABLE, (wcslen(buf) + 1) * sizeof(WCHAR));
    dst = h ? GlobalLock(h) : NULL;
    if (dst) {
        memcpy(dst, buf, (wcslen(buf) + 1) * sizeof(WCHAR));
        GlobalUnlock(h);
        if (OpenClipboard(owner)) {
            EmptyClipboard();
            SetClipboardData(CF_UNICODETEXT, h); /* 成功后内存归剪贴板所有 */
            CloseClipboard();
        } else {
            GlobalFree(h);
        }
    } else if (h) {
        GlobalFree(h);
    }
    free(buf);
}

void ActionsListContextMenu(HWND owner, int x, int y)
{
    HMENU menu = CreatePopupMenu();
    int idx = ViewsRowToIndex(ListView_GetNextItem(g_app.hList, -1, LVNI_SELECTED));
    UINT gray = idx >= 0 ? 0 : MF_GRAYED;
    int cmd;

    if (!menu)
        return;
    AppendMenuW(menu, MF_STRING | gray, IDM_LIST_OPEN, L"打开文件夹");
    AppendMenuW(menu, MF_STRING | gray, IDM_LIST_COPY, L"复制路径与大小");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING | (g_app.busy ? MF_GRAYED : 0), IDM_LIST_REMOVE, L"从列表移除选中行");
    SetMenuDefaultItem(menu, IDM_LIST_OPEN, FALSE);
    cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, x, y, 0, owner, NULL);
    DestroyMenu(menu);
    if (cmd == IDM_LIST_OPEN)
        ActionsOpenSelectedFolder();
    else if (cmd == IDM_LIST_COPY)
        ActionsCopySelected(owner, 1);
    else if (cmd == IDM_LIST_REMOVE)
        ActionsRemoveSelected();
}
