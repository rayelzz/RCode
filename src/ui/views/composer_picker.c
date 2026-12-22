/* 输入框下方的模型与权限选择器。只展示执行者实际报告的选项。 */
#include "ui/views/composer_picker.h"
#include "ui/look/brandicons.h"
#include "ui/res.h"
#include "ui/settings.h"
#include "proto/link.h"
#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define PICK_ROW 34.0f
#define PICK_HEAD 44.0f
#define PICK_RAIL 78.0f
#define PICK_RAIL_BTN 50.0f
#define PICK_EFFORT 192.0f
#define PICK_FONT (UI_FONT + 1.0f)
#define FAVORITES "composer.favoriteModels"

static const char *selected(const ui_config *cf) {
    return cf && cf->selected >= 0 ? yc_tr_core_rot(cf->choices[cf->selected].name) : NULL;
}

/* 菜单保留原名，收起后用供应商图标代替重复的前缀。 */
void ui_compact_model(char *out, size_t cap, const char *name) {
    bool gpt = !strncasecmp(name, "GPT-", 4) && isdigit((unsigned char)name[4]);
    if (gpt) name += 4;
    else if (!strncasecmp(name, "Claude ", 7) && name[7]) name += 7;
    yc_snprintf(out, cap, "%s", name);
    if (gpt) for (char *p = out; *p; p++) if (*p == '-') *p = ' ';
}

static const char *effort_name(const ui_choice *c) {
    /* 部分驱动返回英文名称，按原始值查已有翻译，扩展档位仍由驱动命名。 */
    static const struct { const char *value; int key; } levels[] = {
        {"none",TR_core_effort_none}, {"off",TR_core_effort_none}, {"minimal",TR_core_effort_minimal},
        {"low",TR_core_effort_low}, {"medium",TR_core_effort_medium}, {"high",TR_core_effort_high},
        {"xhigh",TR_core_effort_xhigh}, {"max",TR_core_effort_max}, {"ultra",TR_core_effort_ultra}
    };
    for (size_t i=0; i<sizeof levels/sizeof *levels; i++)
        if (!strcmp(c->value,levels[i].value)) return yc_tr(levels[i].key);
    return yc_tr_core_rot(c->name);
}

const char *ui_picker_brand(const char *agent, const char *model) {
    const yc_brand_icon *icon = yc_brand_for(model);
    if (!icon) icon = yc_brand_for(model_agent_brand(agent));
    if (!icon) {
        const ui_agent *a = agent ? model_agent(agent) : NULL;
        if (a) icon = yc_brand_for(a->driver);
    }
    return icon ? icon->name : "";
}

static void mark(cui_ctx *ui, const char *brand, float x, float cy, float size, cui_color ink) {
    if (!ui_icon_brand(ui, brand, x, cy - size / 2, size, ink))
        cui_draw_icon(ui, CUI_ICON_TERMINAL, (cui_rect){x,cy-size/2,size,size}, size, ink);
}

static float width_of(cui_ctx *ui, const char *text, float size) {
    return ceilf(cui_measure_text(ui, CUI_FONT_BODY, size, text, -1).width);
}

static float label(cui_ctx *ui, cui_rect r, const char *text, float size, cui_color ink) {
    if (r.w <= 0 || !text || !*text) return 0;
    char fit[256];
    ui_fit_text(ui, CUI_FONT_BODY, size, text, r.w, false, fit, sizeof fit);
    cui_draw_text(ui, CUI_FONT_BODY, size, (cui_vec2){r.x, ui_text_top(ui, CUI_FONT_BODY, size, r.y, r.h)}, ink, fit, -1);
    return width_of(ui, fit, size);
}

/* 权限档位使用真实的配置值。Codex 的三档是它自带的预设；never、on-request、untrusted 是旧会话里存着的值，按最接近的预设显示。 */
typedef struct { const char *icon, *name, *detail; } permission;
static permission mode_of(const ui_choice *c) {
    const char *v = c->value;
    if (!strcmp(v,"plan")) return (permission){CUI_ICON_LOCK, TR(composer_plan), TR(composer_plan_tip)};
    if (!strcmp(v,"acceptEdits")) return (permission){CUI_ICON_PENCIL, TR(composer_edits), TR(composer_edits_tip)};
    if (!strcmp(v,"bypassPermissions") || !strcmp(v,"danger-full-access") || !strcmp(v,"never"))
        return (permission){CUI_ICON_UNLOCK, TR(composer_full), TR(composer_full_tip)};
    if (!strcmp(v,"workspace-write") || !strcmp(v,"on-request")) return (permission){CUI_ICON_SHIELD, TR(composer_request), TR(composer_request_tip)};
    if (!strcmp(v,"read-only") || !strcmp(v,"untrusted")) return (permission){CUI_ICON_LOCK, TR(composer_read), TR(composer_read_tip)};
    if (!strcmp(v,"ask") || !strcmp(v,"default"))
        return (permission){!strcmp(v,"default") ? CUI_ICON_SHIELD : CUI_ICON_LOCK, TR(composer_ask), TR(composer_ask_tip)};
    return (permission){CUI_ICON_SHIELD, yc_tr_core_rot(c->name), c->description ? yc_tr_core_rot(c->description) : TR(composer_mode_tip)};
}

