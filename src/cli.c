/* cli.c - 无头命令行模式实现：输出 UTF-8 JSON 到 stdout（支持管道/重定向，交互控制台时附加到父控制台）
 *   folder-size-tagger.exe /list  <文件夹...> [/parent <父目录>]      预览，不做任何改动
 *   folder-size-tagger.exe /apply <文件夹...> [/parent <父目录>] [/y]  改名并写日志
 *   folder-size-tagger.exe /strip <文件夹...> [/y]                    去掉大小后缀
 *   folder-size-tagger.exe /undo [/log <日志路径>]                     撤销最近一次操作
 * 退出码：0 成功 / 1 部分失败 / 2 参数错误
 */
#include "common.h"
#include <shellapi.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "cli.h"
#include "config.h"
#include "item.h"
#include "journal.h"
#include "path.h"
#include "rename.h"
#include "wstr.h"

/* ---------- 输出 ---------- */

static HANDLE s_out;
static char s_buf[1 << 16];
static size_t s_len;
static int s_exitCode = 0;

static void OutFlush(void)
{
    DWORD written = 0;

    if (!s_out || !s_len)
        return;
    WriteFile(s_out, s_buf, (DWORD)s_len, &written, NULL);
    s_len = 0;
}

static void OutCh(char c)
{
    if (s_len + 1 >= sizeof(s_buf))
        OutFlush();
    s_buf[s_len++] = c;
}

static void OutRaw(const char *s)
{
    while (*s)
        OutCh(*s++);
}

/* 宽字符 → UTF-8：nChars 为 1 或 2（代理对必须成对转换） */
static void OutW1(const WCHAR *s, int nChars)
{
    char tmp[8];
    int n = WideCharToMultiByte(CP_UTF8, 0, s, nChars, tmp, sizeof(tmp), NULL, NULL), i;

    for (i = 0; i < n; i++)
        OutCh(tmp[i]);
}

static BOOL IsHighSurrogate(WCHAR c)
{
    return c >= 0xD800 && c <= 0xDBFF;
}

static BOOL IsLowSurrogate(WCHAR c)
{
    return c >= 0xDC00 && c <= 0xDFFF;
}

/* JSON 字符串（转义引号、反斜杠、控制字符） */
static void JsonStr(const WCHAR *s)
{
    OutCh('"');
    for (; s && *s; s++) {
        switch (*s) {
        case L'"':  OutRaw("\\\""); break;
        case L'\\': OutRaw("\\\\"); break;
        case L'\n': OutRaw("\\n");  break;
        case L'\r': break;
        case L'\t': OutRaw("\\t");  break;
        default:
            if (*s < 0x20) {
                static const char hex[] = "0123456789abcdef";
                OutRaw("\\u00");
                OutCh(hex[(*s >> 4) & 15]);
                OutCh(hex[*s & 15]);
            } else if (IsHighSurrogate(*s) && IsLowSurrogate(s[1])) {
                OutW1(s, 2); /* 代理对成对输出，不能拆开 */
                s++;
            } else {
                OutW1(s, 1);
            }
            break;
        }
    }
    OutCh('"');
}

static void OutNum(unsigned long long v)
{
    char tmp[24];
    int n = 0, i;

    do {
        tmp[n++] = (char)('0' + (int)(v % 10));
        v /= 10;
    } while (v);
    for (i = 0; i < n; i++)
        OutCh(tmp[n - 1 - i]);
}

static void OutKey(const char *key)
{
    OutCh('"');
    OutRaw(key);
    OutRaw("\":");
}

