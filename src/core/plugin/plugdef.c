/* plugdef.h: a plugin's description and the marketplace's index, read strictly: anything out of shape is refused whole
 * (a description) or left out (an entry of the index), never guessed at. */
#include "core/mcp/names.h"
#include "core/plugin/plugdef.h"
#include "proto/msg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <yyjson.h>

const char *const YC_PLUG_KIND_KEYS[YC_PLUG_KINDS] = { "themes", "syntaxes", "languages", "skills" };

/* ---- the parts ---- */

static bool word_ok(const char *s, size_t n, size_t max) {   /* a-z 0-9, "-" between them */
    if (!n || n > max || s[0] == '-' || s[n - 1] == '-') return false;
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || (c == '-' && s[i + 1] != '-'))) return false;
    }
    return true;
}

bool yc_plug_id_ok(const char *id) {
    const char *sl = id ? strchr(id, '/') : NULL;
    return sl && word_ok(id, (size_t)(sl - id), 39) && word_ok(sl + 1, strlen(sl + 1), 56);
}

static bool reserved(const char *s, size_t n) {   /* names Windows keeps for devices, whatever follows the first dot */
    static const char *const NAMES[] = { "con", "prn", "aux", "nul", "com", "lpt" };
    size_t k = 0;
    while (k < n && s[k] != '.') k++;
    for (size_t i = 0; i < sizeof NAMES / sizeof NAMES[0]; i++) {
        bool numbered = i >= 4;
        if (k != (numbered ? 4u : 3u)) continue;
        bool same = true;
        for (int c = 0; c < 3 && same; c++) same = (s[c] | 32) == NAMES[i][c];
        if (same && (!numbered || (s[3] >= '0' && s[3] <= '9'))) return true;
    }
    return false;
}

bool yc_plug_path_ok(const char *path) {
    size_t n = path ? strlen(path) : 0;
    if (!n || n > YC_PLUG_PATH_MAX || yc_utf8_trim(path, n) != n) return false;
    for (const char *p = path;; p++) {
        const char *seg = p;
        for (; *p && *p != '/'; p++)
            if ((unsigned char)*p < 32 || *p == 127 || strchr("\\:*?\"<>|", *p)) return false;
        size_t len = (size_t)(p - seg);
        if (!len || seg[0] == '.' || p[-1] == '.' || p[-1] == ' ' || reserved(seg, len)) return false;
        if (!*p) return true;
    }
}

bool yc_plug_name_ok(const char *s) {
    size_t n = s ? strlen(s) : 0;
    if (!n || n > YC_PLUG_NAME_MAX) return false;
    for (; *s; s++) if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '-' || *s == '_')) return false;
    return true;
}

static bool str_ok(yyjson_val *v, size_t max) {
    const char *s = yyjson_get_str(v);
    return s && yyjson_get_len(v) == strlen(s) && strlen(s) <= max;
}

static bool https_ok(yyjson_val *v) {
    const char *s = yyjson_get_str(v);
    if (!str_ok(v, YC_PLUG_TEXT_MAX) || strncmp(s, "https://", 8) || !s[8]) return false;
    for (; *s; s++) if ((unsigned char)*s <= 32 || *s == 127 || strchr("\"'<>\\`", *s)) return false;
    return true;
}

static bool tag_ok(const char *s) {   /* "en-US": letters, digits, "-" */
    size_t n = strlen(s);
    if (n < 2 || n > 15) return false;
    for (; *s; s++) if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '-')) return false;
    return true;
}

/* a line of text for a person: control characters as spaces, cut at the limit */
static yyjson_mut_val *line_of(yyjson_mut_doc *d, yyjson_val *v) {
    char out[YC_PLUG_TEXT_MAX + 1];
    yc_clean_line(out, sizeof out, yyjson_get_str(v), yyjson_get_len(v), YC_PLUG_TEXT_MAX);
    return yyjson_mut_strcpy(d, out);
}

/* a text, or one a language: always an object in what is kept ("en-US" the plain one's) */
static bool put_text(yyjson_mut_doc *d, yyjson_mut_val *o, const char *key, yyjson_val *v, bool needed) {
    yyjson_mut_val *t = yyjson_mut_obj(d), *k = yyjson_mut_strcpy(d, key);
    int got = 0;
    if (yyjson_is_str(v)) {
        if (yyjson_get_len(v)) { yyjson_mut_obj_add_val(d, t, "en-US", line_of(d, v)); got++; }
    } else if (yyjson_is_obj(v)) {
        yyjson_val *lang, *text;
        size_t i, n;
        yyjson_obj_foreach(v, i, n, lang, text) {
            if (got == 16) break;
            const char *tag = yyjson_get_str(lang);
            if (!yyjson_is_str(text) || !yyjson_get_len(text) || !tag_ok(tag)) continue;
            yyjson_mut_obj_add(t, yyjson_mut_strcpy(d, tag), line_of(d, text));
            got++;
        }
    }
    if (got) yyjson_mut_obj_add(o, k, t);
    return got || !needed;
}

