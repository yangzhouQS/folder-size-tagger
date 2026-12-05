/* item.h - 数据模型与单文件夹处理流程（统计 → 分类 → 预览名 → 改名），GUI 与 CLI 共用 */
#ifndef FST_ITEM_H
#define FST_ITEM_H

#include "common.h"
#include "scan.h"
#include <stddef.h>

#define FST_MSG_LEN 200
#define FST_NAME_LEN 300

typedef enum {
    ST_PENDING = 0,   /* 待统计 */
    ST_SCANNING,      /* 扫描中 */
    ST_READY,         /* 可重命名 */
    ST_READY_WARN,    /* 可重命名（有无权限子目录或用户强制勾选） */
    ST_UNCHANGED,     /* 后缀已是最新 */
    ST_SKIP_PARTIAL,  /* 跳过：疑似下载未完成 */
    ST_SKIP_RECENT,   /* 跳过：最近有文件改动 */
    ST_SKIP_SYSTEM,   /* 跳过：系统目录 */
    ST_MISSING,       /* 路径不存在 */
    ST_RENAMED,       /* 已重命名 */
    ST_FAILED         /* 改名失败 */
} ItemStatus;

typedef struct {
    WCHAR *path;                 /* 规范化路径（malloc），改名成功后更新 */
    WCHAR newName[FST_NAME_LEN]; /* 预览：新文件夹名 */
    WCHAR message[FST_MSG_LEN];  /* 状态说明 / 失败原因 */
    WCHAR sizeText[32];          /* 大小文本，如 16.5G */
    unsigned long long bytes;
    unsigned long files, dirs, denied, linksSkipped, partial;
    FILETIME newestWrite;
    ItemStatus status;
    BOOL checked;                /* 是否参与本次执行 */
} FolderItem;

typedef struct {
    volatile LONG *cancel; /* 可为 NULL */
    void (*progress)(void *ctx, const ScanResult *soFar);
    void *ctx;
} ItemCtl;

/* 初始化一个列表项（拷贝路径）。失败返回 FALSE */
BOOL ItemInit(FolderItem *item, const WCHAR *normalizedPath);
void ItemFree(FolderItem *item);

/* 路径规范化 + 基础检查。norm/normCch 可为 NULL/0（只检查）。返回 0 = 可加入列表；否则：
   ERROR_PATH_NOT_FOUND 不存在 / ERROR_DIRECTORY 不是文件夹 / ERROR_ACCESS_DENIED 是盘符根或无权限 */
DWORD ItemProbe(const WCHAR *input, WCHAR *norm, size_t normCch);

/* 列表中是否已有该路径（不区分大小写） */
BOOL ItemListContains(const FolderItem *items, size_t count, const WCHAR *normalizedPath);

/* 扫描并分类：填 bytes/files/.../sizeText/newName/status/message/checked。
   返回 0；ERROR_CANCELLED（status 回到 ST_PENDING）；其余为无法访问的错误码 */
DWORD ItemEvaluate(FolderItem *item, const ItemCtl *ctl);

/* 是否允许勾选执行 */
BOOL ItemCanCheck(const FolderItem *item);

/* 用户勾选了被跳过项 → 转 READY_WARN（系统目录/不存在/无需修改不可强制） */
void ItemForce(FolderItem *item);

/* 改名并写日志。仅处理 READY / READY_WARN。返回 0 成功；否则 Win32 错误码，status=ST_FAILED */
DWORD ItemApply(FolderItem *item, const WCHAR *logPath);

/* 去掉大小后缀（没有后缀则状态置为 ST_UNCHANGED） */
DWORD ItemStrip(FolderItem *item, const WCHAR *logPath);

/* 状态短名（JSON）与中文标签（界面） */
const char *ItemStatusName(ItemStatus st);
void ItemStatusText(const FolderItem *item, WCHAR *out, size_t outCch);

/* 父目录的一级子目录 → 列表项数组（malloc，调用方逐个 ItemFree 后 free）。
   返回个数；0 个时 *out 为 NULL */
size_t ItemExpandChildren(const WCHAR *parentNormalized, FolderItem **out);

#endif
