/* common.h - 全局编译环境统一定义（所有 .c 首先包含本文件） */
#ifndef FST_COMMON_H
#define FST_COMMON_H

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601 /* Windows 7+ */
#endif

#include <windows.h>

#define FST_APP_TITLE L"文件夹大小标注工具 - folder-size-tagger"
#define FST_CD_ADD_PATH 0x4653 /* WM_COPYDATA 的 dwData：转交一个文件夹路径 */

#endif
