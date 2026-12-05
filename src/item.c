/* item.c - 单文件夹处理流程实现 */
#include "common.h"
#include <stdlib.h>
#include <wchar.h>

#include "item.h"
#include "config.h"
#include "format.h"
#include "journal.h"
#include "path.h"
#include "rename.h"
#include "wstr.h"

BOOL ItemInit(FolderItem *item, const WCHAR *normalizedPath)
{
    size_t n;

    if (!item)
        return FALSE;
    ZeroMemory(item, sizeof(*item));
    if (!normalizedPath || !normalizedPath[0])
        return FALSE;
    n = wcslen(normalizedPath);
    item->path = (WCHAR *)malloc((n + 1) * sizeof(WCHAR));
    if (!item->path)
        return FALSE;
    memcpy(item->path, normalizedPath, (n + 1) * sizeof(WCHAR));
    item->status = ST_PENDING;
    return TRUE;
}

void ItemFree(FolderItem *item)
{
    if (!item)
        return;
    free(item->path);
    item->path = NULL;
}

/* 取文件属性；返回 0 成功，否则 Win32 错误码（在释放内存前取到，避免被覆盖） */
static DWORD GetAttr(const WCHAR *normalized, DWORD *attr)
{
    WCHAR *ext = PathExtend(normalized);
    DWORD a, err;

    if (!ext)
        return ERROR_NOT_ENOUGH_MEMORY;
    a = GetFileAttributesW(ext);
    err = (a == INVALID_FILE_ATTRIBUTES) ? GetLastError() : 0;
    free(ext);
    if (err == 0)
        *attr = a;
    return err;
}

DWORD ItemProbe(const WCHAR *input, WCHAR *norm, size_t normCch)
{
    WCHAR *tmp = (WCHAR *)malloc(FST_MAX_PATH * sizeof(WCHAR));
    DWORD attr, err;

    if (!tmp)
        return ERROR_NOT_ENOUGH_MEMORY;
    if (!PathNormalize(input, tmp, FST_MAX_PATH)) {
        free(tmp);
        return ERROR_PATH_NOT_FOUND;
    }
    if (PathIsRoot(tmp)) {
        free(tmp);
        return ERROR_ACCESS_DENIED; /* 盘符根/共享根不处理 */
    }
    err = GetAttr(tmp, &attr);
    if (err != 0) {
        free(tmp);
        return (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) ? ERROR_PATH_NOT_FOUND : err;
    }
    if (!(attr & FILE_ATTRIBUTE_DIRECTORY)) {
        free(tmp);
        return ERROR_DIRECTORY;
    }
    if (norm && normCch) {
        if (!WcsCopy(norm, normCch, tmp)) {
            free(tmp);
            return ERROR_FILENAME_EXCED_RANGE;
        }
    }
    free(tmp);
    return 0;
}

BOOL ItemListContains(const FolderItem *items, size_t count, const WCHAR *normalizedPath)
{
    size_t i;

    for (i = 0; i < count; i++)
        if (items[i].path && lstrcmpiW(items[i].path, normalizedPath) == 0)
            return TRUE;
    return FALSE;
}

/* 当前时间与 ft 的间隔（分钟），ft 晚于当前时间时为 0 */
static int MinutesAgo(FILETIME ft)
{
    ULARGE_INTEGER a, b;
    FILETIME now;

    GetSystemTimeAsFileTime(&now);
    a.LowPart = ft.dwLowDateTime;
    a.HighPart = ft.dwHighDateTime;
    b.LowPart = now.dwLowDateTime;
    b.HighPart = now.dwHighDateTime;
    if (b.QuadPart <= a.QuadPart)
        return 0;
    return (int)((b.QuadPart - a.QuadPart) / (60ull * 10000000ull));
}

