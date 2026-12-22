/* A repository's pull requests and issues in a tab of the panel (TAB_FORGE): the list, searched on GitHub, and one of
 * them: its conversation, checks and changes, a comment written here, a merge. The data are RK_FORGE's records
 * (proto/forge.h; core/git/forge.c asks gh), decoded once per version; what is changed goes as CMD_FORGE and the core
 * computes the data again.
 *
 * The tab's path is the page shown ("pr#12"), NULL the list, so it is back after a start. Only what is in view is built:
 * the lists and the patch by row, a page's comments by their heights measured when last built. */
#include "ui/ui_internal.h"
#include "ui/res.h"
#include "proto/forge.h"
#include "proto/link.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <yyjson.h>

#define ROW 46.0f
#define CHECK_ROW 32.0f
#define PATCH_ROW 18.0f
#define PATCH_LINES 40000      /* a patch's lines indexed; past it not shown */
#define PATCH_FILES 1000
#define VIEWS 8                /* folders whose place in the list is remembered; past it the one used longest ago is forgotten */
#define DRAFTS 16              /* comments being written; past it the one touched longest ago goes */
#define DRAFTS_BYTES (128u << 10)   /* of them kept across a restart (they are in the once-a-second session JSON); one past it is not */
#define POLL_CHECKS 30.0       /* seconds between looks at a page whose checks are running, */
#define POLL_MERGE 5.0         /* or that GitHub is still working out */
#define FAR 600.0f             /* comments this far out of view are built too */

enum { PART_TALK, PART_CHECKS, PART_DIFF };

/* ---- the data, decoded ---- */

typedef struct { int tag; const char *f[YC_FORGE_FIELDS]; } rec;   /* f into the resource's own copy */
typedef struct {
    rec *r;
    int n;
    int *line, nlines, *file, nfiles;   /* a patch: each line's start, the lines its files begin at */
} decoded;

static void *decode(const ui_res *r) {
    decoded *d = calloc(1, sizeof *d);
    if (!d) abort();
    const char *p = r->blob, *end = r->blob + r->n;
    if (r->key.path && !strncmp(r->key.path, "diff#", 5)) {
        int cap = 0;
        for (const char *s = p; s && s < end && d->nlines < PATCH_LINES;) {
            if (d->nlines + 1 >= cap) {
                cap = cap ? cap * 2 : 512;
                d->line = realloc(d->line, sizeof *d->line * (size_t)(cap + 1));
                if (!d->line) abort();
            }
            if (!strncmp(s, "diff --git ", 11) && d->nfiles < PATCH_FILES) {
                if (!d->file) d->file = malloc(sizeof *d->file * PATCH_FILES);
                if (!d->file) abort();
                d->file[d->nfiles++] = d->nlines;
            }
            d->line[d->nlines++] = (int)(s - p);
            const char *nl = memchr(s, '\n', (size_t)(end - s));
            s = nl ? nl + 1 : end;
        }
        if (d->line) d->line[d->nlines] = d->nlines < PATCH_LINES ? (int)r->n : d->line[d->nlines - 1];
        return d;
    }
    const char *f[YC_FORGE_FIELDS];
    for (const char *s = p; yc_forge_next(&s, end, f);) d->n++;
    d->r = d->n ? malloc(sizeof *d->r * (size_t)d->n) : NULL;
    if (d->n && !d->r) abort();
    for (int i = 0; i < d->n; i++) d->r[i].tag = yc_forge_next(&p, end, d->r[i].f);
    return d;
}

static void decoded_free(void *u) {
    decoded *d = u;
    if (!d) return;
    free(d->r);
    free(d->line);
    free(d->file);
    free(d);
}

void ui_forge_init(void) { ui_res_kind_set(RK_FORGE, &(ui_res_kind){ .decode = decode, .free_data = decoded_free }); }

static const rec *find(const decoded *d, int tag) {
    for (int i = 0; d && i < d->n; i++) if (d->r[i].tag == tag) return &d->r[i];
    return NULL;
}
static int num(const rec *r, int field) { return r ? atoi(r->f[field]) : 0; }
static int cut_of(const decoded *d, char tag) {   /* how many of tag were left out */
    for (int i = 0; d && i < d->n; i++) if (d->r[i].tag == FR_CUT && d->r[i].f[0][0] == tag) return atoi(d->r[i].f[1]);
    return 0;
}

/* ---- where each folder's tab is ---- */

typedef struct {
    int64_t root;
    int kind, closed;                       /* the list: 0 pull requests, 1 issues; 0 open, 1 closed */
    char typed[YC_FORGE_QUERY + 1], query[YC_FORGE_QUERY + 1];
    char page[24];                          /* the page the rest is of */
    int part;
    double polled;
    bool merging;                           /* the merge dialog is open */
    int method;                             /* its choice, an index among the allowed ones; -1 not chosen yet */
    char oid[72];                           /* the commit the dialog was opened on */
    double used;
} view;
static view V[VIEWS];

static view *view_of(int64_t root) {
    view *old = &V[0];
    for (int i = 0; i < VIEWS; i++) {
        if (V[i].root == root) { V[i].used = yc_now(); return &V[i]; }
        if (V[i].used < old->used) old = &V[i];
    }
    memset(old, 0, sizeof *old);
    old->root = root;
    old->used = yc_now();
    return old;
}

/* ---- what is being written, and what was asked for ---- */

typedef struct { int64_t root; char page[24]; char *text; int seq; double used; } draft;   /* text YC_FORGE_COMMENT + 1 bytes; seq: being sent */
static draft D[DRAFTS];
static struct { int64_t root; char page[24]; int seq; } merge_asked;
static int last_seq;

static draft *draft_of(int64_t root, const char *page) {
    draft *old = &D[0];
    for (int i = 0; i < DRAFTS; i++) {
        if (D[i].text && D[i].root == root && !strcmp(D[i].page, page)) { D[i].used = yc_now(); return &D[i]; }
        /* a free or empty one first, then the one touched longest ago; one being sent waits for its answer */
        bool was = old->text && old->text[0], is = D[i].text && D[i].text[0];
        if (old->seq || (!D[i].seq && ((was && !is) || (was == is && D[i].used < old->used)))) old = &D[i];
    }
    if (!old->text) old->text = malloc(YC_FORGE_COMMENT + 1);
    if (!old->text) abort();
    old->text[0] = 0;
    old->root = root;
    old->seq = 0;
    old->used = yc_now();
    yc_snprintf(old->page, sizeof old->page, "%s", page);
    return old;
}

