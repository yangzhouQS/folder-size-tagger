/* path.h - 路径工具：规范化、\\?\ 扩展前缀、拆分、系统目录判定、一级子目录枚举 */
#ifndef FST_PATH_H
#define FST_PATH_H

#include "common.h"
#include <stddef.h>

#define FST_MAX_PATH 32768 /* 含结尾 0，覆盖 Windows 长路径上限 */

/* 规范化：'/'→'\'，相对→绝对（按当前目录），折叠 . 与 ..，去末尾斜杠（根目录除外）。
   失败返回 FALSE 并置空 out。outCch 建议不小于 MAX_PATH */
BOOL PathNormalize(const WCHAR *in, WCHAR *out, size_t outCch);

/* 规范化路径 → 扩展长度路径（\\?\ 或 \\?\UNC\）。返回 malloc 结果需 free()；失败 NULL */
WCHAR *PathExtend(const WCHAR *normalized);

/* 父目录（规范化）+ 叶子名 → 扩展长度完整路径 */
BOOL PathExtendJoin(const WCHAR *parent, const WCHAR *leaf, WCHAR *out, size_t outCch);

/* 去掉 \\?\ 或 \\?\UNC\ 前缀（显示用） */
void PathStripPrefix(const WCHAR *ext, WCHAR *out, size_t outCch);

/* 拆出父目录与叶子名（leaf 指向 path 内部）。根目录/无叶子返回 FALSE */
BOOL PathSplitLeaf(const WCHAR *normalized, WCHAR *parent, size_t parentCch, const WCHAR **leaf);

/* 盘符根（C:\）或共享根（\\server、\\server\share） */
BOOL PathIsRoot(const WCHAR *normalized);

/* 受保护系统目录：盘符根、Windows、Program Files、ProgramData、System32、用户根、C:\Users */
BOOL PathIsSystemDir(const WCHAR *normalized);

/* 路径深度：分隔符个数（执行改名时从深到浅排序用） */
int PathDepth(const WCHAR *normalized);

/* 一级子目录列表（跳过重解析点）。返回个数；*out 为 malloc 数组，元素也是 malloc。
   个数为 0 时 *out 为 NULL。用 PathFreeList 释放 */
size_t PathListChildren(const WCHAR *parentNormalized, WCHAR ***out);
void PathFreeList(WCHAR **list, size_t count);

#endif