/* "前缀 + 数字 + 后缀" 组装提示信息 */
static void MsgNum(WCHAR *out, size_t outCch, const WCHAR *pre, unsigned long n, const WCHAR *suf)
{
    WCHAR tmp[16];
    size_t k = 0, i;

    do {
        tmp[k++] = (WCHAR)(L'0' + (WCHAR)(n % 10));
        n /= 10;
    } while (n);
    if (!WcsCopy(out, outCch, pre))
        return;
    for (i = 0; i < k; i++) {
        WCHAR one[2];
        one[0] = tmp[k - 1 - i];
        one[1] = 0;
        if (!WcsAppend(out, outCch, one))
            return;
    }
    WcsAppend(out, outCch, suf);
}

DWORD ItemEvaluate(FolderItem *item, const ItemCtl *ctl)
{
    WCHAR *parent = NULL, *ext = NULL;
    const WCHAR *leaf = NULL;
    DWORD attr, err;
    ScanResult r;
    ScanCtl sctl;

    if (!item || !item->path)
        return ERROR_INVALID_PARAMETER;
    item->status = ST_SCANNING;
    item->message[0] = 0;
    item->newName[0] = 0;
    item->sizeText[0] = 0;

    ext = PathExtend(item->path);
    if (!ext)
        return ERROR_NOT_ENOUGH_MEMORY;
    attr = GetFileAttributesW(ext);
    free(ext);
    if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
        item->status = ST_MISSING;
        WcsCopy(item->message, FST_MSG_LEN, L"路径不存在（可能已被移动或删除）");
        return ERROR_PATH_NOT_FOUND;
    }
    if (g_set.protectSystemDirs && ((attr & FILE_ATTRIBUTE_SYSTEM) || PathIsSystemDir(item->path))) {
        item->status = ST_SKIP_SYSTEM;
        item->checked = FALSE;
        WcsCopy(item->message, FST_MSG_LEN, L"系统目录，不处理");
        return 0;
    }

    ZeroMemory(&sctl, sizeof(sctl));
    if (ctl) {
        sctl.cancel = ctl->cancel;
        sctl.progress = ctl->progress;
        sctl.ctx = ctl->ctx;
    }
    sctl.partialExts = g_set.skipPartial ? g_set.partialExts : NULL;

    err = ScanSize(item->path, &r, &sctl);
    item->bytes = r.bytes;
    item->files = r.files;
    item->dirs = r.dirs;
    item->denied = r.denied;
    item->linksSkipped = r.linksSkipped;
    item->partial = r.partial;
    item->newestWrite = r.newestWrite;
    if (err == ERROR_CANCELLED) {
        item->status = ST_PENDING;
        WcsCopy(item->message, FST_MSG_LEN, L"已取消");
        return err;
    }
    if (err != 0) {
        item->status = ST_FAILED;
        MsgNum(item->message, FST_MSG_LEN, L"无法访问（系统错误码 ", err, L"）");
        item->checked = FALSE;
        return err;
    }

    FormatSize(item->bytes, g_set.unit, g_set.round, g_set.maxDecimals, item->sizeText, 32);

    parent = (WCHAR *)malloc(FST_MAX_PATH * sizeof(WCHAR));
    if (!parent || !PathSplitLeaf(item->path, parent, FST_MAX_PATH, &leaf)) {
        free(parent);
        item->status = ST_FAILED;
        WcsCopy(item->message, FST_MSG_LEN, L"无法解析路径");
        return ERROR_INVALID_NAME;
    }

    if (!FormatMakeNewName(leaf, g_set.pattern, item->sizeText, g_set.units,
                           item->newName, FST_NAME_LEN)) {
        free(parent);
        item->status = ST_FAILED;
        WcsCopy(item->message, FST_MSG_LEN, L"无法生成新名称（可能超出长度上限）");
        return ERROR_FILENAME_EXCED_RANGE;
    }

    if (r.partial && g_set.skipPartial) {
        item->status = ST_SKIP_PARTIAL;
        item->checked = FALSE;
        MsgNum(item->message, FST_MSG_LEN, L"疑似下载未完成（存在 ", r.partial, L" 个临时文件）");
    } else if (g_set.skipRecentMinutes > 0 && r.files &&
               MinutesAgo(r.newestWrite) < g_set.skipRecentMinutes) {
        item->status = ST_SKIP_RECENT;
        item->checked = FALSE;
        MsgNum(item->message, FST_MSG_LEN, L"最近 ", (unsigned long)MinutesAgo(r.newestWrite),
               L" 分钟内有文件改动，疑似正在写入");
    } else if (wcscmp(leaf, item->newName) == 0) {
        item->status = ST_UNCHANGED;
        item->checked = FALSE;
        WcsCopy(item->message, FST_MSG_LEN, L"后缀已是最新");
    } else if (r.denied) {
        item->status = ST_READY_WARN;
        item->checked = TRUE;
        MsgNum(item->message, FST_MSG_LEN, L"有 ", r.denied, L" 处无权限，大小可能偏小");
    } else {
        item->status = ST_READY;
        item->checked = TRUE;
    }
    free(parent);
    return 0;
}