static int send(int64_t root, int op, int number, int how, const char *text) {
    yc_msg *m = yc_msg_new(CMD_FORGE);
    m->thread = root;
    m->i1 = op;
    m->i2 = number;
    m->i3 = how;
    m->seq = ++last_seq;
    m->s1 = yc_strdup(text);
    yc_core_send(m);
    return last_seq;
}

/* EV_GIT_DONE of a CMD_FORGE: said in a toast; a comment that went through leaves its box, one that did not stays in it */
void ui_forge_done(const yc_msg *m) {
    yc_replace(&M.toast_text, m->s1);
    M.toast_tone = m->i1 ? 1 : 2;
    for (int i = 0; i < DRAFTS; i++)
        if (D[i].seq && D[i].seq == m->seq) { D[i].seq = 0; if (m->i1) D[i].text[0] = 0; }
    if (merge_asked.seq == m->seq) merge_asked.seq = 0;
}

/* the core went (another one answers now): nothing sent to it will be answered */
void ui_forge_reset(void) {
    for (int i = 0; i < DRAFTS; i++) D[i].seq = 0;
    merge_asked.seq = 0;
}

/* the comments not sent yet, in the window's saved state by their folder ("forge_drafts"), as the diff notes are */
void ui_forge_save(void *doc, void *obj) {
    yyjson_mut_doc *d = doc;
    yyjson_mut_val *arr = NULL;
    size_t bytes = 0;
    for (int i = 0; i < DRAFTS; i++) {
        const char *path = D[i].text && D[i].text[0] ? model_root_path(D[i].root) : NULL;
        size_t size = path ? strlen(D[i].text) : 0;
        if (!path || bytes + size > DRAFTS_BYTES) continue;
        bytes += size;
        if (!arr) yyjson_mut_obj_add_val(d, obj, "forge_drafts", arr = yyjson_mut_arr(d));
        yyjson_mut_val *o = yyjson_mut_obj(d);
        yyjson_mut_obj_add_strcpy(d, o, "path", path);
        yyjson_mut_obj_add_strcpy(d, o, "page", D[i].page);
        yyjson_mut_obj_add_strcpy(d, o, "text", D[i].text);
        yyjson_mut_arr_append(arr, o);
    }
}
void ui_forge_load(void *val) {
    size_t i, max;
    yyjson_val *o;
    yyjson_arr_foreach((yyjson_val *)val, i, max, o) {
        int64_t root = model_root_by_path(yyjson_get_str(yyjson_obj_get(o, "path")));
        const char *page = yyjson_get_str(yyjson_obj_get(o, "page")), *text = yyjson_get_str(yyjson_obj_get(o, "text"));
        if (!root || !text || !*text || !page || strlen(page) >= sizeof D[0].page || !yc_forge_item(page, NULL, NULL) || i >= DRAFTS) continue;
        draft *f = draft_of(root, page);
        if (!f->text[0]) yc_snprintf(f->text, YC_FORGE_COMMENT + 1, "%s", text);
    }
}

/* ---- small parts ---- */

/* a link of GitHub's, or one somebody wrote in a comment: the web and mail only */
static void open_url(cui_ctx *ui, const char *url) {
    if (url && (!strncmp(url, "https://", 8) || !strncmp(url, "http://", 7) || !strncmp(url, "mailto:", 7))) ui_open_link(ui, 0, NULL, 0, true, url);
}

static void turn_to(view *v, const char *page) {
    v->merging = false;
    v->part = PART_TALK;
    yc_snprintf(v->page, sizeof v->page, "%s", page ? page : "");
}
static void go(ui_tab *tab, view *v, const char *page) {
    turn_to(v, page);
    yc_replace(&tab->path, page);
}

static const char *state_text(char s) {
    return s == 'd' ? TR(forge_state_draft) : s == 'm' ? TR(forge_state_merged) : s == 'c' ? TR(forge_state_closed) : TR(forge_state_open);
}
static int state_tone(char s, bool pr) {
    return s == 'o' ? KIT_TONE_ADDED : s == 'm' || (s == 'c' && !pr) ? KIT_TONE_ACCENT : s == 'c' ? KIT_TONE_DELETED : KIT_TONE_DIM;
}
static const char *review_text(char r) {
    return r == 'a' ? TR(forge_approved) : r == 'x' ? TR(forge_changes_asked) : r == 'r' ? TR(forge_review_needed) : "";
}
static yc_color tone_color(int tone) {
    const yc_palette *p = ui_pal();
    return tone == KIT_TONE_ADDED ? p->git[YC_GIT_ADDED] : tone == KIT_TONE_DELETED ? p->git[YC_GIT_DELETED] : tone == KIT_TONE_ACCENT ? p->accent
         : tone == KIT_TONE_WARNING ? p->warning : tone == KIT_TONE_ERROR ? p->error : p->text_dim;
}

/* why nothing is there, and "try again"; what was there before, with the reason above it, when there is some */
static bool trouble(cui_ctx *ui, const ui_res *r) {
    if (r->state != RS_ERROR) return false;
    char why[600], line[700];
    const char *s = yc_tr_core(r->error, why, sizeof why);
    if (r->blob) {
        TRF(line, sizeof line, forge_stale, TS("why", s));
        cui_row(ui, .width = CUI_FILL, .pad_x = 14, .pad_y = 4, .gap = 8, .align = CUI_ALIGN_CENTER) {
            kit_text(ui, line, .small = true, .tone = KIT_TONE_WARNING, .fill = true);
            if (kit_link(ui, "stale-retry", TR(forge_retry))) ui_res_refresh(r->key);
        }
        return false;
    }
    kit_empty(ui, TR(forge_failed), CUI_ICON_CIRCLE_ALERT, s, NULL);
    cui_row(ui, .width = CUI_FILL, .justify = CUI_JUSTIFY_CENTER) {
        if (r->retrying) kit_shimmer(ui, TR(forge_retrying));
        else if (kit_button(ui, "retry", TR(forge_retry), KIT_BUTTON_PRIMARY, !r->refreshing)) ui_res_refresh(r->key);
    }
    return true;
}

/* ---- the list ---- */

typedef struct { char title[300], meta[300], when[24], checks[64]; char state; int checks_tone; bool pr, hovered; } row_paint;

static void clipped(cui_ctx *ui, cui_font f, float size, float x, float right, cui_rect line, const char *s, yc_color c, yc_color under) {
    float w = cui_measure_text(ui, f, size, s, -1).width;
    if (right <= x) return;
    cui_push_clip(ui, (cui_rect){ x, line.y, right - x, line.h });
    cui_draw_text(ui, f, size, (cui_vec2){ x, ui_text_top(ui, f, size, line.y, line.h) }, ui_c(c), s, -1);
    cui_pop_clip(ui);
    if (w > right - x) kit_paint_fade_edge(ui, line, right, 20, under);
}

