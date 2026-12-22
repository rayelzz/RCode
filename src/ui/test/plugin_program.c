/* A plugin with a program of its own, used as a person would (YCODE_SELFTEST_PLUGINAPP): tests/plugins/todo in
 * $YCODE_TEST_PLUGIN, its core another process, the tray's menu in $YCODE_TRAY_TEST. Added and agreed to; its panel typed
 * and clicked in; its commands from the menus, a selection, the composer, the tray; a model asked by mock Claude; its
 * settings; ended badly and started again, then not any more until it is asked for; its log; the interface's language
 * changed; taken off with what it keeps left there, put back, taken off with that too. Shots program-*
 * =look (by hand): any plugin's folder put in $YCODE_TEST_PLUGIN, agreed to, each of its panels opened: shots look-<panel> */
#include "ui/test/selftest.h"
#include "ui/ui_internal.h"
#include "ui/settings.h"
#include "ui/tray/plugin_menu.h"
#include "base/util.h"
#include "proto/link.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ID "acme/todo"
#define MANY 60

static int step;
static double since, due;
static char toast[400];

static void go(int to, double wait) { step = to; since = yc_now(); due = since + wait; }
static int give_up(const char *what) { fprintf(stderr, "selftest: plugin program: gave up waiting for %s (step %d)\n", what, step); return -1; }
static bool late(double secs) { return yc_now() - since > secs; }

static const plugin_item *command(const char *id) {
    const plugin_item *c;
    int n = plugin_commands(&c);
    for (int i = 0; i < n; i++) if (!strcmp(c[i].plugin, ID) && !strcmp(c[i].id, id)) return &c[i];
    return NULL;
}
static void run(const char *id, const char *text) {
    const plugin_item *it = command(id);
    if (it) ui_plugin_command(it, text, ui_shown_thread());
}
static bool in_file(const char *path, const char *what) {
    size_t n = 0;
    char *s = yc_read_file(path, 1 << 20, &n);
    bool there = s && strstr(s, what);
    free(s);
    return there;
}
static bool in_data(const char *name, const char *what) {   /* a file of what the plugin keeps; what NULL: it is there */
    char *data = yc_data_dir(), *path = yc_printf("%s/plugins/data/acme.todo/%s", data, name);
    bool there = what ? in_file(path, what) : yc_file_exists(path);
    free(path); free(data);
    return there;
}
static void put_data(const char *name, bool there) {
    char *data = yc_data_dir(), *path = yc_printf("%s/plugins/data/acme.todo/%s", data, name);
    if (there) yc_write_atomic(path, "", 0); else remove(path);
    free(path); free(data);
}
static int state(void) {   /* 1 on, 0 off, -1 not here: as the plugins' page has it, so that page must be open */
    char v[600], up[600], bad[600];
    return ui_plugin_test_here(ID, v, up, bad, sizeof v);
}
static bool program(const char *is) { return !strcmp(ui_plugin_test_program(ID), is); }
static bool shows(const char *text) { return ui_panel_test_has(text); }

/* a control of the panel shown, clicked: 0 done, 1 not yet, -1 not there */
static int click(cui_ctx *ui, const char *act, int nth) {
    static int at;
    cui_rect r = ui_panel_test_rect(act, nth);
    if (r.w <= 0) return late(8) ? -1 : 1;
    if (at == 0) cui_input_mouse_move(ui, r.x + r.w / 2, r.y + r.h / 2);
    else cui_input_mouse_button(ui, CUI_MOUSE_LEFT, at == 1);
    due = yc_now() + 0.08;
    if (++at < 3) return 1;
    at = 0;
    return 0;
}

