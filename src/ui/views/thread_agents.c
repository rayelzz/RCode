#include "ui/views/thread_agents.h"
#include "ui/look/brandicons.h"

#define HISTORY_SIZE 12.0f
#define CURRENT_SIZE 14.0f
#define AGENT_GAP 3.0f

ui_thread_agents ui_thread_agent_icons(const ui_thread *t) {
    ui_thread_agents icons = { 0 };
    if (!ui_pref(PREF_AGENT_ICONS)) return icons;
    const ui_role *role = ui_role_find(t->role);
    if (role) icons.role = *role;
    /* 顺序从旧到新，当前 Agent 始终在右侧。 */
    const char *ids[] = { t->previous_agents[1], t->previous_agents[0], t->agent };
    for (int i = 0; i < 3; i++) {
        if (!ids[i] && i != 2) continue;
        const yc_brand_icon *icon = yc_brand_for(model_agent_brand(ids[i]));
        icons.brand[icons.count++] = icon ? icon->name : NULL;
    }
    icons.width = CURRENT_SIZE + (icons.count - 1) * (HISTORY_SIZE + AGENT_GAP);
    return icons;
}

void ui_paint_thread_agents(cui_ctx *ui, const ui_thread_agents *icons, float left, float cy) {
    const yc_palette *p = ui_pal();
    for (int i = 0; i < icons->count; i++) {
        bool current = i == icons->count - 1;
        float slot = current ? CURRENT_SIZE : HISTORY_SIZE;
        float x = left + slot / 2;
        if (current && icons->role.id[0]) {
            ui_role_avatar(ui, &icons->role, x, cy, slot);
        } else {
            /* 单 Agent 的图标保留原来的大小和颜色。 */
            float size = icons->count == 1 ? 13 : slot;
            cui_color ink = ui_c(icons->count == 1 ? p->text_dim : yc_alpha(p->text, current ? 0.60f : 0.35f));
            if (!ui_icon_brand(ui, icons->brand[i], x - size / 2, cy - size / 2, size, ink))
                ui_icon_sessions(ui, x, cy, current ? 0.86f : 0.76f, ink);
        }
        left += slot + AGENT_GAP;
    }
}