BOOL ItemCanCheck(const FolderItem *item)
{
    if (!item)
        return FALSE;
    return item->status == ST_READY || item->status == ST_READY_WARN ||
           item->status == ST_SKIP_PARTIAL || item->status == ST_SKIP_RECENT;
}

void ItemForce(FolderItem *item)
{
    WCHAR msg[FST_MSG_LEN];

    if (!item || (item->status != ST_SKIP_PARTIAL && item->status != ST_SKIP_RECENT))
        return;
    WcsCopy(msg, FST_MSG_LEN, item->message);
    if (WcsCopy(item->message, FST_MSG_LEN, L"已强制：") && msg[0])
        WcsAppend(item->message, FST_MSG_LEN, msg);
    item->status = ST_READY_WARN;
}

/* 把 item->path 的叶子名换成 newLeaf */
static BOOL SetLeaf(FolderItem *item, const WCHAR *newLeaf)
{
    WCHAR *parent = (WCHAR *)malloc(FST_MAX_PATH * sizeof(WCHAR));
    const WCHAR *leaf = NULL;
    WCHAR *np;
    size_t n;

    if (!parent)
        return FALSE;
    if (!PathSplitLeaf(item->path, parent, FST_MAX_PATH, &leaf)) {
        free(parent);
        return FALSE;
    }
    n = wcslen(parent) + 1 + wcslen(newLeaf) + 1;
    np = (WCHAR *)malloc(n * sizeof(WCHAR));
    if (!np) {
        free(parent);
        return FALSE;
    }
    wcscpy(np, parent);
    if (parent[wcslen(parent) - 1] != L'\\')
        wcscat(np, L"\\");
    wcscat(np, newLeaf);
    free(parent);
    free(item->path);
    item->path = np;
    return TRUE;
}

DWORD ItemApply(FolderItem *item, const WCHAR *logPath)
{
    WCHAR *old;
    DWORD err;

    if (!item || !item->path)
        return ERROR_INVALID_PARAMETER;
    if (item->status != ST_READY && item->status != ST_READY_WARN)
        return ERROR_INVALID_STATE;

    old = _wcsdup(item->path);
    if (!old)
        return ERROR_NOT_ENOUGH_MEMORY;
    err = RenameFolder(item->path, item->newName);
    if (err == 0) {
        SetLeaf(item, item->newName);
        item->status = ST_RENAMED;
        item->checked = FALSE;
        WcsCopy(item->message, FST_MSG_LEN, L"已重命名");
    } else {
        item->status = ST_FAILED;
        item->checked = FALSE;
        RenameErrorMessage(err, item->message, FST_MSG_LEN);
    }
    JournalWrite(logPath, err ? L"FAIL" : L"OK", old, err ? L"" : item->path, item->bytes);
    free(old);
    return err;
}

