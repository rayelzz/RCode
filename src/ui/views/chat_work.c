/* 一轮工作的标题、工具组和引导线。图标随主题着色，沿用模型选择器的品牌图形。 */
#include "ui/views/chat_work.h"
#include "ui/look/brandicons.h"
#include <math.h>
#include <string.h>

typedef struct {
    char title[320], brand[128];
    const char *glyph;
    float swap, turn;
    bool hover, live, failed, join;
} work_paint;

typedef struct { cui_rect box; char text[320]; } heading_label;

static void heading_text(cui_ctx *ui, cui_color ink, void *user) {
    const heading_label *label = user;
    cui_draw_text(ui, CUI_FONT_MEDIUM, UI_FONT, (cui_vec2){label->box.x, label->box.y}, ink, label->text, -1);
}

static cui_color guide_color(void) { return ui_c(yc_alpha(ui_pal()->text, 0.115f)); }

static void paint_heading(cui_ctx *ui, cui_rect r, void *user) {
    const work_paint *w = user;
    const yc_palette *p = ui_pal();
    float cy = roundf(r.y + r.h / 2);
    cui_rect tile = {roundf(r.x), cy - 9, 22, 18};
    cui_color ink = ui_c(w->failed ? p->error : w->hover ? p->text : p->text_muted);
    yc_color tint = w->failed ? p->error : p->text;
    cui_draw_rect_gradient(ui, tile, CUI_CORNERS(5), ui_c(yc_alpha(tint, w->hover ? 0.20f : 0.14f)),
                           ui_c(yc_alpha(tint, w->hover ? 0.065f : 0.015f)));
    cui_draw_rect_border(ui, tile, CUI_CORNERS(5), (cui_color){0}, ui_c(yc_alpha(tint, 0.12f)), 1);
    if (w->join) {
        float top = tile.y + tile.h;
        cui_draw_rect(ui, (cui_rect){tile.x + 11, top, 1, r.y + r.h - top}, CUI_CORNERS(0), guide_color());
    }
    /* 展开时保留朝下箭头。收起时，悬停让原图标滑出、箭头滑入。 */
    cui_push_clip(ui, tile);
    if (w->swap < 1) {
        cui_rect mark = tile;
        mark.x += tile.w * w->swap;
        float x = mark.x + (mark.w - UI_FONT) / 2, y = cy - UI_FONT / 2;
        if (w->glyph && w->live) kit_paint_loader(ui, (cui_rect){x,y,UI_FONT,UI_FONT}, KIT_LOADER_DOTS, ink, cui_time(ui));
        else if (w->glyph) cui_draw_icon(ui, w->glyph, mark, UI_FONT, ink);
        else if (!ui_icon_brand(ui, w->brand, x, y, UI_FONT, ink)) cui_draw_icon(ui, CUI_ICON_TERMINAL, mark, UI_FONT, ink);
    }
    if (w->swap > 0)
        ui_icon_chevron(ui, tile.x + 11 - (1 - w->swap) * tile.w, cy, 7, w->turn * 1.57079633f, ui_c(p->text));
    cui_pop_clip(ui);
    if (r.w <= WORK_INDENT) return;
    heading_label title;
    title.box = (cui_rect){r.x + WORK_INDENT, ui_text_top(ui, CUI_FONT_MEDIUM, UI_FONT, r.y, r.h), r.w - WORK_INDENT, UI_FONT};
    ui_fit_text(ui, CUI_FONT_MEDIUM, UI_FONT, w->title, title.box.w, false, title.text, sizeof title.text);
    if (w->live) {
        float width = cui_measure_text(ui, CUI_FONT_MEDIUM, UI_FONT, title.text, -1).width;
        kit_paint_sweep(ui, r, title.box.x, width, UI_FONT, cui_time(ui), heading_text, &title);
    } else heading_text(ui, ink, &title);
}

static bool heading(cui_ctx *ui, const char *id, work_paint *w, bool open) {
    w->hover = ui_hovering(ui, id);
    bool arrow = w->hover || (open && !w->live);
    cui_push_id(ui, id);
    w->swap = cui_animate_ease(ui, cui_make_id(ui, "mark"), arrow ? 1 : 0, 0.16f);
    w->turn = cui_animate_ease(ui, cui_make_id(ui, "turn"), open ? 1 : 0, 0.16f);
    cui_pop_id(ui);
    if (w->live) cui_request_wakeup(ui, 1.0f/30);
    cui_canvas_result hit = ui_painted(ui, id, CUI_FILL, CUI_PX(WORK_ROW_H), paint_heading, w, sizeof *w);
    if (hit.hovered) cui_set_cursor(ui, CUI_CURSOR_HAND);
    return hit.clicked;
}

