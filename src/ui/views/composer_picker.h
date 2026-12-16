#ifndef RCODE_COMPOSER_PICKER_H
#define RCODE_COMPOSER_PICKER_H
#include "ui/ui_internal.h"
#include <yyjson.h>

/* 选择器与轮次交接标记共用简称、图标及品牌色。 */
void ui_compact_model(char *out, size_t cap, const char *name);
const char *ui_picker_brand(const char *agent, const char *model);
void ui_picker_provider_icon(cui_ctx *ui, const char *brand, float x, float cy, float size, cui_color ink);

/* 供应商和思考档位共用一个弹层，权限独立。选择仍交给输入框原来的配置通道。 */
void ui_model_picker(cui_ctx *ui, ui_thread *t, ui_config *model, ui_config *level, ui_config *mode, cui_id composer);
void ui_model_picker_open(bool effort);
void ui_model_favorites_load(yyjson_val *items);
void ui_composer_pick(ui_thread *t, ui_config *cf, int choice);
#endif
