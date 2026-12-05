/* journal.h - 操作日志：改名/撤销留痕，用于一键撤销 */
#ifndef FST_JOURNAL_H
#define FST_JOURNAL_H

#include "common.h"
#include <stddef.h>

#define JOURNAL_RESULT_LEN 12

typedef struct {
    WCHAR *oldPath; /* malloc */
    WCHAR *newPath; /* malloc；FAIL 行为空串 */
    char result[JOURNAL_RESULT_LEN]; /* OK / FAIL / UNDO / UNDO_SKIP */
} JournalEntry;

typedef struct {
    JournalEntry *items;
    size_t count;
} JournalList;

/* 新建本次操作的日志文件（exe 目录 logs\yyyymmdd-hhmmss-NNN.log，不可写时回退 %LOCALAPPDATA%）。
   成功返回 TRUE，logPath 为完整路径；失败返回 FALSE 且 logPath[0]==0。
   日志为 UTF-8（带 BOM），制表符分隔：时间 \t 结果 \t 旧路径 \t 新路径 \t 字节数 */
BOOL JournalOpen(WCHAR *logPath, size_t logPathCch);

/* 追加一行 */
BOOL JournalWrite(const WCHAR *logPath, const WCHAR *result, const WCHAR *oldPath,
                  const WCHAR *newPath, unsigned long long bytes);

/* 最近一份日志的路径；没有返回 FALSE */
BOOL JournalLatest(WCHAR *logPath, size_t logPathCch);

/* 日志目录（exe 目录 logs\ 或 %LOCALAPPDATA% 回退，不存在时创建）；没有返回 FALSE */
BOOL JournalDir(WCHAR *dir, size_t dirCch);

/* 读取日志全部行（调用方用 JournalFree 释放） */
BOOL JournalRead(const WCHAR *logPath, JournalList *out);
void JournalFree(JournalList *list);

/* 按日志逆序撤销：新路径还在且旧路径空缺 → 改回原名；结果写入新日志 newLog。
   OK 与 UNDO 两种记录都可逆（因此"撤销"本身可以再被撤销一次）。
   返回 FALSE = 日志读不了或无法创建新日志 */
BOOL JournalUndo(const WCHAR *srcLog, WCHAR *newLog, size_t newLogCch,
                 int *restored, int *skipped, int *failed);

#endif
