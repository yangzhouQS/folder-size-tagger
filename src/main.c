/* main.c - 程序入口：无头 CLI 分发、配置加载、COM 初始化、单实例参数转交、消息循环 */
#include "common.h"
#include <commctrl.h>
#include <objbase.h> /* CoInitializeEx（WIN32_LEAN_AND_MEAN 不会自动带入 ole2.h） */
#include <shellapi.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "app.h"
#include "cli.h"
#include "config.h"
#include "gui.h"
#include "actions.h"
#include "worker.h"
#include "wstr.h"

#define SINGLE_INSTANCE_MUTEX L"Local\\folder-size-tagger-single"

/* 8 位十六进制，不依赖格式化函数 */
static void PutHex(char **p, unsigned long v)
{
    int i;

    for (i = 7; i >= 0; i--) {
        int d = (int)((v >> (i * 4)) & 15);

        **p = (char)(d < 10 ? '0' + d : 'A' + d - 10);
        (*p)++;
    }
}

/* 未处理异常捕获：写到 exe 旁 crash.txt（异常码 + 地址），便于定位静默退出 */
static LONG WINAPI CrashTrap(EXCEPTION_POINTERS *ep)
{
    WCHAR path[MAX_PATH * 2], exe[MAX_PATH];
    WCHAR *slash;
    HANDLE h;
    char a[64], *p = a;

    if (!GetModuleFileNameW(NULL, exe, MAX_PATH))
        return EXCEPTION_EXECUTE_HANDLER;
    slash = wcsrchr(exe, L'\\');
    if (!slash)
        return EXCEPTION_EXECUTE_HANDLER;
    *slash = 0;
    if (!WcsCopy(path, MAX_PATH * 2, exe) || !WcsAppend(path, MAX_PATH * 2, L"\\crash.txt"))
        return EXCEPTION_EXECUTE_HANDLER;
    h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD w;

        memcpy(p, "code=", 5);
        p += 5;
        PutHex(&p, (unsigned long)ep->ExceptionRecord->ExceptionCode);
        memcpy(p, " addr=", 6);
        p += 6;
        PutHex(&p, (unsigned long)(ULONG_PTR)ep->ExceptionRecord->ExceptionAddress);
        *p++ = '\r';
        *p++ = '\n';
        WriteFile(h, a, (DWORD)(p - a), &w, NULL);
        CloseHandle(h);
    }
    return EXCEPTION_EXECUTE_HANDLER;
}

/* 启动参数里不是开关的路径（malloc 数组，调用方 FreePathList） */
static size_t CollectLaunchPaths(WCHAR ***out)
{
    int argc = 0, i;
    WCHAR **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    size_t n = 0, cap = 0;

    *out = NULL;
    if (!argv)
        return 0;
    for (i = 1; i < argc; i++) {
        if (argv[i][0] == L'/' || argv[i][0] == L'-')
            continue;
        if (n == cap) {
            WCHAR **b;
            size_t newCap = cap ? cap * 2 : 8;

            b = (WCHAR **)realloc(*out, newCap * sizeof(WCHAR *));
            if (!b)
                break;
            *out = b;
            cap = newCap;
        }
        (*out)[n] = _wcsdup(argv[i]);
        if ((*out)[n])
            n++;
    }
    LocalFree(argv);
    return n;
}

static void FreePathList(WCHAR **list, size_t n)
{
    size_t i;

    for (i = 0; i < n; i++)
        free(list[i]);
    free(list);
}

/* 已有实例：把启动参数（多个路径以 '\n' 分隔）转交给它的主窗口 */
static void ForwardTo(HWND target, WCHAR **paths, size_t n)
{
    size_t i, total = 1;
    WCHAR *buf;
    COPYDATASTRUCT cds;

    if (IsIconic(target))
        ShowWindow(target, SW_RESTORE);
    else
        ShowWindow(target, SW_SHOW);
    SetForegroundWindow(target);
    if (!n)
        return;
    for (i = 0; i < n; i++)
        total += wcslen(paths[i]) + 1;
    buf = (WCHAR *)malloc(total * sizeof(WCHAR));
    if (!buf)
        return;
    buf[0] = 0;
    for (i = 0; i < n; i++) {
        if (i)
            wcscat(buf, L"\n");
        wcscat(buf, paths[i]);
    }
    cds.dwData = FST_CD_ADD_PATH;
    cds.cbData = (DWORD)((wcslen(buf) + 1) * sizeof(WCHAR));
    cds.lpData = buf;
    SendMessageTimeoutW(target, WM_COPYDATA, (WPARAM)NULL, (LPARAM)&cds,
                        SMTO_ABORTIFHUNG, 5000, NULL);
    free(buf);
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE hPrev, PWSTR cmdLine, int nCmdShow)
{
    HANDLE hMutex;
    HWND existing;
    WCHAR **launch = NULL;
    size_t launchCount;
    MSG msg;
    int cli;

    (void)hPrev;
    (void)cmdLine;

    SetUnhandledExceptionFilter(CrashTrap);

    /* /list /apply /undo /strip：无头模式，输出后退出 */
    cli = CliDispatch();
    if (cli >= 0)
        return cli;

    ConfigLoad();
    launchCount = CollectLaunchPaths(&launch);

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    /* 单实例：已打开时把参数转交给已有窗口 */
    hMutex = CreateMutexW(NULL, TRUE, SINGLE_INSTANCE_MUTEX);
    if (hMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        existing = FindWindowW(MAIN_WINDOW_CLASS, NULL);
        if (existing)
            ForwardTo(existing, launch, launchCount);
        FreePathList(launch, launchCount);
        CloseHandle(hMutex);
        CoUninitialize();
        return 0;
    }

    {
        INITCOMMONCONTROLSEX icc;

        icc.dwSize = sizeof(icc);
        icc.dwICC = ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES;
        InitCommonControlsEx(&icc);
    }

    if (!GuiCreateMain(hInst, nCmdShow)) {
        FreePathList(launch, launchCount);
        if (hMutex)
            CloseHandle(hMutex);
        CoUninitialize();
        return 1;
    }

    /* 带路径启动（拖到 exe 图标上 / "发送到"）：入列并自动统计，不自动改名 */
    if (launchCount)
        ActionsAddPaths(launch, launchCount);
    else
        free(launch);

    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (!IsDialogMessageW(g_app.hMain, &msg)) { /* 支持 Tab 键在控件间移动 */
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (hMutex)
        CloseHandle(hMutex);
    CoUninitialize();
    return (int)msg.wParam;
}
