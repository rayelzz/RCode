/* What the UI's files share. The window is built from these parts:
 *
 *   main.c        the frame loop: events from the core, then the view; `--core` runs the core instead (no window)
 *   remote.c      工作主机切换、远程目录信任和未确认消息恢复
 *   link_socket.c the link to a core of its own process (proto/link.h): its connection, starting it, reconnecting
 *   model.c       the read model, built from core events
 *   res.c         the copies of resources the views use (res.h): subscribed while used, kept a while after
 *   actions.c     user actions that become core commands, and the dialogs they open
 *   session.c     the window's state, saved and restored: each root's tabs and panes, back and forward
 *   keys.c        the shortcut table: the keys menus, the palette and tooltips show
 *   settings.c    the settings (settings.h): values, defaults, the core's copy, what a change does
 *   lang/         the interface's text in the language chosen (tr.h); tr_table.c, tr_ids.h generated from locales/;
 *                 pack.c a plugin's language, read (pure, fuzzed), userlang.c the ones there are, the one chosen put to use
 *   winter.c      冬日模式的会话反馈、飘雪和桌面提醒，look/winter.c 绘制角色与场景
 *   view.c        the frame: shortcuts, toasts, what goes in the cards
 *   kit/          the components the views share (kit.h): rows, group headers, fields, buttons, tools, cards, popovers;
 *                 tile.c a project's tile (batch 14), tilefx.c its state and one-shot animations (pure)
 *                 press.c the window moved by its bars, double clicks, a painted part's hover
 *                 loaders.c the loaders (dots, bars, pulse, orbit, grid) and the composer's running glow
 *   look/         how things look
 *     look.c      the theme's palette handed to CUI, and the sizes (metrics.h)
 *     theme.c     themes: base tokens, the derived palette, theme files (no CUI)
 *     themes_builtin.c  the built-in themes after Night and Day: common IDEs' and editors' colors (no CUI)
 *     motion.c    the clock and curve of transitions
 *     icons.c     line icons drawn in code (Winc's), and their stroke rasterizer (stroke.c)
 *     fileicons.c file and symbol icons (filekinds_table.c: generated, do not edit)
 *     brandfill.c the agents' and model makers' marks filled (brandicons_table.c: generated from third_party/lobe-icons by
 *                 tools/gen-brand-icons.py, do not edit); icons.c draws them (ui_icon_brand)
 *     fonts.c     system fonts: the Chinese one at start, then one per script as characters turn up
 *     fontface.c  finding a face in a font collection by its PostScript name; a face's family, style and pitch
 *     fontlist.c  the font families installed here, for the font settings (a scan on a thread of its own)
 *     textfit.c   fitting text into a width
 *     syncolor.c  syntax colors: the lexer's tokens as CUI spans
 *     thumbs.c    thumbnails of pasted pictures for the composer's chips (Wuffs, cropped and scaled small)
 *     pictures.c  pictures of a folder (a Markdown file's) as textures, from RK_IMAGE's pixels, within a budget
 *     userthemes.c  the user's own themes (RK_THEMES): parsed, added to the registry, the broken ones kept with why
 *     usersyntax.c  the user's language files (RK_SYNTAXES): a language set built on a thread, swapped in between frames (Y4, Y5)
 *   views/        the parts of the window
 *     chrome.c    the window's frame (Winc's): the cards, top bars, view switch, status bar
 *     dock.c      the project Dock (batch 14): the projects as tiles, a rail beside the sidebar or along the status bar
 *     sidebar.c   当前项目的会话、文件和大纲分区
 *     workspace.c   工作台会话区与编辑面板
 *     importview.c  "Import sessions": Claude Code's and Codex's own sessions (RK_IMPORTS), made threads
 *     history.c     a file's merge conflicts resolved; the recent commits and one's patch (F7)
 *     forge.c       the repository's pull requests and issues (TAB_FORGE): the list, a page, a comment, a merge
 *     bots.c        bots: the dialog that makes one, its draft opened once its folder is there; its automations; the tray started
 *     botmemory.c   a bot's memory: the lines waiting for the owner, the facts (edited, forgotten), the changes (undone)
 *     botpage.c     the bot page: its conversation beside its panel (chats, activity, memory, automations, settings)
 *     roles.c     bots (a role in the code): RK_ROLES, the settings' Bots page, a bot's dialog
 *     threadlist.c  the thread list: waiting ones pinned (answered in place), then each project's newest
 *     files.c     the files panel: the folder tree and a preview
 *     searchview.c  the sidebar's search across the folder (core/fs/search.c)
 *     gitview.c   the sidebar's Git view (grouped changes with boxes, commit card, discard) and the diff tab
 *     annotate.c  review notes on a diff: written on a change, gathered over the diff, sent to the agent as one message
 *     branches.c  the status bar's branch card: find, switch, make a branch; pull, push, fetch
 *     tabs.c      the tabs of the main card, and what each shows
 *     panes.c     the main card's split tree of panes: dividers, drop to split, which tab each pane shows
 *     chat_fork.c  分叉、侧聊入口和来源跳转
 *     chat.c      the conversation: header, items (virtualized), turn controls
 *     translate.c a reply's actions (copy, votes, translate) and its translation under them (RK_TRANSLATION; translation.md)
 *     update.c    the in-app update: a new version's dialog, "restart to update", the About page's section (RK_UPDATE)
 *     msgcard.c   J60: a message from another thread (a report, a task) as cards; msgcard_data.c reads them (pure, fuzzed)
 *     codeblock.c the conversation's code blocks: the editor's colors on group_bg, copy on hover, long ones folded
 *     toolview.c  a tool call's detail (core/agent/tooldetail.h) drawn: a command whole, an edit's diffs; the approval card's too
 *     question.c  the agent's questions (AskUserQuestion, request_user_input) as a form in the composer's place
 *     diagram.c   ```mermaid diagrams drawn from diagram/'s scenes, in the preview and the conversation
 *     composer.c  the message box and the agent / mode / model pickers
 *     picker.c    quick open (⌘P), the command palette and go to line (text/fuzzy.c ranks)
 *     settingsview.c  the settings window (⌘,): pages at the left, their groups of settings at the right (Winc's)
 *     providerview.c  the Agent page's providers and the dialog that adds or changes one (its models fetched, ticked)
 *     permsview.c the settings' Permissions page: what the system lets ycode reach (RK_PERMS), how to give the rest
 *     mcpview.c   the settings' MCP page: ycode's servers, Claude Code's own (importable), the repository's .mcp.json (RK_MCP)
 *     pluginview.c  the settings' Plugins page: the marketplace, the plugins here, one's details, what a new one can do
 *     panelview.c   a plugin's panel (RK_PANEL) in a tab or as a settings page: its program's nodes drawn with kit
 *     pluginmenu.c  the plugins' commands in the window's menus: the status bar's tools, the composer, a selected text
 *     draftin.c     a text or files from a tool on their way into a composer (EV_PLUGIN_ASK, EV_TOOLBOX)
 *     keyrecord.c   a shortcut's control: its keys, changed by pressing others (os/shortcut.h)
 *     skillsview.c  the settings' Skills page: every skill on disk, who sees it, a link or not (RK_SKILLS)
 *     storageview.c the settings' Storage page: the worktrees ycode made, their size, kept, deleted, restored
 *     usageview.c the settings' Usage page: the statistics (RK_USAGE: figures, bars, calendar, ranking) and each agent's usage limits
 *   editor/       the editor
 *     editor.c    text, caret, selection, undo, saving, the frame (S1: split, editor_internal.h shares the document type)
 *     find.c      the find bar and its matches, replace
 *     fold.c      the file's blocks, folds and their motion, rows
 *     park.c      documents opened (a large one on a thread of its own), parked, closed, backed up; disk changes
 *     edmenu.c    the context menu's actions
 *     complete.c  word completion (Tab), F2 rename in the block (lint step 5)
 *     suggest.c   the completion list under the caret: names, keywords, words, paths, anchors (Ctrl+Space)
 *     links.c     following a link or a path: Cmd+click, F12, the Markdown preview's links
 *     typing.c    typing: bracket and quote pairs, Return's indent and continued comments and lists, Tab, block comments
 *     blame.c     the caret line's blame (git.inlineBlame): who changed it last, its card
 *     docsync.c   a file changing on disk: one undoable step, merged with unsaved edits
 *     nav.c       go to definition, find usages
 *     mdpreview.c the Markdown preview: the text 880 at most, centered; its outline (dashes, a list on hover, pinned)
 *     analysis.c  the editor's own thread: a large document's blocks, symbols and find matches from a snapshot (no CUI)
 *   term/         terminals
 *     term.c      the terminal emulators (libghostty-vt), drawn cell by cell; Kitty images' PNG by media/image.c
 *     termpanel.c the terminal panel across the window: a root's terminals (shared by its threads), a tab each, maximize, hide
 *   tray/tray.c   the resident process's tray (`ycode --core`: the core on a thread, this on the main one; base, proto,
 *                 os, lang; no CUI): the menu bar item
 *     tool_menu.c Windows: the built-in toolbox's menu, shortcuts and commands (packaging/windows/toolbox.json), for the tray and the window
 *     plugin_menu.c what the plugins with a program add (EV_PLUGIN_COMMANDS): commands and panels, for the tray and the window
 *   layout/       工作台的窗口结构
 *     workbench.c 侧栏、会话、编辑面板和终端
 *     split.c     分栏、宽度调整、最大化和窄窗口覆盖
 *     stack.c     侧栏分隔线和 Bots 折叠区
 *     section_order.c 侧栏分区长按排序和落点提示
 *   test/         selftest.c (YCODE_SELFTEST*), bench.c (YCODE_BENCH)
 *
 * Every part reads the read model (M) and acts only through actions.c. ui/ never includes
 * core/: it reaches the core through proto/ (msg.h, link.h) only (tools/check-deps.sh). */
#ifndef YC_UI_INTERNAL_H
#define YC_UI_INTERNAL_H

#include "proto/msg.h"
#include "base/channel.h"
#include "ui/model.h"
#include "ui/metrics.h"
#include "ui/look/theme.h"
#include "ui/kit/kit.h"
#include "ui/lang/tr.h"
#include "ui/settings.h"
#include "ui/layout/split.h"
#define UI_SECTION_FOOT_H 7.0f
#define UI_BOTS_HEADER (UI_TREE_ROW + 5.0f)

#define UI_SIDEBAR_FLOAT_BELOW 1000
#include <cui/cui.h>

#define UI_CONTENT_WIDTH 780.0f

/* ---- look (look.c) ---- */

void ui_look_install(cui_ctx *ui);                       /* 首帧前安装，界面字号变化时更新 */
void ui_look_choose(cui_ctx *ui, const char *dark_id, const char *light_id, const uint32_t *pairs[2]);
const yc_palette *ui_pal(void);                          /* the palette in use */
bool ui_look_dark(void);
cui_color ui_c(yc_color c);
cui_color ui_over(yc_color under, yc_color c);           /* c over an opaque color, as Winc blends */

/* ---- icons (icons.c), for paint callbacks; c is the color, positions in logical points ---- */

#include "ui/look/icons.h"
void ui_stroke(cui_ctx *ui, const yc_stroke *s, int n, float width, cui_color color);
extern void (*ui_icon_sink)(const yc_stroke *s, int n, float width, cui_color color);   /* tests: shapes go here instead */
void ui_icon_sidebar(cui_ctx *ui, float cx, float cy, bool open, cui_color c);
void ui_icon_files(cui_ctx *ui, float cx, float cy, float k, cui_color c);
void ui_icon_search(cui_ctx *ui, float cx, float cy, float k, cui_color c);
void ui_icon_reply_git(cui_ctx *ui, float cx, float cy, float size, bool fork, cui_color c);
void ui_icon_reply_language(cui_ctx *ui, float cx, float cy, float size, cui_color c);
void ui_icon_git(cui_ctx *ui, float cx, float cy, float k, cui_color c);
void ui_icon_sessions(cui_ctx *ui, float cx, float cy, float k, cui_color c);
void ui_icon_plus(cui_ctx *ui, float cx, float cy, float size, cui_color c);
void ui_icon_close(cui_ctx *ui, float cx, float cy, float size, cui_color c);
void ui_icon_maximize(cui_ctx *ui, float cx, float cy, bool restore, cui_color c);   /* restore: the heads point in */
void ui_icon_chevron(cui_ctx *ui, float cx, float cy, float size, float angle, cui_color c);
void ui_icon_more(cui_ctx *ui, float cx, float cy, cui_color c);
void ui_icon_add_file(cui_ctx *ui, float cx, float cy, cui_color c);
void ui_icon_add_folder(cui_ctx *ui, float cx, float cy, cui_color c);
void ui_icon_refresh(cui_ctx *ui, float cx, float cy, float turn, cui_color c);
void ui_icon_change_view(cui_ctx *ui, float cx, float cy, bool tree, cui_color c);
void ui_icon_collapse_all(cui_ctx *ui, float cx, float cy, cui_color c);
void ui_icon_locate(cui_ctx *ui, float cx, float cy, cui_color c);
void ui_icon_gear(cui_ctx *ui, float cx, float cy, cui_color c);
void ui_icon_check(cui_ctx *ui, float cx, float cy, float size, cui_color c);
void ui_icon_code(cui_ctx *ui, float cx, float cy, cui_color c);
void ui_icon_split(cui_ctx *ui, float cx, float cy, cui_color c);
void ui_icon_eye(cui_ctx *ui, float cx, float cy, cui_color c);
/* the search view's (Winc's icons/search.rs) */
void ui_icon_clear_results(cui_ctx *ui, float cx, float cy, cui_color c);
void ui_icon_expand_all(cui_ctx *ui, float cx, float cy, cui_color c);
void ui_icon_ignored_files(cui_ctx *ui, float cx, float cy, cui_color c);
void ui_icon_replace(cui_ctx *ui, float cx, float cy, bool all, cui_color c);
void ui_icon_regex(cui_ctx *ui, float cx, float cy, cui_color c);
void ui_icon_word_bracket(cui_ctx *ui, float cx, float y, float width, cui_color c);