static void paint_state(cui_ctx *ui, float cx, float cy, char state, bool pr) {
    cui_color c = ui_c(tone_color(state_tone(state, pr)));
    if (pr) { ui_icon_branch(ui, cx, cy, c); return; }
    cui_draw_rect_border(ui, (cui_rect){ cx - 6, cy - 6, 12, 12 }, CUI_CORNERS(6), (cui_color){ 0 }, c, 1.3f);   /* an issue: a ring, its dot, a tick when closed */
    if (state == 'c') ui_icon_check(ui, cx, cy, 6, c);
    else cui_draw_circle(ui, (cui_vec2){ cx, cy }, 2, c);
}

static void paint_row(cui_ctx *ui, cui_rect r, void *user) {
    const row_paint *x = user;
    const yc_palette *p = ui_pal();
    kit_row_band(ui, r, false, false, x->hovered);
    yc_color under = x->hovered ? kit_item_color(false, false, true) : p->editor_bg;
    cui_rect top = { r.x, r.y + 5, r.w, 19 }, low = { r.x, r.y + 24, r.w, 17 };
    float left = r.x + 38, right = r.x + r.w - 16;
    paint_state(ui, r.x + 23, top.y + top.h / 2, x->state, x->pr);
    float ww = cui_measure_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, x->when, -1).width;
    cui_draw_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, (cui_vec2){ right - ww, ui_text_top(ui, CUI_FONT_BODY, UI_FONT_SMALL, top.y, top.h) }, ui_c(p->text_dim), x->when, -1);
    clipped(ui, CUI_FONT_BODY, UI_FONT, left, right - ww - 10, top, x->title, p->text, under);
    float cw = x->checks[0] ? cui_measure_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, x->checks, -1).width : 0;
    if (cw > 0)
        cui_draw_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, (cui_vec2){ right - cw, ui_text_top(ui, CUI_FONT_BODY, UI_FONT_SMALL, low.y, low.h) },
                      ui_c(tone_color(x->checks_tone)), x->checks, -1);
    clipped(ui, CUI_FONT_BODY, UI_FONT_SMALL, left, right - (cw > 0 ? cw + 10 : 0), low, x->meta, p->text_dim, under);
}

/* the checks in a few words: what failed, else what is running, else that they passed ("" none) */
static int checks_text(const rec *r, char *out, size_t cap) {
    int bad = num(r, FR_FAILED), wait = num(r, FR_WAITING);
    out[0] = 0;
    if (bad) { TRF(out, cap, forge_checks_bad, TN("n", bad)); return KIT_TONE_ERROR; }
    if (wait) { TRF(out, cap, forge_checks_wait, TN("n", wait)); return KIT_TONE_WARNING; }
    if (num(r, FR_PASSED)) yc_snprintf(out, cap, "%s", TR(forge_check_passed));
    return KIT_TONE_ADDED;
}

static int test_rows, test_built, test_notes, test_checks, test_lines;   /* self test: as of the last frame */
static bool test_can_merge;

static void list(cui_ctx *ui, ui_tab *tab, view *v) {
    const char *kinds[2] = { TR(forge_prs), TR(forge_issues) }, *states[2] = { TR(forge_open), TR(forge_closed) };
    char path[YC_FORGE_QUERY + 24];
    yc_snprintf(path, sizeof path, "%s\t%s\t%s", v->kind ? "issue" : "pr", v->closed ? "closed" : "open", v->query);
    yc_rkey key = { RK_FORGE, tab->root, 0, path };
    const ui_res *r = ui_res_use(key, YC_PRIO_VISIBLE);
    cui_column(ui, .width = CUI_FILL, .pad_x = 12, .pad_top = 10, .pad_bottom = 6, .gap = 8) {
        cui_row(ui, .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_CENTER, .wrap = true) {
            kit_segmented_in(ui, "forge-kind", kinds, 2, &v->kind, 230);
            kit_segmented_in(ui, "forge-state", states, 2, &v->closed, 180);
            if (r->refreshing) kit_loader(ui, KIT_LOADER_ORBIT, 14);
            else if (ui_icon_button(ui, "forge-refresh", ICON_REFRESH, UI_BUTTON, TR(common_refresh))) ui_res_refresh(key);
        }
        int f = kit_search_field(ui, "forge-find", v->typed, sizeof v->typed, TR(forge_search), false, NULL);
        if ((f & CUI_SUBMITTED) || ((f & CUI_CHANGED) && !v->typed[0])) {   /* (GitHub's search: asked for, not at every key) */
            for (char *c = v->typed; *c; c++) if (*c == '\t' || *c == '\n' || *c == '\r') *c = ' ';
            yc_snprintf(v->query, sizeof v->query, "%s", v->typed);
        }
    }
    if (trouble(ui, r)) return;
    if (!r->blob) { cui_box(ui, .width = CUI_FILL, .pad_x = 4) { kit_skeleton(ui, "forge-wait", 8, ROW, 16, KIT_AT_ONCE(r->loading_since)); } return; }
    const decoded *d = r->data;
    int n = 0;
    while (d && n < d->n && d->r[n].tag == FR_ROW) n++;
    bool more = find(d, FR_MORE) != NULL;
    test_rows = n;
    if (!n) {
        char why[YC_FORGE_QUERY + 120];
        if (v->query[0]) TRF(why, sizeof why, forge_none_found, TS("words", v->query));
        else yc_snprintf(why, sizeof why, "%s", v->closed ? TR(forge_none_closed) : TR(forge_none_open));
        kit_empty(ui, v->kind ? TR(forge_none_issues) : TR(forge_none_prs), CUI_ICON_INBOX, why, NULL);
        return;
    }
    if (more) cui_box(ui, .width = CUI_FILL, .pad_x = 14, .pad_bottom = 4) { kit_text(ui, TRS(forge_more, TN("n", YC_FORGE_LIST)), .small = true, .tone = KIT_TONE_DIM, .fill = true); }
    int64_t now = (int64_t)yc_now();
    int first = 0, last = 0;
    char lid[32];
    yc_snprintf(lid, sizeof lid, "forge-list-%d%d", v->kind, v->closed);   /* (each its own place) */
    cui_virtual_list(ui, lid, n, ROW, CUI_FILL, &first, &last) {
        for (int i = first; i < last; i++) {
            const rec *x = &d->r[i];
            cui_push_id_int(ui, num(x, FR_NUMBER));
            row_paint rp;
            memset(&rp, 0, sizeof rp);
            rp.pr = !v->kind;
            rp.state = x->f[FR_STATE][0];
            yc_snprintf(rp.title, sizeof rp.title, "%s", x->f[FR_TITLE]);
            const char *review = rp.pr && rp.state != 'm' && rp.state != 'c' ? review_text(x->f[FR_REVIEW][0]) : "";
            yc_snprintf(rp.meta, sizeof rp.meta, "#%s \xc2\xb7 %s%s%s%s%s", x->f[FR_NUMBER], x->f[FR_AUTHOR], rp.state == 'd' ? " \xc2\xb7 " : "",
                        rp.state == 'd' ? TR(forge_state_draft) : "", *review ? " \xc2\xb7 " : "", review);
            ui_ago(atoll(x->f[FR_UPDATED]), now, rp.when, sizeof rp.when);
            if (rp.state == 'o' || rp.state == 'd') rp.checks_tone = checks_text(x, rp.checks, sizeof rp.checks);
            rp.hovered = ui_hovering(ui, "row");
            if (ui_painted(ui, "row", CUI_FILL, CUI_PX(ROW), paint_row, &rp, sizeof rp).clicked) {
                char page[24];
                yc_snprintf(page, sizeof page, "%s#%s", v->kind ? "issue" : "pr", x->f[FR_NUMBER]);
                go(tab, v, page);
            }
            cui_pop_id(ui);
        }
    }
}

