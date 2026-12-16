#ifndef RCODE_TOOL_TRANSLATE_H
#define RCODE_TOOL_TRANSLATE_H
#include <stdint.h>
void yc_service_translate(int64_t id,const char *input,const char *source,const char *target);
void yc_system_translate(int64_t id,const char *input,const char *source,const char *target);
void yc_service_cancel(int64_t id);
#endif
