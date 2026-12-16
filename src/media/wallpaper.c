/* 读取和解码设备本地的壁纸。不随项目传输，不在绘制线程解码大图。 */
#include "media/wallpaper.h"
#include "base/util.h"
#include "media/image.h"
#include <uv.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>

extern const unsigned char yc_wall_light[], yc_wall_dark[];
extern const size_t yc_wall_light_size, yc_wall_dark_size;
#ifdef __APPLE__
unsigned char *yc_wallpaper_pixels(const void *bytes, size_t length, bool preset, int *width, int *height);
#else
static uint8_t *allocate(void *u, size_t n) { (void)u; return malloc(n); }
static void release(void *u, uint8_t *p, size_t n) { (void)u; (void)n; free(p); }
static unsigned char *yc_wallpaper_pixels(const void *bytes, size_t length, bool preset, int *width, int *height) {
    (void)preset;
    unsigned char *rgba = NULL;
    uint32_t w, h;
    size_t n;
    if (!yc_decode_image(bytes, length, &(yc_png_alloc){allocate, release, NULL}, &w, &h, &rgba, &n)) return NULL;
    *width = (int)w;
    *height = (int)h;
    return rgba;
}
#endif

static const size_t max_bytes = 32u << 20;

static char *local_file(bool dark) {
    const char *local = getenv("RCODE_LOCAL_DATA");
    char *base = local && *local ? yc_path_fwd_dup(local) : yc_data_dir();
    char *file = yc_printf("%s/wallpaper-%s.image", base, dark ? "dark" : "light");
    free(base);
    return file;
}

struct yc_wall_job {
    uv_thread_t thread;
    uv_sem_t done;
    yc_wall_image image;
    yc_wall_action action;
    char *source;
    bool dark;
};

static void prepare(void *arg) {
    yc_wall_job *job = arg;
    yc_wall_image *image = &job->image;
    char *file = local_file(job->dark);
    size_t n = 0;
    char *data = job->action == YC_WALL_RESET ? NULL :
        yc_read_file(job->source ? job->source : file, max_bytes, &n);
    if (data && n) {
        image->pixels = yc_wallpaper_pixels(data, n, false, &image->w, &image->h);
        image->custom = image->pixels != NULL;
    }
    if (!image->pixels && job->action != YC_WALL_CHOOSE) {
        image->pixels = yc_wallpaper_pixels(job->dark ? yc_wall_dark : yc_wall_light,
            job->dark ? yc_wall_dark_size : yc_wall_light_size, true, &image->w, &image->h);
    }
    /* 新图解码成功才替换本地副本。恢复默认只删除本客户端持有的副本。 */
    if (image->pixels && ((job->action == YC_WALL_CHOOSE && !yc_write_atomic(file, data, n)) ||
        (job->action == YC_WALL_RESET && yc_file_exists(file) && remove(file) != 0))) {
        free(image->pixels);
        image->pixels = NULL;
    }
    free(file);
    free(data);
    uv_sem_post(&job->done);
}

yc_wall_job *yc_wall_start(bool dark, yc_wall_action action, const char *path) {
    yc_wall_job *job = calloc(1, sizeof *job);
    if (!job) return NULL;
    job->action = action;
    job->dark = dark;
    if (path) job->source = yc_strdup(path);
    if (uv_sem_init(&job->done, 0) == 0) {
        if (uv_thread_create(&job->thread, prepare, job) == 0) return job;
        uv_sem_destroy(&job->done);
    }
    free(job->source);
    free(job);
    return NULL;
}

bool yc_wall_finish(yc_wall_job *job, bool wait, yc_wall_image *image) {
    if (!wait && uv_sem_trywait(&job->done)) return false;
    uv_thread_join(&job->thread);
    uv_sem_destroy(&job->done);
    *image = job->image;
    free(job->source);
    free(job);
    return true;
}
