/* worker.c - 后台线程：统计 / 执行 / 撤销 / 去掉后缀；结果经 WM_APP_WORK 投递回 UI 线程
 * 约定：工作期间 UI 线程不修改 g_app.items；工作线程直接把结果写入对应项，
 *       行的重绘与状态栏更新只由 UI 线程在收到 WorkMsg 后进行。
 */
#include "common.h"
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "app.h"
#include "resource.h"
#include "views.h"
#include "worker.h"
#include "item.h"
#include "journal.h"
#include "path.h"
#include "rename.h"
#include "wstr.h"

static HANDLE s_thread = NULL;
static volatile LONG s_cancel = 0;
static int s_cur = -1;       /* 当前处理的下标（进度显示） */
static DWORD s_lastTick = 0; /* 进度消息节流 */

static void PostMsg(const WorkMsg *m)
{
    WorkMsg *copy = (WorkMsg *)malloc(sizeof(WorkMsg));

    if (!copy)
        return;
    memcpy(copy, m, sizeof(*m));
    if (!PostMessageW(g_app.hMain, WM_APP_WORK, 0, (LPARAM)copy))
        free(copy);
}

static void PostItem(int index, const FolderItem *it, DWORD err, const char *errName)
{
    WorkMsg m;

    ZeroMemory(&m, sizeof(m));
    m.index = index;
    m.error = err;
    m.status = it->status;
    m.scan.bytes = it->bytes;
    m.scan.files = it->files;
    m.scan.dirs = it->dirs;
    m.scan.denied = it->denied;
    m.scan.linksSkipped = it->linksSkipped;
    m.scan.partial = it->partial;
    m.scan.newestWrite = it->newestWrite;
    WcsCopy(m.message, FST_MSG_LEN, it->message);
    if (errName) {
        strncpy(m.errorName, errName, sizeof(m.errorName) - 1);
        m.errorName[sizeof(m.errorName) - 1] = 0;
    }
    PostMsg(&m);
}

/* 扫描进度回调：最多每 200ms 投递一次 */
static void OnProgress(void *ctx, const ScanResult *soFar)
{
    DWORD now = GetTickCount();
    WorkMsg m;

    (void)ctx;
    if (now - s_lastTick < 200)
        return;
    s_lastTick = now;
    ZeroMemory(&m, sizeof(m));
    m.index = -2;
    m.total = s_cur;
    m.scan = *soFar;
    PostMsg(&m);
}

static BOOL Cancelled(void)
{
    return InterlockedCompareExchange(&s_cancel, 0, 0) != 0;
}

