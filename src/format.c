/* format.c - 大小格式化与后缀处理实现（全部整数运算，不依赖 %f / %llu） */
#include "common.h"
#include <stdlib.h>
#include <wchar.h>

#include "format.h"
#include "wstr.h"

static const WCHAR *const kDefaultUnits = L"G,M,GB,MB";

#define FST_NAME_BASE_LEN 300 /* 剥离旧后缀后的叶子名缓冲：255 上限 + 零宽字符余量 */

static size_t U64ToW(unsigned long long v, WCHAR *out)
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

static unsigned long long DivRounded(unsigned long long a, unsigned long long b, RoundMode round)
{
    if (round == ROUND_ROUND)
        return (a + b / 2) / b;
    return a / b;
}

/* 按 unitDivisor 换算：整数部分 >=1 取 1 位小数；否则逐位加精度直到非零 */
static void FormatScaled(unsigned long long bytes, unsigned long long unitDivisor, WCHAR unitLetter,
                         RoundMode round, int maxDecimals, WCHAR *out, size_t outCch)
{
    unsigned long long scale = 10, v;
    int digits = 1, i;
    size_t n = 0;
    WCHAR num[24];
    size_t ln;
    unsigned long long p10 = 1;

    if (maxDecimals < 1)
        maxDecimals = 1;
    if (maxDecimals > 6)
        maxDecimals = 6;
    if (outCch < 32) {
        out[0] = 0;
        return;
    }

    if (bytes / unitDivisor == 0) { /* 不足 1 个单位：逐位加精度 */
        do {
            v = DivRounded(bytes * scale, unitDivisor, round);
            if (v)
                break;
            scale *= 10;
            digits++;
        } while (digits <= maxDecimals);
        if (!v) { /* 到最大精度仍为 0：按最小刻度显示 */
            v = 1;
            digits = maxDecimals;
        }
    } else {
        v = DivRounded(bytes * scale, unitDivisor, round);
    }

    for (i = 0; i < digits; i++)
        p10 *= 10;
    n += U64ToW(v / p10, out + n);
    out[n++] = L'.';
    ln = U64ToW(v % p10, num);
    for (i = (int)ln; i < digits; i++)
        out[n++] = L'0';
    memcpy(out + n, num, ln * sizeof(WCHAR));
    n += ln;
    out[n++] = unitLetter;
    out[n] = 0;
}

void FormatSize(unsigned long long bytes, UnitRule unit, RoundMode round, int maxDecimals,
                WCHAR *out, size_t outCch)
{
    if (!out || !outCch)
        return;
    out[0] = 0;
    if (bytes == 0) {
        switch (unit) {
        case UNIT_BYTES: wcscpy(out, L"0B"); break;
        case UNIT_G:     wcscpy(out, L"0G"); break;
        default:         wcscpy(out, L"0M"); break;
        }
        return;
    }
    switch (unit) {
    case UNIT_BYTES: {
        size_t n = U64ToW(bytes, out);
        out[n] = L'B';
        out[n + 1] = 0;
        break;
    }
    case UNIT_G:
        FormatScaled(bytes, 1ull << 30, L'G', round, maxDecimals, out, outCch);
        break;
    case UNIT_M:
        FormatScaled(bytes, 1ull << 20, L'M', round, maxDecimals, out, outCch);
        break;
    default: {
        BOOL useG = bytes >= (1ull << 30);

        /* 四舍五入时 0.95GiB 以上会进位成 1.0，直接按 G 显示，避免出现 1024.0M */
        if (!useG && round == ROUND_ROUND && bytes * 10 + (1ull << 29) >= 10ull * (1ull << 30))
            useG = TRUE;
        if (useG)
            FormatScaled(bytes, 1ull << 30, L'G', round, maxDecimals, out, outCch);
        else
            FormatScaled(bytes, 1ull << 20, L'M', round, maxDecimals, out, outCch);
        break;
    }
    }
}

BOOL FormatPatternValid(const WCHAR *pattern)
{
    return pattern && wcsstr(pattern, L"{size}") != NULL && pattern[0] &&
           wcslen(pattern) <= 24 && !wcschr(pattern, L'\\') && !wcschr(pattern, L'\t');
}

BOOL FormatRenderPattern(const WCHAR *pattern, const WCHAR *sizeText, WCHAR *out, size_t outCch)
{
    const WCHAR *tok;
    size_t pre;

    if (!out || !outCch)
        return FALSE;
    out[0] = 0;
    if (!FormatPatternValid(pattern) || !sizeText)
        return FALSE;
    tok = wcsstr(pattern, L"{size}");
    pre = (size_t)(tok - pattern);
    if (pre >= outCch)
        return FALSE;
    memcpy(out, pattern, pre * sizeof(WCHAR));
    out[pre] = 0;
    if (!WcsAppend(out, outCch, sizeText) || !WcsAppend(out, outCch, tok + 6))
        return FALSE;
    return TRUE;
}

static BOOL IsInvis(WCHAR c)
{
    return c == L' ' || c == L'\t' || (c >= 0x200B && c <= 0x200D) || c == 0xFEFF;
}

