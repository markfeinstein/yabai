extern struct window_manager g_window_manager;
extern struct space_manager g_space_manager;
extern int g_connection;
extern char **environ;

#ifdef TESTS
static struct window *(*hotkey_focused_window)(struct window_manager *) = window_manager_focused_window;
static bool (*hotkey_test_action_executor)(const struct hotkey_action *, void *);
static void *hotkey_test_action_context;
void hotkey_test_set_action_executor(bool (*executor)(const struct hotkey_action *, void *), void *context)
{
    hotkey_test_action_executor = executor;
    hotkey_test_action_context = context;
}
#else
#define hotkey_focused_window window_manager_focused_window
#endif

static int hotkey_window_direction(enum hotkey_direction direction)
{
    switch (direction) {
    case HOTKEY_DIRECTION_WEST: return DIR_WEST;
    case HOTKEY_DIRECTION_SOUTH: return DIR_SOUTH;
    case HOTKEY_DIRECTION_NORTH: return DIR_NORTH;
    case HOTKEY_DIRECTION_EAST: return DIR_EAST;
    }
    return 0;
}

static bool hotkey_directional_candidate_is_better(double primary, double secondary, double distance2,
                                                    double best_primary, double best_secondary, double best_distance2)
{
    return primary < best_primary ||
           (primary == best_primary && (secondary < best_secondary ||
            (secondary == best_secondary && distance2 < best_distance2)));
}

static bool hotkey_focus_candidate(struct window *window)
{
    return window && window->application && !window->application->is_hidden &&
           !window_check_flag(window, WINDOW_MINIMIZE | WINDOW_ORDERED_OUT) &&
           __atomic_load_n(&window->id_ptr, __ATOMIC_ACQUIRE) == &window->id;
}

static void hotkey_consider_directional_windows(enum hotkey_direction direction,
                                                uint32_t focused_id, CGRect focused_frame,
                                                uint32_t *window_list, int window_count,
                                                struct window **best,
                                                double *best_primary,
                                                double *best_secondary,
                                                double *best_distance2)
{
    double focused_x = CGRectGetMidX(focused_frame);
    double focused_y = CGRectGetMidY(focused_frame);
    for (int i = 0; window_list && i < window_count; ++i) {
        struct window *candidate = window_manager_find_window(&g_window_manager, window_list[i]);
        if (!hotkey_focus_candidate(candidate) || candidate->id == focused_id) continue;
        double dx = CGRectGetMidX(candidate->frame) - focused_x;
        double dy = CGRectGetMidY(candidate->frame) - focused_y;
        bool half_plane = (direction == HOTKEY_DIRECTION_WEST && dx < 0.0) ||
                          (direction == HOTKEY_DIRECTION_EAST && dx > 0.0) ||
                          (direction == HOTKEY_DIRECTION_NORTH && dy < 0.0) ||
                          (direction == HOTKEY_DIRECTION_SOUTH && dy > 0.0);
        if (!half_plane) continue;
        double primary = direction == HOTKEY_DIRECTION_WEST || direction == HOTKEY_DIRECTION_EAST ? fabs(dx) : fabs(dy);
        double secondary = direction == HOTKEY_DIRECTION_WEST || direction == HOTKEY_DIRECTION_EAST ? fabs(dy) : fabs(dx);
        double distance2 = dx * dx + dy * dy;
        if (!*best || hotkey_directional_candidate_is_better(primary, secondary, distance2,
                                                              *best_primary, *best_secondary, *best_distance2)) {
            *best = candidate;
            *best_primary = primary;
            *best_secondary = secondary;
            *best_distance2 = distance2;
        }
    }
}

static void hotkey_activate_owner(struct window *target)
{
    @autoreleasepool {
        NSRunningApplication *application =
            [NSRunningApplication runningApplicationWithProcessIdentifier:target->application->pid];
        if (application) (void)[application activateWithOptions:0];
    }
}

#ifdef TESTS
static struct window *(*hotkey_managed_neighbor)(struct window_manager *, struct window *, int) =
    window_manager_find_closest_managed_window_in_direction;
static CFArrayRef (*hotkey_copy_topology)(int) = SLSCopyManagedDisplaySpaces;
static uint32_t (*hotkey_focus_window_display)(uint32_t) = window_display_id;
static uint32_t *(*hotkey_focus_active_displays)(int *) = display_manager_active_display_list;
static uint32_t (*hotkey_focus_space_display)(uint64_t) = space_display_id;
static uint64_t (*hotkey_focus_display_space)(uint32_t) = display_space_id;
static uint64_t *(*hotkey_focus_window_spaces)(uint32_t, int *, bool *) = window_space_list_with_status;
static void (*hotkey_raise)(ProcessSerialNumber *, uint32_t, AXUIElementRef) = window_manager_focus_window_with_raise;
static void (*hotkey_activate)(struct window *) = hotkey_activate_owner;
#else
#define hotkey_managed_neighbor window_manager_find_closest_managed_window_in_direction
#define hotkey_copy_topology SLSCopyManagedDisplaySpaces
#define hotkey_focus_window_display window_display_id
#define hotkey_focus_active_displays display_manager_active_display_list
#define hotkey_focus_space_display space_display_id
#define hotkey_focus_display_space display_space_id
#define hotkey_focus_window_spaces window_space_list_with_status
#define hotkey_raise window_manager_focus_window_with_raise
#define hotkey_activate hotkey_activate_owner
#endif