static DWORD WINAPI ThreadProc(LPVOID param)
{
    WorkKind kind = (WorkKind)(INT_PTR)param;
    WorkMsg done;
    ItemCtl ctl;
    size_t i;

    ZeroMemory(&ctl, sizeof(ctl));
    ctl.cancel = &s_cancel;
    ctl.progress = OnProgress;
    ZeroMemory(&done, sizeof(done));
    done.index = -1;
    s_cur = -1;
    s_lastTick = 0;

    switch (kind) {
    case WK_SCAN:
        for (i = 0; i < g_app.count; i++) {
            DWORD err;
            WorkMsg m;

            if (Cancelled())
                break;
            s_cur = (int)i;
            ZeroMemory(&m, sizeof(m));
            m.index = (int)i;
            m.status = ST_SCANNING;
            PostMsg(&m); /* 让该行显示"扫描中…" */
            err = ItemEvaluate(&g_app.items[i], &ctl);
            if (err == ERROR_CANCELLED)
                break;
            done.total++;
            PostItem((int)i, &g_app.items[i], err, err ? "scan_failed" : NULL);
        }
        break;

    case WK_APPLY: {
        size_t n = g_app.count, *order = (size_t *)malloc((n ? n : 1) * sizeof(size_t));

        g_app.logPath[0] = 0;
        if (!JournalOpen(g_app.logPath, MAX_PATH * 2)) {
            /* 没有撤销保障不改名 */
            WcsCopy(done.message, FST_MSG_LEN,
                    L"无法创建操作日志（exe 目录与 %LOCALAPPDATA% 都不可写），已取消执行。");
            done.fail = 1;
            free(order);
            break;
        }
        /* 可执行行按路径深度从深到浅：先改内层，避免外层改名后内层路径失效 */
        for (i = 0; i < n; i++)
            order[i] = i;
        for (i = 1; i < n; i++) {
            size_t key = order[i];
            int kd = PathDepth(g_app.items[key].path);
            size_t j = i;

            while (j > 0 && PathDepth(g_app.items[order[j - 1]].path) < kd) {
                order[j] = order[j - 1];
                j--;
            }
            order[j] = key;
        }
        for (i = 0; i < n; i++) {
            FolderItem *it = &g_app.items[order[i]];
            DWORD err;

            if (Cancelled())
                break;
            if (!it->checked || !ItemCanCheck(it)) {
                done.skip++;
                continue;
            }
            s_cur = (int)order[i];
            err = ItemApply(it, g_app.logPath);
            if (err == 0)
                done.ok++;
            else
                done.fail++;
            PostItem((int)order[i], it, err, err ? RenameErrorName(err) : NULL);
        }
        free(order);
        break;
    }

    case WK_STRIP:
        g_app.logPath[0] = 0;
        if (!JournalOpen(g_app.logPath, MAX_PATH * 2)) {
            WcsCopy(done.message, FST_MSG_LEN, L"无法创建操作日志，已取消执行。");
            done.fail = 1;
            break;
        }
        for (i = 0; i < g_app.count; i++) {
            FolderItem *it = &g_app.items[i];
            DWORD err;

            if (Cancelled())
                break;
            if (!it->checked || it->status == ST_MISSING || it->status == ST_SKIP_SYSTEM) {
                done.skip++;
                continue;
            }
            err = ItemStrip(it, g_app.logPath);
            if (err == 0) {
                if (it->status == ST_RENAMED)
                    done.ok++;
                else
                    done.skip++; /* 本来就没有后缀 */
            } else {
                done.fail++;
            }
            PostItem((int)i, it, err, err ? RenameErrorName(err) : NULL);
        }
        break;

    case WK_UNDO: {
        WCHAR src[MAX_PATH * 2];
        int restored = 0, skipped = 0, failed = 0;

        src[0] = 0;
        if (!JournalLatest(src, MAX_PATH * 2)) {
            WcsCopy(done.message, FST_MSG_LEN, L"找不到可撤销的操作日志");
            done.fail = 1;
            break;
        }
        g_app.logPath[0] = 0;
        if (!JournalUndo(src, g_app.logPath, MAX_PATH * 2, &restored, &skipped, &failed)) {
            WcsCopy(done.message, FST_MSG_LEN, L"撤销失败：日志不可读，或无法创建新的日志文件");
            g_app.logPath[0] = 0;
            done.fail = failed + 1;
            break;
        }
        done.ok = restored;
        done.skip = skipped;
        done.fail = failed;
        break;
    }
    }

    PostMsg(&done);
    return 0;
}

void WorkerStart(WorkKind kind)
{
    if (s_thread)
        return;
    InterlockedExchange(&s_cancel, 0);
    g_app.busy = TRUE;
    s_thread = CreateThread(NULL, 0, ThreadProc, (LPVOID)(INT_PTR)kind, 0, NULL);
    if (!s_thread) {
        g_app.busy = FALSE;
        MessageBoxW(g_app.hMain, L"无法启动后台线程。", FST_APP_TITLE, MB_OK | MB_ICONERROR);
    }
    ViewsUpdateControls();
}

void WorkerCancel(void)
{
    InterlockedExchange(&s_cancel, 1);
}

void WorkerFinish(void)
{
    if (s_thread) {
        /* 线程投递结束消息后随即返回；稍等确保它真正退出再复用 s_cancel */
        WaitForSingleObject(s_thread, 2000);
        CloseHandle(s_thread);
        s_thread = NULL;
    }
    g_app.busy = FALSE;
    g_app.curIndex = -1;
    ViewsUpdateControls();
}

void WorkerShutdown(DWORD timeoutMs)
{
    if (!s_thread)
        return;
    InterlockedExchange(&s_cancel, 1);
    WaitForSingleObject(s_thread, timeoutMs);
    CloseHandle(s_thread);
    s_thread = NULL;
    g_app.busy = FALSE;
}