DWORD ItemStrip(FolderItem *item, const WCHAR *logPath)
{
    WCHAR base[FST_NAME_LEN];
    const WCHAR *leaf = NULL;
    WCHAR *old;
    DWORD err;

    if (!item || !item->path)
        return ERROR_INVALID_PARAMETER;
    if (!PathSplitLeaf(item->path, NULL, 0, &leaf))
        return ERROR_INVALID_NAME;
    if (!FormatStripSuffix(leaf, g_set.pattern, g_set.units, base, FST_NAME_LEN) || !base[0]) {
        item->status = ST_UNCHANGED;
        item->checked = FALSE;
        WcsCopy(item->message, FST_MSG_LEN, L"名字末尾没有大小后缀");
        return 0;
    }
    old = _wcsdup(item->path);
    if (!old)
        return ERROR_NOT_ENOUGH_MEMORY;
    err = RenameFolder(item->path, base);
    if (err == 0) {
        SetLeaf(item, base);
        item->status = ST_RENAMED;
        item->checked = FALSE;
        WcsCopy(item->message, FST_MSG_LEN, L"已去掉后缀");
    } else {
        item->status = ST_FAILED;
        item->checked = FALSE;
        RenameErrorMessage(err, item->message, FST_MSG_LEN);
    }
    JournalWrite(logPath, err ? L"FAIL" : L"OK", old, err ? L"" : item->path, item->bytes);
    free(old);
    return err;
}

const char *ItemStatusName(ItemStatus st)
{
    switch (st) {
    case ST_PENDING:     return "pending";
    case ST_SCANNING:    return "scanning";
    case ST_READY:       return "ready";
    case ST_READY_WARN:  return "ready_warn";
    case ST_UNCHANGED:   return "unchanged";
    case ST_SKIP_PARTIAL:return "skip_partial";
    case ST_SKIP_RECENT: return "skip_recent";
    case ST_SKIP_SYSTEM: return "skip_system";
    case ST_MISSING:     return "missing";
    case ST_RENAMED:     return "renamed";
    default:             return "failed";
    }
}

void ItemStatusText(const FolderItem *item, WCHAR *out, size_t outCch)
{
    const WCHAR *s = L"";

    if (!item) {
        WcsCopy(out, outCch, L"");
        return;
    }
    switch (item->status) {
    case ST_PENDING:      s = L"待统计"; break;
    case ST_SCANNING:     s = L"扫描中…"; break;
    case ST_READY:        s = L"可重命名"; break;
    case ST_READY_WARN:
        s = (item->message[0] && wcsncmp(item->message, L"已强制", 3) == 0) ? L"可重命名(已强制)"
                                                                            : L"可重命名(可能偏小)";
        break;
    case ST_UNCHANGED:    s = L"无需修改"; break;
    case ST_SKIP_PARTIAL: s = L"跳过：疑似下载未完成"; break;
    case ST_SKIP_RECENT:  s = L"跳过：最近有改动"; break;
    case ST_SKIP_SYSTEM:  s = L"跳过：系统目录"; break;
    case ST_MISSING:      s = L"路径不存在"; break;
    case ST_RENAMED:      s = L"已重命名"; break;
    default:              s = L"失败"; break;
    }
    WcsCopy(out, outCch, s);
}

size_t ItemExpandChildren(const WCHAR *parentNormalized, FolderItem **out)
{
    WCHAR **list = NULL;
    size_t n, i, ok = 0;
    FolderItem *items;

    if (!out)
        return 0;
    *out = NULL;
    n = PathListChildren(parentNormalized, &list);
    if (!n)
        return 0;
    items = (FolderItem *)calloc(n, sizeof(FolderItem));
    if (!items) {
        PathFreeList(list, n);
        return 0;
    }
    for (i = 0; i < n; i++)
        if (ItemInit(&items[ok], list[i]))
            ok++;
    PathFreeList(list, n);
    if (!ok) {
        free(items);
        return 0;
    }
    *out = items;
    return ok;
}