/* ---- the description ---- */

void yc_plug_free(yc_plug *p) {
    for (int k = 0; k < YC_PLUG_KINDS; k++) for (int i = 0; i < p->nfiles[k]; i++) free(p->files[k][i]);
    for (int i = 0; i < p->nmcp; i++) yc_mcp_server_free(&p->mcp[i]);
    yc_mcp_server_free(&p->program);
    free(p->json);
    memset(p, 0, sizeof *p);
}

static bool platform_in(yyjson_val *list, const char *platform) {
    if (!yyjson_is_arr(list) || !yyjson_arr_size(list) || !platform) return true;
    yyjson_val *v;
    size_t i, n;
    yyjson_arr_foreach(list, i, n, v) if (yyjson_equals_str(v, platform)) return true;
    return false;
}

/* where a server's requests go: https, or this computer. No name before the host and no "\\": the host shown is the one asked */
static bool server_url_ok(const char *url) {
    const char *rest = !strncmp(url, "https://", 8) ? url + 8 : !strncmp(url, "http://", 7) ? url + 7 : NULL;
    if (!rest) return false;
    size_t host = strcspn(rest, "/?#"), name = strcspn(rest, ":/?#");
    if (!name || memchr(rest, '@', host) || strpbrk(url, "\\ \"'<>`")) return false;
    for (size_t i = 0; i < host; i++) if ((unsigned char)rest[i] <= 32 || (unsigned char)rest[i] >= 127) return false;
    return rest == url + 8 || (name == 9 && (!memcmp(rest, "127.0.0.1", 9) || !memcmp(rest, "localhost", 9)));
}

/* what a server is started with or asked at, as it is used, whatever else was written there */
static void keep_server(yyjson_mut_doc *d, yyjson_mut_val *o, const yc_mcp_server *s) {
    if (s->transport == YC_MCP_HTTP) yyjson_mut_obj_add_strcpy(d, o, "url", s->url);
    else yyjson_mut_obj_add_strcpy(d, o, "command", s->command);
    if (s->nargs) {
        yyjson_mut_val *a = yyjson_mut_obj_add_arr(d, o, "args");
        for (int k = 0; k < s->nargs; k++) yyjson_mut_arr_add_strcpy(d, a, s->args[k]);
    }
    const struct { const char *key; char *const *of; int n; const char *sep; } maps[] = { { "env", s->env, s->nenv, "=" }, { "headers", s->headers, s->nheaders, ": " } };
    for (int m = 0; m < 2; m++) {
        if (!maps[m].n) continue;
        yyjson_mut_val *mo = yyjson_mut_obj_add_obj(d, o, maps[m].key);
        for (int k = 0; k < maps[m].n; k++) {
            const char *at = strstr(maps[m].of[k], maps[m].sep);
            if (at) yyjson_mut_obj_add(mo, yyjson_mut_strncpy(d, maps[m].of[k], (size_t)(at - maps[m].of[k])), yyjson_mut_strcpy(d, at + strlen(maps[m].sep)));
        }
    }
}

static bool servers(yyjson_val *list, yc_plug *out, yyjson_mut_doc *d, yyjson_mut_val *kept) {
    yyjson_val *v;
    size_t i, n;
    if (list && (!yyjson_is_arr(list) || yyjson_arr_size(list) > YC_PLUG_SERVERS)) return false;
    yyjson_arr_foreach(list, i, n, v) {
        size_t len = 0;
        char *text = yyjson_is_obj(v) ? yyjson_val_write(v, 0, &len) : NULL;
        const char *why = NULL;
        yc_mcp_server *s = &out->mcp[out->nmcp];
        bool ok = text && yc_mcp_server_parse(text, len, s, &why);
        free(text);
        if (!ok) return false;
        out->nmcp++;
        if (yc_mcp_builtin_name(s->name)) return false;   /* RCode's own service's */
        s->enabled = true;
        s->from_claude = false;
        if (s->transport == YC_MCP_HTTP && !server_url_ok(s->url)) return false;
        for (int k = 0; k < out->nmcp - 1; k++) if (!strcmp(out->mcp[k].name, s->name)) return false;
        yyjson_mut_val *o = yyjson_mut_arr_add_obj(d, kept);   /* (only what is used, whatever else was written there) */
        yyjson_mut_obj_add_strcpy(d, o, "name", s->name);
        keep_server(d, o, s);
    }
    return true;
}

