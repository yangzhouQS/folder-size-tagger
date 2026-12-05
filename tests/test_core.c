/* test_core.c - 核心层单测：path / format / scan / rename / journal / item
 * assert 风格（无测试框架），夹具目录在 %TEMP%\fst-test-<pid> 下自动生成并清理。
 * 输出只含 ASCII（避免控制台代码页问题）：PASS/FAIL 计数 + 失败行号。
 */
#include "../src/common.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "../src/path.h"
#include "../src/scan.h"
#include "../src/format.h"
#include "../src/rename.h"
#include "../src/journal.h"
#include "../src/config.h"
#include "../src/item.h"

static int g_pass = 0, g_fail = 0;
static WCHAR g_root[MAX_PATH];

#define CHECK(cond) do { if (cond) g_pass++; else { g_fail++; printf("FAIL line %d: %s\n", __LINE__, #cond); } } while (0)
#define CHECK_EQ(a, b) do { unsigned long _a = (unsigned long)(a), _b = (unsigned long)(b); \
    if (_a == _b) g_pass++; else { g_fail++; printf("FAIL line %d: %s = %lu, want %lu\n", __LINE__, #a, _a, _b); } } while (0)
#define CHECK_STR(got, want) do { if (wcscmp((got), (want)) == 0) g_pass++; \
    else { g_fail++; printf("FAIL line %d: string mismatch: %s\n", __LINE__, #got); } } while (0)

/* ---------- 夹具工具 ---------- */

static WCHAR *PutU(WCHAR *dst, unsigned long v)
{
    WCHAR tmp[16];
    size_t k = 0, i;

    do {
        tmp[k++] = (WCHAR)(L'0' + v % 10);
        v /= 10;
    } while (v);
    for (i = 0; i < k; i++)
        dst[i] = tmp[k - 1 - i];
    dst[k] = 0;
    return dst + k;
}

static void MkDir(const WCHAR *path)
{
    CreateDirectoryW(path, NULL);
}

static void MkFile(const WCHAR *path, unsigned long long size, DWORD attrs)
{
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, attrs, NULL);

    if (h != INVALID_HANDLE_VALUE) {
        if (size) {
            LARGE_INTEGER li;
            li.QuadPart = (LONGLONG)size;
            SetFilePointerEx(h, li, NULL, FILE_BEGIN);
            SetEndOfFile(h);
        }
        CloseHandle(h);
    }
}

/* 递归删除（扩展长度路径）；目录联接/符号链接只删除链接本身，不进入目标 */
static void RmTreeExt(const WCHAR *extDir)
{
    WCHAR *pat = (WCHAR *)malloc(FST_MAX_PATH * sizeof(WCHAR));
    WCHAR *child = (WCHAR *)malloc(FST_MAX_PATH * sizeof(WCHAR));
    WIN32_FIND_DATAW fd;
    HANDLE h;

    wcscpy(pat, extDir);
    wcscat(pat, L"\\*");
    h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.cFileName[0] == L'.' &&
                (!fd.cFileName[1] || (fd.cFileName[1] == L'.' && !fd.cFileName[2])))
                continue;
            wcscpy(child, extDir);
            wcscat(child, L"\\");
            wcscat(child, fd.cFileName);
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
                !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
                RmTreeExt(child);
            else if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                RemoveDirectoryW(child);
            else
                DeleteFileW(child);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(extDir);
    free(pat);
    free(child);
}

static void RmTree(const WCHAR *dir)
{
    WCHAR *ext = PathExtend(dir);

    if (ext) {
        RmTreeExt(ext);
        free(ext);
    }
}

/* g_root\name */
static void Sub(const WCHAR *name, WCHAR *out)
{
    wcscpy(out, g_root);
    wcscat(out, L"\\");
    wcscat(out, name);
}

/* dir\name */
static void Join(const WCHAR *dir, const WCHAR *name, WCHAR *out)
{
    wcscpy(out, dir);
    wcscat(out, L"\\");
    wcscat(out, name);
}

static BOOL Exists(const WCHAR *normalized)
{
    WCHAR *ext = PathExtend(normalized);
    DWORD a = GetFileAttributesW(ext);
    BOOL ok = a != INVALID_FILE_ATTRIBUTES;

    free(ext);
    return ok;
}

static BOOL EndsWith(const WCHAR *s, const WCHAR *suffix)
{
    size_t n = wcslen(s), m = wcslen(suffix);

    return n >= m && wcsncmp(s + n - m, suffix, m) == 0;
}

static void SetupRoot(void)
{
    WCHAR tmp[MAX_PATH], pid[16];

    GetTempPathW(MAX_PATH, tmp);
    wcscpy(g_root, tmp);
    wcscat(g_root, L"fst-test-");
    PutU(pid, (unsigned long)GetCurrentProcessId());
    wcscat(g_root, pid);
    RmTree(g_root);
    MkDir(g_root);
}

/* ---------- format ---------- */

static void TestFormat(void)
{
    WCHAR out[32], big[300];

    FormatSize(0, UNIT_AUTO, ROUND_TRUNC, 6, out, 32);             CHECK_STR(out, L"0M");
    FormatSize(1, UNIT_AUTO, ROUND_TRUNC, 6, out, 32);             CHECK_STR(out, L"0.000001M");
    FormatSize(11570, UNIT_AUTO, ROUND_TRUNC, 6, out, 32);         CHECK_STR(out, L"0.01M");
    FormatSize(104858, UNIT_AUTO, ROUND_TRUNC, 6, out, 32);        CHECK_STR(out, L"0.1M");
    FormatSize(933000000ull, UNIT_AUTO, ROUND_TRUNC, 6, out, 32);  CHECK_STR(out, L"889.7M");
    FormatSize(1073741823ull, UNIT_AUTO, ROUND_TRUNC, 6, out, 32); CHECK_STR(out, L"1023.9M");
    FormatSize(1073741824ull, UNIT_AUTO, ROUND_TRUNC, 6, out, 32); CHECK_STR(out, L"1.0G");
    FormatSize(17795382272ull, UNIT_AUTO, ROUND_TRUNC, 6, out, 32);CHECK_STR(out, L"16.5G");
    FormatSize(933000000ull, UNIT_AUTO, ROUND_ROUND, 6, out, 32);  CHECK_STR(out, L"889.8M");
    FormatSize(1073741823ull, UNIT_AUTO, ROUND_ROUND, 6, out, 32); CHECK_STR(out, L"1.0G");
    FormatSize(800000000ull, UNIT_G, ROUND_TRUNC, 6, out, 32);     CHECK_STR(out, L"0.7G");
    FormatSize(11570, UNIT_G, ROUND_TRUNC, 6, out, 32);            CHECK_STR(out, L"0.00001G");
    FormatSize(5, UNIT_BYTES, ROUND_TRUNC, 6, out, 32);            CHECK_STR(out, L"5B");
    FormatSize(2097152, UNIT_M, ROUND_TRUNC, 6, out, 32);          CHECK_STR(out, L"2.0M");
    FormatSize(0, UNIT_G, ROUND_TRUNC, 6, out, 32);                CHECK_STR(out, L"0G");
    FormatSize(11570, UNIT_AUTO, ROUND_TRUNC, 2, out, 32);         CHECK_STR(out, L"0.01M");

    CHECK(FormatMakeNewName(L"课程-16.5G", L"-{size}", L"2.0G", L"G,M,GB,MB", big, 300));
    CHECK_STR(big, L"课程-2.0G");
    CHECK(FormatMakeNewName(L"视频-4K", L"-{size}", L"1.0G", L"G,M,GB,MB", big, 300));
    CHECK_STR(big, L"视频-4K-1.0G");
    CHECK(FormatMakeNewName(L"工具v2.0", L"-{size}", L"1.0G", L"G,M,GB,MB", big, 300));
    CHECK_STR(big, L"工具v2.0-1.0G");
    CHECK(FormatMakeNewName(L"a-1.0G", L"-{size}", L"1.0G", L"G,M,GB,MB", big, 300));
    CHECK_STR(big, L"a-1.0G");
    CHECK(FormatMakeNewName(L"实战课\u200B", L"-{size}", L"1.0G", L"G,M,GB,MB", big, 300));
    CHECK_STR(big, L"实战课-1.0G");
    CHECK(FormatMakeNewName(L"a【3.2M】", L"【{size}】", L"4.0M", L"G,M,GB,MB", big, 300));
    CHECK_STR(big, L"a【4.0M】");
    CHECK(FormatMakeNewName(L"x 2.4GB", L"-{size}", L"1.0G", L"G,M,GB,MB", big, 300));
    CHECK_STR(big, L"x 2.4GB-1.0G"); /* 空格不是默认分隔符，不误剥 */
    CHECK(FormatMakeNewName(L"b_0.5G", L"-{size}", L"0.6G", L"G,M,GB,MB", big, 300));
    CHECK_STR(big, L"b_0.5G-0.6G");  /* 下划线同理 */
    CHECK(FormatStripSuffix(L"abc", L"-{size}", L"G,M,GB,MB", big, 300) == FALSE);
    CHECK_STR(big, L"abc");
    CHECK(FormatStripSuffix(L"abc-12.5G ", L"-{size}", L"G,M,GB,MB", big, 300));
    CHECK_STR(big, L"abc");
    CHECK(FormatPatternValid(L"-{size}"));
    CHECK(FormatPatternValid(L"【{size}】"));
    CHECK(!FormatPatternValid(L"-size-"));
    CHECK(!FormatPatternValid(L"a\\{size}"));
}

/* ---------- path ---------- */

static void TestPath(void)
{
    WCHAR buf[MAX_PATH], parent[MAX_PATH];
    const WCHAR *leaf = NULL;
    WCHAR *ext;

    CHECK(PathNormalize(L"C:/Windows/../", buf, MAX_PATH));
    CHECK_STR(buf, L"C:\\");
    CHECK(PathNormalize(L"C:\\Windows\\..", buf, MAX_PATH));
    CHECK_STR(buf, L"C:\\");
    CHECK(PathNormalize(L"C:\\a\\b\\\\", buf, MAX_PATH));
    CHECK_STR(buf, L"C:\\a\\b");
    CHECK(PathNormalize(L"\\\\?\\C:\\x\\", buf, MAX_PATH));
    CHECK_STR(buf, L"C:\\x"); /* 扩展前缀在规范化时去掉，统一得到显示形式 */
    CHECK(!PathNormalize(L"", buf, MAX_PATH));

    CHECK(PathIsRoot(L"C:\\"));
    CHECK(!PathIsRoot(L"C:\\Windows"));
    CHECK(PathIsRoot(L"\\\\srv\\share"));
    CHECK(!PathIsRoot(L"\\\\srv\\share\\d"));

    ext = PathExtend(L"C:\\a b\\c");
    CHECK(ext != NULL);
    if (ext) {
        CHECK_STR(ext, L"\\\\?\\C:\\a b\\c");
        free(ext);
    }
    ext = PathExtend(L"\\\\srv\\share\\d");
    CHECK(ext != NULL);
    if (ext) {
        CHECK_STR(ext, L"\\\\?\\UNC\\srv\\share\\d");
        free(ext);
    }
    CHECK(PathExtendJoin(L"C:\\a", L"b", buf, MAX_PATH));
    CHECK_STR(buf, L"\\\\?\\C:\\a\\b");
    CHECK(PathExtendJoin(L"C:\\", L"b", buf, MAX_PATH));
    CHECK_STR(buf, L"\\\\?\\C:\\b");
    CHECK(!PathExtendJoin(L"C:\\a", L"b", buf, 6));

    CHECK(PathSplitLeaf(L"C:\\a\\b", parent, MAX_PATH, &leaf));
    CHECK_STR(parent, L"C:\\a");
    if (leaf)
        CHECK_STR(leaf, L"b");
    CHECK(PathSplitLeaf(L"C:\\b", parent, MAX_PATH, &leaf));
    CHECK_STR(parent, L"C:\\");
    CHECK(!PathSplitLeaf(L"C:\\", parent, MAX_PATH, &leaf));
    CHECK(!PathSplitLeaf(L"nobackslash", parent, MAX_PATH, &leaf));

    CHECK(PathIsSystemDir(L"C:\\"));
    CHECK(PathIsSystemDir(L"C:\\Windows"));
    CHECK(PathIsSystemDir(L"c:\\windows"));
    CHECK(!PathIsSystemDir(g_root));
    CHECK_EQ(PathDepth(L"C:\\a\\b\\c"), 3);
}

/* ---------- scan ---------- */

static void TestScan(void)
{
    WCHAR d[MAX_PATH], f[MAX_PATH], a[MAX_PATH];
    ScanResult r;
    ScanCtl ctl;
    volatile LONG cancel = 1;
    int i;

    Sub(L"scan", d);
    MkDir(d);
    Join(d, L"a", f);    MkDir(f);
    Join(d, L"b", f);    MkDir(f);
    Join(f, L"sub", f);  MkDir(f);
    Join(d, L"empty", f); MkDir(f);
    Join(d, L"a\\x.bin", f);              MkFile(f, 1000, 0);
    Join(d, L"b\\y.bin", f);              MkFile(f, 2500, 0);
    Join(d, L"b\\sub\\z.bin", f);         MkFile(f, 500, 0);
    Join(d, L"h.bin", f);                 MkFile(f, 100, FILE_ATTRIBUTE_HIDDEN);
    Join(d, L"p.baiduyun.downloading", f); MkFile(f, 10, 0);

    ZeroMemory(&ctl, sizeof(ctl));
    ctl.partialExts = L".baiduyun.downloading;.crdownload;.part;.!qB;.td;.td.cfg;.aria2;.downloading";
    ZeroMemory(&r, sizeof(r));
    CHECK_EQ(ScanSize(d, &r, &ctl), 0);
    CHECK_EQ(r.bytes, 1000 + 2500 + 500 + 100 + 10);
    CHECK_EQ(r.files, 5);
    CHECK_EQ(r.dirs, 4);
    CHECK_EQ(r.denied, 0);
    CHECK_EQ(r.partial, 1);
    CHECK(r.newestWrite.dwLowDateTime != 0);

    CHECK(ScanHasPartialExt(L"X.CRDOWNLOAD", ctl.partialExts));
    CHECK(ScanHasPartialExt(L"video.mp4.!qB", ctl.partialExts));
    CHECK(!ScanHasPartialExt(L"video.mp4", ctl.partialExts));
    CHECK(!ScanHasPartialExt(L"x.part2", ctl.partialExts));

    ctl.cancel = &cancel;
    ZeroMemory(&r, sizeof(r));
    CHECK_EQ(ScanSize(d, &r, &ctl), ERROR_CANCELLED);
    ctl.cancel = NULL;

    Sub(L"scan\\empty", d);
    ZeroMemory(&r, sizeof(r));
    CHECK_EQ(ScanSize(d, &r, &ctl), 0);
    CHECK_EQ(r.bytes, 0);
    CHECK_EQ(r.files, 0);

    Sub(L"nope", d);
    ZeroMemory(&r, sizeof(r));
    CHECK_EQ(ScanSize(d, &r, &ctl), ERROR_PATH_NOT_FOUND);

    /* 超长路径：30 层 × 15 字符，总长 > 450，全部用扩展长度路径创建 */
    Sub(L"lp", d);
    MkDir(d);
    {
        WCHAR *extDir = (WCHAR *)malloc(FST_MAX_PATH * sizeof(WCHAR));

        CHECK(extDir != NULL);
        wcscpy(f, d);
        if (extDir) {
            wcscpy(extDir, L"\\\\?\\");
            wcscat(extDir, d);
            for (i = 0; i < 30; i++) {
                wcscat(extDir, L"\\longsegment123");
                CreateDirectoryW(extDir, NULL);
                wcscat(f, L"\\longsegment123");
            }
            wcscat(extDir, L"\\deep.bin");
            MkFile(extDir, 777, 0);
            free(extDir);
        }
        CHECK(wcslen(f) > 400);
        ZeroMemory(&r, sizeof(r));
        CHECK_EQ(ScanSize(d, &r, &ctl), 0); /* 从顶层 lp 目录开始扫描整条深路径 */
        CHECK_EQ(r.bytes, 777);
        CHECK_EQ(r.files, 1);
        CHECK_EQ(r.dirs, 30);
    }

    /* 目录联接：不下钻、不重复计数、不死循环 */
    Sub(L"loop", d);
    MkDir(d);
    Join(d, L"t", a);
    MkDir(a);
    Join(a, L"x.bin", f);
    MkFile(f, 300, 0);
    Join(d, L"link", a);
    {
        WCHAR cmd[MAX_PATH * 4];

        wcscpy(cmd, L"cmd /c mklink /J \"");
        wcscat(cmd, a);
        wcscat(cmd, L"\" \"");
        wcscat(cmd, d);
        wcscat(cmd, L"\\t\"");
        _wsystem(cmd);
    }
    {
        DWORD attr = GetFileAttributesW(a);

        if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_REPARSE_POINT)) {
            ZeroMemory(&r, sizeof(r));
            CHECK_EQ(ScanSize(d, &r, &ctl), 0);
            CHECK_EQ(r.linksSkipped, 1);
            CHECK_EQ(r.files, 1);
            CHECK_EQ(r.bytes, 300);
        }
    }
}