static bool hotkey_focus_confirmed(struct window *target)
{
    // The event loop has not processed the AX notification yet. Query the
    // frontmost application's actual focused window, not focused_window_id.
    struct window *observed = hotkey_focused_window(&g_window_manager);
    return observed && observed->id == target->id && hotkey_focus_candidate(target);
}

// Action sequences and daemon replies run serially on the event worker. The
// AX observer runs on the main run loop, so it can wake the single waiter
// without processing another queued command or inspecting the window table.
static pthread_mutex_t hotkey_focus_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t hotkey_focus_changed = PTHREAD_COND_INITIALIZER;
static uint32_t hotkey_focus_pending;

static void hotkey_note_window_focus(uint32_t wid)
{
    pthread_mutex_lock(&hotkey_focus_lock);
    if (wid && wid == hotkey_focus_pending) {
        hotkey_focus_pending = 0;
        pthread_cond_signal(&hotkey_focus_changed);
    }
    pthread_mutex_unlock(&hotkey_focus_lock);
}

static bool hotkey_await_focus(struct window *target)
{
    pthread_mutex_lock(&hotkey_focus_lock);
    hotkey_focus_pending = target->id;
    pthread_mutex_unlock(&hotkey_focus_lock);

    bool confirmed = hotkey_focus_confirmed(target);
    pthread_mutex_lock(&hotkey_focus_lock);
    if (!confirmed && hotkey_focus_pending) {
        // One bounded wait per request. A notification is a hint, not proof;
        // read back even on timeout in case the observer missed the switch.
        const struct timespec limit = { .tv_nsec = 12 * NSEC_PER_MSEC };
        pthread_cond_timedwait_relative_np(&hotkey_focus_changed, &hotkey_focus_lock, &limit);
    }
    hotkey_focus_pending = 0;
    pthread_mutex_unlock(&hotkey_focus_lock);
    return confirmed || hotkey_focus_confirmed(target);
}

static bool hotkey_focus_legacy_robust(struct window *focused, enum hotkey_direction direction)
{
    struct window *managed = hotkey_managed_neighbor(&g_window_manager, focused, hotkey_window_direction(direction));
    if (managed == focused || !hotkey_focus_candidate(managed)) managed = NULL;
    if (managed) {
        hotkey_raise(&managed->application->psn, managed->id, managed->ref);
        if (hotkey_await_focus(managed)) return true;
    }

    struct window *best = NULL;
    double best_primary = INFINITY, best_secondary = INFINITY, best_distance2 = INFINITY;
    CFArrayRef topology = hotkey_copy_topology(g_connection);
    bool has_topology = cf_is_type(topology, CFArrayGetTypeID()) && CFArrayGetCount(topology) > 0;
    CFIndex count = has_topology ? CFArrayGetCount(topology) : 1;
    bool complete = true;
    for (CFIndex i = 0; i < count; ++i) {
        uint64_t sid = 0;
        if (has_topology) {
            CFTypeRef display = CFArrayGetValueAtIndex(topology, i);
            if (!cf_is_type(display, CFDictionaryGetTypeID()) ||
                !managed_space_id(CFDictionaryGetValue(display, CFSTR("Current Space")), &sid)) {
                complete = false;
                continue;
            }
        } else {
            sid = space_manager_active_space();
        }
        int window_count = 0;
        bool available = false;
        uint32_t *window_list = sid ? space_window_list_for_connection_with_status(
            &sid, 1, 0, &window_count, false, &available) : NULL;
        if (!available) { complete = false; continue; }
        hotkey_consider_directional_windows(direction, focused->id, focused->frame,
                                            window_list, window_count, &best,
                                            &best_primary, &best_secondary, &best_distance2);
    }
    if (topology) CFRelease(topology);

    // A managed request can settle during the inventory read. Never raise
    // the same target twice, or activate an app whose window already won.
    if (managed && hotkey_focus_confirmed(managed)) return true;
    if (!best) best = managed;
    if (!best) return complete; // No directional neighbor is a quiet no-op.
    if (!hotkey_focus_candidate(best)) return false;
    if (best != managed) {
        hotkey_raise(&best->application->psn, best->id, best->ref);
        if (hotkey_await_focus(best)) return true;
        if (!hotkey_focus_candidate(best)) return false;
    }
    hotkey_activate(best);
    return hotkey_await_focus(best);
}

