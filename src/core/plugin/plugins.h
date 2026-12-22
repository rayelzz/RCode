/* What the plugin files share: the plugins here (store.c), getting one (install.c), the marketplace (market.c).
 * On the loop unless a line says otherwise. */
#ifndef YC_PLUGINS_H
#define YC_PLUGINS_H

#include "core/plugin/plugdef.h"
#include "proto/msg.h"

#define YC_PLUGINS_MAX 64            /* installed; past it a new one is refused, said */
#define YC_PLUGIN_FILES 2000         /* a plugin's files, their bytes together: past either refused */
#define YC_PLUGIN_BYTES (64u << 20)

#if defined(__APPLE__)
#define YC_PLUGIN_PLATFORM "macos"
#elif defined(_WIN32)
#define YC_PLUGIN_PLATFORM "windows"
#else
#define YC_PLUGIN_PLATFORM "linux"
#endif

enum { YC_PLUGIN_MARKET, YC_PLUGIN_GITHUB, YC_PLUGIN_FILE, YC_PLUGIN_FOLDER, YC_PLUGIN_FROMS };   /* FOLDER: used where it is */
extern const char *const YC_PLUGIN_FROM[YC_PLUGIN_FROMS];

typedef struct {
    yc_plug def;
    int from;
    char *where;                     /* the address or path it came from; "" the marketplace */
    char *folder;                    /* inside <data>/plugins/store; NULL: used where it is (where) */
    char *rights;                    /* what the person agreed to (plugdef.h) */
    char *prev_folder, *prev_version;   /* the one before, to go back to; NULL none */
    char *hold;                      /* the version gone back from: not installed again on its own; NULL none */
    char *bad;                       /* a folder's that does not read now: why (a message); it keeps what it had */
    char colors[3][8];               /* its first theme's frame, accent and text; "" none */
    bool enabled;
} yc_plugin;

/* ---- store.c ---- */
int yc_plugins_n(void);
yc_plugin *yc_plugin_nth(int i);
yc_plugin *yc_plugin_find(const char *id);
char *yc_plugins_path(const char *sub);          /* "<data>/plugins/<sub>", malloc'd; any thread */
char *yc_plugin_dir(const yc_plugin *p);         /* where its files are, malloc'd */
char *yc_plugin_data(const char *id);            /* what it keeps ("<data>/plugins/data/<owner>.<name>", the toolbox's "<data>/toolbox"), malloc'd; there once its program ran */
char *yc_plugin_in(const char *s, const char *dir, const char *data);   /* s with "${pluginDir}" and "${dataDir}" put in, malloc'd */
int yc_plugins_mcp(const yc_mcp_server **out, int cap);   /* the enabled ones' MCP servers (mcp/mcpstate.c hands them over) */
void yc_plugin_free(yc_plugin *p);
void yc_plugin_put(yc_plugin *fresh);            /* taken: in place of the one with its id, or added */
void yc_plugin_drop(yc_plugin *p);               /* off the list (its files are the caller's) */
void yc_plugins_changed(bool content);           /* kept on disk, told to whom it is for; content: files of the same names too */

/* ---- install.c ---- */
bool yc_plugin_busy(const char *id);             /* one is being fetched or put in for it */
void yc_plugin_busy_list(void *doc, void *arr);  /* RK_PLUGINS' "busy" (yyjson_mut) */
void yc_plugin_get(const char *id, bool on_its_own);   /* the marketplace's version of it, fetched and put in (asked about first when it can do more) */
void yc_plugin_colors(const char *dir, const yc_plug *def, char colors[3][8]);   /* any thread: its first theme's; "" none */
void yc_plugin_rmtree(const char *path);         /* any thread: a folder of ours and all in it */
void yc_plugin_rm_later(char *path);             /* the same on the pool; taken */
void yc_plugins_sweep(void);                     /* at start, on the pool's: what an install left half done, versions nobody uses */

/* ---- program.c: a plugin's own program, spoken to as an MCP server over its input and output ---- */
#define YC_PROG_LOG (64u << 10)      /* what it said, its last bytes */
#define YC_PROG_ARGS (256u << 10)    /* a command's arguments; more: refused */
typedef struct yc_prog yc_prog;
void yc_programs_sync(void);                     /* the enabled plugins' as they are now: started, ended, started again when theirs changed */
void yc_programs_stop(void);
void yc_program_run(const yc_msg *m);            /* CMD_PLUGIN RUN */
void yc_program_restart(const char *id);
void yc_program_selected(const char *text);      /* text selected in RCode: to the programs that are told */
void yc_program_state(void *doc, void *obj, const char *id);   /* RK_PLUGINS' "program" (yyjson_mut); nothing for a plugin without one */
void yc_program_forget(const char *id);          /* its plugin removed: what it kept goes too, once its process has ended */
/* what progapi.c does with one */
const char *yc_prog_id(const yc_prog *p);
unsigned yc_prog_uses(const yc_prog *p);         /* YC_PLUG_USE_* it said */
uint64_t yc_prog_run(const yc_prog *p);          /* this run of it: another number each time it starts */
yc_prog *yc_prog_of_run(uint64_t run);           /* NULL: it ended */
void yc_prog_answer(yc_prog *p, const char *id_json, void *doc, void *result);   /* doc taken (yyjson_mut) */
void yc_prog_refuse(yc_prog *p, const char *id_json, int code, const char *why);
bool yc_prog_has_panel(const yc_prog *p, const char *panel);

/* ---- progapi.c: what a program may ask RCode for ---- */
void yc_progapi_request(yc_prog *p, const char *method, void *params, const char *id_json);   /* params: yyjson_val, NULL none */
void yc_progapi_cancel(yc_prog *p, const char *id_json);   /* a request of its not wanted any more */
void yc_progapi_gone(uint64_t run);              /* it ended: what it asked the models for is stopped */
void yc_progapi_received(uint32_t client, uint64_t ver);   /* CMD_PLUGIN RECEIVED */
void yc_progapi_target(void *doc, void *obj, const yc_msg *m);   /* where m was asked from, for "rcode/target" */
#define YC_PROG_LINE 308                    /* a notice of its, a reason, with its end; longer: cut */
size_t yc_prog_line(char out[YC_PROG_LINE], const char *s, size_t n);
void yc_progapi_toast(const char *line, int tone);   /* a notice of a program's, as yc_toast; so many in a while, the same again left out */
void yc_progapi_stop(void);

/* ---- moved.c: the macOS toolbox was built in; whoever used it is asked to install the plugin ---- */
void yc_moved_market(bool fetched);              /* the marketplace's index was read, or tried */
bool yc_moved_waiting(void);
void yc_moved_failed(const char *id);            /* it could not be fetched: asked about again when the marketplace is next there */
void yc_moved_settled(const char *id);           /* installed, or the answer was no */

/* ---- market.c ---- */
const yc_plug_offer *yc_market_offer(const char *id);   /* NULL none (or no index yet) */
bool yc_market_newer(const yc_plugin *p);        /* the marketplace has a newer version of p that runs here */
void yc_market_refresh(bool asked);              /* the index fetched again; asked: by the person, so a failure is said */
void yc_market_state(void *doc, void *obj);      /* RK_PLUGINS' "market" (yyjson_mut) */
void yc_market_stop(void);
const char *yc_market_ca(void);                  /* tests: a local server's certificate; NULL */

#endif
