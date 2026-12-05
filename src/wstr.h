/* wstr.h - 宽字符基础操作（带长度检查，零第三方依赖；全部为 static inline） */
#ifndef FST_WSTR_H
#define FST_WSTR_H

#include "common.h"
#include <wchar.h>
#include <string.h>
#include <stddef.h>

/* 复制到定长缓冲；超长返回 FALSE 并置空 */
static inline BOOL WcsCopy(WCHAR *dst, size_t cch, const WCHAR *src)
{
    size_t n = src ? wcslen(src) : 0;

    if (!dst || !cch)
        return FALSE;
    if (!src || n >= cch) {
        dst[0] = 0;
        return FALSE;
    }
    memcpy(dst, src, (n + 1) * sizeof(WCHAR));
    return TRUE;
}

/* 追加；超长返回 FALSE 且 dst 保持原内容 */
static inline BOOL WcsAppend(WCHAR *dst, size_t cch, const WCHAR *src)
{
    size_t n = wcslen(dst), m = src ? wcslen(src) : 0;

    if (!src || n + m >= cch)
        return FALSE;
    memcpy(dst + n, src, (m + 1) * sizeof(WCHAR));
    return TRUE;
}

/* ASCII 不区分大小写的前 n 个字符比较 */
static inline BOOL WcsEqIA(const WCHAR *a, const WCHAR *b, size_t n)
{
    size_t i;

    for (i = 0; i < n; i++) {
        WCHAR x = a[i], y = b[i];

        if (x >= L'A' && x <= L'Z') x = (WCHAR)(x + 32);
        if (y >= L'A' && y <= L'Z') y = (WCHAR)(y + 32);
        if (x != y)
            return FALSE;
    }
    return TRUE;
}

/* 是否以 suffix 结尾（ASCII 不区分大小写） */
static inline BOOL WcsEndsWithI(const WCHAR *s, const WCHAR *suffix)
{
    size_t n = wcslen(s), m = wcslen(suffix);

    return m <= n && WcsEqIA(s + n - m, suffix, m);
}

/* 是否是十进制数字字符（ASCII） */
static inline BOOL WcsIsDigit(WCHAR c)
{
    return c >= L'0' && c <= L'9';
}

#endif
