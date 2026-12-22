/* YCODE_SELFTEST=<project dir> drives a real agent conversation through the UI
 * and writes screenshots to YCODE_SHOT_DIR, then quits. Use with RCODE_DATA_DIR. */
#ifndef YC_SELFTEST_H
#define YC_SELFTEST_H
#include <cui/cui.h>
#include <cui/cui_app.h>
#include <stdbool.h>
bool selftest_enabled(void);
void selftest_frame(cui_ctx *ui, cui_app *app);   /* before view_frame */
bool selftest_acp_received(const char *want, const char *exclude);
int ui_test_sidebar_sort(cui_ctx *ui, const char *scenario);
int ui_test_plugin_program(cui_ctx *ui);
int ui_test_winter(cui_ctx *ui, const char *scenario);
cui_rect ui_winter_test_shelf(bool *lifted, bool *plowing);
int ui_test_conversation_fork(cui_ctx *ui, const char *scenario);
void selftest_after(cui_ctx *ui, cui_app *app);   /* after the frame is presented */
void selftest_raised(const char *args);            /* main.c: EV_RAISE came (a second launch), with its arguments */
char *selftest_pick_allow(const char *options_json);   /* a permission request's option that allows once (malloc'd) */
void selftest_shot(const char *name);              /* a screenshot after this frame, to YCODE_SHOT_DIR/<name>.png */
#endif