void ui_icon_checkbox(cui_ctx *ui, float cx, float cy, int state, cui_color accent, cui_color border, cui_color on_accent);   /* -1 off, 0 some, 1 on */
void ui_icon_open_file(cui_ctx *ui, float cx, float cy, cui_color c);
void ui_icon_discard(cui_ctx *ui, float cx, float cy, cui_color c);
void ui_icon_branch(cui_ctx *ui, float cx, float cy, cui_color c);
void ui_icon_worktree(cui_ctx *ui, float cx, float cy, cui_color c);   /* two linked boxes */
void ui_icon_folder_line(cui_ctx *ui, float cx, float cy, cui_color c);
void ui_icon_history(cui_ctx *ui, float cx, float cy, cui_color c);
void ui_icon_filter(cui_ctx *ui, float cx, float cy, cui_color c);
void ui_icon_terminal(cui_ctx *ui, float cx, float cy, cui_color c);
/* icons.c: the mark of an agent (its id) or of a model's maker (its name), size x size from (x, y), tinted; false: none known */
bool ui_icon_brand(cui_ctx *ui, const char *agent_or_model, float x, float y, float size, cui_color c);
void ui_icon_logo(cui_ctx *ui, float x, float y, float size);   /* RCode 应用图标，见 packaging/icons */
void ui_icon_status_lock(cui_ctx *ui, float cx, float cy, bool open, cui_color c);
void ui_icon_folder(cui_ctx *ui, float x, float y, bool open, cui_color c);   /* 15 x 12, (x, y) its top left (fileicons.c) */
void ui_icon_file(cui_ctx *ui, float x, float cy, const char *name, bool dark); /* the mark for the file's kind, in its color */
void ui_icon_file_faded(cui_ctx *ui, float x, float cy, const char *name, bool dark, float alpha, float bench_size);

/* ---- syntax colors (syncolor.c): the lexer's tokens as CUI spans ---- */

struct yc_language;
void ui_syntax_colors(cui_theme *t, const yc_palette *p);          /* the palette's syntax colors into CUI's kinds */
cui_color ui_syntax_kind_color(const yc_palette *p, cui_syntax_kind k);   /* the color of a span's kind */
const struct yc_language *ui_syntax_for_path(const char *path, const char *text);
const struct yc_language *ui_syntax_for_fence(const char *lang);   /* NULL when unknown */
cui_syntax_span *ui_syntax_spans(const struct yc_language *l, const char *text, size_t len, int *count);   /* malloc'd, NULL when none */
/* the same with scratch of the caller's (one per thread): from a thread of the UI's own (the diff's colors, model.c) */
typedef struct ui_syn_scratch ui_syn_scratch;
ui_syn_scratch *ui_syn_scratch_new(void);   /* free() when done */
cui_syntax_span *ui_syntax_spans_with(const struct yc_language *l, const char *text, size_t len, int *count, ui_syn_scratch *s);

/* ---- the person's language files (usersyntax.c, Y4, Y5: docs/design/editor/custom-syntax.md) ---- */
struct yc_syn_set;
struct yc_syn_file_result;
const struct yc_syn_set *ui_syn_set(void);       /* the UI thread's language set (never NULL): every lookup of a language */
const struct yc_syn_set *ui_syn_hold(void);      /* the same for a thread of the UI's own: its languages used only until */
void ui_syn_drop(const struct yc_syn_set *s);    /* ...this (a set replaced meanwhile is kept till then) */
const struct yc_language *ui_syn_detect(const char *path);   /* by file name in ui_syn_set (plain text when unknown) */
struct yc_syn_set;
bool ui_syn_put(struct yc_syn_set *s, struct yc_syn_set **old);   /* usersyntax.c's swap: s current, *old retired and held once */
int ui_syn_retired(void);                        /* sets replaced and still held (self test) */
void ui_syntaxes_frame(void);                    /* each frame: RK_SYNTAXES built, the set swapped in */
int ui_syntax_files(const struct yc_syn_file_result **out);   /* the current set's files and what became of each */
int ui_syntax_more(void);                        /* files left out past YC_SYN_FILES */
long ui_syntax_swaps(void);                      /* sets swapped in (self test) */
void ui_editor_syntax_changed(void);             /* park.c: the documents' languages found again in the new set */
void ui_nav_syntax_changed(void);                /* nav.c: the same for the definitions card's */

/* ---- a document and its file changing on disk (docsync.c) ---- */

#include "text/text.h"
#include "syntax/symbols.h"
/* The edits that turn t into new_text as one undoable step from `origin`; the
 * selection moves with them; the lines that changed come back. False when
 * nothing changed. */
bool yc_sync_apply(yc_text *t, yc_history *h, const char *new_text, size_t n, long long origin, double now, size_t *anchor, size_t *caret,
                   size_t *first_line, size_t *last_line);
/* With unsaved edits: what changed from base to theirs, applied onto t when it
 * overlaps none of t's own changes from base. 1 merged, 0 nothing new, -1 a
 * conflict (t is left as it was). */
int yc_sync_merge(yc_text *t, yc_history *h, const char *base, size_t nb, const char *theirs, size_t nt, long long origin, double now,
                  size_t *anchor, size_t *caret);

/* ---- motion (motion.c) ---- */

typedef struct { double start; float duration; } ui_clock;
ui_clock ui_clock_start(cui_ctx *ui, float duration);
float ui_clock_linear(cui_ctx *ui, ui_clock c);          /* 0..1, asks for the next frame until done */
float ui_clock_progress(cui_ctx *ui, ui_clock c);        /* ease out cubic */
float ui_clock_between(cui_ctx *ui, ui_clock c, float from, float to);
bool ui_clock_done(cui_ctx *ui, ui_clock c);
void ui_motion_freeze(double at);                        /* self tests: every clock reads `at` seconds; < 0 off */
void ui_motion_enable(bool on);                          /* the Animations setting: off, every clock is done as it starts */
bool ui_motion_on(void);

/* ---- chrome (chrome.c) ---- */

enum { VIEW_FILES = 0, VIEW_SEARCH, VIEW_GIT };   /* 工作台文件区的三个视图 */
void ui_winter_begin(cui_ctx *ui);
void ui_winter_sent(const ui_thread *t);
void ui_winter_note(ui_thread *t, bool looking);
bool ui_winter_shelf_begin(cui_ctx *ui, ui_thread *t, bool primary);   /* 为真时与输入框共用一个无间隙的列，调用 cui_box_end */
void ui_winter_open(int64_t thread);   /* 点击冬日提醒时确保会话页没有被面板盖住 */
bool ui_winter_pick(const ui_project *project, cui_rect tile, cui_vec2 pointer);
void ui_winter_end(cui_ctx *ui);
void ui_window(cui_ctx *ui);
void ui_set_view(cui_ctx *ui, int view);
void ui_view_switch(cui_ctx *ui);
void ui_preview_modes(cui_ctx *ui);               /* chrome.c: Markdown's source / split / preview, when the active tab previews */
void ui_drag_area(cui_ctx *ui, const char *id, cui_size w);   /* kit/press.c: an empty part of a bar in the title bar's band: moves the window */                 /* chrome.c: 文件区的视图切换 */
enum { ICON_SIDEBAR, ICON_SIDEBAR_CLOSED, ICON_PLUS, ICON_REFRESH, ICON_ADD_FILE, ICON_ADD_FOLDER, ICON_COLLAPSE_ALL,
       ICON_LOCATE, ICON_MORE, ICON_GEAR, ICON_CLOSE, ICON_NEW_THREAD, ICON_WORKTREE, ICON_CODE, ICON_SPLIT, ICON_EYE, ICON_FILTER, ICON_TERMINAL, ICON_FILES, ICON_GIT,
       ICON_CLEAR_RESULTS, ICON_EXPAND_ALL, ICON_BACK, ICON_FORWARD, ICON_SEARCH, ICON_MAXIMIZE, ICON_RESTORE, ICON_PANEL, ICON_PANEL_OPEN, ICON_FAST,
       ICON_CHANGE_LIST, ICON_CHANGE_TREE };
bool ui_icon_button(cui_ctx *ui, const char *id, int icon, float size, const char *tip);
bool ui_sidebar_tool(cui_ctx *ui, const char *id, int icon, const char *tip, bool on);
bool ui_double_click(cui_ctx *ui, const char *what);   /* this click is the second on `what` within 0.35 s */
bool ui_file_previews(const char *path);          /* files.c: Markdown, shown as source, split or preview */
bool ui_file_markdown(const char *path);          /* files.c: a Markdown file (its tab starts as PREF_MD_MODE says) */
bool ui_icon_toggle(cui_ctx *ui, const char *id, int icon, float size, const char *tip, bool on);   /* on: pressed, in selected_inactive */

/* ---- tabs (tabs.c) ---- */
uint32_t ui_tab_uid(void);                           /* a new tab's own number (never reused): its canvas id */

void ui_tab_open_file(int64_t root, const char *path, bool preview);
void ui_tab_open_diff(int64_t thread, int64_t root);   /* a thread's turns; thread 0: the root's working tree */
void ui_tab_close(int i);
void ui_tab_activate(int i);

/* ---- the window's state across runs (session.c) ---- */

void ui_session_frame(cui_ctx *ui);              /* saves it when it changed, at most once a second */
void ui_session_flush(void);                     /* on quit */
size_t ui_drain_most(void);                      /* main.c: the most core events one frame applied (the drain's budget) */
double ui_frame_slowest(bool reset);             /* main.c: the longest frame build (seconds) since the last reset */
void ui_session_restore(const char *json);       /* EV_UI_STATE */
void ui_session_prefetch(void);                  /* main.c, before the window: the restored window's first data asked for */
int64_t ui_session_root(void);                   /* the root whose tabs and panes are live (model_current_root's, as of the last frame) */
bool ui_nav_back(void);                          /* the tab shown before, in whichever root: false none */
bool ui_nav_forward(void);
bool ui_nav_can_back(void);
bool ui_nav_can_forward(void);
ui_tab *ui_tab_active(void);
void ui_tabs_sync(void);                         /* once a frame, before the window is built */
void ui_tabs_renamed(int64_t root, const char *from, const char *to);   /* tabs follow a rename */
void ui_tabs_removed(int64_t root, const char *path);                    /* and close for what is gone */
void ui_tabs_strip(cui_ctx *ui, int leaf, float max_w);   /* a pane's tabs: in the main card's top bar, or over the pane; max_w <= 0 no limit */
bool ui_tabs_drop_hint(cui_vec2 m, cui_rect *out);   /* a tab dragged over the panes: where it would land */
cui_rect ui_tabs_rect(int i);                    /* where tab i was drawn last frame */
bool ui_tabs_test_ghost(void);   /* self test: a tab closed by its button, still narrowing */
cui_rect ui_tabs_test_more(int leaf);   /* self test: a pane's menu of every tab last frame (w 0: they all fit) */
cui_rect ui_tabs_test_lift(void);   /* self test: the dragged tab drawn at the pointer last frame (w 0: none) */

/* ---- search across the folder (searchview.c) ---- */

void ui_search_view(cui_ctx *ui);                /* the sidebar's search view */
void ui_search_focus(void);
void ui_search_test_filters(cui_ctx *ui, const char *include, const char *exclude, bool replace_open, bool details_open);   /* self test */
int ui_search_test_rows(void);
void ui_search_test_drop_first(void);
void ui_search_test_fold_first(void);
float ui_search_test_second_head(cui_ctx *ui);
void ui_search_tools(cui_ctx *ui, int64_t root);
void ui_git_tools(cui_ctx *ui, int64_t root);
float ui_tree_indent(void);
float ui_tree_guides(cui_ctx *ui, cui_rect row, int depth);
void ui_git_test_repos(int *changed, int *clean, int *ntree);   /* self test */
void ui_git_test_trees(int *rows, int *unknown, int *more, int *external);   /* self test: the worktree rows (WTLIST) */
void ui_composer_test_where(void);   /* self test: the draft's "where it runs" menu opened */
void ui_composer_test_back(int what);   /* self test: YC_WT_APPLY (with its changes) or YC_WT_UPDATE as from the worktree menu */
bool ui_git_test_ticked(const char *path);
int ui_git_test_nested_ticked(void);
int ui_git_test_untracked_ticked(void);
bool ui_git_test_diff_split(void);
/* T1: what a view drew last, cleared as a self-test scenario starts (a value left from the one before must not pass it) */
void ui_git_test_reset(void);
void ui_files_test_reset(void);
void ui_chat_test_reset(void);
void ui_git_test_skip(const char *path, bool skip);          /* self test */
void ui_git_test_commit(int64_t root, const char *message);      /* the Git view's buttons in the sidebar's header */   /* the search view's buttons in the sidebar's header: refresh, clear, collapse all */                      /* the query field, next frame */
void ui_search_test(cui_ctx *ui, const char *q); /* self test */
bool ui_search_test_open(void);
int ui_search_test_hits(int *files, bool *running);   /* self test: the hits so far */

/* ---- quick open (picker.c, fuzzy.c) ---- */

void ui_picker_open(cui_ctx *ui);                /* ⌘P */
void ui_picker_open_query(cui_ctx *ui, const char *q);   /* open with a query: ">" commands, "@" symbols, "*" bookmarks, "!" problems */
bool ui_picker_shown(void);
void ui_picker_note_opened(const char *path);
bool ui_branch_card_open(cui_ctx *ui);
bool ui_bench_branch_open(cui_ctx *ui, const char *id);
void ui_bench_branch_trigger(cui_ctx *ui, int64_t root, const char *id, cui_canvas_result button);
void ui_branch_test_rects(cui_rect *card, cui_rect *list);   /* self test */
void ui_branch_test_open_groups(void);
int ui_branch_test_listed(int64_t root);   /* self test: its folder's branches listed, -1 while on their way */
void ui_branch_card(cui_ctx *ui, int64_t root, cui_rect anchor, bool clicked);   /* 工作台标题和状态栏共用分支选择器 */
void ui_branch_test_open(cui_ctx *ui);
int ui_picker_test_motion(float *opacity, float *scale);   /* self test */
void ui_picker_test_close(cui_ctx *ui);
int ui_picker_test_index(void);   /* self test: the file index's size */
bool ui_picker_test_has_keys(void);   /* a file opened: quick open lists it first */
void ui_picker(cui_ctx *ui, float width);        /* the card, in the main card's top layer */
void ui_picker_test_query(const char *q);
int ui_picker_test_hits(void);
void ui_picker_test_enter(void);   /* a line icon on a hover fill; true when clicked */
bool ui_hovering(cui_ctx *ui, const char *id);           /* the pointer is over what ui_painted drew under id last frame */
cui_canvas_result ui_painted(cui_ctx *ui, const char *id, cui_size w, cui_size h, cui_paint_fn paint, const void *data, size_t size);
/* a row painted cut (rect: last frame's, inset: its band's from the row's ends) shows whole while
 * hovered: paint again on a card over its neighbours, need_w wide, growing in */