// A sticky origin can belong to several Spaces; prefer the one visible on its display.
static bool hotkey_focus_origin_space(struct window *origin, uint64_t *sid)
{
    *sid = 0;
    int count = 0;
    bool available = false;
    uint64_t *spaces = hotkey_focus_window_spaces(origin->id, &count, &available);
    if (!available || !spaces || count <= 0) return false;
    if (count > 1) {
        uint32_t display = hotkey_focus_window_display(origin->id);
        uint64_t current = display ? hotkey_focus_display_space(display) : 0;
        for (int i = 0; current && i < count; ++i) {
            if (spaces[i] == current) { *sid = current; return true; }
        }
    }
    uint32_t display = hotkey_focus_space_display(spaces[0]);
    uint64_t current = display ? hotkey_focus_display_space(display) : 0;
    if (!current) return false;
    if (current == spaces[0]) *sid = current;
    return true;
}

static uint32_t *hotkey_focus_scope_windows(struct window *origin, enum hotkey_focus_boundary boundary,
                                           uint32_t *display, int *count, bool *available)
{
    *display = 0;
    *count = 0;
    *available = false;
    uint64_t sid = 0;
    if (boundary == HOTKEY_FOCUS_BOUNDARY_SPACE) {
        if (!hotkey_focus_origin_space(origin, &sid)) return NULL;
        if (!sid) { *available = true; return NULL; } // The origin's Space is not visible.
    } else if (boundary == HOTKEY_FOCUS_BOUNDARY_DISPLAY) {
        *display = hotkey_focus_window_display(origin->id);
        if (!*display || !(sid = hotkey_focus_display_space(*display))) return NULL;
    } else if (boundary == HOTKEY_FOCUS_BOUNDARY_ALL_DISPLAYS) {
        CFArrayRef topology = hotkey_copy_topology(g_connection);
        if (!topology) return NULL;
        int n = 0;
        uint64_t *spaces = NULL;
        if (cf_is_type(topology, CFArrayGetTypeID()) && cfindex_to_int(CFArrayGetCount(topology), &n) && n > 0) {
            spaces = ts_alloc_list_checked(uint64_t, n);
            for (int i = 0; spaces && i < n; ++i) {
                CFTypeRef item = CFArrayGetValueAtIndex(topology, i);
                if (!cf_is_type(item, CFDictionaryGetTypeID()) ||
                    !managed_space_id(CFDictionaryGetValue(item, CFSTR("Current Space")), &spaces[i])) {
                    spaces = NULL;
                }
            }
        }
        CFRelease(topology);
        if (!spaces) return NULL;
        // A partial topology is not an edge: wrapping here could select a
        // window on the wrong display. Match current Space IDs, not order.
        int active_count = 0;
        uint32_t *active = hotkey_focus_active_displays(&active_count);
        if (!active || active_count != n) return NULL;
        for (int i = 0; i < active_count; ++i) {
            uint64_t current = hotkey_focus_display_space(active[i]);
            if (!current) return NULL;
            int matches = 0;
            for (int j = 0; j < n; ++j) if (spaces[j] == current) ++matches;
            if (matches != 1) return NULL;
        }
        return space_window_list_for_connection_with_status(spaces, n, 0, count, false, available);
    } else {
        return NULL;
    }
    return space_window_list_for_connection_with_status(&sid, 1, 0, count, false, available);
}

struct hotkey_focus_choice
{
    struct window *window;
    double axis;
    double perpendicular;
};

static void hotkey_focus_consider(struct hotkey_focus_choice *choice, struct window *candidate,
                                  double axis, double perpendicular)
{
    if (!choice->window || axis < choice->axis ||
        (axis == choice->axis && (perpendicular < choice->perpendicular ||
         (perpendicular == choice->perpendicular && candidate->id < choice->window->id)))) {
        *choice = (struct hotkey_focus_choice){ candidate, axis, perpendicular };
    }
}

static bool hotkey_focus_scoped(struct window *origin, enum hotkey_direction direction,
                                 struct hotkey_focus_policy policy)
{
    int count = 0;
    uint32_t display = 0;
    bool available = false;
    uint32_t *ids = hotkey_focus_scope_windows(origin, policy.boundary, &display, &count, &available);
    if (!available || !count) return available && policy.on_boundary != HOTKEY_FOCUS_ON_BOUNDARY_FAIL;

    struct window *managed = hotkey_managed_neighbor(&g_window_manager, origin, hotkey_window_direction(direction));
    struct window *preferred = NULL;
    struct hotkey_focus_choice forward = {0}, wrap = {0};
    const bool horizontal = direction == HOTKEY_DIRECTION_WEST || direction == HOTKEY_DIRECTION_EAST;
    const bool backwards = direction == HOTKEY_DIRECTION_WEST || direction == HOTKEY_DIRECTION_NORTH;
    for (int i = 0; i < count; ++i) {
        struct window *candidate = window_manager_find_window(&g_window_manager, ids[i]);
        if (!hotkey_focus_candidate(candidate) || candidate->id == origin->id) continue;
        if (policy.include_floating == HOTKEY_FOCUS_FLOATING_EXCLUDE &&
            (window_check_flag(candidate, WINDOW_FLOAT) || !window_manager_find_managed_window(&g_window_manager, candidate))) continue;
        if (display) {
            uint32_t candidate_display = hotkey_focus_window_display(candidate->id);
            if (!candidate_display) return false;
            if (candidate_display != display) continue;
        }
        if (candidate == managed) preferred = candidate;
        double dx = CGRectGetMidX(candidate->frame) - CGRectGetMidX(origin->frame);
        double dy = CGRectGetMidY(candidate->frame) - CGRectGetMidY(origin->frame);
        if (!isfinite(dx) || !isfinite(dy)) continue;
        double axis = (horizontal ? dx : dy) * (backwards ? -1 : 1);
        double perpendicular = horizontal ? fabs(dy) : fabs(dx);
        if (axis > 0) hotkey_focus_consider(&forward, candidate, axis, perpendicular);
        else if (policy.on_boundary == HOTKEY_FOCUS_ON_BOUNDARY_WRAP) hotkey_focus_consider(&wrap, candidate, axis, perpendicular);
    }