static int look(const char *dir) {
    static int panel;
    static char id[600];
    char rights[900], v[600], up[600], bad[600], name[80];
    const plugin_item *p;
    if (step == 0) { ui_settings_open(SET_PAGE_PLUGINS); ui_plugin_run(YC_PLUGIN_ADD, dir, 1); go(1, 0); return 0; }
    if (step == 1) {
        if (!ui_plugin_test_staged(id, rights, sizeof id)) return late(15) ? give_up("the question") : 0;
        fprintf(stderr, "selftest: plugin look %s\n%s", id, rights);
        ui_plugin_test_answer(true); go(2, 0); return 0;
    }
    if (step == 2) {
        if (ui_plugin_test_here(id, v, up, bad, sizeof v) != 1 || !plugin_panels(&p)) return late(15) ? give_up("its panels") : 0;
        go(3, 0); return 0;
    }
    int n = plugin_panels(&p);
    if (step == 3) {
        if (panel == n) return 1;
        ui_settings_close();
        ui_panel_open(p[panel].plugin, p[panel].id);
        go(4, 0); return 0;
    }
    if (step == 4) { if (!shows("\"state\":\"ready\"") && !late(10)) return 0; go(5, 1.2); return 0; }
    yc_snprintf(name, sizeof name, "look-%s", p[panel].id);
    selftest_shot(name);
    panel++; go(3, 0.3);
    return 0;
}

