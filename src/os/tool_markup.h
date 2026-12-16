#ifndef RCODE_TOOL_MARKUP_H
#define RCODE_TOOL_MARKUP_H
#include <stdbool.h>
#include <stdint.h>

enum { YC_BOX, YC_BLOCK, YC_OVAL, YC_LINE, YC_ARROW, YC_PEN, YC_HIGHLIGHT, YC_MOSAIC, YC_LABEL, YC_NUMBER, YC_CALLOUT, YC_MARK_TYPES };
enum { YC_MARKS=200, YC_POINTS=192, YC_INKS=6, YC_MARK_BYTES=768u<<10 };
typedef struct {
    int x,y,x2,y2,type,color,stroke,shape,effect;
    int points[YC_POINTS][2],count;
    char text[256];
} yc_mark;
static inline bool yc_caption(int type) { return type==YC_LABEL || type==YC_CALLOUT; }
void yc_caption_size(const yc_mark *v,double *width,double *height);
bool yc_mark_text_boxes(uint8_t *data,int w,int h,yc_mark *v);
typedef struct { int background,padding,radius,shadow; } yc_frame_style;
uint8_t *yc_shot_frame(uint8_t *data,uint32_t *width,uint32_t *height,yc_frame_style style,double scale);
bool yc_shot_wallpaper(int index);
bool yc_shot_native(void);
uint8_t *yc_shot_freeze(void *window,bool next,bool primary,int *width,int *height);
bool yc_shot_window(float x,float y,float *rect);
bool yc_tools_paint(uint8_t *pixels,int width,int height,const yc_mark *marks,int count,double scale);
int yc_tools_save_image(void *window,const char *file);
void yc_tools_pin(const char *file);
#endif