    struct window *target = preferred ? preferred : forward.window ? forward.window : wrap.window;
    if (!target) return policy.on_boundary != HOTKEY_FOCUS_ON_BOUNDARY_FAIL;
    if (!hotkey_focus_candidate(target)) return false;
    hotkey_raise(&target->application->psn, target->id, target->ref);
    if (!policy.robust || hotkey_await_focus(target)) return true;
    if (target == preferred && forward.window && forward.window != target) {
        target = forward.window;
        if (!hotkey_focus_candidate(target)) return false;
        hotkey_raise(&target->application->psn, target->id, target->ref);
        if (hotkey_await_focus(target)) return true;
    }
    if (!hotkey_focus_candidate(target)) return false;
    hotkey_activate(target);
    return hotkey_await_focus(target);
}

bool hotkey_focus_window_in_direction(struct window *origin, enum hotkey_direction direction,
                                      struct hotkey_focus_policy policy)
{
    int managed_direction = hotkey_window_direction(direction);
    if (!managed_direction) return false;
    if (!origin) origin = hotkey_focused_window(&g_window_manager);
    if (!origin) return false;
    if (!policy.chained && g_window_manager.focus_wrap) {
        if (!policy.boundary) policy.boundary = HOTKEY_FOCUS_BOUNDARY_DISPLAY;
        if (!policy.on_boundary) policy.on_boundary = HOTKEY_FOCUS_ON_BOUNDARY_WRAP;
    }
    if (!policy.boundary && !policy.on_boundary && !policy.include_floating) {
        if (policy.robust) return hotkey_focus_legacy_robust(origin, direction);
        struct window *target = hotkey_managed_neighbor(&g_window_manager, origin, managed_direction);
        if (!target) return false;
        hotkey_raise(&target->application->psn, target->id, target->ref);
        return true;
    }
    if (!policy.boundary) policy.boundary = policy.robust ? HOTKEY_FOCUS_BOUNDARY_ALL_DISPLAYS : HOTKEY_FOCUS_BOUNDARY_SPACE;
    if (!policy.on_boundary) policy.on_boundary = policy.robust ? HOTKEY_FOCUS_ON_BOUNDARY_STOP : HOTKEY_FOCUS_ON_BOUNDARY_FAIL;
    if (!policy.include_floating) policy.include_floating = policy.robust ? HOTKEY_FOCUS_FLOATING_INCLUDE : HOTKEY_FOCUS_FLOATING_EXCLUDE;
    return hotkey_focus_scoped(origin, direction, policy);
}

#include "hotkey_application.m"

static bool hotkey_warp_window_direction(enum hotkey_direction direction)
{
    struct window *window = window_manager_focused_window(&g_window_manager);
    if (!window) return false;
    struct window *target = window_manager_find_closest_managed_window_in_direction(
        &g_window_manager, window, hotkey_window_direction(direction));
    if (!target) return false;
    if (window_manager_warp_window(&g_space_manager, &g_window_manager, window, target) != WINDOW_OP_ERROR_SUCCESS)
        return false;
    menu_bar_manager_mark_dirty(MENU_BAR_DIRTY_WINDOW | MENU_BAR_DIRTY_SPACE);
    return true;
}

static bool hotkey_resize_window(uint8_t handle, float dx, float dy)
{
    struct window *window = window_manager_focused_window(&g_window_manager);
    return window && layout_history_resize_window(window, handle, dx, dy) == WINDOW_OP_ERROR_SUCCESS;
}

static bool hotkey_change_window_ratio(float delta)
{
    struct window *window = window_manager_focused_window(&g_window_manager);
    return window && window_manager_adjust_window_ratio(&g_window_manager, window, TYPE_REL, delta) ==
                     WINDOW_OP_ERROR_SUCCESS;
}

