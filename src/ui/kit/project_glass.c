/* 原版 GlassCard 的无色折射和光影，离线取样见 tools/gen-project-glass.cjs。
 * 只在第一次画玻璃时解压。各项目共用纹理，按项目错开播放，不逐帧上传。 */
#include "ui/ui_internal.h"
#include <stdlib.h>
#include <math.h>
#include <zstd.h>

extern const unsigned char yc_glass_alpha[];
extern const size_t yc_glass_size;
/* 两套 17 秒循环的透明高光。主题切换只改纹理坐标，不再给浅色图块叠灰。 */
enum { SIDE = 80, FRAMES = 136, COLS = 8, ROWS = 2 * FRAMES / COLS };

static cui_texture glass_atlas(cui_ctx *ui) {
    static cui_texture tex;
    if (tex) return tex;
    size_t n = SIDE * SIDE * COLS * ROWS;
    uint8_t *alpha = malloc(n), *rgba = malloc(n * 4);
    if (alpha && rgba && ZSTD_decompress(alpha, n, yc_glass_alpha, yc_glass_size) == n) {
        for (size_t i = 0; i < n; i++) {
            rgba[i * 4] = rgba[i * 4 + 1] = rgba[i * 4 + 2] = 255;
            rgba[i * 4 + 3] = alpha[i];
        }
        tex = cui_image_create(ui, SIDE * COLS, SIDE * ROWS, rgba);
    }
    free(alpha);
    free(rgba);
    return tex;
}

static cui_rect frame_uv(int i) {
    return (cui_rect){ (float)(i % COLS) / COLS, (float)(i / COLS) / ROWS, 1.0f / COLS, 1.0f / ROWS };
}

void kit_project_glass(cui_ctx *ui, cui_rect box, int64_t key, double clock) {
    cui_texture tex = glass_atlas(ui);
    int i = ((int)(clock * 8) + (int)((uint64_t)key % FRAMES) * 13) % FRAMES;
    if (!ui_pal()->dark) i += FRAMES;
    float radius = fminf(box.w, box.h) * 0.30f;
    /* 纯白底保留一点冷色透光，白色高光才有对比。 */
    cui_color tint = ui_pal()->dark ? (cui_color){0} : (cui_color){106,155,219,15};
    cui_draw_glass(ui, box, radius, tint, tint);
    cui_draw_image(ui, tex, box, frame_uv(i), CUI_CORNERS(radius), (cui_color){255,255,255,255});
}
