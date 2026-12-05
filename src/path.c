/* path.c - 路径工具实现 */
#include "common.h"
#include <shlobj.h> /* SHGetFolderPathW（WIN32_LEAN_AND_MEAN 不会自动带入） */
#include <stdlib.h>
#include <wchar.h>

#include "path.h"
#include "wstr.h"

#ifndef FIND_FIRST_EX_LARGE_FETCH
#define FIND_FIRST_EX_LARGE_FETCH 0x2
#endif
#ifndef SHGFP_TYPE_CURRENT
#define SHGFP_TYPE_CURRENT 0
#endif

#define PROTECT_MAX 16

static WCHAR s_protect[PROTECT_MAX][MAX_PATH];
static int s_protectCount = -1;

/* 去掉末尾的 '\'，但保留盘符根 "X:\" */
static void TrimSlashes(WCHAR *s)
{
    size_t n = wcslen(s);

    while (n > 1 && s[n - 1] == L'\\') {
        if (n == 3 && s[1] == L':')
            break;
        s[--n] = 0;
    }
}

BOOL PathNormalize(const WCHAR *in, WCHAR *out, size_t outCch)
{
    WCHAR *tmp;
    size_t i;
    BOOL wasExtended;

    if (!out || !outCch)
        return FALSE;
    out[0] = 0;
    if (!in || !in[0])
        return FALSE;

    tmp = (WCHAR *)malloc(outCch * sizeof(WCHAR));
    if (!tmp)
        return FALSE;

    wasExtended = wcsncmp(in, L"\\\\?\\", 4) == 0;
    if (wcsncmp(in, L"\\\\?\\UNC\\", 8) == 0) {
        tmp[0] = L'\\';
        if (!WcsCopy(tmp + 1, outCch - 1, in + 7)) {
            free(tmp);
            return FALSE;
        }
    } else if (wasExtended) {
        if (!WcsCopy(tmp, outCch, in + 4)) {
            free(tmp);
            return FALSE;
        }
    } else if (!WcsCopy(tmp, outCch, in)) {
        free(tmp);
        return FALSE;
    }

    for (i = 0; tmp[i]; i++)
        if (tmp[i] == L'/')
            tmp[i] = L'\\';

    if (wasExtended) {
        WcsCopy(out, outCch, tmp); /* 已是扩展形式：只统一分隔符 */
    } else {
        /* 相对 → 绝对，同时折叠 . 与 .. */
        DWORD got = GetFullPathNameW(tmp, (DWORD)outCch, out, NULL);

        if (got == 0 || (size_t)got >= outCch)
            out[0] = 0;
    }
    free(tmp);

    if (!out[0])
        return FALSE;
    TrimSlashes(out);
    return out[0] != 0;
}

WCHAR *PathExtend(const WCHAR *normalized)
{
    size_t n = normalized ? wcslen(normalized) : 0;
    WCHAR *out;

    if (!n)
        return NULL;
    if (wcsncmp(normalized, L"\\\\?\\", 4) == 0) { /* 已是扩展形式 */
        out = (WCHAR *)malloc((n + 1) * sizeof(WCHAR));
        if (out)
            wcscpy(out, normalized);
        return out;
    }
    if (normalized[0] == L'\\' && normalized[1] == L'\\') { /* UNC → \\?\UNC\ */
        out = (WCHAR *)malloc((n + 7) * sizeof(WCHAR));
        if (out) {
            wcscpy(out, L"\\\\?\\UNC\\");
            wcscat(out, normalized + 2);
        }
        return out;
    }
    out = (WCHAR *)malloc((n + 5) * sizeof(WCHAR));
    if (out) {
        wcscpy(out, L"\\\\?\\");
        wcscat(out, normalized);
    }
    return out;
}

BOOL PathExtendJoin(const WCHAR *parent, const WCHAR *leaf, WCHAR *out, size_t outCch)
{
    size_t n = parent ? wcslen(parent) : 0;

    if (!out || !outCch)
        return FALSE;
    out[0] = 0;
    if (!n || !leaf)
        return FALSE;

    if (wcsncmp(parent, L"\\\\?\\", 4) == 0) {
        if (!WcsCopy(out, outCch, parent))
            return FALSE;
    } else if (parent[0] == L'\\' && parent[1] == L'\\') {
        if (!WcsCopy(out, outCch, L"\\\\?\\UNC\\") || !WcsAppend(out, outCch, parent + 2))
            return FALSE;
    } else if (!WcsCopy(out, outCch, L"\\\\?\\") || !WcsAppend(out, outCch, parent)) {
        return FALSE;
    }
    if (parent[n - 1] != L'\\' && !WcsAppend(out, outCch, L"\\"))
        return FALSE;
    return WcsAppend(out, outCch, leaf);
}

void PathStripPrefix(const WCHAR *ext, WCHAR *out, size_t outCch)
{
    if (!out || !outCch)
        return;
    if (!ext) {
        out[0] = 0;
        return;
    }
    if (wcsncmp(ext, L"\\\\?\\UNC\\", 8) == 0) {
        if (outCch < 2) {
            out[0] = 0;
            return;
        }
        out[0] = L'\\';
        WcsCopy(out + 1, outCch - 1, ext + 7);
    } else if (wcsncmp(ext, L"\\\\?\\", 4) == 0) {
        WcsCopy(out, outCch, ext + 4);
    } else {
        WcsCopy(out, outCch, ext);
    }
}

