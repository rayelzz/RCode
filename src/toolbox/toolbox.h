/* 工具箱：RCode 的一个插件，这里是它自己的程序（插件清单在 packaging/plugins/toolbox）。
 *
 * RCode 启动它，经标准输入输出用 MCP 说话（docs/plugins.md）。截图、翻译这些窗口各是一个进程，用同一个可执行文件加
 * --tool=<名字> 启动，通过数据目录里的套接字连回来，这样关掉一个不影响另一个，录屏也能在工具箱退出后收尾。
 *
 *   main.c        入口：服务、工具窗口、几个一次性的辅助进程。监听选区、剪贴板和快捷键的主线程
 *   host.c        与 RCode 的连接：命令、设置页、草稿、供应商、文本模型
 *   service.c     工具的状态：谁打开了什么、任务和结果。只在事件循环上
 *   windows.c     工具窗口的连接
 *   prefs.c       设置（<数据目录>/settings.json）
 *   page.c        设置页和快捷键页的内容，以及上面控件的动作
 *   store.c archive.c      笔记、剪贴板和语音记录的数据库，Markdown 导入导出
 *   image.c stitch.c       截图的成品、取字、拼图
 *   voice.c whisper.inc    本机语音模型
 *   cloud.c stream.c realtime.c   在线语音
 *   translate.c text.c     翻译服务和系统翻译，文本模型
 *   window.c win_*.c annotations.c   工具窗口的界面，用 RCode 的控件（ui/kit）
 *
 * 可以用 base、proto、media、os、core/sched.h 和 ui/{kit,look,lang}，见 tools/check-deps.sh。只有 macOS。 */
#ifndef RCODE_TOOLBOX_H
#define RCODE_TOOLBOX_H

#include "base/util.h"
#include "proto/msg.h"
#include <uv.h>
#include <yyjson.h>

typedef struct { uv_loop_t loop; char *dir; } tb_state;
extern tb_state TB;                              /* dir：工具箱的数据目录，里面是 data/、run/ 和 settings.json */

/* 收发消息的一方。工具窗口从 TB_WINDOWS 开始编号，编号会复用。 */
enum { TB_DESK = 1, TB_HOST = 2, TB_WINDOWS = 3, TB_CLIENTS = 16 };

/* ---- service.c ---- */
void tb_start(void);
void tb_stop(void);
void tb_command(const yc_msg *m);                /* from：谁发来的 */
void tb_emit(uint32_t id, yc_msg *m);            /* m 交出去 */
void tb_window_joined(uint32_t id, const char *name);
void tb_window_left(uint32_t id);
void tb_prefs_changed(void);                     /* 设置、语言或供应商变了 */
void yc_toolbox_history(uint32_t id, const char *text, const char *file);
void yc_tool_reply(int64_t id, const char *text, const char *why);

/* ---- main.c ---- */
/* 交给主线程，m 交出去。s1：readSelection、replace、pinImage（service.c）；watch 按设置监听；look 读权限和设备，结果给
 * tb_page_looked；permission 申请第 i1 项；pick 选文件，s2 选完以后的命令，s3 扩展名，NULL 选文件夹；reveal 在访达里显示 s2。 */
void tb_desk(yc_msg *m);
void tb_quit(void);                              /* RCode 不在了 */

/* ---- windows.c ---- */
bool tb_windows_start(void);
void tb_windows_stop(void);
void tb_window_send(uint32_t id, yc_msg *m);
bool tb_window_open(const char *name);           /* 启动一个，连上以后有 tb_window_joined */

/* ---- host.c ---- */
typedef struct { char *id, *name, *type, *url, *key, *wire; char **models; int nmodels; bool anthropic; } tb_provider;
void tb_host_start(void);
void tb_host_stop(void);
const tb_provider *tb_provider_find(const char *id);      /* NULL：没有或停用了 */
const tb_provider *tb_provider_nth(int i);
bool tb_has_model(const tb_provider *p, const char *model);
void tb_host_event(yc_msg *m);                   /* 给 RCode 的：草稿、打开设置页、状态 */
void tb_host_draft(int64_t target, const char *text, const char *file);
void tb_host_page(const char *panel);            /* 设置页的内容变了 */
void tb_toast(const char *text, int tone);       /* 0 提示，1 成功，2 出错；text 可以是 YC_T */
/* 让 RCode 的文本模型回答一次，provider 为 NULL 时用 RCode 的翻译模型。结果 NULL：失败。0：没有发出去 */
int64_t tb_ask_model(const char *provider, const char *model, const char *system, const char *prompt, void (*done)(int64_t ask, const char *text));
void tb_ask_cancel(int64_t ask);

/* ---- prefs.c ---- */
void tb_prefs_load(void);
void tb_prefs_flush(void);
bool yc_setting_bool(const char *key, bool fallback);
bool yc_setting_str(const char *key, char *out, size_t cap);   /* false：没有设置过 */
void tb_set(const char *key, const char *json);  /* NULL：恢复默认 */
void tb_set_str(const char *key, const char *value);           /* NULL 或空：恢复默认 */
void tb_host_look(const char *language, const char *theme);    /* RCode 界面的语言和深浅 */

/* ---- page.c ---- */
#define TB_PAGE "settings"
#define TB_KEYS "keys"
/* draft：结果可以放回发起它的会话；key：初始快捷键，"" 没有，NULL 不能设 */
typedef struct { const char *id; int title; bool draft; const char *key; } tb_action;
extern const tb_action TB_ACTIONS[];             /* 以 id 为 NULL 结束 */
char *tb_page(const char *panel);                /* 面板的 JSON，NULL 没有这个面板 */
bool tb_page_do(const char *name, yyjson_val *args, char **why);   /* 不是设置页的动作时返回 false；*why 是不成功的原因 */
void tb_page_status(const char *json);           /* 本机语音模型的状态 */
void tb_page_looked(const yc_msg *m);            /* i1：各项权限，每项两位（yc_permission_state）；s2 麦克风，s3 运行中的应用；i2 申请中的一项加一 */
void tb_key_text(const char *binding, char *out, size_t cap);      /* "tap:cmd+alt+a" 显示成 "⌥⌘A" */
const char *tb_binding(const char *action);      /* 它现在的快捷键，NULL 没有 */
char *tb_bindings(void);                         /* 全部快捷键的 JSON，给 yc_tools_watch */

/* ---- text.c ---- */
void yc_tool_text(int64_t id, const char *task, const char *system, const char *prompt);
void yc_tool_cancel(int64_t id);                 /* 0：全部 */

/* ---- window.c ---- */
int tb_window(const char *name);

static inline const char *yc_jstr(yyjson_val *o, const char *key) { return yyjson_get_str(yyjson_obj_get(o, key)); }
#endif
