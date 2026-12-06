/* views.h - 列表与状态栏：列定义、行文本、勾选规则、按钮可用性 */
#ifndef FST_VIEWS_H
#define FST_VIEWS_H

#include "common.h"
#include <commctrl.h>

void ViewsInitColumns(void);
void ViewsFitLastColumn(void); /* 末列填充剩余宽度（窗口尺寸变化后调用） */
int ViewsAddItem(const WCHAR *normalizedPath); /* 追加数据项并插入一行，返回下标（-1 = 失败） */
void ViewsClearAll(void);
void ViewsRemoveSelected(void);
void ViewsRefreshRow(int index);
void ViewsRefreshAll(void);
void ViewsSetCheck(int index, BOOL checked); /* 程序设置勾选状态（会同步 item->checked） */
void ViewsUpdateControls(void);              /* 按当前状态启用/禁用按钮 */
void ViewsUpdateStatus(const WCHAR *progress); /* progress 为 NULL 时只刷新汇总 */
int ViewsCountChecked(void);
int ViewsRowToIndex(int row); /* ListView 行号 → items 下标（-1 = 无效） */
void ViewsOnGetDispInfo(NMLVDISPINFOW *di);
BOOL ViewsOnItemChanging(NMLISTVIEW *lv); /* 返回 TRUE = 拒绝本次改变 */
void ViewsOnItemChanged(NMLISTVIEW *lv);

#endif