static void mode_icon(cui_ctx *ui, const char *icon, cui_rect r, cui_color ink) {
    float cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    if (!strcmp(icon, CUI_ICON_SHIELD) || !strcmp(icon, CUI_ICON_UNLOCK)) {
        cui_draw_icon(ui, CUI_ICON_SHIELD, r, 14, ink);
        if (!strcmp(icon, CUI_ICON_SHIELD)) cui_draw_icon(ui, CUI_ICON_CHECK, r, 7, ink);
        else cui_draw_line(ui, (cui_vec2){cx-5.5f,cy-5.5f}, (cui_vec2){cx+5.5f,cy+5.5f}, 1.1f, ink);
    } else cui_draw_icon(ui, icon, r, 14, ink);
}

typedef struct {
    const char *icon;
    char name[256], extra[64], brand[32];
    bool hover, open;
} trigger;

static void paint_trigger(cui_ctx *ui, cui_rect r, void *data) {
    const trigger *c = data;
    const yc_palette *p = ui_pal();
    bool active = c->hover || c->open;
    cui_color ink = ui_c(active ? p->text : p->text_muted);
    if (active) kit_glass_band(ui, r, r.h/2, c->open ? p->selected_inactive : p->hover, c->open);
    if (c->icon && !*c->name) {
        mode_icon(ui, c->icon, r, ink);
        return;
    }
    if (c->icon) mode_icon(ui,c->icon,(cui_rect){r.x+4,r.y,18,r.h},ink);
    else mark(ui, c->brand, r.x+6, r.y+r.h/2, 15, ink);
    float space = r.w - 46;
    float extra = *c->extra ? fminf(width_of(ui,c->extra,PICK_FONT),space*0.46f) + 5 : 0;
    float w = label(ui,(cui_rect){r.x+26,r.y,space-extra,r.h},c->name,PICK_FONT,c->icon ? ink : ui_c(p->text));
    if (extra) label(ui,(cui_rect){r.x+31+w,r.y,space-w-5,r.h},c->extra,PICK_FONT,ink);
    ui_icon_chevron(ui,r.x+r.w-10,r.y+r.h/2,5,c->open ? -1.57079633f : 1.57079633f,ink);
}

static bool draw_trigger(cui_ctx *ui, const char *id, const char *popup, trigger *c, const char *tip, float limit) {
    c->open = cui_popover_is_open(ui, popup);
    c->hover = ui_hovering(ui, id);
    float w = *c->name ? fminf(limit,46 + width_of(ui,c->name,PICK_FONT) + (*c->extra ? 5 + width_of(ui,c->extra,PICK_FONT) : 0)) : UI_BUTTON_SMALL;
    cui_canvas_result r = ui_painted(ui, id, CUI_PX(w), CUI_PX(UI_BUTTON_SMALL), paint_trigger, c, sizeof *c);
    if (r.hovered) cui_set_cursor(ui, CUI_CURSOR_HAND);
    if (!c->open && tip) kit_tooltip(ui, tip, UI_K_NONE);
    if (r.clicked) cui_popover_toggle(ui, popup);
    return r.clicked && c->open;
}

typedef struct { const char *icon; bool active, hover; } segment;
static void paint_segment(cui_ctx *ui, cui_rect r, void *data) {
    const segment *s = data;
    const yc_palette *p = ui_pal();
    if (s->active || s->hover) kit_glass_band(ui, r, r.h/2, s->active ? p->toolbar : p->hover, s->active);
    mode_icon(ui, s->icon, r, ui_c(s->active || s->hover ? p->text : p->text_muted));
}

