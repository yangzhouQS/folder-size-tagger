/* resource.h - 资源与命令 ID 定义
 * 注意：IDI_APP 必须与 res/app.rc 中的 "101 ICON" 数值保持一致
 */
#ifndef FST_RESOURCE_H
#define FST_RESOURCE_H

#include "common.h"

#define IDI_APP 101

/* 菜单命令（菜单在运行时用 AppendMenuW 创建，中文不进 .rc） */
#define IDM_FILE_CLEAR    1101
#define IDM_FILE_EXIT     1102
#define IDM_TOOL_SENDTO   1103
#define IDM_TOOL_OPENLOGS 1104
#define IDM_LIST_OPEN     1105
#define IDM_LIST_COPY     1106
#define IDM_LIST_REMOVE   1107

/* 主窗口控件 ID */
#define IDC_BTN_PICK       2001
#define IDC_BTN_IMPORT     2002
#define IDC_BTN_REMOVE     2003
#define IDC_BTN_CLEAR      2004
#define IDC_BTN_CHECKALL   2005
#define IDC_BTN_UNCHECKALL 2006
#define IDC_BTN_SCAN       2007
#define IDC_LIST           2008
#define IDC_ED_PATTERN     2009
#define IDC_CB_UNIT        2010
#define IDC_CB_ROUND       2011
#define IDC_CHK_SKIP       2012
#define IDC_CHK_PROTECT    2013
#define IDC_BTN_CANCEL     2014
#define IDC_BTN_APPLY      2015
#define IDC_BTN_UNDO       2016
#define IDC_BTN_STRIP      2017

/* 工作线程 → UI 线程的消息（lParam = WorkMsg*，UI 线程负责释放） */
#define WM_APP_WORK (WM_APP + 1)

#endif
