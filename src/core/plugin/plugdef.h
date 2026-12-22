/* A plugin's own description, rcode-plugin.json, and the marketplace's signed index (docs in the marketplace's repository).
 * Pure: text in, records out, no I/O (fuzz_plugin); store.c, install.c and market.c do the rest.
 *
 *   {"schema": 1, "id": "owner/name", "version": "1.0.0", "name": "..." or {"en-US": "...", "zh-CN": "..."},
 *    "description": the same, "author", "homepage" (https), "license", "rcode": "0.1.1" (the oldest RCode it works with),
 *    "platforms": ["macos", "windows", "linux"],
 *    "contributes": {"themes": ["themes/a.json"], "syntaxes": [..], "languages": [..], "skills": ["skills/review"],
 *                    "mcpServers": [{"name", "command", "args", "env"} or {"name", "url", "headers"}],
 *                    "commands": [{"id", "title", "icon", "menu", "palette", "composer", "selection"}],
 *                    "panels": [{"id", "title", "icon", "place": "tab" or "settings"}]},
 *    "program": {"command", "args", "env", "background": true, "uses": ["ai", "providers", "selection"]}}
 *
 * A program is the plugin's own, started by RCode and spoken to as an MCP server (program.c): it does what its commands say
 * and serves its panels. There are commands and panels only with one.
 *
 * What a plugin can do beyond looks is worked out from what it carries, never from what it says of itself: its "rights",
 * a line each, "skill \t name" (tells the agents how to work), "script \t N" (files its skills can have an agent run),
 * "run \t KEY=value command arguments" (a program started here, words that need it in quotes), "net \t host" (a server its data goes to),
 * "background \t 1" (its program runs as long as the plugin is on), "uses \t ai" (asks the models set up here), "uses \t providers"
 * (reads the providers set up here, their keys too), "uses \t selection" (told of the text selected in RCode). The person agrees to them;
 * a new version with a line that was not agreed to is asked about again. */
#ifndef YC_PLUGDEF_H
#define YC_PLUGDEF_H

#include "core/mcp/mcplib.h"
#include "base/util.h"
#include "base/version.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define YC_PLUG_FILE "rcode-plugin.json"
#define YC_PLUG_FILE_MAX (64u << 10)      /* a larger description is refused */
#define YC_PLUG_ID_MAX 96                 /* "owner/name": owner 39, name 56 */
#define YC_PLUG_ITEMS 16                  /* files of one kind; more: refused */
#define YC_PLUG_SERVERS 8                 /* MCP servers; more: refused */
#define YC_PLUG_COMMANDS 32               /* its commands, its panels; more: refused */
#define YC_PLUG_PANELS 8
#define YC_PLUG_NAME_MAX 40               /* a command's or a panel's id */
#define YC_PLUG_PATH_MAX 200              /* a path inside the plugin */
#define YC_PLUG_TEXT_MAX 600              /* a name, a description, a link: longer ones are cut (links: refused) */
#define YC_PLUG_INDEX_MAX (1u << 20)      /* the marketplace's index: a larger one is refused */
#define YC_PLUG_OFFERS 1000               /* plugins in it; past it left out */

enum { YC_PLUG_THEME, YC_PLUG_SYNTAX, YC_PLUG_LANGUAGE, YC_PLUG_SKILL, YC_PLUG_KINDS };   /* what comes as files */

enum { YC_PLUG_USE_AI = 1, YC_PLUG_USE_PROVIDERS = 2, YC_PLUG_USE_SELECTION = 4 };   /* what its program asks RCode for */

typedef struct {
    char id[YC_PLUG_ID_MAX + 1], version[YC_VERSION_MAX + 1], rcode[YC_VERSION_MAX + 1];   /* rcode "" any */
    char *json;                           /* the description again with only the fields known: kept, sent to the window */
    char *files[YC_PLUG_KINDS][YC_PLUG_ITEMS];   /* paths inside the plugin, "/" between */
    int nfiles[YC_PLUG_KINDS];
    yc_mcp_server mcp[YC_PLUG_SERVERS];
    int nmcp;
    yc_mcp_server program;                /* its own; command NULL none */
    bool background;                      /* runs as long as the plugin is on; else started when it is used */
    unsigned uses;                        /* YC_PLUG_USE_* */
    char commands[YC_PLUG_COMMANDS][YC_PLUG_NAME_MAX + 1], panels[YC_PLUG_PANELS][YC_PLUG_NAME_MAX + 1];
    int ncommands, npanels;
} yc_plug;

extern const char *const YC_PLUG_KIND_KEYS[YC_PLUG_KINDS];   /* "themes" ... */

bool yc_plug_id_ok(const char *id);        /* "owner/name", lower-case letters, digits and single "-" inside */
bool yc_plug_name_ok(const char *name);    /* a command's or a panel's id: letters, digits, "-", "_" */
bool yc_plug_path_ok(const char *path);    /* stays inside, works on every system: no "..", no hidden part, no "\", ":" */
/* The description parsed; platform "macos" / "windows" / "linux" (NULL any). False: *why a message id, at what it is about
 * (a field, a version; "" none). Free it with yc_plug_free either way. */
bool yc_plug_parse(const char *json, size_t n, const char *platform, yc_plug *out, const char **why, char at[80]);
void yc_plug_free(yc_plug *p);

/* what it can do, lines as above; scripts: files its skills hold that can be run */
char *yc_plug_rights(const yc_plug *p, int scripts);
bool yc_plug_rights_grew(const char *agreed, const char *now);   /* now has a line agreed has not */

/* ---- the marketplace ---- */
typedef struct {
    char id[YC_PLUG_ID_MAX + 1], version[YC_VERSION_MAX + 1];
    char *url, *rights;                    /* https; as yc_plug_rights */
    char sha256[65];
    int64_t size;
    bool fits;                             /* this RCode is new enough, on a system it works on */
} yc_plug_offer;

typedef struct {
    int64_t serial;                        /* goes up with each publication: an older index is not taken over a newer one */
    yc_plug_offer *offers;
    int n;
    char *json;                            /* what the window shows: the entries that hold, each with "fits" */
} yc_plug_index;

/* One file, so its signature always goes with it: the four lines of a .minisig, then the JSON. False: not that shape */
bool yc_plug_signed_split(const char *text, size_t n, size_t *nsig);
bool yc_plug_index_parse(const char *json, size_t n, const char *platform, const char *rcode, yc_plug_index *out);
void yc_plug_index_free(yc_plug_index *x);
const yc_plug_offer *yc_plug_offer_of(const yc_plug_index *x, const char *id);

/* a GitHub address: "https://github.com/owner/repo", ".git" after it, "/tree/<ref>" and a folder after that. url is what git
 * clones; false: not one */
bool yc_plug_github(const char *text, char *url, size_t nurl, char *ref, size_t nref, char *sub, size_t nsub);

#endif
