/* The macOS tools the core calls (src/os/tool*_mac.m), answered with nothing: a fuzz target never gets to them,
 * and the real ones need the desktop's frameworks. */
#include "os/tools.h"
#include "os/tool_markup.h"
#include "os/tool_socket.h"
#include <stdlib.h>

char *yc_tools_status(bool local, bool busy) { (void)local; (void)busy; return NULL; }
char *yc_tools_key(const char *text) { (void)text; return NULL; }
char *yc_tools_document(const char *path) { (void)path; return NULL; }
bool yc_tools_paint(uint8_t *pixels, int width, int height, const yc_mark *marks, int count, double scale) {
    (void)pixels; (void)width; (void)height; (void)marks; (void)count; (void)scale;
    return false;
}
bool yc_shot_native(void) { return false; }
uint8_t *yc_shot_frame(uint8_t *data, uint32_t *width, uint32_t *height, yc_frame_style style, double scale) {
    (void)width; (void)height; (void)style; (void)scale;
    return data;
}
void *yc_ws_connect(const char *url, const char **headers) { (void)url; (void)headers; return NULL; }
bool yc_ws_put(void *socket, const void *bytes, size_t count, bool binary) { (void)socket; (void)bytes; (void)count; (void)binary; return false; }
int yc_ws_read(void *socket, char **bytes, size_t *count) { (void)socket; *bytes = NULL; *count = 0; return -1; }
void yc_ws_close(void *socket) { (void)socket; }
