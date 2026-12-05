/* gui.h - 主窗口外壳 */
#ifndef FST_GUI_H
#define FST_GUI_H

#include "common.h"

/* 创建主窗口并显示；失败返回 FALSE */
BOOL GuiCreateMain(HINSTANCE hInst, int nCmdShow);

/* 按当前窗口尺寸重新排布控件（busy 状态变化时由 views.c 调用） */
void GuiRelayout(void);

#endif
