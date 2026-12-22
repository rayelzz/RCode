/* What the plugins with a program add (EV_PLUGIN_COMMANDS, core/plugin/program.c): their commands and panels, one list for
 * the window's menus and the tray's. Pointers are good until the next plugin_menu_take. */
#ifndef YC_PLUGIN_MENU_H
#define YC_PLUGIN_MENU_H

#include <stdbool.h>

#define PLUGIN_ITEMS 512   /* commands, and panels, kept; past it the rest is not shown */

enum { PLUGIN_IN_MENU = 1, PLUGIN_IN_PALETTE = 2, PLUGIN_IN_COMPOSER = 4, PLUGIN_IN_SELECTION = 8, PLUGIN_IN_SETTINGS = 16 };

typedef struct plugin_item {
    const char *plugin, *id, *icon, *shortcut;   /* "owner/name"; icon and shortcut "" none */
    unsigned where;                              /* PLUGIN_IN_*; a panel: PLUGIN_IN_SETTINGS, else 0 */
    int from;                                    /* 0 the core this window is of, 1 this computer's (a window on another's) */
    const void *title, *name;                    /* its own and its plugin's, in the languages it has: plugin_text */
} plugin_item;

enum { PLUGIN_SOURCES = 2 };
void plugin_menu_take(const char *json, int from);
int plugin_commands(const plugin_item **out);
int plugin_panels(const plugin_item **out);
const plugin_item *plugin_command_in(unsigned where, int i);              /* the i-th of those in that place */
const plugin_item *plugin_panel_of(const char *plugin, const char *id);   /* id NULL: its first */
bool plugin_reads_selection(int from);                                    /* one is told of the text selected here */
unsigned plugin_menu_serial(void);                                        /* another one each time they change */

/* a text a plugin gives: one, or one a language ({"en-US": .., "zh-CN": ..}): the interface's, else English, else what it has */
const char *plugin_text(const void *texts);
void plugin_text_language(const char *tag);                               /* a plugin's language in use: tried first; NULL none */

#endif