static const char *const USES[] = { "ai", "providers", "selection" };   /* YC_PLUG_USE_*, in order */

/* its own program: started as a server is (command, args, env), and what it asks for */
static bool program(yyjson_val *v, yc_plug *out, yyjson_mut_doc *d, yyjson_mut_val *k) {
    if (!yyjson_is_obj(v)) return false;
    yyjson_mut_doc *one = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *o = yyjson_mut_obj(one);
    yyjson_mut_doc_set_root(one, o);
    yyjson_mut_obj_add_str(one, o, "name", "program");   /* (read as any server is, which has a name) */
    static const char *const OF[] = { "command", "args", "env" };
    for (int i = 0; i < 3; i++) if (yyjson_obj_get(v, OF[i])) yyjson_mut_obj_add_val(one, o, OF[i], yyjson_val_mut_copy(one, yyjson_obj_get(v, OF[i])));
    size_t len = 0;
    char *text = yyjson_mut_write(one, 0, &len);
    yyjson_mut_doc_free(one);
    const char *why = NULL;
    bool ok = text && yc_mcp_server_parse(text, len, &out->program, &why) && out->program.command;
    free(text);
    if (!ok) return false;
    yyjson_mut_val *kept = yyjson_mut_obj_add_obj(d, k, "program"), *arr = NULL;
    keep_server(d, kept, &out->program);
    if ((out->background = yyjson_is_true(yyjson_obj_get(v, "background")))) yyjson_mut_obj_add_bool(d, kept, "background", true);
    yyjson_val *uses = yyjson_obj_get(v, "uses"), *u;
    size_t i, n;
    if (uses && !yyjson_is_arr(uses)) return false;
    yyjson_arr_foreach(uses, i, n, u) {
        unsigned bit = 0;
        for (int e = 0; e < 3; e++) if (yyjson_equals_str(u, USES[e])) bit = 1u << e;
        if (!bit) return false;   /* (something a newer RCode gives: said, not left out) */
        if (out->uses & bit) continue;
        out->uses |= bit;
        if (!arr) arr = yyjson_mut_obj_add_arr(d, kept, "uses");
        yyjson_mut_arr_add_strcpy(d, arr, yyjson_get_str(u));
    }
    return true;
}

/* the start of one command or panel: its id (once in a list), its name, its icon */
static yyjson_mut_val *item(yyjson_val *v, char (*ids)[YC_PLUG_NAME_MAX + 1], int *nids, yyjson_mut_doc *d, yyjson_mut_val *arr) {
    const char *id = yyjson_get_str(yyjson_obj_get(v, "id")), *icon = yyjson_get_str(yyjson_obj_get(v, "icon"));
    if (!yc_plug_name_ok(id)) return NULL;
    for (int i = 0; i < *nids; i++) if (!strcmp(ids[i], id)) return NULL;
    yyjson_mut_val *o = yyjson_mut_arr_add_obj(d, arr);
    yyjson_mut_obj_add_strcpy(d, o, "id", id);
    if (!put_text(d, o, "title", yyjson_obj_get(v, "title"), true)) return NULL;
    if (icon && word_ok(icon, strlen(icon), YC_PLUG_NAME_MAX)) yyjson_mut_obj_add_strcpy(d, o, "icon", icon);
    yc_snprintf(ids[(*nids)++], sizeof ids[0], "%s", id);
    return o;
}

static bool commands(yyjson_val *list, yc_plug *out, yyjson_mut_doc *d, yyjson_mut_val *kept) {
    if (!yyjson_is_arr(list) || yyjson_arr_size(list) > YC_PLUG_COMMANDS) return false;
    yyjson_mut_val *arr = yyjson_mut_arr(d);
    yyjson_val *v;
    size_t i, n;
    yyjson_arr_foreach(list, i, n, v) {
        yyjson_mut_val *o = item(v, out->commands, &out->ncommands, d, arr);
        if (!o) return false;
        static const char *const WHERE[] = { "menu", "composer", "selection" };   /* only where it says; the command list unless it says not */
        for (int k = 0; k < 3; k++) if (yyjson_is_true(yyjson_obj_get(v, WHERE[k]))) yyjson_mut_obj_add_bool(d, o, WHERE[k], true);
        if (yyjson_is_false(yyjson_obj_get(v, "palette"))) yyjson_mut_obj_add_bool(d, o, "palette", false);
    }
    if (out->ncommands) yyjson_mut_obj_add_val(d, kept, "commands", arr);
    return true;
}

