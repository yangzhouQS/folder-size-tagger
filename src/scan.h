/* scan.h - 目录大小递归统计（可取消、带进度回调） */
#ifndef FST_SCAN_H
#define FST_SCAN_H

#include "common.h"
#include <stddef.h>

typedef struct {
    unsigned long long bytes;
    unsigned long files, dirs, denied, linksSkipped, partial;
    FILETIME newestWrite; /* 目录内最新文件修改时间；files==0 时无意义 */
} ScanResult;

typedef struct {
    volatile LONG *cancel; /* 置非 0 请求取消；可为 NULL */
    void (*progress)(void *ctx, const ScanResult *soFar);
    void *ctx;
    const WCHAR *partialExts; /* 分号分隔的临时文件扩展名；NULL = 不检测 */
} ScanCtl;

/* 返回 0 成功；ERROR_CANCELLED = 用户取消；其他 = 根目录无法打开的 Win32 错误码。
   无论成败 out 都会先清零，再填入已统计部分。dir 必须是规范化路径（无 \\?\ 前缀） */
DWORD ScanSize(const WCHAR *dirNormalized, ScanResult *out, const ScanCtl *ctl);

/* 文件名是否以 partialExts 列表（分号分隔）中任一扩展名结尾（ASCII 不区分大小写） */
BOOL ScanHasPartialExt(const WCHAR *fileName, const WCHAR *partialExts);

#endif
