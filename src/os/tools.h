#ifndef RCODE_OS_TOOLS_H
#define RCODE_OS_TOOLS_H
#include <stdbool.h>
#include <stddef.h>

/* 原版初始快捷键。空对象代表用户已主动清空。 */
#define YC_TOOL_DEFAULT_KEYS "{\"hold:fn\":\"voice\",\"tap:cmd+alt+a\":\"shot\",\"tap:cmd+alt+o\":\"clipboard\"}"

/* 监听只在常驻进程的主线程注册。字符串由调用方复制。 */
typedef void (*yc_system_action)(const char *action, const char *value, const char *source);
typedef void (*yc_system_image)(const void *data,size_t size,const char *source);
void yc_tools_watch(bool selection, bool clipboard, bool plain, yc_system_image image, const char *exclude, const char *bindings, yc_system_action send);
void yc_tools_unwatch(void);

/* 只在设置窗口编辑一行时接收本地按键，返回当前预览或已完成的组合。 */
enum { YC_KEY_WAIT, YC_KEY_DONE, YC_KEY_CANCEL, YC_KEY_CLEAR, YC_KEY_INVALID };
void yc_tools_record_shortcut(void *window);
int yc_tools_read_shortcut(char *key, size_t cap);
void yc_tools_desktop(const char *action, const char *text, const char *source, yc_system_action send);
char *yc_tools_status(bool local,bool busy);
bool yc_apple_speech_allowed(void);
char *yc_tools_whisper(const char *root,const char *variant,const char *file);
char *yc_apple_speech(const char *path,const char *language);
void yc_online_stop(void);
bool yc_online_start(const char *device,void (*send)(const void *,size_t));
char *yc_mic_devices(void);
char *yc_tools_apps(void);
bool yc_mic_start(const char *root,const char *device);
char *yc_mic_finish(void);
float yc_mic_level(void);
char *yc_tools_convert(const char *text,const char *mode);
const char *yc_tools_selection(void);
const char *yc_tools_target(void);
bool yc_tools_listen(const char *root);
char *yc_tools_finish_audio(void);
char *yc_tools_key(const char *text);
char *yc_tools_ocr(const char *path,const char *language,bool preserve);
void yc_tools_position(void *window,const char *position);
void yc_tools_anchor(int *x,int *y,int *pid);
char *yc_tools_capture_review(void *window,float x,float y,float width,float height,int toolbar);
bool yc_tools_card_begin(void *window,const char *placement,int x,int y,int pid,const char *beside);
void yc_tools_card_resize(void *window,bool bar,int width,int height);
int yc_tools_popup(const char *const *titles,int count,int checked);
bool yc_tools_editable(void);
bool yc_tools_remember(const char *exclude);
bool yc_tools_insert(const char *text);
bool yc_tools_paste(void);
void yc_tools_hold(bool hold);
int yc_tools_detect(const char *text);
bool yc_tools_export(const char *name,const char *text);
void yc_tools_copy_rich(const char *text);
bool yc_tools_copy_files(const char *json);
bool yc_tools_copy_image(const char *path);
bool yc_tools_copy(const char *text);
void yc_tools_speak(const char *text);
void yc_tools_reveal(const char *path);
char *yc_tools_pick(const char *ext);
char *yc_tools_pick_documents(void);
char *yc_tools_document(const char *path);
void yc_tools_controls(void *window,bool show);
void yc_tools_compact(void *window,int mode,int width,int height);
void yc_tools_dismiss_outside(void *window,void (*close)(void));
bool yc_tools_shelf(void *window,const char *exclude);
float yc_tools_meter(void);
char *yc_tools_clipboard_text(void);
#endif