static bool panels(yyjson_val *list, yc_plug *out, yyjson_mut_doc *d, yyjson_mut_val *kept) {
    if (!yyjson_is_arr(list) || yyjson_arr_size(list) > YC_PLUG_PANELS) return false;
    yyjson_mut_val *arr = yyjson_mut_arr(d);
    yyjson_val *v;
    size_t i, n;
    yyjson_arr_foreach(list, i, n, v) {
        yyjson_val *place = yyjson_obj_get(v, "place");
        yyjson_mut_val *o = item(v, out->panels, &out->npanels, d, arr);
        bool settings = yyjson_equals_str(place, "settings");
        if (!o || (place && !settings && !yyjson_equals_str(place, "tab"))) return false;
        yyjson_mut_obj_add_str(d, o, "place", settings ? "settings" : "tab");
    }
    if (out->npanels) yyjson_mut_obj_add_val(d, kept, "panels", arr);
    return true;
}

static bool refuse(const char **why, char at[80], const char *id, const char *what) {
    *why = id;
    yc_snprintf(at, 80, "%s", what);
    return false;
}

static bool parse(yyjson_val *o, const char *platform, yc_plug *out, yyjson_mut_doc *d, const char **why, char at[80]) {
    const char *BAD = "core-plugin-bad-field";
    if (!yyjson_is_obj(o)) return refuse(why, at, "core-plugin-bad-json", "");
    if (yyjson_get_int(yyjson_obj_get(o, "schema")) != 1) return refuse(why, at, "core-plugin-newer", "");   /* made for an RCode after this one */
    const char *id = yyjson_get_str(yyjson_obj_get(o, "id")), *version = yyjson_get_str(yyjson_obj_get(o, "version"));
    yyjson_val *rcode = yyjson_obj_get(o, "rcode"), *has = yyjson_obj_get(o, "contributes"), *v;
    yc_version ver;
    if (!yc_plug_id_ok(id)) return refuse(why, at, BAD, "id");
    yc_snprintf(out->id, sizeof out->id, "%s", id);
    if (!version || !yc_version_parse(version, strlen(version), &ver) || strchr(version, '+')) return refuse(why, at, BAD, "version");
    yc_snprintf(out->version, sizeof out->version, "%s", version);
    if (rcode && (!yyjson_is_str(rcode) || !yc_version_parse(yyjson_get_str(rcode), yyjson_get_len(rcode), &ver))) return refuse(why, at, BAD, "rcode");
    if (rcode) yc_snprintf(out->rcode, sizeof out->rcode, "%s", yyjson_get_str(rcode));
    if (!platform_in(yyjson_obj_get(o, "platforms"), platform)) return refuse(why, at, "core-plugin-platform", "");

    yyjson_mut_val *k = yyjson_mut_obj(d), *kept = yyjson_mut_obj(d);
    yyjson_mut_doc_set_root(d, k);
    yyjson_mut_obj_add_int(d, k, "schema", 1);
    yyjson_mut_obj_add_strcpy(d, k, "id", out->id);
    yyjson_mut_obj_add_strcpy(d, k, "version", out->version);
    if (out->rcode[0]) yyjson_mut_obj_add_strcpy(d, k, "rcode", out->rcode);
    if (!put_text(d, k, "name", yyjson_obj_get(o, "name"), true)) return refuse(why, at, BAD, "name");
    put_text(d, k, "description", yyjson_obj_get(o, "description"), false);
    static const char *const PLAIN[] = { "author", "license" };
    for (int i = 0; i < 2; i++) if (yyjson_is_str(v = yyjson_obj_get(o, PLAIN[i]))) yyjson_mut_obj_add_val(d, k, PLAIN[i], line_of(d, v));
    if ((v = yyjson_obj_get(o, "homepage"))) {
        if (!https_ok(v)) return refuse(why, at, BAD, "homepage");
        yyjson_mut_obj_add_strcpy(d, k, "homepage", yyjson_get_str(v));
    }
    int things = 0;
    for (int kind = 0; kind < YC_PLUG_KINDS; kind++) {
        yyjson_val *list = yyjson_obj_get(has, YC_PLUG_KIND_KEYS[kind]);
        if (!list) continue;
        if (!yyjson_is_arr(list) || yyjson_arr_size(list) > YC_PLUG_ITEMS) return refuse(why, at, BAD, YC_PLUG_KIND_KEYS[kind]);
        yyjson_mut_val *arr = yyjson_mut_arr(d);
        size_t i, n;
        yyjson_arr_foreach(list, i, n, v) {
            const char *p = yyjson_get_str(v);
            size_t len = p ? strlen(p) : 0;
            if (!str_ok(v, YC_PLUG_PATH_MAX) || !yc_plug_path_ok(p) || (kind != YC_PLUG_SKILL && (len < 6 || strcmp(p + len - 5, ".json")))) return refuse(why, at, BAD, YC_PLUG_KIND_KEYS[kind]);
            for (int e = 0; e < out->nfiles[kind]; e++) if (!strcmp(out->files[kind][e], p)) return refuse(why, at, BAD, YC_PLUG_KIND_KEYS[kind]);
            out->files[kind][out->nfiles[kind]++] = yc_strdup(p);
            yyjson_mut_arr_add_strcpy(d, arr, p);
            things++;
        }
        if (yyjson_mut_arr_size(arr)) yyjson_mut_obj_add_val(d, kept, YC_PLUG_KIND_KEYS[kind], arr);
    }
    yyjson_mut_val *mcp = yyjson_mut_arr(d);
    if (!servers(yyjson_obj_get(has, "mcpServers"), out, d, mcp)) return refuse(why, at, BAD, "mcpServers");
    if (out->nmcp) yyjson_mut_obj_add_val(d, kept, "mcpServers", mcp);
    if ((v = yyjson_obj_get(has, "commands")) && !commands(v, out, d, kept)) return refuse(why, at, BAD, "commands");
    if ((v = yyjson_obj_get(has, "panels")) && !panels(v, out, d, kept)) return refuse(why, at, BAD, "panels");
    if ((v = yyjson_obj_get(o, "program")) ? !program(v, out, d, k) : out->ncommands || out->npanels) return refuse(why, at, BAD, "program");
    if (!things && !out->nmcp && !v) return refuse(why, at, "core-plugin-empty", "");
    yyjson_mut_obj_add_val(d, k, "contributes", kept);
    out->json = yyjson_mut_write(d, 0, NULL);
    if (!out->json) return refuse(why, at, "core-plugin-bad-json", "");
    return true;
}

