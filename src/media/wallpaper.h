#ifndef YC_WALLPAPER_H
#define YC_WALLPAPER_H

#include <stdbool.h>

typedef struct yc_wall_job yc_wall_job;
typedef struct {
    unsigned char *pixels;  /* 交给窗口上传为纹理，随后 free。 */
    int w, h;
    bool custom;
} yc_wall_image;

typedef enum { YC_WALL_LOAD, YC_WALL_CHOOSE, YC_WALL_RESET } yc_wall_action;
yc_wall_job *yc_wall_start(bool dark, yc_wall_action action, const char *path);
bool yc_wall_finish(yc_wall_job *job, bool wait, yc_wall_image *image);

#endif

