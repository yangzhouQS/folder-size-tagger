/* rename.h - 目录改名执行与错误归类 */
#ifndef FST_RENAME_H
#define FST_RENAME_H

#include "common.h"
#include <stddef.h>

#define FST_MAX_LEAF 255 /* 文件夹名单元素上限（UTF-16 单元） */

/* 把规范化路径 dir 的叶子名改为 newLeaf（同目录改名，不移动数据）。
   返回 0 成功；否则 Win32 错误码（名字未变也返回 0） */
DWORD RenameFolder(const WCHAR *dirNormalized, const WCHAR *newLeaf);

/* 错误码 → 短名（JSON 的 error 字段） */
const char *RenameErrorName(DWORD err);

/* 错误码 → 中文提示 */
void RenameErrorMessage(DWORD err, WCHAR *out, size_t outCch);

#endif
