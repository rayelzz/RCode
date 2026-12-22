/* A plugin's panel: what its program says it shows, as JSON, made into what the window draws (pure: fuzz_panel).
 *
 *   {"title": "...", "children": [node...]}
 *
 * A node is {"type": ...} and that type's own fields; the window draws each with RCode's own controls (ui/views/panelview.c):
 *
 *   section    title, children                        a settings page's card, rows in it
 *   row        title, description, children           a line of it: what it is on the left, controls on the right
 *   line       children                               side by side
 *   list       children (item)                        a long one is fine: only what is seen is drawn
 *   item       title, detail, icon, checked, children (controls at its right)
 *   text       text, tone, style ("title", "mono")    tone: muted, accent, success, warning, danger
 *   markdown   text
 *   note       text                                   under a section's rows
 *   empty      icon, title, text                      nothing there yet
 *   input      id, value, placeholder, lines, clear
 *   select     value, options, multiple               options: {"value", "title", "checked", "disabled"} or {"label"}, {"divider": true}
 *   switch     value
 *   button     title, icon, style ("primary", "link", "danger"), confirm
 *   model      of ("text", "speech", "translation"), provider, model, options      RCode's own menu of providers and models
 *   shortcut   value ("tap:cmd+alt+a"), the keys taken down by RCode
 *   progress   value (0 to 1)
 *   divider
 *
 * One that can be used has "do" (the tool its program is asked to run) and "with" (its arguments; the control's "value" and
 * the inputs' texts, "fields", are added). A type this RCode does not know is left out: what is around it still shows. */
#ifndef YC_PANELDEF_H
#define YC_PANELDEF_H

#include <stdbool.h>
#include <stddef.h>

#define YC_PANEL_MAX (512u << 10)      /* a larger panel is refused */
#define YC_PANEL_NODES 5000            /* past it the rest is left out, "cut" says so */
#define YC_PANEL_DEPTH 8
#define YC_PANEL_TEXT (64u << 10)      /* a text's bytes; a name's and the like: YC_PANEL_WORD; longer ones are cut */
#define YC_PANEL_WORD 2000
#define YC_PANEL_WITH 4096             /* a control's "with" as JSON; larger: the control does nothing */

/* the panel checked, only what is used of it kept (malloc'd JSON, *out_n its length); NULL not a panel, or too large */
char *yc_panel_read(const char *json, size_t n, size_t *out_n);

#endif