/* ---------- rename ---------- */

static void TestRename(void)
{
    WCHAR d[MAX_PATH], a[MAX_PATH], c[MAX_PATH], f[MAX_PATH], big[300];
    DWORD err;
    HANDLE hh;
    int i;

    Sub(L"ren", d);
    MkDir(d);
    Join(d, L"a", a);
    MkDir(a);
    Join(a, L"f.bin", f);
    MkFile(f, 100, 0);

    CHECK_EQ(RenameFolder(a, L"b-1.0G"), 0);
    CHECK(!Exists(a));
    Join(d, L"b-1.0G", a);
    CHECK(Exists(a));

    Join(d, L"c", c);
    MkDir(c);
    err = RenameFolder(a, L"c");
    CHECK(err == ERROR_ACCESS_DENIED || err == ERROR_ALREADY_EXISTS || err == ERROR_FILE_EXISTS);

    for (i = 0; i < 260; i++)
        big[i] = L'x';
    big[260] = 0;
    CHECK_EQ(RenameFolder(a, big), ERROR_FILENAME_EXCED_RANGE);
    CHECK_EQ(RenameFolder(a, L".."), ERROR_INVALID_NAME);
    CHECK_EQ(RenameFolder(a, L"a\\b"), ERROR_INVALID_NAME);

    /* 内部文件被占用时不共享删除：改名失败；释放后成功 */
    Join(d, L"lock", c);
    MkDir(c);
    Join(c, L"f.bin", f);
    MkFile(f, 10, 0);
    hh = CreateFileW(f, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    CHECK(hh != INVALID_HANDLE_VALUE);
    err = RenameFolder(c, L"lock2");
    CHECK(err == ERROR_ACCESS_DENIED || err == ERROR_SHARING_VIOLATION);
    CloseHandle(hh);
    CHECK_EQ(RenameFolder(c, L"lock2"), 0);
}

/* ---------- journal ---------- */

static void TestJournal(void)
{
    WCHAR log[MAX_PATH * 2], latest[MAX_PATH * 2];
    JournalList list;

    CHECK(JournalOpen(log, MAX_PATH * 2));
    CHECK(JournalWrite(log, L"OK", L"C:\\旧目录", L"C:\\旧目录-1.0G", 123));
    CHECK(JournalWrite(log, L"FAIL", L"C:\\x", L"", 456));
    ZeroMemory(&list, sizeof(list));
    CHECK(JournalRead(log, &list));
    CHECK_EQ(list.count, 2);
    if (list.count == 2) {
        CHECK_STR(list.items[0].oldPath, L"C:\\旧目录");
        CHECK_STR(list.items[0].newPath, L"C:\\旧目录-1.0G");
        CHECK(strcmp(list.items[0].result, "OK") == 0);
        CHECK_STR(list.items[1].newPath, L"");
        CHECK(strcmp(list.items[1].result, "FAIL") == 0);
    }
    JournalFree(&list);
    CHECK(JournalLatest(latest, MAX_PATH * 2));
    CHECK_STR(latest, log);
}

/* ---------- item ---------- */

static void TestItem(void)
{
    WCHAR d[MAX_PATH], d2[MAX_PATH], f[MAX_PATH], norm[MAX_PATH], log[MAX_PATH * 2];
    FolderItem it, *kids = NULL;
    size_t n, i;

    ConfigLoad();
    g_set.skipRecentMinutes = 0; /* 夹具刚创建，避免被判为"刚有改动" */

    Sub(L"item", d);
    MkDir(d);
    Join(d, L"课程资料", d2);
    MkDir(d2);
    Join(d2, L"a.bin", f);
    MkFile(f, 2000000, 0);
    Join(d2, L"b.bin", f);
    MkFile(f, 500000, 0);

    CHECK_EQ(ItemProbe(d2, norm, MAX_PATH), 0);
    CHECK(ItemInit(&it, norm));
    CHECK_EQ(ItemEvaluate(&it, NULL), 0);
    CHECK(it.status == ST_READY);
    CHECK_STR(it.sizeText, L"2.3M");
    CHECK_STR(it.newName, L"课程资料-2.3M");
    CHECK(it.checked);
    CHECK(ItemCanCheck(&it));

    CHECK(JournalOpen(log, MAX_PATH * 2));
    CHECK_EQ(ItemApply(&it, log), 0);
    CHECK(it.status == ST_RENAMED);
    CHECK(it.path && EndsWith(it.path, L"课程资料-2.3M"));
    CHECK(!Exists(norm));

    CHECK_EQ(ItemEvaluate(&it, NULL), 0);
    CHECK(it.status == ST_UNCHANGED);
    CHECK_STR(it.newName, L"课程资料-2.3M");
    CHECK(!ItemCanCheck(&it));
    CHECK_EQ(ItemStrip(&it, log), 0);
    CHECK(it.path && EndsWith(it.path, L"课程资料"));
    ItemFree(&it);

    Join(d, L"plain.txt", f);
    MkFile(f, 1, 0);
    CHECK_EQ(ItemProbe(f, NULL, 0), ERROR_DIRECTORY);
    Join(d, L"missing", f);
    CHECK_EQ(ItemProbe(f, NULL, 0), ERROR_PATH_NOT_FOUND);
    CHECK_EQ(ItemProbe(L"C:\\", NULL, 0), ERROR_ACCESS_DENIED);

    Join(d, L"dl", d2);
    MkDir(d2);
    Join(d2, L"a.baiduyun.downloading", f);
    MkFile(f, 5, 0);
    CHECK(ItemInit(&it, d2));
    CHECK_EQ(ItemEvaluate(&it, NULL), 0);
    CHECK(it.status == ST_SKIP_PARTIAL);
    CHECK(!it.checked);
    CHECK(ItemCanCheck(&it));
    ItemForce(&it);
    CHECK(it.status == ST_READY_WARN);
    CHECK(wcsncmp(it.message, L"已强制", 3) == 0);
    ItemFree(&it);

    g_set.skipRecentMinutes = 10;
    Join(d, L"fresh", d2);
    MkDir(d2);
    Join(d2, L"n.bin", f);
    MkFile(f, 10, 0);
    CHECK(ItemInit(&it, d2));
    CHECK_EQ(ItemEvaluate(&it, NULL), 0);
    CHECK(it.status == ST_SKIP_RECENT);
    ItemFree(&it);
    g_set.skipRecentMinutes = 0;

    n = ItemExpandChildren(d, &kids);
    CHECK_EQ(n, 3); /* 课程资料 / dl / fresh（plain.txt 是文件，不计） */
    for (i = 0; i < n; i++)
        ItemFree(&kids[i]);
    free(kids);
}

int wmain(void)
{
    SetupRoot();
    TestFormat();
    TestPath();
    TestScan();
    TestRename();
    TestJournal();
    TestItem();
    RmTree(g_root);
    printf("PASS=%d FAIL=%d\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