/* 取标准输出：重定向/管道直接可用；交互控制台启动的界面程序需附加到父控制台 */
static BOOL OutInit(void)
{
    s_out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (s_out && s_out != INVALID_HANDLE_VALUE)
        return TRUE;
    if (!AttachConsole(ATTACH_PARENT_PROCESS))
        return FALSE;
    s_out = CreateFileW(L"CONOUT$", GENERIC_WRITE | GENERIC_READ,
                        FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    return s_out != INVALID_HANDLE_VALUE;
}

/* ---------- 参数 ---------- */

typedef enum { M_NONE = 0, M_LIST, M_APPLY, M_UNDO, M_STRIP } Mode;

typedef struct {
    Mode mode;
    BOOL yes;
    BOOL help;
    WCHAR **paths;
    size_t nPaths, capPaths;
    WCHAR *logArg;
} Args;

static BOOL AddPath(Args *a, const WCHAR *p)
{
    if (a->nPaths == a->capPaths) {
        size_t newCap = a->capPaths ? a->capPaths * 2 : 16;
        WCHAR **b = (WCHAR **)realloc(a->paths, newCap * sizeof(WCHAR *));

        if (!b)
            return FALSE;
        a->paths = b;
        a->capPaths = newCap;
    }
    a->paths[a->nPaths] = _wcsdup(p);
    if (!a->paths[a->nPaths])
        return FALSE;
    a->nPaths++;
    return TRUE;
}

/* /parent：把父目录的一级子目录全部加入 */
static BOOL AddParent(Args *a, const WCHAR *parent)
{
    WCHAR *norm = (WCHAR *)malloc(FST_MAX_PATH * sizeof(WCHAR));
    WCHAR **list = NULL;
    size_t n, i;
    BOOL ok = TRUE;

    if (!norm)
        return FALSE;
    if (PathNormalize(parent, norm, FST_MAX_PATH)) {
        n = PathListChildren(norm, &list);
        for (i = 0; i < n; i++)
            if (!AddPath(a, list[i]))
                ok = FALSE;
        PathFreeList(list, n);
    }
    free(norm);
    return ok;
}

/* 返回 1 = CLI 模式参数有效；0 = 不是 CLI 模式（无模式开关）；-1 = 用法错误 */
static int ParseArgs(int argc, WCHAR **argv, Args *a)
{
    int i;

    for (i = 1; i < argc; i++) {
        const WCHAR *s = argv[i];

        if (s[0] != L'/' && s[0] != L'-') {
            if (!AddPath(a, s))
                return -1;
            continue;
        }
        if (lstrcmpiW(s + 1, L"list") == 0) {
            a->mode = M_LIST;
        } else if (lstrcmpiW(s + 1, L"apply") == 0) {
            a->mode = M_APPLY;
        } else if (lstrcmpiW(s + 1, L"undo") == 0) {
            a->mode = M_UNDO;
        } else if (lstrcmpiW(s + 1, L"strip") == 0) {
            a->mode = M_STRIP;
        } else if (lstrcmpiW(s + 1, L"y") == 0) {
            a->yes = TRUE;
        } else if (lstrcmpiW(s + 1, L"?") == 0 || lstrcmpiW(s + 1, L"h") == 0 ||
                   lstrcmpiW(s + 1, L"help") == 0) {
            a->help = TRUE;
            return 1;
        } else if (lstrcmpiW(s + 1, L"parent") == 0) {
            if (i + 1 >= argc)
                return -1;
            if (!AddParent(a, argv[++i]))
                return -1;
        } else if (lstrcmpiW(s + 1, L"log") == 0) {
            if (i + 1 >= argc)
                return -1;
            a->logArg = _wcsdup(argv[++i]);
            if (!a->logArg)
                return -1;
        } else {
            return -1;
        }
    }
    return a->mode != M_NONE ? 1 : 0;
}

static void ArgsFree(Args *a)
{
    size_t i;

    for (i = 0; i < a->nPaths; i++)
        free(a->paths[i]);
    free(a->paths);
    free(a->logArg);
    ZeroMemory(a, sizeof(*a));
}

/* ---------- 列表项 ---------- */

typedef struct {
    FolderItem item;
    DWORD err;           /* 0 = 正常；否则为检查/统计/改名阶段的错误码 */
    const char *errName; /* err 对应的短名 */
} Row;

static const char *ProbeErrorName(DWORD e)
{
    if (e == ERROR_PATH_NOT_FOUND)
        return "path_not_found";
    if (e == ERROR_DIRECTORY)
        return "not_a_directory";
    return "access_denied";
}

/* 路径参数 → 行（不可用的路径也生成一行并带 error）。失败返回 0 且 *out 为 NULL */
static size_t BuildRows(const Args *a, Row **out)
{
    Row *rows;
    size_t i, n = 0;
    WCHAR *norm;

    *out = NULL;
    if (!a->nPaths)
        return 0;
    rows = (Row *)calloc(a->nPaths, sizeof(Row));
    norm = (WCHAR *)malloc(FST_MAX_PATH * sizeof(WCHAR));
    if (!rows || !norm) {
        free(rows);
        free(norm);
        return 0;
    }
    for (i = 0; i < a->nPaths; i++) {
        Row *r = &rows[n];
        DWORD e = ItemProbe(a->paths[i], norm, FST_MAX_PATH);

        if (!ItemInit(&r->item, e == 0 ? norm : a->paths[i]))
            continue;
        n++;
        if (e != 0) {
            r->err = e;
            r->errName = ProbeErrorName(e);
            r->item.status = (e == ERROR_PATH_NOT_FOUND) ? ST_MISSING : ST_FAILED;
            if (e == ERROR_PATH_NOT_FOUND)
                WcsCopy(r->item.message, FST_MSG_LEN, L"路径不存在");
            else if (e == ERROR_DIRECTORY)
                WcsCopy(r->item.message, FST_MSG_LEN, L"不是文件夹");
            else
                WcsCopy(r->item.message, FST_MSG_LEN, L"盘符根目录或无权限访问，不处理");
        }
    }
    free(norm);
    if (!n) {
        free(rows);
        return 0;
    }
    *out = rows;
    return n;
}

static void FreeRows(Row *rows, size_t n)
{
    size_t i;

    for (i = 0; i < n; i++)
        ItemFree(&rows[i].item);
    free(rows);
}

static void OutRow(const Row *r)
{
    const FolderItem *it = &r->item;

    OutCh('{');
    OutKey("path");
    JsonStr(it->path);
    OutRaw(",\"bytes\":");
    OutNum(it->bytes);
    OutRaw(",\"size\":");
    JsonStr(it->sizeText);
    OutRaw(",\"files\":");
    OutNum(it->files);
    OutRaw(",\"dirs\":");
    OutNum(it->dirs);
    OutRaw(",\"denied\":");
    OutNum(it->denied);
    OutRaw(",\"linksSkipped\":");
    OutNum(it->linksSkipped);
    OutRaw(",\"partial\":");
    OutNum(it->partial);
    OutRaw(",\"status\":");
    OutCh('"');
    OutRaw(ItemStatusName(it->status));
    OutCh('"');
    OutRaw(",\"newName\":");
    JsonStr(it->newName);
    OutRaw(",\"message\":");
    JsonStr(it->message);
    if (r->err && r->errName) {
        OutRaw(",\"error\":\"");
        OutRaw(r->errName);
        OutCh('"');
    }
    OutCh('}');
}

static void OutRows(const Row *rows, size_t n)
{
    size_t i;

    for (i = 0; i < n; i++) {
        if (i)
            OutCh(',');
        OutRow(&rows[i]);
    }
}

/* 统计所有可用行 */
static void EvaluateAll(Row *rows, size_t n)
{
    size_t i;

    for (i = 0; i < n; i++) {
        DWORD e;

        if (rows[i].err)
            continue;
        e = ItemEvaluate(&rows[i].item, NULL);
        if (e == 0)
            continue;
        rows[i].err = e;
        rows[i].errName = (e == ERROR_PATH_NOT_FOUND) ? "path_not_found" : "access_denied";
    }
}

static void Usage(void)
{
    OutRaw("{\"ok\":false,\"error\":\"usage\",\"usage\":[");
    OutRaw("\"folder-size-tagger.exe /list <folder...> [/parent <dir>]\"");
    OutRaw(",\"folder-size-tagger.exe /apply <folder...> [/parent <dir>] [/y]\"");
    OutRaw(",\"folder-size-tagger.exe /strip <folder...> [/y]\"");
    OutRaw(",\"folder-size-tagger.exe /undo [/log <logfile>]\"");
    OutRaw(",\"no switch: start the GUI (paths given are added and scanned)\"");
    OutRaw("]}\n");
}

static void Fail(const char *error, const WCHAR *message, int exitCode, BOOL msgbox)
{
    OutRaw("{\"ok\":false,\"error\":\"");
    OutRaw(error);
    OutRaw("\",\"message\":");
    JsonStr(message ? message : L"");
    OutRaw("}\n");
    if (msgbox && message)
        MessageBoxW(NULL, message, FST_APP_TITLE, MB_OK | MB_ICONERROR);
    s_exitCode = exitCode;
}

/* ---------- 子命令 ---------- */

static int CmdList(const Args *a)
{
    Row *rows = NULL;
    size_t n = BuildRows(a, &rows);

    EvaluateAll(rows, n);
    OutRaw("{\"ok\":true,\"mode\":\"list\",\"count\":");
    OutNum(n);
    OutRaw(",\"items\":[");
    OutRows(rows, n);
    OutRaw("]}\n");
    FreeRows(rows, n);
    return 0;
}

/* "前缀 + 数字 + 后缀" */
static void MsgNum(WCHAR *out, size_t outCch, const WCHAR *pre, unsigned long n, const WCHAR *suf)
{
    WCHAR tmp[16], one[2];
    size_t k = 0, i;

    do {
        tmp[k++] = (WCHAR)(L'0' + (WCHAR)(n % 10));
        n /= 10;
    } while (n);
    if (!WcsCopy(out, outCch, pre))
        return;
    one[1] = 0;
    for (i = 0; i < k; i++) {
        one[0] = tmp[k - 1 - i];
        if (!WcsAppend(out, outCch, one))
            return;
    }
    WcsAppend(out, outCch, suf);
}

/* 可执行行按路径深度从深到浅排序（先改内层，避免外层改名后内层路径失效） */
static void SortDeepestFirst(Row *rows, size_t n, size_t *order)
{
    size_t i, j;

    for (i = 0; i < n; i++)
        order[i] = i;
    for (i = 1; i < n; i++) {
        size_t key = order[i];
        int kd = PathDepth(rows[key].item.path);

        j = i;
        while (j > 0 && PathDepth(rows[order[j - 1]].item.path) < kd) {
            order[j] = order[j - 1];
            j--;
        }
        order[j] = key;
    }
}

static int CmdApply(const Args *a)
{
    Row *rows = NULL;
    size_t n = BuildRows(a, &rows), i, ready = 0, renamed = 0, failed = 0, skipped = 0, *order = NULL;
    WCHAR logPath[MAX_PATH * 2], msg[256];

    EvaluateAll(rows, n);
    for (i = 0; i < n; i++)
        if (rows[i].item.status == ST_READY || rows[i].item.status == ST_READY_WARN)
            ready++;

    if (ready && !a->yes) {
        MsgNum(msg, 256, L"将重命名 ", (unsigned long)ready, L" 个文件夹（只改名字，不改内容）。是否继续？");
        if (MessageBoxW(NULL, msg, FST_APP_TITLE, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) {
            OutRaw("{\"ok\":false,\"mode\":\"apply\",\"cancelled\":true}\n");
            FreeRows(rows, n);
            return 0;
        }
    }
    if (!ready) {
        OutRaw("{\"ok\":true,\"mode\":\"apply\",\"renamed\":0,\"failed\":0,\"skipped\":");
        OutNum(n);
        OutRaw(",\"items\":[");
        OutRows(rows, n);
        OutRaw("]}\n");
        FreeRows(rows, n);
        return 0;
    }
    logPath[0] = 0;
    if (!JournalOpen(logPath, MAX_PATH * 2)) {
        Fail("journal_unavailable", L"无法创建操作日志（exe 目录与 %LOCALAPPDATA% 都不可写）。"
                                     L"没有撤销保障，已取消执行。", 1, TRUE);
        FreeRows(rows, n);
        return s_exitCode;
    }

    order = (size_t *)malloc(n * sizeof(size_t));
    if (order) {
        SortDeepestFirst(rows, n, order);
        for (i = 0; i < n; i++) {
            Row *r = &rows[order[i]];
            ItemStatus st = r->item.status;

            if (st != ST_READY && st != ST_READY_WARN) {
                skipped++;
                continue;
            }
            r->err = ItemApply(&r->item, logPath);
            if (r->err == 0) {
                renamed++;
            } else {
                failed++;
                r->errName = RenameErrorName(r->err);
            }
        }
        free(order);
    }

    OutRaw(failed ? "{\"ok\":false," : "{\"ok\":true,");
    OutRaw("\"mode\":\"apply\",\"log\":");
    JsonStr(logPath);
    OutRaw(",\"renamed\":");
    OutNum(renamed);
    OutRaw(",\"failed\":");
    OutNum(failed);
    OutRaw(",\"skipped\":");
    OutNum(skipped);
    OutRaw(",\"items\":[");
    OutRows(rows, n);
    OutRaw("]}\n");
    FreeRows(rows, n);
    return failed ? 1 : 0;
}

static int CmdStrip(const Args *a)
{
    Row *rows = NULL;
    size_t n = BuildRows(a, &rows), i, changed = 0, failed = 0;
    WCHAR logPath[MAX_PATH * 2], msg[256];

    if (!n) {
        Fail("no_folders", L"没有可处理的文件夹", 2, FALSE);
        return s_exitCode;
    }
    if (!a->yes) {
        MsgNum(msg, 256, L"将去掉 ", (unsigned long)n, L" 个文件夹名字末尾的大小后缀（没有后缀的不变）。是否继续？");
        if (MessageBoxW(NULL, msg, FST_APP_TITLE, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) {
            OutRaw("{\"ok\":false,\"mode\":\"strip\",\"cancelled\":true}\n");
            FreeRows(rows, n);
            return 0;
        }
    }
    logPath[0] = 0;
    if (!JournalOpen(logPath, MAX_PATH * 2)) {
        Fail("journal_unavailable", L"无法创建操作日志，已取消执行。", 1, TRUE);
        FreeRows(rows, n);
        return s_exitCode;
    }
    for (i = 0; i < n; i++) {
        if (rows[i].err)
            continue;
        rows[i].err = ItemStrip(&rows[i].item, logPath);
        if (rows[i].err == 0) {
            if (rows[i].item.status == ST_RENAMED)
                changed++;
        } else {
            failed++;
            rows[i].errName = RenameErrorName(rows[i].err);
        }
    }
    OutRaw(failed ? "{\"ok\":false," : "{\"ok\":true,");
    OutRaw("\"mode\":\"strip\",\"log\":");
    JsonStr(logPath);
    OutRaw(",\"changed\":");
    OutNum(changed);
    OutRaw(",\"failed\":");
    OutNum(failed);
    OutRaw(",\"items\":[");
    OutRows(rows, n);
    OutRaw("]}\n");
    FreeRows(rows, n);
    return failed ? 1 : 0;
}

static int CmdUndo(const Args *a)
{
    WCHAR logPath[MAX_PATH * 2], newLog[MAX_PATH * 2];
    int restored = 0, skipped = 0, failed = 0;

    logPath[0] = 0;
    if (a->logArg) {
        if (!PathNormalize(a->logArg, logPath, MAX_PATH * 2))
            logPath[0] = 0;
    } else {
        JournalLatest(logPath, MAX_PATH * 2);
    }
    if (!logPath[0]) {
        Fail("no_log", L"找不到可撤销的操作日志", 2, FALSE);
        return s_exitCode;
    }
    newLog[0] = 0;
    if (!JournalUndo(logPath, newLog, MAX_PATH * 2, &restored, &skipped, &failed)) {
        Fail(newLog[0] ? "log_read_failed" : "journal_unavailable",
             newLog[0] ? L"日志读取失败" : L"无法创建操作日志，已取消撤销。", 1, FALSE);
        return s_exitCode;
    }

    OutRaw(failed ? "{\"ok\":false," : "{\"ok\":true,");
    OutRaw("\"mode\":\"undo\",\"source\":");
    JsonStr(logPath);
    OutRaw(",\"log\":");
    JsonStr(newLog);
    OutRaw(",\"restored\":");
    OutNum((unsigned long long)restored);
    OutRaw(",\"skipped\":");
    OutNum((unsigned long long)skipped);
    OutRaw(",\"failed\":");
    OutNum((unsigned long long)failed);
    OutRaw("}\n");
    return failed ? 1 : 0;
}

int CliDispatch(void)
{
    int argc = 0, parsed, code;
    WCHAR **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    Args args;

    if (!argv)
        return -1;
    ZeroMemory(&args, sizeof(args));
    parsed = ParseArgs(argc, argv, &args);
    LocalFree(argv);
    if (parsed == 0)
        return -1; /* 不是 CLI 模式：启动界面 */

    ConfigLoad();
    if (!OutInit()) {
        MessageBoxW(NULL, L"无法获取标准输出。请在命令行中运行，或把输出重定向到文件。",
                    FST_APP_TITLE, MB_OK | MB_ICONERROR);
        ArgsFree(&args);
        return 2;
    }
    if (args.help) {
        Usage();
        code = 0;
    } else if (parsed < 0) {
        Usage();
        code = 2;
    } else {
        s_exitCode = 0;
        switch (args.mode) {
        case M_LIST:  code = CmdList(&args);  break;
        case M_APPLY: code = CmdApply(&args); break;
        case M_STRIP: code = CmdStrip(&args); break;
        default:      code = CmdUndo(&args);  break;
        }
    }
    OutFlush();
    ArgsFree(&args);
    return code;
}