static void permission_picker(cui_ctx *ui, ui_thread *t, ui_config *mode, cui_id composer, permission now, bool expanded) {
    int at = mode->selected;
    trigger chip = {.icon = now.icon};
    if (expanded) yc_snprintf(chip.name,sizeof chip.name,"%s",now.name);
    char tip[256];
    yc_snprintf(tip, sizeof tip, "%s\n%s", now.name, now.detail);
    if (draw_trigger(ui, "permission", "permission-menu", &chip, tip, 136)) t->want_focus = true;
    bool escape = cui_popover_is_open(ui,"permission-menu") && cui_key_pressed(ui,CUI_KEY_ESCAPE);
    if (!cui_popover_begin(ui, "permission-menu", &(cui_popover_opts){.placement=CUI_PLACE_TOP, .placement_anchor=composer, .width=298, .pad=12, .gap=7})) return;
    kit_text(ui, TR(composer_permissions), .tone=KIT_TONE_MUTED, .small=true);
    int show = at, pick = -1;
    /* Claude 把计划放在第三个。按限制由多到少排，提交时仍用原下标。 */
    int order[4], n = 0;
    if (mode->nchoices == 4) {
        static const char *const keys[] = {"plan","acceptEdits","default","bypassPermissions"};
        for (int j=0; j<4; j++) for (int i=0; i<4; i++) if (!strcmp(mode->choices[i].value,keys[j])) order[n++] = i;
    }
    const yc_palette *p = ui_pal();
    cui_row(ui, .width=CUI_FILL, .height=CUI_PX(28), .radius=14, .bg=ui_c(p->dark ? yc_mix(p->editor_bg,p->popup_bg,.48f) : p->border), .pad=2, .gap=1) {
        for (int j=0; j<mode->nchoices; j++) {
            int k = n == 4 ? order[j] : j;
            cui_push_id_int(ui, k);
            permission option = mode_of(&mode->choices[k]);
            segment s = {option.icon, k==at, ui_hovering(ui, "mode")};
            cui_canvas_result hit = ui_painted(ui, "mode", CUI_FILL, CUI_FILL, paint_segment, &s, sizeof s);
            if (hit.hovered) { show = k; cui_set_cursor(ui,CUI_CURSOR_HAND); }
            if (hit.clicked) pick = k;
            cui_pop_id(ui);
        }
    }
    permission info = show >= 0 ? mode_of(&mode->choices[show]) : now;
    cui_column(ui, .width=CUI_FILL, .gap=1, .min_height=49) {
        cui_text(ui, info.name, .size=PICK_FONT, .nowrap=true, .color=ui_c(p->text));
        kit_text(ui, info.detail, .small=true, .tone=KIT_TONE_MUTED, .fill=true);
    }
    cui_popover_end(ui);
    if (pick >= 0) {
        ui_composer_pick(t, mode, pick);
        cui_popover_close(ui, "permission-menu");
    }
    if (pick >= 0 || (escape && !cui_popover_is_open(ui,"permission-menu"))) t->want_focus = true;
}

/* 收藏按供应商实例和模型 ID 保存，同名的不同账号互不覆盖。 */
static yyjson_doc *favorites;

void ui_model_favorites_load(yyjson_val *items) {
    yyjson_doc_free(favorites);
    favorites = NULL;
    if (!yyjson_is_arr(items)) return;
    char *json = yyjson_val_write(items,0,NULL);
    if (json) favorites = yyjson_read(json,strlen(json),0);
    free(json);
}

static bool favorite(const char *agent, const char *value) {
    yyjson_val *entry;
    size_t i,n;
    yyjson_arr_foreach(yyjson_doc_get_root(favorites),i,n,entry) {
        const char *a = yyjson_get_str(yyjson_arr_get(entry,0)), *m = yyjson_get_str(yyjson_arr_get(entry,1));
        if (a && m && !strcmp(agent,a) && !strcmp(value,m)) return true;
    }
    return false;
}

static void toggle_favorite(cui_ctx *ui, const char *agent, const char *value) {
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *arr = yyjson_mut_arr(doc);
    yyjson_mut_doc_set_root(doc,arr);
    bool found = false;
    size_t i,n;
    yyjson_val *entry;
    yyjson_arr_foreach(yyjson_doc_get_root(favorites),i,n,entry) {
        const char *a = yyjson_get_str(yyjson_arr_get(entry,0)), *m = yyjson_get_str(yyjson_arr_get(entry,1));
        if (a && m && !strcmp(agent,a) && !strcmp(value,m)) found = true;
        else yyjson_mut_arr_append(arr,yyjson_val_mut_copy(doc,entry));
    }
    if (!found) {
        yyjson_mut_val *pair = yyjson_mut_arr(doc);
        yyjson_mut_arr_add_str(doc,pair,agent);
        yyjson_mut_arr_add_str(doc,pair,value);
        yyjson_mut_arr_append(arr,pair);
    }
    size_t bytes = 0;
    char *json = yyjson_mut_write(doc,0,&bytes);
    if (json && bytes <= 4096) {
        ui_pref_set_json(FAVORITES,json);
        yyjson_doc_free(favorites);
        favorites = yyjson_read(json,bytes,0);
    } else kit_toast(ui,TR(composer_favorite_limit),2);
    free(json);
    yyjson_mut_doc_free(doc);
}

/* 只在浏览其他供应商或搜索时订阅目录。使用与当前会话相同的模型解析器。 */
typedef struct { char *id; uint64_t version; ui_thread options; } catalog;
static catalog *catalogs;
static int ncatalogs;

static ui_config *other_models(int index) {
    const char *id = M.agents[index].id;
    const ui_res *r = ui_res_use((yc_rkey){RK_AGENTOPTS,0,0,(char *)id},YC_PRIO_VISIBLE);
    if (!r || r->state != RS_READY || !r->blob) return NULL;
    if (ncatalogs < M.nagents) {
        catalogs = realloc(catalogs, (size_t)M.nagents * sizeof *catalogs);
        memset(catalogs+ncatalogs,0,(size_t)(M.nagents-ncatalogs)*sizeof *catalogs);
        ncatalogs = M.nagents;
    }
    catalog *c = &catalogs[index];
    if (!c->id || strcmp(c->id,id) || c->version != r->ver) {
        yc_replace(&c->id,id);
        c->version = r->ver;
        model_parse_configs(&c->options,r->blob);
    }
    for (int k=0; k<c->options.nconfigs; k++) {
        ui_config *cf = &c->options.configs[k];
        if (cf->category && !strcmp(cf->category,"model") && cf->nchoices) return cf;
    }
    return NULL;
}