BOOL PathSplitLeaf(const WCHAR *normalized, WCHAR *parent, size_t parentCch, const WCHAR **leaf)
{
    const WCHAR *slash;
    size_t plen;

    if (!leaf)
        return FALSE;
    *leaf = NULL;
    if (!normalized)
        return FALSE;
    slash = wcsrchr(normalized, L'\\');
    if (!slash || !slash[1])
        return FALSE; /* 无分隔符，或以 '\' 结尾的根目录 */

    *leaf = slash + 1;
    plen = (size_t)(slash - normalized);
    if (plen == 2 && normalized[1] == L':')
        plen = 3; /* C:\x → 父目录是 C:\ */

    if (parent) {
        if (parentCch < plen + 1)
            return FALSE;
        memcpy(parent, normalized, plen * sizeof(WCHAR));
        parent[plen] = 0;
    }
    return TRUE;
}

BOOL PathIsRoot(const WCHAR *path)
{
    if (!path || !path[0])
        return TRUE;
    if (path[0] && path[1] == L':') { /* 盘符 */
        if (!path[2])
            return TRUE;
        return path[2] == L'\\' && !path[3];
    }
    if (path[0] == L'\\' && path[1] == L'\\') { /* UNC：\\server 或 \\server\share 为根 */
        const WCHAR *p = path + 2;
        int seps = 0;

        for (; *p; p++)
            if (*p == L'\\' && ++seps > 1)
                return FALSE;
        return TRUE;
    }
    return FALSE;
}

int PathDepth(const WCHAR *normalized)
{
    int n = 0;
    const WCHAR *p;

    for (p = normalized; p && *p; p++)
        if (*p == L'\\')
            n++;
    return n;
}

static void AddProtect(const WCHAR *p)
{
    WCHAR n[MAX_PATH];

    if (!p || !p[0] || s_protectCount >= PROTECT_MAX)
        return;
    if (PathNormalize(p, n, MAX_PATH) && s_protectCount < PROTECT_MAX)
        WcsCopy(s_protect[s_protectCount++], MAX_PATH, n);
}

/* 受保护目录表只在首次使用时构建（工作线程单线程访问） */
static void BuildProtect(void)
{
    WCHAR p[MAX_PATH];
    WCHAR *slash;

    if (s_protectCount >= 0)
        return;
    s_protectCount = 0;
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_WINDOWS, NULL, SHGFP_TYPE_CURRENT, p)))
        AddProtect(p);
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_PROGRAM_FILES, NULL, SHGFP_TYPE_CURRENT, p)))
        AddProtect(p);
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_PROGRAM_FILESX86, NULL, SHGFP_TYPE_CURRENT, p)))
        AddProtect(p);
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_COMMON_APPDATA, NULL, SHGFP_TYPE_CURRENT, p)))
        AddProtect(p);
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_SYSTEM, NULL, SHGFP_TYPE_CURRENT, p)))
        AddProtect(p);
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_PROFILE, NULL, SHGFP_TYPE_CURRENT, p))) {
        AddProtect(p);
        slash = wcsrchr(p, L'\\'); /* C:\Users = 用户配置目录的上一级 */
        if (slash && slash > p + 2) {
            *slash = 0;
            AddProtect(p);
        }
    }
}

BOOL PathIsSystemDir(const WCHAR *path)
{
    int i;

    if (!path || !path[0])
        return TRUE;
    if (PathIsRoot(path))
        return TRUE;
    if (wcslen(path) >= MAX_PATH)
        return FALSE; /* 系统目录都很短；超长路径不可能是系统目录 */
    BuildProtect();
    for (i = 0; i < s_protectCount; i++)
        if (lstrcmpiW(s_protect[i], path) == 0)
            return TRUE;
    return FALSE;
}

size_t PathListChildren(const WCHAR *parent, WCHAR ***out)
{
    WCHAR *ext, *pat;
    WIN32_FIND_DATAW fd;
    HANDLE h;
    size_t n = 0, cap = 0, plen;
    BOOL needSep;

    if (!out)
        return 0;
    *out = NULL;
    if (!parent || !parent[0])
        return 0;
    plen = wcslen(parent);
    needSep = parent[plen - 1] != L'\\';

    ext = PathExtend(parent);
    if (!ext)
        return 0;
    pat = (WCHAR *)malloc((wcslen(ext) + 3) * sizeof(WCHAR));
    if (!pat) {
        free(ext);
        return 0;
    }
    wcscpy(pat, ext);
    wcscat(pat, L"\\*");

    h = FindFirstFileExW(pat, FindExInfoBasic, &fd, FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH);
    free(pat);
    if (h == INVALID_HANDLE_VALUE) {
        free(ext);
        return 0;
    }
    do {
        WCHAR *full;

        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
            continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
            continue; /* 联接/符号链接不展开 */
        if (fd.cFileName[0] == L'.' &&
            (!fd.cFileName[1] || (fd.cFileName[1] == L'.' && !fd.cFileName[2])))
            continue;
        if (n == cap) {
            WCHAR **b;
            size_t newCap = cap ? cap * 2 : 32;

            b = (WCHAR **)realloc(*out, newCap * sizeof(WCHAR *));
            if (!b)
                break;
            *out = b;
            cap = newCap;
        }
        full = (WCHAR *)malloc((plen + 1 + wcslen(fd.cFileName) + 1) * sizeof(WCHAR));
        if (!full)
            break;
        wcscpy(full, parent);
        if (needSep)
            wcscat(full, L"\\");
        wcscat(full, fd.cFileName);
        (*out)[n++] = full;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    free(ext);
    return n;
}

void PathFreeList(WCHAR **list, size_t count)
{
    size_t i;

    if (!list)
        return;
    for (i = 0; i < count; i++)
        free(list[i]);
    free(list);
}
