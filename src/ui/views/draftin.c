/* A text or files from a tool on their way into a conversation's composer (EV_PLUGIN_ASK, EV_TOOLBOX): into the one they were
 * asked for from while it is shown, else kept here and the person says where. Never sent by itself. The core keeps each until
 * it is told that it was taken (or thrown away). */
#include "ui/ui_internal.h"
#include "base/util.h"
#include "proto/link.h"
#include <stdlib.h>
#include <string.h>
#include <yyjson.h>

#define KEPT 8        /* waiting for the person; past it one is refused (the core offers it again to the next window) */
#define FILES 16

static struct { char *text, *files[FILES]; int nfiles, from; uint64_t ver; int64_t project; } kept[KEPT];
static int n;
static bool asking;
static int64_t target;

static void taken(int from, uint64_t ver) {
    if (!ver) return;
    yc_msg *m = yc_msg_new(from == UI_DRAFT_TOOLBOX ? CMD_TOOLBOX : CMD_PLUGIN);
    if (from == UI_DRAFT_TOOLBOX) m->s1 = yc_strdup("received");
    else { m->i1 = YC_PLUGIN_RECEIVED; m->i3 = from == UI_DRAFT_PLUGIN_HERE; }
    m->ver = ver;
    yc_core_send(m);
}

static void drop(void) {
    if (!n) return;
    taken(kept[0].from, kept[0].ver);
    free(kept[0].text);
    for (int i = 0; i < kept[0].nfiles; i++) free(kept[0].files[i]);
    memmove(kept, kept + 1, (size_t)--n * sizeof *kept);
    asking = n != 0;
    if (n) target = kept[0].project;
}

static bool insert(ui_thread *t) {
    if (!n || !t || !ui_draft_insert(t, kept[0].text, (const char *const *)kept[0].files, kept[0].nfiles)) return false;
    if (t->id > 0) ui_go_to_thread(t->id);
    else ui_show_draft(t->project);
    drop();
    return true;
}

void ui_draft_offer(const char *text, const char *const *files, int nfiles, int64_t project, int64_t thread, uint64_t ver, int from) {
    for (int i = 0; i < n; i++) if (ver && ver == kept[i].ver && from == kept[i].from) return;   /* (offered again: here already) */
    if ((!text || !*text) && !nfiles) return;
    if (nfiles > FILES) nfiles = FILES;
    M.raise = true;
    ui_thread *t = ui_shown_thread();
    if (t && project && t->project == project && t->id == thread && ui_draft_insert(t, text, files, nfiles)) { taken(from, ver); return; }
    if (n == KEPT) { yc_replace(&M.toast_text, TR(core_toolbox_full)); M.toast_tone = 2; return; }
    kept[n].ver = ver;
    kept[n].from = from;
    kept[n].project = project;
    kept[n].text = yc_strdup(text);
    kept[n].nfiles = nfiles;
    for (int i = 0; i < nfiles; i++) kept[n].files[i] = yc_strdup(files[i]);
    if (++n == 1) target = project;
    ui_settings_close();
    asking = true;
}

int ui_drafts_waiting(void) { return n; }
void ui_drafts_menu(cui_ctx *ui) {   /* "Later" chosen: back to it, or thrown away */
    if (!n) return;
    if (kit_menu_item(ui, TR(toolbox_insert), .icon = CUI_ICON_INBOX)) asking = true;
    if (kit_menu_item(ui, TR(toolbox_discard), .icon = CUI_ICON_TRASH_2)) drop();
    kit_menu_separator(ui);
}

void ui_draft_dialog(cui_ctx *ui) {
    if (!asking || !n) return;
    ui_thread *t = ui_shown_thread();
    ui_project *project = model_project(target);
    if (!project) project = model_current_project();
    char preview[260];
    const char *text = kept[0].text;
    if ((!text || !*text) && kept[0].nfiles) text = kept[0].from == UI_DRAFT_TOOLBOX ? TR(toolbox_shot) : yc_basename(kept[0].files[0]);
    yc_snprintf(preview, sizeof preview, "%s", text ? text : "");
    for (char *c = preview; *c; c++) if (*c == '\n' || *c == '\r') *c = ' ';
    kit_dialog(ui, TR(toolbox_insert), &asking, .width = 480, .description = preview) {
        if (t && t->id > 0) {
            ui_project *owner = model_project(t->project);
            kit_text(ui, TR(toolbox_current), .tone = KIT_TONE_MUTED);
            kit_text(ui, owner && owner->name ? owner->name : "", .fill = true);
            kit_text(ui, t->title ? t->title : "", .fill = true);
            if (kit_button(ui, "to-thread", TR(toolbox_here), KIT_BUTTON_PRIMARY, true)) insert(t);
        }
        if (project) {
            kit_text(ui, TR(toolbox_project_draft), .tone = KIT_TONE_MUTED);
            kit_select_field(ui, "project", project->name ? project->name : project->path) {
                for (int i = 0; i < M.nprojects; i++) {
                    ui_project *p = &M.projects[i];
                    cui_push_id_int(ui, i);
                    if (kit_menu_item(ui, p->name ? p->name : p->path, .checked = p == project)) target = p->id;
                    cui_pop_id(ui);
                }
            }
            if (kit_button(ui, "to-draft", TR(toolbox_new_draft), KIT_BUTTON_NEUTRAL, true)) {
                if (!model_draft(project->id, false)) ui_new_thread(project->id, false);
                insert(model_draft(project->id, false));
            }
        } else kit_text(ui, TR(toolbox_target), .fill = true);
        kit_dialog_footer(ui) {
            if (kit_button(ui, "discard", TR(toolbox_discard), KIT_BUTTON_GHOST, true)) drop();
            if (kit_button(ui, "later", TR(toolbox_later), KIT_BUTTON_NEUTRAL, true)) asking = false;
        }
    }
}

/* EV_PLUGIN_ASK */
void ui_plugin_asked(const yc_msg *m) {
    int from = m->i1 ? UI_DRAFT_PLUGIN_HERE : UI_DRAFT_PLUGIN;
    if (!m->s1) return;
    if (!strcmp(m->s1, "open")) {
        M.raise = true;
        ui_panel_open(m->s4, m->s2);
        taken(from, m->ver);
        return;
    }
    if (strcmp(m->s1, "draft")) return;
    const char *files[FILES];
    int k = 0;
    yyjson_doc *d = m->s3 ? yyjson_read(m->s3, strlen(m->s3), 0) : NULL;
    yyjson_val *v;
    size_t i, all;
    yyjson_arr_foreach(yyjson_doc_get_root(d), i, all, v) if (k < FILES && yyjson_is_str(v)) files[k++] = yyjson_get_str(v);
    ui_draft_offer(m->s2, files, k, m->project, m->thread, m->ver, from);
    yyjson_doc_free(d);
}
