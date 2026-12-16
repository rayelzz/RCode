#ifndef RCODE_UI_TOOL_PERMISSIONS_H
#define RCODE_UI_TOOL_PERMISSIONS_H
#include <stdbool.h>
#include <cui/cui.h>

void ui_tool_permissions(cui_ctx *ui,bool appleSpeech);
void ui_tool_selection_row(cui_ctx *ui,bool enabled,bool background);
bool ui_tool_permission_match(const char *query,bool (*match)(const char *,const char *));
#endif