static bool hotkey_adaptive_resize(enum hotkey_adaptive_resize direction)
{
    switch (direction) {
    case HOTKEY_ADAPTIVE_RESIZE_SHRINK:
        return hotkey_change_window_ratio(-0.05f) || hotkey_resize_window(HANDLE_BOTTOM | HANDLE_RIGHT, -50.0f, -50.0f);
    case HOTKEY_ADAPTIVE_RESIZE_GROW:
        return hotkey_change_window_ratio(0.05f) || hotkey_resize_window(HANDLE_BOTTOM | HANDLE_RIGHT, 50.0f, 50.0f);
    case HOTKEY_ADAPTIVE_RESIZE_WEST:
        return hotkey_resize_window(HANDLE_LEFT, -50.0f, 0.0f) || hotkey_resize_window(HANDLE_RIGHT, -50.0f, 0.0f);
    case HOTKEY_ADAPTIVE_RESIZE_SOUTH:
        return hotkey_resize_window(HANDLE_BOTTOM, 0.0f, 50.0f) || hotkey_resize_window(HANDLE_TOP, 0.0f, 50.0f);
    case HOTKEY_ADAPTIVE_RESIZE_NORTH:
        return hotkey_resize_window(HANDLE_TOP, 0.0f, -50.0f) || hotkey_resize_window(HANDLE_BOTTOM, 0.0f, -50.0f);
    case HOTKEY_ADAPTIVE_RESIZE_EAST:
        return hotkey_resize_window(HANDLE_RIGHT, 50.0f, 0.0f) || hotkey_resize_window(HANDLE_LEFT, 50.0f, 0.0f);
    }
    return false;
}

static enum view_type hotkey_view_layout(enum hotkey_space_layout layout)
{
    switch (layout) {
    case HOTKEY_SPACE_LAYOUT_BSP: return VIEW_BSP;
    case HOTKEY_SPACE_LAYOUT_STACK: return VIEW_STACK;
    case HOTKEY_SPACE_LAYOUT_FLOAT: return VIEW_FLOAT;
    case HOTKEY_SPACE_LAYOUT_ACCORDION_HORIZONTAL: return VIEW_ACCORDION_HORIZONTAL;
    case HOTKEY_SPACE_LAYOUT_ACCORDION_VERTICAL: return VIEW_ACCORDION_VERTICAL;
    case HOTKEY_SPACE_LAYOUT_COLUMNS: return VIEW_COLUMNS;
    case HOTKEY_SPACE_LAYOUT_ROWS: return VIEW_ROWS;
    case HOTKEY_SPACE_LAYOUT_SCROLLING: return VIEW_SCROLLING;
    }
    return VIEW_DEFAULT;
}

static bool hotkey_focus_space(uint64_t sid)
{
    if (!sid) return false;
    enum space_op_error result = space_manager_focus_space(sid);
    if (result != SPACE_OP_ERROR_SUCCESS && result != SPACE_OP_ERROR_SAME_SPACE) return false;
    menu_bar_manager_mark_dirty(MENU_BAR_DIRTY_FOCUS | MENU_BAR_DIRTY_SPACE);
    return true;
}

struct hotkey_occupied_space
{
    uint64_t sid;
    int index;
};

static bool hotkey_select_occupied_space(const struct hotkey_occupied_space *occupied,
                                         int occupied_count, int active_index,
                                         enum hotkey_occupied_space_direction direction,
                                         uint64_t *target_sid)
{
    if (!occupied || occupied_count <= 0 || active_index <= 0 || !target_sid) return false;

    if (direction == HOTKEY_OCCUPIED_SPACE_NEXT) {
        for (int i = 0; i < occupied_count; ++i) {
            if (occupied[i].index > active_index) {
                *target_sid = occupied[i].sid;
                return true;
            }
        }
        *target_sid = occupied[0].sid;
        return true;
    }
    if (direction == HOTKEY_OCCUPIED_SPACE_PREVIOUS) {
        for (int i = occupied_count - 1; i >= 0; --i) {
            if (occupied[i].index < active_index) {
                *target_sid = occupied[i].sid;
                return true;
            }
        }
        *target_sid = occupied[occupied_count - 1].sid;
        return true;
    }
    return false;
}

static bool hotkey_focus_occupied_space(enum hotkey_occupied_space_direction direction)
{
    uint64_t active_sid = space_manager_active_space();
    if (!active_sid) return false;
    CFArrayRef topology = SLSCopyManagedDisplaySpaces(g_connection);
    if (!topology) return false;
    int space_count = 0;
    uint64_t *space_list = display_space_list_with_topology(
        space_display_id(active_sid), topology, &space_count);
    if (!space_list || space_count <= 0) {
        CFRelease(topology);
        return false;
    }
    int active_index = managed_space_index(topology, active_sid);
    struct hotkey_occupied_space *occupied = ts_alloc_list(struct hotkey_occupied_space, space_count);
    if (active_index <= 0 || !occupied) {
        CFRelease(topology);
        return false;
    }
    int occupied_count = 0;
    for (int i = 0; i < space_count; ++i) {
        uint64_t sid = space_list[i];
        int window_count = 0;
        (void)space_window_list(sid, &window_count, true);
        if (window_count <= 0) continue;
        int index = managed_space_index(topology, sid);
        if (index <= 0) continue;
        occupied[occupied_count++] = (struct hotkey_occupied_space){sid, index};
    }
    if (!occupied_count) {
        CFRelease(topology);
        return false;
    }
    for (int i = 1; i < occupied_count; ++i) {
        struct hotkey_occupied_space value = occupied[i];
        int j = i;
        while (j > 0 && occupied[j - 1].index > value.index) {
            occupied[j] = occupied[j - 1];
            --j;
        }
        occupied[j] = value;
    }
    uint64_t target_sid = 0;
    bool selected = hotkey_select_occupied_space(occupied, occupied_count, active_index,
                                                  direction, &target_sid);
    CFRelease(topology);
    return selected && hotkey_focus_space(target_sid);
}