int ui_reveal_test(float *grown);   /* self test: frames that showed a cut row whole, and how much wider it was last */
void ui_reveal_frame(cui_ctx *ui);   /* once a frame, after the rows: draws the one shown whole */
void ui_reveal(cui_ctx *ui, const char *id, cui_rect row, float inset, float need_w, bool hovered, cui_paint_fn paint, const void *data, size_t size);

/* ---- actions (actions.c) ---- */

/* views/draftin.c: a text and files for a composer, from a tool; into project / thread's while it is shown, else asked */
enum { UI_DRAFT_TOOLBOX, UI_DRAFT_PLUGIN, UI_DRAFT_PLUGIN_HERE };   /* who is told it was taken: PLUGIN_HERE this computer's, in a window on another's */
void ui_draft_offer(const char *text, const char *const *files, int nfiles, int64_t project, int64_t thread, uint64_t ver, int from);
void ui_draft_dialog(cui_ctx *ui);
int ui_drafts_waiting(void);
void ui_drafts_menu(cui_ctx *ui);
bool ui_draft_insert(ui_thread *t, const char *text, const char *const *files, int n);   /* views/composer.c: added to what is typed, all or nothing */
void ui_plugin_asked(const yc_msg *m);           /* EV_PLUGIN_ASK */
/* views/pluginmenu.c */
struct plugin_item;                              /* tray/plugin_menu.h */
void ui_plugin_command(const struct plugin_item *it, const char *text, const ui_thread *t);
const char *ui_tools_name(void);                 /* the status bar's tools menu; NULL nothing in it */
void ui_tools_menu(cui_ctx *ui, ui_thread *t);
const struct plugin_item *ui_composer_mic(void);
void ui_composer_commands(cui_ctx *ui, ui_thread *t);
int ui_selection_menu(cui_ctx *ui, bool any);    /* what can be done with a selected text: the one picked, for ui_selection_use; -1 none */
int ui_selection_buttons(cui_ctx *ui);
int ui_selection_test_own(void);                 /* self test: a plugin's first pick */
void ui_selection_use(int pick, const char *text);
bool ui_selection_wanted(void);
void ui_text_selected(const char *text);
/* views/panelview.c: path "owner/name#panel" */
void ui_panel_open(const char *plugin, const char *id);   /* where its place says; id NULL its first */
void ui_panel_tab(cui_ctx *ui);
void ui_panel_page(cui_ctx *ui, const char *path);
void ui_panel_title(const char *path, char *out, size_t cap);
const char *ui_panel_icon(const char *path);
void ui_panel_dialogs(cui_ctx *ui);
bool ui_panel_test_has(const char *text);                /* self test: the panel shown has it */
cui_rect ui_panel_test_rect(const char *act, int nth);   /* where its nth control that runs act was last frame */
void ui_panel_test_answer(void);                         /* yes to the question of a button that asks first */
void ui_tab_open_panel(int64_t root, const char *path);
/* views/keyrecord.c */
bool ui_shortcut_control(cui_ctx *ui, const char *id, const char *value, bool enabled, char *out, size_t cap);   /* true: *out is the new one, "" none */
const char *ui_shortcut_why(const char *id);     /* why the keys pressed were not taken, "" nothing to say */
void ui_shortcut_end(void);
void ui_shortcut_frame(void);
bool ui_model_menu(cui_ctx *ui, int kind, const char *agent, const char *model, char *to_agent, size_t acap, char *to_model, size_t mcap);   /* views/settingsview.c: YC_MODEL_*'s providers and their models, in a menu */
/* views/toolbox.c, views/windows_tools.c: the toolbox built into the Windows version; on the others it is a plugin of its own (src/toolbox) */
#ifdef _WIN32
bool ui_toolbox_on(void);                        /* it is on: its entrances are shown */
void ui_toolbox_run(const char *op, const char *text);
void ui_toolbox_menu(cui_ctx *ui);
void ui_toolbox_event(const yc_msg *m);
void ui_toolbox_prefs(const char *json);
void ui_toolbox_set(const char *key, const char *value);
const char *ui_toolbox_value(const char *key);
bool ui_win_attach_png(ui_thread *t, unsigned char *png, size_t n);
void ui_win_tool_settings(cui_ctx *ui);
void ui_win_tool(const char *op,const char *text);
void ui_win_tool_result(const yc_msg *m);
void ui_win_tools_frame(cui_ctx *ui);
void ui_win_tool_init(void);
void ui_win_tool_keys(bool enabled);
#else
static inline bool ui_toolbox_on(void) { return false; }
static inline void ui_toolbox_run(const char *op, const char *text) { (void)op; (void)text; }
static inline void ui_toolbox_menu(cui_ctx *ui) { (void)ui; }
static inline void ui_toolbox_event(const yc_msg *m) { (void)m; }
static inline void ui_toolbox_prefs(const char *json) { (void)json; }
#endif
void ui_cmd(int kind, int64_t project, int64_t thread, const char *s1, const char *s2, int i1, int seq);
void ui_cmd_blob(int kind, int64_t project, int64_t thread, int seq, char *blob, size_t n);   /* blob handed over */
void ui_agent_account_add(const char *base, const char *name, const char *folder);   /* CMD_AGENT_ACCOUNT: an account added */
void ui_provider_open(const char *id);          /* views/providerview.c: its dialog, for a new provider (NULL) or that one */
void ui_provider_dialog(cui_ctx *ui);
void ui_provider_import_preview(const char *names, const char *fingerprint);
bool ui_provider_import_apply(void);
void ui_provider_test_quota(int source, const char *cred_a, const char *cred_b);         /* self test: the quota's source and credential */
void ui_accounts_page(cui_ctx *ui);            /* the settings' Accounts page: a card for each provider */
void ui_permissions_page(cui_ctx *ui);         /* the settings' Permissions page (permsview.c) */
bool ui_permissions_test_state(int *full, int *screen, int *access, char *owner, size_t cap);   /* self test: what it holds */
void ui_account_open(int cli);
void ui_account_pending_login(double now);
void ui_account_test_add(cui_ctx *ui, const char *base, const char *name, const char *folder, const char *how);   /* self test */     /* settingsview.c: an account just added logged in once it is listed */                 /* settingsview.c: "Add an account" for Claude Code (0) or Codex (1) */
void ui_provider_test_fill(const char *base, int cli, const char *name, const char *url, const char *key);   /* self test */
void ui_provider_test_fetch(void);
bool ui_provider_test_waiting(void);
int ui_provider_test_rows(void);
bool ui_provider_test_open(void);
void ui_provider_test_presets(void);
const char *ui_provider_test_status(void);
void ui_provider_test_tick(int n);
void ui_provider_test_add(const char *value);
void ui_provider_test_add_dialog(const char *value);
bool ui_file_row(cui_ctx *ui, const char *path, const char *query, bool selected);   /* picker.c: quick open's row of a file; clicked */
void ui_workspace_test_fit(cui_rect *close, cui_rect *card);   /* 工作台面板 its close button and the card, last laid out */
cui_rect ui_workspace_test_page(void);   /* 工作台会话区的位置 */
void ui_agent_test_edit(const char *id);            /* the Agents page's settings dialog of that agent (NULL: a new ACP one) */
void ui_agent_test_new(const char *name, const char *command, const char *driver, const char *args);   /* a custom agent saved ("acp", "claude", "codex") */
void ui_agent_switch(cui_ctx *ui, const ui_agent *a);
void ui_agent_test_switch(const char *id);          /* its switch flipped */   /* the add-a-model dialog open with that id typed */
void ui_provider_test_save(void);
void ui_agent_auth(const char *agent, int op, const char *arg, const char *key);   /* CMD_AGENT_AUTH (the Accounts page) */
void ui_fetch_provider_models(int64_t seq, const char *url, const char *key, const char *agent, const char *models_url);   /* CMD_PROVIDER_MODELS */
void ui_add_project(void);                       /* folder picker, then the trust dialog */
void ui_new_thread(int64_t project, bool worktree);   /* the project's draft, shown: made when its first message is sent */
void ui_new_thread_in(int64_t project, const char *worktree_path);   /* the draft, in a worktree there already (NULL the folder) */
void ui_show_draft(int64_t project);
void ui_session_follow(void);                              /* session.c: the window to the selection's root now */
ui_thread *ui_shown_thread(void);
void ui_open_project(int64_t project);                     /* ui_project_focus's thread, else its blank page */
void ui_go_to_thread(int64_t thread);                     /* actions.c: its project current, it focused, the window in front (a notification) */
void ui_go_to_root(int64_t root);                         /* actions.c: a folder's project (or a thread on it) current, the window in front */
int64_t ui_project_focus(int64_t project);                /* actions.c: the thread a switch to it goes to, 0 its blank page (the workbench: an
                                                           * error not seen > waiting > to review > running > what it last showed) */
bool ui_thread_to_review(const ui_thread *t);              /* actions.c: "待验收": its last turn's end not looked at, idle */
bool ui_thread_error_new(const ui_thread *t);              /* actions.c: stopped on an error not looked at */
void ui_send_draft(ui_thread *d, const char *files_json);   /* the composer's send for a draft */
void ui_compact(ui_thread *t);
bool ui_remote(void);
const char *ui_remote_label(void);
void ui_remote_open(const char *mode);
void ui_remote_event(const yc_msg *m);
void ui_remote_upload_reset(void);
void ui_remote_button(cui_ctx *ui);
void ui_quit_all(void);                                      /* "Quit completely": the core and its agents end too */
void ui_import_open(void);                                   /* importview.c: the agents' own sessions, to import */
bool ui_import_is_open(void);
void ui_import_dialog(cui_ctx *ui);
void ui_delete_thread(ui_thread *t);        /* threadlist.c: at once, or (a worktree's thread) after a dialog */
void ui_delete_dialog(cui_ctx *ui);
void ui_delete_test_answer(bool with_worktree);   /* self test: the open dialog answered so */
void ui_delete_test_answer_branch(void);   /* self test: the dialog answered with its worktree and its branch */
bool ui_delete_test_open(void);
void ui_import_send(const char *file, const char *agent, const char *folder, const char *session);   /* CMD_IMPORT_THREAD */
int ui_import_test(bool go);
void ui_import_open_set(bool open);
int64_t ui_import_marked(const char *session);                                 /* self test: the sessions listed; go: the newest imported */
void ui_trust_then_import(const char *folder, const char *file, const char *agent, const char *session);   /* actions.c */
void ui_revert(ui_thread *t, int turn, bool keep_files);   /* back to after turn; its next message into the composer */
int ui_revert_kind(const ui_thread *t, int turn);
const char *ui_review_problems_text(const char *list);   /* lint step 3: a review's new problems, worded */
void ui_review_fix(ui_thread *t);   /* those into the thread's composer (not sent) */
int ui_started_running(const ui_thread *t, ui_thread **out, int cap);   /* G44: the threads it started still working */
void ui_stop_thread(ui_thread *t);           /* Stop: asked first when threads it started still work */
void ui_stop_children(const ui_thread *t);   /* those stopped */
void ui_started_list(cui_ctx *ui, const ui_thread *t);   /* those listed (dialogs) */
bool ui_test_stop_dialog(bool answer);       /* self test */
void ui_revert_test_info(int *since, bool *files);   /* self test: the revert dialog's A11 state */
void ui_revert_test_close(void);           /* YC_REVERT_NATIVE, YC_REVERT_FRESH (a new session, G28), 0 not */
bool ui_composer_attach_json(ui_thread *t, const char *files_json);
char *ui_composer_files_json(const ui_thread *t);   /* its files as ui_composer_attach_json reads them, NULL none; malloc'd */
bool ui_composer_edit_queued(cui_ctx *ui, ui_thread *t, const struct ui_queued *q);
void ui_composer_add_quote(ui_thread *t, const char *text, int seq, int turn);   /* a passage of item seq (turn's) as a chip over the text */
void ui_composer_reply(ui_thread *t, const ui_item *item, int turn);
void ui_reply_summary(char *out, size_t cap, const char *text);
bool ui_reply_banner(cui_ctx *ui, ui_thread *t);   /* 取消本次回复时返回 true */
char *ui_composer_outgoing(ui_thread *t);   /* what its message sends: its quotes (header and "> " lines), then the draft; malloc'd */
#define UI_GROUP_THUMB 512
cui_rect ui_chat_test_photo(int i);
float ui_photo_group_height(int count);
void ui_photo_group(cui_ctx *ui, const char *const *paths, int count, bool caption);
void ui_show_picture(const char *path);     /* an attached picture in a dialog (a chip clicked) */
bool ui_picture_blocks_keys(cui_ctx *ui);
void ui_picture_dialog(cui_ctx *ui);       /* that dialog, built once a frame */
void ui_fork_request(ui_thread *t, int seq, const char *question);
bool ui_fork_allowed(const ui_thread *t);
void ui_fork_answer(const yc_msg *m);
void ui_fork_payload(ui_thread *t, yc_msg *m, const char *question);
void ui_fork_consume(ui_thread *t, ui_thread *x);
void ui_side_menu(cui_ctx *ui, ui_thread *t);
void ui_side_close(ui_thread *t, ui_thread *x);
void ui_fork_origin(cui_ctx *ui, ui_thread *t);
void ui_fork_item(cui_ctx *ui, ui_thread *t, ui_item *it);
int ui_side_count(const ui_thread *t);
cui_rect ui_side_test_rect(bool panel);
void ui_composer_sent(ui_thread *t);        /* the message went: its files, placeholders and quotes cleared */
void ui_composer_test_history(ui_thread *t, int dir);
#define FOLD_HIDDEN_TEST 3                                    /* chat.c's FOLD_HIDDEN, for the self test */
bool ui_paste_submit(int seq, int64_t thread, int64_t project, unsigned char *raw, size_t n, int format);   /* U19: off the UI thread */
void ui_paste_drain(cui_ctx *ui);                            /* each frame: the pastes done */
long ui_paste_made(void);                                    /* (self test) */
void ui_paste_failed(int seq);                               /* composer.c */
void ui_thumb_named(int seq, const char *path);              /* the paste's file named by the core */
cui_texture ui_thumb(const char *path);                      /* an attached file's thumbnail, 0 none */
cui_rect ui_composer_test_rect(void);   /* self test: where the composer was last frame */
void ui_composer_test_chip_point(float *x, float *y);   /* self test: where the first attachment's chip is */
bool ui_composer_test_preview(const char **path);           /* self test: the attached picture shown (its path) */
void ui_composer_test_stash(ui_thread *t, bool put);       /* self test: Cmd+S, or the newest stash brought back */
int ui_composer_stashed(const ui_thread *t);               /* drafts stashed for this composer */
size_t ui_chat_test_quoted_len(const char *text);   /* self test: the bytes of the quotes a sent message starts with */
void ui_chat_test_quote(ui_thread *t, const char *sel);     /* self test: the selection quoted into the composer */
const char *ui_chat_test_selection(void);   /* self test: the conversation's selection (as the Quote keeps it) */
bool ui_chat_test_item_y(int64_t thread, int seq, float *y, float *h);   /* self test: an item's place last frame (screen y, height) */
bool ui_chat_test_quote_rects(cui_rect *text, cui_rect *button);   /* self test: the conversation's text in view; the floating Quote (false: not shown) */
bool ui_chat_test_to_end(cui_rect *r);   /* self test: the "to the latest" button over a conversation scrolled up was shown last frame, and where */
void ui_composer_test_paste_text(ui_thread *t, const char *text);   /* self test: long text pasted (to a file) */       /* self test: Up (-1) / Down (+1) in the composer */   /* composer.c: files (a JSON array of paths) attached */
ui_thread *ui_thread_on_root(int64_t root);                 /* who a folder's work goes to: the shown thread on it, else the newest */                               /* the agent compacts its context (when it has /compact) */
void ui_create_thread(int64_t project, bool worktree);     /* a thread at once, with no message (self tests) */
int ui_tabs_pseudo(cui_ctx *ui, const char *id, const char *title, bool active);   /* a tab not of M.tabs: 1 clicked, 2 closed */
float ui_tabs_pseudo_width(cui_ctx *ui, const char *title);   /* tabs.c: its width and the gap after it */
/* look/pictures.c: a picture of a folder (RK_IMAGE, decoded by the core) as a texture, its longer side at
 * most `side` pixels; w, h: its size in the file. Kept while drawn, within a budget */