/* ---- a page: its conversation ---- */

/* the heights of the comments when last built, the description's first: a page's, at one width */
static struct { int64_t root; char page[24]; float w, h[YC_FORGE_NOTES + 1]; } TALL;

static void markdown(cui_ctx *ui, const char *text) {
    cui_selectable(ui, "sel") {
        cui_markdown_result m = cui_markdown(ui, "md", text, .size = UI_MESSAGE_FONT, .code_size = UI_CODE_FONT, .color = ui_c(ui_pal()->text), .html = true,
                                             .code_block = ui_markdown_code);
        if (m.link) open_url(ui, m.link);
    }
}

static void note(cui_ctx *ui, const rec *x, int64_t now) {
    char kind = x->f[FN_KIND][0], when[24];
    ui_ago(atoll(x->f[FN_AT]), now, when, sizeof when);
    const char *what = kind == 'a' ? TR(forge_approved) : kind == 'x' ? TR(forge_changes_asked) : kind == 'r' ? TR(forge_reviewed) : kind == 'd' ? TR(forge_dismissed) : NULL;
    cui_column(ui, .width = CUI_FILL, .pad = 12, .gap = 6, .radius = UI_RADIUS_CARD - 6, .border = 1, .border_color = ui_c(ui_pal()->separator)) {
        cui_row(ui, .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_CENTER) {
            kit_text(ui, x->f[FN_AUTHOR], .medium = true, .nowrap = true);
            if (what) kit_text(ui, what, .small = true, .nowrap = true, .tone = kind == 'a' ? KIT_TONE_ADDED : kind == 'x' ? KIT_TONE_ERROR : KIT_TONE_MUTED);
            kit_text(ui, when, .small = true, .nowrap = true, .tone = KIT_TONE_DIM);
        }
        if (x->f[FN_TEXT][0]) markdown(ui, x->f[FN_TEXT]);
        else if (kind == 'r' || kind == 'x') kit_text(ui, TR(forge_review_lines), .small = true, .tone = KIT_TONE_DIM, .fill = true);
    }
}

/* can it be merged, in words; false: not (or not yet) */
static bool merge_state(const rec *h, char *out, size_t cap, int *tone) {
    char m = h->f[FR_MERGE][0];
    const char *base = h->f[FR_BASE_REF];
    *tone = KIT_TONE_WARNING;
    if (h->f[FR_STATE][0] == 'd') yc_snprintf(out, cap, "%s", TR(forge_is_draft));
    else if (m == 'n') { *tone = KIT_TONE_ERROR; TRF(out, cap, forge_conflict, TS("base", base)); }
    else if (m == 'b') yc_snprintf(out, cap, "%s", TR(forge_blocked));
    else if (m == 'u') TRF(out, cap, forge_behind, TS("base", base));
    else if (m == '?') { *tone = KIT_TONE_DIM; yc_snprintf(out, cap, "%s", TR(forge_deciding)); }
    else if (m == 'y') {
        bool bad = num(h, FR_FAILED) > 0;   /* (checks the repository does not ask for) */
        *tone = bad ? KIT_TONE_WARNING : KIT_TONE_ADDED;
        yc_snprintf(out, cap, "%s", bad ? TR(forge_can_bad) : TR(forge_can));
        return true;
    }
    else out[0] = 0;
    return false;
}

static void labels(cui_ctx *ui, const char *s) {
    if (!*s) return;
    cui_row(ui, .width = CUI_FILL, .gap = 6, .wrap = true) {
        for (int k = 0; *s; k++) {
            const char *end = strchr(s, '\x1f');
            size_t n = end ? (size_t)(end - s) : strlen(s);
            char name[80];
            yc_snprintf(name, sizeof name, "%.*s", n > 7 ? (int)(n - 7) : 0, n > 7 ? s + 7 : "");
            unsigned rgb = (unsigned)strtoul(s, NULL, 16);
            cui_push_id_int(ui, k);
            cui_row(ui, .pad_x = 8, .pad_y = 2, .gap = 5, .align = CUI_ALIGN_CENTER, .radius = 9, .bg = ui_c(ui_pal()->hover)) {
                cui_box(ui, .width = CUI_PX(8), .height = CUI_PX(8), .radius = 4, .bg = CUI_RGB(rgb)) {}
                kit_text(ui, name, .small = true, .nowrap = true, .tone = KIT_TONE_MUTED);
            }
            cui_pop_id(ui);
            s += n + (end ? 1 : 0);
        }
    }
}

