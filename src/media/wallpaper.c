/* 读取和解码设备本地的壁纸。不随项目传输，不在绘制线程解码大图。 */
#include "media/wallpaper.h"
#include "base/util.h"
#include "media/image.h"
#include <uv.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#ifdef __APPLE__
#include <zstd.h>
#endif

extern const unsigned char yc_wall_light[], yc_wall_dark[];
extern const size_t yc_wall_light_size, yc_wall_dark_size;
#ifdef __APPLE__
/* os/wallpaper_mac.m。像素放在单独的映射里：malloc 释放大块后会留在进程里继续计入占用。 */
unsigned char *yc_wallpaper_pixels(const void *bytes, size_t length, bool preset, int *width, int *height, size_t *mapped);
unsigned char *yc_wallpaper_astc(unsigned char *rgba, int *width, int *height, size_t tail, size_t *mapped);
void *yc_wallpaper_map(size_t size);
void yc_wallpaper_release(void *pixels, size_t mapped);
#else
static uint8_t *allocate(void *u, size_t n) { (void)u; return malloc(n); }
static void release(void *u, uint8_t *p, size_t n) { (void)u; (void)n; free(p); }
static unsigned char *yc_wallpaper_pixels(const void *bytes, size_t length, bool preset, int *width, int *height, size_t *mapped) {
    (void)preset;
    *mapped = 0;
    unsigned char *rgba = NULL;
    uint32_t w, h;
    size_t n;
    if (!yc_decode_image(bytes, length, &(yc_png_alloc){allocate, release, NULL}, &w, &h, &rgba, &n)) return NULL;
    *width = (int)w;
    *height = (int)h;
    return rgba;
}
#endif

void yc_wall_image_free(yc_wall_image *image) {
#ifdef __APPLE__
    if (image->mapped) yc_wallpaper_release(image->pixels, image->mapped);
    else
#endif
    free(image->pixels);
    image->pixels = NULL;
    image->mapped = 0;
}

static const size_t max_bytes = 32u << 20;

static char *local_file(bool dark, const char *kind) {
    const char *local = getenv("RCODE_LOCAL_DATA");
    char *base = local && *local ? yc_path_fwd_dup(local) : yc_data_dir();
    char *file = yc_printf("%s/wallpaper-%s.%s", base, dark ? "dark" : "light", kind);
    free(base);
    return file;
}

struct yc_wall_job {
    uv_thread_t thread;
    uv_sem_t done;
    yc_wall_image image;
    yc_wall_action action;
    char *source;
    bool dark, astc;
};

#ifdef __APPLE__
/* 压好的壁纸存一份（wallpaper-<模式>.astc，每个模式一份，换图时覆盖），以后启动直接读。栅格化内置 SVG 约 0.7 秒，
 * 还会在系统的分配器里留下几十 MB 不归还的缓冲。文件是数据块加末尾 24 字节的标记：标识、宽、高、来源内容的哈希。 */
typedef struct { char magic[8]; uint32_t w, h; uint64_t source; } astc_tail;
#define ASTC_MAGIC "RCWALL1"   /* 压缩方式变了就换一个，旧文件随之作废 */
#define ASTC_MAX (4096u / 4 * (4096u / 4) * 16)   /* 最长边 4096 */

static uint64_t hash_of(const void *bytes, size_t n) {   /* FNV-1a */
    const unsigned char *p = bytes;
    uint64_t h = 14695981039346656037ull;
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 1099511628211ull;
    return h;
}

static bool read_astc(const char *path, uint64_t source, yc_wall_image *image) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    astc_tail t = {{0}, 0, 0, 0};
    long size = fseek(f, 0, SEEK_END) ? -1 : ftell(f);
    bool ok = size > (long)sizeof t && (size_t)size <= ASTC_MAX + sizeof t && !fseek(f, size - (long)sizeof t, SEEK_SET) &&
        fread(&t, sizeof t, 1, f) == 1 && !memcmp(t.magic, ASTC_MAGIC, sizeof t.magic) && t.source == source &&
        t.w >= 4 && t.h >= 4 && t.w <= 4096 && t.h <= 4096 && t.w % 4 == 0 && t.h % 4 == 0 && (size_t)size - sizeof t == (size_t)t.w * t.h;
    unsigned char *blocks = ok && !fseek(f, 0, SEEK_SET) ? yc_wallpaper_map((size_t)size) : NULL;
    ok = blocks && fread(blocks, (size_t)size, 1, f) == 1;
    fclose(f);
    if (!ok) {
        if (blocks) yc_wallpaper_release(blocks, (size_t)size);
        return false;
    }
    image->pixels = blocks;
    image->mapped = (size_t)size;
    image->w = (int)t.w;
    image->h = (int)t.h;
    image->astc = true;
    return true;
}

