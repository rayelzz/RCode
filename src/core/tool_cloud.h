#ifndef RCODE_TOOL_CLOUD_H
#define RCODE_TOOL_CLOUD_H
#include "proto/msg.h"
const char *yc_realtime_selected(void);
bool yc_chat_audio_selected(void);
void yc_cloud_command(const yc_msg *cmd);
void yc_cloud_cancel(void);
typedef struct yc_audio_post yc_audio_post;
bool yc_whisper_selected(void);
yc_audio_post *yc_whisper_request(void);
char *yc_whisper_upload(yc_audio_post *j,const char *file);
void yc_whisper_free(yc_audio_post *j);
#endif
