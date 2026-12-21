#ifndef YC_WALLPAPER_H
#define YC_WALLPAPER_H

#include <stdbool.h>

typedef struct yc_wall_job yc_wall_job;
typedef struct {
    unsigned char *pixels;  /* 交给窗口上传为纹理，随后 free。 */
    int w, h;
    bool custom;
} yc_wall_image;

/* 预览只解码用户选中的图片，不访问壁纸设置或回退到预设。 */
typedef enum { YC_WALL_LOAD, YC_WALL_CHOOSE, YC_WALL_RESET, YC_WALL_PREVIEW } yc_wall_action;
yc_wall_job *yc_wall_start(bool dark, yc_wall_action action, const char *path);
bool yc_wall_finish(yc_wall_job *job, bool wait, yc_wall_image *image);

#endif

