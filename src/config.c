/* config.c - 配置持久化实现：Win32 Profile API，免解析免缓存 */
#include "common.h"
#include <stdlib.h>
#include <wchar.h>

#include "config.h"
#include "wstr.h"

#define CONFIG_NAME L"folder-size-tagger.ini"
#define DEFAULT_PATTERN L"-{size}"
#define DEFAULT_UNITS L"G,M,GB,MB"
#define DEFAULT_PARTIAL_EXTS \
    L".baiduyun.downloading;.crdownload;.part;.!qB;.td;.td.cfg;.aria2;.downloading"

Settings g_set;
static WCHAR s_path[MAX_PATH * 2];

static BOOL CanWriteFile(const WCHAR *path)
{
    HANDLE h = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                           OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);

    if (h == INVALID_HANDLE_VALUE)
        return FALSE;
    CloseHandle(h);
    return TRUE;
}

static void ResolvePath(void)
{
    WCHAR exe[MAX_PATH], appData[MAX_PATH];
    WCHAR *slash;

    if (s_path[0])
        return;
    /* 首选：exe 同目录（便携模式） */
    if (GetModuleFileNameW(NULL, exe, MAX_PATH)) {
        slash = wcsrchr(exe, L'\\');
        if (slash) {
            *slash = 0;
            if (WcsCopy(s_path, MAX_PATH * 2, exe) && WcsAppend(s_path, MAX_PATH * 2, L"\\") &&
                WcsAppend(s_path, MAX_PATH * 2, CONFIG_NAME) && CanWriteFile(s_path))
                return;
        }
    }
    /* 回退：%APPDATA%\folder-size-tagger.ini */
    s_path[0] = 0;
    if (GetEnvironmentVariableW(L"APPDATA", appData, MAX_PATH))
        if (!WcsCopy(s_path, MAX_PATH * 2, appData) || !WcsAppend(s_path, MAX_PATH * 2, L"\\") ||
            !WcsAppend(s_path, MAX_PATH * 2, CONFIG_NAME))
            s_path[0] = 0;
}

static void GetStr(const WCHAR *section, const WCHAR *key, const WCHAR *def,
                   WCHAR *out, size_t outCch)
{
    WCHAR defCopy[256];

    WcsCopy(defCopy, 256, def);
    ResolvePath();
    if (!s_path[0] || !GetPrivateProfileStringW(section, key, defCopy, out, (DWORD)outCch, s_path))
        WcsCopy(out, outCch, defCopy);
}

static int GetInt(const WCHAR *section, const WCHAR *key, int def)
{
    ResolvePath();
    if (!s_path[0])
        return def;
    return (int)GetPrivateProfileIntW(section, key, (UINT)def, s_path);
}

static BOOL GetBool(const WCHAR *section, const WCHAR *key, BOOL def)
{
    return GetInt(section, key, def ? 1 : 0) != 0;
}

static void PutStr(const WCHAR *section, const WCHAR *key, const WCHAR *val)
{
    ResolvePath();
    if (s_path[0])
        WritePrivateProfileStringW(section, key, val, s_path);
}

static void PutInt(const WCHAR *section, const WCHAR *key, int val)
{
    WCHAR buf[20], tmp[12];
    size_t n = 0, k = 0, i;
    unsigned v = (val < 0) ? (0u - (unsigned)val) : (unsigned)val;

    if (val < 0)
        buf[n++] = L'-';
    do {
        tmp[k++] = (WCHAR)(L'0' + v % 10);
        v /= 10;
    } while (v);
    for (i = 0; i < k; i++)
        buf[n++] = tmp[k - 1 - i];
    buf[n] = 0;
    PutStr(section, key, buf);
}

static int Clamp(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

void ConfigLoad(void)
{
    WCHAR buf[64];

    ZeroMemory(&g_set, sizeof(g_set));
    GetStr(L"Format", L"UnitRule", L"Auto", buf, 64);
    if (lstrcmpiW(buf, L"G") == 0)
        g_set.unit = UNIT_G;
    else if (lstrcmpiW(buf, L"M") == 0)
        g_set.unit = UNIT_M;
    else if (lstrcmpiW(buf, L"Bytes") == 0)
        g_set.unit = UNIT_BYTES;
    else
        g_set.unit = UNIT_AUTO;

    GetStr(L"Format", L"RoundMode", L"Trunc", buf, 64);
    g_set.round = (lstrcmpiW(buf, L"Round") == 0) ? ROUND_ROUND : ROUND_TRUNC;

    g_set.maxDecimals = Clamp(GetInt(L"Format", L"MaxDecimals", 6), 1, 6);

    GetStr(L"Format", L"Pattern", DEFAULT_PATTERN, g_set.pattern, 32);
    if (!FormatPatternValid(g_set.pattern))
        WcsCopy(g_set.pattern, 32, DEFAULT_PATTERN);

    GetStr(L"Format", L"Units", DEFAULT_UNITS, g_set.units, 64);
    if (!g_set.units[0])
        WcsCopy(g_set.units, 64, DEFAULT_UNITS);

    GetStr(L"Safety", L"PartialExts", DEFAULT_PARTIAL_EXTS, g_set.partialExts, 256);
    g_set.skipPartial = GetBool(L"Safety", L"SkipPartial", TRUE);
    g_set.skipRecentMinutes = Clamp(GetInt(L"Safety", L"SkipRecentMinutes", 10), 0, 1440);
    g_set.protectSystemDirs = GetBool(L"Safety", L"ProtectSystemDirs", TRUE);
    g_set.confirmBeforeApply = GetBool(L"Behavior", L"ConfirmBeforeApply", TRUE);
    g_set.winW = Clamp(GetInt(L"Window", L"W", 980), 720, 20000);
    g_set.winH = Clamp(GetInt(L"Window", L"H", 640), 480, 20000);
}

void ConfigSave(void)
{
    switch (g_set.unit) {
    case UNIT_G:     PutStr(L"Format", L"UnitRule", L"G"); break;
    case UNIT_M:     PutStr(L"Format", L"UnitRule", L"M"); break;
    case UNIT_BYTES: PutStr(L"Format", L"UnitRule", L"Bytes"); break;
    default:         PutStr(L"Format", L"UnitRule", L"Auto"); break;
    }
    PutStr(L"Format", L"RoundMode", g_set.round == ROUND_ROUND ? L"Round" : L"Trunc");
    PutInt(L"Format", L"MaxDecimals", g_set.maxDecimals);
    PutStr(L"Format", L"Pattern", g_set.pattern);
    PutStr(L"Format", L"Units", g_set.units);
    PutStr(L"Safety", L"PartialExts", g_set.partialExts);
    PutInt(L"Safety", L"SkipPartial", g_set.skipPartial ? 1 : 0);
    PutInt(L"Safety", L"SkipRecentMinutes", g_set.skipRecentMinutes);
    PutInt(L"Safety", L"ProtectSystemDirs", g_set.protectSystemDirs ? 1 : 0);
    PutInt(L"Behavior", L"ConfirmBeforeApply", g_set.confirmBeforeApply ? 1 : 0);
    PutInt(L"Window", L"W", g_set.winW);
    PutInt(L"Window", L"H", g_set.winH);
}
