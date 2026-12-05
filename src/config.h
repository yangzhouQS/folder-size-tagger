/* config.h - INI 配置：读取到全局 g_set（exe 目录优先，%APPDATA% 回退） */
#ifndef FST_CONFIG_H
#define FST_CONFIG_H

#include "common.h"
#include "format.h"

typedef struct {
    UnitRule unit;              /* 单位规则 */
    RoundMode round;            /* 截断 / 四舍五入 */
    int maxDecimals;            /* 极小值最大精度 1..6 */
    WCHAR pattern[32];          /* 后缀模板，默认 -{size} */
    WCHAR units[64];            /* 剥离旧后缀时识别的单位，逗号分隔 */
    BOOL skipPartial;           /* 检出下载临时文件则跳过 */
    int skipRecentMinutes;      /* 最近 N 分钟内有改动则跳过，0 = 关闭 */
    BOOL protectSystemDirs;     /* 系统目录保护 */
    WCHAR partialExts[256];     /* 分号分隔的临时文件扩展名 */
    BOOL confirmBeforeApply;    /* 执行前二次确认 */
    int winW, winH;             /* 窗口尺寸（96 DPI 像素） */
} Settings;

extern Settings g_set;

void ConfigLoad(void); /* INI → g_set，并修正非法值（无 INI 时全部取默认值） */
void ConfigSave(void); /* g_set → INI */

#endif
