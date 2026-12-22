/* A shortcut pressed in a window, as it is typed: what a page that sets one shows (views/keyrecord.c). macOS only. */
#ifndef YC_SHORTCUT_H
#define YC_SHORTCUT_H
#include <stddef.h>
enum { YC_KEY_WAIT, YC_KEY_DONE, YC_KEY_CANCEL, YC_KEY_CLEAR, YC_KEY_INVALID };
void yc_shortcut_record(void *window);              /* the window's keys come here from now on; NULL: no longer */
int yc_shortcut_read(char *key, size_t cap);        /* YC_KEY_*, and the keys down or pressed: "cmd+alt+a", "rightCmd" */
#endif
