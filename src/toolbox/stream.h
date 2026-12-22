#ifndef RCODE_TOOL_STREAM_H
#define RCODE_TOOL_STREAM_H
#include <stdbool.h>
#include <stddef.h>
typedef struct yc_speech_stream yc_speech_stream;
/* 仅后台保存凭据和实时音频，调用者按顺序交付 PCM16 单声道数据。 */
yc_speech_stream *yc_speech_open(const char *project,const char *token,const char *model,const char *lang,int local_port);
bool yc_speech_feed(yc_speech_stream *s,const void *audio,size_t n);
void yc_speech_end(yc_speech_stream *s,bool cancel);
bool yc_speech_run(yc_speech_stream *s,void (*partial)(void *,const char *,bool),void *user);
void yc_speech_free(yc_speech_stream *s);
#endif