static void pick_other(ui_thread *t, const char *agent, const char *model) {
    if (t->is_draft) {
        yc_replace(&t->agent,agent);
        yc_replace(&t->role,NULL);
        yc_replace(&t->want_model,model);
        return;
    }
    ui_cmd(CMD_SET_AGENT,0,t->id,agent,model,0,0);
    /* 从待切换的执行者切回正在运行的会话时，选择也要发给现有会话。 */
    if (model && t->agent_next && t->agent && !strcmp(agent,t->agent) && !t->role)
        ui_cmd(CMD_SET_CONFIG,0,t->id,"model",model,0,0);
}

void ui_composer_test_pick_other(ui_thread *t, const char *agent, const char *model) { pick_other(t, agent, model); }

static bool contains(const char *s, const char *q) {
    if (!*q) return true;
    size_t len = strlen(q);
    for (; s && *s; s++) if (!strncasecmp(s,q,len)) return true;
    return false;
}

typedef struct {
    char filter[161], first[161], query[96];
    int cursor, effort;
    bool opened, effort_focus, keyboard, refocus, locate;
    unsigned generation;
} picker_state;

static char model_label[320];
static const char *test_provider;
void ui_composer_test_provider(const char *id) { test_provider = id; }
static struct { bool open, close, effort; char query[96]; } request;
const char *ui_composer_test_model_label(void) { return model_label; }
void ui_model_picker_open(bool effort) {
    request.open = true;
    request.effort = effort;
    request.query[0] = 0;
}
void ui_composer_test_open_models(const char *query) {
    if (!query) { request.close = true; return; }
    ui_model_picker_open(false);
    yc_snprintf(request.query,sizeof request.query,"%s",query);
}

typedef struct {
    char brand[32];
    char title[80];
    const char *icon;
    bool active, current, hovered;
} provider_paint;

void ui_picker_provider_icon(cui_ctx *ui, const char *brand, float x, float cy, float size, cui_color ink) {
    const yc_palette *p = ui_pal();
    if (!strcmp(brand, "claude")) ink = ui_c(yc_mix(p->error, p->warning, .53f));
    if (!strcmp(brand, "antigravity")) ink = ui_c(p->accent);
    mark(ui, brand, x, cy, size, ink);
}

static void paint_provider(cui_ctx *ui, cui_rect r, void *data) {
    const provider_paint *b = data;
    const yc_palette *p = ui_pal();
    if (b->active || b->hovered) kit_glass_band(ui,r,11,b->active ? p->selected : p->hover,b->active);
    cui_color ink = ui_c(p->text);
    if (b->icon) cui_draw_icon(ui,b->icon,(cui_rect){r.x,r.y,r.w,22},19,ink);
    else ui_picker_provider_icon(ui, b->brand, r.x+(r.w-20)/2, r.y+12, 20, ink);
    if (b->title[0]) label(ui,(cui_rect){r.x+2,r.y+24,r.w-4,22},b->title,UI_FONT_SMALL,b->active ? ink : ui_c(p->text_muted));
    if (b->current) cui_draw_rect(ui,(cui_rect){r.x+r.w-3,r.y+8,3,r.h-16},CUI_CORNERS(1.5f),ui_c(p->git[YC_GIT_ADDED]));
}

/* 记住本次打开期间还没发出的选择。下次打开仍按账号恢复已使用的模型。 */
static const char *provider_button(cui_ctx *ui, picker_state *s, const char *id, const char *title, const char *icon,
                                   bool current, const ui_config *model) {
    cui_push_id(ui,id);
    typedef struct { unsigned generation; char value[257]; } last_pick;
    last_pick *last = cui_state(ui,cui_make_id(ui,"rail-model"),sizeof *last);
    if (current && model && model->selected >= 0 && model->current) {
        last->generation = s->generation;
        yc_snprintf(last->value,sizeof last->value,"%s",model->current);
    }
    provider_paint b = {.icon=icon, .active=!strcmp(id,s->filter), .current=current, .hovered=ui_hovering(ui,"provider")};
    if (!icon) yc_snprintf(b.brand,sizeof b.brand,"%s",ui_picker_brand(id,NULL));
    yc_snprintf(b.title,sizeof b.title,"%s",title ? title : "");
    cui_canvas_result hit = ui_painted(ui,"provider",CUI_FILL,CUI_PX(PICK_RAIL_BTN),paint_provider,&b,sizeof b);
    if (hit.hovered) cui_set_cursor(ui,CUI_CURSOR_HAND);
    kit_tooltip(ui,title,UI_K_NONE);
    cui_pop_id(ui);
    bool test = test_provider && !strcmp(id,test_provider);
    if (test) test_provider = NULL;
    if (!hit.clicked && !test) return NULL;
    bool change = !icon && (!current || (s->locate && strcmp(s->filter,id)));
    yc_snprintf(s->filter,sizeof s->filter,"%s",id);
    s->query[0] = 0;
    s->cursor = -1;
    s->locate = change;
    s->refocus = true;
    s->effort_focus = s->keyboard = false;
    if (!change) return NULL;
    return last->generation == s->generation ? last->value : "";
}

