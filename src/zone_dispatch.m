#include "drop_zones.m"
static struct zone_set drag_zones;
static bool zone_shift;
static uint32_t zone_preview_window;
static uint64_t zone_preview_sid;
static int zone_preview_index;

static bool zone_drag(struct view *src, struct view *dst, struct window *window, CGPoint point, bool commit)
{
    if (!drag_zones.count || !zone_shift || !src || !dst || !dst->root) return false;
    struct area area = dst->root->area;
    CGRect frame = CGRectMake(area.x,area.y,area.w,area.h);
    int index = zone_at(&drag_zones,frame,point);
    if (index < 0) return false;
    struct drag_zone *zone = &drag_zones.zones[index];
    if (!commit) {
        struct drop_projection plan = {.destination = zone_rect(zone,frame),
            .action = zone->kind == ZONE_STACK ? MOUSE_DROP_ACTION_STACK :
                      zone->kind == ZONE_DISPLAY || zone->kind == ZONE_FLOAT ? MOUSE_DROP_ACTION_NONE : MOUSE_DROP_ACTION_SWAP};
        for (int i = 0; i < drag_zones.count; ++i) if (i != index)
            plan.affected[plan.count++] = (struct drop_outline){ (uint32_t)i+1, zone_rect(&drag_zones.zones[i], frame) };
        if (g_mouse_state.feedback_node) mouse_drag_clear_feedback(&g_mouse_state);
        if (drop_overlay_show(src,dst,&plan)) {
            zone_preview_window = window->id;
            zone_preview_sid = dst->sid;
            zone_preview_index = index;
        }
        return true;
    }
    bool confirmed = zone_preview_window == window->id && zone_preview_sid == dst->sid && zone_preview_index == index;
    mouse_drag_clear_feedback(&g_mouse_state);
    bool success = false;
    if (confirmed && zone->kind == ZONE_DISPLAY) {
        uint32_t did = resolve_display_preference(zone->name);
        uint64_t sid = did ? display_space_id(did) : 0;
        if (zone_can_transfer(src->sid,sid,sid && space_is_fullscreen(sid))) success = window_manager_send_window_to_space(&g_space_manager,&g_window_manager,window,sid,false);
    } else if (confirmed && zone->kind == ZONE_FLOAT && src == dst && window_display_id(window->id) == space_display_id(dst->sid)) {
        window_manager_toggle_window_floating(&g_space_manager,&g_window_manager,window);
        success = window_manager_apply_grid(&g_space_manager,&g_window_manager,window,100,100,zone->x,zone->y,zone->w,zone->h) == WINDOW_OP_ERROR_SUCCESS;
        if (!success && !window_manager_find_managed_window(&g_window_manager,window))
            window_manager_toggle_window_floating(&g_space_manager,&g_window_manager,window);
    } else if (confirmed && zone->kind != ZONE_FLOAT) {
        struct window *target = NULL;
        if (zone->kind != ZONE_TRACK) target = window_for_mark(zone->name);
        else if (view_layout_is_tracks(dst->layout) && (int)zone->track <= view_track_count(dst))
            target = window_manager_find_window(&g_window_manager,view_track_top_window(dst,(int)zone->track-1));
        if (target && target != window && window_manager_find_managed_window(&g_window_manager,target) == dst) {
            struct window_node *a = view_find_window_node(src,window->id);
            struct window_node *b = view_find_window_node(dst,target->id);
            if (!a || !b || (zone->kind != ZONE_STACK && !zone_can_swap(a->window_count,b->window_count,a == b))) {
                view_flush_direct(src);
                return true;
            }
            enum window_op_error result = zone->kind == ZONE_STACK
                ? window_manager_stack_window(&g_space_manager,&g_window_manager,target,window)
                : window_manager_swap_window(&g_space_manager,&g_window_manager,window,target);
            success = result == WINDOW_OP_ERROR_SUCCESS;
        }
    }
    if (!success) view_flush_direct(src);
    return true;
}
