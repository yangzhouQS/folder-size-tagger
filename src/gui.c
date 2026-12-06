/* gui.c - 主窗口外壳：控件创建、布局、字体、DPI、菜单、拖拽、参数转交、消息路由。
 * 数据渲染在 views.c，用户动作在 actions.c，后台任务在 worker.c。 */
#include "common.h"
#include <commctrl.h>
#include <shellapi.h>
#include <stdlib.h>
#include <wchar.h>

#include "app.h"
#include "resource.h"
#include "gui.h"
#include "views.h"
#include "actions.h"
#include "worker.h"
#include "config.h"
#include "wstr.h"

#ifndef WM_DPICHANGED
#define WM_DPICHANGED 0x02E0
#endif

#define IDL_PATTERN 9001
#define IDL_UNIT    9002
#define IDL_ROUND   9003
#define IDL_HINT    9004

/* 全局应用上下文（app.h 中声明，供 views/actions/worker 共享） */
App g_app;

static BOOL s_closing = FALSE;

static HWND MkBtn(HWND parent, const WCHAR *text, int id, BOOL visible)
{
    return CreateWindowExW(0, L"BUTTON", text,
                           WS_CHILD | (visible ? WS_VISIBLE : 0) | WS_TABSTOP | BS_PUSHBUTTON,
                           0, 0, 10, 10, parent, (HMENU)(INT_PTR)id, g_app.hInst, NULL);
}

static HWND MkLabel(HWND parent, const WCHAR *text, int id, DWORD extraStyle)
{
    return CreateWindowExW(0, L"STATIC", text,
                           WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE | extraStyle,
                           0, 0, 10, 10, parent, (HMENU)(INT_PTR)id, g_app.hInst, NULL);
}

static HWND MkChk(HWND parent, const WCHAR *text, int id)
{
    return CreateWindowExW(0, L"BUTTON", text,
                           WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                           0, 0, 10, 10, parent, (HMENU)(INT_PTR)id, g_app.hInst, NULL);
}

static HWND MkCombo(HWND parent, int id, const WCHAR *const *items, const int *values, int n)
{
    HWND c = CreateWindowExW(0, L"COMBOBOX", NULL,
                             WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
                             0, 0, 10, 220, parent, (HMENU)(INT_PTR)id, g_app.hInst, NULL);
    int i;

    for (i = 0; i < n; i++) {
        SendMessageW(c, CB_ADDSTRING, 0, (LPARAM)items[i]);
        SendMessageW(c, CB_SETITEMDATA, (WPARAM)i, (LPARAM)values[i]);
    }
    SendMessageW(c, CB_SETCURSEL, 0, 0);
    return c;
}

/* ---------------- 基础 UI ---------------- */

