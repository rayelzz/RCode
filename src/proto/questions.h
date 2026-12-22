#ifndef RCODE_PROTO_QUESTIONS_H
#define RCODE_PROTO_QUESTIONS_H

#include "proto/msg.h"
#include <string.h>
#include <yyjson.h>

/* 旧会话里的问答卡片仍然可读，新消息只写 YC_QUESTIONS_KEY。 */
#define YC_OLD_QUESTIONS_KEY "ycode.questions"

static inline bool yc_is_question_form(const char *text) {
    static const char now[] = "{\"" YC_QUESTIONS_KEY "\"", old[] = "{\"" YC_OLD_QUESTIONS_KEY "\"";
    return text && (!strncmp(text, now, sizeof now - 1) || !strncmp(text, old, sizeof old - 1));
}

static inline yyjson_val *yc_form_questions(yyjson_doc *doc) {
    yyjson_val *root = yyjson_doc_get_root(doc);
    yyjson_val *questions = yyjson_obj_get(root, YC_QUESTIONS_KEY);
    return questions ? questions : yyjson_obj_get(root, YC_OLD_QUESTIONS_KEY);
}

#endif