enum { UI_PIC_LOADING = 0, UI_PIC_READY, UI_PIC_ERROR };
typedef struct { int state; cui_texture tex; int w, h; const char *error; double since; } ui_picture;
ui_picture ui_picture_use(cui_ctx *ui, int64_t root, const char *path, int side, int prio);
ui_picture ui_project_picture(cui_ctx *ui, int64_t project, int side, int prio);   /* batch 14 D6: RK_PROJECT_ICON as a texture */
size_t ui_project_pictures_bytes(int *count);   /* their textures' pixels, how many (the metrics) */
void ui_pictures_frame(void);                 /* each frame, before the views */
size_t ui_pictures_bytes(int *count);         /* self test: the textures' pixels held, and how many */

/* text: len bytes (no NUL needed), valid this frame; key: its version (the editor's ui_editor_live_text,
 * or the file's copy), 0 when none is known (it is hashed then) */
/* follow: scrolled with the pane's editor (split view); root and path: the file's, its pictures' folder */
void ui_markdown_preview(cui_ctx *ui, const char *text, size_t len, uint64_t key, bool follow, int64_t root, const char *path);
/* editor/links.c: a link followed from a file (from: its path, "" the root): an URL to the browser, a path's file opened
 * (style: syntax/suggest.h YC_PATH_*, how it is looked for), #anchor and #L12 gone to; once a frame for one waiting */
void ui_open_link(cui_ctx *ui, int64_t root, const char *from, int style, bool bare, const char *target);
void ui_links_frame(cui_ctx *ui);
bool ui_link_anchor(int64_t root, const char *path, bool preview, char *anchor, size_t cap);   /* one waiting for this file */
int ui_link_line_anchor(const char *anchor);   /* "L12": 11; -1 not one */
void ui_links_test_counts(int *followed, int *missed);
bool ui_editor_test_follow(cui_ctx *ui, int line, int col);   /* Cmd+click there: a link followed */
void ui_markdown_test_link(const char *href);                 /* the preview's next frame as if this link was clicked */
int ui_markdown_test_flashed(void);                           /* the section scrolled to and flashing, -1 none */
int ui_markdown_test_pictures(void);   /* self test: pictures held as textures */
int ui_markdown_test_inline_pictures(void);   /* self test: pictures drawn among words last frame (F10) */
int ui_markdown_test_sync(double *editor_line, float *preview_y, double *line_there);   /* self test: times one side was set from the other */
void ui_markdown_test_jump(float y);   /* self test: the preview moved to y, not by the sync */
int ui_markdown_test_toc(bool *open, bool *pinned, int *headings);   /* self test */
void ui_markdown_test_pin(bool on);
cui_rect ui_markdown_test_bars(void);
int64_t ui_term_root(void);                       /* whose terminals the panel shows: the folder the window is on */
void ui_term_panel(cui_ctx *ui, int64_t root, float height);
float ui_term_panel_height(float available);   /* the user's height within the window, maximized or not */
bool ui_term_panel_maximized(void);
int ui_term_active_slot(int64_t root);
void ui_term_panel_focus(int64_t root);
void ui_term_reclaim(void);                       /* after a thread or project went: the panels of folders no one is on */
void ui_term_run_configs_edited(int64_t root);   /* EV_RUN_CONFIGS: .ycode/run.json is there, opened in a tab */
char *ui_term_approvals(void);                    /* the run configurations agreed to, for the session */
void ui_term_approvals_load(const char *text);
int ui_term_test_split(int64_t root);           /* self test: panes in the tab in front after a split */
int ui_term_test_runs(int64_t root);            /* run configurations known, -1 none asked */
bool ui_term_test_run(int64_t root, const char *name);   /* true: it asks first */
void ui_term_test_approve(void);
int ui_term_test_run_tab(int64_t root, const char *name);
int ui_term_test_add(int64_t root);             /* self test */
int ui_term_test_tabs(int64_t root);
void ui_term_test_close_active(int64_t root);
void ui_term_test_click_close(void);
void ui_term_test_close_pane(void);   /* self test: the last pane closed by its bar's ×, its canvas already built that frame */
int ui_term_test_panes(int64_t root);   /* panes in the tab in front */
void ui_term_test_maximize(bool on);
unsigned long ui_term_test_resizes(void);   /* grid resizes so far, every terminal's (they wait for a size to hold) */   /* self test: the active tab closed as its button does */
float ui_term_test_split_y(cui_ctx *ui, float *height);
int ui_term_test_squeezed(void);   /* self test: frames drawn half way to or from maximized since the last call */
float ui_term_test_squeeze_span(void);   /* self test: how far the terminal's top moved on those frames */
void ui_ask_discard(int64_t root, const char *path, bool untracked);   /* the Git view's Discard, confirmed first */
void ui_select_thread(int64_t thread);
void ui_load_changes(ui_thread *t, int turn);    /* asks the core; turn 0 = working tree (the thread's folder's) */
void ui_load_root_changes(int64_t root);         /* a folder's working tree, with no thread */
void ui_show_changes(ui_thread *t, int turn);    /* the sidebar's Git view, with those changes */
void ui_toggle_changes(ui_thread *t);
bool ui_term_in_panel(void);                     /* workspace.c: 终端是否在右侧面板显示 */
bool ui_term_shown(void);                        /* the terminals show: 底部或右侧标签 */
void ui_term_show(bool on);
/* the request a thread waits on (EV_SUMMARY's copy of it): its options, allow once first (role
 * UI_ASK_ALLOW), a reject second (UI_ASK_REJECT) when there is one, the rest after; and answering it */
enum { UI_ASK_ALLOW, UI_ASK_REJECT, UI_ASK_OTHER };
typedef struct { char id[192], name[176]; int role; } ui_ask_option;   /* (id: "answer:" and a question's label, 160 bytes at most) */
#define UI_ASK_OPTIONS 8
int ui_ask_options(const ui_thread *t, ui_ask_option *out, int cap);
void ui_seen_test(int looking);   /* view.c, self test: 1 the window as in front for CMD_THREAD_SEEN and the review accepted by looking, 0 as not, -1 as it is */
void ui_ask_answer(ui_thread *t, const char *option);
bool ui_ask_is_form(const ui_thread *t);   /* the request asks questions (proto/msg.h YC_QUESTIONS_KEY): a form, not options */
/* views/question.c: the request's questions as a form in the composer's place (chosen, typed, answered from the keys) */
void ui_question_card(cui_ctx *ui, ui_thread *t, bool focused);
int ui_question_test_answered(void);                     /* self test: forms answered */
const char *ui_question_test_last(void);                 /* self test: the last answer sent ("answers:{...}") */
int ui_question_test_at(cui_rect *card);                 /* self test: the question the card shows (-1 none), the card's rect */
void ui_question_test_type(const ui_thread *t, const char *text);   /* self test: one's own answer to the question shown */
/* chat.c's, shared with the question card: a button with the key that does the same; when a card first showed (its fade);
 * the most a request card's body may be before it scrolls */
bool ui_chat_button(cui_ctx *ui, const char *id, const char *label, const char *keys, bool primary);
double ui_chat_first_shown(int64_t key, double now);
float ui_ask_body_most(const ui_thread *t);                   /* ⌘0: the threads panel */
void ui_toggle_terminal(int64_t root);
void ui_confirm_remove_project(int64_t project);
bool ui_tile_photo_pick(cui_ctx *ui, int64_t project);
bool ui_tile_photo_open(void);
void ui_tile_photo_dialog(cui_ctx *ui);
void ui_tile_photo_release(cui_ctx *ui);
bool ui_project_dialog_open(void);   /* actions.c: a project's removal or a tile's name asked (the bottom Dock stays) */
void ui_confirm_revert(ui_thread *t, int turn);   /* back to just after `turn` */
void ui_start_rename(ui_thread *t);
void ui_start_tile_label(int64_t project);   /* actions.c: a Dock tile named (12-10) */
void ui_dialogs(cui_ctx *ui);                    /* the dialogs, once per frame */

/* ---- parts ---- */

/* self test: last frame's scroll anchor (its seq, its top on screen) and how many items were built, had
 * their content, and had no measured height */
