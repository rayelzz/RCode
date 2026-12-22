/* What was built into the app and is a plugin now: the macOS toolbox. Whoever used it keeps all of it (its folder stays
 * <data>/toolbox: yc_plugin_data) and is asked to install the plugin: with a window open, once the marketplace has it, in
 * the dialog any plugin is installed with. Asked until it is answered; "plugins.toolboxMoved" says it was, and is set when
 * the plugin is installed whichever way, so removing it later brings nothing back. */
#include "core/core_internal.h"
#include "core/plugin/plugins.h"
#include <stdlib.h>
#include <string.h>

#define KEY "plugins.toolboxMoved"

static bool waiting;     /* used before, not answered yet */
static bool asked;       /* since the last window came: being fetched, or its dialog is up */
static bool looked, told;

#if defined(__APPLE__) && !defined(RCODE_HOST_ONLY)
static void settings_over(char *json) {   /* its settings, beside its data as the plugin keeps them; json taken */
    char *dir = yc_plugin_data(YC_PLUGIN_TOOLBOX), *path = yc_printf("%s/settings.json", dir);
    if (json && !yc_file_exists(path) && yc_mkdirs(dir)) yc_write_atomic(path, json, strlen(json));
    free(path); free(dir); free(json);
}

void yc_moved_start(void) {   /* once at start: a look at one folder and at most one small file */
    if (!CORE.data_dir || yc_setting_bool(KEY, false)) return;
    char *dir = yc_plugin_data(YC_PLUGIN_TOOLBOX), *data = yc_printf("%s/data", dir), *json = yc_settings_with("toolbox.");
    bool used = json || yc_file_exists(data), off = !yc_setting_bool("plugins.toolbox", true);
    free(data); free(dir);
    settings_over(json);
    if (!used) return;
    waiting = !off && !yc_plugin_find(YC_PLUGIN_TOOLBOX);
    if (!waiting) yc_moved_settled(YC_PLUGIN_TOOLBOX);   /* (turned off before: not asked about) */
}
#else
void yc_moved_start(void) {}
#endif

static void ask(void) {
    if (!waiting || asked || !yc_clients_count()) return;
    const yc_plug_offer *x = yc_market_offer(YC_PLUGIN_TOOLBOX);
    if (x && x->fits) {
        asked = true;
        yc_plugin_get(YC_PLUGIN_TOOLBOX, false);
    } else if (!looked) {
        looked = true;
        yc_market_refresh(false);   /* (yc_moved_market when it is there) */
    } else if (!told) {
        told = true;
        yc_toast(YC_T("core-toolbox-moved-later"), 0);
    }
}

void yc_moved_window(void) {
    if (yc_clients_count() == 1) asked = looked = false;   /* (the first after none: a dialog nobody answered went with its window) */
    ask();
}

void yc_moved_market(bool fetched) { if (fetched || yc_market_offer(YC_PLUGIN_TOOLBOX)) ask(); }

bool yc_moved_waiting(void) { return waiting; }

void yc_moved_failed(const char *id) { if (!strcmp(id, YC_PLUGIN_TOOLBOX)) asked = false; }

void yc_moved_settled(const char *id) {
    if (strcmp(id, YC_PLUGIN_TOOLBOX) || yc_setting_bool(KEY, false)) return;
    waiting = false;
    yc_settings_set(KEY, "true", 0);
}
