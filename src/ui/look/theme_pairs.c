/* 手机端的双配色主题。桌面仍用原有的两项主题偏好，允许只更换其中一种外观。 */
#include "ui/look/theme_pairs.h"
#include "ui/ui_internal.h"
#include <stdlib.h>
#include <string.h>

#define PAIR_KEY "ui.themePairs"
static const ui_theme_pair presets[] = {
    { "",        "", {0xfcfcfc,0x000000,0x3756e8,0x8b9cf6}, TR_settings_pair_default },
    { "@rose",   "", {0xfff7fa,0x1c0f17,0xbe365b,0xef82af}, TR_settings_pair_rose },
    { "@green",  "", {0xf5f8f4,0x0b1816,0x147653,0x6dd6ac}, TR_settings_pair_green },
    { "@teal",   "", {0xf3f9fc,0x08171f,0x146b9c,0x6ed1e3}, TR_settings_pair_teal },
    { "@orange", "", {0xfff8ef,0x1b120e,0xaf511d,0xfbb36f}, TR_settings_pair_orange },
    { "@violet", "", {0xf9f6fe,0x140f20,0x7953bf,0xbc9bef}, TR_settings_pair_violet },
    { "@indigo", "", {0xf6f7ff,0x0d1025,0x4c50cb,0xa2a8ff}, TR_settings_pair_indigo }
};
enum { PRESETS = sizeof presets / sizeof presets[0] };
/* 设置服务的单项上限为 4096 字节。 */
enum { MAX_PAIRS = 64, MAX_SETTING_BYTES = 4096 };
static ui_theme_pair own[MAX_PAIRS];
static int count;

int ui_pair_count(void) { return PRESETS + count; }
const ui_theme_pair *ui_pair_at(int i) { return i < PRESETS ? &presets[i] : &own[i-PRESETS]; }
const ui_theme_pair *ui_pair_find(const char *id) {
    for (int i = 0; i < ui_pair_count(); i++) if (!strcmp(id, ui_pair_at(i)->id)) return ui_pair_at(i);
    return NULL;
}
bool ui_pair_custom(const ui_theme_pair *p) { return !strncmp(p->id, "@local-", 7); }

const char *ui_pair_label(const ui_theme_pair *p) {
    return p->name[0] ? p->name : yc_tr(p->label);
}

static yyjson_mut_val *encode(yyjson_mut_doc *doc, const ui_theme_pair *p) {
    yyjson_mut_val *a = yyjson_mut_arr(doc);
    yyjson_mut_arr_add_str(doc, a, ui_pair_label(p));
    for (int i = 0; i < 4; i++) {
        char hex[8];
        yc_snprintf(hex, sizeof hex, "#%06x", p->colors[i]);
        yyjson_mut_arr_add_strcpy(doc, a, hex);
    }
    return a;
}

char *ui_pair_copy(const ui_theme_pair *p) {
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_doc_set_root(doc, encode(doc, p));
    char *text = yyjson_mut_write(doc, 0, NULL);
    yyjson_mut_doc_free(doc);
    return text;
}

static bool decode(yyjson_val *a, ui_theme_pair *p) {
    if (yyjson_arr_size(a) != 5) return false;
    yyjson_val *name = yyjson_arr_get_first(a);
    if (!yyjson_is_str(name) || yyjson_get_len(name) >= sizeof p->name ||
        yyjson_get_len(name) != strlen(yyjson_get_str(name))) return false;
    yc_snprintf(p->name, sizeof p->name, "%s", yyjson_get_str(name));
    for (int i = 0; i < 4; i++) {
        const char *s = yyjson_get_str(yyjson_arr_get(a, i+1));
        if (!s || *s != '#' || yyjson_get_len(yyjson_arr_get(a, i+1)) != 7 || strlen(s) != 7 || strspn(s+1, "0123456789abcdefABCDEF") != 6) return false;
        p->colors[i] = (uint32_t)strtoul(s+1, NULL, 16);
    }
    return true;
}

static const char *validate(const ui_theme_pair *p) {
    size_t n = 0;
    for (const unsigned char *c = (const unsigned char *)p->name; *c; c++) if ((*c & 192) != 128) n++;
    if (!p->name[strspn(p->name, " \t\r\n")] || n >= 40 || strpbrk(p->name, "\r\n")) return TR(settings_pair_invalid);
    for (int i = 0; i < 4; ++i) {
        yc_color c = yc_rgb_hex(p->colors[i]);
        float lum = (c.r*.2126f + c.g*.7152f + c.b*.0722f) * 255;
        if ((i == 0 && lum < 185) || (i == 1 && lum > 82) || (i == 2 && lum > 144) || (i == 3 && lum < 108))
            return TR(settings_pair_contrast);
    }
    return NULL;
}

void ui_pairs_load(yyjson_val *root) {
    yyjson_val *values = yyjson_obj_get(root, PAIR_KEY);
    count = 0;
    size_t i, n;
    yyjson_val *k, *v;
    if (yyjson_is_obj(values)) yyjson_obj_foreach(values, i, n, k, v) {
        if (count == MAX_PAIRS) break;
        const char *id = yyjson_get_str(k);
        if (strncmp(id, "@local-", 7) || strlen(id) >= sizeof own[0].id) continue;
        if (!decode(v, &own[count]) || validate(&own[count])) continue;
        yc_snprintf(own[count].id, sizeof own[0].id, "%s", id);
        count++;
    }
}

static bool save(void) {
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    for (int i = 0; i < count; i++) yyjson_mut_obj_add_val(doc, root, own[i].id, encode(doc, &own[i]));
    size_t len;
    char *json = yyjson_mut_write(doc, 0, &len);
    bool ok = json && len <= MAX_SETTING_BYTES;
    if (ok) ui_pref_set_json(PAIR_KEY, json);
    free(json);
    yyjson_mut_doc_free(doc);
    return ok;
}

void ui_pair_apply(const ui_theme_pair *p) {
    for (int dark = 0; dark <= 1; dark++)
        if (strcmp(ui_pref_theme(dark), p->id)) ui_pref_set_theme(dark, p->id);
}

const char *ui_pair_add(ui_theme_pair *p, const char *pasted) {
    if (pasted) {
        yyjson_doc *doc = yyjson_read(pasted, strlen(pasted), 0);
        bool ok = doc && decode(yyjson_doc_get_root(doc), p);
        yyjson_doc_free(doc);
        if (!ok) return TR(settings_pair_invalid);
    }
    const char *err = validate(p);
    if (err) return err;
    if (count == MAX_PAIRS) return TR(settings_pair_full);
    int serial = 0;
    do { yc_snprintf(p->id, sizeof p->id, "@local-%d", ++serial); } while (ui_pair_find(p->id));
    own[count++] = *p;
    if (!save()) { count--; return TR(settings_pair_full); }
    ui_pair_apply(p);
    return NULL;
}

void ui_pair_remove(const ui_theme_pair *p) {
    if (!ui_pair_custom(p)) return;
    for (int dark = 0; dark <= 1; dark++)
        if (!strcmp(ui_pref_theme(dark), p->id)) ui_pref_set_theme(dark, "");
    int index = (int)(p - own);
    count--;
    memmove(own+index, own+index+1, (count-index)*sizeof *own);
    save();
}
