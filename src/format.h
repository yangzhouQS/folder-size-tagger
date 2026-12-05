/* format.h - 大小格式化（整数运算）与后缀生成/识别/剥离 */
#ifndef FST_FORMAT_H
#define FST_FORMAT_H

#include "common.h"
#include <stddef.h>

typedef enum { UNIT_AUTO = 0, UNIT_G, UNIT_M, UNIT_BYTES } UnitRule;
typedef enum { ROUND_TRUNC = 0, ROUND_ROUND } RoundMode;

/* 生成大小文本。out 至少 32 个 WCHAR。
   默认规则：>=1GiB 用 G 一位小数；<1GiB 用 M；小到截断为 0 时逐位加精度（最多 maxDecimals 位） */
void FormatSize(unsigned long long bytes, UnitRule unit, RoundMode round, int maxDecimals,
                WCHAR *out, size_t outCch);

/* 按模板生成后缀文本（{size} 替换为 sizeText）。模板无效或超长返回 FALSE */
BOOL FormatRenderPattern(const WCHAR *pattern, const WCHAR *sizeText, WCHAR *out, size_t outCch);

/* 去掉 leaf 末尾的旧大小后缀（按当前模板识别，并兼容默认的 "-数字单位"）及尾部空白/零宽字符。
   返回 TRUE 表示剥离了旧后缀；out 为剥离后的名字（无后缀时即清理后的原名） */
BOOL FormatStripSuffix(const WCHAR *leaf, const WCHAR *pattern, const WCHAR *units,
                       WCHAR *out, size_t outCch);

/* 叶子名 + 新后缀 → 新叶子名。返回 FALSE 表示结果为空或超长 */
BOOL FormatMakeNewName(const WCHAR *leaf, const WCHAR *pattern, const WCHAR *sizeText,
                       const WCHAR *units, WCHAR *out, size_t outCch);

/* 模板是否合法：含 {size}、长度 1..24、不含反斜杠与制表符 */
BOOL FormatPatternValid(const WCHAR *pattern);

#endif