bool ui_work_title(cui_ctx *ui, const ui_thread *t, const ui_item *user) {
    work_paint w = {.live = (user->work & WORK_LIVE) != 0, .failed = (user->work & WORK_ERROR) != 0,
                    .join = (user->work & WORK_JOIN) != 0};
    ui_turn_model model = ui_work_model(t, user, false);
    const char *agent = model.agent ? model.agent : t->agent;
    const ui_agent *a = agent ? model_agent(agent) : NULL;
    const char *id = model.id, *name = model.name;
    const char *brand = yc_brand_for(id) ? id : model_agent_brand(agent);
    yc_snprintf(w.brand, sizeof w.brand, "%s", brand ? brand : "");
    if (!name || !*name) name = id && *id ? id : a && a->name ? a->name : agent;
    char duration[48] = "", status[96] = "";
    int secs = w.live ? (t->started > 0 ? (int)(yc_now() - t->started) : 0) : user->status;
    if (secs > 0) kit_duration_text(duration, sizeof duration, secs);
    if (w.live) yc_snprintf(status, sizeof status, "%s%s%s", TR(chat_status_running), *duration ? " " : "", duration);
    else if (*duration) TRF(status, sizeof status, chat_turn_worked, TS("time", duration));
    yc_snprintf(w.title, sizeof w.title, "%s%s%s", name && *name ? yc_tr_core_rot(name) : TR(chat_tool), *status ? " " : "", status);
    return heading(ui, "work", &w, (user->work & WORK_OPEN) != 0);
}

bool ui_work_group(cui_ctx *ui, const char *label, const char *icon, bool open, bool live, bool failed) {
    work_paint w = {.glyph = icon, .live = live, .failed = failed, .join = open};
    yc_snprintf(w.title, sizeof w.title, "%s", label);
    return heading(ui, "group", &w, open);
}

typedef struct { bool inner, branch, last; } guide_paint;

static void paint_guide(cui_ctx *ui, cui_rect r, void *data) {
    const guide_paint *g = data;
    float x = roundf(r.x + 11), y = r.y + (g->inner ? WORK_STEP_H : WORK_ROW_H) / 2;
    cui_color line = guide_color();
    float bottom = g->last ? y - 8 : r.y + r.h;
    cui_draw_rect(ui, (cui_rect){x, r.y, 1, bottom - r.y}, CUI_CORNERS(0), line);
    if (g->branch) cui_draw_arc(ui, (cui_vec2){x + 8.5f, y - 8}, 8, 1.57079633f, 3.14159265f, 1, line);
}

void ui_work_guide(cui_ctx *ui, bool inner, bool branch, bool last) {
    guide_paint g = {inner, branch, last};
    if (!branch && last) { cui_box(ui, .width = CUI_PX(WORK_INDENT)) {} }
    else cui_canvas(ui, inner ? "inner-guide" : "guide", CUI_PX(WORK_INDENT), CUI_FILL, paint_guide, &g, sizeof g);
}

/* 只拆展示用的命令，不执行、不改写输入。管道保留在同一步，带引号和括号的片段原样显示。 */
typedef struct { const char *p; size_t n; const char *op; } command_part;
#define MAX_PARTS 64

static int command_parts(const char *line, command_part *parts) {
    if (!line || !*line) return 0;
    const char *start = line, *end = line + strlen(line), *op = "";
    /* Codex 常把整行放在一层 shell 的 -c 参数里。 */
    const char *space = strchr(line, ' ');
    if (space) {
        const char *base = space;
        while (base > line && base[-1] != '/') base--;
        size_t n = (size_t)(space - base);
        if ((n == 2 && !memcmp(base, "sh", 2)) || (n == 3 && !memcmp(base, "zsh", 3)) ||
            (n == 4 && !memcmp(base, "bash", 4))) {
            const char *arg = !strncmp(space, " -lc ", 5) ? space + 5 : !strncmp(space, " -c ", 4) ? space + 4 : NULL;
            if (arg && end > arg + 1 && (*arg == '\'' || *arg == '"') && *arg == end[-1] &&
                !memchr(arg + 1, *arg, (size_t)(end - arg - 2))) {
                start = arg + 1;
                end--;
            }
        }
    }
    int count = 0, depth = 0;
    char quote = 0;
    for (const char *p = start; p <= end; p++) {
        const char *sep = NULL;
        if (p < end) {
            if (*p == '\\' && quote != '\'' && p + 1 < end) { p++; continue; }
            if (quote) { if (*p == quote) quote = 0; continue; }
            if (*p == '\'' || *p == '"' || *p == 96) { quote = *p; continue; }
            if (*p == '(' || *p == '{') depth++;
            if ((*p == ')' || *p == '}') && depth) depth--;
            if (depth) continue;
            if (*p == '<' && p[1] == '<') return 0;  /* 多行输入保持原文 */
            if (*p == ';') sep = ";";
            else if (*p == '\n') sep = "";
            else if (*p == '&' && p[1] == '&') sep = "&&";
            else if (*p == '|' && p[1] == '|') sep = "||";
            else continue;
        }
        const char *tail = p;
        while (start < tail && (*start == ' ' || *start == '\t')) start++;
        while (tail > start && (tail[-1] == ' ' || tail[-1] == '\t' || tail[-1] == '\r')) tail--;
        if (tail > start) {
            if (count == MAX_PARTS) return 0;
            parts[count++] = (command_part){start, (size_t)(tail - start), op};
        }
        if (!sep) break;
        if (*sep) op = sep;
        else if (tail > start) op = "";
        if (*sep && sep[1]) p++;
        start = p + 1;
    }
    return quote || depth ? 0 : count;
}