static void talk(cui_ctx *ui, ui_tab *tab, const decoded *d, const rec *h, bool pr) {
    int64_t now = (int64_t)yc_now();
    char id[40];
    yc_snprintf(id, sizeof id, "talk-%s", tab->path);
    cui_scroll_info si = cui_scroll_get(ui, id);
    if (TALL.root != tab->root || strcmp(TALL.page, tab->path) || fabsf(TALL.w - si.view_w) > 1) {
        memset(&TALL, 0, sizeof TALL);
        TALL.root = tab->root;
        yc_snprintf(TALL.page, sizeof TALL.page, "%s", tab->path);
        TALL.w = si.view_w;
    }
    int notes = 0, built = 0;
    cui_scroll(ui, .id = id, .width = CUI_FILL, .height = CUI_FILL) {
        cui_column(ui, .width = CUI_FILL, .pad = 14, .gap = 10) {
            cui_column(ui, .id = "head", .width = CUI_FILL, .gap = 8) {
                char line[700], when[24];
                cui_selectable(ui, "title") { kit_text(ui, h->f[FR_TITLE], .size = UI_FONT + 4, .medium = true, .fill = true, .anywhere = true); }
                cui_row(ui, .width = CUI_FILL, .gap = 8, .wrap = true, .align = CUI_ALIGN_CENTER) {
                    char st = h->f[FR_STATE][0];
                    kit_text(ui, state_text(st), .small = true, .medium = true, .nowrap = true, .tone = state_tone(st, pr));
                    ui_ago(atoll(h->f[FR_CREATED]), now, when, sizeof when);
                    TRF(line, sizeof line, forge_by, TS("who", h->f[FR_AUTHOR]));
                    kit_text(ui, line, .small = true, .nowrap = true, .tone = KIT_TONE_MUTED);
                    kit_text(ui, when, .small = true, .nowrap = true, .tone = KIT_TONE_DIM);
                }
                if (pr) {
                    TRF(line, sizeof line, forge_branches, TS("head", h->f[FR_HEAD_REF]), TS("base", h->f[FR_BASE_REF]));
                    kit_text(ui, line, .small = true, .mono = true, .fill = true, .anywhere = true, .tone = KIT_TONE_MUTED);
                    TRF(line, sizeof line, forge_size, TN("files", num(h, FR_CHANGED)), TN("added", num(h, FR_ADDED)), TN("removed", num(h, FR_REMOVED)));
                    kit_text(ui, line, .small = true, .fill = true, .tone = KIT_TONE_DIM);
                    int tone;
                    merge_state(h, line, sizeof line, &tone);
                    if (line[0]) kit_text(ui, line, .small = true, .fill = true, .tone = tone);
                }
                labels(ui, h->f[FR_LABELS]);
                kit_separator(ui);
            }
            float y = 14 + cui_get_rect(ui, cui_make_id(ui, "head")).h + 10;
            int left_out = cut_of(d, FR_NOTE);
            for (int i = 0; i < d->n; i++) {
                const rec *x = &d->r[i];
                if (x->tag != FR_BODY && x->tag != FR_NOTE) continue;
                if (x->tag == FR_NOTE && !notes && left_out) {
                    if (kit_link(ui, "older", TRS(forge_cut_notes, TN("n", left_out)))) open_url(ui, h->f[FR_URL]);
                    y += 34;
                }
                int k = x->tag == FR_BODY ? 0 : ++notes;
                if (k > YC_FORGE_NOTES) break;
                const char *text = x->f[x->tag == FR_BODY ? 0 : FN_TEXT];
                float tall = TALL.h[k];
                if (tall <= 0) {   /* not built yet: about as many lines as its text has */
                    float per = si.view_w > 200 ? si.view_w / 7 : 60;
                    tall = 50 + ((float)strlen(text) / per + 1) * 20;
                }
                cui_push_id_int(ui, k);
                if (si.view_h > 0 && (y + tall < si.y - FAR || y > si.y + si.view_h + FAR)) cui_box(ui, .width = CUI_FILL, .height = CUI_PX(tall)) {}
                else {
                    cui_id at = cui_make_id(ui, "note");
                    cui_column(ui, .id = "note", .width = CUI_FILL) {
                        if (k) note(ui, x, now);
                        else if (*text) markdown(ui, text);
                        else kit_text(ui, TR(forge_no_body), .tone = KIT_TONE_DIM, .fill = true);
                    }
                    float was = cui_get_rect(ui, at).h;
                    if (was > 0) TALL.h[k] = tall = was;
                    built++;
                }
                cui_pop_id(ui);
                y += tall + 10;
            }
        }
    }
    test_notes = notes;
    test_built = built;
}

/* the comment being written, under the conversation: always in view */
static void comment_box(cui_ctx *ui, ui_tab *tab, bool pr, int number) {
    draft *dr = draft_of(tab->root, tab->path);
    static bool focused;
    kit_separator(ui);
    cui_column(ui, .width = CUI_FILL, .pad_x = 14, .pad_y = 8, .gap = 6) {
        int f = kit_textarea(ui, "forge-comment", dr->text, YC_FORGE_COMMENT + 1, .placeholder = TR(forge_comment_hint), .height = 52, .framed = true, .disabled = dr->seq != 0);
        if (f & CUI_FOCUSED) focused = true;
        if (f & CUI_BLURRED) focused = false;
        bool some = dr->text[strspn(dr->text, " \t\r\n")] != 0;
        bool enter = focused && some && !dr->seq && ui_key(ui, UI_K_COMMIT);
        cui_row(ui, .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_CENTER) {
            cui_box(ui, .width = CUI_FILL) {}
            if (dr->seq) kit_loader(ui, KIT_LOADER_ORBIT, 12);
            if (kit_button(ui, "forge-send", TR(forge_comment), KIT_BUTTON_TINTED, some && !dr->seq) || enter)
                dr->seq = send(tab->root, YC_FORGE_OP_COMMENT, number, pr, dr->text);
        }
    }
}

/* ---- a page: its checks ---- */

typedef struct { char name[300], right[64]; char state; bool hovered, link; } check_paint;

static void paint_check(cui_ctx *ui, cui_rect r, void *user) {
    const check_paint *c = user;
    const yc_palette *p = ui_pal();
    if (c->link) kit_row_band(ui, r, false, false, c->hovered);
    int tone = c->state == 'f' ? KIT_TONE_ERROR : c->state == 'w' ? KIT_TONE_WARNING : c->state == 'p' ? KIT_TONE_ADDED : KIT_TONE_DIM;
    cui_color ink = ui_c(tone_color(tone));
    float cx = r.x + 23, cy = r.y + r.h / 2, right = r.x + r.w - 16;
    if (c->state == 'f') ui_icon_close(ui, cx, cy, 8, ink);
    else if (c->state == 'p') ui_icon_check(ui, cx, cy, 9, ink);
    else cui_draw_circle(ui, (cui_vec2){ cx, cy }, 3.5f, ink);
    float w = cui_measure_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, c->right, -1).width;
    cui_draw_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, (cui_vec2){ right - w, ui_text_top(ui, CUI_FONT_BODY, UI_FONT_SMALL, r.y, r.h) }, ink, c->right, -1);
    clipped(ui, CUI_FONT_BODY, UI_FONT, r.x + 38, right - w - 10, r, c->name, p->text, c->link && c->hovered ? kit_item_color(false, false, true) : p->editor_bg);
}

