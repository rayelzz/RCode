#ifndef RCODE_TOOL_IMAGE_H
#define RCODE_TOOL_IMAGE_H
#include "proto/msg.h"
char *yc_tool_ocr(const char *path,const char *language,bool layout);
bool yc_tool_stitch(const char *root,const yc_msg *m,const char *output);
bool yc_clip_file(const char *root,const char *path);
bool yc_capture_file(const char *root,const char *path);
yc_msg *yc_image_action(const char *root,const yc_msg *m,const char *language,bool layout);
#endif