static const char *rail(cui_ctx *ui, picker_state *s, const char *active, ui_config *model, bool single) {
    const char *picked = NULL;
    cui_column(ui, .width=CUI_PX(PICK_RAIL), .height=CUI_FILL, .pad_x=4, .pad_y=4, .gap=4) {
        provider_button(ui,s,"*",TR(composer_favorites),CUI_ICON_STAR,false,NULL);
        cui_box(ui,.height=CUI_PX(1),.width=CUI_FILL,.bg=ui_c(ui_pal()->separator)) {}
        cui_scroll(ui,.id="providers",.height=CUI_FILL,.width=CUI_FILL,.gap=4) {
            /* 打开时把当前账号放在最前，浏览期间不重新排序。 */
            const ui_agent *first = model_agent(s->first);
            if (first && !first->disabled && (first->available || !strcmp(first->id,active)) && (!single || !strcmp(first->id,active)))
                picked = provider_button(ui,s,first->id,first->name,NULL,!strcmp(first->id,active),model);
            for (int i=0; i<M.nagents; i++) {
                const ui_agent *a = &M.agents[i];
                if (a == first || a->disabled) continue;
                bool on = !strcmp(a->id,active);
                if (!on && (single || !a->available)) continue;
                const char *value = provider_button(ui,s,a->id,a->name,NULL,on,model);
                if (value) picked = value;
            }
        }
    }
    return picked;
}

typedef struct { char text[256], brand[32], key[16]; bool hover, selected, star, saved, level, def; } choice_row;

static void paint_option(cui_ctx *ui, cui_rect r, void *data) {
    const choice_row *b = data;
    const yc_palette *p = ui_pal();
    if (b->selected || b->hover) kit_glass_band(ui,(cui_rect){r.x,r.y+1,r.w,r.h-2},10,b->selected ? p->selected : p->hover,b->selected);
    cui_color ink = ui_c(p->text), weak = ui_c(p->text_muted);
    float x = r.x+8, cy = r.y+r.h/2;
    if (!b->level) {
        mark(ui,b->brand,x,cy,15,weak);
        x += 23;
    }
    float reserve = b->level ? (b->def ? width_of(ui,TR(composer_default),UI_FONT_SMALL)+9 : 7) : 38;
    if (b->selected) reserve += 20;
    float tw = label(ui,(cui_rect){x,r.y,r.x+r.w-x-reserve,r.h},b->text,PICK_FONT,ink);
    if (b->selected) cui_draw_icon(ui,CUI_ICON_CHECK,(cui_rect){b->level ? r.x+r.w-22 : x+tw+8,r.y,14,r.h},13,ui_c(p->accent));
    if (b->level) {
        if (b->def) label(ui,(cui_rect){r.x+r.w-reserve,r.y,reserve-(b->selected ? 20 : 0),r.h},TR(composer_default),UI_FONT_SMALL,weak);
    } else if (b->star) {
        cui_draw_icon(ui,CUI_ICON_STAR,(cui_rect){r.x+r.w-30,r.y,26,r.h},15,b->saved ? ui_c(p->warning) : weak);
    } else if (*b->key) {
        float w = width_of(ui,b->key,UI_FONT_SMALL)+8;
        cui_draw_rect(ui,(cui_rect){r.x+r.w-w-4,cy-10,w,20},CUI_CORNERS(4),ui_c(yc_mix(p->text,p->popup_bg,.07f)));
        label(ui,(cui_rect){r.x+r.w-w,r.y,w,r.h},b->key,UI_FONT_SMALL,weak);
    }
}

static void ensure_visible(cui_ctx *ui, const char *id, int index, float height) {
    cui_scroll_info sc = cui_scroll_get(ui,id);
    float y = index*PICK_ROW;
    if (index < 0 || y < sc.y) cui_scroll_jump(ui,id,fmaxf(y,0));
    else if (y+PICK_ROW > sc.y+height) cui_scroll_jump(ui,id,y+PICK_ROW-height);
}