char ui_chat_test_drew(void);
int ui_files_test_ignored(const char *path);   /* self test: path in the tree ignored by git (1), not (0), not listed yet (-1) */
int ui_files_test_more(const char *path, int *listed);   /* self test (B6): a folder's count past the limit (-1 not here yet) */
char ui_files_test_drew(void);   /* self test: the file tab, the same letters */
bool ui_chrome_test_git_dot(void);   /* self test: the Git view's dot drawn last frame */   /* self test: h held, e empty, s placeholders, c content */
bool ui_chat_test_view(int *anchor_seq, float *anchor_y, int *built, int *loaded, int *estimated);
void ui_chat_test_scroll(float y);             /* the chat scrolled to y (its own scope: panes push ids) */
cui_scroll_info ui_chat_test_scroll_info(void);   /* the chat's scroll, last frame */
void ui_conversation_of(cui_ctx *ui, ui_thread *t, bool focused);
void ui_composer(cui_ctx *ui, ui_thread *t);
void ui_git_view(cui_ctx *ui);                   /* the sidebar's Git view (gitview.c) */
/* annotate.c: notes on a diff (thread 0: the folder's working tree) */
void ui_notes_button(cui_ctx *ui, int64_t thread, int64_t root, const ui_diff_file *f, const ui_diff_text *x, int change, bool any);
void ui_notes_bar(cui_ctx *ui, int64_t thread, int64_t root);
int ui_notes_count(int64_t thread, int64_t root);
int ui_notes_go_change(void);
int ui_notes_inline(int64_t thread, int64_t root, const char *path, cui_diff_note *out, int cap);   /* F8: for the diff view */
void ui_notes_save(void *doc, void *obj);       /* F8: into the session's JSON (yyjson_mut_doc, its object) */
void ui_notes_load(void *val);                  /* and back (a yyjson_val array) */
/* the folds a view keeps across runs (session.c "folds"): pointers to its flags, at most cap, in a fixed order */
int ui_thread_list_folds(bool **out, int cap);  /* waiting, pinned, snoozed, archived */
int ui_git_folds(bool **out, int cap);          /* the Git view's groups */
int ui_branch_folds(bool **out, int cap);       /* the branch card's Local, Remote, Tags */
void ui_notes_test(int64_t thread, int64_t root, int *total, int *sent, int *resolvable_n);   /* self test */
void ui_notes_test_resolve(int64_t thread, int64_t root);                    /* a note clicked: its change for the diff to select, -1 none */
void ui_notes_test_add(const char *text);        /* self test: a note on the selected change */
void ui_notes_test_send(void);                   /* self test: as "Send to the agent" */
void ui_git_open_file(int i);                     /* changed file i, in the diff tab */
void ui_diff_tab(cui_ctx *ui);                   /* the diff tab's content */
void ui_files_tree(cui_ctx *ui);                  /* the sidebar's files view */
void ui_files_expand(int64_t root, const char *path);
int ui_badge_color(const ui_project *pr);        /* sidebar.c: Winc's color for the project's badge */
void ui_files_new(int64_t root, bool dir);       /* a name field in the tree for a new file or folder */
void ui_files_op_done(int64_t root, int op, bool ok, const char *path, const char *error);   /* EV_FILE_OP */
void ui_files_locate(int64_t root);
void ui_files_test_new(int64_t root, const char *folder, const char *name);
void ui_files_test_rename(int64_t root, const char *from, const char *to);
void ui_files_test_trash(int64_t root, const char *path);
int ui_files_test_sticky(const char **top);
bool ui_files_test_cut_row(cui_ctx *ui, float *x, float *y);   /* self test: a tree row half under the Outline header */
void ui_files_test_hovers(cui_ctx *ui, int *rows, bool *head);
float ui_files_test_fold(const char *path);
void ui_files_test_toggle(int64_t root, const char *path);   /* self test: a folder's opening, 0..1, last frame */
int ui_files_test_open(void);
void ui_files_refresh(void);                    /* the tree's folders asked again */
bool ui_files_test_listed(void);                /* self test: the tree's root is listed */
bool ui_files_test_has(const char *path);       /* self test: the tree lists path */
bool ui_files_test_row_point(const char *path, float *x, float *y);   /* self test: where a path's tree row is */                                 /* self test: folders open in the tree */            /* self test: tree rows and the header painted hovered */
void ui_files_test_scroll(cui_ctx *ui, float y);              /* the file shown: its folders opened, scrolled to */   /* opens a folder of the tree (self test) */
void ui_files_open(int64_t root, const char *path); /* reads the file into the preview */
void ui_file_view(cui_ctx *ui);                   /* the previewed file, filling its tab */
void ui_editor_view(cui_ctx *ui, int64_t root);   /* the previewed text in the editor (editor.c) */
bool ui_editor_shows(void);
int ui_editor_lines(void);
void ui_editor_first_line(char *out, size_t cap);
bool ui_editor_input(cui_ctx *ui, const cui_input_event *e);   /* keys and text while the editor has the keyboard */
void ui_editor_saved(int64_t root, const char *path, bool ok);   /* EV_FILE_SAVED */
bool ui_editor_dirty(int64_t root, const char *path);          /* the open file has unsaved edits */
void ui_editor_test_edit(int line, const char *text);
void ui_editor_test_insert(int line, const char *text);   /* self test: typed, not saved */
int ui_editor_test_park_max(int n);   /* self test: the park area this small (A3); returns how many were pushed out since the last call */
void ui_editor_test_find(const char *q, const char *repl, int *found, int *left);   /* self test */
void ui_editor_test_find_open(const char *q);   /* bench: the find bar open on q */
void ui_editor_test_find_frame(const char *q);   /* self test: the bar open on q, searched the frame's way */
int ui_editor_test_find_count(bool *out);        /* self test: its matches (-1: not for this query), *out a search out */
void ui_editor_test_undo(void);
const char *ui_editor_test_lang(const char *name, const char *word, bool *keyword);   /* Y5: its language's id; word a keyword of it */
bool ui_editor_contains(const char *s);
bool ui_editor_focused(void);
void ui_editor_focus_next(void);
/* the status bar's document items; false when no text is shown */
typedef struct { int line, col; size_t selected; bool crlf, tabs, read_only, can_lock; int indent; const char *language; int errors, warnings; } ui_doc_status;   /* errors, warnings: lint's */
bool ui_editor_status(ui_doc_status *s);
void ui_editor_toggle_lock(void);
const yc_symbol *ui_editor_symbols(int *n);      /* the open document's symbols (syntax/symbols.c), cached */
/* 完整符号表供跳转、补全使用。大纲只过滤自己的可见行。 */
typedef struct {
    yc_symbol *symbols;
    int count;
    bool *closed;
    int *rows, nrows;
    bool nested, expanded;
} ui_outline;
ui_outline *ui_editor_outline(void);
bool ui_outline_branch(const ui_outline *tree, int i);
void ui_outline_toggle(ui_outline *tree, int i);   /* -1 切换整棵树 */
int ui_editor_caret_line(void);
bool ui_editor_name_at_caret(char *out, size_t cap, const yc_language **lang, const char **path);
char *ui_editor_text(size_t *n);
void ui_editor_test_caret(int line, int col);
int ui_editor_caret_paints(void);
void ui_editor_test_select(int l0, int c0, int l1, int c1);   /* self test */
bool ui_editor_test_fold_point(int line, float *x, float *y);   /* self test: where a line's fold arrow is */   /* self test: frames that painted the caret */
void ui_editor_test_comment(void);
void ui_editor_test_scroll(int line);
void ui_editor_test_reveal(void);          /* self test: the caret brought into view next frame */
bool ui_editor_test_view(double *sy, double *sx, float *text_w, float *view_h, float *caret_x);   /* self test: the scroll both ways */
double ui_editor_top_line(void);           /* this pane's editor: the line at the top of its view (fraction scrolled past), -1 none */
void ui_editor_scroll_line(double line);   /* and the view moved to show that line at the top */
void ui_editor_test_fold(bool fold);
void ui_editor_test_fold_moving(bool fold);
bool ui_editor_test_fold_motion(void);
int ui_editor_rows(void);
bool ui_editor_opening(void);
enum { ED_SAVE, ED_FIND, ED_REPLACE, ED_COMMENT, ED_FOLD, ED_UNFOLD, ED_DEFINITION, ED_USAGES, ED_SELECT_NEXT, ED_BOOKMARK, ED_FORMAT, ED_COPY_REFERENCE };
bool ui_editor_run(int what);
void ui_editor_formatted(int64_t root, int seq, const char *path, const char *text, const char *err);   /* EV_FORMATTED */
int ui_editor_bookmarks(const size_t **lines);           /* the open document's bookmarked lines, from 0, in order */
void ui_editor_line_text(size_t line, char *out, size_t cap);   /* a line's text without its indent */
bool ui_editor_test_bookmark(size_t line);               /* self test: toggle one; whether the line has one now */
void ui_editor_test_format(void);
bool ui_editor_test_drew(cui_ctx *ui, const char *path, char *first, size_t cap);   /* self test: that file drawn this frame or the last, its first line then */
#define YC_EDITOR_SLOTS 4   /* the editor's panes (editor_internal.h YC_EDITORS) */
long ui_editor_find_runs(void);
int ui_editor_problems(const yc_problem **out);   /* the open file's problems as shown (lint), by line */
const char *ui_editor_problem_text(const yc_problem *pr);
void ui_editor_test_next_problem(void);   /* self test: F8 (lint) */
bool ui_editor_test_problem_point(cui_ctx *ui, float *x, float *y);   /* self test: the middle of the first problem's span on screen */
bool ui_editor_test_card_open(cui_ctx *ui);                           /* self test: the problem's hover card is open */
bool ui_editor_test_fix(void);            /* self test: "Fix the problems" */   /* self test: the find bar's searches run so far (U12) */
void ui_editor_test_filter(const char *q, bool only);
bool ui_editor_test_menu_open(cui_ctx *ui);

/* the shortcut table (keys.c): what menus, the command palette and tooltips show */
enum { UI_K_NONE = 0, UI_K_NEW_THREAD, UI_K_GO_TO_FILE, UI_K_COMMANDS, UI_K_FIND_IN_FILES, UI_K_TERMINAL, UI_K_SPLIT, UI_K_CLOSE_TAB,
       UI_K_THREADS, UI_K_VIEW_FILES, UI_K_VIEW_SEARCH, UI_K_VIEW_GIT, UI_K_CHANGES, UI_K_FILES_BESIDE, UI_K_COMMIT,
       UI_K_SAVE, UI_K_FIND, UI_K_REPLACE, UI_K_COMMENT, UI_K_FOLD, UI_K_UNFOLD, UI_K_DEFINITION, UI_K_USAGES,
       UI_K_SELECT_NEXT, UI_K_BOOKMARK, UI_K_BOOKMARKS, UI_K_FORMAT, UI_K_CUT, UI_K_COPY, UI_K_PASTE, UI_K_COPY_REFERENCE,
       UI_K_UNDO, UI_K_REDO, UI_K_SELECT_ALL, UI_K_SETTINGS, UI_K_BACK, UI_K_FORWARD, UI_K_NEXT_PROBLEM, UI_K_PREV_PROBLEM, UI_K_RENAME,
       UI_K_SUGGEST, UI_K_BLOCK_COMMENT,
       UI_K_DOCK, UI_K_NEXT_WAITING, UI_K_PROJECT_1, UI_K_PROJECT_2, UI_K_PROJECT_3, UI_K_PROJECT_4, UI_K_PROJECT_5,   /* batch 14 (dock.c) */
       UI_K_PROJECT_6, UI_K_PROJECT_7, UI_K_PROJECT_8, UI_K_PROJECT_9,
       UI_K_ZOOM_IN, UI_K_ZOOM_OUT, UI_K_ZOOM_RESET,   /* the interface's size (PREF_UI_ZOOM) */
       UI_K_COUNT };
const char *ui_keys(int k);                      /* "⇧⌘P" (macOS) or "Ctrl+Shift+P"; NULL for none (UI_K_NONE) */
const char *ui_tip(const char *label, int k);    /* "label  keys", for a tooltip */
const char *ui_key_name(int k);                  /* what the shortcut does, in the current language; NULL none */
/* F4: the binding in force (the person's, else the default) */
cui_key_combo ui_key_combo(int k);
bool ui_key(cui_ctx *ui, int k);                 /* its binding pressed this frame (a view's shortcut); never while recording */
int ui_key_match(int mods, cui_key key, const int *among, int n);   /* the command of among bound to it (the editor's keys), UI_K_NONE */
int ui_key_conflict(int k);                      /* another of its scope with the same binding, UI_K_NONE none */
bool ui_key_is_own(int k);                       /* the person chose it */
void ui_key_set(int k, cui_key_combo c, bool reset);   /* chosen (CUI_KEY_NONE: none), or back to the default; saved */
void ui_key_text(cui_key_combo c, char *out, size_t cap);   /* "cmd+shift+n" */
void ui_key_display(cui_key_combo c, char *out, size_t cap);
bool ui_key_parse(const char *s, cui_key_combo *out);
void ui_keys_load(const char *json, size_t n);   /* settings.c: "keys.bindings" */
void ui_keys_recording(bool on);                 /* the settings' recorder has the keyboard */
bool ui_key_capture(cui_ctx *ui, cui_key_combo *out, bool *cancel);
int ui_settings_test_conflicts(void);            /* settingsview.c, self test: rows in conflict */   /* the combination pressed this frame (the recorder) */
int ui_chat_test_bg_output(void);   /* self test (F5): the open background task's output bytes, -1 none */
int ui_chat_test_bg_command(void);  /* self test: the opened background task's command bytes shown last, -1 none */
const char *ui_chat_test_bg_command_text(void);   /* and its start ("$ " and the command) */
void ui_chat_test_bg_open(int64_t thread, const char *id);
void ui_chat_test_find(const char *q);   /* self test (F3): the conversation's ⌘F with this query */
int ui_chat_test_find_hits(int *cur);
void ui_chat_test_find_next(void);
int ui_thread_list_test_content(void);    /* self test (F3): the search's rows found in conversations */
void ui_thread_list_test_open_hit(void);   /* the first opened as if clicked */
void ui_editor_test_ask(void);   /* self test: Ask the agent about the selection */   /* a command palette entry on the focused document */
void ui_set_theme_mode(cui_ctx *ui, int mode);   /* sidebar.c: 0 light, 1 dark, 2 the system's */
extern int ui_theme_mode;
bool ui_editor_has(int64_t root, const char *path);
const char *ui_editor_base(int64_t root, const char *path);   /* its text as on disk, while a document has it */
/* the document's text as it is now (unsaved edits too), open in a pane or parked: flattened once per
 * change and kept; key changes with it. NULL: no document for the file (or one too large, mapped) */
const char *ui_editor_live_text(int64_t root, const char *path, size_t *len, uint64_t *key);
void ui_editor_use(int slot);
void ui_editor_frame_begin(void);
void ui_editor_flush_backups(void);   /* main.c, on quit */   /* main.c, each frame: the keyboard only for editors drawn again */       /* the editor the calls below are for: each pane that shows a file has one */
int ui_editor_slot(void);
void ui_editor_release(int slot);   /* its pane closed */
void ui_editor_move(int from, int to, int64_t root, const char *path);   /* a file's tab moved to another pane: its edits go along */
bool ui_editor_view_held(cui_ctx *ui);     /* the pane's document as it was, no input: false none */
void ui_editor_view_idle(cui_ctx *ui, const ui_tab *tab);   /* a pane without the focus: the file it last showed, as it was */

/* panes.c: the main card's split tree; one editor slot per leaf */
#define YC_PANES 4
int ui_panes_count(void);
int ui_pane_focused(void);
int ui_pane_tab(int leaf);                      /* the tab the leaf shows, -1 none */
void ui_pane_show(int tab);
bool ui_pane_in_top_row(int leaf);
int ui_panes_top_row(int *leaves, float *shares);
int ui_pane_split(int leaf, int side, int tab);  /* side 0 right, 1 below, 2 left, 3 above */
void ui_pane_move(int tab, int leaf);
void ui_panes_prune(void);
void ui_panes_save(char *out, size_t cap);
void ui_panes_load(const char *text);
void ui_panes_draw(cui_ctx *ui, void (*leaf_fn)(cui_ctx *, int));
cui_rect ui_pane_rect(int leaf);
int ui_pane_at(cui_vec2 m, int *side);
void ui_split_active(void);
/* bench.c: the performance budgets (YCODE_BENCH) */
void ui_bench_frame_done(double seconds);
bool ui_bench_step(cui_ctx *ui);
long ui_diff_lex_runs(void);   /* diffs colored on the UI's own thread (model.c, U11) */
bool ui_bench_restore(cui_ctx *ui, double started);   /* YCODE_BENCH=restore, each frame: true when it reported */
void ui_bench_file_opened(double at);
/* codeblock.c: a code block in the conversation (fold: lines shown before "Show all", 0 all) */
void ui_code_view(cui_ctx *ui, const char *id, const char *lang, const char *code, int len, int fold);
int ui_code_test_wide(cui_rect *view, float *x);   /* self test: blocks drawn wider than their view since asked (then 0), the last one's view and sideways offset */
bool ui_markdown_code(cui_ctx *ui, void *user, const char *lang, const char *code, int len, int index);   /* cui_markdown's code_block */
/* views/update.c: the in-app update (RK_UPDATE): its dialogs over the window, its section of the About page */
void ui_update_frame(cui_ctx *ui);
void ui_update_about(cui_ctx *ui);
void ui_update_test_state(char *state, size_t ns, char *version, size_t nv);
bool ui_update_test_dialog(void);
/* views/translate.c (docs/design/agent/translation.md TR6) */
int64_t ui_reply_completed_at(const ui_thread *t, const ui_item *it);
void ui_reply_actions(cui_ctx *ui, ui_thread *t, ui_item *it, int turn);   /* 没有最终正文时传本轮提问，只显示本轮操作。 */
const char *ui_translate_lang(void);   /* translation.language, else the interface's ("zh-CN") */
/* under a message of the person's translated before it was sent (translation-send.md TS8): how it went, the text sent */
bool ui_has_sent_translation(const ui_item *it);
void ui_sent_translation(cui_ctx *ui, ui_thread *t, const ui_item *it);
bool ui_sent_translating(const ui_thread *t);   /* its last message is being translated before it goes */
int ui_sent_test_state(const ui_thread *t, const ui_item *it, const char **text);   /* self test: YC_SEND_*, -1 none */
void ui_translate_test_open(int64_t thread, int seq, bool open);
void ui_translate_test_stop(int64_t thread, int seq);
int ui_translate_test_state(int64_t thread, int seq, const char **text);   /* KIT_TR_*, its text */
/* views/toolview.c: a tool's detail (its item's, core/agent/tooldetail.h). The summary's strings point into a parse
 * kept for the item's version: use them this frame. False: the item has none */