bool yc_plug_parse(const char *json, size_t n, const char *platform, yc_plug *out, const char **why, char at[80]) {
    memset(out, 0, sizeof *out);
    at[0] = 0;
    if (n > YC_PLUG_FILE_MAX) return refuse(why, at, "core-plugin-bad-json", "");
    yyjson_doc *d = n ? yyjson_read_opts((char *)json, n, YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS | YYJSON_READ_ALLOW_BOM, NULL, NULL) : NULL;
    yyjson_mut_doc *kept = yyjson_mut_doc_new(NULL);
    if (!kept) abort();
    bool ok = parse(yyjson_doc_get_root(d), platform, out, kept, why, at);
    yyjson_mut_doc_free(kept);
    yyjson_doc_free(d);
    return ok;
}

/* ---- what it can do ---- */

static void host_of(const char *url, char *out, size_t cap) {   /* (server_url_ok passed it: no name before it) */
    const char *p = strstr(url, "://");
    p = p ? p + 3 : url;
    yc_clean_line(out, cap, p, strcspn(p, "/?#"), cap - 1);
}

/* A word of a command line as it is shown: in quotes when it would not read as one, "${pluginDir}" as ".", and the
 * characters that turn text around or do not show as "?" (what is read must be what runs) */
static void put_word(yc_buf *b, const char *w) {
    bool quoted = !*w || strpbrk(w, " \t\r\n\"'");
    if (quoted) yc_buf_puts(b, "\"");
    for (const unsigned char *p = (const unsigned char *)w; *p; p++) {
        if (!strncmp((const char *)p, "${pluginDir}", 12)) { yc_buf_puts(b, "."); p += 11; }
        else if (*p < 32 || *p == 127) yc_buf_puts(b, " ");
        else if (p[0] == 0xE2 && ((p[1] == 0x80 && ((p[2] >= 0x8B && p[2] <= 0x8F) || (p[2] >= 0xA8 && p[2] <= 0xAE))) || (p[1] == 0x81 && p[2] >= 0xA0 && p[2] <= 0xAF))) {
            yc_buf_puts(b, "?");
            p += 2;
        } else {
            if (quoted && (*p == '"' || *p == '\\')) yc_buf_puts(b, "\\");
            yc_buf_append(b, (const char *)p, 1);
        }
    }
    if (quoted) yc_buf_puts(b, "\"");
}

