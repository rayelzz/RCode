#ifndef YC_UI_HTML_REPLY_H
#define YC_UI_HTML_REPLY_H
#include "ui/model.h"
#include <cui/cui.h>
void ui_html_reply(cui_ctx *ui,const ui_thread *t,const ui_item *it);
void ui_html_frame(cui_ctx *ui);
void ui_html_exclude_circle(cui_rect r);
float ui_html_estimate(const ui_item *it,float width);
#endif
