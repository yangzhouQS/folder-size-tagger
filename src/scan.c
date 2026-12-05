/* scan.c - 目录大小统计实现：显式栈遍历，单缓冲拼路径，不跟随重解析点 */
#include "common.h"
#include <stdlib.h>
#include <wchar.h>

#include "scan.h"
#include "path.h"
#include "wstr.h"

#ifndef FIND_FIRST_EX_LARGE_FETCH
#define FIND_FIRST_EX_LARGE_FETCH 0x2
#endif

#define MAX_DEPTH 512 /* 目录嵌套深度上限，超出计入 denied */

typedef struct {
    HANDLE hFind; /* 已打开的枚举句柄 */
    size_t len;   /* 进入该层时 buf 中的目录长度 */
    WIN32_FIND_DATAW fd;
} Frame;

static BOOL IsDotName(const WCHAR *n)
{
    return n[0] == L'.' && (!n[1] || (n[1] == L'.' && !n[2]));
}

BOOL ScanHasPartialExt(const WCHAR *fileName, const WCHAR *partialExts)
{
    const WCHAR *p = partialExts;

    if (!p || !fileName)
        return FALSE;
    while (*p) {
        WCHAR ext[32];
        size_t n = 0, s = 0;

        while (*p && *p != L';') {
            if (n + 1 < 32)
                ext[n++] = *p;
            p++;
        }
        ext[n] = 0;
        while (n && (ext[n - 1] == L' ' || ext[n - 1] == L'\t'))
            ext[--n] = 0;
        while (s < n && (ext[s] == L' ' || ext[s] == L'\t'))
            s++;
        if (s)
            memmove(ext, ext + s, (n - s + 1) * sizeof(WCHAR));
        if (ext[0] && WcsEndsWithI(fileName, ext))
            return TRUE;
        if (*p == L';')
            p++;
    }
    return FALSE;
}

DWORD ScanSize(const WCHAR *dir, ScanResult *out, const ScanCtl *ctl)
{
    WCHAR *buf;
    Frame *stk;
    ScanCtl zero;
    size_t len = dir ? wcslen(dir) : 0;
    int top = -1, needOpen = TRUE;
    DWORD rootErr = 0;
    unsigned long tick = 0;

    if (out)
        ZeroMemory(out, sizeof(*out));
    if (!out || !len)
        return ERROR_INVALID_PARAMETER;
    if (!ctl) {
        ZeroMemory(&zero, sizeof(zero));
        ctl = &zero;
    }

    buf = (WCHAR *)malloc(FST_MAX_PATH * sizeof(WCHAR));
    stk = (Frame *)calloc(MAX_DEPTH, sizeof(Frame));
    if (!buf || !stk) {
        free(buf);
        free(stk);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    /* 统一使用 \\?\ 扩展长度路径：不受 260 字符限制 */
    {
        WCHAR *extDir = PathExtend(dir);

        if (!extDir) {
            free(buf);
            free(stk);
            return ERROR_NOT_ENOUGH_MEMORY;
        }
        wcscpy(buf, extDir);
        len = wcslen(buf); /* 之后的 len 以扩展长度路径为准 */
        free(extDir);
    }

    for (;;) {
        if (needOpen) {
            /* 进入 buf[0..len)：打开该目录的枚举 */
            HANDLE h;

            needOpen = FALSE;
            buf[len] = L'\\';
            buf[len + 1] = L'*';
            buf[len + 2] = 0;
            h = FindFirstFileExW(buf, FindExInfoBasic, &stk[top + 1].fd,
                                 FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH);
            buf[len] = 0;
            if (h == INVALID_HANDLE_VALUE) {
                DWORD e = GetLastError();

                if (e != ERROR_FILE_NOT_FOUND) { /* 空目录返回 FILE_NOT_FOUND，不算错误 */
                    out->denied++;
                    if (top < 0)
                        rootErr = e;
                }
                if (top < 0)
                    break; /* 根目录处理完毕（含打不开/为空） */
                goto advance; /* 子目录打不开：继续父目录的下一项 */
            }
            top++;
            stk[top].hFind = h;
            stk[top].len = len;
        }

        {
            /* 处理当前帧 fd 指向的条目 */
            WIN32_FIND_DATAW *fd = &stk[top].fd;

            if (ctl->cancel && InterlockedCompareExchange(ctl->cancel, 0, 0)) {
                rootErr = ERROR_CANCELLED;
                goto cancelled;
            }
            if ((++tick & 0x3F) == 0 && ctl->progress)
                ctl->progress(ctl->ctx, out);
            if (IsDotName(fd->cFileName)) {
                /* "." 与 ".." */
            } else if (fd->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (fd->dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
                    out->linksSkipped++; /* 联接/符号链接：不下钻，防循环与重复计数 */
                } else {
                    size_t nl = wcslen(fd->cFileName);

                    out->dirs++;
                    if (top + 1 >= MAX_DEPTH || len + nl + 4 > FST_MAX_PATH) {
                        out->denied++; /* 过深或路径过长 */
                    } else {
                        buf[len] = L'\\';
                        memcpy(buf + len + 1, fd->cFileName, (nl + 1) * sizeof(WCHAR));
                        len = len + 1 + nl;
                        needOpen = TRUE;
                        continue; /* 进入子目录 */
                    }
                }
            } else {
                out->bytes += ((unsigned long long)fd->nFileSizeHigh << 32) | fd->nFileSizeLow;
                out->files++;
                if (ctl->partialExts && ScanHasPartialExt(fd->cFileName, ctl->partialExts))
                    out->partial++;
                if (CompareFileTime(&fd->ftLastWriteTime, &out->newestWrite) > 0)
                    out->newestWrite = fd->ftLastWriteTime;
            }
        }

    advance:
        /* 推进：当前层还有下一项就继续；否则关闭并退回上一层再推进 */
        for (;;) {
            if (FindNextFileW(stk[top].hFind, &stk[top].fd))
                break;
            FindClose(stk[top].hFind);
            top--;
            if (top < 0)
                goto done;
            len = stk[top].len;
            buf[len] = 0;
        }
    }

done:
    free(buf);
    free(stk);
    return rootErr;

cancelled:
    while (top >= 0)
        FindClose(stk[top--].hFind);
    free(buf);
    free(stk);
    return rootErr;
}