/* (the whole of it, the settings it is started with too: what the person agrees to is what runs) */
static void put_run(yc_buf *b, const yc_mcp_server *s) {
    yc_buf_puts(b, "run\t");
    for (int k = 0; k < s->nenv; k++) { put_word(b, s->env[k]); yc_buf_puts(b, " "); }
    put_word(b, s->command);
    for (int k = 0; k < s->nargs; k++) { yc_buf_puts(b, " "); put_word(b, s->args[k]); }
    yc_buf_puts(b, "\n");
}

char *yc_plug_rights(const yc_plug *p, int scripts) {
    yc_buf b = { 0 };
    char line[700];
    for (int i = 0; i < p->nfiles[YC_PLUG_SKILL]; i++) {
        yc_snprintf(line, sizeof line, "skill\t%s\n", yc_basename(p->files[YC_PLUG_SKILL][i]));
        yc_buf_puts(&b, line);
    }
    if (scripts) { yc_snprintf(line, sizeof line, "script\t%d\n", scripts); yc_buf_puts(&b, line); }
    for (int i = 0; i < p->nmcp; i++) {
        const yc_mcp_server *s = &p->mcp[i];
        if (s->transport == YC_MCP_HTTP) {
            char host[300];
            host_of(s->url, host, sizeof host);
            yc_buf_puts(&b, "net\t"); yc_buf_puts(&b, host); yc_buf_puts(&b, "\n");
            continue;
        }
        put_run(&b, s);
    }
    if (p->program.command) put_run(&b, &p->program);
    if (p->background) yc_buf_puts(&b, "background\t1\n");
    for (int i = 0; i < 3; i++) if (p->uses & (1u << i)) { yc_buf_puts(&b, "uses\t"); yc_buf_puts(&b, USES[i]); yc_buf_puts(&b, "\n"); }
    char *s = b.len ? yc_buf_take(&b) : yc_strdup("");
    yc_buf_free(&b);
    return s;
}

bool yc_plug_rights_grew(const char *agreed, const char *now) {
    for (const char *p = now ? now : ""; *p;) {
        size_t n = strcspn(p, "\n");
        bool had = !n || !strncmp(p, "script\t", 7);
        if (n && !had) {
            for (const char *q = agreed ? agreed : ""; *q && !had;) {
                size_t m = strcspn(q, "\n");
                had = m == n && !memcmp(p, q, n);
                q += m + (q[m] == '\n');
            }
        } else if (n) {   /* scripts: any where there were none (their number changes with every version) */
            had = agreed && (!strncmp(agreed, "script\t", 7) || strstr(agreed, "\nscript\t"));
        }
        if (!had) return true;
        p += n + (p[n] == '\n');
    }
    return false;
}

/* ---- the marketplace ---- */

bool yc_plug_signed_split(const char *text, size_t n, size_t *nsig) {
    size_t at = 0;
    for (int line = 0; line < 4; line++) {
        const char *nl = at < n ? memchr(text + at, '\n', n - at) : NULL;
        if (!nl || nl - (text + at) > 512) return false;
        at = (size_t)(nl - text) + 1;
    }
    *nsig = at;
    return at < n;
}

static bool hex64(const char *s) {
    size_t n = s ? strlen(s) : 0;
    return n == 64 && strspn(s, "0123456789abcdef") == 64;
}

static bool right_ok(const char *s) {   /* "skill \t name": a word, then something, all of it to be shown */
    size_t n = strspn(s, "abcdefghijklmnopqrstuvwxyz");
    if (!n || s[n] != '\t' || !s[n + 1]) return false;
    for (s += n + 1; *s; s++) if ((unsigned char)*s < 32 || *s == 127) return false;
    return true;
}

