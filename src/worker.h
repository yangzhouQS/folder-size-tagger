/* worker.h - 后台线程与消息协议 */
#ifndef FST_WORKER_H
#define FST_WORKER_H

#include "common.h"
#include "item.h"

typedef enum { WK_SCAN = 0, WK_APPLY, WK_UNDO, WK_STRIP } WorkKind;

/* 通过 WM_APP_WORK 的 lParam 传给 UI 线程（堆分配，UI 线程释放） */
typedef struct {
    int index;   /* >=0：items 下标；-1：批次结束；-2：进度 */
    ItemStatus status;
    DWORD error;
    ScanResult scan;
    WCHAR message[FST_MSG_LEN];
    char errorName[24];      /* 失败短名 */
    int total, ok, fail, skip; /* 批次结束汇总；进度消息里 total = 当前项下标 */
} WorkMsg;

void WorkerStart(WorkKind kind);        /* 已在运行时不做任何事 */
void WorkerCancel(void);                /* 请求取消 */
void WorkerFinish(void);                /* 批次结束消息处理后调用：回收线程句柄，busy 置 FALSE */
void WorkerShutdown(DWORD timeoutMs);   /* 关闭窗口前：取消并等待线程退出 */

#endif
