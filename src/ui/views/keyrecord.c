/* One shortcut's control in a setting row (a plugin's panel): its keys in a keycap, "Change", and while it is being changed
 * the keys as they are pressed (os/shortcut.h), how they are used (once, twice, held) and a modifier alone by its side.
 * A value is "tap:cmd+alt+a", "double:rightCmd", "hold:fn"; "" none. RCode's own shortcuts and the system's are not taken. */
#include "ui/ui_internal.h"
#include "base/util.h"
#include <string.h>
#ifdef __APPLE__
#include "os/shortcut.h"
#include <cui/cui_app.h>
#endif

static const char *const HOW[] = { "tap", "double", "hold" };
static const char *const MODIFIERS[] = { "leftCmd", "rightCmd", "leftOption", "rightOption", "leftCtrl", "rightCtrl", "leftShift", "rightShift", "fn" };
enum { SIDES = sizeof MODIFIERS / sizeof MODIFIERS[0] };

static struct { char id[240]; int how; char why[240]; bool seen; } K;   /* id "" none being changed; seen: its row was built this frame */

static int how_of(const char *value) { return !strncmp(value, "hold:", 5) ? 2 : !strncmp(value, "double:", 7) ? 1 : 0; }

static const char *side(int i) {
    const char *names[SIDES] = { TR(tools_lcmd), TR(tools_rcmd), TR(tools_lopt), TR(tools_ropt), TR(tools_lctrl), TR(tools_rctrl), TR(tools_lshift), TR(tools_rshift), "Fn" };
    return names[i];
}

static void keycap(cui_ctx *ui, const char *keys) {
    cui_key_combo c;
    char label[64];
    for (int i = 0; i < SIDES; i++) if (!strcmp(keys, MODIFIERS[i])) { kit_keycap(ui, side(i)); return; }
    bool known = ui_key_parse(keys, &c);
    if (!known && !c.mods) { kit_keycap(ui, keys); return; }
    ui_key_display(c, label, sizeof label);
    const char *tail = known ? NULL : strrchr(keys, '+');   /* modifiers alone, or a key CUI has no name for */
    if (tail && strcmp(tail, "+cmd") && strcmp(tail, "+ctrl") && strcmp(tail, "+alt") && strcmp(tail, "+shift")) {
        size_t n = strlen(label);
        yc_snprintf(label + n, sizeof label - n, "%s", strstr(keys, "fn+") ? strstr(keys, "fn+") : tail + 1);
    }
    kit_keycap(ui, label);
}

void ui_shortcut_end(void) {
    if (!K.id[0]) return;
#ifdef __APPLE__
    yc_shortcut_record(NULL);
#endif
    ui_keys_recording(false);
    K.id[0] = K.why[0] = 0;
}

/* the keys pressed as a value; false: they are something else's, K.why says whose */
static bool taken(const char *keys, char *out, size_t cap) {
    static const char *const SYSTEM[] = { "cmd+q", "cmd+space", "cmd+tab", "cmd+shift+3", "cmd+shift+4", "cmd+shift+5" };
    const char *whose = NULL;
    for (int i = 1; i < UI_K_COUNT && !whose; i++) {
        char name[80];
        ui_key_text(ui_key_combo(i), name, sizeof name);
        if (!strcmp(keys, name)) whose = ui_key_name(i);
    }
    for (size_t i = 0; i < sizeof SYSTEM / sizeof SYSTEM[0]; i++) if (!strcmp(SYSTEM[i], keys)) whose = "macOS";
    if (whose) { TRF(K.why, sizeof K.why, settings_key_conflict, TS("other", whose)); return false; }
    yc_snprintf(out, cap, "%s:%s", HOW[K.how], keys);
    ui_shortcut_end();
    return true;
}

bool ui_shortcut_control(cui_ctx *ui, const char *id, const char *value, bool enabled, char *out, size_t cap) {
    bool mine = !strcmp(K.id, id), changed = false;
    char now[80] = "";
#ifdef __APPLE__
    if (mine) {
        K.seen = true;
        int state = yc_shortcut_read(now, sizeof now);
        if (state == YC_KEY_CANCEL) ui_shortcut_end();
        else if (state == YC_KEY_CLEAR) { out[0] = 0; ui_shortcut_end(); return true; }
        else if (state == YC_KEY_DONE) { if (taken(now, out, cap)) return true; }
        else if (state == YC_KEY_INVALID) yc_snprintf(K.why, sizeof K.why, "%s", TR(tools_mod_required));
        else if (now[0]) K.why[0] = 0;
        mine = K.id[0] != 0;
        cui_request_redraw(ui);
    }
#endif
    const char *how[] = { TR(tools_tap), TR(tools_double), TR(tools_hold) };
    if (mine) {
        if (now[0]) keycap(ui, now);
        else kit_text(ui, TR(settings_key_press), .small = true, .tone = KIT_TONE_ACCENT, .nowrap = true);
        cui_box(ui, .width = CUI_PX(88)) {
            kit_select_field(ui, "how", how[K.how]) {
                for (int i = 0; i < 3; i++) if (kit_menu_item(ui, how[i], .checked = i == K.how)) { K.how = i; K.why[0] = 0; }
            }
        }
        cui_box(ui, .width = CUI_PX(112)) {
            kit_select_field(ui, "side", TR(tools_side)) {
                for (int i = 0; i < SIDES; i++) if (kit_menu_item(ui, side(i))) changed = taken(MODIFIERS[i], out, cap);
            }
        }
    } else if (*value) {
        const char *sep = strchr(value, ':');
        kit_text(ui, how[how_of(value)], .small = true, .tone = KIT_TONE_MUTED, .nowrap = true);
        keycap(ui, sep ? sep + 1 : value);
    } else kit_text(ui, TR(settings_key_none), .small = true, .tone = KIT_TONE_DIM, .nowrap = true);
#ifdef __APPLE__
    if (enabled && !changed && kit_link(ui, "change", mine ? TR(common_cancel) : TR(toolbox_bind))) {
        ui_shortcut_end();
        if (!mine) {
            yc_snprintf(K.id, sizeof K.id, "%s", id);
            K.how = how_of(value);
            K.seen = true;
            ui_keys_recording(true);
            yc_shortcut_record(cui_app_native_window(NULL));
        }
    }
    if (enabled && *value && !mine && !changed && kit_link(ui, "none", TR(settings_reset))) { out[0] = 0; return true; }
#else
    (void)enabled; (void)cap;
#endif
    return changed;
}

const char *ui_shortcut_why(const char *id) { return !strcmp(K.id, id) ? K.why : ""; }

/* once a frame, after the window: its row is gone (the page left, the window closed): the keys are the window's again */
void ui_shortcut_frame(void) {
    if (K.id[0] && !K.seen) ui_shortcut_end();
    K.seen = false;
}