static bool hotkey_move_window_to_space(int index, enum hotkey_space_follow follow)
{
    struct window *window = window_manager_focused_window(&g_window_manager);
    uint64_t sid = space_manager_mission_control_space(index);
    if (!window || !sid || space_is_fullscreen(sid)) return false;
    bool was_visible = follow == HOTKEY_FOLLOW_IF_VISIBLE && space_is_visible(sid);
    // Confirm destination membership before raising a window on another display.
    bool moved = follow == HOTKEY_FOLLOW_ALWAYS || was_visible
               ? window_manager_summon_window_to_space(&g_space_manager, &g_window_manager, window, sid)
               : window_manager_send_window_to_space(&g_space_manager, &g_window_manager, window, sid, false);
    if (!moved) return false;
    menu_bar_manager_mark_dirty(MENU_BAR_DIRTY_WINDOW | MENU_BAR_DIRTY_SPACE);
    if (hotkey_should_follow_move(follow, was_visible, was_visible && space_is_visible(sid))) {
        if (follow == HOTKEY_FOLLOW_ALWAYS && !hotkey_focus_space(sid)) return false;
        window_manager_focus_window_with_raise(&window->application->psn, window->id, window->ref);
    }
    return true;
}

static bool hotkey_close_other_windows(void)
{
    struct window *focused = hotkey_focused_window(&g_window_manager);
    uint64_t sid = space_manager_active_space();
    if (!focused || !sid) return false;
    int count = 0;
    bool available = false;
    uint32_t *window_list = space_window_list_for_connection_with_status(&sid, 1, 0, &count, false, &available);
    if (!available) return false;
    bool success = true;
    for (int i = 0; i < count; ++i) {
        if (window_list[i] == focused->id) continue;
        struct window *window = window_manager_find_window(&g_window_manager, window_list[i]);
        if (!window || window_check_flag(window, WINDOW_MINIMIZE)) continue;
        if (!window_manager_close_window(window)) success = false;
    }
    return success;
}

static bool hotkey_cycle_space_layout(void)
{
    uint64_t sid = space_manager_active_space();
    struct view *view = sid ? space_manager_find_view(&g_space_manager, sid) : NULL;
    if (!view) return false;
    enum view_type next = VIEW_BSP;
    switch (view->layout) {
    case VIEW_BSP: next = VIEW_STACK; break;
    case VIEW_STACK: next = VIEW_ACCORDION_HORIZONTAL; break;
    case VIEW_ACCORDION_HORIZONTAL: next = VIEW_ACCORDION_VERTICAL; break;
    case VIEW_ACCORDION_VERTICAL:
    case VIEW_FLOAT:
    case VIEW_COLUMNS:
    case VIEW_ROWS:
    case VIEW_SCROLLING:
    case VIEW_DEFAULT:
    case VIEW_LAYOUT_COUNT: break;
    }
    return layout_history_set_space_layout(sid, next) == DECLARATIVE_APPLY_OK;
}

static bool hotkey_restart_service(const char *label)
{
    char target[HOTKEY_MAX_SERVICE_LABEL_BYTES + 32];
    if (snprintf(target, sizeof(target), "gui/%u/%s", getuid(), label) >= (int)sizeof(target)) return false;
    char *const arguments[] = {(char *)"/bin/launchctl", (char *)"kickstart", (char *)"-k", target, NULL};
    pid_t pid = 0;
    return posix_spawn(&pid, arguments[0], NULL, NULL, arguments, environ) == 0;
}

static pid_t hotkey_palette_child_pid;
static uint64_t hotkey_palette_child_start_sec;
static uint64_t hotkey_palette_child_start_usec;

static bool hotkey_palette_proc_info(pid_t pid, struct proc_bsdinfo *out)
{
    if (pid <= 0 || !out) return false;
    return proc_pidinfo(pid, PROC_PIDTBSDINFO, 0, out, (int) sizeof(*out)) == (int) sizeof(*out);
}

static bool hotkey_palette_child_matches(pid_t pid, const char *resolved,
                                         uint64_t start_sec, uint64_t start_usec)
{
    if (pid <= 0 || kill(pid, 0) != 0) return false;
    struct proc_bsdinfo info;
    if (!hotkey_palette_proc_info(pid, &info) || info.pbi_ppid != (uint32_t)getpid()) return false;
    if ((start_sec || start_usec) &&
        (info.pbi_start_tvsec != start_sec || info.pbi_start_tvusec != start_usec)) return false;
    char current[PROC_PIDPATHINFO_MAXSIZE];
    if (proc_pidpath(pid, current, sizeof(current)) <= 0) return false;
    char canonical[PATH_MAX];
    return realpath(current, canonical) && strcmp(canonical, resolved) == 0;
}