static void checks(cui_ctx *ui, const decoded *d, const rec *h) {
    int from = 0, n = 0, left_out = cut_of(d, FR_CHECK);
    while (from < d->n && d->r[from].tag != FR_CHECK) from++;
    while (from + n < d->n && d->r[from + n].tag == FR_CHECK) n++;
    test_checks = n;
    if (!n) { kit_empty(ui, TR(forge_no_checks), CUI_ICON_LIST_CHECKS, NULL, NULL); return; }
    cui_row(ui, .width = CUI_FILL, .pad_x = 14, .pad_y = 8, .gap = 12, .wrap = true) {
        int by[4] = { num(h, FR_FAILED), num(h, FR_WAITING), num(h, FR_PASSED), 0 };
        for (int i = from; i < from + n; i++) by[3] += d->r[i].f[FK_STATE][0] == 's';
        if (by[0]) kit_text(ui, TRS(forge_n_failed, TN("n", by[0])), .small = true, .nowrap = true, .tone = KIT_TONE_ERROR);
        if (by[1]) kit_text(ui, TRS(forge_n_waiting, TN("n", by[1])), .small = true, .nowrap = true, .tone = KIT_TONE_WARNING);
        if (by[2]) kit_text(ui, TRS(forge_n_passed, TN("n", by[2])), .small = true, .nowrap = true, .tone = KIT_TONE_ADDED);
        if (by[3]) kit_text(ui, TRS(forge_n_skipped, TN("n", by[3])), .small = true, .nowrap = true, .tone = KIT_TONE_DIM);
        if (left_out && kit_link(ui, "more-checks", TRS(forge_cut_checks, TN("n", left_out)))) open_url(ui, h->f[FR_URL]);
    }
    int first = 0, last = 0;
    cui_virtual_list(ui, "forge-checks", n, CHECK_ROW, CUI_FILL, &first, &last) {
        for (int i = first; i < last; i++) {
            const rec *x = &d->r[from + i];
            char s = x->f[FK_STATE][0];
            check_paint cp;
            memset(&cp, 0, sizeof cp);
            cui_push_id_int(ui, i);
            yc_snprintf(cp.name, sizeof cp.name, "%s", x->f[FK_NAME]);
            yc_snprintf(cp.right, sizeof cp.right, "%s", s == 'f' ? TR(forge_check_failed) : s == 'w' ? TR(forge_check_waiting) : s == 'p' ? TR(forge_check_ok) : TR(forge_check_skipped));
            cp.state = s;
            cp.link = x->f[FK_URL][0] != 0;
            cp.hovered = cp.link && ui_hovering(ui, "check");
            if (ui_painted(ui, "check", CUI_FILL, CUI_PX(CHECK_ROW), paint_check, &cp, sizeof cp).clicked && cp.link) open_url(ui, x->f[FK_URL]);
            cui_pop_id(ui);
        }
    }
}

/* ---- a page: its changes ---- */

/* a patch's line in its color (history.c's too) */
void ui_patch_line(cui_ctx *ui, const char *s, int len) {
    while (len > 0 && (s[len - 1] == '\n' || s[len - 1] == '\r')) len--;
    char text[400];
    yc_snprintf(text, sizeof text, "%.*s", len < 399 ? len : 399, s);
    int tone = text[0] == '+' && strncmp(text, "+++", 3) ? KIT_TONE_ADDED : text[0] == '-' && strncmp(text, "---", 3) ? KIT_TONE_DELETED
             : !strncmp(text, "@@", 2) ? KIT_TONE_ACCENT : !strncmp(text, "diff ", 5) || !strncmp(text, "commit ", 7) ? KIT_TONE_TEXT : KIT_TONE_MUTED;
    cui_box(ui, .width = CUI_FILL, .height = CUI_PX(PATCH_ROW)) { kit_text(ui, text, .small = true, .mono = true, .nowrap = true, .tone = tone); }
}

static void changes(cui_ctx *ui, ui_tab *tab, int number) {
    char path[24], id[40], where[32];
    yc_snprintf(path, sizeof path, "diff#%d", number);
    yc_snprintf(id, sizeof id, "patch-%d", number);
    const ui_res *r = ui_res_use((yc_rkey){ RK_FORGE, tab->root, 0, path }, YC_PRIO_VISIBLE);
    if (trouble(ui, r)) return;
    if (!r->blob) { kit_skeleton_box(ui, "patch-wait", CUI_FILL, CUI_FILL, KIT_SKELETON_CODE, PATCH_ROW, KIT_AT_ONCE(r->loading_since)); return; }
    const decoded *d = r->data;
    test_lines = d ? d->nlines : 0;
    if (!d || !d->nlines) { kit_empty(ui, TR(forge_no_diff), CUI_ICON_FILE_TEXT, NULL, NULL); return; }
    if (d->nfiles) {   /* the file at the top of the view, and the ones beside it */
        int top = (int)((cui_scroll_get(ui, id).target_y + 1) / PATCH_ROW), at = 0;
        while (at + 1 < d->nfiles && d->file[at + 1] <= top) at++;
        const char *s = r->blob + d->line[d->file[at]] + 11;   /* "diff --git a/<path> b/<path>" */
        int len = d->line[d->file[at] + 1] - d->line[d->file[at]] - 11;
        while (len > 0 && (s[len - 1] == '\n' || s[len - 1] == '\r')) len--;
        char name[1100];
        int half = (len - 1) / 2;   /* (the two paths are the same length, unless it was renamed: then both are shown) */
        bool same = len > 5 && s[half] == ' ' && !strncmp(s, "a/", 2) && !strncmp(s + half + 1, "b/", 2) && half - 2 == len - half - 3 && !memcmp(s + 2, s + half + 3, (size_t)(half - 2));
        yc_snprintf(name, sizeof name, "%.*s", same ? half - 2 : len > 0 ? len : 0, same ? s + 2 : s);
        cui_row(ui, .width = CUI_FILL, .height = CUI_PX(32), .pad_left = 14, .pad_right = 8, .gap = 4, .align = CUI_ALIGN_CENTER) {
            cui_box(ui, .id = "patch-file", .width = CUI_FILL, .clip = true) {
                char shown[600];
                float room = cui_get_rect(ui, cui_make_id(ui, "patch-file")).w;
                ui_fit_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, name, room > 0 ? room : 300, true, shown, sizeof shown);
                kit_text(ui, shown, .small = true, .tone = KIT_TONE_MUTED, .nowrap = true);
            }
            TRF(where, sizeof where, forge_file_n, TN("n", at + 1), TN("all", d->nfiles));
            kit_text(ui, where, .small = true, .tone = KIT_TONE_DIM, .nowrap = true);
            if (kit_icon_button_on(ui, CUI_ICON_CHEVRON_UP, TR(forge_file_prev), at > 0 || top > d->file[at]))
                cui_scroll_to(ui, id, (float)d->file[top > d->file[at] ? at : at - 1] * PATCH_ROW);
            if (kit_icon_button_on(ui, CUI_ICON_CHEVRON_DOWN, TR(forge_file_next), at + 1 < d->nfiles)) cui_scroll_to(ui, id, (float)d->file[at + 1] * PATCH_ROW);
        }
        kit_separator(ui);
    }
    if (r->n >= YC_FORGE_PATCH - 4 || d->nlines == PATCH_LINES)
        cui_box(ui, .width = CUI_FILL, .pad_x = 14, .pad_y = 4) { kit_text(ui, TR(forge_diff_cut), .small = true, .tone = KIT_TONE_WARNING, .fill = true); }
    int first = 0, last = 0;
    cui_box(ui, .width = CUI_FILL, .height = CUI_FILL, .pad_left = 14) {
        cui_virtual_list(ui, id, d->nlines, PATCH_ROW, CUI_FILL, &first, &last) {
            for (int i = first; i < last; i++) ui_patch_line(ui, r->blob + d->line[i], d->line[i + 1] - d->line[i]);
        }
    }
}