typedef struct {
    char caption[384], meta[96], chips[3][64];
    int tags, extra;
    float turn;
    bool hover, mono, expandable, failed, running;
} step_paint;

static void command_tags(step_paint *s, const command_part *parts, int n) {
    static const char *const quiet[] = {"cd","pwd","echo","printf","true","false","sleep","clear"};
    char seen[MAX_PARTS][64];
    int count = 0;
    for (int i = 0; i < n; i++) {
        const char *p = parts[i].p, *end = p + parts[i].n;
        const char *q = p;
        while (q < end && *q != ' ' && *q != '\t') q++;
        for (const char *c = p; c < q; c++) if (*c == '/') p = c + 1;
        if (p == q || *p == '-' || memchr(p, '=', (size_t)(q - p))) continue;
        char tag[64];
        yc_snprintf(tag, sizeof tag, "%.*s", (int)yc_utf8_cut(p, (size_t)(q - p), sizeof tag - 1), p);
        bool skip = false;
        for (size_t k = 0; k < sizeof quiet / sizeof *quiet; k++) if (!strcmp(tag, quiet[k])) skip = true;
        if (skip) continue;
        /* 只对带子命令的程序补第二个词，路径、搜索串、选项不放进标签。 */
        if (!strcmp(tag, "git") || !strcmp(tag, "npm") || !strcmp(tag, "pnpm") || !strcmp(tag, "cargo") ||
            !strcmp(tag, "go") || !strcmp(tag, "docker") || !strcmp(tag, "yarn")) {
            while (q < end && (*q == ' ' || *q == '\t')) q++;
            size_t len = 0;
            while (q + len < end && q[len] != ' ' && q[len] != '\t') len++;
            if (len && len <= 16 && *q != '-' && strspn(q, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_") >= len)
                yc_snprintf(tag + strlen(tag), sizeof tag - strlen(tag), " %.*s", (int)len, q);
        }
        for (int k = 0; k < count; k++) if (!strcmp(seen[k], tag)) skip = true;
        if (skip) continue;
        yc_snprintf(seen[count], sizeof seen[count], "%s", tag);
        if (count < 3) yc_snprintf(s->chips[s->tags++], sizeof s->chips[0], "%s", tag);
        count++;
    }
    s->extra = count - s->tags;
}

static float pill_width(cui_ctx *ui, const char *text) {
    return fminf(172, ceilf(cui_measure_text(ui, CUI_FONT_MONO, UI_FONT_SMALL, text, -1).width) + 14);
}

static void pill(cui_ctx *ui, float x, float cy, float w, const char *text) {
    const yc_palette *p = ui_pal();
    cui_draw_rect(ui, (cui_rect){x,cy - 12,w,24}, CUI_CORNERS(6), ui_c(yc_alpha(p->text, 0.065f)));
    char fit[96];
    ui_fit_text(ui, CUI_FONT_MONO, UI_FONT_SMALL, text, w - 14, false, fit, sizeof fit);
    cui_draw_text(ui, CUI_FONT_MONO, UI_FONT_SMALL, (cui_vec2){x + 7,ui_text_top(ui,CUI_FONT_MONO,UI_FONT_SMALL,cy-12,24)},
                  ui_c(p->text_muted), fit, -1);
}

static void paint_step(cui_ctx *ui, cui_rect r, void *data) {
    const step_paint *s = data;
    const yc_palette *p = ui_pal();
    float cy = r.y + r.h / 2, x = r.x, right = r.x + r.w;
    cui_color ink = ui_c(s->failed ? p->error : s->hover || s->running ? p->text : p->text_muted);
    cui_push_clip(ui, r);
    if (s->expandable && (s->hover || s->failed || s->tags || s->turn > 0)) {
        ui_icon_chevron(ui, right - 10, cy, 6, s->turn * 1.57079633f, s->hover || s->failed ? ink : ui_c(p->text_dim));
        right -= 23;
    }
    if (*s->meta) {
        float w = cui_measure_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, s->meta, -1).width;
        if (w + 68 < right - x || s->failed) {
            right -= w;
            cui_draw_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, (cui_vec2){right,ui_text_top(ui,CUI_FONT_BODY,UI_FONT_SMALL,r.y,r.h)},
                          s->failed ? ink : ui_c(p->text_dim),s->meta,-1);
            right -= 8;
        }
    }
    float widths[3], reserved = 0;
    for (int i = 0; i < s->tags; i++) { widths[i] = pill_width(ui, s->chips[i]); reserved += widths[i] + 5; }
    int shown = s->tags;
    char more[24] = "";
    for (;;) {
        int hidden = s->tags + s->extra - shown;
        if (hidden) yc_snprintf(more, sizeof more, "+%d", hidden);
        float need = hidden ? pill_width(ui, more) + 5 : 0;
        if (!shown || reserved + need + (*s->caption ? 82 : 0) <= right - x) { reserved += need; break; }
        reserved -= widths[--shown] + 5;
    }
    if (*s->caption && right - x > reserved) {
        cui_font font = s->mono ? CUI_FONT_MONO : CUI_FONT_BODY;
        float size = s->mono ? UI_FONT_SMALL : UI_FONT;
        char fit[400];
        ui_fit_text(ui, font, size, s->caption, right - x - reserved, false, fit, sizeof fit);
        cui_draw_text(ui, font, size, (cui_vec2){x,ui_text_top(ui,font,size,r.y,r.h)}, ink,fit,-1);
        x += cui_measure_text(ui, font, size, fit, -1).width + 5;
    }
    for (int i = 0; i < shown; i++) { pill(ui, x, cy, widths[i], s->chips[i]); x += widths[i] + 5; }
    if (*more && x + pill_width(ui, more) <= right + 1) pill(ui, x, cy, pill_width(ui, more), more);
    cui_pop_clip(ui);
}