static bool levels(cui_ctx *ui, picker_state *s, ui_thread *t, ui_config *level, const char *model, float height, bool reset) {
    const yc_palette *p = ui_pal();
    int pick = -1;
    cui_column(ui, .width=CUI_PX(PICK_EFFORT), .height=CUI_FILL, .pad_x=12, .gap=0) {
        cui_row(ui, .width=CUI_FILL, .height=CUI_PX(PICK_HEAD-1), .align=CUI_ALIGN_CENTER, .gap=8) {
            cui_text(ui,TR(core_thought_level),.size=PICK_FONT,.color=ui_c(p->text_muted),.nowrap=true);
            cui_text(ui,model,.width=CUI_FILL,.size=UI_FONT_SMALL,.color=ui_c(p->text_muted),.align=CUI_TEXT_RIGHT,.nowrap=true);
        }
        cui_box(ui, .width=CUI_FILL, .height=CUI_PX(1), .bg=ui_c(p->separator)) {}
        cui_gap(ui,9);
        float h = height-PICK_HEAD-14;
        if (level) {
            if (reset) s->effort = level->selected >= 0 ? level->selected : 0;
            if (s->effort >= level->nchoices) s->effort = 0;
            if (s->effort_focus && cui_key_pressed(ui,CUI_KEY_LEFT)) s->effort_focus = false;
            if (s->effort_focus) {
                int step = cui_key_pressed(ui,CUI_KEY_DOWN)-cui_key_pressed(ui,CUI_KEY_UP);
                s->effort = (s->effort+step+level->nchoices)%level->nchoices;
                if (cui_key_pressed(ui,CUI_KEY_ENTER)) pick = s->effort;
            }
            if (reset || s->effort_focus) ensure_visible(ui,"efforts",s->effort,h);
            cui_scroll(ui, .id="efforts", .height=CUI_PX(h), .width=CUI_FILL) {
                for (int k=0;k<level->nchoices;k++) {
                    cui_push_id_int(ui,k);
                    const ui_choice *c = &level->choices[k];
                    choice_row row = {.level=true, .def=c->is_default, .selected=k==level->selected,
                                      .hover=ui_hovering(ui,"effort") || (s->effort_focus && k==s->effort)};
                    yc_snprintf(row.text,sizeof row.text,"%s",effort_name(c));
                    cui_canvas_result hit = ui_painted(ui,"effort",CUI_FILL,CUI_PX(PICK_ROW),paint_option,&row,sizeof row);
                    if (hit.hovered) cui_set_cursor(ui,CUI_CURSOR_HAND);
                    if (c->description) kit_tooltip(ui,c->description,UI_K_NONE);
                    if (hit.clicked) pick = k;
                    cui_pop_id(ui);
                }
            }
        }
    }
    if (pick >= 0) ui_composer_pick(t,level,pick);
    return pick >= 0;
}

/* 搜索匹配全部可选供应商，只构建当前可见的行。 */
typedef struct { const ui_agent *agent; ui_config *cf; int k; } model_row;
static int collect(model_row *out, int max, picker_state *s, const char *active, ui_config *model, bool single, int *selected_row) {
    int n=0;
    *selected_row = -1;
    bool saved = !strcmp(s->filter,"*") && !s->query[0];
    for (int i=0; i<M.nagents && n<max; i++) {
        const ui_agent *a = &M.agents[i];
        bool own = !strcmp(active,a->id);
        if (a->disabled || (!own && (single || !a->available))) continue;
        if (!*s->query && !saved && strcmp(a->id,s->filter)) continue;
        ui_config *cf = own ? model : other_models(i);
        bool match = contains(a->name,s->query);
        if (!cf && !saved && match) {
            if (own) *selected_row = n;
            out[n++] = (model_row){a, NULL, -1};
        }
        for (int k=0; cf && k<cf->nchoices && n<max; k++) {
            const ui_choice *c = &cf->choices[k];
            if (saved && !favorite(a->id,c->value)) continue;
            if (!match && !contains(c->name,s->query) && !contains(c->value,s->query)) continue;
            if (own && k==cf->selected) *selected_row = n;
            out[n++] = (model_row){a, cf, k};
        }
    }
    return n;
}

static void paint_search(cui_ctx *ui, cui_rect r, void *user) {
    (void)user;
    cui_draw_icon(ui,CUI_ICON_SEARCH,r,15,ui_c(ui_pal()->text_dim));
}