int ui_test_plugin_program(cui_ctx *ui) {
    static int asked, there, added, picked, many, checked, cleared, drafted, model, refused, opened, told, set, named, crashed, stopped, restarted, chinese, tray, kept, back, gone;
    static int left;
    char id[600], rights[900];
    const char *dir = getenv("YCODE_TEST_PLUGIN"), *menu = getenv("YCODE_TRAY_TEST");
    if (M.toast_text) yc_snprintf(toast, sizeof toast, "%s", M.toast_text);   /* (there for one frame) */
    cui_request_redraw(ui);
    if (yc_now() < due) return 0;
    if (!strcmp(getenv("YCODE_SELFTEST_PLUGINAPP"), "look")) return look(dir);
#define WAIT(cond, secs, what) do { if (!(cond)) { if (late(secs)) return give_up(what); return 0; } } while (0)
#define SHOT(name, to) do { if (!late(0.9)) return 0; selftest_shot(name); go(to, 0.25); return 0; } while (0)
#define CLICK(act, nth) do { int r_ = click(ui, act, nth); if (r_ < 0) return give_up(act); if (r_) return 0; } while (0)
    switch (step) {
    case 0:
        ui_pref_set_text(PREF_TEXT_TR_AGENT, "mock-claude");
        ui_settings_open(SET_PAGE_PLUGINS);
        ui_plugin_test_page(1, NULL, NULL, 0);
        ui_plugin_run(YC_PLUGIN_ADD, dir, 1);
        go(1, 0); break;
    case 1:
        WAIT(ui_plugin_test_staged(id, rights, sizeof id), 15, "the question before it is put in");
        asked = !strcmp(id, ID) && !strcmp(rights, "run\tpython3 -I ./main.py\nuses\tai\nuses\tselection\n");
        if (!asked) fprintf(stderr, "selftest: plugin program rights=%s\n", rights);
        go(2, 0); break;
    case 2: SHOT("program-confirm", 3);
    case 3: ui_plugin_test_answer(true); go(4, 0); break;
    case 4: {
        const plugin_item *panels;
        WAIT(state() == 1 && command("count"), 15, "its commands");
        there = plugin_panels(&panels) == 2 && !command("count")->shortcut[0] && ui_tools_name() && ui_picker_test_plugins() == 7 && !in_data("said", NULL);
        /* (5 commands in the palette, 2 panels; not started before it is used) */
        ui_settings_close();
        ui_panel_open(ID, "list");
        go(5, 0); break;
    }
    case 5: WAIT(shows("Nothing to do"), 20, "its panel"); go(6, 0); break;
    case 6: SHOT("program-empty", 7);
    case 7: CLICK("add", 0); cui_input_text(ui, "Write the docs"); go(8, 0.2); break;
    case 8: cui_input_key(ui, CUI_KEY_ENTER, true, 0); go(9, 0.05); break;
    case 9: cui_input_key(ui, CUI_KEY_ENTER, false, 0); go(10, 0); break;
    case 10: WAIT(shows("Write the docs"), 8, "what was typed, in the list"); added = !shows("Nothing to do"); go(11, 0); break;
    case 11: {   /* from the text selected in a conversation */
        const plugin_item *it;
        int at = -1;
        for (int i = 0; (it = plugin_command_in(PLUGIN_IN_SELECTION, i)); i++) if (!strcmp(it->id, "add")) at = i;
        toast[0] = 0;
        ui_selection_use(at + ui_selection_test_own(), "Fix the race in the loader");
        go(12, 0); break;
    }
    case 12:
        WAIT(shows("Fix the race in the loader") && !strcmp(toast, "Added"), 8, "the selected text, in the list");
        picked = shows("From a selection") && command("add")->shortcut[0];
        go(13, 0); break;
    case 13: {
        char text[60];
        if (left < MANY) { yc_snprintf(text, sizeof text, "Number %d of many", ++left); run("add", text); due = yc_now() + 0.02; break; }
        WAIT(shows("Number 60 of many"), 15, "a long list");
        many = 1;
        go(14, 0); break;
    }
    case 14: SHOT("program-list", 15);
    case 15: CLICK("check", 0); go(16, 0); break;
    case 16: WAIT(shows("62 left") || shows("61 of 62 left"), 8, "the first one done"); checked = in_data("todo.json", "\"done\": true"); go(17, 5); break;
    case 17: CLICK("clear", 0); go(18, 0); break;
    case 18: SHOT("program-ask", 19);
    case 19: ui_panel_test_answer(); go(20, 0); break;
    case 20: WAIT(!shows("Write the docs"), 8, "the done one removed"); cleared = shows("61 of 61 left"); go(21, 0); break;
    case 21: run("draft", NULL); go(22, 0); break;
    case 22: {
        ui_thread *t = ui_shown_thread();
        WAIT(t && strstr(ui_draft_text(t), "- [ ] Fix the race in the loader"), 10, "the list in the composer");
        drafted = 1;
        toast[0] = 0;
        run("ask", NULL);
        go(23, 0); break;
    }
    case 23:
        WAIT(strstr(toast, "Fix the race"), 25, "the model's answer");
        model = in_data("said", "{\"model\": \"[");
        refused = in_data("said", "{\"providers\": false}");   /* (not in its description) */
        for (int i = 0; i < M.ntabs; i++) if (M.tabs[i].kind == TAB_PANEL) { ui_tab_close(i); break; };
        go(24, 0.3); break;
    case 24: opened = ui_tab_active() == NULL || ui_tab_active()->kind != TAB_PANEL; run("show", NULL); go(25, 0); break;
    case 25:
        WAIT(ui_tab_active() && ui_tab_active()->kind == TAB_PANEL, 8, "the panel it opens");
        ui_text_selected("picked words");
        go(26, 0); break;
    case 26: WAIT(in_data("said", "{\"selection\": \"picked words\"}"), 8, "the selection told"); told = 1; ui_panel_open(ID, "settings"); go(27, 0); break;
    case 27: WAIT(shows("Name of the list"), 8, "its settings"); go(28, 0); break;
    case 28: SHOT("program-settings", 29);
    case 29: CLICK("set", 1); go(30, 0); break;
    case 30: WAIT(in_data("todo.json", "\"keep\": false"), 8, "the switch"); set = 1; go(31, 0); break;
    case 31: CLICK("set", 2); cui_input_text(ui, "Mine"); go(32, 0.2); break;
    case 32: cui_input_key(ui, CUI_KEY_ENTER, true, 0); go(33, 0.05); break;
    case 33: cui_input_key(ui, CUI_KEY_ENTER, false, 0); go(34, 0); break;
    case 34:
        WAIT(in_data("todo.json", "\"name\": \"Mine\""), 8, "the name");
        named = 1;
        run("crash", NULL);   /* wanted (its panel is shown): started again by itself */
        go(35, 0.5); break;
    case 35: WAIT(shows("\"state\":\"ready\""), 10, "it started again"); crashed = 1; put_data("fail", true); run("crash", NULL); left = 0; go(36, 0.6); break;
    case 36:   /* started for each thing asked, until it is not any more */
        if (left++ < 5) { run("count", NULL); due = yc_now() + 0.6; break; }
        WAIT(shows("\"state\":\"failed\""), 8, "it given up on");
        stopped = 1;
        go(37, 0); break;
    case 37: SHOT("program-failed", 38);
    case 38: ui_settings_open(SET_PAGE_PLUGINS); ui_plugin_test_page(1, NULL, NULL, 0); go(39, 0); break;
    case 39: SHOT("program-stopped", 40);
    case 40: ui_plugin_test_show(ID, NULL, false); go(41, 0); break;
    case 41: WAIT(ui_plugin_test_log("cannot start"), 8, "its log"); go(42, 0); break;
    case 42: SHOT("program-log", 43);
    case 43: ui_plugin_test_show(NULL, NULL, false); put_data("fail", false); ui_plugin_run(YC_PLUGIN_RESTART, ID, 0); go(44, 0); break;
    case 44:
        WAIT(program("running"), 10, "it started again when asked");
        restarted = 1;
        ui_pref_set(PREF_LANGUAGE, 2);
        ui_settings_close();
        ui_panel_open(ID, "list");
        go(45, 0); break;
    case 45: WAIT(shows("\xe8\xbf\x98\xe5\x89\xa9"), 10, "its panel in Chinese"); chinese = in_data("said", "zh-CN"); go(46, 0); break;
    case 46: SHOT("program-zh", 47);
    case 47: {
        if (!menu) { go(50, 0); break; }
        WAIT(in_file(menu, "\xe5\xbe\x85\xe5\x8a\x9e\xe6\xb8\x85\xe5\x8d\x95 >"), 10, "its menu in the tray");
        size_t n = 0;
        char *s = yc_read_file(menu, 1 << 16, &n), *row = s ? strstr(s, "\xe8\xbf\x98\xe5\x89\xa9\xe5\x87\xa0\xe4\xbb\xb6") : NULL;
        while (row && row > s && *row != '#') row--;
        char *file = yc_printf("%s.click", menu), pick[16] = "";
        yc_snprintf(pick, sizeof pick, "%d", row ? atoi(row + 1) : 0);
        toast[0] = 0;
        yc_write_atomic(file, pick, strlen(pick));
        free(file); free(s);
        go(48, 0); break;
    }
    case 48: WAIT(strstr(toast, "61"), 8, "the tray's command"); tray = 1; go(50, 0); break;
    case 50: ui_settings_open(SET_PAGE_PLUGINS); go(49, 0.5); break;
    case 49: ui_plugin_test_show(NULL, ID, true); go(51, 0); break;
    case 51: SHOT("program-remove", 52);
    case 52: ui_plugin_test_show(NULL, NULL, false); ui_plugin_run(YC_PLUGIN_REMOVE, ID, 0); go(53, 0); break;
    case 53: WAIT(state() == -1 && !command("count"), 8, "it gone"); ui_settings_close(); go(54, 0.4); break;
    case 54: SHOT("program-gone", 55);   /* (its tab says so) */
    case 55:
        kept = in_data("todo.json", "Fix the race");
        ui_pref_set(PREF_LANGUAGE, 1);
        ui_settings_open(SET_PAGE_PLUGINS);
        ui_plugin_run(YC_PLUGIN_ADD, dir, 1);
        go(56, 0); break;
    case 56: WAIT(ui_plugin_test_staged(id, rights, sizeof id), 15, "the question again"); ui_plugin_test_answer(true); go(57, 0); break;
    case 57: WAIT(state() == 1 && command("count"), 15, "it back"); ui_settings_close(); ui_panel_open(ID, "list"); go(58, 0); break;
    case 58: WAIT(shows("61 of 61 left"), 10, "what it kept"); back = 1; ui_settings_open(SET_PAGE_PLUGINS); ui_plugin_run(YC_PLUGIN_REMOVE, ID, 1); go(59, 0); break;
    case 59: WAIT(state() == -1 && !in_data("todo.json", NULL) && !in_data("said", NULL), 12, "what it kept gone"); gone = dir && yc_file_exists(dir); go(60, 0.4); break;
    default:
        fprintf(stderr, "selftest: plugin program asked=%d there=%d added=%d picked=%d many=%d checked=%d cleared=%d drafted=%d model=%d refused=%d opened=%d told=%d set=%d named=%d "
                        "crashed=%d stopped=%d restarted=%d chinese=%d tray=%d kept=%d back=%d gone=%d\n",
                asked, there, added, picked, many, checked, cleared, drafted, model, refused, opened, told, set, named, crashed, stopped, restarted, chinese, tray, kept, back, gone);
        return 1;
    }
    return 0;
}