static bool hotkey_palette_child_running(pid_t pid, const char *resolved)
{
    return hotkey_palette_child_matches(pid, resolved,
        __atomic_load_n(&hotkey_palette_child_start_sec, __ATOMIC_ACQUIRE),
        __atomic_load_n(&hotkey_palette_child_start_usec, __ATOMIC_ACQUIRE));
}

#ifdef TESTS
static __typeof__(posix_spawn) *hotkey_palette_spawn = posix_spawn;
static bool (*hotkey_palette_is_running)(pid_t, const char *) = hotkey_palette_child_running;
#else
#define hotkey_palette_spawn posix_spawn
#define hotkey_palette_is_running hotkey_palette_child_running
#endif

static bool hotkey_open_command_palette(void)
{
    char executable[PATH_MAX], resolved[PATH_MAX];
    uint32_t size = sizeof(executable);
    if (_NSGetExecutablePath(executable, &size) != 0 || !realpath(executable, resolved)) return false;

    pid_t existing = __atomic_load_n(&hotkey_palette_child_pid, __ATOMIC_ACQUIRE);
    if (hotkey_palette_is_running(existing, resolved)) return true;

    posix_spawnattr_t attributes;
    if (posix_spawnattr_init(&attributes) != 0) return false;
    posix_spawn_file_actions_t files;
    if (posix_spawn_file_actions_init(&files) != 0) {
        posix_spawnattr_destroy(&attributes);
        return false;
    }

    // Launch the matching client without a shell or a second resident daemon,
    // reset daemon-ignored signals, and fall back to /dev/null if stdio fds are closed.
    sigset_t default_signals;
    sigemptyset(&default_signals);
    sigaddset(&default_signals, SIGCHLD);
    sigaddset(&default_signals, SIGPIPE);
    bool stdout_open = fcntl(STDOUT_FILENO, F_GETFD) != -1;
    bool stderr_open = fcntl(STDERR_FILENO, F_GETFD) != -1;
    char *const arguments[] = {resolved, "--palette", NULL};
    pid_t child = 0;
    bool launched = posix_spawnattr_setflags(&attributes, POSIX_SPAWN_CLOEXEC_DEFAULT | POSIX_SPAWN_SETSIGDEF) == 0 &&
                    posix_spawnattr_setsigdefault(&attributes, &default_signals) == 0 &&
                    posix_spawn_file_actions_addopen(&files, STDIN_FILENO, "/dev/null", O_RDONLY, 0) == 0 &&
                    (stdout_open
                        ? posix_spawn_file_actions_adddup2(&files, STDOUT_FILENO, STDOUT_FILENO) == 0
                        : posix_spawn_file_actions_addopen(&files, STDOUT_FILENO, "/dev/null", O_WRONLY, 0) == 0) &&
                    (stderr_open
                        ? posix_spawn_file_actions_adddup2(&files, STDERR_FILENO, STDERR_FILENO) == 0
                        : posix_spawn_file_actions_addopen(&files, STDERR_FILENO, "/dev/null", O_WRONLY, 0) == 0) &&
                    hotkey_palette_spawn(&child, resolved, &files, &attributes, arguments, environ) == 0;
    posix_spawn_file_actions_destroy(&files);
    posix_spawnattr_destroy(&attributes);
    if (launched) {
        struct proc_bsdinfo info;
        uint64_t sec = 0, usec = 0;
        if (hotkey_palette_proc_info(child, &info) && info.pbi_ppid == (uint32_t)getpid()) {
            sec = info.pbi_start_tvsec;
            usec = info.pbi_start_tvusec;
        }
        __atomic_store_n(&hotkey_palette_child_start_sec, sec, __ATOMIC_RELEASE);
        __atomic_store_n(&hotkey_palette_child_start_usec, usec, __ATOMIC_RELEASE);
        __atomic_store_n(&hotkey_palette_child_pid, child, __ATOMIC_RELEASE);
    }
    return launched;
}

static bool hotkey_execute_yabai_command(const struct hotkey_action *action)
{
    uint16_t length = action->data.yabai_command.length;
    if (length < 2 || length > HOTKEY_MAX_COMMAND_BYTES) return false;
    char message[HOTKEY_MAX_COMMAND_BYTES];
    memcpy(message, action->data.yabai_command.bytes, length);
    char *response = NULL;
    size_t response_length = 0;
    FILE *stream = open_memstream(&response, &response_length);
    if (!stream) return false;
    handle_message(stream, message, length);
    bool closed = fclose(stream) == 0;
    bool success = closed && (!response_length || response[0] != DAEMON_MESSAGE_FAILURE_MARKER);
    free(response);
    return success;
}

static struct window *window_for_mark(const char *mark)
{
    if (!window_mark_valid(mark)) return NULL;
    table_for (struct window *candidate, g_window_manager.window, {
        if (!strcmp(mark, candidate->mark)) return candidate;
    });
    return NULL;
}