static bool models(cui_ctx *ui, picker_state *s, ui_thread *t, const char *active, ui_config *model, bool single, float height, bool reset) {
    int ev = 0, chosen = -1;
    cui_gap(ui,8);
    bool focused = cui_focused_id(ui) == cui_make_id(ui,"model-search") && !s->effort_focus;
    kit_field_begin(ui,"search-box",focused,32);
    cui_gap(ui,4);
    cui_canvas(ui,"search-icon",CUI_PX(16),CUI_FILL,paint_search,NULL,0);
    ev = kit_field_text(ui,"model-search",s->query,sizeof s->query,TR(composer_search_models),reset || s->refocus,26,NULL);
    s->refocus = false;
    if (*s->query && ui_icon_button(ui,"search-clear",ICON_CLOSE,UI_BUTTON_SMALL,TR(composer_clear_search))) {
        s->query[0] = 0;
        s->refocus = true;
        ev = CUI_CHANGED;
    }
    kit_field_end(ui);
    cui_gap(ui,PICK_HEAD+9-40);
    if (ev & CUI_CHANGED) { s->cursor = 0; s->effort_focus = false; s->keyboard = true; reset = true; }
    static model_row rows[8192];
    int at = -1;
    int n = collect(rows,(int)(sizeof rows/sizeof rows[0]),s,active,model,single,&at);
    if (!n) {
        const char *empty = !strcmp(s->filter,"*") && !s->query[0] ? TR(composer_favorite_empty) : TR(composer_no_models);
        kit_text(ui,empty,.tone=KIT_TONE_MUTED,.fill=true,.center=true);
        return false;
    }
    if (s->cursor < 0 || s->cursor >= n) { s->cursor = at < 0 ? 0 : at; reset = true; }
    int step = s->effort_focus ? 0 : cui_key_pressed(ui,CUI_KEY_DOWN)-cui_key_pressed(ui,CUI_KEY_UP);
    if (step) { s->keyboard = true; s->cursor = (s->cursor+step+n)%n; }
    float h = height-PICK_HEAD-14;
    if (reset || step) ensure_visible(ui,"model-list",s->cursor,h);
    if (!s->effort_focus && (ev & CUI_SUBMITTED)) chosen = s->cursor;
    for (int i=0; i<n && i<9; i++)
        if (cui_shortcut(ui,CUI_MOD_PRIMARY,(cui_key)(CUI_KEY_1+i))) chosen = i;
    int first,last;
    cui_virtual_list(ui,"model-list",n,PICK_ROW,CUI_PX(h),&first,&last) {
        for (int i=first; i<last; i++) {
            model_row m = rows[i];
            cui_push_id_int(ui,i);
            const ui_choice *c = m.cf ? &m.cf->choices[m.k] : NULL;
            const char *text = c ? yc_tr_core_rot(c->name) : TRS(composer_use_agent,TS("name",m.agent->name));
            bool hot = ui_hovering(ui,"model");
            bool starred = c && favorite(m.agent->id,c->value);
            choice_row row = {.selected=i==at, .hover=hot || (s->keyboard && !s->effort_focus && i==s->cursor),
                              .star=hot && c, .saved=starred};
            yc_snprintf(row.text,sizeof row.text,"%s",text);
            yc_snprintf(row.brand,sizeof row.brand,"%s",ui_picker_brand(m.agent->id,c ? c->value : NULL));
#ifdef __APPLE__
            if (i<9) yc_snprintf(row.key,sizeof row.key,"⌘%d",i+1);
#else
            if (i<9) yc_snprintf(row.key,sizeof row.key,"Ctrl+%d",i+1);
#endif
            cui_canvas_result r = ui_painted(ui,"model",CUI_FILL,CUI_PX(PICK_ROW),paint_option,&row,sizeof row);
            if (r.hovered) {
                bool on_star = c && r.mouse.x >= r.rect.w-34;
                cui_set_cursor(ui,CUI_CURSOR_HAND);
                if (on_star) kit_tooltip(ui,starred ? TR(composer_favorite_remove) : TR(composer_favorite_add),UI_K_NONE);
                else {
                    char tip[440];
                    yc_snprintf(tip,sizeof tip,"%s · %s",m.agent->name,text);
                    kit_tooltip(ui,tip,UI_K_NONE);
                }
                if (r.clicked) {
                    if (on_star) { toggle_favorite(ui,m.agent->id,c->value); s->refocus=true; }
                    else chosen = i;
                }
            }
            cui_pop_id(ui);
        }
    }
    if (chosen < 0) return false;
    model_row m = rows[chosen];
    bool own = !strcmp(active,m.agent->id);
    s->cursor = chosen;
    s->keyboard = false;
    s->refocus = true;
    if (!own) pick_other(t,m.agent->id,m.cf ? m.cf->choices[m.k].value : NULL);
    else if (m.cf) ui_composer_pick(t,m.cf,m.k);
    return !m.cf || (own && chosen==at);
}

static void divider(cui_ctx *ui) {
    cui_box(ui,.width=CUI_PX(1),.height=CUI_FILL,.bg=ui_c(ui_pal()->separator)) {}
}

