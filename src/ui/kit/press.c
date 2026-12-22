/* What a press or a pointer over something means, for parts painted by hand: the bars that move the window, a double click,
 * whether the pointer is over it. */
#include "ui/ui_internal.h"
#include <cui/cui_app.h>
#include <string.h>

/* the window moves only from these (CUI's view tells AppKit it never moves it, so a press on a button
 * that slips does not drag); every bar in the title bar's band marks its empty parts with them */
void ui_drag_area(cui_ctx *ui, const char *id, cui_size w) {
    static bool down;      /* the bar was pressed last frame */
    static double last;    /* for double clicks on the bar */
    cui_canvas_result r = cui_canvas(ui, id, w, CUI_FILL, NULL, NULL, 0);
    if (r.pressed && !down) {
        double now = cui_time(ui);
        if (now - last < 0.35) { cui_app_titlebar_double_click(NULL); last = 0; down = true; return; }
        last = now;
        cui_app_drag_window(NULL);
        down = false;   /* native drag consumes the press until mouse-up */
        return;
    }
    down = r.pressed;
}

/* A click that is the second on the same thing within 0.35 s: a double click. Call it on each click
 * with what was clicked (a path, an id); it remembers the last one. */
bool ui_double_click(cui_ctx *ui, const char *what) {
    static char last[512];
    static double at;
    double now = cui_time(ui);
    bool twice = what && !strcmp(last, what) && now - at < 0.35;
    yc_snprintf(last, sizeof last, "%s", twice || !what ? "" : what);   /* a third click starts over */
    at = now;
    return twice;
}

/* A hand-painted part's hover, known before it is submitted (its paint data is copied then):
 * the part under the pointer, hit tested by CUI against last frame's layout, so a row clipped
 * by its scroll area or under a header, menu or popup is not hovered. */
bool ui_hovering(cui_ctx *ui, const char *id) {
    cui_id hot = cui_hovered_id(ui);
    return hot && hot == cui_make_id(ui, id);
}

cui_canvas_result ui_painted(cui_ctx *ui, const char *id, cui_size w, cui_size h, cui_paint_fn paint, const void *data, size_t size) {
    return cui_canvas(ui, id, w, h, paint, data, size);
}
