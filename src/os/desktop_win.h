#ifndef RCODE_DESKTOP_WIN_H
#define RCODE_DESKTOP_WIN_H
#include <stdbool.h>
/* 函数只在 Windows 的界面线程调用。事件取走的字符串由调用方释放。 */
enum { WIN_SHOT=1, WIN_OCR, WIN_TRANSLATE_SHOT, WIN_SELECTED, WIN_DICTATE, WIN_RECORD, WIN_HISTORY };
void yc_desktop_start(void *window);
void yc_desktop_stop(void);
bool yc_desktop_keys(bool enabled);
bool yc_desktop_capture(int mode);
int yc_desktop_event(char **out, int *width, int *height);
bool yc_desktop_shortcut(int op);
bool yc_desktop_replace(const char *text);
void yc_desktop_forget(void);
void yc_desktop_raise(void);
#endif