/* ---- the merge ---- */

static void merge_dialog(cui_ctx *ui, ui_tab *tab, view *v, const rec *h, const rec *repo) {
    static const char *const all = "msr";
    const char *names[3], *allowed = repo->f[FR_REPO_METHODS];
    int number = num(h, FR_NUMBER), n = 0;
    char how[3];
    for (int i = 0; i < 3; i++) if (strchr(allowed, all[i])) {
        how[n] = all[i];
        names[n++] = i == 0 ? TR(forge_method_merge) : i == 1 ? TR(forge_method_squash) : TR(forge_method_rebase);
    }
    if (!n) { v->merging = false; return; }
    if (v->method < 0) { v->method = 0; for (int i = 0; i < n; i++) if (how[i] == repo->f[FR_REPO_DEFAULT][0]) v->method = i; }
    if (v->method >= n) v->method = 0;
    char title[80], into[700];
    TRF(title, sizeof title, forge_merge_title, TN("n", number));
    TRF(into, sizeof into, forge_merge_into, TS("head", h->f[FR_HEAD_REF]), TS("base", h->f[FR_BASE_REF]));
    int bad = num(h, FR_FAILED), wait = num(h, FR_WAITING);
    bool asked = h->f[FR_REVIEW][0] == 'x';
    kit_dialog(ui, title, &v->merging, .width = 480, .description = into) {
        kit_text(ui, h->f[FR_TITLE], .medium = true, .fill = true, .anywhere = true);
        if (n > 1) kit_segmented_in(ui, "forge-method", names, n, &v->method, 440);
        else kit_text(ui, names[0], .small = true, .tone = KIT_TONE_MUTED);
        if (bad) kit_text(ui, TRS(forge_merge_failing, TN("n", bad)), .tone = KIT_TONE_ERROR, .fill = true);
        if (wait) kit_text(ui, TRS(forge_merge_waiting, TN("n", wait)), .tone = KIT_TONE_WARNING, .fill = true);
        if (asked) kit_text(ui, TR(forge_merge_changes), .tone = KIT_TONE_WARNING, .fill = true);
        kit_dialog_footer(ui) {
            if (kit_button(ui, "cancel", TR(common_cancel), KIT_BUTTON_GHOST, true)) v->merging = false;
            bool doubt = bad || wait || asked;
            if (kit_button(ui, "merge", doubt ? TR(forge_merge_anyway) : TR(forge_merge_now), doubt ? KIT_BUTTON_DANGER : KIT_BUTTON_PRIMARY, true)) {
                merge_asked.root = tab->root;
                yc_snprintf(merge_asked.page, sizeof merge_asked.page, "%s", tab->path);
                merge_asked.seq = send(tab->root, YC_FORGE_OP_MERGE, number, how[v->method], v->oid);
                v->merging = false;
            }
        }
    }
}

/* ---- a page ---- */

