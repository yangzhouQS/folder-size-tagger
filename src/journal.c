/* journal.c - 操作日志实现 */
#include "common.h"
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "journal.h"
#include "path.h"
#include "rename.h"
#include "wstr.h"

#define LOG_KEEP 50          /* 日志目录只保留最近 N 份 */
#define LOG_NAME_LEN 64
#define LOG_SUBDIR L"logs"
#define LOG_MAX_BYTES (64 << 20)

static void ExeDir(WCHAR *out, size_t cch)
{
    DWORD n = GetModuleFileNameW(NULL, out, (DWORD)cch);
    WCHAR *slash;

    if (n == 0 || n >= cch) {
        out[0] = 0;
        return;
    }
    slash = wcsrchr(out, L'\\');
    if (slash)
        *slash = 0;
}

static BOOL DirExists(const WCHAR *dir)
{
    DWORD a = GetFileAttributesW(dir);

    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

/* 逐级创建目录（path 为普通路径） */
static void MkDirDeep(const WCHAR *path)
{
    WCHAR buf[MAX_PATH * 2];
    size_t i, n = wcslen(path);

    for (i = 1; i <= n; i++) {
        if (path[i] == L'\\' || path[i] == 0) {
            if (i >= sizeof(buf) / sizeof(buf[0]))
                return;
            memcpy(buf, path, i * sizeof(WCHAR));
            buf[i] = 0;
            if (!DirExists(buf))
                CreateDirectoryW(buf, NULL);
        }
    }
}

/* exe 目录下的 logs；exe 目录不可得时返回 FALSE */
static BOOL PrimaryDir(WCHAR *out, size_t outCch)
{
    WCHAR exeDir[MAX_PATH];

    ExeDir(exeDir, MAX_PATH);
    if (!exeDir[0])
        return FALSE;
    if (!WcsCopy(out, outCch, exeDir) || !WcsAppend(out, outCch, L"\\") || !WcsAppend(out, outCch, LOG_SUBDIR))
        return FALSE;
    return TRUE;
}

/* %LOCALAPPDATA%\folder-size-tagger\logs */
static BOOL FallbackDir(WCHAR *out, size_t outCch)
{
    WCHAR la[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", la, MAX_PATH);

    if (!n || n >= MAX_PATH)
        return FALSE;
    return WcsCopy(out, outCch, la) && WcsAppend(out, outCch, L"\\folder-size-tagger\\") &&
           WcsAppend(out, outCch, LOG_SUBDIR);
}

/* 定宽十进制（不足补零） */
static size_t PutUInt(WCHAR *out, unsigned v, int width)
{
    WCHAR tmp[12];
    size_t n = 0, i;

    do {
        tmp[n++] = (WCHAR)(L'0' + v % 10);
        v /= 10;
    } while (v);
    while ((int)n < width)
        tmp[n++] = L'0';
    for (i = 0; i < n; i++)
        out[i] = tmp[n - 1 - i];
    out[n] = 0;
    return n;
}

static size_t PutU64(WCHAR *out, unsigned long long v)
{
    WCHAR tmp[24];
    size_t n = 0, i;

    do {
        tmp[n++] = (WCHAR)(L'0' + (WCHAR)(v % 10));
        v /= 10;
    } while (v);
    for (i = 0; i < n; i++)
        out[i] = tmp[n - 1 - i];
    out[n] = 0;
    return n;
}

/* "YYYY-MM-DD HH:MM:SS" */
static void PutTime(WCHAR *out)
{
    SYSTEMTIME st;
    size_t n = 0;

    GetLocalTime(&st);
    n += PutUInt(out + n, st.wYear, 4);
    out[n++] = L'-';
    n += PutUInt(out + n, st.wMonth, 2);
    out[n++] = L'-';
    n += PutUInt(out + n, st.wDay, 2);
    out[n++] = L' ';
    n += PutUInt(out + n, st.wHour, 2);
    out[n++] = L':';
    n += PutUInt(out + n, st.wMinute, 2);
    out[n++] = L':';
    n += PutUInt(out + n, st.wSecond, 2);
    out[n] = 0;
}

/* 目录下最新的 *.log（文件名以时间戳开头，字典序即时间序） */
static void NewestLog(const WCHAR *dir, WCHAR *out, size_t outCch)
{
    WCHAR pat[MAX_PATH * 2], full[MAX_PATH * 2];
    WIN32_FIND_DATAW fd;
    HANDLE h;

    out[0] = 0;
    if (!WcsCopy(pat, MAX_PATH * 2, dir) || !WcsAppend(pat, MAX_PATH * 2, L"\\*.log"))
        return;
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !WcsEndsWithI(fd.cFileName, L".log"))
            continue;
        if (WcsCopy(full, MAX_PATH * 2, dir) && WcsAppend(full, MAX_PATH * 2, L"\\") &&
            WcsAppend(full, MAX_PATH * 2, fd.cFileName) &&
            (!out[0] || wcscmp(full, out) > 0))
            WcsCopy(out, outCch, full);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

/* 只保留最近 LOG_KEEP 份 */
static void PruneOld(const WCHAR *dir)
{
    WCHAR pat[MAX_PATH * 2], full[MAX_PATH * 2], key[LOG_NAME_LEN];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    WCHAR(*names)[LOG_NAME_LEN];
    size_t n = 0, cap = 512, i, j;

    if (!WcsCopy(pat, MAX_PATH * 2, dir) || !WcsAppend(pat, MAX_PATH * 2, L"\\*.log"))
        return;
    names = (WCHAR(*)[LOG_NAME_LEN])calloc(cap, sizeof(*names));
    if (!names)
        return;
    h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
                wcslen(fd.cFileName) >= LOG_NAME_LEN || !WcsEndsWithI(fd.cFileName, L".log"))
                continue;
            if (n < cap)
                wcscpy(names[n++], fd.cFileName);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    for (i = 1; i < n; i++) { /* 插入排序（文件数量有限） */
        wcscpy(key, names[i]);
        j = i;
        while (j > 0 && wcscmp(names[j - 1], key) > 0) {
            wcscpy(names[j], names[j - 1]);
            j--;
        }
        wcscpy(names[j], key);
    }
    for (i = 0; i + LOG_KEEP < n; i++) {
        if (WcsCopy(full, MAX_PATH * 2, dir) && WcsAppend(full, MAX_PATH * 2, L"\\") &&
            WcsAppend(full, MAX_PATH * 2, names[i]))
            DeleteFileW(full);
    }
    free(names);
}

/* 在 dir 下新建 yyyymmdd-hhmmss.log（重名追加 -N）并写入 UTF-8 BOM；out 为完整路径 */
static BOOL CreateUnique(const WCHAR *dir, WCHAR *out, size_t outCch)
{
    static const BYTE bom[3] = { 0xEF, 0xBB, 0xBF };
    WCHAR stem[40], name[LOG_NAME_LEN];
    SYSTEMTIME st;
    size_t n = 0;
    int k;

    GetLocalTime(&st);
    n += PutUInt(stem + n, st.wYear, 4);
    stem[n++] = L'-';
    n += PutUInt(stem + n, st.wMonth, 2);
    stem[n++] = L'-';
    n += PutUInt(stem + n, st.wDay, 2);
    stem[n++] = L'-';
    n += PutUInt(stem + n, st.wHour, 2);
    stem[n++] = L'-';
    n += PutUInt(stem + n, st.wMinute, 2);
    stem[n++] = L'-';
    n += PutUInt(stem + n, st.wSecond, 2);
    stem[n] = 0;

    /* 文件名固定为 yyyymmdd-hhmmss-NNN.log：同一秒内序号递增，字典序即时间序 */
    for (k = 0; k < 1000; k++) {
        HANDLE hf;
        DWORD w = 0;
        BOOL ok;
        size_t m;

        if (!WcsCopy(name, LOG_NAME_LEN, stem) || !WcsAppend(name, LOG_NAME_LEN, L"-"))
            return FALSE;
        m = wcslen(name);
        PutUInt(name + m, (unsigned)k, 3);
        if (!WcsAppend(name, LOG_NAME_LEN, L".log"))
            return FALSE;
        if (!WcsCopy(out, outCch, dir) || !WcsAppend(out, outCch, L"\\") || !WcsAppend(out, outCch, name))
            return FALSE;
        hf = CreateFileW(out, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_NEW,
                         FILE_ATTRIBUTE_NORMAL, NULL);
        if (hf != INVALID_HANDLE_VALUE) {
            ok = WriteFile(hf, bom, 3, &w, NULL) && w == 3;
            CloseHandle(hf);
            return ok;
        }
        if (GetLastError() != ERROR_FILE_EXISTS)
            return FALSE;
    }
    return FALSE;
}

BOOL JournalDir(WCHAR *dir, size_t dirCch)
{
    dir[0] = 0;
    if (PrimaryDir(dir, dirCch)) {
        if (DirExists(dir) || CreateDirectoryW(dir, NULL))
            return TRUE;
    }
    if (FallbackDir(dir, dirCch)) {
        MkDirDeep(dir);
        return DirExists(dir);
    }
    return FALSE;
}

BOOL JournalOpen(WCHAR *logPath, size_t logPathCch)
{
    WCHAR dir[MAX_PATH * 2];

    logPath[0] = 0;
    if (!JournalDir(dir, MAX_PATH * 2))
        return FALSE;
    if (!CreateUnique(dir, logPath, logPathCch))
        return FALSE;
    PruneOld(dir);
    return TRUE;
}

BOOL JournalWrite(const WCHAR *logPath, const WCHAR *result, const WCHAR *oldPath,
                  const WCHAR *newPath, unsigned long long bytes)
{
    size_t cap, n = 0, total;
    WCHAR *line;
    char *utf8;
    HANDLE h;
    DWORD w = 0, conv;
    BOOL ok = FALSE;

    if (!logPath || !logPath[0])
        return FALSE;
    cap = 40 + JOURNAL_RESULT_LEN + (oldPath ? wcslen(oldPath) : 0) +
          (newPath ? wcslen(newPath) : 0) + 32;
    line = (WCHAR *)malloc(cap * sizeof(WCHAR));
    utf8 = (char *)malloc(cap * 3);
    if (!line || !utf8)
        goto end;

    PutTime(line + n);
    n = wcslen(line);
    line[n++] = L'\t';
    if (result) {
        size_t i;
        for (i = 0; result[i] && n + 1 < cap; i++)
            line[n++] = result[i];
    }
    line[n] = 0;
    if (!WcsAppend(line, cap, L"\t") || !WcsAppend(line, cap, oldPath ? oldPath : L"") ||
        !WcsAppend(line, cap, L"\t") || !WcsAppend(line, cap, newPath ? newPath : L"") ||
        !WcsAppend(line, cap, L"\t"))
        goto end;
    n = wcslen(line);
    PutU64(line + n, bytes);
    if (!WcsAppend(line, cap, L"\r\n"))
        goto end;

    total = wcslen(line);
    conv = WideCharToMultiByte(CP_UTF8, 0, line, -1, utf8, (int)(cap * 3), NULL, NULL);
    if (conv == 0)
        goto end;
    h = CreateFileW(logPath, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE)
        goto end;
    ok = WriteFile(h, utf8, conv - 1, &w, NULL) && w == conv - 1; /* conv 含结尾 0，不写 */
    CloseHandle(h);
    (void)total;
end:
    free(line);
    free(utf8);
    return ok;
}

BOOL JournalLatest(WCHAR *logPath, size_t logPathCch)
{
    WCHAR dir[MAX_PATH * 2];

    logPath[0] = 0;
    if (PrimaryDir(dir, MAX_PATH * 2) && DirExists(dir))
        NewestLog(dir, logPath, logPathCch);
    if (!logPath[0] && FallbackDir(dir, MAX_PATH * 2) && DirExists(dir))
        NewestLog(dir, logPath, logPathCch);
    return logPath[0] != 0;
}

BOOL JournalRead(const WCHAR *logPath, JournalList *out)
{
    HANDLE h;
    LARGE_INTEGER size;
    BYTE *data = NULL;
    DWORD got = 0;
    size_t start = 0, pos, cap = 0;
    BOOL ok = FALSE;

    if (out)
        out->items = NULL;
    if (!out || !logPath)
        return FALSE;
    out->count = 0;

    h = CreateFileW(logPath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                    OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return FALSE;
    if (GetFileSizeEx(h, &size) && size.QuadPart >= 0 &&
        size.QuadPart <= (LONGLONG)LOG_MAX_BYTES) {
        data = (BYTE *)malloc((size_t)size.QuadPart + 4);
        if (data) {
            ZeroMemory(data, (size_t)size.QuadPart + 4);
            ReadFile(h, data, (DWORD)size.QuadPart, &got, NULL);
            ok = TRUE;
        }
    }
    CloseHandle(h);
    if (!ok)
        return FALSE;

    if (got >= 3 && data[0] == 0xEF && data[1] == 0xBB && data[2] == 0xBF)
        start = 3;

    pos = start;
    while (pos < got) {
        size_t lineEnd = pos, f[5], fl[5];
        int nf = 0, i;
        size_t s = pos;

        while (lineEnd < got && data[lineEnd] != '\n')
            lineEnd++;
        /* 按 \t 切分（最多 5 段） */
        {
            size_t b = s;
            for (i = 0; i < 5; i++) {
                f[i] = 0;
                fl[i] = 0;
            }
            while (b < lineEnd && nf < 5) {
                size_t e = b;
                while (e < lineEnd && data[e] != '\t')
                    e++;
                f[nf] = b;
                fl[nf] = e - b;
                if (fl[nf] && data[e - 1] == '\r')
                    fl[nf]--; /* 去掉行尾 \r */
                nf++;
                b = e + 1;
            }
        }
        if (nf >= 4) {
            JournalEntry *items = out->items;
            if (out->count == cap) {
                JournalEntry *nb;
                size_t newCap = cap ? cap * 2 : 16;

                nb = (JournalEntry *)realloc(items, newCap * sizeof(JournalEntry));
                if (!nb)
                    break;
                out->items = nb;
                cap = newCap;
            }
            {
                JournalEntry *e = &out->items[out->count];
                WCHAR *w[3] = { NULL, NULL, NULL };
                BOOL good = TRUE;

                ZeroMemory(e, sizeof(*e));
                for (i = 0; i < 3 && good; i++) {
                    int idx = i + 1; /* 跳过时间列：result / old / new */
                    int wn = MultiByteToWideChar(CP_UTF8, 0, (LPCSTR)(data + f[idx]), (int)fl[idx],
                                                 NULL, 0);

                    w[i] = (WCHAR *)malloc(((size_t)wn + 1) * sizeof(WCHAR));
                    if (!w[i]) {
                        good = FALSE;
                        break;
                    }
                    if (wn)
                        MultiByteToWideChar(CP_UTF8, 0, (LPCSTR)(data + f[idx]), (int)fl[idx], w[i], wn);
                    w[i][wn] = 0; /* 空字段（如 FAIL 行的新路径）保留为空串 */
                }
                if (good) {
                    /* result 是窄字符：直接从 UTF-8 拷贝 */
                    {
                        size_t rl = fl[1] < JOURNAL_RESULT_LEN - 1 ? fl[1] : JOURNAL_RESULT_LEN - 1;
                        memcpy(e->result, data + f[1], rl);
                        e->result[rl] = 0;
                    }
                    e->oldPath = w[1];
                    e->newPath = w[2];
                    free(w[0]);
                    out->count++;
                } else {
                    free(w[0]);
                    free(w[1]);
                    free(w[2]);
                }
            }
        }
        pos = lineEnd + 1;
    }
    free(data);
    return TRUE;
}

void JournalFree(JournalList *list)
{
    size_t i;

    if (!list)
        return;
    for (i = 0; i < list->count; i++) {
        free(list->items[i].oldPath);
        free(list->items[i].newPath);
    }
    free(list->items);
    list->items = NULL;
    list->count = 0;
}

static BOOL PathExistsNorm(const WCHAR *normalized)
{
    WCHAR *ext = PathExtend(normalized);
    BOOL ok;

    if (!ext)
        return FALSE;
    ok = GetFileAttributesW(ext) != INVALID_FILE_ATTRIBUTES;
    free(ext);
    return ok;
}

BOOL JournalUndo(const WCHAR *srcLog, WCHAR *newLog, size_t newLogCch,
                 int *restored, int *skipped, int *failed)
{
    JournalList list;
    size_t i;

    *restored = *skipped = *failed = 0;
    newLog[0] = 0;
    ZeroMemory(&list, sizeof(list));
    if (!JournalRead(srcLog, &list))
        return FALSE;
    if (!JournalOpen(newLog, newLogCch)) {
        JournalFree(&list);
        return FALSE;
    }
    for (i = list.count; i > 0; i--) {
        JournalEntry *e = &list.items[i - 1];
        const WCHAR *leaf = NULL;

        if (strcmp(e->result, "OK") != 0 && strcmp(e->result, "UNDO") != 0)
            continue;
        if (!e->newPath[0] || PathExistsNorm(e->newPath) == FALSE || PathExistsNorm(e->oldPath) ||
            !PathSplitLeaf(e->oldPath, NULL, 0, &leaf)) {
            (*skipped)++;
            JournalWrite(newLog, L"UNDO_SKIP", e->newPath, e->oldPath, 0);
            continue;
        }
        if (RenameFolder(e->newPath, leaf) == 0) {
            (*restored)++;
            JournalWrite(newLog, L"UNDO", e->newPath, e->oldPath, 0);
        } else {
            (*failed)++;
            JournalWrite(newLog, L"FAIL", e->newPath, e->oldPath, 0);
        }
    }
    JournalFree(&list);
    return TRUE;
}