static void CreateFontScaled(void)
{
    if (g_app.hFont)
        DeleteObject(g_app.hFont);
    g_app.hFont = CreateFontW(-AppScale(12), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                              OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                              DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
}

static void ApplyFonts(void)
{
    HWND targets[22];
    int n = 0, i;

    targets[n++] = g_app.hBtnPick;
    targets[n++] = g_app.hBtnImport;
    targets[n++] = g_app.hBtnRemove;
    targets[n++] = g_app.hBtnClear;
    targets[n++] = g_app.hBtnCheckAll;
    targets[n++] = g_app.hBtnUncheckAll;
    targets[n++] = g_app.hBtnScan;
    targets[n++] = g_app.hEdPattern;
    targets[n++] = g_app.hCbUnit;
    targets[n++] = g_app.hCbRound;
    targets[n++] = g_app.hChkSkip;
    targets[n++] = g_app.hChkProtect;
    targets[n++] = g_app.hBtnCancel;
    targets[n++] = g_app.hBtnApply;
    targets[n++] = g_app.hBtnUndo;
    targets[n++] = g_app.hBtnStrip;
    targets[n++] = g_app.hList;
    targets[n++] = g_app.hStatus;
    targets[n++] = GetDlgItem(g_app.hMain, IDL_PATTERN);
    targets[n++] = GetDlgItem(g_app.hMain, IDL_UNIT);
    targets[n++] = GetDlgItem(g_app.hMain, IDL_ROUND);
    targets[n++] = GetDlgItem(g_app.hMain, IDL_HINT);
    for (i = 0; i < n; i++)
        if (targets[i])
            SendMessageW(targets[i], WM_SETFONT, (WPARAM)g_app.hFont, TRUE);
}

static void Layout(HWND hwnd)
{
    RECT rc;
    int pad, btnH, y, x, y1, y3, statusH, h, w;

    if (!g_app.hList)
        return;
    GetClientRect(hwnd, &rc);
    pad = AppScale(8);
    btnH = AppScale(30);
    w = rc.right;

    /* 第一行：左侧工具，右侧 勾选控制 + 开始统计 */
    y = pad;
    x = pad;
    MoveWindow(g_app.hBtnPick, x, y, AppScale(110), btnH, TRUE);
    x += AppScale(110) + pad;
    MoveWindow(g_app.hBtnImport, x, y, AppScale(130), btnH, TRUE);
    x += AppScale(130) + pad;
    MoveWindow(g_app.hBtnRemove, x, y, AppScale(70), btnH, TRUE);
    x += AppScale(70) + pad;
    MoveWindow(g_app.hBtnClear, x, y, AppScale(70), btnH, TRUE);
    x = w - pad - AppScale(90);
    MoveWindow(g_app.hBtnScan, x, y, AppScale(90), btnH, TRUE);
    x -= AppScale(90) + pad;
    MoveWindow(g_app.hBtnUncheckAll, x, y, AppScale(90), btnH, TRUE);
    x -= AppScale(90) + pad;
    MoveWindow(g_app.hBtnCheckAll, x, y, AppScale(90), btnH, TRUE);

    statusH = 0;
    if (g_app.hStatus) {
        RECT rs;

        SendMessageW(g_app.hStatus, WM_SIZE, 0, 0);
        GetWindowRect(g_app.hStatus, &rs);
        statusH = rs.bottom - rs.top;
    }

    /* 底部两行：选项行、动作行 */
    y3 = rc.bottom - statusH - pad - btnH - pad - btnH;
    x = pad;
    MoveWindow(GetDlgItem(hwnd, IDL_PATTERN), x, y3, AppScale(28), btnH, TRUE);
    x += AppScale(28);
    MoveWindow(g_app.hEdPattern, x, y3 + AppScale(3), AppScale(84), btnH - AppScale(6), TRUE);
    x += AppScale(84) + pad;
    MoveWindow(GetDlgItem(hwnd, IDL_UNIT), x, y3, AppScale(28), btnH, TRUE);
    x += AppScale(28);
    MoveWindow(g_app.hCbUnit, x, y3 + AppScale(3), AppScale(96), btnH - AppScale(6) + AppScale(200), TRUE);
    x += AppScale(96) + pad;
    MoveWindow(GetDlgItem(hwnd, IDL_ROUND), x, y3, AppScale(28), btnH, TRUE);
    x += AppScale(28);
    MoveWindow(g_app.hCbRound, x, y3 + AppScale(3), AppScale(86), btnH - AppScale(6) + AppScale(200), TRUE);
    x += AppScale(86) + pad;
    MoveWindow(g_app.hChkSkip, x, y3, AppScale(150), btnH, TRUE);
    x += AppScale(150) + pad;
    MoveWindow(g_app.hChkProtect, x, y3, AppScale(110), btnH, TRUE);

    y = y3 + btnH + pad;
    {
        HWND hint = GetDlgItem(hwnd, IDL_HINT);
        int rightW = (g_app.busy ? AppScale(90) + pad : 0) + AppScale(120) + AppScale(100) +
                     AppScale(100) + pad * 3;
        int hintW = w - pad * 2 - rightW - pad;

        if (hint) {
            if (hintW > AppScale(120)) {
                ShowWindow(hint, SW_SHOW);
                MoveWindow(hint, pad, y, hintW, btnH, TRUE);
            } else {
                ShowWindow(hint, SW_HIDE);
            }
        }
    }
    x = w - pad;
    if (g_app.busy) {
        ShowWindow(g_app.hBtnCancel, SW_SHOW);
        x -= AppScale(90);
        MoveWindow(g_app.hBtnCancel, x, y, AppScale(90), btnH, TRUE);
        x -= pad;
    } else {
        ShowWindow(g_app.hBtnCancel, SW_HIDE);
    }
    x -= AppScale(100);
    MoveWindow(g_app.hBtnStrip, x, y, AppScale(100), btnH, TRUE);
    x -= AppScale(100) + pad;
    MoveWindow(g_app.hBtnUndo, x, y, AppScale(100), btnH, TRUE);
    x -= AppScale(100) + pad;
    MoveWindow(g_app.hBtnApply, x, y, AppScale(120), btnH, TRUE);

    /* 列表 */
    y1 = pad + btnH + pad;
    h = y3 - pad - y1;
    if (h < 0)
        h = 0;
    MoveWindow(g_app.hList, pad, y1, (w - pad * 2) > 0 ? (w - pad * 2) : 0, h, TRUE);
    ViewsFitLastColumn();
}

void GuiRelayout(void)
{
    if (g_app.hMain && !s_closing)
        Layout(g_app.hMain);
}

static void CreateControls(HWND hwnd)
{
    static const WCHAR *const kUnitText[] = { L"自动 (G/M)", L"始终 G", L"始终 M", L"字节" };
    static const int kUnitVal[] = { UNIT_AUTO, UNIT_G, UNIT_M, UNIT_BYTES };
    static const WCHAR *const kRoundText[] = { L"截断", L"四舍五入" };
    static const int kRoundVal[] = { ROUND_TRUNC, ROUND_ROUND };

    g_app.hBtnPick = MkBtn(hwnd, L"选择文件夹…", IDC_BTN_PICK, TRUE);
    g_app.hBtnImport = MkBtn(hwnd, L"导入子文件夹…", IDC_BTN_IMPORT, TRUE);
    g_app.hBtnRemove = MkBtn(hwnd, L"移除", IDC_BTN_REMOVE, TRUE);
    g_app.hBtnClear = MkBtn(hwnd, L"清空", IDC_BTN_CLEAR, TRUE);
    g_app.hBtnCheckAll = MkBtn(hwnd, L"全部勾选", IDC_BTN_CHECKALL, TRUE);
    g_app.hBtnUncheckAll = MkBtn(hwnd, L"全部取消", IDC_BTN_UNCHECKALL, TRUE);
    g_app.hBtnScan = MkBtn(hwnd, L"开始统计", IDC_BTN_SCAN, TRUE);
    g_app.hBtnCancel = MkBtn(hwnd, L"取消", IDC_BTN_CANCEL, FALSE);
    g_app.hBtnApply = MkBtn(hwnd, L"执行重命名", IDC_BTN_APPLY, TRUE);
    g_app.hBtnUndo = MkBtn(hwnd, L"撤销上次", IDC_BTN_UNDO, TRUE);
    g_app.hBtnStrip = MkBtn(hwnd, L"去掉后缀", IDC_BTN_STRIP, TRUE);

    MkLabel(hwnd, L"后缀", IDL_PATTERN, 0);
    g_app.hEdPattern = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", g_set.pattern,
                                       WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                                       0, 0, 10, 10, hwnd, (HMENU)(INT_PTR)IDC_ED_PATTERN,
                                       g_app.hInst, NULL);
    SendMessageW(g_app.hEdPattern, EM_SETLIMITTEXT, 24, 0);
    MkLabel(hwnd, L"单位", IDL_UNIT, 0);
    g_app.hCbUnit = MkCombo(hwnd, IDC_CB_UNIT, kUnitText, kUnitVal, 4);
    MkLabel(hwnd, L"取整", IDL_ROUND, 0);
    g_app.hCbRound = MkCombo(hwnd, IDC_CB_ROUND, kRoundText, kRoundVal, 2);
    g_app.hChkSkip = MkChk(hwnd, L"下载中/刚改动的跳过", IDC_CHK_SKIP);
    g_app.hChkProtect = MkChk(hwnd, L"跳过系统目录", IDC_CHK_PROTECT);
    MkLabel(hwnd, L"只改文件夹名字，不改内容；每次执行都写日志，可撤销。", IDL_HINT, SS_ENDELLIPSIS);

    g_app.hList = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEW, NULL,
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SHOWSELALWAYS,
                                  0, 0, 100, 100, hwnd, (HMENU)(INT_PTR)IDC_LIST, g_app.hInst, NULL);
    ListView_SetExtendedListViewStyle(g_app.hList,
                                      LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);

    g_app.hStatus = CreateWindowExW(0, STATUSCLASSNAME, NULL, WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP,
                                    0, 0, 0, 0, hwnd, (HMENU)(INT_PTR)7, g_app.hInst, NULL);
}