typedef struct {
    const char *about, *line;      /* the agent's words for it; the command */
    bool exit_known, interrupted;
    int exit;
    long ms;                       /* -1 not known */
    int files, diffs, added, removed;
    const char *read_path;         /* a read: its file, from its first line (1 based; 0 not said), lines of total (0 not said) */
    long read_from, read_lines, read_total;
    const char *pattern, *search_in; /* a search: what for, where; found its files (-1 not said) */
    long found;
    const char *url, *query;       /* a fetch: its url or a web search's query, its status (0 not said) */
    int code;
} ui_tool_summary;
bool ui_tool_sum(const ui_thread *t, const ui_item *it, ui_tool_summary *s);
/* its card opened: the command whole, each file's diff (false: nothing to draw from it, draw the raw input). *output_too:
 * the tool's own output goes under it too (not under an edit's diff, unless it failed) */
bool ui_tool_body(cui_ctx *ui, const ui_thread *t, const ui_item *it, bool *output_too);
bool ui_tool_ask_body(cui_ctx *ui, const ui_thread *t, const ui_item *it);   /* the approval card's: the command or the diffs */
/* a tool's input as rows of name and value (an MCP tool's arguments), when it is a JSON object; false otherwise */
bool ui_tool_input(cui_ctx *ui, const ui_thread *t, const ui_item *it);
void ui_tool_test_counts(int *cmds, int *diffs, int *asks);                  /* self test: bodies drawn from a detail, so far */
void ui_tool_test_more(int *reads, int *searches, int *fetches, int *inputs); /* self test: and these */
float ui_tool_test_cmd_width(void);                                          /* self test: the widest command block laid out */
void ui_chat_test_open_tools(bool on);   /* self test: every tool row open */
int ui_chat_test_live_tails(void);       /* self test: frames a running command's last lines were drawn in */
const char *ui_chat_test_detail_row(void);   /* self test: the last row whose words came from its detail */
/* views/diagram.c: a ```mermaid diagram drawn (false: a kind not drawn, or it does not parse: the block stays code);
 * max_w 0: the width there is */
bool ui_mermaid_view(cui_ctx *ui, const char *id, const char *code, int len, float max_w);
void ui_diagrams_frame(void);   /* each frame, before the views */
int ui_diagrams_test(int *boxes);   /* self test: diagrams drawn last frame, the boxes of the largest */
const cui_syntax_span *ui_code_spans(const char *lang, const char *code, int len, int *count);
void ui_term_at_folder(int64_t root, const char *dir);
void ui_side_more(cui_ctx *ui, int64_t root, const char *path, void (*items)(cui_ctx *,int64_t,const char *));
void ui_side_result(const yc_msg *m);
void ui_side_dialogs(cui_ctx *ui);
void ui_side_item(cui_ctx *ui,int64_t root,int op,const char *label,const char *paths,const char *arg,const char *field);
const char *ui_side_label(const char *pair);
void ui_side_action(int64_t root, int op, const char *title, const char *paths, const char *arg, const char *field);
void ui_side_confirm(int64_t root, const char *title, const char *details, void (*apply)(int64_t, const char *), const char *value);
void ui_side_copy(cui_ctx *ui, int64_t root, const char *paths);
void ui_side_git(cui_ctx *ui, int64_t root, const char *paths, bool ignored);
void ui_search_folder(cui_ctx *ui, const char *path);
void ui_files_show_path(cui_ctx *ui, int64_t root, const char *path);
void ui_search_dialog(cui_ctx *ui);
#define SIDE_LABEL(zh,en) ui_side_label(zh "\0" en)
void ui_search_replace_all(int64_t root);                     /* searchview.c */
void ui_search_replaced(const yc_msg *m);                     /* EV_REPLACED */
int ui_search_test_replaced(void);
void ui_search_test_replace(int64_t root, const char *repl);
bool ui_git_test_stage(int i, bool staged);   /* gitview.c, self test */
void ui_git_test_pick(int pick, float *seen_min, bool *mixed);   /* self test: show a partly staged file's other part (-1 only report); how faint its diff got since, whether the file was shown partly staged */
void ui_tabs_test_pick(int i);                 /* tabs.c, self test: the tab as clicked in its strip */
bool ui_chrome_test_status_file(void);         /* chrome.c, self test: the status bar had a file's items last frame */
bool ui_git_test_review(bool *revert_shown);   /* the review bar was built last frame; with Undo this turn */
void ui_git_test_review_click(int which);      /* 0 Accept, 1 Undo, 2 Continue, as a click next frame */
int ui_git_test_review_wt(void);   /* self test: the review bar's worktree buttons (1 apply, 2 the merge's) */
void ui_git_test_tree_open(int row);   /* self test: a worktree row's "Open" pressed */
void ui_git_test_tree_back(int row, int what);   /* self test: a worktree row's menu: YC_WT_APPLY / _UPDATE */
bool ui_git_test_tree_open_shown(void);
void ui_git_test_tree_hover(int row);   /* self test: this row drawn hovered (-1: none) */
int ui_git_test_tree_row(const char *path);
void ui_palette_open(cui_ctx *ui);   /* picker.c: ⇧⌘P, the picker on its commands */
void ui_menubar_frame(cui_ctx *ui);   /* picker.c: the commands as macOS menus (L7), a pick run; each frame */
unsigned ui_chat_test_card_frames(void);                 /* chat.c, self test: frames the request card was built in */
void ui_chat_test_card_fit(cui_rect *card, cui_rect *area, cui_rect *body);   /* chat.c, self test: the request card, the conversation's area, the card's scrolled body (last laid out) */
int ui_chat_test_asks_answered(void);                    /* requests answered from the card */
const char *ui_chat_test_group(int *built);             /* the last tool run's row as built; runs built last frame */
const char *ui_chat_test_idle(void);
int ui_chat_test_background(void);                         /* background tasks listed when the list was last open */
int ui_chat_test_background_timed(void);                   /* of them, those showing how long they have run */
int ui_chat_test_background_limited(void);                 /* ... and their time limit */
int ui_chat_test_background_ended(void);                   /* those just ended, shown with how */
void ui_chat_test_bg_stop_click(int64_t thread, const char *id);   /* as a background task's stop clicked once */
bool ui_chat_test_bg_stop_asking(void);                    /* its stop asks for the second click */
void ui_chat_reveal(ui_thread *t, int seq);                 /* the conversation goes to that item (a sub-agent's card), open */
void ui_chat_open_agent(ui_thread *t, int seq);             /* a sub-agent: its conversation beside this one (else its card, open) */
int ui_chat_test_sub_items(void);                           /* items built in the sub-agent conversation beside, last frame */
void ui_notify_terminal(int64_t root, int slot, const char *title, const char *body);   /* view.c: a terminal program's notification */
bool ui_notify_away_test(void);   /* view.c: a self test's sink set: nobody counts as looking */
void ui_notify_test(void (*sink)(const char *id, const char *title, const char *body, bool ask));   /* self test: posts to sink */
void ui_notify_test_answer(const char *id, int action);    /* self test: as if answered on the notification (YC_NOTIFY_*) */
cui_rect ui_chat_test_queue_edit(void);
int ui_chat_test_queued(void);                              /* queued messages drawn after the conversation, last frame */
void ui_git_test_write_message(int64_t root);              /* self test: as "Write it with AI" */
void ui_thread_list_test_mark(int64_t thread, int what, int64_t value);   /* self test: pin, archive, snooze as the menu would */
void ui_thread_list_test_undo(void);
void ui_thread_list_test_search(const char *q);
int ui_thread_list_test_found(void);
int ui_thread_list_test_sent(void);                   /* J55: "sent by" heads drawn so far (self test) */
void ui_thread_list_test_more(int64_t project, const char *q);   /* self test: that project's "N more…" as clicked (-1: its popover closed), q its search (NULL none) */
int ui_thread_list_test_more_listed(void);   /* the rows its popover lists, -1 not open */
int ui_thread_list_test_more_built(void);    /* the rows it built last frame (only those in view) */
bool ui_thread_list_test_listed(const ui_thread *t);
int ui_chat_test_sent_cards(void);
const char *ui_status_test_limits(void);
bool ui_status_test_limits_high(void);                    /* the status bar's usage limits as last built */
const char *ui_status_test_limits_detail(void);           /* their tooltip: every window, a line each */
bool ui_composer_test_command(ui_thread *t, const char *text);   /* self test: one of ycode's own commands typed and sent */
void ui_composer_test_follow_up(ui_thread *t, bool steer);  /* self test: the draft sent while the agent works */
void ui_chat_test_agents(int *rows, int *in_view, int *open); /* last frame: the list's sub-agent rows, the card gone to on screen, cards open */
const char *ui_chat_test_phrase(const ui_item *it);       /* a tool row's words as it shows them */
void ui_composer_attached(int64_t thread, int64_t project, int seq, const char *path, const char *error);   /* EV_ATTACHED */
const char *ui_composer_test_model_label(void);
void ui_composer_test_provider(const char *id);   /* 自测：点左侧图标，不点具体模型 */
void ui_composer_test_open_models(const char *query);   /* the model menu opened with query typed; NULL closes it */
int ui_composer_test_slash(void);                           /* rows of the "/" list last frame */
void ui_composer_test_paste_png(ui_thread *t, unsigned char *png, size_t n);
void ui_composer_test_paste_raw(ui_thread *t, unsigned char *raw, size_t n, int format);   /* U19: CUI_CLIP_* bytes */
cui_rect ui_composer_test_who_rect(void);           /* composer.c, self test: the @ list's second role or agent row */
int ui_composer_test_mention_who(void);              /* composer.c, self test: roles and agents in the @ list */
bool ui_composer_test_mention_accept(ui_thread *t);   /* composer.c, self test: Return taken by the @ list */
void ui_composer_test_send(ui_thread *t);                                        /* as the send button */   /* a picture as pasted (png handed over) */            /* composer.c: "model · level" as last built */
int ui_chat_test_driven_rows(void);   /* self test: the activity bar's rows of driven threads built last frame */
int ui_chat_test_sub_list(void);   /* self test: rows of the panel's children list built last frame (J19) */
bool ui_chat_test_driven_tokens(void);   /* self test: a child's row showed its tokens */
bool ui_chat_test_sent_card_meta(void);   /* self test: a dispatch card showed its time or tokens (J19) */
int ui_chat_test_named_avatars(bool reset);   /* self test: "@" chips drawn with a role's avatar */
bool ui_composer_test_direct_hint(void);
bool ui_composer_test_wt_no(void);
bool ui_chrome_test_status_wt(void);   /* self test: the status bar's branch shown as a worktree's (step 3) */   /* self test: the draft's folder cannot make a worktree (RK_WTCAN), so said */   /* self test: "ycode gives this to X directly" shown last frame (J12) */
void ui_composer_test_pick(ui_thread *t, const char *category, int k);   /* a config choice made as the composer would */                       /* the empty thread's line as last drawn */
void ui_composer_test_pick_other(ui_thread *t, const char *agent, const char *model);   /* another agent's model, as its menu item */
void ui_chat_test_toggle_group(int64_t thread);         /* the thread's last run opens or closes as a click would */
/* 项目列表、图标和切换入口由 Dock 和工作台两个标题共用。 */
enum { UI_DOCK_RAIL = 1, UI_DOCK_BOTTOM, UI_DOCK_COMPOSER, UI_DOCK_TOP };
#define UI_DOCK_CARD_DELAY 0.3
bool ui_dock_card(cui_ctx *ui, const ui_project *project);
ui_thread *ui_dock_sessions(cui_ctx *ui, int64_t project, const ui_thread *parent);
int ui_dock_session_state(const ui_thread *t);
void ui_dock_dot(cui_ctx *ui, cui_vec2 at, int state, float fade, float pulse);
void ui_dock_project_items(cui_ctx *ui, const ui_project *cur);
void ui_project_tile(cui_ctx *ui, const ui_project *p, kit_tile *t, bool hovered, cui_color under);
bool ui_dock_composer_begin(cui_ctx *ui);             /* 在输入框上沿留出圆点行，返回 true 时需结束这一列 */
cui_rect ui_dock_test_composer(void);
bool ui_sidebar_floats(cui_ctx *ui, float rail);     /* dock.c: the sidebar floats over the main column (rail: its width taken first) */
int ui_dock_mode(cui_ctx *ui);                       /* which this frame */
void ui_dock_rail(cui_ctx *ui);                      /* the rail's column (nothing when it does not show) */
float ui_dock_rail_width(cui_ctx *ui);               /* its width now (opening, closing: on the way) */
int ui_dock_test_rail(cui_ctx *ui);                  /* self test: tiles prepared last frame, 0 when it was not built */
bool ui_dock_test_card(void);                        /* self test: its hover card open, as the rail saw it */
cui_rect ui_dock_test_hover(bool rail);              /* 自测：卡片对应的图标实际边界 */
bool ui_dock_test_bottom_card(void);                 /* self test: the bottom Dock's hover card open, as it saw it */
cui_rect ui_dock_handle(cui_ctx *ui, cui_rect bar);   /* 返回底部圆点占用的区域 */
void ui_dock_layer(cui_ctx *ui);
bool ui_dock_visible(void);
int ui_dock_test_menu_kept(void);                    /* self test: frames the bottom Dock stayed open with a tile's menu open */
bool ui_dock_test_bottom(int *tiles, float *width, bool *handle);   /* self test: open last frame; its tiles, width; the handle shown */
cui_rect ui_dock_test_rect(void);                    /* self test: the open Dock's rectangle */
double ui_dock_test_build_ms(void);                  /* self test: the open Dock's longest build since the last call */
int ui_dock_test_pings(void);                        /* self test: the handle's pings since the last call */
void ui_dock_key_open(cui_ctx *ui);                  /* UI_K_DOCK */
void ui_dock_next_waiting(void);                     /* UI_K_NEXT_WAITING */
void ui_dock_project(int place);                     /* UI_K_PROJECT_1..9 */
void ui_frame_row(cui_ctx *ui, cui_box *b);          /* chrome.c: the row of the rail and the sidebar's split */
void ui_workbench(cui_ctx *ui);
void ui_frame_sidebar_split(cui_ctx *ui, ui_split_opts *o);   /* the sidebar's card beside the main column */
void ui_frame_sidebar_top(cui_ctx *ui);                       /* the sidebar's bar, or room under the title bar */
void ui_frame_term_split(cui_ctx *ui, ui_split_opts *o);      /* the content's card over the terminal's */
void ui_frame_term(cui_ctx *ui);                              /* the terminal panel in its card */
void ui_frame_main_top(cui_ctx *ui);                          /* 隐藏侧栏后的窗口导航 */
void ui_aside_view(cui_ctx *ui);                              /* the files, search or Git view */
void ui_aside_bots(cui_ctx *ui, float turn, float body);
void ui_bench_order_frame(cui_ctx *ui);
void ui_bench_section_background(cui_ctx *ui, int section);
bool ui_bench_dragging(void);
bool ui_section_divider(cui_ctx *ui, const char *id, bool enabled, float start, float min, float max, float *saved);
void ui_bench_sections(cui_ctx *ui);
float ui_sidebar_test_threads_height(void);
void ui_bench_thread_header(cui_ctx *ui, float turn);
void ui_bench_file_header(cui_ctx *ui, float turn);
void ui_bench_outline_header(cui_ctx *ui, float turn);
void ui_outline_rows(cui_ctx *ui, cui_size height);
void ui_outline_tools(cui_ctx *ui);
float ui_bench_file_header_height(cui_ctx *ui);
const char *ui_bench_query(void);
void ui_bench_close_search(void);
bool ui_bench_search_key(cui_ctx *ui);
void ui_tree_tools(cui_ctx *ui, int64_t root);
/* 工作台中央会话与右侧面板 */
void ui_workspace_card(cui_ctx *ui, cui_box *b);                  /* the card; what the page needs this frame */
void ui_workspace_split(cui_ctx *ui, ui_split_opts *o);           /* the page beside the panel */
void ui_workspace_chat(cui_ctx *ui);                              /* the conversation */
void ui_panel_head(cui_ctx *ui);                             /* the panel's bar */
void ui_panel_body(cui_ctx *ui, cui_box *b);
void ui_panel_content(cui_ctx *ui);                          /* 文件、改动或终端 */
void ui_workspace_picker(cui_ctx *ui);                            /* quick open over the card */
void ui_panel_toggle(void);
bool ui_panel_has_tab(void);                            /* workspace.c: the panel has a file's or a diff's tab to show */
void ui_panel_show_changes(ui_thread *t, int turn);    /* the panel open on the thread's diff tab (turn 0: every change) */
void ui_panel_changes_button(cui_ctx *ui, ui_thread *t);
const char *ui_workspace_test_drew(void);
int ui_workspace_test_squeezed(void);   /* self test: frames with the panel half way to or from maximized since the last call */
float ui_workspace_test_squeeze_span(void);   /* self test: how far the panel's left end moved on those frames */
void ui_main_panes(cui_ctx *ui);                        /* view.c: the panes and their tabs' content */
void ui_thread_list(cui_ctx *ui);                       /* threadlist.c: the list, filling its box */
cui_rect ui_theme_test_card(void);
int ui_wallpaper_transparency(void);
bool ui_wallpaper_begin(cui_ctx *ui);
cui_color ui_wallpaper_surface(cui_ctx *ui, cui_color bg);
void ui_wallpaper_release(cui_ctx *ui);
void ui_wallpaper_settings(cui_ctx *ui);
bool ui_theme_cards(cui_ctx *ui, const char *query, bool (*matches)(const char *, const char *));
void ui_theme_dialog(cui_ctx *ui);
void ui_langs_frame(void);                               /* lang/userlang.c: the languages plugins bring, the one chosen used, each frame */
int ui_langs(int i, const char **tag, const char **name);   /* how many there are, the i-th's tag and name */
const char *ui_langs_from(int i);                        /* the plugin ("owner/name") the i-th comes with */
const char *ui_language_tag(void);                       /* the interface's language, a plugin's when one is in use: "ja-JP" */
const char *ui_language_name(void);                      /* as its speakers write it */
int ui_langs_base(void);                                 /* the built-in language the one in use is based on; -1: none in use */
bool ui_langs_test(int *used, int *bad);                 /* self test */
void ui_language_apply(void);                            /* settings.c: the language in use, from the settings and the pack */
void ui_themes_frame(cui_ctx *ui);                       /* look/userthemes.c (S6): the user's themes, each frame */
const yc_theme_tokens *ui_themes_of(const char *plugin, int i);   /* a plugin's themes, the i-th; NULL past the last */
int ui_themes_bad(int i, const char **name, const char **why);   /* the files not loaded: their count; i < count fills name, why */
int ui_themes_more(void);                                /* the files left out past the limit */
/* views/roles.c (batch 8): RK_ROLES decoded, the settings' Roles page, the role's dialog */
typedef struct { char id[33], name[65], agent[129], icon[33]; int color; bool enabled, sessions, bot; } ui_role;   /* sessions (J7): used in other threads; bot (12-10): shown as a bot (off: a plain role) */   /* icon: an agent id whose mark it shows, "" its name's first character; color 1..YC_BADGE_COLORS, 0 by its id */
void ui_role_avatar(cui_ctx *ui, const ui_role *r, float cx, float cy, float d);   /* roles.c: its mark or first character on its color, d across */
void ui_role_kit_avatar(const ui_role *r, kit_avatar *out);   /* roles.c: its avatar for kit's chips, menu items and rows */
int ui_roles(const ui_role **out);
char *ui_named_in(const char *text);           /* composer.c, J10: the roles and agents "@Name" in it, ids a line each; NULL none */
const ui_role *ui_role_find(const char *id);   /* "role:<id>" or its id; NULL none (or deleted) */
/* msgcard.c (J60): a message from another thread drawn as cards in place of the bubble; false: it has none (an item of the
 * person's), drawn as before. ui_msgcard_is: its input is cards, not attached files */
