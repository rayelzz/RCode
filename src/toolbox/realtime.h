#ifndef RCODE_TOOL_REALTIME_H
#define RCODE_TOOL_REALTIME_H
#include <stdbool.h>
#include <stddef.h>

typedef struct yc_realtime yc_realtime;
yc_realtime *yc_realtime_open(const char *wire,const char *model,const char *key,const char *vocab);
bool yc_realtime_feed(yc_realtime *r,const void *data,size_t n);
void yc_realtime_end(yc_realtime *r,bool cancel);
bool yc_realtime_run(yc_realtime *r,void (*emit)(void *,const char *,bool),void *user);
void yc_realtime_free(yc_realtime *r);
#endif
