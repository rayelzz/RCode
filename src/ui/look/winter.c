/* 用工作台已有的矢量画笔画冬景，不读取图片，不建立额外纹理。 */
#include "ui/ui_internal.h"
#include "ui/look/winter.h"
#include <math.h>

typedef struct {
    cui_ctx *ui;
    float x, y, k;
} pen;

static cui_color rgb(unsigned c) { return (cui_color){(uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c, 255}; }
static cui_vec2 at(pen p, float x, float y) { return (cui_vec2){p.x + x * p.k, p.y + y * p.k}; }
static void dot(pen p, float x, float y, float r, unsigned c) { cui_draw_circle(p.ui, at(p, x, y), r * p.k, rgb(c)); }
static void rect(pen p, float x, float y, float w, float h, float radius, unsigned c) {
    cui_vec2 a = at(p, x, y);
    cui_draw_rect(p.ui, (cui_rect){a.x, a.y, w * p.k, h * p.k}, CUI_CORNERS(radius * p.k), rgb(c));
}
static void line(pen p, float x, float y, float u, float v, float width, unsigned c) {
    cui_draw_line(p.ui, at(p, x, y), at(p, u, v), width * p.k, rgb(c));
}
static void tri(pen p, float x, float y, float u, float v, float a, float b, unsigned c) {
    cui_vec2 pts[] = {at(p, x, y), at(p, u, v), at(p, a, b)};
    cui_draw_polygon(p.ui, pts, 3, rgb(c));
}

void winter_mark(cui_ctx *ui, int pose, float x, float y, float size) {
    pen p = {ui, x - size / 2, y - size / 2, size / 24};
    if (pose == WINTER_DONE) {
        dot(p, 8, 5, 4, 0xffb43b);
        dot(p, 16, 5, 4, 0xffb43b);
        rect(p, 2, 9, 20, 14, 3, 0xe74944);
        rect(p, 1, 7, 22, 6, 1.5f, 0xff7760);
        rect(p, 10, 6, 4, 17, 1, 0xffdc72);
    } else if (pose == WINTER_QUESTION) {
        dot(p, 12, 12, 11, 0xffc260);
        cui_draw_arc(ui, at(p, 12, 9), 3.3f * p.k, -3.14f, 1.57f, 2.5f * p.k, rgb(0x523529));
        rect(p, 10.9f, 11, 2.4f, 4, 1, 0x523529);
        dot(p, 12, 18, 1.5f, 0x523529);
    } else {
        cui_draw_circle(ui, at(p, 12, 14), size * .6f, (cui_color){255, 184, 45, 45});
        cui_draw_arc(ui, at(p, 12, 7), 4.5f * p.k, 3.14f, 6.28f, 1.8f * p.k, rgb(0xffbd53));
        rect(p, 5, 8, 14, 13, 3, 0xffb13c);
        rect(p, 9, 9, 6, 10, 2, 0xfff6bc);
        rect(p, 4, 6, 16, 4, 1.6f, 0xe86d3e);
        rect(p, 4, 19, 16, 4, 1.6f, 0xc34e32);
    }
}

void winter_penguin(cui_ctx *ui, int pose, float x, float bottom, float h, float time, bool lifted) {
    const unsigned ink = 0x15243d, wing = 0x273c58, red = 0xef5045, white = 0xfffcf4, gold = 0xffb448;
    pen p = {ui, x - h * .5f, bottom - h, h / 100};
    bool work = pose == WINTER_WORK, rest = pose == WINTER_REST, done = pose == WINTER_DONE;
    float tick = sinf(time * 16), bob = 1.1f * sinf(time * 3);
    if (!lifted) rect(p, 17, 95, 67, 5, 2.5f, 0x87a9c9);
    rect(p, 22, 90, 23, 8, 4, gold);
    rect(p, 54, 90, 23, 8, 4, gold);
    rect(p, 20, 42, 60, 53, 26, ink);
    rect(p, 29, 52, 42, 41, 20, 0xe5f2ff);
    rect(p, 33, 56, 34, 33, 16, white);
    line(p, 61, 62, 70, 81, 9, 0xbe3437);
    line(p, 64, 76, 72, 72, 2, 0xffba79);
    rect(p, 19, 58, 62, 11, 5.5f, red);
    for (int i = 0; i < 4; i++) rect(p, 29 + i * 12, 60, 3, 8, 1, 0xff9963);
    pen head = p;
    head.y += bob * p.k;
    rect(head, 18, 21, 64, 42, 21, ink);
    dot(head, 39, 48, 14, white);
    dot(head, 61, 48, 14, white);
    rect(head, 31, 43, 38, 19, 9, white);
    for (int i = -1; i <= 1; i += 2) {
        float eye = 50 + i * 11;
        if (rest || done || (time > 0 && fmodf(time, 4.4f) > 4.25f))
            cui_draw_arc(ui, at(head, eye, done ? 51 : 46), 4 * p.k, done ? 3.14f : 0, done ? 6.28f : 3.14f, 2.2f * p.k, rgb(ink));
        else {
            dot(head, eye, 48, 3.8f, ink);
            dot(head, eye + 1, 47, 1.2f, white);
            if (pose == WINTER_ERROR) line(head, eye - 4, 41 + i * 2, eye + 4, 41 - i * 2, 2, ink);
        }
        rect(head, 46 + 18 * i, 52, 8, 4, 2, 0xffaa9a);
    }
    tri(head, 44, 52, 56, 52, 50, 58, gold);
    dot(head, 49, 52, 2, gold);
    dot(head, 51, 52, 2, gold);
    /* 红色针织帽，白色翻边和绒球。 */
    rect(head, 21, 8, 57, 30, 15, 0xc9373c);
    rect(head, 22, 8, 50, 26, 13, red);
    for (int i = -2; i <= 2; i++) line(head, 48 + i * 6, 13, 48 + i * 10, 28, 2, 0xff8768);
    rect(head, 15, 26, 70, 12, 6, 0xc4d9ee);
    rect(head, 15, 25, 70, 10, 5, white);
    dot(head, 45, 8, 8, white);
    dot(head, 40, 7, 4, white);
    dot(head, 49, 10, 5, white);
    float left = lifted ? 9 : done ? 10 : 34, ly = lifted ? 48 : done ? 55 + 5 * sinf(time * 7) : 80 + tick * (work ? 2 : 0);
    line(p, 25, 70, left, ly, 11, wing);
    dot(p, left, ly, 5.5f, wing);
    bool ask = pose == WINTER_ASK || pose == WINTER_QUESTION;
    float right = lifted ? 92 : ask ? 86 : 69, ry = lifted ? 48 : ask ? 62 : 80 - tick * (work ? 2 : 0);
    line(p, 74, 70, right, ry, 11, wing);
    dot(p, right, ry, 5.5f, wing);
    if (lifted) return;
    if (work) {
        rect(p, 38, 68, 52, 28, 4, 0x48628a);
        rect(p, 39, 69, 50, 25, 3, 0x92b5e0);
        rect(p, 29, 94, 63, 4, 2, 0xdcecff);
        for (int i = -1; i <= 1; i += 2) {
            line(p, 64 + i * 3, 78, 64 + i * 7, 82, 2, white);
            line(p, 64 + i * 7, 82, 64 + i * 3, 86, 2, white);
        }
        dot(p, 10, 87, 6, red);
        dot(p, 10, 87, 3, ink);
        rect(p, 11, 80, 16, 17, 4, red);
        rect(p, 11, 80, 16, 3, 1, white);
        if (time > 0)
            for (int i = 0; i < 3; i++) {
                float t = fmodf(time * .6f + i / 3.f, 1);
                cui_draw_circle(ui, at(p, 18 + 2 * sinf(8 * t), 76 - 11 * t), p.k * (1 + t), cui_alpha(rgb(0x94b7dc), 1 - t));
            }
    } else if (ask || done) {
        cui_vec2 a = at(p, done ? 64 : 88, done ? 82 : 76);
        winter_mark(ui, pose, a.x, a.y, p.k * (done ? 32 : 25));
    } else if (pose == WINTER_ERROR) {
        rect(p, 63, 73, 14, 9, 3, 0xa9bad3);
        rect(p, 54, 78, 33, 20, 3, 0xbc3842);
        rect(p, 54, 78, 33, 10, 3, 0xff7856);
        rect(p, 68, 85, 6, 6, 1, gold);
    } else if (pose == WINTER_THINK) {
        for (int i = 0; i < 3; i++) dot(p, 84 + 6 * i, 39 - 2 * sinf(time * 6 + i), 2, gold);
    } else if (rest) {
        for (int i = 0; i < 2; i++) {
            float a = 80 + 9 * i, b = 14 - 8 * i + bob;
            line(p, a, b, a + 6, b, 1.5f, 0x82afe0);
            line(p, a + 6, b, a, b + 6, 1.5f, 0x82afe0);
            line(p, a, b + 6, a + 6, b + 6, 1.5f, 0x82afe0);
        }
    }
}

void winter_snowcap(cui_ctx *ui, float x, float y, float w, float h) {
    if (w < 3 || h <= 0) return;
    /* 雪脊两端收细，中间有起伏。底层留一条淡蓝色的阴影。 */
    cui_vec2 ridge[25];
    int steps = w < 40 ? 10 : 24;
    for (int i = 0; i <= steps; i++) {
        float t = (float)i / steps;
        float peak = sinf(t * 3.14159f) * (.57f + .23f * cosf(17 * t) + .18f * sinf(35 * t));
        ridge[i] = (cui_vec2){x + w * t, y - h * (.16f + peak)};
    }
    cui_draw_rect(ui, (cui_rect){x, y - .42f * h, w, .73f * h}, CUI_CORNERS(h * .36f), rgb(0xa6cbea));
    for (int i = 0; i < steps; i++) {
        cui_vec2 band[] = {ridge[i], ridge[i + 1], {ridge[i + 1].x + .6f, y + .45f}, {ridge[i].x - .6f, y + .45f}};
        cui_draw_polygon(ui, band, 4, rgb(0xf0f9ff));
    }
    cui_draw_polyline(ui, ridge, steps + 1, 1.1f, rgb(0xfaffff), false);
    if (w > 60) {
        cui_draw_circle(ui, (cui_vec2){x + w * .19f, y}, .52f * h, rgb(0xd3ebfc));
        cui_draw_circle(ui, (cui_vec2){x + w * .82f, y}, .42f * h, rgb(0xd3ebfc));
    }
}

void winter_lights(cui_ctx *ui, float x, float y, float width, float time) {
    static const unsigned colors[] = {0xff937e, 0xffdb78, 0x63dfc1, 0x91b7ff, 0xffbc77};
    int spans = (int)fmaxf(1, roundf(width / 137));
    float span = width / spans;
    for (int s = 0; s < spans; s++) {
        cui_vec2 a = {x + span * s, y};
        for (int i = 1; i <= 18; i++) {
            float k = i / 18.f;
            cui_vec2 b = {x + span * (s + k), y + 25 * k * (1 - k)};
            cui_draw_line(ui, a, b, 1, ui_c(ui_pal()->separator));
            if (i % 3 == 1) {
                cui_color c = rgb(colors[(6 * s + i / 3) % 5]);
                float light = time > 0 ? .75f + .25f * sinf(time * 2 + i + s) : .95f;
                b.y += 2;
                cui_draw_circle(ui, b, 5, cui_alpha(c, .14f * light));
                cui_draw_circle(ui, b, 2.45f, cui_alpha(c, light));
                cui_draw_circle(ui, (cui_vec2){b.x - .5f, b.y - .7f}, 1, cui_alpha(rgb(0xfffbe8), light));
                b.y -= 2;
            }
            a = b;
        }
    }
}

void winter_truck(cui_ctx *ui, float x, float bottom) {
    pen p = {ui, x, bottom - 32, .65f};
    rect(p, 4, 15, 72, 23, 4, 0xf7a136);
    rect(p, 39, 5, 28, 28, 3, 0xdd7b32);
    rect(p, 44, 9, 18, 15, 2, 0xaee3ff);
    line(p, 39, 5, 69, 5, 4, 0xe3f6ff);
    dot(p, 51, 2, 3, 0xff6651);
    for (int i = 0; i < 2; i++) {
        dot(p, 19 + i * 42, 39, 10, 0x203248);
        dot(p, 19 + i * 42, 39, 5, 0xcce9f7);
    }
    line(p, 70, 37, 87, 37, 5, 0x58728f);
    line(p, 79, 27, 88, 46, 8, 0xf66346);
    for (int i = 0; i < 7; i++) dot(p, 90 + 3 * (i % 3), 45 - i * 2, 4, 0xf1f9ff);
}