bool ui_msgcard_item(cui_ctx *ui, ui_thread *t, const ui_item *it);
bool ui_msgcard_is(const ui_item *it);
float ui_msgcard_estimate(const ui_item *it, float width);   /* its cards' height before measured; 0 none */
int ui_msgcard_test_drawn(bool legacy);
void ui_roles_page(cui_ctx *ui);
void ui_role_delete_dialog(cui_ctx *ui);        /* roles.c, J7: a bot with a home, asked before it is deleted */
void ui_skills_page(cui_ctx *ui);                /* views/skillsview.c (batch 8 step 4) */
void ui_skill_staged(const yc_msg *m);           /* EV_SKILL_STAGED: its confirmation */
void ui_skill_dialogs(cui_ctx *ui);              /* "add a skill", its confirmation */
void ui_plugins_page(cui_ctx *ui);               /* views/pluginview.c: the marketplace, the plugins here */
void ui_plugin_staged(const yc_msg *m);          /* EV_PLUGIN_STAGED: asked about */
void ui_plugin_dialogs(cui_ctx *ui);             /* that, one's details, adding one, removing one */
void ui_plugin_run(int op, const char *what, int more);   /* CMD_PLUGIN: YC_PLUGIN_* */
void ui_plugin_test_page(int tab, const char *details_of, const char *query, int kind);   /* self test: the marketplace (0) or the ones here (1), one's details */
int ui_plugin_test_here(const char *id, char *version, char *update, char *bad, size_t cap);   /* 1 on, 0 off, -1 not here */
int ui_plugin_test_offers(void);
int ui_plugin_test_rows(void);
bool ui_plugin_test_busy(void);
const char *ui_plugin_test_market_state(void);
bool ui_plugin_test_staged(char *id, char *rights, size_t cap);
void ui_plugin_test_answer(bool yes);
int ui_plugin_test_use(const char *id, bool now);
const char *ui_plugin_test_program(const char *id);   /* its program: "running", ... */
bool ui_plugin_test_log(const char *has);
void ui_plugin_test_show(const char *log_of, const char *remove, bool data);
void ui_ago(int64_t then, int64_t now, char *out, size_t cap);   /* views/threadlist.c: "now", "5m", "2h", "3d", "1w" */
void ui_mcp_page(cui_ctx *ui);                   /* views/mcpview.c (batch 8 step 5) */
void ui_mcp_dialog(cui_ctx *ui);                 /* "add a server" / editing one */
int ui_mcp_test(int *claude);                    /* self test: library servers, Claude's own */
int ui_mcp_test_codex(void);   /* self test: Codex's own servers listed (J43) */
int ui_mcp_test_login(void);   /* self test: a login's state shown (J45) */
bool ui_mcp_test_http(const char *name);
void ui_mcp_test_login_start(const char *agent, const char *name);
bool ui_mcp_test_own_off(const char *cli, const char *name);
void ui_mcp_test_own_set(const char *cli, const char *name, bool on);
const char *ui_mcp_test_seen(const char *name);  /* J42: its last status seen, NULL none */
void ui_mcp_test_add(const char *name, const char *command, const char *env);
void ui_mcp_test_add_args(const char *name, const char *command, const char *args);   /* self test: a stdio server with arguments */
bool ui_skill_test_staged(char *name, size_t cap);   /* self test: one waits for its confirmation */
const char *ui_skill_test_update_diff(void);   /* self test: the update offered (its diff), NULL none */
void ui_skill_test_add(const char *source, bool project);
void ui_skill_test_add_for(const char *source, bool project, const char *role);   /* J33: role NULL everyone */
void ui_skill_test_enable(const char *name, bool on);   /* J32 */
bool ui_skill_test_off(const char *name);
void ui_skill_test_confirm(bool install);
int ui_skill_test_links_asked(void);       /* self test: links elsewhere the confirmation asks about */
bool ui_skill_test_row(const char *name, char *reported, size_t cap, bool *folder);   /* self test: a row, who reported it, whether it has a folder */
void ui_skill_test_replace_links(bool on);  /* self test: its checkbox */
int ui_skills_test(void);
void ui_role_dialog(cui_ctx *ui);
void ui_role_test_save(const char *name, const char *agent, const char *background);
void ui_role_open(const char *id);              /* roles.c: the bot's dialog */
void ui_role_panel(cui_ctx *ui, const char *role_id);   /* roles.c: the bot page's "Settings" */
void ui_role_test_open(const char *id);
void ui_role_test_bottom(void);
void ui_role_test_resave(const char *id, const char *name, bool sessions);
void ui_role_test_set_bot(const char *id, bool bot);
int ui_picker_test_plugins(void);
bool ui_picker_test_offers(int name);   /* picker.c, self test: the command (TR_*) is in the palette and the menus */
void ui_role_test_close(void);
int ui_role_test_avatars(bool reset);
int ui_role_test_choices(void);   /* self test: the open role dialog's model choices (its agent's reported ones; 0 typed) */   /* self test: role avatars drawn since the last reset */
const char *ui_role_test_start_label(void);   /* self test: mock Claude's "agent itself" row's model field */
void ui_storage_page(cui_ctx *ui);                       /* storageview.c: the settings' Storage page (worktree step 6) */
void ui_usage_page(cui_ctx *ui);                         /* usageview.c: the settings' Usage page (F11): each agent's usage limits */
void ui_usage_test(int *agents, int *windows);           /* self test: agents and windows shown last frame */
void ui_usage_kinds(void);                               /* usageview.c: RK_USAGE's and RK_USAGE_HEAT's decoding (model_res_kinds) */
void ui_usage_page_part(int part);                       /* the Usage page's part: 0 statistics, 1 quota */
void ui_usage_test_stats(int *tiles, int *bars, int *rank, int *days);   /* self test: what the statistics drew last frame */
void ui_usage_test_set(int range, int group);            /* self test: the range (0 day .. 4 all) and the grouping (-1 as it is) */
void ui_usage_test_period(int preset, bool open);        /* self test: a preset of the period's popover (3: the last 30 days; -1 none), the popover opened */
void ui_usage_test_quota(int *agents, int *windows, int *balances, int *auth, int *transient);   /* self test: the quota part last frame (sections, windows, balances, errors) */
void ui_usage_test_cli(int *answered, int *errors);   /* self test: CLI accounts with their own windows shown; CLI errors shown */
void ui_quota_money(double amount, const char *currency, char *out, size_t cap);   /* "¥86.20", "$12.50", "3.20 EUR" */
void ui_quota_window_name(const char *name, char *out, size_t cap);   /* "5h" → "5-hour window", "week Gemini" → "Weekly · Gemini" */
const char *ui_quota_summary(const char *agent);
void ui_quota_summary_of(const char *json, size_t n, char *out, size_t cap);   /* the same from a quota JSON */   /* a profile's quota in a few words (RK_QUOTA), "" none: the provider cards */
int ui_storage_test(int *loose);
int ui_editor_test_rename(void);                         /* editor/complete.c: F2, the uses selected */
void ui_editor_test_one_caret(void);
bool ui_editor_test_editable(void);                      /* the front editor is src/ren.py's, with its history */
const char *ui_editor_test_ghost(void);                  /* word completion's ghost this frame */
bool ui_editor_test_tab(cui_ctx *ui);                    /* Tab taking it */
int ui_editor_test_suggest(char *first, size_t cap);     /* editor/suggest.c: the completion list's rows shown (0 none), its first */
bool ui_editor_test_suggest_has(const char *label, const char *insert);   /* a row with that label (and insertion, NULL any) */
bool ui_editor_test_suggest_picked(char *label, size_t cap);   /* the row the arrows are on */
bool ui_editor_test_suggest_key(cui_ctx *ui, int key);   /* a key to it (up, down, Tab, Return, Esc): used */
bool ui_editor_test_key(cui_ctx *ui, int key, int mods);   /* editor.c: a key through the editor's handling */
bool ui_editor_test_char(cui_ctx *ui, const char *s);       /* typed text, a character at a time (pairs, as a person types) */
bool ui_editor_test_use(const char *name);               /* the editor whose path ends with name made the current one */
int64_t ui_storage_test_id(const char *path);
int64_t ui_storage_test_id_state(const char *path, int *state);                         /* self test: the worktree rows built, the loose folders listed */
void ui_files_test_csv(int *rows, int *cols);           /* files.c (F14), self test: the table's rows and columns as last built */
void ui_export_thread(ui_thread *t);                    /* actions.c (F9): its conversation as Markdown, to a file chosen */
void ui_new_bot(void);                                  /* bots.c: the dialog that makes one */
void ui_bot_dialog(cui_ctx *ui);
const ui_bot *model_bot(int64_t id);
const ui_bot *ui_bot_of_role(const char *role);   /* bots.c, J7: the home of that bot (role id), NULL none */
bool ui_bots_on(void);                           /* bots.c (12-10): the setting bots.enabled (off: only roles) */
bool ui_role_is_bot(const ui_role *r);           /* ...on, and r a bot, not a plain role (NULL: on) */
bool ui_bot_shown(const ui_bot *b);              /* ...on, and the home's role a bot (a home stays when it stops being one) */
bool ui_bot_auto(const ui_bot *b);               /* bots.c, J51: its auto mode is on */
bool ui_role_test_dispatch(const char *id);      /* roles.c, self test: a bot may send work out on its own */
void ui_role_test_auto_ask(bool on);             /* roles.c, self test: "turn auto mode on?" shown */
void ui_bot_arrived(const ui_bot *b);                   /* model.c's EV_BOT: one made from here, its draft opened */
void ui_bot_test_create(const char *name, const char *agent, const char *soul);   /* self test */
void ui_bot_test_close(void);
void ui_bot_test_close_autos(void);
void ui_bot_automations(int64_t bot);                   /* bots.c: its automations' dialog */
void ui_bot_memory(int64_t bot);                        /* botmemory.c: its memory's dialog */
/* botpage.c (docs/design/bot/page.md) */
float ui_main_width(cui_ctx *ui);                       /* workspace.c: the main card's width (not what grew past it) */
bool ui_panel_in_front(void);                        /* workspace.c: the panel is where the person is (M.panel_front, or it covers the page) */
void ui_workspace_test_press(bool panel);              /* self test: a press in the page or the panel, next frame */
const ui_bot *ui_bot_page_bot(const ui_thread *t);       /* the bot whose home t (or its draft) is in, NULL none */
const ui_bot *ui_bot_page_drawing(void);                 /* the bot whose page draws its conversation now (chat.c's header) */
void ui_bot_page_open(int64_t bot);                      /* its main conversation (or its draft) shown, the panel open */
void ui_bot_page(cui_ctx *ui, ui_thread *t, const ui_bot *b);
void ui_bot_page_header(cui_ctx *ui, ui_thread *t, const ui_bot *b);
bool ui_bot_page_panel_open(void);
void ui_bot_page_toggle(void);
bool ui_bot_page_clear(ui_thread *t);                    /* "/clear" in a bot's main conversation: a new one; false not one */
void ui_bot_page_dialogs(cui_ctx *ui);                   /* "start a new main conversation?", "give it a home?" */
void ui_bot_page_ask_home(const char *role_id);          /* a bot with no home picked in the sidebar */
void ui_bot_page_arrived(const ui_bot *b);               /* bots.c's EV_BOT: a home asked for, its page opened */
bool ui_bot_page_test_home_asked(void);
void ui_bot_page_test_make_home(void);
int ui_bot_page_test_tab(int set);                       /* self test: the panel's tab drawn last (set >= 0: that one next) */
void ui_bot_page_test_new_main(int64_t bot);
char ui_bot_page_test_drew(void);
int ui_bot_page_test_moving(void);                       /* frames its panel was on its way since asked */
const char *ui_bot_run_status_text(int status);
int ui_thread_list_test_bot_rows(void);
int ui_thread_list_test_bot_card(void);
int ui_bots_count(void);                                 /* threadlist.c: the sidebar's bots (with a home or not yet) */
int ui_bots_waiting(void);                               /* what waits for the owner across them */
float ui_bots_height(int most_rows);                     /* the list's height: its rows (at most most_rows) or the card */
void ui_bots_list(cui_ctx *ui, float h);                 /* the rows (or the card), scrolled past h; the header is the caller's */
void ui_bots_new(void);                  /* threadlist.c, self test: the Bots section's card drawn since asked */                  /* threadlist.c, self test: bot rows drawn since asked */          /* bots.c: an automation run's status in words */
void ui_bot_memory_dialog(cui_ctx *ui);
void ui_bot_memory_panel(cui_ctx *ui, int64_t bot);     /* the bot page's "Memory" */
bool ui_bot_memory_test(int64_t bot, int *facts, int *pending, int *history);   /* self test */
int64_t ui_bot_memory_test_row(int which, int i);       /* 0 a pending line's id, 1 a change's */
void ui_bot_memory_test_send(int op, int64_t row, const char *s1, const char *s2);
void ui_bot_memory_test_close(void);
void ui_bot_automations_dialog(cui_ctx *ui);
void ui_bot_automations_panel(cui_ctx *ui, int64_t bot);   /* the bot page's "Automations" */
bool ui_bot_test_automations(int64_t bot, int *n, int *runs, int *last_status);
int ui_bot_test_runs(const char *name, int status);
void ui_bot_test_edit(void);
int64_t ui_bot_test_auto_id(int i);
bool ui_term_setup(int64_t root, char *cmd, size_t cap, bool *wait, bool *agreed);   /* termpanel.c: run.json's worktree.setup */
void ui_term_setup_agree(int64_t root, const char *cmd);
void ui_setup_dialog(cui_ctx *ui);                       /* actions.c: asked before a new worktree runs it */
void ui_setup_test_agree(void);
bool ui_setup_test_asked(void);
void ui_conflicts_open(int64_t root, const char *path);   /* history.c (F7): a file's conflicts, resolved one by one */
void ui_conflicts_dialog(cui_ctx *ui);
int ui_conflicts_test_built(void);
void ui_forge_init(void);                               /* forge.c: pull requests and issues */
void ui_forge_tab(cui_ctx *ui);                         /* the tab in front (TAB_FORGE) */
void ui_forge_title(const ui_tab *t, char *out, size_t cap);
void ui_forge_done(const yc_msg *m);                    /* EV_GIT_DONE of a CMD_FORGE */
void ui_forge_reset(void);                              /* another core answers now */
void ui_forge_save(void *doc, void *obj);       /* the comments not sent, into the session's JSON (as ui_notes_save) */
void ui_forge_load(void *val);
void ui_patch_line(cui_ctx *ui, const char *s, int len);   /* a patch's line in its color, 18 high */
void ui_forge_test(int *rows, int *notes, int *built, int *checks, int *lines, bool *can_merge);
void ui_forge_test_go(int64_t root, const char *page);
void ui_forge_test_part(int64_t root, int part);
void ui_forge_test_list(int64_t root, int kind, int closed, const char *query);
void ui_forge_test_comment(int64_t root, const char *page, const char *text, bool send_it);
const char *ui_forge_test_draft(int64_t root, const char *page);
void ui_forge_test_merge(int64_t root, bool dialog_only, const char *oid, int number, int how);
void ui_tab_open_forge(int64_t root);                   /* tabs.c */
void ui_history_open(int64_t root);                     /* the recent commits, one's patch */
const char *ui_editor_test_blame(void);                 /* editor/blame.c: the caret line's blame summary last frame, "" none */
void ui_history_dialog(cui_ctx *ui);
int ui_history_test(int *patch_lines);
void ui_history_test_show(int i);
int ui_history_test_stashes(void);   /* self test: F7's stashes listed last frame */
void ui_history_test_stash(int op, const char *ref);   /* self test: CMD_GIT_STASH as its buttons send it */
void ui_history_test_show_ref(const char *ref);   /* self test: a stash's patch shown */

