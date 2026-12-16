#ifndef RCODE_TOOL_SOCKET_H
#define RCODE_TOOL_SOCKET_H
#include <stdbool.h>
#include <stddef.h>

/* 一条语音流独占一个连接。仅在调度器的网络线程中调用。 */
void *yc_ws_connect(const char *url,const char **headers);
bool yc_ws_put(void *socket,const void *bytes,size_t count,bool binary);
int yc_ws_read(void *socket,char **bytes,size_t *count);
void yc_ws_close(void *socket);
#endif