static void CreateMenuBar(HWND hwnd)
{
    HMENU bar = CreateMenu(), file = CreatePopupMenu(), tool = CreatePopupMenu();

    if (!bar || !file || !tool)
        return;
    AppendMenuW(file, MF_STRING, IDM_FILE_CLEAR, L"清空列表");
    AppendMenuW(file, MF_SEPARATOR, 0, NULL);
    AppendMenuW(file, MF_STRING, IDM_FILE_EXIT, L"退出");
    AppendMenuW(tool, MF_STRING, IDM_TOOL_SENDTO, L"添加到资源管理器\"发送到\"菜单");
    AppendMenuW(tool, MF_STRING, IDM_TOOL_OPENLOGS, L"打开日志目录");
    AppendMenuW(bar, MF_POPUP, (UINT_PTR)file, L"文件(&F)");
    AppendMenuW(bar, MF_POPUP, (UINT_PTR)tool, L"工具(&T)");
    SetMenu(hwnd, bar);
}

/* 选项变化：先保存；确有变化时重新统计，让"新名称"按新规则刷新 */
static void OnOptionsChanged(HWND hwnd)
{
    Settings before = g_set;
    BOOL changed;

    if (s_closing || !ActionsReadOptions(hwnd))
        return;
    changed = wcscmp(before.pattern, g_set.pattern) != 0 || before.unit != g_set.unit ||
              before.round != g_set.round || before.skipPartial != g_set.skipPartial ||
              before.protectSystemDirs != g_set.protectSystemDirs;
    if (changed && g_app.count && !g_app.busy)
        ActionsScan();
}