void ui_thread_list_counts(int *waiting, int *running, int *review);  /* what waits for you, runs, waits for review (the panel's header) */
void ui_thread_list_test_open(int64_t thread);          /* self test: the thread's row as clicked */
void ui_thread_list_test_answer(int64_t thread);        /* self test: the thread's row answers allow once */
void ui_thread_list_test_hover(int64_t thread);         /* self test: the thread's row drawn hovered (0 none) */
int ui_thread_list_test_answered(void);
void ui_editor_caret_drawn(float *drawn, float *target);
extern int ui_smooth_caret;   /* the caret slides when it moves: 0 off, 1 snappy, 2 gliding (Winc's smooth caret) */   /* a large file is being read */
void ui_editor_test_down(cui_ctx *ui);
const char *ui_editor_sticky(void);
void ui_editor_test_carets_below(cui_ctx *ui, int n);
void ui_editor_test_select_next(int times);
void ui_editor_test_type(cui_ctx *ui, const char *s);
void ui_editor_test_undo_one(void);
int ui_editor_carets(void);
bool ui_editor_test_bracket(long *a, long *b);
/* ---- go to definition, usages (nav.c), shown in the quick open card ---- */
void ui_nav_find(cui_ctx *ui, bool usages);      /* F12, shift F12: the name under the caret */
bool ui_nav_shown(void);
int ui_nav_count(void);                          /* results now */
void ui_nav_choose(int i);                       /* go to result i */
const char *ui_nav_title(void);
typedef struct { const char *path; int line, col, len; const char *text; bool here; } ui_nav_hit;
bool ui_nav_hit_at(int i, ui_nav_hit *h);
void ui_nav_close(void);
bool ui_nav_running(void);                /* the project's hits may still come (self test) */
void ui_nav_frame(void);                  /* the caret's line, -1 no document */
void ui_icon_symbol(cui_ctx *ui, float x, float y, int kind, cui_color c);   /* fileicons.c: the outline's marks */   /* the editor takes the keyboard when it next draws */
void ui_fit_text(cui_ctx *ui, cui_font font, float size, const char *text, float max, bool middle, char *out, size_t cap);   /* textfit.c */
void ui_distinct_folder(const char *path, const char *const *others, int nothers, char *out, size_t cap);
float ui_line_top(cui_ctx *ui, cui_font font, float size, float y, float lh);   /* fonts.c: Winc's code line placement */
float ui_icon_center_y(cui_ctx *ui, float size, float row_y, float row_h);   /* fonts.c: an icon level with the row's text */
float ui_text_top(cui_ctx *ui, cui_font font, float size, float row_y, float row_h);   /* fonts.c: Winc's text placement in a row */
bool ui_editor_selection_is(const char *s);
bool ui_editor_has_text(const char *s);                          /* self test: a disk change came in as one undoable step */            /* self test: type at a line's end, then save */
void ui_show_files(int64_t root);                 /* 在文件区跟随指定工作目录 */

const char *ui_lang_for(const char *path);       /* code highlighting by file extension */

bool ui_thread_busy(const ui_thread *t);

/* ---- fonts (fonts.c) ---- */

void ui_fonts_install(cui_ctx *ui);              /* once, after the window opens */
void ui_fonts_release(void);                     /* after the window is gone */
void ui_fonts_frame(cui_ctx *ui);                /* each frame before it is built: fonts for missing characters */
const char *ui_fonts_chinese(int medium);        /* the face in use, "" when none */
/* the editor's and the terminal's fonts (settings editor.fontFamily, terminal.fontFamily): family "" the default
 * (the system's code font; for the terminal the editor's). path and face: where it was last found; when that
 * no longer holds it, the installed families are looked through, and where it is now is written to found. */
enum { UI_FONT_CODE, UI_FONT_TERM };
enum { UI_FONT_OK, UI_FONT_PENDING, UI_FONT_MISSING, UI_FONT_FULL };   /* PENDING: the installed families still being listed */
int ui_fonts_use(cui_ctx *ui, int slot, const char *family, const char *path, int face, char *found, size_t found_cap, int *found_face);
int ui_fonts_status(int slot);
const char *ui_fonts_default_family(void);       /* the system's code font's family, "" CUI's own */
extern cui_font ui_term_face;                    /* what the terminal draws with */
/* fontlist.c: the font families installed here (system and user font folders), scanned on a thread of the window's own */
typedef struct { const char *name, *path; int face; bool mono; } ui_font_family;
void ui_font_families_scan(void);                /* starts a scan unless one runs or the last ended under a minute ago */
const ui_font_family *ui_font_families(int *n, bool *scanning);   /* sorted by name; NULL before the first scan ends */
const ui_font_family *ui_font_family_find(const char *name);       /* in the last scan, case-insensitively */
void ui_font_families_release(void);
typedef struct {
    int loaded;              /* faces loaded, the Chinese ones too */
    int found, missed;       /* characters a font was loaded for, and those no font has */
    double seconds, slowest; /* spent looking fonts up: in all, and in the slowest frame */
} ui_font_stats;
void ui_fonts_stats(ui_font_stats *s);

#endif
