/* cli.h - 无头命令行模式 */
#ifndef FST_CLI_H
#define FST_CLI_H

/* 命令行含 /list /apply /undo /strip 时执行并返回退出码（0 成功 / 1 部分失败 / 2 参数错误）；
   否则返回 -1，表示应当启动界面 */
int CliDispatch(void);

#endif
