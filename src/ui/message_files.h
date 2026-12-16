/* 桌面附件携带正文占位符，手机上传的附件也可能只有路径。两种来源按同一规则识别。 */
#ifndef UI_MESSAGE_FILES_H
#define UI_MESSAGE_FILES_H
#include "base/util.h"
#include <yyjson.h>

typedef struct {
    const char *path, *label;
    bool photo;
} ui_message_file;

static inline ui_message_file ui_message_attachment(yyjson_val *entry) {
    const char *path = yyjson_is_str(entry) ? yyjson_get_str(entry) : yyjson_get_str(yyjson_obj_get(entry, "path"));
    const char *label = yyjson_get_str(yyjson_obj_get(entry, "label"));
    return (ui_message_file){ path, label, path && *path && ((label && *label) || yc_image_mime(path)) };
}

#endif