/* ---------------- 消息处理 ---------------- */

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE:
        g_app.hMain = hwnd;
        CreateFontScaled();
        CreateControls(hwnd);
        CreateMenuBar(hwnd);
        ApplyFonts();
        Layout(hwnd);
        ViewsInitColumns();
        ViewsFitLastColumn();
        ActionsSyncOptions();
        DragAcceptFiles(hwnd, TRUE);
        ViewsUpdateControls();
        ViewsUpdateStatus(NULL);
        return 0;

    case WM_SIZE:
        Layout(hwnd);
        ViewsUpdateStatus(NULL);
        return 0;

    case WM_GETMINMAXINFO: {
        MINMAXINFO *mmi = (MINMAXINFO *)lp;

        mmi->ptMinTrackSize.x = AppScale(720);
        mmi->ptMinTrackSize.y = AppScale(480);
        return 0;
    }

    case WM_DPICHANGED: {
        RECT *sug = (RECT *)lp; /* 系统建议的新窗口矩形 */

        g_app.dpi = HIWORD(wp);
        CreateFontScaled();
        ApplyFonts();
        if (sug)
            SetWindowPos(hwnd, NULL, sug->left, sug->top, sug->right - sug->left,
                         sug->bottom - sug->top, SWP_NOZORDER | SWP_NOACTIVATE);
        ViewsInitColumns();
        Layout(hwnd);
        ViewsRefreshAll();
        return 0;
    }

    case WM_COMMAND:
        if (HIWORD(wp) == EN_KILLFOCUS && LOWORD(wp) == IDC_ED_PATTERN) {
            OnOptionsChanged(hwnd);
            return 0;
        }
        if (HIWORD(wp) == CBN_SELCHANGE && (LOWORD(wp) == IDC_CB_UNIT || LOWORD(wp) == IDC_CB_ROUND)) {
            OnOptionsChanged(hwnd);
            return 0;
        }
        if (HIWORD(wp) == BN_CLICKED && (LOWORD(wp) == IDC_CHK_SKIP || LOWORD(wp) == IDC_CHK_PROTECT)) {
            OnOptionsChanged(hwnd);
            return 0;
        }
        switch (LOWORD(wp)) {
        case IDC_BTN_PICK:       ActionsPickFolders(hwnd); break;
        case IDC_BTN_IMPORT:     ActionsImportChildren(hwnd); break;
        case IDC_BTN_REMOVE:     ActionsRemoveSelected(); break;
        case IDC_BTN_CLEAR:
        case IDM_FILE_CLEAR:     ActionsClear(); break;
        case IDC_BTN_CHECKALL:   ActionsCheckAll(TRUE); break;
        case IDC_BTN_UNCHECKALL: ActionsCheckAll(FALSE); break;
        case IDC_BTN_SCAN:       ActionsScan(); break;
        case IDC_BTN_CANCEL:     ActionsCancel(); break;
        case IDC_BTN_APPLY:      ActionsApply(hwnd); break;
        case IDC_BTN_UNDO:       ActionsUndo(hwnd); break;
        case IDC_BTN_STRIP:      ActionsStrip(hwnd); break;
        case IDM_TOOL_SENDTO:    ActionsSendToInstall(hwnd); break;
        case IDM_TOOL_OPENLOGS:  ActionsOpenLogs(hwnd); break;
        case IDM_FILE_EXIT:
            s_closing = TRUE;
            DestroyWindow(hwnd);
            break;
        default:
            break;
        }
        return 0;

    case WM_NOTIFY: {
        LPNMHDR hdr = (LPNMHDR)lp;

        if (hdr && hdr->idFrom == IDC_LIST) {
            switch (hdr->code) {
            case LVN_GETDISPINFO:
                ViewsOnGetDispInfo((NMLVDISPINFOW *)lp);
                return 0;
            case LVN_ITEMCHANGING:
                if (ViewsOnItemChanging((NMLISTVIEW *)lp)) {
                    SetWindowLongPtrW(hwnd, DWLP_MSGRESULT, (LONG_PTR)TRUE); /* 拒绝改变 */
                    return TRUE;
                }
                break;
            case LVN_ITEMCHANGED:
                ViewsOnItemChanged((NMLISTVIEW *)lp);
                return 0;
            case NM_DBLCLK:
                ActionsOpenSelectedFolder();
                return 0;
            default:
                break;
            }
        }
        break;
    }

    case WM_CONTEXTMENU:
        if ((HWND)wp == g_app.hList)
            ActionsListContextMenu(hwnd, (short)LOWORD(lp), (short)HIWORD(lp));
        return 0;

    case WM_DROPFILES: {
        HDROP drop = (HDROP)wp;
        UINT n = DragQueryFileW(drop, 0xFFFFFFFF, NULL, 0), i;
        WCHAR **list = (WCHAR **)calloc(n ? n : 1, sizeof(WCHAR *));

        if (list) {
            for (i = 0; i < n; i++) {
                UINT len = DragQueryFileW(drop, i, NULL, 0);

                list[i] = (WCHAR *)malloc((len + 1) * sizeof(WCHAR));
                if (list[i])
                    DragQueryFileW(drop, i, list[i], len + 1);
            }
            ActionsAddPaths(list, n); /* 接管数组内存（元素为 NULL 的会被跳过） */
        }
        DragFinish(drop);
        return 0;
    }

    case WM_COPYDATA: {
        /* 第二实例转交的启动参数：多个路径以 '\n' 分隔 */
        COPYDATASTRUCT *cds = (COPYDATASTRUCT *)lp;

        if (cds && cds->dwData == FST_CD_ADD_PATH && cds->cbData >= sizeof(WCHAR) && cds->lpData) {
            size_t cch = cds->cbData / sizeof(WCHAR);
            WCHAR *buf = (WCHAR *)malloc((cch + 1) * sizeof(WCHAR)), **list = NULL;

            if (buf) {
                memcpy(buf, cds->lpData, cds->cbData);
                buf[cch] = 0;
                {
                    size_t count = 1, k;
                    WCHAR *p;

                    for (p = buf; *p; p++)
                        if (*p == L'\n')
                            count++;
                    list = (WCHAR **)calloc(count, sizeof(WCHAR *));
                    if (list) {
                        WCHAR *start = buf;

                        for (k = 0; k < count; k++) {
                            WCHAR *q = start;

                            while (*q && *q != L'\n')
                                q++;
                            list[k] = (WCHAR *)malloc(((size_t)(q - start) + 1) * sizeof(WCHAR));
                            if (!list[k])
                                break;
                            memcpy(list[k], start, (size_t)(q - start) * sizeof(WCHAR));
                            list[k][q - start] = 0;
                            start = (*q == L'\n') ? q + 1 : q;
                        }
                        ActionsAddPaths(list, count);
                        list = NULL;
                    }
                }
                free(buf);
            }
            free(list);
        }
        return TRUE;
    }

    case WM_APP_WORK:
        ActionsOnWorkMsg((WorkMsg *)lp);
        return 0;

    case WM_CLOSE: {
        RECT rc;

        s_closing = TRUE;
        if (GetWindowRect(hwnd, &rc)) {
            g_set.winW = (rc.right - rc.left) * 96 / g_app.dpi;
            g_set.winH = (rc.bottom - rc.top) * 96 / g_app.dpi;
            if (g_set.winW < 720)
                g_set.winW = 720;
            if (g_set.winH < 480)
                g_set.winH = 480;
            ConfigSave();
        }
        WorkerShutdown(3000);
        DestroyWindow(hwnd);
        return 0;
    }

    case WM_DESTROY:
        WorkerShutdown(2000);
        ViewsClearAll();
        if (g_app.hFont) {
            DeleteObject(g_app.hFont);
            g_app.hFont = NULL;
        }
        PostQuitMessage(0);
        return 0;

    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ---------------- 对外接口 ---------------- */

BOOL GuiCreateMain(HINSTANCE hInst, int nCmdShow)
{
    WNDCLASSEXW wc;
    HDC dc;

    g_app.hInst = hInst;
    dc = GetDC(NULL);
    g_app.dpi = GetDeviceCaps(dc, LOGPIXELSY);
    ReleaseDC(NULL, dc);
    g_app.curIndex = -1;

    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(IDI_APP));
    if (!wc.hIcon)
        wc.hIcon = LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
    wc.hIconSm = wc.hIcon;
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = MAIN_WINDOW_CLASS;

    if (!RegisterClassExW(&wc))
        return FALSE;
    CreateWindowExW(0, MAIN_WINDOW_CLASS, FST_APP_TITLE, WS_OVERLAPPEDWINDOW,
                    CW_USEDEFAULT, CW_USEDEFAULT, AppScale(g_set.winW), AppScale(g_set.winH),
                    NULL, NULL, hInst, NULL);
    if (!g_app.hMain)
        return FALSE;

    ShowWindow(g_app.hMain, nCmdShow);
    UpdateWindow(g_app.hMain);
    return TRUE;
}
