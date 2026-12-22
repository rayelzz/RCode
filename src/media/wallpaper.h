#ifndef YC_WALLPAPER_H
#define YC_WALLPAPER_H

#include <stdbool.h>
#include <stddef.h>

typedef struct yc_wall_job yc_wall_job;
typedef struct {
    unsigned char *pixels;  /* RGBA8，或 ASTC 4x4 的数据块。上传为纹理后用 yc_wall_image_free 归还。 */
    size_t mapped;          /* 大于 0：单独映射的内存，归还时直接还给系统。0：malloc。 */
    int w, h;
    bool custom, astc;
} yc_wall_image;
void yc_wall_image_free(yc_wall_image *image);

/* 预览只解码用户选中的图片，不访问壁纸设置或回退到预设。 */
typedef enum { YC_WALL_LOAD, YC_WALL_CHOOSE, YC_WALL_RESET, YC_WALL_PREVIEW } yc_wall_action;
/* astc：窗口的 GPU 能直接采样 ASTC。压不成（含透明的图、系统不支持）时仍给 RGBA8。预览始终是 RGBA8。 */
yc_wall_job *yc_wall_start(bool dark, yc_wall_action action, const char *path, bool astc);
bool yc_wall_finish(yc_wall_job *job, bool wait, yc_wall_image *image);

#endif