static bool offer(yyjson_val *o, const char *platform, const char *rcode, yc_plug_offer *x, yyjson_mut_doc *d, yyjson_mut_val *arr) {
    const char *id = yyjson_get_str(yyjson_obj_get(o, "id")), *version = yyjson_get_str(yyjson_obj_get(o, "version"));
    const char *sha = yyjson_get_str(yyjson_obj_get(o, "sha256")), *needs = yyjson_get_str(yyjson_obj_get(o, "rcode"));
    yyjson_val *url = yyjson_obj_get(o, "url"), *v;
    int64_t size = yyjson_get_sint(yyjson_obj_get(o, "size"));
    yc_version ver;
    if (!yc_plug_id_ok(id) || !version || !yc_version_parse(version, strlen(version), &ver) || !hex64(sha) || !https_ok(url) || size <= 0) return false;
    if (needs && !yc_version_parse(needs, strlen(needs), &ver)) return false;
    yyjson_mut_val *k = yyjson_mut_obj(d);
    if (!put_text(d, k, "name", yyjson_obj_get(o, "name"), true)) return false;
    put_text(d, k, "description", yyjson_obj_get(o, "description"), false);
    memset(x, 0, sizeof *x);
    yc_snprintf(x->id, sizeof x->id, "%s", id);
    yc_snprintf(x->version, sizeof x->version, "%s", version);
    yc_snprintf(x->sha256, sizeof x->sha256, "%s", sha);
    x->size = size;
    x->fits = platform_in(yyjson_obj_get(o, "platforms"), platform) && (!needs || yc_version_cmp_text(rcode, needs) >= 0);
    yyjson_mut_obj_add_strcpy(d, k, "id", x->id);
    yyjson_mut_obj_add_strcpy(d, k, "version", x->version);
    static const char *const LINES[] = { "author", "license", "updated" };
    for (int i = 0; i < 3; i++) if (yyjson_is_str(v = yyjson_obj_get(o, LINES[i]))) yyjson_mut_obj_add_val(d, k, LINES[i], line_of(d, v));
    if (needs) yyjson_mut_obj_add_strcpy(d, k, "rcode", needs);
    if (https_ok(v = yyjson_obj_get(o, "homepage"))) yyjson_mut_obj_add_strcpy(d, k, "homepage", yyjson_get_str(v));
    yyjson_mut_obj_add_int(d, k, "size", size);
    yyjson_mut_obj_add_bool(d, k, "fits", x->fits);
    yyjson_mut_obj_add_bool(d, k, "official", yyjson_is_true(yyjson_obj_get(o, "official")));
    size_t i, n;
    yyjson_val *has = yyjson_obj_get(o, "has"), *key;   /* {"themes": ["Nord"], ...}: names, for the page */
    yyjson_mut_val *names = yyjson_mut_obj(d);
    if (yyjson_is_obj(has)) yyjson_obj_foreach(has, i, n, key, v) {
        const char *kind = yyjson_get_str(key);
        bool titled = !strcmp(kind, "commands") || !strcmp(kind, "panels"), known = titled || !strcmp(kind, "mcpServers");
        for (int e = 0; e < YC_PLUG_KINDS && !known; e++) known = !strcmp(kind, YC_PLUG_KIND_KEYS[e]);
        if (!known || !yyjson_is_arr(v) || yyjson_mut_obj_get(names, kind)) continue;
        yyjson_mut_val *list = yyjson_mut_arr(d);
        yyjson_val *nm;
        size_t e, m;
        yyjson_arr_foreach(v, e, m, nm) {
            if (yyjson_mut_arr_size(list) == (titled ? YC_PLUG_COMMANDS : YC_PLUG_ITEMS)) break;
            if (titled) {   /* as a description has them, a name a language */
                yyjson_mut_val *one = yyjson_mut_obj(d);
                if (put_text(d, one, "title", nm, true)) yyjson_mut_arr_append(list, one);
            } else if (yyjson_is_str(nm)) yyjson_mut_arr_append(list, line_of(d, nm));
        }
        yyjson_mut_obj_add(names, yyjson_mut_strcpy(d, kind), list);
    }
    yyjson_mut_obj_add_val(d, k, "has", names);
    yyjson_mut_val *colors = yyjson_mut_arr(d);
    yyjson_arr_foreach(yyjson_obj_get(o, "colors"), i, n, v) {
        const char *c = yyjson_get_str(v);
        if (c && strlen(c) == 7 && c[0] == '#' && strspn(c + 1, "0123456789abcdefABCDEF") == 6 && yyjson_mut_arr_size(colors) < 3) yyjson_mut_arr_add_strcpy(d, colors, c);
    }
    if (yyjson_mut_arr_size(colors) == 3) yyjson_mut_obj_add_val(d, k, "colors", colors);
    yc_buf rights = { 0 };
    yyjson_arr_foreach(yyjson_obj_get(o, "rights"), i, n, v) {
        const char *s = yyjson_get_str(v);
        if (!s || !right_ok(s) || rights.len > 8192) continue;
        yc_buf_puts(&rights, s);
        yc_buf_puts(&rights, "\n");
    }
    x->rights = rights.len ? yc_buf_take(&rights) : yc_strdup("");
    yc_buf_free(&rights);
    x->url = yc_strdup(yyjson_get_str(url));
    yyjson_mut_obj_add_strcpy(d, k, "rights", x->rights);
    yyjson_mut_arr_append(arr, k);
    return true;
}