static void compress(yc_wall_image *image, const char *path, uint64_t source) {
    size_t size;
    unsigned char *blocks = yc_wallpaper_astc(image->pixels, &image->w, &image->h, sizeof(astc_tail), &size);
    if (!blocks) return;
    yc_wall_image_free(image);
    image->pixels = blocks;
    image->mapped = size;
    image->astc = true;
    astc_tail t = { ASTC_MAGIC, (uint32_t)image->w, (uint32_t)image->h, source };
    memcpy(blocks + size - sizeof t, &t, sizeof t);
    yc_write_atomic(path, (const char *)blocks, size);   /* 写不成也不影响这次显示 */
}
#endif

/* 内置的一张：macOS 是 zstd 压过的 SVG，其他平台是 JPEG */
static unsigned char *preset_pixels(const unsigned char *bytes, size_t length, int *width, int *height, size_t *mapped) {
#ifdef __APPLE__
    unsigned long long n = ZSTD_getFrameContentSize(bytes, length);
    char *svg = n && n < (1u << 20) ? malloc((size_t)n) : NULL;
    unsigned char *pixels = svg && ZSTD_decompress(svg, (size_t)n, bytes, length) == n
        ? yc_wallpaper_pixels(svg, (size_t)n, true, width, height, mapped) : NULL;
    free(svg);
    return pixels;
#else
    return yc_wallpaper_pixels(bytes, length, true, width, height, mapped);
#endif
}

static void prepare(void *arg) {
    yc_wall_job *job = arg;
    yc_wall_image *image = &job->image;
    bool preview = job->action == YC_WALL_PREVIEW;
    char *file = preview ? NULL : local_file(job->dark, "image");
    size_t n = 0;
    char *data = job->action == YC_WALL_RESET ? NULL :
        yc_read_file(job->source ? job->source : file, max_bytes, &n);
    const unsigned char *preset = job->dark ? yc_wall_dark : yc_wall_light;
    size_t preset_size = job->dark ? yc_wall_dark_size : yc_wall_light_size;
#ifdef __APPLE__
    char *cache = job->astc && !preview ? local_file(job->dark, "astc") : NULL;
    uint64_t source = !cache ? 0 : data && n ? hash_of(data, n) : hash_of(preset, preset_size);
    if (cache && job->action == YC_WALL_LOAD && read_astc(cache, source, image)) image->custom = data && n;
#endif
    if (!image->pixels && data && n) {
        image->pixels = yc_wallpaper_pixels(data, n, false, &image->w, &image->h, &image->mapped);
        image->custom = image->pixels != NULL;
    }
    if (preview && image->pixels) {
        /* 裁剪只需一份有上限的预览，原图不写入数据目录。 */
        uint32_t w, h;
        uint8_t *scaled = yc_image_shrink(image->pixels, image->w, image->h, 2048, &w, &h);
        if (scaled) {
            yc_wall_image_free(image);
            image->pixels = scaled;
            image->w = (int)w;
            image->h = (int)h;
        }
#ifdef __APPLE__
        /* NSBitmapImageRep 输出预乘色，纹理和 PNG 编码器都需要直通透明度。 */
        for (int i = 0; i < image->w * image->h; i++) {
            uint8_t *p = image->pixels + 4 * i;
            if (p[3] && p[3] < 255)
                for (int c = 0; c < 3; c++) p[c] = (uint8_t)((p[c] * 255 + p[3] / 2) / p[3]);
        }
#endif
    }
    if (!preview && !image->pixels && job->action != YC_WALL_CHOOSE) {
        image->pixels = preset_pixels(preset, preset_size, &image->w, &image->h, &image->mapped);
#ifdef __APPLE__
        if (cache) source = hash_of(preset, preset_size);   /* 本地副本解不开，用的是内置图 */
#endif
    }
    /* 新图解码成功才替换本地副本。恢复默认只删除本客户端持有的副本。 */
    if (image->pixels && ((job->action == YC_WALL_CHOOSE && !yc_write_atomic(file, data, n)) ||
        (job->action == YC_WALL_RESET && yc_file_exists(file) && remove(file) != 0))) yc_wall_image_free(image);
#ifdef __APPLE__
    if (cache && image->pixels && !image->astc) compress(image, cache, source);
    free(cache);
#endif
    free(file);
    free(data);
    uv_sem_post(&job->done);
}

yc_wall_job *yc_wall_start(bool dark, yc_wall_action action, const char *path, bool astc) {
    yc_wall_job *job = calloc(1, sizeof *job);
    if (!job) return NULL;
    job->action = action;
    job->dark = dark;
    job->astc = astc;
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