bool ui_work_step(cui_ctx *ui, const char *verb, const char *arg, const char *meta, const char *line,
                  bool command, bool failed, bool running, bool expandable, bool open) {
    step_paint s = {.hover = ui_hovering(ui, "row"), .expandable = expandable, .failed = failed, .running = running};
    s.turn = cui_animate_ease(ui, cui_make_id(ui, "step-turn"), open ? 1 : 0, 0.16f);
    yc_snprintf(s.meta, sizeof s.meta, "%s", meta);
    command_part parts[MAX_PARTS];
    int n = command ? command_parts(line, parts) : 0;
    if (n > 1) command_tags(&s, parts, n);
    /* 有说明时，调用方用它替换动词并清空参数。否则按等宽字体显示命令。 */
    if (command && (*arg || !*verb)) {
        if (!s.tags) {
            const char *raw = line && *line ? line : arg;
            size_t len = n ? parts[0].n : strcspn(raw, "\r\n");
            if (n) raw = parts[0].p;
            yc_snprintf(s.caption, sizeof s.caption, "%.*s", (int)yc_utf8_cut(raw, len, sizeof s.caption - 1), raw);
            s.mono = true;
        }
    } else yc_snprintf(s.caption, sizeof s.caption, "%s%s%s", verb, *verb && *arg ? " " : "", arg);
    if (!*s.caption && !s.tags) yc_snprintf(s.caption, sizeof s.caption, "%s", *verb ? verb : TR(chat_tool));
    cui_canvas_result hit = ui_painted(ui, "row", CUI_FILL, CUI_PX(WORK_STEP_H), paint_step, &s, sizeof s);
    if (expandable && hit.hovered) cui_set_cursor(ui, CUI_CURSOR_HAND);
    return hit.clicked && expandable;
}

bool ui_work_commands(cui_ctx *ui, const char *line) {
    command_part parts[MAX_PARTS];
    int n = command_parts(line, parts);
    if (n < 2) return false;
    cui_column(ui, .id = "cmd", .width = CUI_FILL, .gap = 2, .pad_top = 1, .pad_bottom = 5) {
        for (int i = 0; i < n; i++) {
            command_part *part = &parts[i];
            char *text = cui_frame_alloc(ui, part->n + 1);
            memcpy(text, part->p, part->n);
            text[part->n] = 0;
            cui_row(ui, .width = CUI_FILL, .gap = 6) {
                cui_box(ui, .width = CUI_PX(16)) {
                    kit_text(ui, part->op, .small = true, .mono = true, .tone = KIT_TONE_DIM, .nowrap = true);
                }
                kit_text(ui, text, .small = true, .mono = true, .tone = KIT_TONE_MUTED, .fill = true, .anywhere = true);
            }
        }
    }
    return true;
}
