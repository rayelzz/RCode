#ifndef RCODE_SCROLL_H
#define RCODE_SCROLL_H
#include <stdint.h>
#include <stddef.h>

/* BGRA 帧来自屏幕采集。向下滚动时只追加新行，不能可靠对齐时保留上一次结果。 */
typedef struct {
    uint8_t *pixels,*previous;
    int width,height,rows,frames;
} yc_scroll;
int yc_scroll_append(void *state,const uint8_t *bytes,int width,int height,int stride);
uint8_t *yc_scroll_png(void *state,size_t *size);
void yc_scroll_end(yc_scroll *state);
#endif
