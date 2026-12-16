#ifndef RCODE_TOOL_SCROLL_H
#define RCODE_TOOL_SCROLL_H
#include <stdint.h>
#include <stddef.h>
typedef int (*yc_scroll_add_fn)(void *,const uint8_t *,int,int,int);
typedef uint8_t *(*yc_scroll_finish_fn)(void *,size_t *);
int yc_tools_scroll(const char *path,void *data,yc_scroll_add_fn add,yc_scroll_finish_fn finish);
#endif
