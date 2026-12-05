/* rename.c - 目录改名实现：MoveFileExW 同卷改名，扩展长度路径支持超长路径 */
#include "common.h"
#include <stdlib.h>
#include <wchar.h>

#include "rename.h"
#include "path.h"
#include "wstr.h"

DWORD RenameFolder(const WCHAR *dir, const WCHAR *newLeaf)
{
    WCHAR *parent = NULL, *oldExt = NULL, *newExt = NULL;
    const WCHAR *leaf = NULL;
    DWORD err = 0;

    if (!newLeaf || !newLeaf[0] || wcschr(newLeaf, L'\\') ||
        wcscmp(newLeaf, L".") == 0 || wcscmp(newLeaf, L"..") == 0)
        return ERROR_INVALID_NAME;
    if (wcslen(newLeaf) > FST_MAX_LEAF)
        return ERROR_FILENAME_EXCED_RANGE;

    parent = (WCHAR *)malloc(FST_MAX_PATH * sizeof(WCHAR));
    newExt = (WCHAR *)malloc(FST_MAX_PATH * sizeof(WCHAR));
    if (!parent || !newExt) {
        err = ERROR_NOT_ENOUGH_MEMORY;
        goto end;
    }
    if (!PathSplitLeaf(dir, parent, FST_MAX_PATH, &leaf)) {
        err = ERROR_INVALID_NAME;
        goto end;
    }
    if (wcscmp(leaf, newLeaf) == 0)
        goto end; /* 名字未变：视为成功，不调用系统 API */

    oldExt = PathExtend(dir);
    if (!oldExt || !PathExtendJoin(parent, newLeaf, newExt, FST_MAX_PATH)) {
        err = oldExt ? ERROR_FILENAME_EXCED_RANGE : ERROR_NOT_ENOUGH_MEMORY;
        goto end;
    }
    /* 目录内有文件被其他进程占用、无权限、目标重名等情况由系统拒绝，返回错误码 */
    if (!MoveFileExW(oldExt, newExt, MOVEFILE_WRITE_THROUGH))
        err = GetLastError();

end:
    free(parent);
    free(oldExt);
    free(newExt);
    return err;
}

const char *RenameErrorName(DWORD err)
{
    switch (err) {
    case 0:                      return "ok";
    case ERROR_ACCESS_DENIED:    return "access_denied";
    case ERROR_SHARING_VIOLATION:return "sharing_violation";
    case ERROR_ALREADY_EXISTS:
    case ERROR_FILE_EXISTS:      return "already_exists";
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:   return "path_not_found";
    case ERROR_FILENAME_EXCED_RANGE: return "name_too_long";
    case ERROR_INVALID_NAME:     return "invalid_name";
    case ERROR_CANCELLED:        return "cancelled";
    default:                     return "error";
    }
}

void RenameErrorMessage(DWORD err, WCHAR *out, size_t outCch)
{
    static const WCHAR *const kSharing =
        L"被占用：关闭正在使用该文件夹内文件的程序（播放器、终端、编辑器等）后重试";
    static const WCHAR *const kDenied =
        L"无权限或被占用：请检查该目录的修改权限；若目录受 Defender“受控文件夹访问”保护，请把本程序加入白名单";
    static const WCHAR *const kExists  = L"目标名称已存在同名文件夹";
    static const WCHAR *const kMissing = L"文件夹已不存在（可能已被移动或删除）";
    static const WCHAR *const kTooLong = L"新名字超过 255 个字符";
    static const WCHAR *const kInvalid = L"新名字无效";

    if (!out || !outCch)
        return;
    if (outCch < 40) {
        out[0] = 0;
        return;
    }
    switch (err) {
    case 0:                      wcscpy(out, L"成功"); return;
    case ERROR_SHARING_VIOLATION: WcsCopy(out, outCch, kSharing); return;
    case ERROR_ACCESS_DENIED:    WcsCopy(out, outCch, kDenied); return;
    case ERROR_ALREADY_EXISTS:
    case ERROR_FILE_EXISTS:      WcsCopy(out, outCch, kExists); return;
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:   WcsCopy(out, outCch, kMissing); return;
    case ERROR_FILENAME_EXCED_RANGE: WcsCopy(out, outCch, kTooLong); return;
    case ERROR_INVALID_NAME:     WcsCopy(out, outCch, kInvalid); return;
    default: {
        /* "改名失败（系统错误码 N）"：手工拼数字，避免格式化函数 */
        WCHAR tmp[12];
        size_t n, k = 0, i;

        wcscpy(out, L"改名失败（系统错误码 ");
        n = wcslen(out);
        do {
            tmp[k++] = (WCHAR)(L'0' + (WCHAR)(err % 10));
            err /= 10;
        } while (err);
        for (i = 0; i < k && n + 1 < outCch; i++)
            out[n++] = tmp[k - 1 - i];
        out[n] = 0;
        WcsAppend(out, outCch, L"）");
        return;
    }
    }
}