void ui_model_picker(cui_ctx *ui, ui_thread *t, ui_config *model, ui_config *level, ui_config *mode, cui_id composer) {
    const ui_role *role = t->agent_next ? (!strncmp(t->agent_next,"role:",5) ? ui_role_find(t->agent_next) : NULL) : ui_role_find(t->role);
    const char *active = t->agent_next ? (role ? role->agent : t->agent_next) : t->agent ? t->agent : "";
    const ui_agent *agent = model_agent(active);
    const ui_project *project = model_project(t->project);
    bool single = t->parent || ui_thread_busy(t) || (project && project->bot);
    bool disabled = agent && agent->disabled;
    if (disabled) model = level = mode = NULL;
    const char *name = disabled ? TR(settings_agent_off) : selected(model);
    if (!name || !*name) name = model && model->current && *model->current ? model->current : role ? role->name : agent ? agent->name : TR(common_no_agent);
    trigger chip = {0};
    ui_compact_model(chip.name,sizeof chip.name,name);
    if (!disabled) yc_snprintf(chip.brand,sizeof chip.brand,"%s",ui_picker_brand(active,model ? model->current : NULL));
    if (level && level->selected>=0) yc_snprintf(chip.extra,sizeof chip.extra,"%s",effort_name(&level->choices[level->selected]));
    yc_snprintf(model_label,sizeof model_label,"%s%s%s",chip.name,*chip.extra?" ":"",chip.extra);
    char tip[400];
    yc_snprintf(tip,sizeof tip,"%s · %s",role ? role->name : agent ? agent->name : active,name);
    /* 每个分栏独立取输入框位置，给附件、语音、发送及新会话的目录选择留位置。 */
    cui_rect anchor = cui_get_rect(ui,composer);
    float budget = anchor.w - 160;
    if (t->is_draft || t->worktree) budget -= 92;
    permission current = {0};
    bool expanded = false;
    if (mode) {
        current = mode->selected >= 0 ? mode_of(&mode->choices[mode->selected]) :
            (permission){CUI_ICON_SHIELD, TR(composer_permissions), TR(composer_mode_tip)};
        float w = 46 + width_of(ui,current.name,PICK_FONT);
        expanded = w <= 136 && budget >= 160 + w;
        budget -= expanded ? w : UI_BUTTON_SMALL;
    }
    float limit = fminf(270,fmaxf(115,budget));
    if (draw_trigger(ui,"model-picker","model-picker-menu",&chip,tip,limit)) t->want_focus = true;
    picker_state *s = cui_state(ui,cui_make_id(ui,"picker-state"),sizeof *s);
    if (request.open) cui_popover_open(ui,"model-picker-menu");
    if (request.close) cui_popover_close(ui,"model-picker-menu");
    bool open = cui_popover_is_open(ui,"model-picker-menu");
    bool reset = open && (!s->opened || request.open);
    if (reset) {
        s->generation++;
        s->locate = false;
        bool saved = model && model->current && favorite(active,model->current);
        yc_snprintf(s->first,sizeof s->first,"%s",active);
        yc_snprintf(s->filter,sizeof s->filter,"%s",saved ? "*" : active);
        yc_snprintf(s->query,sizeof s->query,"%s",request.query);
        s->cursor = -1;
        s->effort_focus = level && request.effort;
        s->keyboard = false;
    }
    memset(&request,0,sizeof request);
    s->opened = open;
    if (single && strcmp(s->filter,"*") && strcmp(s->filter,active)) yc_snprintf(s->filter,sizeof s->filter,"%s",active);
    const ui_agent *filter = model_agent(s->filter);
    if (open && !single && strcmp(s->filter,"*") && (!filter || filter->disabled)) {
        for (int i=0; i<M.nagents; i++) if (M.agents[i].available) {
            yc_snprintf(s->filter,sizeof s->filter,"%s",M.agents[i].id);
            s->cursor = -1;
            break;
        }
    }
    cui_vec2 screen = cui_viewport_size(ui);
    float width = fminf(screen.x-20,level ? 590 : 398);
    /* 按整行确定高度，打开时避免只露出下一行的半个图标。 */
    float room = fmaxf(anchor.y,screen.y-anchor.y-anchor.h)-20;
    float rows = floorf((room-PICK_HEAD-14)/PICK_ROW);
    float h = PICK_HEAD+14+PICK_ROW*fminf(8,fmaxf(2,rows));
    bool escape = open && cui_key_pressed(ui,CUI_KEY_ESCAPE);
    if (cui_popover_begin(ui,"model-picker-menu",&(cui_popover_opts){.placement=CUI_PLACE_TOP_START,.placement_anchor=composer,.width=width,.pad=1,.motion=true})) {
        bool close = false;
        cui_row(ui,.width=CUI_FILL,.height=CUI_PX(h)) {
            if (reset) cui_scroll_jump(ui,"providers",0);
            const char *picked = rail(ui,s,active,model,single);
            /* 目录异步到达时再定位选中行，切换期间不能操作上一家的档位。 */
            if (s->locate && !strcmp(active,s->filter) && model) {
                s->locate = false;
                s->cursor = -1;
                reset = true;
            }
            if (picked || (s->locate && strcmp(s->filter,active))) level = NULL;
            divider(ui);
            if (!level) s->effort_focus = false;
            else if (!s->query[0] && cui_key_pressed(ui,CUI_KEY_RIGHT)) {
                s->effort_focus = true;
                s->keyboard = false;
                s->effort = level->selected >= 0 ? level->selected : 0;
            }
            cui_column(ui,.width=CUI_FILL,.height=CUI_FILL,.pad_x=12) {
                close = models(ui,s,t,active,model,single,h,reset);
            }
            if (level) {
                divider(ui);
                close |= levels(ui,s,t,level,chip.name,h,reset);
            }
            /* 延后到列表绘制完，草稿切换会释放本帧引用的旧 agent。 */
            if (picked) {
                if (t->is_draft) pick_other(t,s->filter,*picked ? picked : NULL);
                else ui_cmd(CMD_SET_AGENT,0,t->id,s->filter,*picked ? picked : NULL,1,0);
                cui_request_redraw(ui);
            }
        }
        cui_popover_end(ui);
        if (close) cui_popover_close(ui,"model-picker-menu");
        if (close || (escape && !cui_popover_is_open(ui,"model-picker-menu"))) t->want_focus = true;
    }
    if (mode) permission_picker(ui,t,mode,composer,current,expanded);
}