static bool hotkey_execute_action(const struct hotkey_action *action)
{
#ifdef TESTS
    if (hotkey_test_action_executor) return hotkey_test_action_executor(action, hotkey_test_action_context);
#endif
    uint64_t sid;
    struct window *window;
    switch (action->type) {
    case HOTKEY_ACTION_FOCUS_DISPLAY_PREFERENCE: {
        uint32_t did = resolve_display_preference(action->data.preference);
        if (!did || !(sid = display_space_id(did))) return false;
        display_manager_focus_display(did, sid);
        return true;
    }
    case HOTKEY_ACTION_FOCUS_MARK:
        window = window_for_mark(action->data.mark);
        if (!window) return false;
        hotkey_raise(&window->application->psn, window->id, window->ref);
        return true;
    case HOTKEY_ACTION_FOCUS_WINDOW:
        return hotkey_focus_window_in_direction(NULL, action->data.focus_window.direction,
            (struct hotkey_focus_policy) {
                .robust = action->data.focus_window.robust,
                .chained = action->data.focus_window.chained,
                .boundary = action->data.focus_window.boundary,
                .on_boundary = action->data.focus_window.on_boundary,
                .include_floating = action->data.focus_window.include_floating
            });
    case HOTKEY_ACTION_WARP_WINDOW:
        return hotkey_warp_window_direction(action->data.warp_window.direction);
    case HOTKEY_ACTION_RESIZE_WINDOW:
        return hotkey_resize_window(action->data.resize_window.handle,
                                    action->data.resize_window.dx, action->data.resize_window.dy);
    case HOTKEY_ACTION_CHANGE_WINDOW_RATIO:
        return hotkey_change_window_ratio(action->data.change_window_ratio.delta);
    case HOTKEY_ACTION_ADAPTIVE_RESIZE:
        return hotkey_adaptive_resize(action->data.adaptive_resize.direction);
    case HOTKEY_ACTION_TOGGLE_FLOATING:
        window = window_manager_focused_window(&g_window_manager);
        if (!window) return false;
        window_manager_toggle_window_floating(&g_space_manager, &g_window_manager, window);
        return true;
    case HOTKEY_ACTION_TOGGLE_ZOOM_FULLSCREEN:
        window = window_manager_focused_window(&g_window_manager);
        if (!window) return false;
        window_manager_toggle_window_zoom_fullscreen(&g_window_manager, window);
        return true;
    case HOTKEY_ACTION_ROTATE_SPACE:
        sid = space_manager_active_space();
        return sid && space_manager_rotate_space(&g_space_manager, sid, action->data.rotate_space.degrees);
    case HOTKEY_ACTION_SET_SPACE_LAYOUT:
        sid = space_manager_active_space();
        return sid && layout_history_set_space_layout(
                          sid, hotkey_view_layout(action->data.set_space_layout.layout)) == DECLARATIVE_APPLY_OK;
    case HOTKEY_ACTION_BALANCE_SPACE:
        sid = space_manager_active_space();
        return sid && space_manager_balance_space(&g_space_manager, sid, SPLIT_X | SPLIT_Y);
    case HOTKEY_ACTION_FOCUS_RECENT_SPACE:
        return hotkey_focus_space(g_space_manager.last_space_id);
    case HOTKEY_ACTION_FOCUS_SPACE:
        return hotkey_focus_space(space_manager_mission_control_space(action->data.space.index));
    case HOTKEY_ACTION_FOCUS_OCCUPIED_SPACE:
        return hotkey_focus_occupied_space(action->data.occupied_space.direction);
    case HOTKEY_ACTION_MOVE_WINDOW_TO_SPACE:
        return hotkey_move_window_to_space(action->data.space.index, action->data.space.follow);
    case HOTKEY_ACTION_CLOSE_WINDOW:
        window = window_manager_focused_window(&g_window_manager);
        return window && window_manager_close_window(window);
    case HOTKEY_ACTION_CLOSE_OTHER_WINDOWS:
        return hotkey_close_other_windows();
    case HOTKEY_ACTION_CYCLE_SPACE_LAYOUT:
        return hotkey_cycle_space_layout();
    case HOTKEY_ACTION_RELOAD_CONFIGURATION:
        return declarative_config_reload(NULL);
    case HOTKEY_ACTION_OPEN_COMMAND_PALETTE:
        return hotkey_open_command_palette();
    case HOTKEY_ACTION_RESTART_SERVICE:
        return hotkey_restart_service(action->data.restart_service.label);
    case HOTKEY_ACTION_YABAI_COMMAND:
        return hotkey_execute_yabai_command(action);
    case HOTKEY_ACTION_SYNTHESIZE_KEY:
        return hotkey_post_synthetic_keystroke(action->data.synthesize_key);
    case HOTKEY_ACTION_APPLICATION:
        return hotkey_execute_application_action(action->data.application.action, action->data.application.bundle_id);
    }
    return false;
}

bool hotkey_action_execute_sequence(const struct hotkey_action *actions, size_t count)
{
    if (!actions || !count || count > HOTKEY_MAX_ACTIONS) return false;
    for (size_t i = 0; i < count; ++i) {
        if (!hotkey_execute_action(&actions[i])) {
            debug("hotkey action failed: type=%d index=%zu\n", actions[i].type, i);
            return false;
        }
    }
    return true;
}