bool yc_plug_index_parse(const char *json, size_t n, const char *platform, const char *rcode, yc_plug_index *out) {
    memset(out, 0, sizeof *out);
    yyjson_doc *d = n && n <= YC_PLUG_INDEX_MAX ? yyjson_read(json, n, 0) : NULL;
    yyjson_val *root = yyjson_doc_get_root(d), *list = yyjson_obj_get(root, "plugins"), *o;
    if (!yyjson_is_arr(list) || yyjson_get_int(yyjson_obj_get(root, "schema")) != 1) { yyjson_doc_free(d); return false; }
    out->serial = yyjson_get_sint(yyjson_obj_get(root, "serial"));
    size_t cap = yyjson_arr_size(list), i, max;
    if (cap > YC_PLUG_OFFERS) cap = YC_PLUG_OFFERS;
    out->offers = calloc(cap ? cap : 1, sizeof *out->offers);
    yyjson_mut_doc *md = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *arr = yyjson_mut_arr(md);
    if (!out->offers || !md) abort();
    yyjson_mut_doc_set_root(md, arr);
    yyjson_arr_foreach(list, i, max, o) {
        if ((size_t)out->n == cap) break;
        const char *id = yyjson_get_str(yyjson_obj_get(o, "id"));
        if (!id || yc_plug_offer_of(out, id)) continue;   /* (each once: the first) */
        if (offer(o, platform, rcode, &out->offers[out->n], md, arr)) out->n++;
    }
    out->json = yyjson_mut_write(md, 0, NULL);
    if (!out->json) out->json = yc_strdup("[]");
    yyjson_mut_doc_free(md);
    yyjson_doc_free(d);
    return true;
}

void yc_plug_index_free(yc_plug_index *x) {
    for (int i = 0; i < x->n; i++) { free(x->offers[i].url); free(x->offers[i].rights); }
    free(x->offers);
    free(x->json);
    memset(x, 0, sizeof *x);
}

const yc_plug_offer *yc_plug_offer_of(const yc_plug_index *x, const char *id) {
    for (int i = 0; id && i < x->n; i++) if (!strcmp(x->offers[i].id, id)) return &x->offers[i];
    return NULL;
}

/* ---- GitHub ---- */

static bool part(const char **p, char *out, size_t cap, const char *extra) {   /* a name of letters, digits, "-", "_", "." */
    size_t n = 0;
    const char *s = *p;
    while (s[n] && s[n] != '/' && s[n] != '?' && s[n] != '#') {
        char c = s[n];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || strchr("-_.", c) || strchr(extra, c))) return false;
        n++;
    }
    if (!n || n >= cap || s[0] == '-' || s[0] == '.') return false;
    memcpy(out, s, n);
    out[n] = 0;
    *p = s + n;
    return true;
}

bool yc_plug_github(const char *text, char *url, size_t nurl, char *ref, size_t nref, char *sub, size_t nsub) {
    ref[0] = sub[0] = 0;
    if (!text) return false;
    while (*text == ' ') text++;
    if (!strncmp(text, "https://", 8)) text += 8;
    if (!strncmp(text, "www.", 4)) text += 4;
    if (strncmp(text, "github.com/", 11)) return false;
    const char *p = text + 11;
    char owner[64], repo[128], word[16];
    if (!part(&p, owner, sizeof owner, "") || *p++ != '/' || !part(&p, repo, sizeof repo, "")) return false;
    size_t rl = strlen(repo);
    if (rl > 4 && !strcmp(repo + rl - 4, ".git")) repo[rl - 4] = 0;
    if (*p == '/' && p[1]) {
        p++;
        if (!part(&p, word, sizeof word, "") || strcmp(word, "tree") || *p++ != '/' || !part(&p, ref, nref, "+")) return false;   /* (a branch with "/" in it: the folder's own page says no better) */
        if (*p == '/' && p[1]) {
            size_t n = strcspn(++p, "?#");
            while (n && p[n - 1] == '/') n--;
            if (n >= nsub) return false;
            memcpy(sub, p, n);
            sub[n] = 0;
            if (!yc_plug_path_ok(sub)) return false;
        }
    }
    yc_snprintf(url, nurl, "https://github.com/%s/%s.git", owner, repo);
    return true;
}