/* 从 end 往前跳过空白/零宽字符，返回新的结束位置（不含） */
static size_t TrimEnd(const WCHAR *s, size_t end)
{
    while (end && IsInvis(s[end - 1]))
        end--;
    return end;
}

/* 尝试识别 "pre + 数字[.数字] + 单位 + post" 形式；成功返回剥离后的结束位置，失败返回 (size_t)-1 */
static size_t TryStrip(const WCHAR *s, size_t end, const WCHAR *pre, const WCHAR *post,
                       const WCHAR *units)
{
    size_t pl = wcslen(pre), ql = wcslen(post), n = end, d0, d1, bestLen = 0;
    const WCHAR *p = units ? units : kDefaultUnits;
    BOOL found = FALSE;

    if (n < ql || wcsncmp(s + n - ql, post, ql) != 0)
        return (size_t)-1;
    n -= ql;

    /* 单位：取最长匹配 */
    while (*p) {
        WCHAR u[16];
        size_t un = 0, st = 0;

        while (*p && *p != L',') {
            if (un + 1 < 16)
                u[un++] = *p;
            p++;
        }
        u[un] = 0;
        while (un && (u[un - 1] == L' ' || u[un - 1] == L'\t'))
            u[--un] = 0;
        while (st < un && (u[st] == L' ' || u[st] == L'\t'))
            st++;
        if (st)
            memmove(u, u + st, (un - st + 1) * sizeof(WCHAR));
        un -= st;
        if (un && un <= n && WcsEqIA(s + n - un, u, un)) {
            found = TRUE;
            if (un > bestLen)
                bestLen = un;
        }
        if (*p == L',')
            p++;
    }
    if (!found)
        return (size_t)-1;
    n -= bestLen;

    /* 数字（可带小数） */
    if (n == 0 || !WcsIsDigit(s[n - 1]))
        return (size_t)-1;
    d0 = n;
    while (d0 && WcsIsDigit(s[d0 - 1]))
        d0--;
    d1 = d0;
    if (d1 && s[d1 - 1] == L'.') {
        size_t e = d1 - 1;

        if (e == 0 || !WcsIsDigit(s[e - 1]))
            return (size_t)-1; /* 小数点前必须有数字 */
        d1 = e;
        while (d1 && WcsIsDigit(s[d1 - 1]))
            d1--;
    }

    /* 模板前缀 */
    if (d1 < pl || wcsncmp(s + d1 - pl, pre, pl) != 0)
        return (size_t)-1;
    return TrimEnd(s, d1 - pl);
}

BOOL FormatStripSuffix(const WCHAR *leaf, const WCHAR *pattern, const WCHAR *units,
                       WCHAR *out, size_t outCch)
{
    size_t end, cut = (size_t)-1;
    WCHAR pre[24], post[24];
    const WCHAR *tok;

    if (!out || !outCch)
        return FALSE;
    out[0] = 0;
    if (!leaf)
        return FALSE;
    end = TrimEnd(leaf, wcslen(leaf));

    /* 1) 当前模板的形式 */
    tok = pattern ? wcsstr(pattern, L"{size}") : NULL;
    if (tok && (size_t)(tok - pattern) < 24) {
        memcpy(pre, pattern, (size_t)(tok - pattern) * sizeof(WCHAR));
        pre[tok - pattern] = 0;
        if (WcsCopy(post, 24, tok + 6))
            cut = TryStrip(leaf, end, pre, post, units);
    }
    /* 2) 默认形式 "-数字单位"（模板换过之后仍能识别早期写入的后缀） */
    if (cut == (size_t)-1)
        cut = TryStrip(leaf, end, L"-", L"", units);

    if (cut == (size_t)-1 || cut == 0)
        cut = end; /* 没有旧后缀，或剥完全空（保留原名） */
    if (cut >= outCch)
        return FALSE;
    memcpy(out, leaf, cut * sizeof(WCHAR));
    out[cut] = 0;
    return cut != end;
}

BOOL FormatMakeNewName(const WCHAR *leaf, const WCHAR *pattern, const WCHAR *sizeText,
                       const WCHAR *units, WCHAR *out, size_t outCch)
{
    WCHAR base[FST_NAME_BASE_LEN], suf[64];
    size_t end;

    if (!out || !outCch)
        return FALSE;
    out[0] = 0;
    if (!leaf)
        return FALSE;
    /* 返回值只表示"是否剥了旧后缀"，没有旧后缀时同样会写入清理后的原名 */
    FormatStripSuffix(leaf, pattern, units, base, FST_NAME_BASE_LEN);
    end = TrimEnd(base, wcslen(base)); /* 无旧后缀时也要清理尾部空白/零宽字符 */
    base[end] = 0;
    if (!base[0] || !FormatRenderPattern(pattern, sizeText, suf, 64))
        return FALSE;
    if (!WcsCopy(out, outCch, base) || !WcsAppend(out, outCch, suf)) {
        out[0] = 0;
        return FALSE;
    }
    return TRUE;
}