static void page(cui_ctx *ui, ui_tab *tab, view *v, bool pr, int number) {
    yc_rkey key = { RK_FORGE, tab->root, 0, tab->path };
    const ui_res *r = ui_res_use(key, YC_PRIO_VISIBLE);
    const ui_res *rr = pr ? ui_res_use((yc_rkey){ RK_FORGE, tab->root, 0, "repo" }, YC_PRIO_VISIBLE) : NULL;
    const decoded *d = r->data;
    const rec *h = find(d, FR_HEAD), *repo = rr ? find(rr->data, FR_REPO) : NULL;
    char title[80], said[700];
    if (pr) TRF(title, sizeof title, forge_pr_n, TN("n", number)); else TRF(title, sizeof title, forge_issue_n, TN("n", number));
    bool sending = merge_asked.seq && merge_asked.root == tab->root && !strcmp(merge_asked.page, tab->path);
    int tone;
    const char *role = repo ? repo->f[FR_REPO_ROLE] : "";
    bool may = !strcmp(role, "WRITE") || !strcmp(role, "MAINTAIN") || !strcmp(role, "ADMIN");
    bool open = h && (h->f[FR_STATE][0] == 'o' || h->f[FR_STATE][0] == 'd');
    bool can = h && open && merge_state(h, said, sizeof said, &tone) && !sending && h->f[FR_OID][0];
    test_can_merge = can && may;
    bool back = false;
    cui_row(ui, .width = CUI_FILL, .height = CUI_PX(40), .pad_left = 8, .pad_right = 8, .gap = 6, .align = CUI_ALIGN_CENTER) {
        if (ui_icon_button(ui, "forge-back", ICON_BACK, UI_BUTTON, TR(forge_back))) back = true;
        kit_text(ui, title, .medium = true, .nowrap = true);
        cui_box(ui, .width = CUI_FILL, .clip = true) { if (h && v->part != PART_TALK) kit_text(ui, h->f[FR_TITLE], .tone = KIT_TONE_MUTED, .nowrap = true); }
        if (sending) kit_loader(ui, KIT_LOADER_ORBIT, 14);
        if (pr && open && may && kit_button_ex(ui, "forge-merge", TR(forge_merge), KIT_BUTTON_PRIMARY, can, can ? NULL : said)) {
            v->merging = true;
            v->method = -1;
            yc_snprintf(v->oid, sizeof v->oid, "%s", h->f[FR_OID]);
        }
        if (h && kit_icon_button(ui, CUI_ICON_EXTERNAL_LINK, TR(forge_on_github))) open_url(ui, h->f[FR_URL]);
        if (r->refreshing) kit_loader(ui, KIT_LOADER_ORBIT, 14);
        else if (ui_icon_button(ui, "forge-refresh", ICON_REFRESH, UI_BUTTON, TR(common_refresh))) {
            ui_res_refresh(key);
            char diff[24];
            yc_snprintf(diff, sizeof diff, "diff#%d", number);
            if (pr) ui_res_refresh((yc_rkey){ RK_FORGE, tab->root, 0, diff });
        }
    }
    kit_separator(ui);
    if (back) { go(tab, v, NULL); return; }
    if (trouble(ui, r)) return;
    if (!h) { cui_box(ui, .width = CUI_FILL, .height = CUI_FILL, .pad = 14) { kit_skeleton_box(ui, "page-wait", CUI_FILL, CUI_FILL, KIT_SKELETON_TEXT, 20, KIT_AT_ONCE(r->loading_since)); } return; }
    if (pr) {
        const char *parts[3] = { TR(forge_talk), TR(forge_checks), TR(forge_diff) };
        char bad[64];
        int t = checks_text(h, bad, sizeof bad);
        if (bad[0] && t != KIT_TONE_ADDED) parts[1] = bad;
        cui_box(ui, .width = CUI_FILL, .pad_x = 14, .pad_y = 8) { kit_segmented_in(ui, "forge-part", parts, 3, &v->part, 420); }
        kit_separator(ui);
        double every = h->f[FR_MERGE][0] == '?' ? POLL_MERGE : num(h, FR_WAITING) ? POLL_CHECKS : 0, now = yc_now();   /* GitHub does not call: looked at again while something moves */
        if (every > 0 && open && cui_window_focused(ui)) {
            if (v->polled < now - 2 * every) v->polled = now;   /* (just come here: it was asked for now) */
            if (now - v->polled >= every && !r->refreshing) { v->polled = now; ui_res_refresh(key); }
            cui_request_wakeup(ui, (float)(every - (now - v->polled)) + 0.05f);
        }
    }
    float seen = 1;   /* a part switched to fades in */
    for (int i = 0; pr && i < 3; i++) {
        char id[24];
        yc_snprintf(id, sizeof id, "forge-part-%d", i);
        float k = kit_ease_progress(ui, id, v->part == i);
        if (i == v->part) seen = k;
    }
    cui_column(ui, .width = CUI_FILL, .height = CUI_FILL, .clip = true, .opacity = 0.35f + 0.65f * seen) {
        if (!pr || v->part == PART_TALK) { talk(ui, tab, d, h, pr); comment_box(ui, tab, pr, number); }
        else if (v->part == PART_CHECKS) checks(ui, d, h);
        else changes(ui, tab, number);
    }
    if (v->merging && can && repo && !strcmp(v->oid, h->f[FR_OID])) merge_dialog(ui, tab, v, h, repo);
    else v->merging = false;   /* (new commits came, or it was merged meanwhile: what the dialog said is not so any more) */
}

void ui_forge_tab(cui_ctx *ui) {
    ui_tab *tab = ui_tab_active();
    if (!tab) return;
    test_rows = test_built = test_notes = test_checks = test_lines = 0;
    test_can_merge = false;
    view *v = view_of(tab->root);
    bool pr = false;
    int number = 0;
    if (tab->path && !yc_forge_item(tab->path, &pr, &number)) yc_replace(&tab->path, NULL);
    if (strcmp(v->page, tab->path ? tab->path : "")) turn_to(v, tab->path);   /* (restored, or gone to from elsewhere) */
    float seen = kit_ease_progress(ui, "forge-page", tab->path != NULL);   /* the list and a page change places: the new one fades in */
    cui_push_id_int(ui, (int)tab->root);
    cui_column(ui, .width = CUI_FILL, .height = CUI_FILL, .clip = true, .bg = ui_c(ui_pal()->editor_bg), .opacity = 0.35f + 0.65f * (tab->path ? seen : 1 - seen)) {
        if (tab->path) page(ui, tab, v, pr, number); else list(ui, tab, v);
    }
    cui_pop_id(ui);
}

void ui_forge_title(const ui_tab *t, char *out, size_t cap) {
    bool pr;
    int n;
    if (!t->path || !yc_forge_item(t->path, &pr, &n)) yc_snprintf(out, cap, "%s", TR(forge_title));
    else if (pr) TRF(out, cap, forge_pr_n, TN("n", n));
    else TRF(out, cap, forge_issue_n, TN("n", n));
}

/* self test: what the tab showed last frame; its controls used as a person would */
void ui_forge_test(int *rows, int *notes, int *built, int *checks_, int *lines, bool *can_merge) {
    *rows = test_rows; *notes = test_notes; *built = test_built; *checks_ = test_checks; *lines = test_lines; *can_merge = test_can_merge;
}
void ui_forge_test_go(int64_t root, const char *page) { ui_tab *t = ui_tab_active(); if (t && t->kind == TAB_FORGE && t->root == root) go(t, view_of(root), page); }
void ui_forge_test_part(int64_t root, int part) { view_of(root)->part = part; }
void ui_forge_test_list(int64_t root, int kind, int closed, const char *query) {
    view *v = view_of(root);
    v->kind = kind;
    v->closed = closed;
    yc_snprintf(v->typed, sizeof v->typed, "%s", query);
    yc_snprintf(v->query, sizeof v->query, "%s", query);
}
void ui_forge_test_comment(int64_t root, const char *page, const char *text, bool send_it) {
    draft *d = draft_of(root, page);
    bool pr;
    int n;
    yc_snprintf(d->text, YC_FORGE_COMMENT + 1, "%s", text);
    if (send_it && yc_forge_item(page, &pr, &n)) d->seq = send(root, YC_FORGE_OP_COMMENT, n, pr, d->text);
}
const char *ui_forge_test_draft(int64_t root, const char *page) { return draft_of(root, page)->text; }
void ui_forge_test_merge(int64_t root, bool dialog_only, const char *oid, int number, int how) {
    view *v = view_of(root);
    if (dialog_only) { v->merging = true; v->method = -1; yc_snprintf(v->oid, sizeof v->oid, "%s", oid); }
    else { v->merging = false; merge_asked.root = root; yc_snprintf(merge_asked.page, sizeof merge_asked.page, "pr#%d", number); merge_asked.seq = send(root, YC_FORGE_OP_MERGE, number, how, oid); }
}
