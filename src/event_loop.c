#include <strings.h>
#include <syslog.h>

extern struct event_loop g_event_loop;
extern struct process_manager g_process_manager;
extern struct display_manager g_display_manager;
extern struct space_manager g_space_manager;
extern struct window_manager g_window_manager;
extern struct mouse_state g_mouse_state;
extern enum mission_control_mode g_mission_control_mode;
extern int g_connection;
extern void *g_workspace_context;
extern int g_layer_below_window_level;
volatile uint32_t __pending_window_focus;
static volatile uint32_t window_focus_fallback_reserved;
volatile bool __pending_gesture;
volatile uint64_t __last_gesture_time;
volatile uint64_t __last_cmd_tab_time;
static pthread_mutex_t g_process_manager_front_switch_lock = PTHREAD_MUTEX_INITIALIZER;
enum strip_pan_focus_result {
    STRIP_PAN_FOCUS_NONE = 0,
    STRIP_PAN_FOCUS_KEEP_PAN = 1,
    STRIP_PAN_FOCUS_COMMIT_DIRECT = 2,
};

static bool strip_pan_is_active(void);
static bool strip_pan_is_active_target(uint32_t wid);
static bool strip_pan_can_flush(void);
static void strip_pan_cancel(bool flush);
static enum strip_pan_focus_result strip_pan_focus_changed(struct view *view, uint32_t wid);

static bool update_window_notifications_append(uint32_t **window_list, size_t *window_count, size_t *window_capacity, uint32_t wid)
{
    if (*window_count == *window_capacity) {
        size_t new_capacity = *window_capacity ? *window_capacity * 2 : 128;
        if (new_capacity <= *window_capacity || new_capacity > (SIZE_MAX / sizeof(uint32_t))) return false;

        uint32_t *new_window_list = realloc(*window_list, sizeof(uint32_t) * new_capacity);
        if (!new_window_list) return false;

        *window_list = new_window_list;
        *window_capacity = new_capacity;
    }

    (*window_list)[(*window_count)++] = wid;
    return true;
}

#ifdef TESTS
static int g_window_notification_rebuild_count;
static bool g_window_notification_rebuild_result = true;

static void event_loop_test_mouse_drag_move_window_direct(struct window *window, float x, float y)
{
    if (!scripting_addition_move_window(window->id, x, y)) {
        window_manager_move_window(window, x, y);
    }
}

static void (*event_loop_test_mouse_drag_move_window)(struct window *, float, float) = event_loop_test_mouse_drag_move_window_direct;

static void event_loop_test_mouse_drag_resize_window_direct(struct window *window, CGRect frame)
{
    AX_ENHANCED_UI_WORKAROUND(window->application->ref, {
        window_manager_move_window(window, frame.origin.x, frame.origin.y);
        window_manager_resize_window(window, frame.size.width, frame.size.height);
    });
}

static void (*event_loop_test_mouse_drag_resize_window)(struct window *, CGRect) = event_loop_test_mouse_drag_resize_window_direct;
static enum window_op_error (*event_loop_test_mouse_bsp_live_resize)(struct window_manager *, struct window *, int, float, float, bool) = window_manager_resize_window_relative;
static uint64_t (*event_loop_test_mouse_drag_time)(void) = read_os_timer;
static void (*event_loop_test_mouse_drop_try_adjust_bsp_grid)(struct window_manager *, struct view *, struct window *, struct mouse_window_info *) = mouse_drop_try_adjust_bsp_grid;
static bool (*event_loop_test_native_resize_space_visible)(uint64_t);
static void (*event_loop_test_native_resize_schedule)(uint32_t, uint64_t);
static void (*event_loop_test_native_resize_restore)(uint32_t);
static bool (*event_loop_test_native_resize_live_frame)(struct window *, CGRect *);
static bool (*event_loop_test_managed_window_correction_live_frame)(struct window *, CGRect *);
static bool (*event_loop_test_managed_window_correction_space_visible)(uint64_t);
static void (*event_loop_test_managed_window_correction_schedule)(struct event_loop *, uint64_t, uint64_t);
static void (*event_loop_test_managed_window_correction_flush)(struct window_capture *);
static bool (*event_loop_test_managed_window_correction_admit)(struct event_loop *);
static void (*event_loop_test_managed_window_correction_leave)(struct event_loop *);
static AXError (*event_loop_test_managed_window_correction_hint_pid)(AXUIElementRef, pid_t *);
static uint64_t (*event_loop_test_frame_recovery_time)(void);
static uint32_t (*event_loop_test_drag_point_display_id)(CGPoint) = display_manager_point_display_id;
static uint64_t (*event_loop_test_drag_display_space_id)(uint32_t) = display_space_id;
static CGRect (*event_loop_test_drag_display_bounds)(uint32_t) = CGDisplayBounds;
static CGRect (*event_loop_test_drag_display_bounds_constrained)(uint32_t, bool) = display_bounds_constrained;
#else
#define event_loop_test_drag_point_display_id display_manager_point_display_id
#define event_loop_test_drag_display_space_id display_space_id
#define event_loop_test_drag_display_bounds CGDisplayBounds
#define event_loop_test_drag_display_bounds_constrained display_bounds_constrained
#endif

#define MANAGED_WINDOW_CORRECTION_DELAY_MS 50u
#define FRAME_CORRECTION_RETRY_WRITE_COUNT 10u
#define FRAME_CORRECTION_HINT_REARM_LIMIT 1u
#define FRAME_RECOVERY_UNOBSERVE_RETRY_LIMIT 5u
#define FRAME_RECOVERY_CLEANUP_COOLDOWN_NS (5ULL * 1000000000ULL)
#define NATIVE_RESIZE_SETTLED_QUIESCENCE_MS 16u
#define NATIVE_RESIZE_TRAILING_GRACE_MS 100u
#define NATIVE_RESIZE_TIMEOUT_MS 10000u
#define NATIVE_RESIZE_EDGE_TOLERANCE 6.0

static bool native_resize_space_visible(uint64_t sid)
{
#ifdef TESTS
    if (event_loop_test_native_resize_space_visible) return event_loop_test_native_resize_space_visible(sid);
#endif
    return space_is_visible(sid);
}

#include "managed_window_correction.c"

static void mouse_drag_clear_feedback(struct mouse_state *mouse_state);
static void native_move_preview(struct window *window);

static void native_move_clear(struct mouse_state *mouse_state)
{
    if (mouse_state->native_move.tile_drop) mouse_drag_clear_feedback(mouse_state);
    mouse_state->native_move = (struct native_move_state) {0};
    mouse_state->drag_clamp_valid = false;
}

static void native_move_candidate_begin(struct mouse_state *mouse_state, struct window *window,
                                        int64_t button)
{
    native_move_clear(mouse_state);
    if (!window || button != kCGMouseButtonLeft) return;

    mouse_state->native_move = (struct native_move_state) {
        .window_id = window->id,
        .initial_frame = window->frame,
        .button = button
    };
}

static bool native_move_window_is_valid(const struct mouse_state *mouse_state,
                                        struct window *window)
{
    const struct native_move_state *state = &mouse_state->native_move;
    return state->window_id && window && window->id == state->window_id &&
           window->id == g_window_manager.focused_window_id &&
           mouse_state->current_action == MOUSE_MODE_NONE &&
           !mission_control_is_active() &&
           !window_check_flag(window, WINDOW_FULLSCREEN) &&
           !window_check_flag(window, WINDOW_MINIMIZE) &&
           !window_check_flag(window, WINDOW_ORDERED_OUT);
}

static bool native_move_observe(struct mouse_state *mouse_state, struct window *window)
{
    struct native_move_state *state = &mouse_state->native_move;
    if (!state->window_id || state->window_id != window->id || !state->dragging ||
        mouse_state->native_resize.window_id == window->id) return false;
    if (!native_move_window_is_valid(mouse_state, window)) {
        bool hidden = state->claimed;
        native_move_clear(mouse_state);
        if (hidden) window_manager_refresh_active_window_highlight(&g_window_manager);
        return false;
    }

    if (!state->claimed) {
        state->claimed = true;
        window_manager_hide_active_window_highlight(&g_window_manager);
    }
    return true;
}

static bool native_move_drag(struct mouse_state *mouse_state, int64_t button)
{
    struct native_move_state *state = &mouse_state->native_move;
    if (!state->window_id || state->button != button) return false;
    state->dragging = true;
    struct window *window = window_manager_find_window(&g_window_manager, state->window_id);
    // The first drag event can precede focus transfer to a clicked tile.
    if (state->tile_drop && window && window->id != g_window_manager.focused_window_id) return false;
    if (mouse_state->native_resize.window_id == state->window_id ||
        !native_move_window_is_valid(mouse_state, window)) {
        native_move_clear(mouse_state);
        return false;
    }
    return state->claimed;
}

static void native_move_end(struct mouse_state *mouse_state, int64_t button)
{
    struct native_move_state state = mouse_state->native_move;
    if (!state.window_id || state.button != button) return;
    native_move_clear(mouse_state);
    if (!state.claimed) return;

    struct window *window = window_manager_find_window(&g_window_manager, state.window_id);
    if (window && window->id == g_window_manager.focused_window_id) {
        window_manager_refresh_active_window_highlight_for_frame(&g_window_manager,
                                                                  window->id,
                                                                  window_ax_frame(window));
    } else {
        window_manager_refresh_active_window_highlight(&g_window_manager);
    }
}

static uint32_t native_resize_next_generation(struct native_resize_state *state)
{
    if (++state->generation == 0) ++state->generation;
    return state->generation;
}

static void native_resize_schedule(uint32_t generation, uint64_t delay_ms)
{
#ifdef TESTS
    if (event_loop_test_native_resize_schedule) {
        event_loop_test_native_resize_schedule(generation, delay_ms);
        return;
    }
#endif
    uint64_t loop_generation = event_loop_generation_snapshot(&g_event_loop);
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, delay_ms * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        (void) event_loop_try_post_generation(&g_event_loop, loop_generation,
                                               NATIVE_RESIZE_FINALIZE,
                                               (void *) (uintptr_t) generation, 0);
    });
}

static void native_resize_clear(struct mouse_state *mouse_state)
{
    struct native_resize_state *state = &mouse_state->native_resize;
    native_resize_next_generation(state);
    state->window_id = 0;
    state->down_location = CGPointZero;
    state->observed_origin = CGPointZero;
    state->observed_size = CGSizeZero;
    state->initial_frame = CGRectZero;
    state->latest_frame = CGRectZero;
    state->edges = 0;
    state->released = false;
    state->claimed = false;
    state->provisional = false;
    state->pending_size = false;
    state->saw_resize = false;
    state->highlight_suppressed = false;
}

static void native_resize_restore_highlight(uint32_t window_id, bool suppressed)
{
    if (suppressed && window_id && window_id == g_window_manager.focused_window_id) {
        window_manager_refresh_active_window_highlight(&g_window_manager);
    }
}

static bool native_resize_suppress_highlight(uint32_t window_id)
{
    struct native_resize_state *state = &g_mouse_state.native_resize;
    if (!window_id || state->window_id != window_id) return false;
    if (!state->highlight_suppressed) {
        state->highlight_suppressed = true;
        window_manager_hide_active_window_highlight(&g_window_manager);
    }
    return true;
}

static void native_resize_restore_window(uint32_t window_id)
{
    if (!window_id) return;
#ifdef TESTS
    if (event_loop_test_native_resize_restore) {
        event_loop_test_native_resize_restore(window_id);
        return;
    }
#endif

    struct window *window = window_manager_find_window(&g_window_manager, window_id);
    if (!window || !__sync_bool_compare_and_swap(&window->id_ptr, &window->id, &window->id)) return;
    struct view *view = window_manager_find_managed_window(&g_window_manager, window);
    struct window_node *node = view ? view_find_window_node(view, window->id) : NULL;
    if (!node) return;
    if (native_resize_space_visible(view->sid)) window_node_flush(node);
    else view_set_flag(view, VIEW_IS_DIRTY);
}

static void native_resize_abort(struct mouse_state *mouse_state, bool restore)
{
    uint32_t window_id = mouse_state->native_resize.window_id;
    bool claimed = mouse_state->native_resize.claimed;
    bool highlight_suppressed = mouse_state->native_resize.highlight_suppressed;
    native_resize_clear(mouse_state);
    if (restore && claimed) native_resize_restore_window(window_id);
    native_resize_restore_highlight(window_id, highlight_suppressed);
}

// Public seam for mission_control.c, which begins a session (and so must abort any
// in-progress native resize) without otherwise depending on event-loop-private state.
void event_loop_abort_native_resize(bool restore)
{
    strip_pan_cancel(false);
    native_move_clear(&g_mouse_state);
    mouse_drag_clear_feedback(&g_mouse_state);
    native_resize_abort(&g_mouse_state, restore);
}

static bool native_resize_window_is_eligible(struct window *window, struct view *view,
                                             struct window_node *node)
{
    return g_mouse_state.native_edge_resize &&
           g_mouse_state.current_action == MOUSE_MODE_NONE &&
           g_mission_control_mode == MISSION_CONTROL_MODE_INACTIVE &&
           window && view && node && !node->zoom && node->window_count == 1 &&
           view->layout == VIEW_BSP && native_resize_space_visible(view->sid) &&
           g_window_manager.focused_window_id == window->id &&
           window_check_flag(window, WINDOW_RESIZABLE) &&
           !window_check_flag(window, WINDOW_FULLSCREEN) &&
           !window_check_flag(window, WINDOW_MINIMIZE);
}

static CGRect native_resize_node_frame(struct window_node *node)
{
    return CGRectMake(node->area.x, node->area.y, node->area.w, node->area.h);
}

static uint8_t native_resize_edges_at_point(CGPoint point, CGRect frame)
{
    if (point.x < CGRectGetMinX(frame) - NATIVE_RESIZE_EDGE_TOLERANCE ||
        point.x > CGRectGetMaxX(frame) + NATIVE_RESIZE_EDGE_TOLERANCE ||
        point.y < CGRectGetMinY(frame) - NATIVE_RESIZE_EDGE_TOLERANCE ||
        point.y > CGRectGetMaxY(frame) + NATIVE_RESIZE_EDGE_TOLERANCE) return 0;

    uint8_t edges = 0;
    if (fabs(point.x - CGRectGetMinX(frame)) <= NATIVE_RESIZE_EDGE_TOLERANCE) edges |= HANDLE_LEFT;
    if (fabs(point.x - CGRectGetMaxX(frame)) <= NATIVE_RESIZE_EDGE_TOLERANCE) edges |= HANDLE_RIGHT;
    if (fabs(point.y - CGRectGetMinY(frame)) <= NATIVE_RESIZE_EDGE_TOLERANCE) edges |= HANDLE_TOP;
    if (fabs(point.y - CGRectGetMaxY(frame)) <= NATIVE_RESIZE_EDGE_TOLERANCE) edges |= HANDLE_BOTTOM;
    return edges;
}

static void native_resize_candidate_begin(CGEventRef event)
{
    if (CGEventGetIntegerValueField(event, kCGMouseEventButtonNumber) != kCGMouseButtonLeft) return;
    native_resize_abort(&g_mouse_state, true);
    if (!g_mouse_state.native_edge_resize || g_mouse_state.current_action != MOUSE_MODE_NONE ||
        g_mission_control_mode != MISSION_CONTROL_MODE_INACTIVE) return;

    struct window *window = window_manager_find_window(&g_window_manager, g_window_manager.focused_window_id);
    struct view *view = window ? window_manager_find_managed_window(&g_window_manager, window) : NULL;
    struct window_node *node = view && window ? view_find_window_node(view, window->id) : NULL;
    if (!native_resize_window_is_eligible(window, view, node)) return;

    CGRect frame = native_resize_node_frame(node);
    CGPoint point = CGEventGetLocation(event);
    uint8_t edges = native_resize_edges_at_point(point, frame);
    if (!edges) return;

    struct native_resize_state *state = &g_mouse_state.native_resize;
    state->window_id = window->id;
    state->down_location = point;
    state->observed_origin = frame.origin;
    state->observed_size = frame.size;
    state->initial_frame = frame;
    state->latest_frame = frame;
    state->edges = edges;
    state->released = false;
    state->claimed = false;
    state->provisional = false;
    state->pending_size = false;
    state->saw_resize = false;
    state->highlight_suppressed = false;
    uint32_t generation = native_resize_next_generation(state);
    native_resize_schedule(generation, NATIVE_RESIZE_TIMEOUT_MS);
}

static bool native_resize_baseline_matches(const struct native_resize_state *state,
                                           struct window_node *node)
{
    if (!node) return false;
    CGRect frame = native_resize_node_frame(node);
    return !AX_DIFF(CGRectGetMinX(state->initial_frame), CGRectGetMinX(frame)) &&
           !AX_DIFF(CGRectGetMinY(state->initial_frame), CGRectGetMinY(frame)) &&
           !AX_DIFF(CGRectGetWidth(state->initial_frame), CGRectGetWidth(frame)) &&
           !AX_DIFF(CGRectGetHeight(state->initial_frame), CGRectGetHeight(frame));
}

static uint8_t native_resize_changed_edges(const struct native_resize_state *state, CGRect frame)
{
    uint8_t changed = 0;
    if (AX_DIFF(CGRectGetMinX(state->initial_frame), CGRectGetMinX(frame))) changed |= HANDLE_LEFT;
    if (AX_DIFF(CGRectGetMaxX(state->initial_frame), CGRectGetMaxX(frame))) changed |= HANDLE_RIGHT;
    if (AX_DIFF(CGRectGetMinY(state->initial_frame), CGRectGetMinY(frame))) changed |= HANDLE_TOP;
    if (AX_DIFF(CGRectGetMaxY(state->initial_frame), CGRectGetMaxY(frame))) changed |= HANDLE_BOTTOM;
    return changed;
}

static bool native_resize_geometry_matches(const struct native_resize_state *state, CGRect frame)
{
    uint8_t changed = native_resize_changed_edges(state, frame);
    return (changed & state->edges) != 0 && (changed & ~state->edges) == 0;
}

static bool native_resize_frames_match(CGRect a, CGRect b)
{
    return !AX_DIFF(a.origin.x, b.origin.x) && !AX_DIFF(a.origin.y, b.origin.y) &&
           !AX_DIFF(a.size.width, b.size.width) && !AX_DIFF(a.size.height, b.size.height);
}

static bool native_resize_read_ax_frame(struct window *window, CGRect *frame)
{
    return window_ax_frame_with_status(window, frame);
}

static bool native_drag_read_live_frame(struct window *window, CGRect *frame)
{
#ifdef TESTS
    if (event_loop_test_native_resize_live_frame) {
        return event_loop_test_native_resize_live_frame(window, frame);
    }
#endif
    return native_resize_read_ax_frame(window, frame);
}

static bool native_resize_geometry_is_provisional(const struct native_resize_state *state, CGRect frame)
{
    uint8_t changed = native_resize_changed_edges(state, frame);
    uint8_t provisional = 0;
    if (state->edges & HANDLE_LEFT) provisional |= HANDLE_RIGHT;
    if (state->edges & HANDLE_TOP) provisional |= HANDLE_BOTTOM;
    uint8_t allowed = state->edges | provisional;
    return (changed & provisional) != 0 && (changed & ~allowed) == 0;
}

static bool native_resize_has_settled_geometry(const struct native_resize_state *state)
{
    return state->claimed && state->saw_resize && !state->provisional && !state->pending_size &&
           native_resize_geometry_matches(state, state->latest_frame);
}

static uint64_t native_resize_post_release_delay(const struct native_resize_state *state)
{
    return native_resize_has_settled_geometry(state) ? NATIVE_RESIZE_SETTLED_QUIESCENCE_MS
                                                      : NATIVE_RESIZE_TRAILING_GRACE_MS;
}

static bool native_resize_move_matches(const struct native_resize_state *state, CGPoint origin)
{
    bool moved_x = AX_DIFF(CGRectGetMinX(state->initial_frame), origin.x);
    bool moved_y = AX_DIFF(CGRectGetMinY(state->initial_frame), origin.y);
    if (!moved_x && !moved_y) return false;
    if (moved_x && !(state->edges & HANDLE_LEFT)) return false;
    if (moved_y && !(state->edges & HANDLE_TOP)) return false;
    return true;
}

static bool native_resize_observe(struct window *window, struct view *view,
                                  struct window_node *node, CGRect frame, bool resized)
{
    struct native_resize_state *state = &g_mouse_state.native_resize;
    if (!state->window_id || state->window_id != window->id) return false;
    if (!native_resize_window_is_eligible(window, view, node) ||
        !native_resize_baseline_matches(state, node)) {
        native_resize_abort(&g_mouse_state, false);
        return false;
    }

    bool settled = false;
    if (resized) {
        if (native_resize_geometry_matches(state, frame)) {
            state->observed_origin = frame.origin;
            state->observed_size = frame.size;
            state->latest_frame = frame;
            state->pending_size = false;
            settled = true;
        } else {
            if (!(state->edges & (HANDLE_LEFT | HANDLE_TOP))) {
                native_resize_abort(&g_mouse_state, false);
                return false;
            }
            state->observed_size = frame.size;
            state->pending_size = true;
            CGRect merged = { state->observed_origin, state->observed_size };
            if (native_resize_geometry_matches(state, merged)) {
                state->latest_frame = merged;
                state->pending_size = false;
                settled = true;
            } else if (!native_resize_geometry_is_provisional(state, frame) &&
                       !native_resize_geometry_is_provisional(state, merged)) {
                native_resize_abort(&g_mouse_state, false);
                return false;
            }
        }
        state->provisional = !settled;
        if (settled) state->saw_resize = true;
    } else {
        if (!native_resize_move_matches(state, frame.origin)) {
            native_resize_abort(&g_mouse_state, false);
            return false;
        }
        state->observed_origin = frame.origin;
        CGRect merged = { state->observed_origin, state->observed_size };
        if (state->pending_size && native_resize_geometry_matches(state, merged)) {
            state->latest_frame = merged;
            state->provisional = false;
            state->pending_size = false;
            state->saw_resize = true;
        } else {
            state->provisional = true;
        }
    }

    (void) native_resize_suppress_highlight(window->id);
    state->claimed = true;
    uint32_t generation = native_resize_next_generation(state);
    native_resize_schedule(generation, state->released ? native_resize_post_release_delay(state)
                                                        : NATIVE_RESIZE_TIMEOUT_MS);
    return true;
}

static bool native_resize_reconcile_live_frame(struct window *window, struct view *view,
                                                struct window_node *node, CGRect frame)
{
    struct native_resize_state *state = &g_mouse_state.native_resize;
    if (native_resize_geometry_matches(state, frame)) {
        return native_resize_observe(window, view, node, frame, true);
    }
    if (!native_resize_geometry_is_provisional(state, frame)) return false;

    bool origin_changed = AX_DIFF(state->observed_origin.x, frame.origin.x) ||
                          AX_DIFF(state->observed_origin.y, frame.origin.y);
    bool size_changed = AX_DIFF(state->observed_size.width, frame.size.width) ||
                        AX_DIFF(state->observed_size.height, frame.size.height);
    if (!origin_changed && !size_changed) return false;

    if (origin_changed && !native_resize_observe(window, view, node, frame, false)) return false;
    if (size_changed) {
        if (!g_mouse_state.native_resize.window_id) return false;
        if (!native_resize_observe(window, view, node, frame, true)) return false;
    }
    return true;
}

static void native_resize_mouse_up(int64_t button)
{
    struct native_resize_state *state = &g_mouse_state.native_resize;
    if (button != kCGMouseButtonLeft || !state->window_id) return;
    state->released = true;
    uint32_t generation = native_resize_next_generation(state);
    native_resize_schedule(generation, native_resize_post_release_delay(state));
}

static bool update_window_notifications(void)
{
#ifdef TESTS
    ++g_window_notification_rebuild_count;
    return g_window_notification_rebuild_result;
#endif

    size_t window_count = 0;
    size_t window_capacity = 0;
    uint32_t *window_list = NULL;
    bool success = true;

    // Subscribe to every managed window for destroyed and ordered notifications.
    table_for (struct window *window, g_window_manager.window, {
        if (success && !update_window_notifications_append(&window_list, &window_count, &window_capacity, window->id)) {
            success = false;
        }
    })

    if (success && window_count <= INT_MAX) {
        CGError request_result = SLSRequestNotificationsForWindows(g_connection, window_list, (int) window_count);
        success = request_result == kCGErrorSuccess;
        if (!success) {
            warn("%s: SLSRequestNotificationsForWindows rejected %zu windows with status %d\n",
                 __FUNCTION__, window_count, request_result);
        }
    } else {
        warn("%s: could not construct a bounded notification list for %zu windows\n", __FUNCTION__, window_count);
        success = false;
    }

    free(window_list);
    return success;
}

void event_loop_request_active_window_highlight_refresh(void)
{
    (void) event_loop_post(&g_event_loop, ACTIVE_WINDOW_HIGHLIGHT_REFRESH, NULL, 0);
}

void event_loop_active_window_highlight_target_did_change(void)
{
}

static bool window_focus_should_center_mouse(struct window *focused_window, struct window *window, uint32_t ffm_window_id)
{
    return window && ffm_window_id != window->id && window->is_eligible &&
           (!focused_window || focused_window->is_eligible);
}

#define WINDOW_RECONCILE_DELAY_MS 300u
#define WINDOW_RECONCILE_SLOT_COUNT 64

struct window_reconcile_context
{
    uint64_t sid;
    uint64_t token;
};

struct window_reconcile_slot
{
    uint64_t sid;
    uint64_t token;
};

static pthread_mutex_t window_reconcile_lock = PTHREAD_MUTEX_INITIALIZER;
static struct window_reconcile_slot window_reconcile_slots[WINDOW_RECONCILE_SLOT_COUNT];
static volatile uint64_t window_reconcile_token_counter;

#ifdef TESTS
static uint64_t (*event_loop_test_window_reconcile_space)(uint32_t);
static void (*event_loop_test_window_reconcile_schedule)(uint64_t, uint64_t, uint64_t);
static bool (*event_loop_test_window_reconcile_visible)(uint64_t);
static bool (*event_loop_test_window_reconcile_user)(uint64_t);
static CGError (*event_loop_test_window_reconcile_ordered_query)(int, uint32_t, uint8_t *);
static bool (*event_loop_test_window_reconcile_minimized_query)(struct window *, bool *);
static bool (*event_loop_test_window_reconcile_window_on_space)(uint64_t, struct window *);
static bool (*event_loop_test_window_reconcile_application_hidden)(struct application *);
static void (*event_loop_test_window_reconcile_refresh_deminimized)(struct window *);
static void (*event_loop_test_window_reconcile_restore_window)(struct window_manager *, struct window *, uint64_t);
static void (*event_loop_test_window_reconcile_validate)(uint64_t);
static void (*event_loop_test_window_reconcile_refresh_highlight)(struct window_manager *);
#endif

static void window_reconcile_context_destroy(struct window_reconcile_context *context)
{
    free(context);
}

static uint64_t window_reconcile_next_token(void)
{
    uint64_t token = __atomic_add_fetch(&window_reconcile_token_counter, 1, __ATOMIC_RELAXED);
    if (!token) token = __atomic_add_fetch(&window_reconcile_token_counter, 1, __ATOMIC_RELAXED);
    return token;
}

static void window_reconcile_reserve(uint64_t sid, uint64_t token)
{
    pthread_mutex_lock(&window_reconcile_lock);
    int slot = -1;
    int oldest = 0;
    for (int i = 0; i < WINDOW_RECONCILE_SLOT_COUNT; ++i) {
        if (window_reconcile_slots[i].sid == sid) { slot = i; break; }
        if (!window_reconcile_slots[i].token && slot == -1) slot = i;
        if (window_reconcile_slots[i].token < window_reconcile_slots[oldest].token) oldest = i;
    }
    if (slot == -1) slot = oldest;
    window_reconcile_slots[slot] = (struct window_reconcile_slot) { sid, token };
    pthread_mutex_unlock(&window_reconcile_lock);
}

static bool window_reconcile_claim(uint64_t sid, uint64_t token)
{
    bool result = false;
    pthread_mutex_lock(&window_reconcile_lock);
    for (int i = 0; i < WINDOW_RECONCILE_SLOT_COUNT; ++i) {
        if (window_reconcile_slots[i].sid == sid && window_reconcile_slots[i].token == token) {
            window_reconcile_slots[i] = (struct window_reconcile_slot) {0};
            result = true;
            break;
        }
    }
    pthread_mutex_unlock(&window_reconcile_lock);
    return result;
}

static bool window_reconcile_is_current(uint64_t sid, uint64_t token)
{
    bool result = false;
    pthread_mutex_lock(&window_reconcile_lock);
    for (int i = 0; i < WINDOW_RECONCILE_SLOT_COUNT; ++i) {
        if (window_reconcile_slots[i].sid == sid && window_reconcile_slots[i].token == token) {
            result = true;
            break;
        }
    }
    pthread_mutex_unlock(&window_reconcile_lock);
    return result;
}

static void window_reconcile_fire(uint64_t sid, uint64_t token, uint64_t generation)
{
    if (!window_reconcile_is_current(sid, token)) return;
    struct window_reconcile_context *context = malloc(sizeof(*context));
    if (!context) {
        (void) window_reconcile_claim(sid, token);
        return;
    }
    *context = (struct window_reconcile_context) { sid, token };
    (void) event_loop_try_post_generation(&g_event_loop, generation, WINDOW_RECONCILE, context, 0);
}

static void window_reconcile_schedule_space(uint64_t sid)
{
    if (!sid) return;

    uint64_t token = window_reconcile_next_token();
    window_reconcile_reserve(sid, token);
    uint64_t generation = event_loop_generation_snapshot(&g_event_loop);
#ifdef TESTS
    if (event_loop_test_window_reconcile_schedule) {
        event_loop_test_window_reconcile_schedule(sid, token, WINDOW_RECONCILE_DELAY_MS);
        return;
    }
#endif
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, WINDOW_RECONCILE_DELAY_MS * NSEC_PER_MSEC),
                   dispatch_get_main_queue(), ^{
        window_reconcile_fire(sid, token, generation);
    });
}

static void window_reconcile_schedule(struct window *window)
{
#ifdef TESTS
    uint64_t sid = event_loop_test_window_reconcile_space
                 ? event_loop_test_window_reconcile_space(window->id)
                 : window_space(window->id);
#else
    uint64_t sid = window_space(window->id);
#endif
    window_reconcile_schedule_space(sid);
}

static bool window_reconcile_window_needs_schedule(struct window *window)
{
    return window_check_flag(window, WINDOW_ORDERED_OUT) ||
           window_check_flag(window, WINDOW_MINIMIZE);
}

static void window_reconcile_schedule_application(struct application *application)
{
    int window_count = 0;
    struct window **window_list = window_manager_find_application_windows(&g_window_manager, application, &window_count);
    for (int i = 0; i < window_count; ++i) {
        if (window_reconcile_window_needs_schedule(window_list[i])) {
            window_reconcile_schedule(window_list[i]);
        }
    }
}

static bool window_reconcile_window_is_minimized(struct window *window, bool *minimized)
{
#ifdef TESTS
    if (event_loop_test_window_reconcile_minimized_query) {
        return event_loop_test_window_reconcile_minimized_query(window, minimized);
    }
#endif
    struct window_ax_snapshot snapshot = {0};
    bool result = window_ax_snapshot_read(window->ref, WINDOW_AX_MINIMIZED, &snapshot);
    if (result) *minimized = snapshot.minimized;
    window_ax_snapshot_destroy(&snapshot);
    return result;
}

static void window_refresh_deminimized_state(struct window *window)
{
    window_clear_flag(window, WINDOW_MINIMIZE);
    window_constraints_invalidate(&window->constraints);

    if (window_ax_can_move(window)) {
        window_set_flag(window, WINDOW_MOVABLE);
    } else {
        window_clear_flag(window, WINDOW_MOVABLE);
    }

    if (window_ax_can_resize(window)) {
        window_set_flag(window, WINDOW_RESIZABLE);
    } else {
        window_clear_flag(window, WINDOW_RESIZABLE);
    }

    if (window->role) CFRelease(window->role);
    window->role = window_ax_role(window);

    if (window->subrole) CFRelease(window->subrole);
    window->subrole = window_ax_subrole(window);
}

static CGError window_reconcile_query_ordered_in(uint32_t wid, uint8_t *ordered_in)
{
#ifdef TESTS
    if (event_loop_test_window_reconcile_ordered_query) {
        return event_loop_test_window_reconcile_ordered_query(g_connection, wid, ordered_in);
    }
#endif
    return SLSWindowIsOrderedIn(g_connection, wid, ordered_in);
}

static bool window_reconcile_window_on_space(uint64_t sid, struct window *window)
{
#ifdef TESTS
    if (event_loop_test_window_reconcile_window_on_space) {
        return event_loop_test_window_reconcile_window_on_space(sid, window);
    }
#endif
    return space_manager_is_window_on_space(sid, window);
}

static bool window_reconcile_space_visible(uint64_t sid)
{
#ifdef TESTS
    if (event_loop_test_window_reconcile_visible) return event_loop_test_window_reconcile_visible(sid);
#endif
    return space_is_visible(sid);
}

static int window_reconcile_restore_windows(uint64_t sid)
{
    int restored = 0;
    table_for (struct window *window, g_window_manager.window, {
        // Wake restoration can omit the AX deminiaturized notification just as it can omit
        // WindowServer's ordered-in notification. Confirm both live states before clearing either flag.
        bool flagged_minimized = window_check_flag(window, WINDOW_MINIMIZE);
        if (!flagged_minimized && !window_check_flag(window, WINDOW_ORDERED_OUT)) continue;

        uint8_t ordered_in = 0;
        if (window_reconcile_query_ordered_in(window->id, &ordered_in) != kCGErrorSuccess || !ordered_in) continue;
        if (!window_reconcile_window_on_space(sid, window)) continue;
        // The AX query is a blocking cross-process round trip, so ask only for windows that
        // WindowServer already reports as visible on this Space.
        if (flagged_minimized) {
            bool minimized = true;
            if (!window_reconcile_window_is_minimized(window, &minimized) || minimized) continue;
#ifdef TESTS
            if (event_loop_test_window_reconcile_refresh_deminimized) {
                event_loop_test_window_reconcile_refresh_deminimized(window);
            } else {
                window_refresh_deminimized_state(window);
            }
#else
            window_refresh_deminimized_state(window);
#endif
        }
#ifdef TESTS
        if (event_loop_test_window_reconcile_restore_window) {
            event_loop_test_window_reconcile_restore_window(&g_window_manager, window, sid);
        } else {
            window_manager_window_did_order_in(&g_window_manager, window, sid);
        }
#else
        window_manager_window_did_order_in(&g_window_manager, window, sid);
#endif
        ++restored;
    })
    return restored;
}

static bool window_reconcile_is_visibility_only(struct window *window)
{
    // Order-out can accompany app hiding, minimization, or fullscreen before
    // the corresponding event has updated our cached state.
#ifdef TESTS
    bool hidden = event_loop_test_window_reconcile_application_hidden
                ? event_loop_test_window_reconcile_application_hidden(window->application)
                : application_is_hidden(window->application);
#else
    bool hidden = application_is_hidden(window->application);
#endif
    if (hidden) return false;

    struct window_ax_snapshot snapshot = {0};
    (void) window_ax_snapshot_read(window->ref, WINDOW_AX_MINIMIZED | WINDOW_AX_FULLSCREEN, &snapshot);
    bool not_fullscreen = (snapshot.valid & WINDOW_AX_FULLSCREEN) ? !snapshot.fullscreen
                        : snapshot.slot_error[WINDOW_AX_FULLSCREEN_SLOT] == kAXErrorAttributeUnsupported;
    bool eligible = not_fullscreen && (snapshot.valid & WINDOW_AX_MINIMIZED) && !snapshot.minimized;
    window_ax_snapshot_destroy(&snapshot);
    return eligible;
}

static bool window_reconcile_order_out_windows(struct view *view, const uint32_t *window_list,
                                               int window_count, bool *focused_ordered_out)
{
    bool changed = false;
    for (int i = 0; i < window_count; ++i) {
        uint32_t wid = window_list[i];
        struct window *window = window_manager_find_window(&g_window_manager, wid);
        if (!window || !__sync_bool_compare_and_swap(&window->id_ptr, &window->id, &window->id)) continue;
        if (window_manager_find_managed_window(&g_window_manager, window) != view) continue;
        if (!window->application || window->application->is_hidden ||
            window_check_flag(window, WINDOW_FULLSCREEN | WINDOW_MINIMIZE | WINDOW_ORDERED_OUT) ||
            window == g_mouse_state.window || g_mouse_state.native_resize.window_id == wid ||
            (g_mouse_state.native_move.dragging && g_mouse_state.native_move.window_id == wid)) continue;
        // An ordered-in window cannot be a missed order-out. Avoid copying
        // Space membership for both placement and stickiness in the common case.
        uint8_t ordered_in = 0;
        if (window_reconcile_query_ordered_in(wid, &ordered_in) != kCGErrorSuccess || ordered_in) continue;
        if (!window_reconcile_window_on_space(view->sid, window) || !window_manager_should_manage_window(window)) continue;
        if (!__sync_bool_compare_and_swap(&window->id_ptr, &window->id, &window->id) ||
            !window_reconcile_is_visibility_only(window)) continue;
        // The OS can switch Spaces or invalidate this AX identity while the queries run.
        if (!window_reconcile_space_visible(view->sid)) break;
        if (!window_reconcile_window_on_space(view->sid, window) ||
            !__sync_bool_compare_and_swap(&window->id_ptr, &window->id, &window->id)) continue;

        window_manager_window_did_order_out(&g_window_manager, window, false);
        changed = true;
        if (wid == g_window_manager.focused_window_id) *focused_ordered_out = true;
    }
    return changed;
}

static void window_reconcile_ordered_out_focus(struct view *view);

static EVENT_HANDLER(WINDOW_RECONCILE)
{
    (void) param1;
    struct window_reconcile_context event = *(struct window_reconcile_context *) context;
    window_reconcile_context_destroy(context);
    if (!window_reconcile_claim(event.sid, event.token)) return;
    if (!window_reconcile_space_visible(event.sid)) return;
#ifdef TESTS
    bool user = event_loop_test_window_reconcile_user
              ? event_loop_test_window_reconcile_user(event.sid)
              : space_is_user(event.sid);
#else
    bool user = space_is_user(event.sid);
#endif
    if (!user) return;

    struct view *view = table_find(&g_space_manager.view, &event.sid);
    if (!view) return;
    // Snapshot IDs before any tree edits: collapse can free nodes, and freshly
    // restored windows need not be sampled again in this pass.
    int window_count = 0;
    const uint32_t *window_list = NULL;
    if ((view->layout == VIEW_BSP || view_layout_is_tracks(view->layout)) &&
        view->root && !view_is_invalid(view) && !mission_control_is_active()) {
        window_list = view_find_window_list(view, &window_count);
    }
    // Live visibility state is independent of whether this Space tiles windows.
    int restored = window_reconcile_restore_windows(event.sid);
    bool focused_ordered_out = false;
    bool ordered_out = window_reconcile_order_out_windows(view, window_list, window_count, &focused_ordered_out);
    if (view->layout != VIEW_FLOAT) {
#ifdef TESTS
        if (event_loop_test_window_reconcile_validate) {
            event_loop_test_window_reconcile_validate(event.sid);
        } else {
            window_manager_validate_and_check_for_windows_on_space(&g_space_manager, &g_window_manager, event.sid);
        }
#else
        window_manager_validate_and_check_for_windows_on_space(&g_space_manager, &g_window_manager, event.sid);
#endif
    }
    // Inventory reconciliation normally flushes the dirty view. An inventory
    // failure must not prevent confirmed order-outs from updating the layout.
    if (ordered_out && view_is_dirty(view)) {
        if (view_layout_is_tracks(view->layout)) view_update(view);
        view_flush(view);
    }
    window_reconcile_ordered_out_focus(view);
    if (restored || focused_ordered_out) {
#ifdef TESTS
        if (event_loop_test_window_reconcile_refresh_highlight) {
            event_loop_test_window_reconcile_refresh_highlight(&g_window_manager);
        } else {
            window_manager_refresh_active_window_highlight(&g_window_manager);
        }
#else
        window_manager_refresh_active_window_highlight(&g_window_manager);
#endif
    }
    if (restored || ordered_out) menu_bar_manager_mark_dirty(MENU_BAR_DIRTY_WINDOW);
}

static void event_loop_update_hotkey_focused_window(struct window *window)
{
    char title[DECLARATIVE_CONFIG_MAX_STRING_BYTES + 1] = {0};
    if (window && window->title) {
        if (!CFStringGetCString(window->title, title, sizeof(title), kCFStringEncodingUTF8)) title[0] = '\0';
    }
    hotkey_manager_update_focused_window_title(window && window->application ? window->application->pid : 0,
                                               window ? title : NULL);
}

static void window_did_receive_focus(struct window_manager *wm, struct mouse_state *ms, struct window *window)
{
    if (ms->native_resize.window_id && ms->native_resize.window_id != window->id) {
        native_resize_abort(ms, true);
    }
    bool focus_changed = wm->focused_window_id != window->id;
    struct window *focused_window = window_manager_find_window(wm, wm->focused_window_id);
    struct view *previous_view = focused_window ? window_manager_find_managed_window(wm, focused_window) : NULL;
    if (focused_window && focused_window != window && window_space(focused_window->id) == window_space(window->id)) {
        window_manager_set_window_opacity(wm, focused_window, g_window_manager.normal_window_opacity);
    }

    window_manager_set_window_opacity(wm, window, wm->active_window_opacity);

    if (wm->focused_window_id != window->id) {
        if (window_focus_should_center_mouse(focused_window, window, ms->ffm_window_id)) {
            window_manager_center_mouse(wm, window);
        }

        wm->last_window_id = wm->focused_window_id;
    }

    // A reused palette can belong to a different document each time it opens.
    window->dim_main_window_id = 0;
    wm->focused_window_id = window->id;
    wm->focused_window_psn = window->application->psn;
    event_loop_update_hotkey_focused_window(window);
    ms->ffm_window_id = 0;
    window_manager_refresh_active_window_highlight(wm);
    if (focus_changed) event_loop_active_window_highlight_target_did_change();

    struct view *view = window_manager_find_managed_window(&g_window_manager, window);
    if (focus_changed && (view || window_reconcile_window_needs_schedule(window))) {
        window_reconcile_schedule(window);
    }
    enum strip_pan_focus_result pan_focus = (focus_changed || strip_pan_is_active_target(window->id))
        ? strip_pan_focus_changed(view, window->id)
        : STRIP_PAN_FOCUS_NONE;
    if (focus_changed && previous_view && previous_view != view && view_layout_is_accordion(previous_view->layout)) {
        view_update(previous_view);
        view_flush(previous_view);
    }
    if (!view) return;

    if ((focus_changed || pan_focus == STRIP_PAN_FOCUS_COMMIT_DIRECT) && view->layout == VIEW_SCROLLING) {
        window_node_make_window_order_head(view->root, window->id);
        if (pan_focus == STRIP_PAN_FOCUS_COMMIT_DIRECT) {
            view_update(view);
            view_flush_direct(view);
        } else if (pan_focus != STRIP_PAN_FOCUS_KEEP_PAN) {
            view_update(view);
            view_flush(view);
        }
        return;
    }
    if (focus_changed && view_layout_is_accordion(view->layout)) {
        view_update(view);
        view_flush(view);
        return;
    }

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node || node->window_count <= 1) return;

    window_node_make_window_order_head(node, window->id);
}

void event_loop_window_inventory_did_change(void)
{
    menu_bar_manager_mark_dirty(MENU_BAR_DIRTY_WINDOW);

    update_window_notifications();
}

static struct window *event_loop_focus_fallback_focused_window(struct window_manager *wm)
{
    return window_manager_focused_window(wm);
}

static struct window *event_loop_focus_fallback_recent_window(struct window_manager *wm)
{
    return window_manager_find_recent_managed_window(wm);
}

static bool event_loop_focus_fallback_window_is_on_active_space(struct window *window)
{
    if (window_is_sticky(window->id)) return true;

    uint64_t active_sid = space_manager_active_space();
    uint64_t window_sid = window_space(window->id);
    return active_sid && window_sid && active_sid == window_sid;
}

static void event_loop_focus_fallback_focus_window(struct window *window)
{
    window_manager_focus_window_with_raise(&window->application->psn, window->id, window->ref);
}

#ifdef TESTS
static struct window *(*event_loop_focus_fallback_find_focused)(struct window_manager *) = event_loop_focus_fallback_focused_window;
static struct window *(*event_loop_focus_fallback_find_recent)(struct window_manager *) = event_loop_focus_fallback_recent_window;
static bool (*event_loop_focus_fallback_is_on_active_space)(struct window *) = event_loop_focus_fallback_window_is_on_active_space;
static void (*event_loop_focus_fallback_focus)(struct window *) = event_loop_focus_fallback_focus_window;
static void (*event_loop_focus_fallback_entry_test_hook)(void);
static void (*event_loop_focus_fallback_rejection_test_hook)(void);
#else
#define event_loop_focus_fallback_find_focused event_loop_focus_fallback_focused_window
#define event_loop_focus_fallback_find_recent event_loop_focus_fallback_recent_window
#define event_loop_focus_fallback_is_on_active_space event_loop_focus_fallback_window_is_on_active_space
#define event_loop_focus_fallback_focus event_loop_focus_fallback_focus_window
#endif

void event_loop_request_window_focus_fallback(void)
{
    if (g_window_manager.window_focus_fallback != WINDOW_FOCUS_FALLBACK_RECENT) return;
    uint32_t expected = 0;
    if (!__atomic_compare_exchange_n(&window_focus_fallback_reserved, &expected, 1, false,
                                     __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    if (!event_loop_try_post(&g_event_loop, WINDOW_FOCUS_FALLBACK, NULL, 0)) {
#ifdef TESTS
        if (event_loop_focus_fallback_rejection_test_hook) event_loop_focus_fallback_rejection_test_hook();
#endif
    }
}

static void event_loop_request_window_focus_fallback_for_event(enum event_type type)
{
    if (type == WINDOW_DESTROYED || type == WINDOW_MINIMIZED || type == APPLICATION_HIDDEN) {
        event_loop_request_window_focus_fallback();
    }
}

static void application_window_collection_update_inventory(int previous_window_count, int window_count)
{
    if (previous_window_count != window_count) {
        event_loop_window_inventory_did_change();
    }
}

#define EVENT_LOOP_BATCHED_VIEW_LINEAR_LIMIT 32

#ifdef TESTS
static void *(*event_loop_batched_view_calloc)(size_t, size_t) = calloc;
static void (*event_loop_batched_view_update)(struct view *) = view_update;
static void (*event_loop_batched_view_flush)(struct view *) = view_flush;
#else
#define event_loop_batched_view_calloc calloc
#define event_loop_batched_view_update view_update
#define event_loop_batched_view_flush view_flush
#endif

static int event_loop_compact_unique_views_linear(struct view **views, int count)
{
    int unique_count = 0;
    for (int i = 0; i < count; ++i) {
        bool duplicate = false;
        for (int j = 0; j < unique_count; ++j) {
            if (views[j] == views[i]) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate) views[unique_count++] = views[i];
    }
    return unique_count;
}

static int event_loop_compact_unique_views(struct view **views, int count)
{
    if (count <= 1) return max(0, count);
    if (count <= EVENT_LOOP_BATCHED_VIEW_LINEAR_LIMIT) {
        return event_loop_compact_unique_views_linear(views, count);
    }

    size_t needed = (size_t) count * 2;
    size_t capacity = 64;
    while (capacity < needed) capacity *= 2;

    struct view **seen = event_loop_batched_view_calloc(capacity, sizeof(*seen));
    if (!seen) return event_loop_compact_unique_views_linear(views, count);

    int unique_count = 0;
    size_t mask = capacity - 1;
    for (int i = 0; i < count; ++i) {
        struct view *view = views[i];
        size_t slot = (((uintptr_t) view >> 4) * UINT64_C(11400714819323198485)) & mask;
        while (seen[slot] && seen[slot] != view) slot = (slot + 1) & mask;
        if (seen[slot]) continue;

        seen[slot] = view;
        views[unique_count++] = view;
    }

    free(seen);
    return unique_count;
}

static void event_loop_flush_batched_views(struct view **views, int count)
{
    count = event_loop_compact_unique_views(views, count);
    for (int i = 0; i < count; ++i) {
        struct view *view = views[i];
        if (!view_is_dirty(view)) continue;
        if (view_layout_has_window_areas(view->layout)) event_loop_batched_view_update(view);
        event_loop_batched_view_flush(view);
    }
}

static bool event_loop_enqueue(struct event_loop *event_loop, enum event_type type, void *context, int param1);
static uint64_t process_manager_pack_psn(ProcessSerialNumber psn);

struct application_front_switched_event
{
    ProcessSerialNumber psn;
    pid_t pid;
    uint64_t generation;
    bool replay;
};

#ifdef TESTS
static void *(*event_loop_application_front_switched_alloc)(size_t) = malloc;
#define EVENT_LOOP_APPLICATION_FRONT_SWITCHED_ALLOC(size) event_loop_application_front_switched_alloc(size)
#else
#define EVENT_LOOP_APPLICATION_FRONT_SWITCHED_ALLOC(size) malloc(size)
#endif

static struct application_front_switched_event *event_loop_create_application_front_switched(struct process *process, uint64_t generation, bool replay)
{
    struct application_front_switched_event *event = EVENT_LOOP_APPLICATION_FRONT_SWITCHED_ALLOC(sizeof(struct application_front_switched_event));
    if (!event) return NULL;

    event->psn = process->psn;
    event->pid = process->pid;
    event->generation = generation;
    event->replay = replay;
    return event;
}

#ifdef TESTS
static bool (*event_loop_test_post_replayed_front_switched)(struct process *, uint64_t);
#endif

static bool event_loop_post_application_front_switched(struct process *process, uint64_t generation, bool replay)
{
    struct application_front_switched_event *event = event_loop_create_application_front_switched(process, generation, replay);
    if (!event) return false;
    return event_loop_try_post(&g_event_loop, APPLICATION_FRONT_SWITCHED, event, 0);
}

static bool event_loop_post_tracked_application_front_switched(struct process *process, uint64_t generation)
{
    if (event_loop_post_application_front_switched(process, generation, false)) return true;

    pthread_mutex_lock(&g_process_manager_front_switch_lock);
    uint64_t current_generation = __atomic_load_n(&g_process_manager.front_switch_generation, __ATOMIC_ACQUIRE);
    if (!__atomic_load_n(&process->terminated, __ATOMIC_RELAXED) && generation == current_generation) {
        window_manager_add_lost_front_switched_event(&g_window_manager, &process->psn, generation);
    }
    pthread_mutex_unlock(&g_process_manager_front_switch_lock);
    event_loop_post_application_launched(process);
    return false;
}

static bool event_loop_replay_lost_front_switched(struct process *process)
{
    bool had_record = false;
    bool retry = false;
    pthread_mutex_lock(&g_process_manager_front_switch_lock);

    uint64_t generation = window_manager_find_lost_front_switched_event(&g_window_manager, &process->psn);
    if (!generation) goto out;
    had_record = true;

    uint64_t current_generation = __atomic_load_n(&g_process_manager.front_switch_generation, __ATOMIC_ACQUIRE);
    if (__atomic_load_n(&process->terminated, __ATOMIC_RELAXED) || generation != current_generation) {
        window_manager_remove_lost_front_switched_event(&g_window_manager, &process->psn);
        goto out;
    }

#ifdef TESTS
    bool posted = event_loop_test_post_replayed_front_switched
                ? event_loop_test_post_replayed_front_switched(process, generation)
                : event_loop_post_application_front_switched(process, generation, true);
#else
    bool posted = event_loop_post_application_front_switched(process, generation, true);
#endif
    if (posted) window_manager_remove_lost_front_switched_event(&g_window_manager, &process->psn);
    else retry = true;

out:
    pthread_mutex_unlock(&g_process_manager_front_switch_lock);
    if (retry) event_loop_post_application_launched(process);
    return had_record;
}

static void event_loop_converge_tracked_front_switched(struct process *process)
{
    if (event_loop_replay_lost_front_switched(process)) return;

    uint64_t identity = ((uint64_t) (uint32_t) process->psn.highLongOfPSN << 32) |
                        (uint32_t) process->psn.lowLongOfPSN;
    pthread_mutex_lock(&g_process_manager_front_switch_lock);
    uint64_t generation = __atomic_load_n(&g_process_manager.front_switch_generation, __ATOMIC_ACQUIRE);
    bool is_current = !process_is_terminated(process) &&
                      __atomic_load_n(&g_process_manager.front_switch_psn, __ATOMIC_ACQUIRE) == identity;
    pthread_mutex_unlock(&g_process_manager_front_switch_lock);
    if (is_current) event_loop_post_tracked_application_front_switched(process, generation);
}

static uint64_t event_loop_take_initial_rule_space(struct window *window)
{
    // A successful rule send can be a no-op if the window is already on its target.
    // Keep that target authoritative for the first tile, not subsequent events.
    uint64_t sid = window->initial_rule_space_id;
    window->initial_rule_space_id = 0;
    return sid;
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-parameter"
void event_loop_process_application_windows(struct window **window_list, int window_count, bool preserve_existing_space)
{
    uint32_t prev_window_id = g_window_manager.focused_window_id;

    uint64_t sid = 0;
    bool origin_fixed = false;
    if (!preserve_existing_space) window_manager_capture_window_origin(&sid, &origin_fixed);

    int view_count = 0;
    struct view **view_list = ts_alloc_list(struct view *, window_count);

    for (int i = 0; i < window_count; ++i) {
        struct window *window = window_list[i];
        uint64_t rule_sid = event_loop_take_initial_rule_space(window);

        if (window_manager_should_manage_window(window) && !window_manager_find_managed_window(&g_window_manager, window)) {
            uint64_t target_sid = origin_fixed ? (rule_sid ? rule_sid : sid) : window_space(window->id);

            struct view *view = space_manager_find_view(&g_space_manager, target_sid);
            if (view && view->layout != VIEW_FLOAT) {
                // Batch tree changes, but reserve managed publication before mutation.
                enum managed_window_result managed_result = window_manager_tile_window_on_space(&g_space_manager,
                                                                                                  &g_window_manager,
                                                                                                  window, target_sid,
                                                                                                  prev_window_id, false);
                if (managed_result == MANAGED_WINDOW_FAILED) continue;
                view_set_flag(view, VIEW_IS_DIRTY);
                view_list[view_count++] = view;
                prev_window_id = window->id;
            }
        }

        if (window_manager_is_window_eligible(window)) {
            event_signal_push(SIGNAL_WINDOW_CREATED, window);
        }
    }

    //
    // @cleanup
    //
    // :AXBatching
    //
    // NOTE(asmvik): Flush previously batched operations if the view is marked as dirty.
    // This is necessary to make sure that we do not call the AX API for each modification to the tree.
    //

    event_loop_flush_batched_views(view_list, view_count);
}

#ifdef TESTS
static NSRunningApplication *(*event_loop_test_create_running_application)(struct process *) = workspace_application_create_running_ns_application;
static bool (*event_loop_test_application_finished)(struct process *) = workspace_application_is_finished_launching;
static bool (*event_loop_test_application_observable)(struct process *) = workspace_application_is_observable;
static pid_t (*event_loop_test_ax_window_pid)(AXUIElementRef);
static bool (*event_loop_test_window_ref_is_window)(AXUIElementRef);
static struct application *(*event_loop_test_application_for_window_id)(uint32_t);
static void (*event_loop_test_adopt_created)(AXUIElementRef, struct application *);
#endif

// The retained NSRunningApplication is transferred into process->ns_application
// and released by workspace_application_destroy_running_ns_application. The
// analyzer cannot follow that ownership through the atomic void-pointer field.
static EVENT_HANDLER(APPLICATION_LAUNCHED)
{
    struct process *process = context;

    if (__atomic_load_n(&process->terminated, __ATOMIC_RELAXED)) {
        debug("%s: %s (%d) terminated during launch\n", __FUNCTION__, process->name, process->pid);
        window_manager_remove_lost_front_switched_event(&g_window_manager, &process->psn);
        return;
    }

    if (!__atomic_load_n(&process->ns_application, __ATOMIC_RELAXED)) {
        debug("%s: %s (%d) missing ns_application. fetching..\n", __FUNCTION__, process->name, process->pid);
#ifdef TESTS
        __atomic_store_n(&process->ns_application, event_loop_test_create_running_application(process), __ATOMIC_RELEASE);
#else
        [[clang::suppress]] {
            __atomic_store_n(&process->ns_application,
                             workspace_application_create_running_ns_application(process),
                             __ATOMIC_RELEASE);
        }
#endif

        if (!__atomic_load_n(&process->ns_application, __ATOMIC_RELAXED)) {
            debug("%s: %s (%d) unable to fetch ns_application..\n", __FUNCTION__, process->name, process->pid);

            event_loop_schedule_application_launch_retry(process);
            return;
        }
    }

#ifdef TESTS
    if (!event_loop_test_application_finished(process)) {
#else
    if (!workspace_application_is_finished_launching(process)) {
#endif
        debug("%s: %s (%d) is not finished launching, subscribing to finishedLaunching changes\n", __FUNCTION__, process->name, process->pid);
        workspace_application_observe_finished_launching(g_workspace_context, process);

        //
        // NOTE(asmvik): Do this again in case of race-conditions between the previous check and key-value observation subscription.
        // Not actually sure if this can happen in practice..
        //

#ifdef TESTS
        if (event_loop_test_application_finished(process)) {
#else
        if (workspace_application_is_finished_launching(process)) {
#endif
            @try {
                NSRunningApplication *application = __atomic_load_n(&process->ns_application, __ATOMIC_RELAXED);
                if (application && [application observationInfo]) {
                    [application removeObserver:g_workspace_context forKeyPath:@"finishedLaunching" context:process];
                }
            } @catch (NSException * __unused exception) {}
        } else { return; }
    }

#ifdef TESTS
    if (!event_loop_test_application_observable(process)) {
#else
    if (!workspace_application_is_observable(process)) {
#endif
        debug("%s: %s (%d) is not observable, subscribing to activationPolicy changes\n", __FUNCTION__, process->name, process->pid);
        workspace_application_observe_activation_policy(g_workspace_context, process);

        //
        // NOTE(asmvik): Do this again in case of race-conditions between the previous check and key-value observation subscription.
        // Not actually sure if this can happen in practice..
        //

#ifdef TESTS
        if (event_loop_test_application_observable(process)) {
#else
        if (workspace_application_is_observable(process)) {
#endif
            @try {
                NSRunningApplication *application = __atomic_load_n(&process->ns_application, __ATOMIC_RELAXED);
                if (application && [application observationInfo]) {
                    [application removeObserver:g_workspace_context forKeyPath:@"activationPolicy" context:process];
                }
            } @catch (NSException * __unused exception) {}
        } else { return; }
    }

    //
    // NOTE(asmvik): If we somehow receive a duplicate launched event due to the subscription-timing-mess above,
    // simply ignore the event..
    //

    struct application *application = window_manager_find_application(&g_window_manager, process->pid);
    if (application) {
        event_loop_converge_tracked_front_switched(process);
        return;
    } else {
        application = application_create(process);
    }
    if (!application) {
        event_loop_schedule_application_launch_retry(process);
        return;
    }

    if (!application_observe(application)) {
        bool ax_retry = application->ax_retry;

        application_unobserve(application);
        application_destroy(application);
        debug("%s: could not observe notifications for %s (%d) (%d)\n", __FUNCTION__, process->name, process->pid, ax_retry);

        if (ax_retry) event_loop_schedule_application_launch_retry(process);

        return;
    }

    debug("%s: %s (%d)\n", __FUNCTION__, process->name, process->pid);
    if (!window_manager_add_application(&g_window_manager, application)) {
        application_unobserve(application);
        application_destroy(application);
        event_loop_schedule_application_launch_retry(process);
        return;
    }
    event_loop_converge_tracked_front_switched(process);
    process_launch_retries_reset(process);
    event_signal_push(SIGNAL_APPLICATION_LAUNCHED, application);

    int previous_window_count = g_window_manager.window.count;
    int window_count;
    struct window **window_list = window_manager_add_application_windows(&g_space_manager, &g_window_manager, application, &window_count);

    //
    // NOTE: The AX API only returns windows on visible spaces. An application that restores its windows on
    // an inactive space while launching (e.g. relaunch after an update) would otherwise never have them tracked.
    //

    application_window_collection_update_inventory(previous_window_count, g_window_manager.window.count);
    event_loop_process_application_windows(window_list, window_count, false);
    buf_free(window_list);
}

static void event_loop_clear_window_identity(struct window_manager *wm, uint32_t window_id)
{
    window_manager_remove_lost_focused_event(wm, window_id);
    if (wm->focused_window_id == window_id) {
        wm->focused_window_id = 0;
        wm->focused_window_psn = (ProcessSerialNumber) {0};
        event_loop_update_hotkey_focused_window(NULL);
        window_manager_hide_active_window_highlight(wm);
        event_loop_active_window_highlight_target_did_change();
    }
    if (wm->last_window_id == window_id) wm->last_window_id = 0;
}

static void event_loop_clear_terminated_front_identity(struct process *process)
{
    if (psn_equals(&g_process_manager.front_psn, &process->psn)) {
        g_process_manager.front_pid = 0;
        g_process_manager.front_psn = (ProcessSerialNumber) {0};
    }
    if (psn_equals(&g_process_manager.last_front_psn, &process->psn)) {
        g_process_manager.last_front_pid = 0;
        g_process_manager.last_front_psn = (ProcessSerialNumber) {0};
    }
}

static EVENT_HANDLER(APPLICATION_TERMINATED)
{
    struct process *process = context;
    bool destroyed_windows = false;
    window_manager_remove_lost_front_switched_event(&g_window_manager, &process->psn);

    struct application *application = window_manager_find_application(&g_window_manager, process->pid);

    if (!application || !psn_equals(&application->psn, &process->psn)) {
        debug("%s: %s (%d) (not observed or stale)\n", __FUNCTION__, process->name, process->pid);
        event_loop_clear_terminated_front_identity(process);
        goto out;
    }

    debug("%s: %s (%d)\n", __FUNCTION__, process->name, process->pid);
    event_signal_push(SIGNAL_APPLICATION_TERMINATED, application);
    event_loop_clear_terminated_front_identity(process);
    window_manager_ffm_application_terminated(&g_window_manager, application);
    window_manager_remove_application(&g_window_manager, application->pid);
    rule_cancel_one_shots(application);
    application->launch_refresh = false;

    window_manager_remove_application_refresh(&g_window_manager, application);

    int window_count;
    struct window **window_list = window_manager_find_application_windows(&g_window_manager, application, &window_count);
    destroyed_windows = window_count > 0;

    int view_count = 0;
    struct view **view_list = ts_alloc_list(struct view *, window_count);

    for (int i = 0; i < window_count; ++i) {
        struct window *window = window_list[i];

        if (!__sync_bool_compare_and_swap(&window->id_ptr, &window->id, NULL)) {
            window->application = NULL;
            continue;
        }

        struct view *view = window_manager_find_managed_window(&g_window_manager, window);
        if (view) {

            //
            // @cleanup
            //
            // :AXBatching
            //
            // NOTE(asmvik): Batch all operations and mark the view as dirty so that we can perform a single flush,
            // making sure that each window is only moved and resized a single time, when the final layout has been computed.
            // This is necessary to make sure that we do not call the AX API for each modification to the tree.
            //

            view_remove_window_node(view, window);
            window_manager_remove_managed_window(&g_window_manager, window->id);

            view_set_flag(view, VIEW_IS_DIRTY);
            view_list[view_count++] = view;
        }

        if (g_mouse_state.window == window || g_mouse_state.preview_target == window->id)
            mouse_drag_clear_feedback(&g_mouse_state);
        if (g_mouse_state.window == window) g_mouse_state.window = NULL;
        if (g_mouse_state.native_resize.window_id == window->id) native_resize_clear(&g_mouse_state);
        if (g_mouse_state.native_move.window_id == window->id) native_move_clear(&g_mouse_state);
        if (g_mouse_state.ffm_window_id == window->id) g_mouse_state.ffm_window_id = 0;

        if (window->is_eligible) {
            event_signal_push(SIGNAL_WINDOW_DESTROYED, window);
        }
        event_loop_clear_window_identity(&g_window_manager, window->id);

        window_manager_remove_scratchpad_for_window(&g_window_manager, window, false);
        window_manager_remove_window(&g_window_manager, window->id);
        window_unobserve(window);
        window_destroy(window);
    }

    application_unobserve(application);
    application_destroy(application);
    application_window_collection_update_inventory(window_count, 0);

    //
    // @cleanup
    //
    // :AXBatching
    //
    // NOTE(asmvik): Flush previously batched operations if the view is marked as dirty.
    // This is necessary to make sure that we do not call the AX API for each modification to the tree.
    //

    event_loop_flush_batched_views(view_list, view_count);

out:
    if (destroyed_windows) event_loop_request_window_focus_fallback_for_event(WINDOW_DESTROYED);
    process_destroy(process);
}

static struct application *event_loop_find_processed_front_application(void)
{
    struct application *application = window_manager_find_application(&g_window_manager, g_process_manager.front_pid);
    if (!application || !psn_equals(&application->psn, &g_process_manager.front_psn)) return NULL;
    return application;
}

static void event_loop_handle_window_created(
    AXUIElementRef CF_CONSUMED window_ref, struct application *application,
    uint64_t origin_sid, bool origin_fixed, uint8_t identity_attempt,
    bool one_shot_rules, pid_t one_shot_owner_pid, bool suppress_rule_follow);

static struct application *event_loop_application_for_window_id(uint32_t window_id)
{
#ifdef TESTS
    return event_loop_test_application_for_window_id
         ? event_loop_test_application_for_window_id(window_id)
         : NULL;
#else
    int connection = 0;
    pid_t pid = 0;
    if (SLSGetWindowOwner(g_connection, window_id, &connection) != kCGErrorSuccess ||
        SLSConnectionGetPID(connection, &pid) != kCGErrorSuccess || pid <= 0) return NULL;
    return window_manager_find_application(&g_window_manager, pid);
#endif
}

// window_manager_copy_application_window_ref returns an owned reference. Test
// hooks and event_loop_handle_window_created both consume it; the analyzer does
// not model that callback/handler ownership contract across the branch.
static bool event_loop_try_adopt_focused_window(struct application *application, uint32_t window_id)
{
    if (!application || !window_id || application->adopt_attempted_window_id == window_id) return false;
    AXUIElementRef window_ref = NULL;
    [[clang::suppress]] {
        window_ref = window_manager_copy_application_window_ref(application, window_id);
    }
    if (!window_ref) return false;

    application->adopt_attempted_window_id = window_id;
    debug("%s: %s %d\n", __FUNCTION__, application->name, window_id);
#ifdef TESTS
    if (event_loop_test_adopt_created) {
        event_loop_test_adopt_created(window_ref, application);
        return true;
    }
#endif
    event_loop_handle_window_created((AXUIElementRef) CFRetain(window_ref), application,
                                     0, false, 0, true, 0, false);
    CFRelease(window_ref);
    return true;
}

static void event_loop_application_front_commit_focus(struct application *application, uint32_t focused_window_id)
{
    if (!focused_window_id) {
        strip_pan_cancel(strip_pan_can_flush());
        struct window *focused_window = window_manager_find_window(&g_window_manager, g_window_manager.focused_window_id);
        if (focused_window) {
            window_manager_set_window_opacity(&g_window_manager, focused_window, g_window_manager.normal_window_opacity);
        }

        g_window_manager.last_window_id = g_window_manager.focused_window_id;
        g_window_manager.focused_window_id = 0;
        g_window_manager.focused_window_psn = application->psn;
        event_loop_update_hotkey_focused_window(NULL);
        g_mouse_state.ffm_window_id = 0;
        window_manager_hide_active_window_highlight(&g_window_manager);
        event_loop_active_window_highlight_target_did_change();
        return;
    }

    struct window *window = window_manager_find_window(&g_window_manager, focused_window_id);
    if (!window) {
        strip_pan_cancel(strip_pan_can_flush());
        struct window *focused_window = window_manager_find_window(&g_window_manager, g_window_manager.focused_window_id);
        if (focused_window) {
            window_manager_set_window_opacity(&g_window_manager, focused_window, g_window_manager.normal_window_opacity);
        }

        (void) window_manager_add_lost_focused_event(&g_window_manager, focused_window_id);
        window_manager_hide_active_window_highlight(&g_window_manager);
        (void) event_loop_try_adopt_focused_window(application, focused_window_id);
        return;
    }

    application->adopt_attempted_window_id = 0;
    (void) window_manager_refresh_window_ref(&g_window_manager, window);
    window_did_receive_focus(&g_window_manager, &g_mouse_state, window);
    event_signal_push(SIGNAL_WINDOW_FOCUSED, window);
}

static void event_loop_application_front_update_focus(struct application *application)
{
    event_loop_application_front_commit_focus(application, application_focused_window(application));
}

static void event_loop_application_front_push_signal(enum signal_type type, void *context)
{
    event_signal_push(type, context);
}

#ifdef TESTS
static void (*event_loop_update_application_front_focus)(struct application *) = event_loop_application_front_update_focus;
static void (*event_loop_application_front_signal)(enum signal_type, void *) = event_loop_application_front_push_signal;
#else
#define event_loop_update_application_front_focus event_loop_application_front_update_focus
#define event_loop_application_front_signal event_loop_application_front_push_signal
#endif

static bool event_loop_commit_application_front_switched(struct application_front_switched_event *event, struct application **application, struct application **deactivated_application)
{
    *application = NULL;
    *deactivated_application = NULL;

    pthread_mutex_lock(&g_process_manager_front_switch_lock);
    uint64_t current_generation = __atomic_load_n(&g_process_manager.front_switch_generation, __ATOMIC_ACQUIRE);
    if (event->generation != current_generation ||
        event->generation == __atomic_load_n(&g_process_manager.committed_front_switch_generation, __ATOMIC_ACQUIRE)) goto fail;

    *application = window_manager_find_application(&g_window_manager, event->pid);
    if (!*application) {
        if (!event->replay) window_manager_add_lost_front_switched_event(&g_window_manager, &event->psn, event->generation);
        goto fail;
    }
    if (!psn_equals(&(*application)->psn, &event->psn)) goto fail;

    window_manager_remove_lost_front_switched_event(&g_window_manager, &event->psn);
    __atomic_store_n(&g_process_manager.committed_front_switch_generation, event->generation, __ATOMIC_RELEASE);
    *deactivated_application = event_loop_find_processed_front_application();
    g_process_manager.switch_event_time = GetCurrentEventTime();
    g_process_manager.last_front_pid = g_process_manager.front_pid;
    g_process_manager.last_front_psn = g_process_manager.front_psn;
    g_process_manager.front_pid = event->pid;
    g_process_manager.front_psn = event->psn;
    pthread_mutex_unlock(&g_process_manager_front_switch_lock);
    return true;

fail:
    pthread_mutex_unlock(&g_process_manager_front_switch_lock);
    return false;
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
static EVENT_HANDLER(APPLICATION_FRONT_SWITCHED)
{
    struct application_front_switched_event event = *(struct application_front_switched_event *) context;
    free(context);
    mission_control_backdrop_prune();

    struct application *application;
    struct application *deactivated_application;
    if (!event_loop_commit_application_front_switched(&event, &application, &deactivated_application)) return;
    native_resize_abort(&g_mouse_state, true);

    // Native macOS owns the ordinary activation transition; do not add an automatic PSN assignment or gesture here.
    // Window resolution below may still apply explicit user-authored rules, including follow and fullscreen effects.
    // Application destruction is serialized on this event-loop worker, so both captured pointers remain valid here.
    if (deactivated_application) event_loop_application_front_signal(SIGNAL_APPLICATION_DEACTIVATED, deactivated_application);

    debug("%s: %s (%d)\n", __FUNCTION__, application->name, event.pid);
    hotkey_manager_update_frontmost_application(event.pid, application->name);
    event_loop_application_front_signal(SIGNAL_APPLICATION_ACTIVATED, application);
    event_loop_application_front_signal(SIGNAL_APPLICATION_FRONT_SWITCHED, NULL);

    for (int i = 0; i < buf_len(g_window_manager.applications_to_refresh); ++i) {
        if (application == g_window_manager.applications_to_refresh[i]) {
            debug("%s: %s has windows that are not yet resolved\n", __FUNCTION__, application->name);
            int previous_window_count = g_window_manager.window.count;
            int window_count = 0;
            struct window **window_list = NULL;
            window_manager_begin_inactive_probe_pass(4096);
            window_manager_add_existing_application_windows(&g_space_manager, &g_window_manager, application, i, &window_list, &window_count);
            // Resolution controls retry state independently: a false result can still add windows.
            application_window_collection_update_inventory(previous_window_count, g_window_manager.window.count);
            event_loop_process_application_windows(window_list, window_count, true);
            buf_free(window_list);
            break;
        }
    }

    event_loop_update_application_front_focus(application);
}
#pragma clang diagnostic pop

static EVENT_HANDLER(APPLICATION_VISIBLE)
{
    struct application *application = window_manager_find_application(&g_window_manager, (pid_t)(intptr_t) context);
    if (!application) return;

    debug("%s: %s\n", __FUNCTION__, application->name);
    application->is_hidden = false;

    int window_count;
    struct window **window_list = window_manager_find_application_windows(&g_window_manager, application, &window_count);
    uint32_t prev_window_id = g_window_manager.last_window_id;

    int view_count = 0;
    struct view **view_list = ts_alloc_list(struct view *, window_count);

    for (int i = 0; i < window_count; ++i) {
        struct window *window = window_list[i];

        if (window_manager_should_manage_window(window) && !window_manager_find_managed_window(&g_window_manager, window)) {
            struct view *view = space_manager_find_view(&g_space_manager, window_space(window->id));
            if (!view || view->layout == VIEW_FLOAT) continue;

            //
            // @cleanup
            //
            // :AXBatching
            //
            // NOTE(asmvik): Batch all operations and mark the view as dirty so that we can perform a single flush,
            // making sure that each window is only moved and resized a single time, when the final layout has been computed.
            // This is necessary to make sure that we do not call the AX API for each modification to the tree.
            //

            enum managed_window_result managed_result = window_manager_tile_window_on_space(&g_space_manager,
                                                                                              &g_window_manager,
                                                                                              window, view->sid,
                                                                                              prev_window_id, false);
            if (managed_result == MANAGED_WINDOW_FAILED) continue;

            view_set_flag(view, VIEW_IS_DIRTY);
            view_list[view_count++] = view;

            prev_window_id = window->id;
        }
    }

    //
    // @cleanup
    //
    // :AXBatching
    //
    // NOTE(asmvik): Flush previously batched operations if the view is marked as dirty.
    // This is necessary to make sure that we do not call the AX API for each modification to the tree.
    //

    event_loop_flush_batched_views(view_list, view_count);
    managed_window_correction_schedule_application(application);
    // Wake restoration can omit ordered-in and deminiaturized notifications.
    window_reconcile_schedule_application(application);

    window_manager_refresh_active_window_highlight(&g_window_manager);
    event_signal_push(SIGNAL_APPLICATION_VISIBLE, application);
    menu_bar_manager_mark_dirty(MENU_BAR_DIRTY_WINDOW);
}

static EVENT_HANDLER(APPLICATION_HIDDEN)
{
    struct application *application = window_manager_find_application(&g_window_manager, (pid_t)(intptr_t) context);
    if (!application) {
        event_loop_request_window_focus_fallback_for_event(APPLICATION_HIDDEN);
        return;
    }

    debug("%s: %s\n", __FUNCTION__, application->name);
    struct window *native_resize_window = window_manager_find_window(
        &g_window_manager, g_mouse_state.native_resize.window_id);
    if (native_resize_window && native_resize_window->application == application) {
        native_resize_clear(&g_mouse_state);
    }
    mouse_drag_clear_feedback(&g_mouse_state);
    application->is_hidden = true;
    window_manager_refresh_active_window_highlight(&g_window_manager);

    int window_count;
    struct window **window_list = window_manager_find_application_windows(&g_window_manager, application, &window_count);

    int view_count = 0;
    struct view **view_list = ts_alloc_list(struct view *, window_count);

    for (int i = 0; i < window_count; ++i) {
        struct window *window = window_list[i];

        struct view *view = window_manager_find_managed_window(&g_window_manager, window);
        if (view) {

            //
            // @cleanup
            //
            // :AXBatching
            //
            // NOTE(asmvik): Batch all operations and mark the view as dirty so that we can perform a single flush,
            // making sure that each window is only moved and resized a single time, when the final layout has been computed.
            // This is necessary to make sure that we do not call the AX API for each modification to the tree.
            //

            window_manager_adjust_layer(window, LAYER_NORMAL);
            view_remove_window_node(view, window);
            window_manager_remove_managed_window(&g_window_manager, window->id);
            window_manager_purify_window(&g_window_manager, window);

            view_set_flag(view, VIEW_IS_DIRTY);
            view_list[view_count++] = view;
        }
    }

    //
    // @cleanup
    //
    // :AXBatching
    //
    // NOTE(asmvik): Flush previously batched operations if the view is marked as dirty.
    // This is necessary to make sure that we do not call the AX API for each modification to the tree.
    //

    event_loop_flush_batched_views(view_list, view_count);

    event_signal_push(SIGNAL_APPLICATION_HIDDEN, application);
    menu_bar_manager_mark_dirty(MENU_BAR_DIRTY_WINDOW);
    event_loop_request_window_focus_fallback_for_event(APPLICATION_HIDDEN);
}

static bool event_loop_window_ref_is_window(AXUIElementRef window_ref)
{
#ifdef TESTS
    if (event_loop_test_window_ref_is_window) return event_loop_test_window_ref_is_window(window_ref);
#endif
    CFTypeRef role = NULL;
    bool result = AXUIElementCopyAttributeValue(window_ref, kAXRoleAttribute, &role) == kAXErrorSuccess &&
                  role && CFEqual(role, kAXWindowRole);
    if (role) CFRelease(role);
    return result;
}

#define WINDOW_IDENTITY_RETRY_LIMIT 6

static struct application *event_loop_application_for_window_ref(AXUIElementRef window_ref)
{
#ifdef TESTS
    pid_t window_pid = event_loop_test_ax_window_pid
                     ? event_loop_test_ax_window_pid(window_ref) : ax_window_pid(window_ref);
#else
    pid_t window_pid = ax_window_pid(window_ref);
#endif
    return window_pid ? window_manager_find_application(&g_window_manager, window_pid) : NULL;
}

static void event_loop_handle_window_created(
    AXUIElementRef CF_CONSUMED window_ref, struct application *application,
    uint64_t origin_sid, bool origin_fixed, uint8_t identity_attempt,
    bool one_shot_rules, pid_t one_shot_owner_pid, bool suppress_rule_follow)
{
    uint32_t window_id = 0;
    AXError identity_result = window_manager_ax_window_id_with_status(window_ref, &window_id);
    if (!window_id) {
        if (identity_result == kAXErrorCannotComplete) {
            if (!application) application = event_loop_application_for_window_ref(window_ref);
            if (application && identity_attempt < WINDOW_IDENTITY_RETRY_LIMIT) {
                uint64_t delay_ms = 1000ULL << identity_attempt;
                if (!window_manager_schedule_window_created_retry(
                        window_ref, application, origin_sid, origin_fixed, identity_attempt + 1, delay_ms,
                        one_shot_rules, one_shot_owner_pid, suppress_rule_follow)) {
                    window_manager_request_application_refresh(&g_window_manager, application);
                }
                window_manager_release_window_created_ref(window_ref);
                return;
            }
            if (application) window_manager_request_application_refresh(&g_window_manager, application);
        }
        CFRelease(window_ref);
        return;
    }

    struct window *existing_window = window_manager_find_window(&g_window_manager, window_id);
    if (existing_window) {
        if (event_loop_window_ref_is_window(window_ref)) {
            (void) window_manager_replace_window_ref(&g_window_manager, existing_window, window_ref);
        } else {
            CFRelease(window_ref);
        }
        return;
    }

    if (!application) application = event_loop_application_for_window_ref(window_ref);
    if (!application) { CFRelease(window_ref); return; }
    suppress_rule_follow = suppress_rule_follow || application->initial_window_inventory;

    bool retry = false;
    struct window *window = window_manager_create_and_add_window(&g_space_manager, &g_window_manager, application, window_ref, window_id,
                                                                 one_shot_rules, one_shot_owner_pid, suppress_rule_follow, &retry);
    if (!window && retry) {
        if (!window_manager_schedule_window_created_retry(
                window_ref, application, origin_sid, origin_fixed, 0, 100,
                one_shot_rules, one_shot_owner_pid, suppress_rule_follow)) {
            window_manager_request_application_refresh(&g_window_manager, application);
        }
        window_manager_release_window_created_ref(window_ref);
    }
    if (!window) return;
    application->adopt_attempted_window_id = 0;

    rule_cleanup_one_shots();

    uint64_t rule_sid = event_loop_take_initial_rule_space(window);
    if (window_manager_should_manage_window(window) && !window_manager_find_managed_window(&g_window_manager, window)) {
        uint64_t sid = origin_fixed ? (rule_sid ? rule_sid : origin_sid) : window_space(window->id);
        enum managed_window_result managed_result = window_manager_tile_window_on_space(&g_space_manager, &g_window_manager, window, sid, 0, true);
        if (managed_result == MANAGED_WINDOW_FAILED) return;
    }

    if (window_manager_is_window_eligible(window)) {
        event_signal_push(SIGNAL_WINDOW_CREATED, window);
    }

    event_loop_window_inventory_did_change();
}

static EVENT_HANDLER(WINDOW_CREATED)
{
    uint64_t origin_sid = 0;
    bool origin_fixed = false;
    window_manager_capture_window_origin(&origin_sid, &origin_fixed);
    event_loop_handle_window_created(context, NULL, origin_sid, origin_fixed, 0, true, 0, false);
}

static EVENT_HANDLER(WINDOW_CREATED_RETRY)
{
    struct window_created_retry *retry = context;
    struct application *application = window_manager_resolve_window_created_retry(&g_window_manager, retry);
    AXUIElementRef window_ref = retry->window_ref;
    if (!application) {
        window_manager_destroy_window_created_retry(retry);
        return;
    }
    pid_t one_shot_owner_pid = window_manager_window_created_retry_owner(application, retry);
    bool one_shot_rules = window_manager_window_created_retry_uses_one_shots(application, retry);
    uint64_t origin_sid = retry->origin_sid;
    uint8_t identity_attempt = retry->identity_attempt;
    bool origin_fixed = retry->origin_fixed;
    bool suppress_rule_follow = retry->suppress_rule_follow;
    retry->window_ref = NULL;
    window_manager_destroy_window_created_retry(retry);
    event_loop_handle_window_created(window_ref, application, origin_sid, origin_fixed, identity_attempt,
                                     one_shot_rules, one_shot_owner_pid, suppress_rule_follow);
}

static EVENT_HANDLER(WINDOW_DESTROYED)
{
    struct window *window = context;
    if (!window || window->id == 0) {
        debug("%s: window has already been destroyed, ignoring event..\n", __FUNCTION__);
        event_loop_request_window_focus_fallback_for_event(WINDOW_DESTROYED);
        return;
    }

    debug("%s: %s %d\n", __FUNCTION__, window->application ? window->application->name : "<unknown>", window->id);
    managed_window_correction_clear(window);

    struct view *view = window_manager_find_managed_window(&g_window_manager, window);
    if (window->id == g_window_manager.focused_window_id && window->application &&
        window->application->pid == g_process_manager.front_pid) {
        window_reconcile_schedule_space(view ? view->sid : g_space_manager.current_space_id);
    }
    if (view) {
        space_manager_untile_window(view, window);
        window_manager_remove_managed_window(&g_window_manager, window->id);
    }

    if (g_mouse_state.window == window || g_mouse_state.preview_target == window->id)
        mouse_drag_clear_feedback(&g_mouse_state);
    if (g_mouse_state.window == window) g_mouse_state.window = NULL;
    if (g_mouse_state.native_resize.window_id == window->id) native_resize_clear(&g_mouse_state);
    if (g_mouse_state.native_move.window_id == window->id) native_move_clear(&g_mouse_state);
    if (g_mouse_state.ffm_window_id == window->id) g_mouse_state.ffm_window_id = 0;

    if (window->is_eligible) {
        event_signal_push(SIGNAL_WINDOW_DESTROYED, window);
    }
    event_loop_clear_window_identity(&g_window_manager, window->id);

    window_manager_remove_scratchpad_for_window(&g_window_manager, window, false);
    window_manager_remove_window(&g_window_manager, window->id);
    window_unobserve(window);
    window_destroy(window);

    event_loop_window_inventory_did_change();
    event_loop_request_window_focus_fallback_for_event(WINDOW_DESTROYED);
}

static void event_loop_consume_window_focus(int ownership)
{
    if (ownership == 1) (void) event_loop_pending_consume(&__pending_window_focus);
}

static bool event_loop_window_focus_application_is_frontmost(struct application *application)
{
    return application_is_frontmost(application);
}

static void event_loop_window_focus_receive(struct window *window)
{
    window_did_receive_focus(&g_window_manager, &g_mouse_state, window);
}

static void event_loop_window_focus_signal(struct window *window)
{
    event_signal_push(SIGNAL_WINDOW_FOCUSED, window);
}

static void event_loop_window_focus_mark_menu_dirty(void)
{
    menu_bar_manager_mark_dirty(MENU_BAR_DIRTY_FOCUS);
}

#ifdef TESTS
static bool (*event_loop_window_focus_is_frontmost)(struct application *) = event_loop_window_focus_application_is_frontmost;
static void (*event_loop_window_focus_did_receive)(struct window *) = event_loop_window_focus_receive;
static void (*event_loop_window_focus_push_signal)(struct window *) = event_loop_window_focus_signal;
static void (*event_loop_window_focus_menu_dirty)(void) = event_loop_window_focus_mark_menu_dirty;
#else
#define event_loop_window_focus_is_frontmost event_loop_window_focus_application_is_frontmost
#define event_loop_window_focus_did_receive event_loop_window_focus_receive
#define event_loop_window_focus_push_signal event_loop_window_focus_signal
#define event_loop_window_focus_menu_dirty event_loop_window_focus_mark_menu_dirty
#endif

// A native tab can order out without an AX focus notification for its replacement.
// Read actual focus after inventory settles; never infer tab identity or raise a window.
static void window_reconcile_ordered_out_focus(struct view *view)
{
    uint32_t cached = g_window_manager.focused_window_id;
    struct window *old = cached ? window_manager_find_window(&g_window_manager, cached) : NULL;
    if (cached && (!old || !window_check_flag(old, WINDOW_ORDERED_OUT))) return;
    if ((!cached && !g_process_manager.front_pid) || mission_control_is_active()) return;

    struct window *live = window_manager_focused_window(&g_window_manager);
    if (!live || !live->application || live->application->is_hidden ||
        (old ? live->application != old->application : live->application->pid != g_process_manager.front_pid) ||
        window_check_flag(live, WINDOW_ORDERED_OUT | WINDOW_MINIMIZE | WINDOW_FULLSCREEN) ||
        window_manager_find_managed_window(&g_window_manager, live) != view) return;

    uint8_t ordered = 0;
    if (window_reconcile_query_ordered_in(live->id, &ordered) != kCGErrorSuccess || !ordered ||
        !window_reconcile_window_on_space(view->sid, live) || !window_reconcile_space_visible(view->sid) ||
        !__sync_bool_compare_and_swap(&live->id_ptr, &live->id, &live->id)) return;

    event_loop_window_focus_did_receive(live);
    event_loop_window_focus_push_signal(live);
    event_loop_window_focus_menu_dirty();
}

static EVENT_HANDLER(WINDOW_FOCUSED)
{
    event_loop_consume_window_focus(param1);
    uint32_t window_id = (uint32_t)(intptr_t) context;

    struct window *window = window_manager_find_window(&g_window_manager, window_id);
    if (!window) {
        (void) window_manager_add_lost_focused_event(&g_window_manager, window_id);
        struct application *application = event_loop_application_for_window_id(window_id);
        if (application) (void) event_loop_try_adopt_focused_window(application, window_id);
        return;
    }

    if (!__sync_bool_compare_and_swap(&window->id_ptr, &window->id, &window->id)) {
        debug("%s: %d has been marked invalid by the system, ignoring event..\n", __FUNCTION__, window_id);
        return;
    }

    if (window_check_flag(window, WINDOW_MINIMIZE)) {
        (void) window_manager_add_lost_focused_event(&g_window_manager, window->id);
        return;
    }

    if (!event_loop_window_focus_is_frontmost(window->application)) {
        return;
    }

    window->application->adopt_attempted_window_id = 0;
    (void) window_manager_refresh_window_ref(&g_window_manager, window);

    debug("%s: %s %d\n", __FUNCTION__, window->application->name, window->id);

    event_loop_window_focus_did_receive(window);
    event_loop_window_focus_push_signal(window);
    event_loop_window_focus_menu_dirty();
}

static void window_event_refresh_overlays(struct window *window)
{
    if (g_window_manager.inactive_window_dim > 0.0f) {
        window_overlay_set_pending_frame(&window->dim, window->id, window->frame);
    }
    if (window->id != g_window_manager.focused_window_id) return;
    if (g_mouse_state.native_move.window_id == window->id) native_move_preview(window);
    if (g_window_manager.enable_active_window_highlight && native_move_observe(&g_mouse_state, window)) return;
    if (!native_resize_suppress_highlight(window->id)) {
        window_manager_refresh_active_window_highlight_for_frame(&g_window_manager,
                                                                  window->id,
                                                                  window->frame);
    }
}

static EVENT_HANDLER(WINDOW_MOVED)
{
    uint32_t window_id = (uint32_t)(intptr_t) context;
    struct window *window = window_manager_find_window(&g_window_manager, window_id);
    if (!window) return;

    if (!__sync_bool_compare_and_swap(&window->id_ptr, &window->id, &window->id)) {
        debug("%s: %d has been marked invalid by the system, ignoring event..\n", __FUNCTION__, window_id);
        return;
    }

    if (window->application->is_hidden) {
        debug("%s: %d was moved while the application is hidden, ignoring event..\n", __FUNCTION__, window_id);
        return;
    }

    CGPoint new_origin = window_ax_origin(window);
    if (CGPointEqualToPoint(new_origin, window->frame.origin)) {
        debug("%s:DEBOUNCED %s %d\n", __FUNCTION__, window->application->name, window->id);
        return;
    }

    debug("%s: %s %d\n", __FUNCTION__, window->application->name, window->id);
    event_signal_push(SIGNAL_WINDOW_MOVED, window);
    bool windowed_fullscreen = CGRectEqualToRect(window->windowed_frame, window->frame);
    window->frame.origin = new_origin;
    window_event_refresh_overlays(window);

    if (!windowed_fullscreen) {
        window_clear_flag(window, WINDOW_WINDOWED);

        if (!g_mouse_state.window || g_mouse_state.window != window) {
            struct view *view = window_manager_find_managed_window(&g_window_manager, window);
            struct window_node *node = view ? view_find_window_node(view, window->id) : NULL;
            const struct area *area = node ? &node->area : NULL;
            if (node && node->has_window_areas && view_layout_is_tracks(view->layout)) {
                area = &node->window_area[window_node_index_of_window(node, window->id)];
            }
            bool differs = area &&
                (AX_DIFF(area->x, new_origin.x) || AX_DIFF(area->y, new_origin.y)) &&
                (!node->zoom || AX_DIFF(node->zoom->area.x, new_origin.x) ||
                               AX_DIFF(node->zoom->area.y, new_origin.y));
            bool native_owned = false;
            if (g_mouse_state.native_resize.window_id == window->id) {
                native_owned = native_resize_observe(window, view, node, window->frame, false);
            }
            managed_window_correction_update(window, view, node, differs, native_owned);
        } else {
            managed_window_correction_clear(window);
        }
    }
}

static bool window_resize_should_debounce(bool was_fullscreen, bool is_fullscreen,
                                          CGRect current_frame, CGRect new_frame)
{
    return was_fullscreen == is_fullscreen && CGRectEqualToRect(current_frame, new_frame);
}

static void native_move_on_resize(struct window *window, bool fullscreen_changed)
{
    const struct native_move_state *move = &g_mouse_state.native_move;
    if (move->window_id != window->id) return;
    if (move->tile_drop && !fullscreen_changed &&
        CGSizeEqualToSize(move->initial_frame.size, window->frame.size)) return;
    native_move_clear(&g_mouse_state);
}

static EVENT_HANDLER(WINDOW_RESIZED)
{
    uint32_t window_id = (uint32_t)(intptr_t) context;
    struct window *window = window_manager_find_window(&g_window_manager, window_id);
    if (!window) return;

    if (!__sync_bool_compare_and_swap(&window->id_ptr, &window->id, &window->id)) {
        debug("%s: %d has been marked invalid by the system, ignoring event..\n", __FUNCTION__, window_id);
        return;
    }

    if (window->application->is_hidden) {
        debug("%s: %d was resized while the application is hidden, ignoring event..\n", __FUNCTION__, window_id);
        return;
    }

    bool is_fullscreen, fullscreen_valid;
    CGRect new_frame = window_ax_frame_and_fullscreen(window, &is_fullscreen, &fullscreen_valid);
    bool was_fullscreen = window_check_flag(window, WINDOW_FULLSCREEN);
    // Reuse positive AX exit evidence across resize and ordered-in; an unavailable
    // attribute is not an exit and does not undo an already confirmed one.
    if (window->fullscreen_slot) {
        if (fullscreen_valid) {
            window->fullscreen_slot_exit_confirmed = !is_fullscreen;
            if (is_fullscreen) window->fullscreen_slot_exit_pending = false;
        } else {
            is_fullscreen = was_fullscreen && !window->fullscreen_slot_exit_confirmed;
        }
    }
    bool retry_fullscreen_exit = !is_fullscreen && window->fullscreen_slot_exit_pending &&
                                 !window_check_flag(window, WINDOW_ORDERED_OUT);
    if (!retry_fullscreen_exit && window_resize_should_debounce(was_fullscreen, is_fullscreen, window->frame, new_frame)) {
        debug("%s:DEBOUNCED %s %d\n", __FUNCTION__, window->application->name, window->id);
        return;
    }

    debug("%s: %s %d\n", __FUNCTION__, window->application->name, window->id);
    event_signal_push(SIGNAL_WINDOW_RESIZED, window);

    if (is_fullscreen) {
        window_set_flag(window, WINDOW_FULLSCREEN);
    } else {
        window_clear_flag(window, WINDOW_FULLSCREEN);
    }

    if (was_fullscreen != is_fullscreen) {
        window_constraints_invalidate(&window->constraints);
        window_manager_refresh_fullscreen_eligibility(window);
        menu_bar_manager_mark_dirty(MENU_BAR_DIRTY_WINDOW | MENU_BAR_DIRTY_SPACE);
    }

    bool windowed_fullscreen = CGRectEqualToRect(window->windowed_frame, window->frame);
    window->frame = new_frame;
    native_move_on_resize(window, was_fullscreen != is_fullscreen);
    window_event_refresh_overlays(window);

    if (was_fullscreen != is_fullscreen) {
        managed_window_correction_clear(window);
        if (g_mouse_state.native_resize.window_id == window->id) {
            native_resize_abort(&g_mouse_state, false);
        }
    }

    if (!was_fullscreen && is_fullscreen) {
        struct view *view = window_manager_find_managed_window(&g_window_manager, window);
        if (view) {
            space_manager_untile_fullscreen_window(&g_window_manager, view, window);
            window_manager_remove_managed_window(&g_window_manager, window->id);
            window_manager_purify_window(&g_window_manager, window);
        }
    } else if ((was_fullscreen && !is_fullscreen) || retry_fullscreen_exit) {
        if (!window_manager_wait_for_native_fullscreen_transition(window, false)) {
            menu_bar_manager_mark_dirty(MENU_BAR_DIRTY_TOPOLOGY | MENU_BAR_DIRTY_SPACE | MENU_BAR_DIRTY_WINDOW);
            declarative_configuration_request_reconcile();
            return;
        }

        window_manager_refresh_fullscreen_eligibility(window);
        window->frame = window_ax_frame(window);
        if (window_manager_complete_fullscreen_exit(&g_window_manager, window) == MANAGED_WINDOW_FAILED) return;
        if (window->fullscreen_slot && window_check_flag(window, WINDOW_ORDERED_OUT)) window_reconcile_schedule(window);
    } else if (!was_fullscreen == !is_fullscreen) {
        if (g_mouse_state.current_action == MOUSE_MODE_MOVE && g_mouse_state.window == window) {
            g_mouse_state.window_frame.size = g_mouse_state.window->frame.size;
        }

        if (!windowed_fullscreen) {
            window_clear_flag(window, WINDOW_WINDOWED);

            if (!g_mouse_state.window || g_mouse_state.window != window) {
                struct view *view = window_manager_find_managed_window(&g_window_manager, window);
                struct window_node *node = view ? view_find_window_node(view, window->id) : NULL;
                bool differs = node && (view_layout_is_tracks(view->layout)
                    ? managed_window_frame_differs(node, window->id, new_frame)
                    : (AX_DIFF(node->area.x, new_frame.origin.x)   ||
                       AX_DIFF(node->area.y, new_frame.origin.y)   ||
                       AX_DIFF(node->area.w, new_frame.size.width) ||
                       AX_DIFF(node->area.h, new_frame.size.height)) &&
                      (!node->zoom || AX_DIFF(node->zoom->area.x, new_frame.origin.x)   ||
                                     AX_DIFF(node->zoom->area.y, new_frame.origin.y)   ||
                                     AX_DIFF(node->zoom->area.w, new_frame.size.width) ||
                                     AX_DIFF(node->zoom->area.h, new_frame.size.height)));
                bool native_owned = false;
                if (g_mouse_state.native_resize.window_id == window->id) {
                    native_owned = native_resize_observe(window, view, node, new_frame, true);
                }
                managed_window_correction_update(window, view, node, differs, native_owned);
            } else {
                managed_window_correction_clear(window);
            }
        }
    }
}

static EVENT_HANDLER(WINDOW_MINIMIZED)
{
    uint32_t window_id = (uint32_t)(intptr_t) context;
    struct window *window = window_manager_find_window(&g_window_manager, window_id);
    if (!window) {
        event_loop_request_window_focus_fallback_for_event(WINDOW_MINIMIZED);
        return;
    }

    if (!__sync_bool_compare_and_swap(&window->id_ptr, &window->id, &window->id)) {
        debug("%s: %d has been marked invalid by the system, ignoring event..\n", __FUNCTION__, window->id);
        event_loop_request_window_focus_fallback_for_event(WINDOW_MINIMIZED);
        return;
    }

    debug("%s: %s %d\n", __FUNCTION__, window->application->name, window->id);
    if (g_mouse_state.native_resize.window_id == window->id) native_resize_clear(&g_mouse_state);
    if (g_mouse_state.native_move.window_id == window->id) native_move_clear(&g_mouse_state);
    if (g_mouse_state.window == window || g_mouse_state.preview_target == window->id)
        mouse_drag_clear_feedback(&g_mouse_state);
    managed_window_correction_clear(window);
    window_set_flag(window, WINDOW_MINIMIZE);
    window_constraints_invalidate(&window->constraints);
    if (window->id == g_window_manager.focused_window_id) {
        window_manager_refresh_active_window_highlight(&g_window_manager);
    }

    if (window_ax_can_move(window)) {
        window_set_flag(window, WINDOW_MOVABLE);
    } else {
        window_clear_flag(window, WINDOW_MOVABLE);
    }

    if (window_ax_can_resize(window)) {
        window_set_flag(window, WINDOW_RESIZABLE);
    } else {
        window_clear_flag(window, WINDOW_RESIZABLE);
    }

    if (window->role) CFRelease(window->role);
    window->role = window_ax_role(window);

    if (window->subrole) CFRelease(window->subrole);
    window->subrole = window_ax_subrole(window);

    if (window->id == g_window_manager.last_window_id) {
        g_window_manager.last_window_id = g_window_manager.focused_window_id;
    }

    struct view *view = window_manager_find_managed_window(&g_window_manager, window);
    if (view) {
        space_manager_untile_window(view, window);
        window_manager_remove_managed_window(&g_window_manager, window->id);
        window_manager_purify_window(&g_window_manager, window);
    }

    event_signal_push(SIGNAL_WINDOW_MINIMIZED, window);
    menu_bar_manager_mark_dirty(MENU_BAR_DIRTY_WINDOW);
    event_loop_request_window_focus_fallback_for_event(WINDOW_MINIMIZED);
}

static EVENT_HANDLER(WINDOW_DEMINIMIZED)
{
    uint32_t window_id = (uint32_t)(intptr_t) context;
    struct window *window = window_manager_find_window(&g_window_manager, window_id);
    if (!window) {
        window_manager_remove_lost_focused_event(&g_window_manager, window_id);
        return;
    }

    if (!__sync_bool_compare_and_swap(&window->id_ptr, &window->id, &window->id)) {
        debug("%s: %d has been marked invalid by the system, ignoring event..\n", __FUNCTION__, window->id);
        window_manager_remove_lost_focused_event(&g_window_manager, window->id);
        return;
    }

    window_refresh_deminimized_state(window);
    if (window->id == g_window_manager.focused_window_id) {
        window_manager_refresh_active_window_highlight(&g_window_manager);
    }

    uint64_t sid = space_manager_active_space();
    if (space_manager_is_window_on_space(sid, window)) {
        debug("%s: window %s %d is deminimized on active space\n", __FUNCTION__, window->application->name, window->id);
        if (window_manager_should_manage_window(window) && !window_manager_find_managed_window(&g_window_manager, window)) {
            struct window *last_window = window_manager_find_window(&g_window_manager, g_window_manager.last_window_id);
            uint32_t insertion_point = last_window && last_window->application->pid != window->application->pid ? last_window->id : 0;
            enum managed_window_result managed_result = window_manager_tile_window_on_space(&g_space_manager, &g_window_manager,
                                                                                             window, sid, insertion_point, true);
            if (managed_result == MANAGED_WINDOW_FAILED) return;
        }
    } else {
        debug("%s: window %s %d is deminimized on inactive space\n", __FUNCTION__, window->application->name, window->id);
    }

    if (window_manager_find_lost_focused_event(&g_window_manager, window->id)) {
        event_loop_post(&g_event_loop, WINDOW_FOCUSED, (void *)(intptr_t) window->id, 0);
        window_manager_remove_lost_focused_event(&g_window_manager, window->id);
    }

    event_signal_push(SIGNAL_WINDOW_DEMINIMIZED, window);
    menu_bar_manager_mark_dirty(MENU_BAR_DIRTY_WINDOW);
}

static EVENT_HANDLER(WINDOW_TITLE_CHANGED)
{
    uint32_t window_id = (uint32_t)(intptr_t) context;
    struct window *window = window_manager_find_window(&g_window_manager, window_id);
    if (!window) return;

    if (!__sync_bool_compare_and_swap(&window->id_ptr, &window->id, &window->id)) {
        debug("%s: %d has been marked invalid by the system, ignoring event..\n", __FUNCTION__, window_id);
        return;
    }

    debug("%s: %s %d\n", __FUNCTION__, window->application->name, window->id);

    if (window->title) CFRelease(window->title);

    window->title = window_title(window);
    if (window->id == g_window_manager.focused_window_id) {
        event_loop_update_hotkey_focused_window(window);
    }

    event_signal_push(SIGNAL_WINDOW_TITLE_CHANGED, window);
}

static EVENT_HANDLER(ACTIVE_WINDOW_HIGHLIGHT_REFRESH)
{
    (void) context;
    (void) param1;
    window_manager_refresh_active_window_highlight(&g_window_manager);
}

static EVENT_HANDLER(SLS_WINDOW_ORDERED)
{
    uint32_t wid = (uint32_t)(uintptr_t) context;
    debug("%s: %d\n", __FUNCTION__, wid);
    struct window_node *node = table_find(&g_window_manager.insert_feedback, &wid);
    if (node) SLSOrderWindow(g_connection, node->feedback_window.id, 1, node->window_order[0]);
    if (wid == g_window_manager.focused_window_id) {
        window_manager_reorder_active_window_highlight(&g_window_manager);
    }
    menu_bar_manager_mark_dirty(MENU_BAR_DIRTY_WINDOW);
}

#ifdef TESTS
static CGError (*event_loop_window_is_ordered_in)(int, uint32_t, uint8_t *) = SLSWindowIsOrderedIn;
static uint64_t *(*event_loop_debug_window_space_list)(uint32_t, int *, bool *) =
    window_space_list_with_status;
static bool (*event_loop_debug_window_is_on_screen)(uint32_t, bool *) = window_is_on_screen;
static bool (*event_loop_debug_window_parent)(uint32_t, uint32_t *) = window_parent_with_status;
static int (*event_loop_debug_window_level)(uint32_t) = window_level;
static int (*event_loop_debug_window_sub_level)(uint32_t) = window_sub_level;
static bool (*event_loop_debug_window_tags)(uint32_t, uint64_t *) = window_tags_with_status;
static struct window_server_snapshot *(*event_loop_debug_snapshot_create)(int, CFArrayRef, int) =
    window_server_snapshot_create;
static void (*event_loop_debug_snapshot_destroy)(struct window_server_snapshot *) =
    window_server_snapshot_destroy;
#else
#define event_loop_window_is_ordered_in SLSWindowIsOrderedIn
#define event_loop_debug_window_space_list window_space_list_with_status
#define event_loop_debug_window_is_on_screen window_is_on_screen
#define event_loop_debug_window_parent window_parent_with_status
#define event_loop_debug_window_level window_level
#define event_loop_debug_window_sub_level window_sub_level
#define event_loop_debug_window_tags window_tags_with_status
#define event_loop_debug_snapshot_create window_server_snapshot_create
#define event_loop_debug_snapshot_destroy window_server_snapshot_destroy
#endif

static void event_loop_debug_window_visibility(const char *event_name, uint32_t wid,
                                               bool ordered_known, bool ordered_in)
{
    if (!g_verbose) return;

    int space_count = 0;
    bool spaces_known = false;
    uint64_t *space_list = event_loop_debug_window_space_list(wid, &space_count, &spaces_known);
    bool on_screen_known = false;
    bool on_screen = event_loop_debug_window_is_on_screen(wid, &on_screen_known);

    CFArrayRef window_ids = cfarray_of_cfnumbers(&wid, sizeof(wid), 1, kCFNumberSInt32Type);
    struct window_server_snapshot *window_server_snapshot = window_ids
        ? event_loop_debug_snapshot_create(g_connection, window_ids, 1)
        : NULL;
    if (window_ids) CFRelease(window_ids);
    const struct window_server_window_record *server_record =
        window_server_snapshot_find(window_server_snapshot, wid);

    int level = server_record && (server_record->valid_fields & WINDOW_SERVER_WINDOW_FIELD_LEVEL)
              ? server_record->level
              : event_loop_debug_window_level(wid);
    uint32_t parent_wid = 0;
    bool parent_known = false;
    if (server_record && (server_record->valid_fields & WINDOW_SERVER_WINDOW_FIELD_PARENT_ID)) {
        parent_wid = server_record->parent_id;
        parent_known = true;
    } else {
        parent_known = event_loop_debug_window_parent(wid, &parent_wid);
    }
    uint64_t tags = 0;
    bool tags_known = false;
    if (server_record && (server_record->valid_fields & WINDOW_SERVER_WINDOW_FIELD_TAGS)) {
        tags = server_record->tags;
        tags_known = true;
    } else {
        tags_known = event_loop_debug_window_tags(wid, &tags);
    }

    fprintf(stdout,
            "%s: wid=%u ordered-in=%s on-screen=%s level=%d sub-level=%d parent=",
            event_name, wid,
            ordered_known ? json_bool(ordered_in) : "unknown",
            on_screen_known ? json_bool(on_screen) : "unknown",
            level, event_loop_debug_window_sub_level(wid));
    if (parent_known) fprintf(stdout, "%u", parent_wid); else fputs("unknown", stdout);
    fputs(" tags=", stdout);
    if (tags_known) fprintf(stdout, "0x%016llx", (unsigned long long) tags); else fputs("unknown", stdout);
    fprintf(stdout, " active-space=%llu spaces-known=%s spaces=[",
            (unsigned long long) space_manager_active_space(), json_bool(spaces_known));
    if (spaces_known) {
        for (int i = 0; i < space_count; ++i) {
            if (i) fputc(',', stdout);
            fprintf(stdout, "%llu", (unsigned long long) space_list[i]);
        }
    }
    fputs("]\n", stdout);
    event_loop_debug_snapshot_destroy(window_server_snapshot);
}

// NOTE: Apps that hide a window on close (e.g. Electron) order it out without minimizing it or
// hiding the app, so none of those events arrives to untile it; the window server's own visibility
// notifications do. The ordered-in state must be checked: switching spaces sends 816 for every window
// on the space being left although they stay ordered in (seen on macOS 27), and the events are queued,
// so the window may have been ordered back in (or out) by the time one is handled.
static EVENT_HANDLER(SLS_WINDOW_IS_INVISIBLE)
{
    uint32_t wid = (uint32_t)(uintptr_t) context;
    debug("%s: %d\n", __FUNCTION__, wid);

    struct window *window = window_manager_find_window(&g_window_manager, wid);
    if (!window) return;

    if (!__sync_bool_compare_and_swap(&window->id_ptr, &window->id, &window->id)) {
        debug("%s: %d has been marked invalid by the system, ignoring event..\n", __FUNCTION__, wid);
        return;
    }

    uint8_t ordered_in = 0;
    CGError ordered_result = event_loop_window_is_ordered_in(g_connection, wid, &ordered_in);
    event_loop_debug_window_visibility("SLS_WINDOW_IS_INVISIBLE", wid,
                                       ordered_result == kCGErrorSuccess, ordered_in != 0);
    if (ordered_result != kCGErrorSuccess) return;
    if (ordered_in) return;

    // Tab creation can untile the old window before its order-out arrives.
    // The current Space is only a scheduling hint; verify the live tile above.
    if (wid == g_window_manager.focused_window_id) {
        struct view *view = window_manager_find_managed_window(&g_window_manager, window);
        window_reconcile_schedule_space(view ? view->sid : g_space_manager.current_space_id);
    }
    window_manager_window_did_order_out(&g_window_manager, window, true);
    if (wid == g_window_manager.focused_window_id) {
        window_manager_refresh_active_window_highlight(&g_window_manager);
    }
    menu_bar_manager_mark_dirty(MENU_BAR_DIRTY_WINDOW);
}

#ifdef TESTS
static uint64_t (*event_loop_test_order_in_window_space)(uint32_t);
static bool (*event_loop_test_order_in_space_visible)(uint64_t);
static bool (*event_loop_test_order_in_window_on_space)(uint64_t, struct window *);
#endif

static bool event_loop_order_in_on_space(CFArrayRef membership, uint64_t sid, struct window *window)
{
#ifdef TESTS
    if (event_loop_test_order_in_window_on_space) return event_loop_test_order_in_window_on_space(sid, window);
#else
    (void) window;
#endif
    return window_space_membership_contains(membership, sid);
}

static uint64_t event_loop_window_order_in_space(struct window *window)
{
    // One membership copy answers the window's own Space and the active-Space
    // fallback, instead of a Space query plus two membership queries.
    CFArrayRef membership = window_copy_space_membership(window->id);
    uint64_t sid = 0;
#ifdef TESTS
    if (event_loop_test_order_in_window_space) sid = event_loop_test_order_in_window_space(window->id);
    else
#endif
    if (membership && CFArrayGetCount(membership) > 0) {
        CFTypeRef id_ref = CFArrayGetValueAtIndex(membership, 0);
        if (cf_is_type(id_ref, CFNumberGetTypeID())) {
            (void) CFNumberGetValue((CFNumberRef) id_ref, kCFNumberSInt64Type, &sid);
        }
    }

#ifdef TESTS
    bool visible = event_loop_test_order_in_space_visible
                 ? event_loop_test_order_in_space_visible(sid)
                 : sid && space_is_visible(sid);
#else
    bool visible = sid && space_is_visible(sid);
#endif

    uint64_t result = 0;
    if (sid && visible && event_loop_order_in_on_space(membership, sid, window)) {
        result = sid;
    } else {
        uint64_t active_sid = space_manager_active_space();
        if (active_sid && event_loop_order_in_on_space(membership, active_sid, window)) result = active_sid;
    }
    if (membership) CFRelease(membership);
    return result;
}

static EVENT_HANDLER(SLS_WINDOW_IS_VISIBLE)
{
    uint32_t wid = (uint32_t)(uintptr_t) context;
    debug("%s: %d\n", __FUNCTION__, wid);

    struct window *window = window_manager_find_window(&g_window_manager, wid);
    if (!window || (!g_verbose && !window_check_flag(window, WINDOW_ORDERED_OUT))) return;

    if (!__sync_bool_compare_and_swap(&window->id_ptr, &window->id, &window->id)) {
        debug("%s: %d has been marked invalid by the system, ignoring event..\n", __FUNCTION__, wid);
        return;
    }

    uint8_t ordered_in = 0;
    CGError ordered_result = event_loop_window_is_ordered_in(g_connection, wid, &ordered_in);
    event_loop_debug_window_visibility("SLS_WINDOW_IS_VISIBLE", wid,
                                       ordered_result == kCGErrorSuccess, ordered_in != 0);
    if (ordered_result != kCGErrorSuccess) return;
    if (!ordered_in || !window_check_flag(window, WINDOW_ORDERED_OUT)) return;

    (void) window_manager_refresh_window_ref(&g_window_manager, window);
    window_manager_window_did_order_in(&g_window_manager, window, event_loop_window_order_in_space(window));
    if (wid == g_window_manager.focused_window_id) {
        window_manager_refresh_active_window_highlight(&g_window_manager);
    }
    menu_bar_manager_mark_dirty(MENU_BAR_DIRTY_WINDOW);
}

static EVENT_HANDLER(SLS_WINDOW_DESTROYED)
{
    uint32_t wid = (uint32_t)(uintptr_t) context;
    debug("%s: %d\n", __FUNCTION__, wid);

    struct window *window = window_manager_find_window(&g_window_manager, wid);
    if (!window) return;

    if (!__sync_bool_compare_and_swap(&window->id_ptr, &window->id, &window->id)) {
        debug("%s: %d has been marked invalid by the system, ignoring event..\n", __FUNCTION__, wid);
        return;
    }

    EVENT_HANDLER_WINDOW_DESTROYED(window, 0);
    menu_bar_manager_mark_dirty(MENU_BAR_DIRTY_WINDOW);
}

static void event_loop_reserve_topology_resync(struct event_loop *event_loop);
#ifdef TESTS
static int (*event_loop_test_space_type)(uint64_t);
static CFStringRef (*event_loop_test_copy_space_uuid)(uint64_t);
static uint32_t (*event_loop_test_active_display_id)(void);
#endif

static bool event_loop_space_uuid_exists_at_another_sid(uint64_t sid, CFStringRef uuid)
{
    if (!uuid || !CFStringGetLength(uuid)) return false;
    table_for (struct view *view, g_space_manager.view, {
        if (view->sid != sid && view->uuid && CFEqual(view->uuid, uuid)) return true;
    })
    return false;
}

static bool event_loop_space_creation_needs_remap(uint64_t sid)
{
#ifdef TESTS
    CFStringRef uuid = event_loop_test_copy_space_uuid ? event_loop_test_copy_space_uuid(sid)
                                                     : SLSSpaceCopyName(g_connection, sid);
#else
    CFStringRef uuid = SLSSpaceCopyName(g_connection, sid);
#endif
    struct view *known = space_manager_lookup_view(&g_space_manager, sid);
    bool identified = uuid && CFStringGetLength(uuid);
    /* A newly observed SID with no UUID is not proof of a new Space.
     * Let the two-sample repair establish it, including UUID-less Spaces. */
    bool needs_remap;
    if (!identified) {
        const struct declarative_space_identity *identity = known ? &known->declarative_identity : NULL;
        needs_remap = !identity || !declarative_space_identity_valid(identity) ||
                      identity->has_uuid || identity->sid != sid;
    } else {
        needs_remap = event_loop_space_uuid_exists_at_another_sid(sid, uuid) ||
            (known && known->uuid && CFStringGetLength(known->uuid) && !CFEqual(known->uuid, uuid));
    }
    if (uuid) CFRelease(uuid);
    return needs_remap;
}

static void event_loop_topology_lifecycle_failed(void)
{
    event_loop_reserve_topology_resync(&g_event_loop);
    menu_bar_manager_mark_dirty(MENU_BAR_DIRTY_TOPOLOGY | MENU_BAR_DIRTY_DISPLAY | MENU_BAR_DIRTY_SPACE);
    declarative_configuration_request_reconcile();
}

static EVENT_HANDLER(SLS_SPACE_CREATED)
{
    uint64_t sid = (uint64_t)(intptr_t) context;
#ifdef TESTS
    int type = event_loop_test_space_type ? event_loop_test_space_type(sid) : SLSSpaceGetType(g_connection, sid);
#else
    int type = SLSSpaceGetType(g_connection, sid);
#endif

    if (type == 0 || type == 4) {
        debug("%s: %lld, %d\n", __FUNCTION__, sid, type);
        /* A new SID can name an existing Space. Let topology repair rekey it
         * instead of installing a second view before its parent has settled. */
        if (event_loop_space_creation_needs_remap(sid) || !space_manager_find_view(&g_space_manager, sid)) {
            event_loop_topology_lifecycle_failed();
            return;
        }
        event_signal_push(SIGNAL_SPACE_CREATED, context);
        menu_bar_manager_mark_dirty(MENU_BAR_DIRTY_TOPOLOGY | MENU_BAR_DIRTY_SPACE);
        declarative_configuration_request_reconcile();
    } else if (type == 3 && workspace_is_macos_golden_gate()) {
        CFStringRef name = SLSSpaceCopyName(g_connection, sid);
        mission_control_space_created(sid, name);
        if (name) CFRelease(name);
    }
}

static EVENT_HANDLER(SLS_SPACE_DESTROYED)
{
    uint64_t sid = (uint64_t)(intptr_t) context;
    if (mission_control_space_destroyed(sid)) return;
    struct view *view = table_find(&g_space_manager.view, &sid);
    if (view) {
        debug("%s: %lld\n", __FUNCTION__, sid);
        bool repair_pending = __atomic_load_n(&g_event_loop.topology_resync_pending, __ATOMIC_ACQUIRE) != 0;
        bool has_snapshots = layout_history_defer_retirement(view);
        layout_history_clear_space(sid);
        if (view->uuid && CFStringGetLength(view->uuid) &&
            (has_snapshots || repair_pending || event_loop_space_uuid_exists_at_another_sid(sid, view->uuid))) {
            /* Old-SID destruction can follow new-SID creation in the same
             * batch. Let the UUID-validated plan decide whether to retire it. */
            event_loop_reserve_topology_resync(&g_event_loop);
        } else {
            space_manager_remove_label_for_space(&g_space_manager, sid);
            table_remove(&g_space_manager.view, &sid);
            view_destroy(view);
            legacy_allocation_free(view);
        }
        event_signal_push(SIGNAL_SPACE_DESTROYED, context);
        menu_bar_manager_mark_dirty(MENU_BAR_DIRTY_TOPOLOGY | MENU_BAR_DIRTY_SPACE);
    }
    declarative_configuration_request_reconcile();
}

#ifdef TESTS
static bool (*event_loop_refresh_space_inventory)(struct space_manager *) = space_manager_refresh_application_windows;
static struct window *(*event_loop_space_focused_window)(struct window_manager *) = window_manager_focused_window;
#else
#define event_loop_refresh_space_inventory space_manager_refresh_application_windows
#define event_loop_space_focused_window window_manager_focused_window
#endif

static bool event_loop_inventory_deferred(void)
{
    return __atomic_load_n(&g_event_loop.topology_resync_pending, __ATOMIC_ACQUIRE) != 0;
}

static void event_loop_flush_active_view(struct view *view)
{
    if (view_requires_bsp_fit_geometry(view)) {
        if (view_is_invalid(view) || view_is_dirty(view)) view_flush(view);
        return;
    }
    if (view_is_invalid(view)) view_update(view);
    if (view_is_dirty(view)) {
        window_node_flush(view->root);
        view_clear_flag(view, VIEW_IS_DIRTY);
    }
}

static void event_loop_reconcile_active_space(uint64_t sid)
{
    space_manager_complete_gesture(sid);

    /* Inventory can transfer windows out of the original tree. Recovery runs
     * after this event batch and validates the active Space after rekeying. */
    if (event_loop_inventory_deferred()) return;
    if (event_loop_space_creation_needs_remap(sid)) {
        event_loop_topology_lifecycle_failed();
        return;
    }

    if (g_window_manager.menubar_opacity != 1.0f) {
        float alpha = space_is_fullscreen(sid) ? 1.0f : g_window_manager.menubar_opacity;
        SLSSetMenuBarInsetAndAlpha(g_connection, 0, 1, alpha);
    }

    struct view *view = space_manager_find_view(&g_space_manager, sid);

    if (event_loop_refresh_space_inventory(&g_space_manager)) {
        event_loop_window_inventory_did_change();

        struct window *focused_window = event_loop_space_focused_window(&g_window_manager);
        if (focused_window && window_manager_find_lost_focused_event(&g_window_manager, focused_window->id)) {
            window_did_receive_focus(&g_window_manager, &g_mouse_state, focused_window);
            window_manager_remove_lost_focused_event(&g_window_manager, focused_window->id);
        }
    }

    if (view && !mission_control_is_active() && space_is_user(sid)) {
        window_manager_validate_and_check_for_windows_on_space(&g_space_manager, &g_window_manager, sid);

        event_loop_flush_active_view(view);
    }

    window_manager_refresh_active_window_highlight(&g_window_manager);
}

static EVENT_HANDLER(SPACE_CHANGED)
{
    mouse_drag_clear_feedback(&g_mouse_state);
    g_space_manager.last_space_id = g_space_manager.current_space_id;
    g_space_manager.current_space_id = space_manager_active_space();
    debug("%s: %lld\n", __FUNCTION__, g_space_manager.current_space_id);
    event_loop_reconcile_active_space(g_space_manager.current_space_id);
    event_signal_push(SIGNAL_SPACE_CHANGED, NULL);
    menu_bar_manager_mark_dirty(MENU_BAR_DIRTY_SPACE | MENU_BAR_DIRTY_FOCUS);
}

static bool event_loop_commit_display_change(struct display_manager *dm, struct space_manager *sm,
                                             uint32_t new_display_id, uint64_t new_space_id,
                                             uint32_t space_display_id)
{
    if (!new_display_id || !new_space_id || new_display_id != space_display_id) return false;

    dm->last_display_id = dm->current_display_id;
    memcpy(dm->last_display_uuid, dm->current_display_uuid, sizeof(dm->last_display_uuid));
    dm->current_display_id = new_display_id;
    display_manager_read_uuid_string(new_display_id, dm->current_display_uuid);
    sm->last_space_id = sm->current_space_id;
    sm->current_space_id = new_space_id;
    return true;
}

static EVENT_HANDLER(DISPLAY_CHANGED)
{
#ifdef TESTS
    uint32_t new_did = event_loop_test_active_display_id
                     ? event_loop_test_active_display_id()
                     : display_manager_active_display_id();
#else
    uint32_t new_did = display_manager_active_display_id();
#endif
    if (new_did && g_display_manager.current_display_id == new_did) {
        char uuid[DISPLAY_UUID_STRING_CAPACITY];
        if (display_manager_read_uuid_string(new_did, uuid) &&
            !strcasecmp(uuid, g_display_manager.current_display_uuid)) return;

        /* Another focus change can arrive before topology repair. Don't let
         * it carry the previous occupant's identity into display recent. */
        strlcpy(g_display_manager.current_display_uuid, uuid, sizeof(g_display_manager.current_display_uuid));
        event_loop_topology_lifecycle_failed();
        return;
    }

    uint64_t new_sid = display_space_id(new_did);
    uint32_t expected_display_id = space_display_id(new_sid);
    if (!event_loop_commit_display_change(&g_display_manager, &g_space_manager,
                                          new_did, new_sid, expected_display_id)) {
        debug("%s: %d %lld did not match %d! reserving topology recovery..\n", __FUNCTION__, new_did, new_sid, expected_display_id);
        event_loop_topology_lifecycle_failed();
        return;
    }
    debug("%s: %d %lld\n", __FUNCTION__, new_did, new_sid);
    event_loop_reconcile_active_space(new_sid);
    event_signal_push(SIGNAL_DISPLAY_CHANGED, NULL);
    menu_bar_manager_mark_dirty(MENU_BAR_DIRTY_DISPLAY | MENU_BAR_DIRTY_FOCUS | MENU_BAR_DIRTY_SPACE);
}

static void event_loop_check_display_labels(uint32_t removed_did)
{
    if (display_manager_labels_need_remap(&g_display_manager, removed_did)) {
        event_loop_reserve_topology_resync(&g_event_loop);
    }
}

static EVENT_HANDLER(DISPLAY_ADDED)
{
    uint32_t did = (uint32_t)(intptr_t) context;
    debug("%s: %d\n", __FUNCTION__, did);
    if (!event_loop_inventory_deferred() &&
        (!space_manager_handle_display_add(&g_space_manager, did) ||
         !window_manager_handle_display_add_and_remove(&g_space_manager, &g_window_manager, did))) {
        event_loop_topology_lifecycle_failed();
        return;
    }
    event_loop_check_display_labels(0);
    window_manager_invalidate_window_constraints(&g_window_manager);
    event_signal_push(SIGNAL_DISPLAY_ADDED, context);
    menu_bar_manager_mark_dirty(MENU_BAR_DIRTY_TOPOLOGY | MENU_BAR_DIRTY_DISPLAY);
    declarative_configuration_request_reconcile();
}

static bool event_loop_refresh_after_display_removal(void)
{
    return window_manager_handle_display_add_and_remove(&g_space_manager, &g_window_manager,
                                                        display_manager_main_display_id());
}

#ifdef TESTS
static bool (*event_loop_display_removal_inventory)(void) = event_loop_refresh_after_display_removal;
#else
#define event_loop_display_removal_inventory event_loop_refresh_after_display_removal
#endif

static EVENT_HANDLER(DISPLAY_REMOVED)
{
    mouse_drag_clear_feedback(&g_mouse_state);
    uint32_t did = (uint32_t)(intptr_t) context;
    debug("%s: %d\n", __FUNCTION__, did);
    if (!event_loop_inventory_deferred() && !event_loop_display_removal_inventory()) {
        event_loop_topology_lifecycle_failed();
        return;
    }
    event_loop_check_display_labels(did);
    window_manager_invalidate_window_constraints(&g_window_manager);
    event_signal_push(SIGNAL_DISPLAY_REMOVED, context);
    menu_bar_manager_mark_dirty(MENU_BAR_DIRTY_TOPOLOGY | MENU_BAR_DIRTY_DISPLAY);
    declarative_configuration_request_reconcile();
}

static EVENT_HANDLER(DISPLAY_MOVED)
{
    uint32_t did = (uint32_t)(intptr_t) context;
    debug("%s: %d\n", __FUNCTION__, did);
    window_manager_invalidate_active_window_highlight_frame(&g_window_manager);
    space_manager_mark_spaces_invalid(&g_space_manager);
    window_manager_invalidate_window_constraints(&g_window_manager);
    window_manager_refresh_active_window_highlight(&g_window_manager);
    event_loop_check_display_labels(0);
    event_signal_push(SIGNAL_DISPLAY_MOVED, context);
    menu_bar_manager_mark_dirty(MENU_BAR_DIRTY_TOPOLOGY | MENU_BAR_DIRTY_DISPLAY);
    declarative_configuration_request_reconcile();
}

static EVENT_HANDLER(DISPLAY_RESIZED)
{
    uint32_t did = (uint32_t)(intptr_t) context;
    debug("%s: %d\n", __FUNCTION__, did);
    // Discard pre-change frame hints. The reflow can supply a new one for tiled
    // windows; floating windows may have resized without any AX notification.
    window_manager_invalidate_active_window_highlight_frame(&g_window_manager);
    space_manager_mark_spaces_invalid_for_display(&g_space_manager, did);
    window_manager_invalidate_window_constraints(&g_window_manager);
    window_manager_refresh_active_window_highlight(&g_window_manager);
    event_loop_check_display_labels(0);
    event_signal_push(SIGNAL_DISPLAY_RESIZED, context);
    menu_bar_manager_mark_dirty(MENU_BAR_DIRTY_TOPOLOGY | MENU_BAR_DIRTY_DISPLAY);
    declarative_configuration_request_reconcile();
}

static bool mouse_drag_action_is_valid(enum mouse_mode action)
{
    return action == MOUSE_MODE_MOVE || action == MOUSE_MODE_RESIZE;
}

static bool mouse_drag_button_is_valid(int64_t button)
{
    return button == kCGMouseButtonLeft || button == kCGMouseButtonRight;
}

static bool mouse_drag_begin(struct mouse_state *mouse_state, enum mouse_mode action, int64_t button, struct window *window, CGPoint point)
{
    if (!mouse_drag_action_is_valid(action) || !mouse_drag_button_is_valid(button)) return false;

    mouse_state->window = window;
    mouse_state->window_frame = window->frame;
    mouse_state->dragged = false;
    mouse_state->down_location = point;
    mouse_state->drag_location = point;
    mouse_state->resize_requested_location = point;
    mouse_state->resize_requested_frame = window->frame;
    mouse_state->resize_requested_time = read_os_timer();
    mouse_state->direction = 0;
    mouse_state->bsp_live_resize_active = action == MOUSE_MODE_RESIZE && mouse_state->bsp_live_resize;
    mouse_state->bsp_live_resize_applied = false;
    mouse_state->drag_clamp_valid = false;
    mouse_state->current_action = action;
    mouse_state->active_button = button;

    if (action == MOUSE_MODE_RESIZE) {
        CGPoint frame_mid = { CGRectGetMidX(mouse_state->window_frame), CGRectGetMidY(mouse_state->window_frame) };
        if (point.x < frame_mid.x) mouse_state->direction |= HANDLE_LEFT;
        if (point.y < frame_mid.y) mouse_state->direction |= HANDLE_TOP;
        if (point.x > frame_mid.x) mouse_state->direction |= HANDLE_RIGHT;
        if (point.y > frame_mid.y) mouse_state->direction |= HANDLE_BOTTOM;
    }

    return true;
}

static bool mouse_drag_event_is_owner(struct mouse_state *mouse_state, int64_t button)
{
    return mouse_state->active_button != MOUSE_BUTTON_NONE && mouse_state->active_button == button;
}

static bool mouse_drag_has_lost_release(struct mouse_state *mouse_state, int64_t button)
{
    return mouse_state->current_action != MOUSE_MODE_NONE && mouse_state->window &&
           mouse_drag_event_is_owner(mouse_state, button);
}

static bool mouse_drag_feedback_target_is_valid(struct window_node *source, struct window_node *target)
{
    return source && target && source != target;
}

static int mouse_drag_feedback_direction(struct view *view, int direction)
{
    return direction && view && view->layout == VIEW_STACK ? STACK : direction;
}

static void mouse_drag_clear_feedback(struct mouse_state *mouse_state)
{
    if (mouse_state == &g_mouse_state) drop_overlay_clear();
    mouse_state->preview_action = MOUSE_DROP_ACTION_NONE;
    mouse_state->preview_target = 0;
    if (!mouse_state->feedback_node) return;
    struct window_node *node = mouse_state->feedback_node;
    mouse_state->feedback_node = NULL;
    mouse_state->feedback_direction = 0;
    if (node->insert_dir) insert_feedback_show(node);
    else insert_feedback_destroy(node);
}

#define MOUSE_RESIZE_MINIMUM_DISTANCE 2.0
#define MOUSE_RESIZE_MINIMUM_DURATION_MS (1000.0 / 60.0)
#define MOUSE_BSP_LIVE_RESIZE_MINIMUM_DURATION_MS (1000.0 / 30.0)

static CGRect mouse_drag_resize_frame(struct mouse_state *mouse_state, CGPoint point)
{
    CGFloat dx = point.x - mouse_state->down_location.x;
    CGFloat dy = point.y - mouse_state->down_location.y;
    int x_mod = (mouse_state->direction & HANDLE_LEFT) ? -1 : (mouse_state->direction & HANDLE_RIGHT) ? 1 : 0;
    int y_mod = (mouse_state->direction & HANDLE_TOP) ? -1 : (mouse_state->direction & HANDLE_BOTTOM) ? 1 : 0;
    CGFloat width = max(1.0, mouse_state->window_frame.size.width + dx * x_mod);
    CGFloat height = max(1.0, mouse_state->window_frame.size.height + dy * y_mod);
    CGFloat x = (mouse_state->direction & HANDLE_LEFT) ? mouse_state->window_frame.origin.x + mouse_state->window_frame.size.width - width : mouse_state->window_frame.origin.x;
    CGFloat y = (mouse_state->direction & HANDLE_TOP) ? mouse_state->window_frame.origin.y + mouse_state->window_frame.size.height - height : mouse_state->window_frame.origin.y;
    return CGRectMake(x, y, width, height);
}

static bool mouse_drag_resize_window(struct mouse_state *mouse_state, CGPoint point, uint64_t event_time, bool force)
{
    CGRect frame = mouse_drag_resize_frame(mouse_state, point);
    if (CGRectEqualToRect(frame, mouse_state->resize_requested_frame)) return false;

    CGFloat dx = point.x - mouse_state->resize_requested_location.x;
    CGFloat dy = point.y - mouse_state->resize_requested_location.y;
    if (!force) {
        if (dx * dx + dy * dy < MOUSE_RESIZE_MINIMUM_DISTANCE * MOUSE_RESIZE_MINIMUM_DISTANCE) return false;
        if (!os_timer_mouse_resize_ready(mouse_state->resize_requested_time, event_time)) return false;
    }

#ifdef TESTS
    event_loop_test_mouse_drag_resize_window(mouse_state->window, frame);
#else
    CGFloat total_dx = point.x - mouse_state->down_location.x;
    CGFloat total_dy = point.y - mouse_state->down_location.y;
    window_manager_resize_window_relative_internal(mouse_state->window, mouse_state->window_frame, mouse_state->direction, total_dx, total_dy, false);
#endif
    mouse_state->resize_requested_location = point;
    mouse_state->resize_requested_frame = frame;
    mouse_state->resize_requested_time = event_time;
    return true;
}

static bool mouse_drag_resize_bsp_live(struct mouse_state *mouse_state, CGPoint point,
                                       uint64_t event_time, bool force, bool *candidate)
{
    *candidate = false;
    if (!mouse_state->bsp_live_resize_active || !mouse_state->window) return false;

    struct view *view = window_manager_find_managed_window(&g_window_manager, mouse_state->window);
    struct window_node *node = view ? view_find_window_node(view, mouse_state->window->id) : NULL;
    if (!view || view->layout != VIEW_BSP || !node || node->zoom) return false;
    *candidate = true;

    CGFloat dx = point.x - mouse_state->resize_requested_location.x;
    CGFloat dy = point.y - mouse_state->resize_requested_location.y;
    if (dx == 0.0 && dy == 0.0) return false;
    if (!force) {
        if (dx * dx + dy * dy < MOUSE_RESIZE_MINIMUM_DISTANCE * MOUSE_RESIZE_MINIMUM_DISTANCE) return false;
        if (os_timer_elapsed_milliseconds(mouse_state->resize_requested_time, event_time) <
            MOUSE_BSP_LIVE_RESIZE_MINIMUM_DURATION_MS) return false;
    }

    uint8_t direction = 0;
    if (dx != 0.0) direction |= mouse_state->direction & (HANDLE_LEFT | HANDLE_RIGHT);
    if (dy != 0.0) direction |= mouse_state->direction & (HANDLE_TOP | HANDLE_BOTTOM);
    if (!direction) return false;

#ifdef TESTS
    enum window_op_error result = event_loop_test_mouse_bsp_live_resize(
        &g_window_manager, mouse_state->window, direction, dx, dy, false);
#else
    enum window_op_error result = window_manager_resize_window_relative(
        &g_window_manager, mouse_state->window, direction, dx, dy, false);
#endif
    if (result != WINDOW_OP_ERROR_SUCCESS) return false;

    node = view_find_window_node(view, mouse_state->window->id);
    if (!node) return false;
    mouse_state->bsp_live_resize_applied = true;
    mouse_state->resize_requested_location = point;
    mouse_state->resize_requested_time = event_time;
    mouse_state->resize_requested_frame = native_resize_node_frame(node);
    return true;
}

static void mouse_drag_reset(struct mouse_state *mouse_state)
{
    mouse_drag_clear_feedback(mouse_state);

    mouse_state->window = NULL;
    mouse_state->current_action = MOUSE_MODE_NONE;
    mouse_state->active_button = MOUSE_BUTTON_NONE;
    mouse_state->dragged = false;
    mouse_state->drag_location = CGPointZero;
    mouse_state->bsp_live_resize_active = false;
    mouse_state->bsp_live_resize_applied = false;
    mouse_state->drag_clamp_valid = false;
}

// Returns the minimum origin y for a window dragged to `point`, or false when
// no display owns the point. Display ownership and constrained bounds are
// cached for the drag. Points inside the cached display frame skip all
// queries; points outside it resolve only the owning display and recompute
// constrained bounds (menu bar, Dock, and padding) when that display changes.
static bool mouse_drag_min_y_for_point(struct mouse_state *mouse_state, CGPoint point, CGFloat *min_y)
{
    if (mouse_state->drag_clamp_valid &&
        CGRectContainsPoint(mouse_state->drag_clamp_display_frame, point)) {
        *min_y = mouse_state->drag_clamp_min_y;
        return true;
    }

    uint32_t did = event_loop_test_drag_point_display_id(point);
    if (!did) return false;
    if (mouse_state->drag_clamp_valid && mouse_state->drag_clamp_did == did) {
        *min_y = mouse_state->drag_clamp_min_y;
        return true;
    }

    CGRect bounds = event_loop_test_drag_display_bounds_constrained(did, false);
    mouse_state->drag_clamp_valid = true;
    mouse_state->drag_clamp_did = did;
    mouse_state->drag_clamp_display_frame = event_loop_test_drag_display_bounds(did);
    mouse_state->drag_clamp_min_y = bounds.origin.y;
    *min_y = bounds.origin.y;
    return true;
}

static bool mouse_drag_reset_if_owner(struct mouse_state *mouse_state, int64_t button)
{
    if (!mouse_drag_event_is_owner(mouse_state, button)) return false;
    mouse_drag_reset(mouse_state);
    return true;
}

static EVENT_HANDLER(NATIVE_RESIZE_FINALIZE)
{
    (void) param1;
    struct native_resize_state *state = &g_mouse_state.native_resize;
    if (!state->window_id || state->generation != (uint32_t) (uintptr_t) context) return;
    if (!state->released || !state->claimed) {
        native_resize_abort(&g_mouse_state, true);
        return;
    }

    uint32_t window_id = state->window_id;
    bool highlight_suppressed = state->highlight_suppressed;
    struct window *window = window_manager_find_window(&g_window_manager, window_id);
    if (!window || !__sync_bool_compare_and_swap(&window->id_ptr, &window->id, &window->id)) {
        native_resize_clear(&g_mouse_state);
        native_resize_restore_highlight(window_id, highlight_suppressed);
        return;
    }
    struct view *view = window_manager_find_managed_window(&g_window_manager, window);
    struct window_node *node = view ? view_find_window_node(view, window->id) : NULL;
    if (!native_resize_window_is_eligible(window, view, node) ||
        !native_resize_baseline_matches(state, node)) {
        native_resize_abort(&g_mouse_state, true);
        return;
    }

    CGRect live_frame;
    if (!native_drag_read_live_frame(window, &live_frame)) {
        native_resize_abort(&g_mouse_state, true);
        return;
    }
    if (!native_resize_frames_match(live_frame, state->latest_frame)) {
        if (native_resize_reconcile_live_frame(window, view, node, live_frame)) return;
        if (g_mouse_state.native_resize.window_id) native_resize_abort(&g_mouse_state, false);
        native_resize_restore_window(window_id);
        return;
    }
    if (!native_resize_has_settled_geometry(state)) {
        native_resize_abort(&g_mouse_state, true);
        return;
    }

    struct mouse_state geometry = { .window_frame = state->initial_frame };
    struct mouse_window_info info;
    mouse_window_info_populate_frame(&geometry, state->latest_frame, &info);
    native_resize_clear(&g_mouse_state);
    if (info.changed_position || info.changed_size) {
#ifdef TESTS
        event_loop_test_mouse_drop_try_adjust_bsp_grid(&g_window_manager, view, window, &info);
#else
        mouse_drop_try_adjust_bsp_grid(&g_window_manager, view, window, &info);
#endif
    } else {
        window_node_flush(node);
    }
    native_resize_restore_highlight(window_id, highlight_suppressed);
}

static EVENT_HANDLER(DROP_PREVIEW_TICK)
{
    (void) param1;
    drop_overlay_tick((uint32_t)(uintptr_t) context);
}

static EVENT_HANDLER(NATIVE_RESIZE_CANCEL)
{
    (void) context;
    (void) param1;
    native_move_end(&g_mouse_state, g_mouse_state.native_move.button);
    mouse_drag_clear_feedback(&g_mouse_state);
    native_resize_abort(&g_mouse_state, true);
}

static enum mouse_drop_action mouse_drag_choice(struct mouse_state *ms, struct window_node *source,
                                                 struct window *target, CGPoint point)
{
    enum mouse_drop_action next = mouse_determine_drop_action(ms, source, target, point);
    if (target->id != ms->preview_target || !ms->preview_action || next == ms->preview_action ||
        !CGRectContainsPoint(target->frame, point)) return next;
    // Keep the last zone until the pointer is at least a few points into
    // another one. Sample the same classifier on release as during motion.
    CGFloat margin = fmin(6, fmin(target->frame.size.width, target->frame.size.height) / 16);
    for (int x = -1; x <= 1; ++x) {
        for (int y = -1; y <= 1; ++y) {
            CGPoint probe = CGPointMake(point.x + x * margin, point.y + y * margin);
            if (CGRectContainsPoint(target->frame, probe) &&
                mouse_determine_drop_action(ms, source, target, probe) == ms->preview_action)
                return ms->preview_action;
        }
    }
    return next;
}

#include "zone_dispatch.m"

static void mouse_drag_end(int64_t button, CGPoint point)
{
    if (!mouse_drag_event_is_owner(&g_mouse_state, button)) return;
    if (mission_control_is_active()) goto reset;
    struct window *drag_window = g_mouse_state.window;
    if (!drag_window) goto reset;

    if (!__sync_bool_compare_and_swap(&drag_window->id_ptr, &drag_window->id, &drag_window->id)) {
        debug("%s: %d has been marked invalid by the system, ignoring event..\n", __FUNCTION__, drag_window->id);
        goto reset;
    }

    if (window_check_flag(g_mouse_state.window, WINDOW_FULLSCREEN)) {
        debug("%s: %d is transitioning into native-fullscreen mode, ignoring event..\n", __FUNCTION__, g_mouse_state.window->id);
        goto reset;
    }

    if (g_mouse_state.current_action == MOUSE_MODE_RESIZE) {
        bool live_candidate = false;
#ifdef TESTS
        bool live_resized = mouse_drag_resize_bsp_live(&g_mouse_state, point, event_loop_test_mouse_drag_time(), true, &live_candidate);
        if (!live_resized && !live_candidate && !g_mouse_state.bsp_live_resize_applied) {
            mouse_drag_resize_window(&g_mouse_state, point, event_loop_test_mouse_drag_time(), true);
        }
#else
        uint64_t event_time = read_os_timer();
        bool live_resized = mouse_drag_resize_bsp_live(&g_mouse_state, point, event_time, true, &live_candidate);
        if (!live_resized && !live_candidate && !g_mouse_state.bsp_live_resize_applied) {
            mouse_drag_resize_window(&g_mouse_state, point, event_time, true);
        }
#endif
    }

    struct view *src_view = window_manager_find_managed_window(&g_window_manager, g_mouse_state.window);
    if (!src_view) goto reset;

    struct mouse_window_info info = {0};
    bool resolve_drop = g_mouse_state.dragged;
    if (g_mouse_state.current_action == MOUSE_MODE_RESIZE) {
        mouse_window_info_populate_frame(&g_mouse_state, g_mouse_state.resize_requested_frame, &info);
        resolve_drop = info.changed_position && !info.changed_size;
    }

    // Resolve moves from the mouse gesture, not cached AX geometry: mouse-up can
    // arrive first, and macOS can resize the window when it crosses displays.
    if (resolve_drop) {
        uint64_t cursor_sid = event_loop_test_drag_display_space_id(event_loop_test_drag_point_display_id(point));
        if (!cursor_sid) goto reset;
        struct view *dst_view = space_manager_find_view(&g_space_manager, cursor_sid);
        if (!dst_view) goto reset;
        if (g_mouse_state.current_action != MOUSE_MODE_RESIZE && zone_drag(src_view,dst_view,drag_window,point,true)) goto reset;

        struct window *window = window_manager_find_window_at_point_filtering_window(&g_window_manager, point, drag_window->id);
        if (!window) window = window_manager_find_window_at_point(&g_window_manager, point);
        if (window == drag_window) window = NULL;

        struct window_node *a_node = view_find_window_node(src_view, drag_window->id);
        struct window_node *b_node = window ? view_find_window_node(dst_view, window->id) : NULL;

        if (a_node && (view_layout_is_tracks(src_view->layout) || view_layout_is_tracks(dst_view->layout))) {
            // Flat track roots represent several tiles, not an entire drag target.
            if (src_view == dst_view && b_node == a_node) {
                (void) mouse_drop_action_swap(&g_window_manager, src_view, a_node, drag_window, dst_view, b_node, window);
            } else {
                mouse_drop_no_target(&g_space_manager, &g_window_manager, src_view, dst_view, drag_window, a_node);
            }
        } else if (mouse_drag_feedback_target_is_valid(a_node, b_node)) {
            enum mouse_drop_action drop_action = mouse_drag_choice(&g_mouse_state, a_node, window, point);
            mouse_drag_clear_feedback(&g_mouse_state);
            switch (drop_action) {
            case MOUSE_DROP_ACTION_STACK: {
                mouse_drop_action_stack(&g_window_manager, src_view, g_mouse_state.window, dst_view, window);
            } break;
            case MOUSE_DROP_ACTION_SWAP: {
                (void) mouse_drop_action_swap(&g_window_manager, src_view, a_node, g_mouse_state.window, dst_view, b_node, window);
            } break;
            case MOUSE_DROP_ACTION_WARP_TOP: {
                mouse_drop_action_warp(&g_window_manager, src_view, a_node, g_mouse_state.window, dst_view, b_node, window, SPLIT_X, CHILD_FIRST);
            } break;
            case MOUSE_DROP_ACTION_WARP_RIGHT: {
                mouse_drop_action_warp(&g_window_manager, src_view, a_node, g_mouse_state.window, dst_view, b_node, window, SPLIT_Y, CHILD_SECOND);
            } break;
            case MOUSE_DROP_ACTION_WARP_BOTTOM: {
                mouse_drop_action_warp(&g_window_manager, src_view, a_node, g_mouse_state.window, dst_view, b_node, window, SPLIT_X, CHILD_SECOND);
            } break;
            case MOUSE_DROP_ACTION_WARP_LEFT: {
                mouse_drop_action_warp(&g_window_manager, src_view, a_node, g_mouse_state.window, dst_view, b_node, window, SPLIT_Y, CHILD_FIRST);
            } break;
            case MOUSE_DROP_ACTION_NONE: {
                /* silence compiler warning.. */
            } break;
            }
        } else if (a_node) {
            mouse_drop_no_target(&g_space_manager, &g_window_manager, src_view, dst_view, g_mouse_state.window, a_node);
        }
    } else if (info.changed_position || info.changed_size) {
        if (g_mouse_state.current_action == MOUSE_MODE_RESIZE && g_mouse_state.bsp_live_resize_applied) {
            view_flush_direct(src_view);
        } else {
#ifdef TESTS
            event_loop_test_mouse_drop_try_adjust_bsp_grid(&g_window_manager, src_view, g_mouse_state.window, &info);
#else
            mouse_drop_try_adjust_bsp_grid(&g_window_manager, src_view, g_mouse_state.window, &info);
#endif
        }
    }

reset:
    mouse_drag_reset_if_owner(&g_mouse_state, button);
}

static EVENT_HANDLER(MOUSE_DOWN)
{
    zone_preview_window = 0;
    zone_shift = false;
    enum mouse_mode action = (enum mouse_mode) param1;
    int64_t button = CGEventGetIntegerValueField(context, kCGMouseEventButtonNumber);
    native_move_end(&g_mouse_state, g_mouse_state.native_move.button);
    if (!mission_control_is_active() && mouse_drag_button_is_valid(button) &&
        mouse_drag_has_lost_release(&g_mouse_state, button)) {
        debug("%s: recovering drag whose mouse-up was lost..\n", __FUNCTION__);
        mouse_drag_end(button, g_mouse_state.drag_location);
    }
    if (!mouse_drag_action_is_valid(action)) {
        native_resize_candidate_begin(context);
        bool plain = !mouse_mod_from_cgflags(CGEventGetFlags(context));
        if ((plain || g_window_manager.enable_active_window_highlight) &&
            !g_mouse_state.native_resize.window_id && button == kCGMouseButtonLeft &&
            !mission_control_is_active()) {
            CGPoint point = CGEventGetLocation(context);
            struct window *window = window_manager_find_window(&g_window_manager,
                                                                g_window_manager.focused_window_id);
            if (plain && (!window || !CGRectContainsPoint(window->frame, point))) {
                window = window_manager_find_window_at_point(&g_window_manager, point);
            }
            if (window && CGRectContainsPoint(window->frame, point)) {
                struct view *view = plain ? window_manager_find_managed_window(&g_window_manager, window) : NULL;
                bool tile_drop = view && view->layout == VIEW_BSP;
                if (!tile_drop && !g_window_manager.enable_active_window_highlight) goto out;
                native_move_candidate_begin(&g_mouse_state, window, button);
                g_mouse_state.native_move.tile_drop = tile_drop;
            }
        }
        goto out;
    }
    native_resize_abort(&g_mouse_state, true);
    if (mission_control_is_active()) goto out;
    if (!mouse_drag_button_is_valid(button)) goto out;
    if (g_mouse_state.current_action != MOUSE_MODE_NONE) goto out;

    CGPoint point = CGEventGetLocation(context);
    debug("%s: %.2f, %.2f\n", __FUNCTION__, point.x, point.y);

    struct window *window = window_manager_find_window_at_point(&g_window_manager, point);
    if (!window || window_check_flag(window, WINDOW_FULLSCREEN)) goto out;

    mouse_drag_begin(&g_mouse_state, action, button, window, point);

out:
    CFRelease(context);
}

static void native_move_prepare_drop(int64_t button, CGPoint point)
{
    struct native_move_state *state = &g_mouse_state.native_move;
    if (!state->tile_drop || !state->dragging || state->button != button) return;
    struct window *window = window_manager_find_window(&g_window_manager, state->window_id);
    if (!native_move_window_is_valid(&g_mouse_state, window) || window->id_ptr != &window->id) return;
    struct view *view = window_manager_find_managed_window(&g_window_manager, window);
    if (!view || view->layout != VIEW_BSP) return;

    // macOS owns the gesture. Only promote an actual translation, never a
    // selection, file drag or resize. AX notifications can trail mouse-up.
    CGRect frame;
    if (!native_drag_read_live_frame(window, &frame) ||
        !CGSizeEqualToSize(frame.size, state->initial_frame.size) ||
        CGPointEqualToPoint(frame.origin, state->initial_frame.origin)) return;
    if (mouse_drag_begin(&g_mouse_state, MOUSE_MODE_MOVE, button, window, point)) {
        g_mouse_state.dragged = true;
        state->tile_drop = false; // Transfer preview ownership to mouse_drag_end.
    }
}

static EVENT_HANDLER(MOUSE_UP)
{
    int64_t button = CGEventGetIntegerValueField(context, kCGMouseEventButtonNumber);
    zone_shift = (CGEventGetFlags(context) & kCGEventFlagMaskShift) != 0;
    native_resize_mouse_up(button);
    native_move_prepare_drop(button, CGEventGetLocation(context));
    native_move_end(&g_mouse_state, button);
    if (mouse_drag_event_is_owner(&g_mouse_state, button)) {
        CGPoint point = CGEventGetLocation(context);
        debug("%s: %.2f, %.2f\n", __FUNCTION__, point.x, point.y);
        mouse_drag_end(button, point);
    }
    CFRelease(context);
}

static void mouse_drag_update_feedback(struct window *drag_window, struct view *src_view, CGPoint point)
{
    uint64_t sid = event_loop_test_drag_display_space_id(event_loop_test_drag_point_display_id(point));
    struct view *dst_view = sid ? space_manager_find_view(&g_space_manager, sid) : NULL;
    zone_preview_window = 0;
    if (zone_drag(src_view,dst_view,drag_window,point,false)) return;
    if (!src_view || !dst_view || view_layout_is_tracks(src_view->layout) ||
        view_layout_is_tracks(dst_view->layout)) {
        mouse_drag_clear_feedback(&g_mouse_state);
        return;
    }

    struct window *target = window_manager_find_window_at_point_filtering_window(&g_window_manager, point, drag_window->id);
    if (!target) target = window_manager_find_window_at_point(&g_window_manager, point);
    struct window_node *a = view_find_window_node(src_view, drag_window->id);
    struct window_node *b = target ? view_find_window_node(dst_view, target->id) : NULL;
    bool valid = mouse_drag_feedback_target_is_valid(a, b);
    enum mouse_drop_action action = valid ? mouse_drag_choice(&g_mouse_state, a, target, point)
                                         : MOUSE_DROP_ACTION_NONE;
    uint32_t target_id = valid ? target->id : 0;
    struct drop_projection projection;
    if (a && (valid || src_view != dst_view) &&
        drop_project(src_view, dst_view, drag_window, target_id, action, &projection)) {
        if (g_mouse_state.feedback_node) mouse_drag_clear_feedback(&g_mouse_state);
        if (drop_overlay_show(src_view, dst_view, &projection)) {
            g_mouse_state.preview_target = target_id;
            g_mouse_state.preview_action = action;
            return;
        }
    }
    drop_overlay_clear();
    g_mouse_state.preview_action = MOUSE_DROP_ACTION_NONE;
    g_mouse_state.preview_target = 0;
    if (!valid) {
        mouse_drag_clear_feedback(&g_mouse_state);
        return;
    }

    int direction = 0;
    switch (action) {
    case MOUSE_DROP_ACTION_STACK:
    case MOUSE_DROP_ACTION_SWAP: direction = STACK; break;
    case MOUSE_DROP_ACTION_WARP_TOP: direction = DIR_NORTH; break;
    case MOUSE_DROP_ACTION_WARP_RIGHT: direction = DIR_EAST; break;
    case MOUSE_DROP_ACTION_WARP_BOTTOM: direction = DIR_SOUTH; break;
    case MOUSE_DROP_ACTION_WARP_LEFT: direction = DIR_WEST; break;
    case MOUSE_DROP_ACTION_NONE: break;
    }

    direction = mouse_drag_feedback_direction(dst_view, direction);
    if (!direction || g_mouse_state.feedback_node != b) mouse_drag_clear_feedback(&g_mouse_state);
    if (direction && (g_mouse_state.feedback_node != b || g_mouse_state.feedback_direction != direction)) {
        g_mouse_state.feedback_node = b;
        g_mouse_state.feedback_direction = direction;
        insert_feedback_show(b);
    }
}

static void native_move_preview(struct window *window)
{
    struct native_move_state *state = &g_mouse_state.native_move;
    if (!state->tile_drop || !state->dragging || !native_move_window_is_valid(&g_mouse_state, window)) return;
    // A mouse drag alone could be text selection. Wait for macOS to move the window.
    if (CGPointEqualToPoint(window->frame.origin, state->initial_frame.origin)) {
        mouse_drag_clear_feedback(&g_mouse_state);
        return;
    }
    struct view *view = window_manager_find_managed_window(&g_window_manager, window);
    mouse_drag_update_feedback(window, view, g_mouse_state.drag_location);
}

static EVENT_HANDLER(MOUSE_DRAGGED)
{
    zone_shift = (CGEventGetFlags(context) & kCGEventFlagMaskShift) != 0;
    int64_t button = CGEventGetIntegerValueField(context, kCGMouseEventButtonNumber);
    CGPoint point = CGEventGetLocation(context);
    if (!mouse_drag_event_is_owner(&g_mouse_state, button)) {
        if (mission_control_is_active()) native_move_clear(&g_mouse_state);
        else {
            (void) native_move_drag(&g_mouse_state, button);
            struct native_move_state *state = &g_mouse_state.native_move;
            if (state->tile_drop && state->button == button) {
                g_mouse_state.drag_location = point;
                native_move_preview(window_manager_find_window(&g_window_manager, state->window_id));
            }
        }
        goto out;
    }
    if (mission_control_is_active()) goto abort;
    struct window *drag_window = g_mouse_state.window;
    if (!drag_window) goto abort;

    if (!__sync_bool_compare_and_swap(&drag_window->id_ptr, &drag_window->id, &drag_window->id)) {
        debug("%s: %d has been marked invalid by the system, ignoring event..\n", __FUNCTION__, drag_window->id);
        goto abort;
    }

    if (window_check_flag(g_mouse_state.window, WINDOW_FULLSCREEN)) {
        debug("%s: %d is transitioning into native-fullscreen mode, ignoring event..\n", __FUNCTION__, g_mouse_state.window->id);
        goto abort;
    }

    debug("%s: %.2f, %.2f\n", __FUNCTION__, point.x, point.y);
    g_mouse_state.drag_location = point;
    g_mouse_state.dragged = true;

    if (g_mouse_state.current_action == MOUSE_MODE_MOVE) {
        CGPoint new_point = { g_mouse_state.window_frame.origin.x + (point.x - g_mouse_state.down_location.x),
                              g_mouse_state.window_frame.origin.y + (point.y - g_mouse_state.down_location.y) };

        CGFloat min_y;
        if (mouse_drag_min_y_for_point(&g_mouse_state, new_point, &min_y) && new_point.y < min_y) {
            new_point.y = min_y;
        }

#ifdef TESTS
        event_loop_test_mouse_drag_move_window(g_mouse_state.window, new_point.x, new_point.y);
#else
        if (!scripting_addition_move_window(g_mouse_state.window->id, new_point.x, new_point.y)) {
            window_manager_move_window(g_mouse_state.window, new_point.x, new_point.y);
        }
#endif
    } else if (g_mouse_state.current_action == MOUSE_MODE_RESIZE) {
        bool live_candidate = false;
#ifdef TESTS
        uint64_t event_time = event_loop_test_mouse_drag_time();
#else
        uint64_t event_time = read_os_timer();
#endif
        bool live_resized = mouse_drag_resize_bsp_live(&g_mouse_state, point, event_time, false, &live_candidate);
        if (!live_resized) {
            if (live_candidate || g_mouse_state.bsp_live_resize_applied) goto out;
            if (!mouse_drag_resize_window(&g_mouse_state, point, event_time, false)) goto out;
        }
    }

    struct view *src_view = window_manager_find_managed_window(&g_window_manager, g_mouse_state.window);
    if (!src_view) goto out;

    bool resolve_drop = true;
    if (g_mouse_state.current_action == MOUSE_MODE_RESIZE) {
        struct mouse_window_info info;
        mouse_window_info_populate_frame(&g_mouse_state, g_mouse_state.resize_requested_frame, &info);
        resolve_drop = info.changed_position && !info.changed_size;
    }

    if (resolve_drop) mouse_drag_update_feedback(drag_window, src_view, point);

    goto out;

abort:
    mouse_drag_reset_if_owner(&g_mouse_state, button);
out:
    CFRelease(context);
}

static EVENT_HANDLER(DIRECT_SPACE_SWIPE)
{
    uint64_t origin_sid = space_manager_cursor_space();
    if (!origin_sid) return;
    uint64_t target_sid = param1 > 0
                        ? space_manager_next_space(origin_sid)
                        : space_manager_prev_space(origin_sid);
    if (target_sid) (void) space_manager_focus_space(target_sid);
}

#ifdef TESTS
static int (*ffm_autoraise_window_level)(uint32_t) = window_level;
static int (*ffm_autoraise_window_sub_level)(uint32_t) = window_sub_level;
#else
#define ffm_autoraise_window_level window_level
#define ffm_autoraise_window_sub_level window_sub_level
#endif

// Returns whether raising `window` would fully cover a floating window that is
// above it in `window_list` (front-to-back) on the same level and sub-level.
// Level queries are WindowServer round trips, so test the cheap local frame
// first and query the target's levels at most once.
static bool ffm_autoraise_occludes_floating_window(struct window *window, uint32_t *window_list, int window_count)
{
    bool have_levels = false;
    int level = 0;
    int sub_level = 0;

    for (int i = 0; i < window_count; ++i) {
        uint32_t wid = window_list[i];
        if (wid == window->id) break;

        struct window *sub_window = window_manager_find_window(&g_window_manager, wid);
        if (!sub_window) continue;

        if (!window_check_flag(sub_window, WINDOW_FLOAT))            continue;
        if (!CGRectContainsRect(window->frame, sub_window->frame))  continue;

        if (!have_levels) {
            level = ffm_autoraise_window_level(window->id);
            sub_level = ffm_autoraise_window_sub_level(window->id);
            have_levels = true;
        }

        if (level != ffm_autoraise_window_level(sub_window->id))         continue;
        if (sub_level != ffm_autoraise_window_sub_level(sub_window->id)) continue;

        return true;
    }

    return false;
}

// Returns whether any tracked floating window lies within `window`'s frame.
// This local scan is a superset of the occlusion candidates on the current
// Space, so when it finds none the WindowServer window-list capture is skipped.
static bool ffm_autoraise_has_floating_candidate(struct window *window)
{
    table_for (struct window *sub_window, g_window_manager.window, {
        if (sub_window == window) continue;
        if (!window_check_flag(sub_window, WINDOW_FLOAT)) continue;
        if (CGRectContainsRect(window->frame, sub_window->frame)) return true;
    })
    return false;
}

static EVENT_HANDLER(MOUSE_MOVED)
{
    enum ffm_mode ffm_mode = window_manager_effective_ffm_mode(&g_window_manager);
    if (ffm_mode == FFM_DISABLED)    goto out;
    if (mission_control_is_active()) goto out;
    if (strip_pan_is_active())       goto out;
    if (g_mouse_state.ffm_window_id)               goto out;

    if (__atomic_load_n(&__pending_gesture, __ATOMIC_RELAXED)) goto out;
    uint64_t last_gesture_time = __atomic_load_n(&__last_gesture_time, __ATOMIC_RELAXED);
    if (os_timer_gesture_suppression_active(last_gesture_time, read_os_timer())) goto out;

    CGPoint point = CGEventGetLocation(context);
    struct window *window = window_manager_find_window_at_point(&g_window_manager, point);

    if (window) {
        if (window->id == g_window_manager.focused_window_id) goto out;
        if (!window_manager_is_window_eligible(window))       goto out;

        if (ffm_mode == FFM_AUTOFOCUS) {

            //
            // NOTE(asmvik): Look for a window with role AXSheet or AXDrawer
            // and forward focus to it because we are not allowed to focus the main
            // window in these cases.
            //

            CFArrayRef window_list = SLSCopyAssociatedWindows(g_connection, window->id);
            if (window_list) {
                int window_count = (int) CFArrayGetCount(window_list);

                uint32_t child_wid;
                for (int i = 0; i < window_count; ++i) {
                    CFNumberGetValue(CFArrayGetValueAtIndex(window_list, i), kCFNumberSInt32Type, &child_wid);
                    struct window *child = window_manager_find_window(&g_window_manager, child_wid);
                    if (!child) continue;

                    CFTypeRef role = window_role(child);
                    if (!role) continue;

                    bool valid = CFEqual(role, kAXSheetRole) || CFEqual(role, kAXDrawerRole);

                    if (valid) {
                        window = child;
                        break;
                    }
                }

                CFRelease(window_list);
            }

            window_manager_focus_window_without_raise(&window->application->psn, window->id);
            g_mouse_state.ffm_window_id = window->id;
        } else if (ffm_mode == FFM_AUTORAISE) {

            //
            // NOTE(asmvik): If any **floating** window would be fully occluded by
            // autoraising the window below the cursor we do not actually perform the
            // focus change, as it is likely that the user is trying to reach for the
            // smaller window that sits on top of the window we would otherwise raise.
            //

            bool occludes_window = false;
            if (ffm_autoraise_has_floating_candidate(window)) {
                int window_count;
                uint32_t *window_list = space_window_list(g_space_manager.current_space_id, &window_count, false);
                occludes_window = window_list && ffm_autoraise_occludes_floating_window(window, window_list, window_count);
            }

            if (!occludes_window) {
                window_manager_focus_window_with_raise(&window->application->psn, window->id, window->ref);
                g_mouse_state.ffm_window_id = window->id;
            }
        }
    } else {
        uint32_t cursor_did = display_manager_point_display_id(point);
        if (g_display_manager.current_display_id == cursor_did) goto out;

        CGRect bounds = display_bounds_constrained(cursor_did, false);
        if (!cgrect_contains_point(bounds, point)) goto out;

        uint32_t wid = display_manager_focus_display_with_window_at_point(point);
        if (!wid) display_manager_set_active_display_id(cursor_did);
        g_mouse_state.ffm_window_id = wid;
    }

out:
    CFRelease(context);
}

static EVENT_HANDLER(DOCK_DID_RESTART)
{
    debug("%s:\n", __FUNCTION__);

    mission_control_unobserve();
    mission_control_ensure_observed();
    mission_control_schedule_poll(0.1);

    event_signal_push(SIGNAL_DOCK_DID_RESTART, NULL);
    menu_bar_manager_mark_dirty(MENU_BAR_DIRTY_TOPOLOGY | MENU_BAR_DIRTY_SPACE | MENU_BAR_DIRTY_WINDOW);
    declarative_configuration_request_reconcile();
}

static EVENT_HANDLER(MENU_OPENED)
{
    struct application *application = window_manager_find_application(&g_window_manager, (pid_t)(intptr_t) context);
    if (!application) return;
    debug("%s: %s (%d)\n", __FUNCTION__, application->name, application->pid);
    window_manager_ffm_application_menu_opened(&g_window_manager, application);
}

static EVENT_HANDLER(MENU_CLOSED)
{
    struct application *application = window_manager_find_application(&g_window_manager, (pid_t)(intptr_t) context);
    if (!application) return;
    debug("%s: %s (%d)\n", __FUNCTION__, application->name, application->pid);
    window_manager_ffm_application_menu_closed(&g_window_manager, application);
}

static EVENT_HANDLER(MENU_BAR_HIDDEN_CHANGED)
{
    debug("%s:\n", __FUNCTION__);
    space_manager_mark_spaces_invalid(&g_space_manager);
    event_signal_push(SIGNAL_MENU_BAR_HIDDEN_CHANGED, NULL);
}

static EVENT_HANDLER(DOCK_DID_CHANGE_PREF)
{
    debug("%s:\n", __FUNCTION__);
    space_manager_mark_spaces_invalid(&g_space_manager);
    event_signal_push(SIGNAL_DOCK_DID_CHANGE_PREF, NULL);
}

static EVENT_HANDLER(SYSTEM_WOKE)
{
    debug("%s:\n", __FUNCTION__);

    struct window *focused_window = window_manager_find_window(&g_window_manager, g_window_manager.focused_window_id);
    if (focused_window) {
        window_manager_set_window_opacity(&g_window_manager, focused_window, g_window_manager.active_window_opacity);
        window_manager_center_mouse(&g_window_manager, focused_window);
        window_reconcile_schedule(focused_window);
    }

    mission_control_ensure_observed();
    window_manager_refresh_active_window_highlight(&g_window_manager);
    mission_control_schedule_poll(0.1);
    event_signal_push(SIGNAL_SYSTEM_WOKE, NULL);
    menu_bar_manager_mark_dirty(MENU_BAR_DIRTY_TOPOLOGY | MENU_BAR_DIRTY_SPACE | MENU_BAR_DIRTY_WINDOW | MENU_BAR_DIRTY_FOCUS);
    declarative_configuration_request_reconcile();
}

static EVENT_HANDLER(MENU_BAR_REFRESH)
{
    (void) context;
    (void) param1;
    menu_bar_manager_refresh();
}

static EVENT_HANDLER(MENU_BAR_ACTION)
{
    (void) param1;
    enum menu_bar_tracking_transition transition = menu_bar_manager_handle_action(context);
    if (transition == MENU_BAR_TRACKING_TRANSITION_OPENED) {
        window_manager_ffm_menu_opened(&g_window_manager);
    } else if (transition == MENU_BAR_TRACKING_TRANSITION_CLOSED) {
        window_manager_ffm_menu_closed(&g_window_manager);
    }
}

static EVENT_HANDLER(CONFIGURATION_RECONCILE)
{
    (void) param1;
    uint64_t reservation = (uint64_t) (uintptr_t) context;
    /* A zero token is a display notification, including under legacy config. */
    if (!reservation) event_loop_check_display_labels(0);
    (void) declarative_configuration_reconcile_event(reservation);
}

struct event_loop_sync
{
    event_loop_sync_callback callback;
    void *context;
    pthread_mutex_t mutex;
    pthread_cond_t cond;
    bool completed;
    bool result;
};

static void event_loop_sync_complete(struct event_loop_sync *sync, bool result)
{
    pthread_mutex_lock(&sync->mutex);
    sync->result = result;
    sync->completed = true;
    pthread_cond_signal(&sync->cond);
    pthread_mutex_unlock(&sync->mutex);
}

enum strip_wheel_mode { STRIP_WHEEL_OFF, STRIP_WHEEL_STEP, STRIP_WHEEL_SNAP };
static enum strip_wheel_mode strip_wheel_mode;

static EVENT_HANDLER(STRIP_STEP)
{
    (void)context;
    if (mission_control_is_active() || __atomic_load_n(&strip_wheel_mode, __ATOMIC_ACQUIRE) != STRIP_WHEEL_STEP) return;
    struct window *origin = window_manager_find_window(&g_window_manager,g_window_manager.focused_window_id);
    struct view *view = origin ? window_manager_find_managed_window(&g_window_manager,origin) : NULL;
    if (!view || view->layout != VIEW_SCROLLING) return;
    struct window *next = window_manager_find_closest_managed_window_in_direction(&g_window_manager,origin,
        param1 > 0 ? DIR_EAST : DIR_WEST);
    if (next) window_manager_focus_window_with_raise(&next->application->psn,next->id,next->ref);
}

// Owned by the event loop. Keep the transient viewport separate from the
// committed focus and offset so a cancelled gesture can restore both.
#define STRIP_PAN_PENDING_FOCUS_CAP 8
static struct {
    uint64_t sid;
    uintptr_t token;
    uint64_t last_input, last_frame;
    uint32_t origin, target;
    uint32_t pending_focus[STRIP_PAN_PENDING_FOCUS_CAP];
    int pending_focus_count;
    double base_offset, travel, snap_offset, last_offset;
    bool has_frame, flushed_preview, origin_pending_focus;
} strip_pan;

static bool strip_pan_is_active(void)
{
    return strip_pan.sid != 0;
}

static bool strip_pan_is_active_target(uint32_t wid)
{
    return strip_pan.sid != 0 && strip_pan.target == wid;
}

static void strip_pan_reset_state(void)
{
    strip_pan.sid = 0;
    strip_pan.origin = 0;
    strip_pan.target = 0;
    strip_pan.pending_focus_count = 0;
    strip_pan.base_offset = 0;
    strip_pan.travel = 0;
    strip_pan.snap_offset = 0;
    strip_pan.last_offset = 0;
    strip_pan.has_frame = false;
    strip_pan.flushed_preview = false;
    strip_pan.origin_pending_focus = false;
}

static void strip_pan_pending_push(uint32_t wid)
{
    if (!wid) return;
    for (int i = 0; i < strip_pan.pending_focus_count; ++i) {
        if (strip_pan.pending_focus[i] == wid) return;
    }
    if (strip_pan.pending_focus_count == STRIP_PAN_PENDING_FOCUS_CAP) {
        memmove(strip_pan.pending_focus, strip_pan.pending_focus + 1,
                (STRIP_PAN_PENDING_FOCUS_CAP - 1) * sizeof(strip_pan.pending_focus[0]));
        --strip_pan.pending_focus_count;
    }
    strip_pan.pending_focus[strip_pan.pending_focus_count++] = wid;
}

static bool strip_pan_pending_consume(uint32_t wid)
{
    for (int i = 0; i < strip_pan.pending_focus_count; ++i) {
        if (strip_pan.pending_focus[i] != wid) continue;
        int tail = strip_pan.pending_focus_count - i - 1;
        if (tail > 0) {
            memmove(strip_pan.pending_focus + i, strip_pan.pending_focus + i + 1,
                    (size_t) tail * sizeof(strip_pan.pending_focus[0]));
        }
        --strip_pan.pending_focus_count;
        return true;
    }
    return false;
}

static bool strip_pan_can_flush(void)
{
    return !mission_control_is_active() && !g_mouse_state.window &&
           !g_mouse_state.native_resize.window_id;
}

static void strip_pan_cancel(bool flush)
{
    if (!strip_pan.sid) return;
    struct view *view = space_manager_lookup_view(&g_space_manager, strip_pan.sid);
    bool was_flushed = strip_pan.flushed_preview;
    strip_pan_reset_state();
    if (!view || !view->strip_panning) return;
    if (!was_flushed) {
        view->strip_panning = false;
        return;
    }
    view_update(view);
    if (flush) view_flush_direct(view);
}

static enum strip_pan_focus_result strip_pan_focus_changed(struct view *view, uint32_t wid)
{
    if (!strip_pan.sid) return STRIP_PAN_FOCUS_NONE;
    if (view && view->sid == strip_pan.sid && view->layout == VIEW_SCROLLING) {
        if (view->strip_panning && strip_pan.target != wid && strip_pan_pending_consume(wid)) {
            if (strip_pan.origin == wid) strip_pan.origin_pending_focus = false;
            return STRIP_PAN_FOCUS_KEEP_PAN;
        }
        bool clean_commit = view->strip_panning && strip_pan.target == wid;
        if (clean_commit) view->strip_offset = strip_pan.snap_offset;
        strip_pan_reset_state();
        if (clean_commit) {
            __atomic_store_n(&__last_gesture_time, read_os_timer(), __ATOMIC_RELEASE);
            return STRIP_PAN_FOCUS_COMMIT_DIRECT;
        }
        // Unexpected focus change on the same Space: normal handler reprojects and flushes.
        return STRIP_PAN_FOCUS_NONE;
    } else {
        strip_pan_cancel(strip_pan_can_flush());
        return STRIP_PAN_FOCUS_NONE;
    }
}

static void strip_pan_schedule_timeout_token(uint64_t generation, uintptr_t token, uint64_t delay)
{
    if (!generation) return;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t) delay), dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        if (!event_loop_try_post_generation(&g_event_loop, generation, STRIP_PAN_CANCEL, (void *) token, 0) &&
            event_loop_generation_snapshot(&g_event_loop) == generation) {
            strip_pan_schedule_timeout_token(generation, token, 100 * NSEC_PER_MSEC);
        }
    });
}

static void strip_pan_schedule_timeout(uint64_t delay)
{
    strip_pan_schedule_timeout_token(event_loop_generation_snapshot(&g_event_loop), strip_pan.token, delay);
}

static EVENT_HANDLER(STRIP_PAN_CANCEL)
{
    (void) param1;
    if (!strip_pan.sid) return;
    if (context) {
        if ((uintptr_t) context != strip_pan.token) return;
        uint64_t elapsed = clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - strip_pan.last_input;
        if (elapsed < NSEC_PER_SEC) {
            strip_pan_schedule_timeout(NSEC_PER_SEC - elapsed);
            return;
        }
    }
    strip_pan_cancel(strip_pan_can_flush());
}

#ifdef TESTS
static __typeof__(window_manager_focus_window_with_raise) *strip_pan_focus_window = window_manager_focus_window_with_raise;
#else
#define strip_pan_focus_window window_manager_focus_window_with_raise
#endif

static EVENT_HANDLER(STRIP_PAN)
{
    if (__atomic_load_n(&strip_wheel_mode, __ATOMIC_ACQUIRE) != STRIP_WHEEL_SNAP) return;
    bool begin = param1 == kCGScrollPhaseBegan;
    bool end = param1 == kCGScrollPhaseEnded;
    if (!begin && !strip_pan.sid) return;
    bool allow_flush = strip_pan_can_flush();
    uint32_t chained_origin = (begin && strip_pan.sid && strip_pan.target) ? strip_pan.target : 0;
    uint64_t chained_sid = chained_origin ? strip_pan.sid : 0;
    double chained_offset = chained_origin ? strip_pan.snap_offset : 0;
    bool chained_flushed = chained_origin ? strip_pan.flushed_preview : false;
    if (param1 == kCGScrollPhaseCancelled || (begin && !chained_origin)) strip_pan_cancel(allow_flush);
    if (param1 == kCGScrollPhaseCancelled) return;
    if (!allow_flush || display_manager_active_display_count() != 1) {
        strip_pan_cancel(allow_flush);
        return;
    }

    uint32_t focused_wid = g_window_manager.focused_window_id;
    uint32_t wid = chained_origin ? chained_origin :
                   (!begin && strip_pan.origin_pending_focus) ? strip_pan.origin : focused_wid;
    struct window *window = window_manager_find_window(&g_window_manager, wid);
    struct view *view = window ? window_manager_find_managed_window(&g_window_manager, window) : NULL;
    if (chained_origin && (!view || view->sid != chained_sid || view->layout != VIEW_SCROLLING ||
                           view_is_invalid(view) || view->sid != g_space_manager.current_space_id ||
                           !view->strip_panning)) {
        strip_pan_cancel(allow_flush);
        chained_origin = 0;
        chained_flushed = false;
        wid = focused_wid;
        window = window_manager_find_window(&g_window_manager, wid);
        view = window ? window_manager_find_managed_window(&g_window_manager, window) : NULL;
    }
    if (!view || view->layout != VIEW_SCROLLING || view_is_invalid(view) ||
        view->sid != g_space_manager.current_space_id) {
        strip_pan_cancel(allow_flush);
        return;
    }
    if (!begin && (view->sid != strip_pan.sid || wid != strip_pan.origin ||
                   !view->strip_panning || strip_pan.target)) {
        strip_pan_cancel(allow_flush);
        return;
    }

    struct window_node *root = view->root;
    if (!root) {
        strip_pan_cancel(allow_flush);
        return;
    }
    int count = view_track_count(view);
    int origin = view_track_index(view, wid);
    double span = root->area.w;
    if (count < 2 || origin < 0 || span <= 0 || !root->has_window_areas) {
        strip_pan_cancel(allow_flush);
        return;
    }
    double start[NODE_MAX_WINDOW_COUNT], widths[NODE_MAX_WINDOW_COUNT];
    view_strip_track_geometry(view, count, start, widths);
    if (start[count-1] + widths[count-1] <= span) {
        strip_pan_cancel(allow_flush);
        return;
    }

    uint64_t now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    strip_pan.last_input = now;
    if (begin) {
        strip_pan.sid = view->sid;
        if (!++strip_pan.token) ++strip_pan.token;
        strip_pan.origin = wid;
        strip_pan.target = 0;
        if (chained_origin) {
            strip_pan.base_offset = chained_offset;
            strip_pan.origin_pending_focus = focused_wid != wid;
            if (strip_pan.origin_pending_focus) strip_pan_pending_push(wid);
            strip_pan.flushed_preview = chained_flushed;
        } else {
            strip_pan.pending_focus_count = 0;
            strip_pan.base_offset = view->strip_offset;
            strip_pan.origin_pending_focus = false;
            strip_pan.flushed_preview = false;
        }
        strip_pan.travel = 0;
        strip_pan.last_frame = 0;
        strip_pan.last_offset = strip_pan.base_offset;
        strip_pan.has_frame = true;
        view->strip_panning = true;
        strip_pan_schedule_timeout(NSEC_PER_SEC);
    }

    double before = strip_pan.travel;
    double delta = -(double) (intptr_t) context;
    int nearest = strip_pan_step(count, origin, start, widths, delta, &strip_pan.travel);
    enum strip_mode mode = view_strip_center_mode(view);
    double offset = strip_pan_offset(count, mode, span, strip_pan.base_offset, strip_pan.travel, start, widths);
    struct window *target = NULL;
    if (end) {
        if (nearest != origin)
            target = window_manager_find_window(&g_window_manager, view_track_top_window(view, nearest));
        else if (strip_pan.origin_pending_focus)
            target = window_manager_find_window(&g_window_manager, strip_pan.origin);
        if (!target || !target->application || window_manager_find_managed_window(&g_window_manager, target) != view) {
            strip_pan_cancel(allow_flush);
            return;
        }
        double ref_offset = (nearest == origin && strip_pan.origin_pending_focus) ? strip_pan.base_offset : offset;
        strip_pan.snap_offset = offset = strip_focus_offset(count, nearest, origin, mode,
                                                            span, ref_offset, start, widths);
        if (target->id == focused_wid) {
            // Already focused (for example, a rapid reverse flick before the
            // prior focus change arrived): commit directly without waiting for
            // an AXFocusedWindowChanged notification that may never arrive.
            view->strip_offset = strip_pan.snap_offset;
            strip_pan_reset_state();
            view_update(view);
            view_flush_direct(view);
            __atomic_store_n(&__last_gesture_time, read_os_timer(), __ATOMIC_RELEASE);
            strip_pan_focus_window(&target->application->psn, target->id, target->ref);
            return;
        }
        strip_pan.target = target->id;
    } else if (before == strip_pan.travel || (strip_pan.has_frame && offset == strip_pan.last_offset) ||
               now - strip_pan.last_frame < NSEC_PER_SEC / 60) {
        // Input can arrive faster than AX can apply frames. Always account
        // for every delta, but cap frame writes and skip no-op clamped frames.
        return;
    }

    for (int i = 0; i < count; ++i) start[i] = strip_park_track(span, offset, start[i], widths[i]);
    view_strip_set_frames(view, count, start, widths);
    view_flush_direct(view);
    strip_pan.last_offset = offset;
    strip_pan.has_frame = true;
    strip_pan.flushed_preview = true;
    strip_pan.last_frame = now;
    if (target) {
        __atomic_store_n(&__last_gesture_time, read_os_timer(), __ATOMIC_RELEASE);
        strip_pan_focus_window(&target->application->psn, target->id, target->ref);
    }
}

static EVENT_HANDLER(WINDOW_DIM_OPACITY_RESUME)
{
    (void) context;
    (void) param1;
    // The coalesced pass below resumes work after a budget-limited sweep.
}

static EVENT_HANDLER(EVENT_LOOP_SYNC)
{
    (void) param1;
    struct event_loop_sync *sync = context;
    bool result = sync->callback ? sync->callback(sync->context) : true;
    event_loop_sync_complete(sync, result);
}

static EVENT_HANDLER(WINDOW_FOCUS_FALLBACK)
{
    __atomic_store_n(&window_focus_fallback_reserved, 0, __ATOMIC_RELEASE);
#ifdef TESTS
    if (event_loop_focus_fallback_entry_test_hook) event_loop_focus_fallback_entry_test_hook();
#endif
    if (g_window_manager.window_focus_fallback != WINDOW_FOCUS_FALLBACK_RECENT) return;

    struct window *focused = event_loop_focus_fallback_find_focused(&g_window_manager);
    if (window_manager_window_is_focus_fallback_eligible(focused)) return;

    struct window *recent = event_loop_focus_fallback_find_recent(&g_window_manager);
    if (!window_manager_window_is_focus_fallback_eligible(recent)) return;
    if (!event_loop_focus_fallback_is_on_active_space(recent)) return;
    event_loop_focus_fallback_focus(recent);
}

#include "subscription.c"

static EVENT_HANDLER(DAEMON_MESSAGE)
{
    (void) param1;
    TIME_FUNCTION;
    daemon_io_execute(context);
}
#pragma clang diagnostic pop

struct event_loop_bootstrap
{
    struct event_loop *event_loop;
    event_loop_bootstrap_callback callback;
    void *context;
    pthread_mutex_t mutex;
    pthread_cond_t cond;
    bool completed;
    bool result;
};

static __thread struct event_loop *event_loop_worker;

#ifdef TESTS
static void (*event_loop_topology_resync_test_hook)(struct event_loop *);
static bool event_loop_topology_resync_test_result = true;
static void (*event_loop_topology_retry_test_scheduler)(struct event_loop *, uint64_t);
static enum declarative_topology_result (*event_loop_topology_capture_test)(
    const struct declarative_topology_bounds_config *, struct declarative_topology *);
static void (*event_loop_topology_postcommit_hook)(void);
static int event_loop_topology_fail_allocation_at;
static int event_loop_topology_allocation_count;
static size_t event_loop_topology_outstanding_allocations;
#endif

struct event_loop_topology_space {
    uint64_t sid;
    CFStringRef published_uuid;
    struct declarative_space_identity identity;
    struct view *view;
    uint64_t old_sid;
    bool created;
};

struct event_loop_topology_space_label {
    int index;
    uint64_t old_sid;
    uint64_t new_sid;
    bool survives;
};

struct event_loop_topology_plan {
    struct declarative_topology topology;
    struct event_loop_topology_space *spaces;
    int space_count;
    uint32_t active_did;
    uint64_t active_sid;
    struct table views;
    struct table managed;
    struct view **stale_views;
    int stale_count;
    struct event_loop_topology_space_label *space_labels;
    int space_label_count;
    uint32_t *display_label_dids;
    int display_label_count;
    uint32_t mapped_last_did;
    uint64_t mapped_last_sid;
    uint32_t *removed_windows;
    int removed_count;
};

static void *event_loop_topology_allocate(size_t count, size_t size)
{
    if (!count || !size || size > SIZE_MAX / count) return NULL;
#ifdef TESTS
    ++event_loop_topology_allocation_count;
    if (event_loop_topology_fail_allocation_at == event_loop_topology_allocation_count) return NULL;
#endif
    void *value = calloc(count, size);
#ifdef TESTS
    if (value) ++event_loop_topology_outstanding_allocations;
#endif
    return value;
}

static void event_loop_topology_free(void *value)
{
    if (!value) return;
#ifdef TESTS
    assert(event_loop_topology_outstanding_allocations > 0);
    --event_loop_topology_outstanding_allocations;
#endif
    free(value);
}

static enum declarative_topology_result event_loop_topology_capture(
    const struct declarative_topology_bounds_config *bounds, struct declarative_topology *topology)
{
#ifdef TESTS
    if (event_loop_topology_capture_test) return event_loop_topology_capture_test(bounds, topology);
#endif
    return declarative_topology_capture_system_result(bounds, topology);
}

static CFStringRef event_loop_topology_cf_uuid(const char *uuid)
{
    if (!uuid) return NULL;
    return CFStringCreateWithCString(NULL, uuid, kCFStringEncodingUTF8);
}

static struct view *event_loop_topology_create_view(const struct declarative_topology_space *space,
                                                    const struct declarative_topology_display *display,
                                                    CFStringRef uuid)
{
    struct view *view = legacy_allocation_calloc(1, sizeof(*view));
    struct window_node *root = legacy_allocation_calloc(1, sizeof(*root));
    if (!view || !root) {
        legacy_allocation_free(root);
        legacy_allocation_free(view);
        return NULL;
    }
    view->sid = space->sid;
    view->uuid = CFRetain(uuid);
    view->declarative_identity = space->identity;
    view->root = root;
    view_set_flag(view, VIEW_ENABLE_PADDING);
    view_set_flag(view, VIEW_ENABLE_GAP);
    if (space->kind != 0) {
        view->layout = VIEW_FLOAT;
        return view;
    }
    view->layout = g_space_manager.layout;
    view->top_padding = g_space_manager.top_padding;
    view->bottom_padding = g_space_manager.bottom_padding;
    view->left_padding = g_space_manager.left_padding;
    view->right_padding = g_space_manager.right_padding;
    view->window_gap = g_space_manager.window_gap;
    view->accordion_padding = g_space_manager.accordion_padding;
    view->tracks = g_space_manager.tracks;
    view->single_window_max_width = g_space_manager.single_window_max_width;
    view->single_window_min_width = g_space_manager.single_window_min_width;
    view->single_window_width_ratio = g_space_manager.single_window_width_ratio;
    view->split_ratio = g_space_manager.split_ratio;
    view->auto_balance = g_space_manager.auto_balance;
    view->split_type = g_space_manager.split_type;
    CGRect bounds = display->bounds;
    root->area = (struct area) {
        .x = (float) bounds.origin.x + view->left_padding,
        .y = (float) bounds.origin.y + view->top_padding,
        .w = (float) bounds.size.width - view_padding_sum(view->left_padding, view->right_padding),
        .h = (float) bounds.size.height - view_padding_sum(view->top_padding, view->bottom_padding)
    };
    if (view_layout_is_tracks(view->layout)) {
        root->area = view_layout_area(view, bounds);
    } else if (view_layout_is_accordion(view->layout)) {
        float min_x = (float) bounds.origin.x, max_x = (float) CGRectGetMaxX(bounds);
        float min_y = (float) bounds.origin.y, max_y = (float) CGRectGetMaxY(bounds);
        float x = fminf(max_x, fmaxf(min_x, root->area.x));
        float y = fminf(max_y, fmaxf(min_y, root->area.y));
        float right = fminf(max_x, fmaxf(min_x, root->area.x + root->area.w));
        float bottom = fminf(max_y, fmaxf(min_y, root->area.y + root->area.h));
        root->area = (struct area) { x, y, fmaxf(0.0f, right - x), fmaxf(0.0f, bottom - y) };
    }
    if (!isfinite(root->area.x) || !isfinite(root->area.y) ||
        !isfinite(root->area.w) || !isfinite(root->area.h)) {
        view_destroy(view);
        legacy_allocation_free(view);
        return NULL;
    }
    view_set_flag(view, VIEW_IS_VALID);
    view_set_flag(view, VIEW_IS_DIRTY);
    return view;
}

static void event_loop_topology_plan_destroy(struct event_loop_topology_plan *plan, bool committed)
{
    if (!plan) return;
    if (plan->spaces && !committed) {
        for (int i = 0; i < plan->space_count; ++i) {
            if (plan->spaces[i].created && plan->spaces[i].view) {
                view_destroy(plan->spaces[i].view);
                legacy_allocation_free(plan->spaces[i].view);
            }
        }
    }
    if (plan->spaces) {
        for (int i = 0; i < plan->space_count; ++i) {
            if (plan->spaces[i].published_uuid) CFRelease(plan->spaces[i].published_uuid);
        }
    }
    table_free(&plan->views);
    table_free(&plan->managed);
    declarative_topology_destroy(&plan->topology);
    event_loop_topology_free(plan->spaces);
    event_loop_topology_free(plan->stale_views);
    event_loop_topology_free(plan->space_labels);
    event_loop_topology_free(plan->display_label_dids);
    event_loop_topology_free(plan->removed_windows);
    memset(plan, 0, sizeof(*plan));
}

static bool event_loop_event_requires_topology_resync(enum event_type type)
{
    switch (type) {
    case SLS_SPACE_CREATED:
    case SPACE_CHANGED:
    case DISPLAY_ADDED:
    case DISPLAY_MOVED:
    case DISPLAY_RESIZED:
    case DISPLAY_CHANGED:
    case DOCK_DID_RESTART:
    case MENU_BAR_HIDDEN_CHANGED:
    case DOCK_DID_CHANGE_PREF:
    case SYSTEM_WOKE:
        return true;
    default:
        return false;
    }
}

static void event_loop_reserve_topology_resync(struct event_loop *event_loop)
{
    uint32_t expected = 0;
    if (!event_loop || !__atomic_compare_exchange_n(&event_loop->topology_resync_pending, &expected, 1, false,
                                                     __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    if (event_loop->semaphore) sem_post(event_loop->semaphore);
}

static bool event_loop_topology_space_matches(const struct view *view, const struct event_loop_topology_space *space)
{
    if (declarative_space_identity_valid(&view->declarative_identity)) {
        return declarative_space_identity_equal(&view->declarative_identity, &space->identity);
    }
    /* A view created outside topology publication can already know its Space UUID. */
    if (view->uuid && CFStringGetLength(view->uuid)) return CFEqual(view->uuid, space->published_uuid);
    return view->sid == space->sid;
}

static bool event_loop_topology_can_discard_placeholder(const struct view *view)
{
    const uint64_t default_flags = VIEW_ENABLE_PADDING | VIEW_ENABLE_GAP;
    const uint64_t geometry_flags = VIEW_IS_VALID | VIEW_IS_DIRTY | VIEW_BSP_GEOMETRY_PENDING;
    const struct window_node *root = view->root;
    if (declarative_space_identity_valid(&view->declarative_identity) || !root ||
        root->left || root->right || root->window_count || root->feedback_window.id ||
        root->feedback_window.context || g_mouse_state.feedback_node == root || view->insertion_point ||
        (view->flags & ~geometry_flags) != default_flags ||
        space_manager_get_label_for_space(&g_space_manager, view->sid)) return false;
    for (size_t i = 0; i < array_count(view->runtime_ownership); ++i) {
        if (view->runtime_ownership[i].present) return false;
    }
    table_for (struct view *owner, g_window_manager.managed_window, {
        if (owner == view) return false;
    })
    return true;
}

static const char *event_loop_topology_previous_display_uuid(uint32_t did)
{
    if (!did) return NULL;
    const char *uuid = NULL;
    /* Read only the old display identity, never a surviving Space's new parent. */
    table_for (struct view *view, g_space_manager.view, {
        const struct declarative_space_identity *identity = &view->declarative_identity;
        if (identity->parent_did == did && identity->parent_display_uuid[0] &&
            declarative_space_identity_valid(identity)) {
            if (uuid && strcasecmp(uuid, identity->parent_display_uuid) != 0) return NULL;
            uuid = identity->parent_display_uuid;
        }
    })
    return uuid;
}

static enum declarative_topology_result event_loop_prepare_topology_plan(struct event_loop_topology_plan *plan)
{
    memset(plan, 0, sizeof(*plan));
#ifdef TESTS
    event_loop_topology_allocation_count = 0;
#endif
    struct declarative_topology confirmation = {0};
    struct declarative_topology_bounds_config bounds = {
        .external_bar_mode = g_display_manager.mode,
        .external_bar_top_padding = g_display_manager.top_padding,
        .external_bar_bottom_padding = g_display_manager.bottom_padding
    };
    enum declarative_topology_result first = event_loop_topology_capture(&bounds, &plan->topology);
    if (first != DECLARATIVE_TOPOLOGY_OK) return first;
    enum declarative_topology_result second = event_loop_topology_capture(&bounds, &confirmation);
    if (second != DECLARATIVE_TOPOLOGY_OK) {
        declarative_topology_destroy(&confirmation);
        return second;
    }
    if (!declarative_topology_equal(&plan->topology, &confirmation)) {
        declarative_topology_destroy(&confirmation);
        return DECLARATIVE_TOPOLOGY_SETTLING;
    }
    declarative_topology_destroy(&confirmation);

    if (plan->topology.space_count > INT_MAX) return DECLARATIVE_TOPOLOGY_INVALID;
    plan->space_count = (int) plan->topology.space_count;
    plan->active_did = plan->topology.active_did;
    plan->active_sid = plan->topology.active_sid;
    plan->spaces = event_loop_topology_allocate(plan->topology.space_count, sizeof(*plan->spaces));
    if (!plan->spaces) return DECLARATIVE_TOPOLOGY_RESOURCE;
    for (int i = 0; i < plan->space_count; ++i) {
        const struct declarative_topology_space *canonical = &plan->topology.spaces[i];
        plan->spaces[i] = (struct event_loop_topology_space) {
            .sid = canonical->sid,
            .published_uuid = event_loop_topology_cf_uuid(canonical->uuid),
            .identity = canonical->identity
        };
        if (!plan->spaces[i].published_uuid) return DECLARATIVE_TOPOLOGY_RESOURCE;
    }

    int table_capacity = plan->space_count > 11 ? plan->space_count * 2 + 1 : 23;
    if (!table_try_init(&plan->views, table_capacity, g_space_manager.view.hash, g_space_manager.view.cmp))
        return DECLARATIVE_TOPOLOGY_RESOURCE;
    plan->stale_views = event_loop_topology_allocate((size_t) g_space_manager.view.count, sizeof(*plan->stale_views));
    if (g_space_manager.view.count && !plan->stale_views) return DECLARATIVE_TOPOLOGY_RESOURCE;

    for (int i = 0; i < plan->space_count; ++i) {
        struct event_loop_topology_space *space = &plan->spaces[i];
        struct view *at_sid = NULL, *at_old_sid = NULL;
        table_for (struct view *candidate, g_space_manager.view, {
            if (event_loop_topology_space_matches(candidate, space)) {
                struct view **match = candidate->sid == space->sid ? &at_sid : &at_old_sid;
                if (*match) return DECLARATIVE_TOPOLOGY_INVALID;
                *match = candidate;
            }
        })
        /* A lifecycle/inventory placeholder at the new SID can lag an older
         * UUID-backed view, but must never hide a second owner of that Space. */
        if (at_sid && at_old_sid &&
            (!space->identity.has_uuid || !event_loop_topology_can_discard_placeholder(at_sid)))
            return DECLARATIVE_TOPOLOGY_INVALID;
        space->view = at_old_sid ? at_old_sid : at_sid;
        if (space->view) {
            space->old_sid = space->view->sid;
        } else {
            const struct declarative_topology_space *canonical = &plan->topology.spaces[i];
            const struct declarative_topology_display *display =
                &plan->topology.displays[canonical->parent_display_index];
            space->view = event_loop_topology_create_view(canonical, display, space->published_uuid);
            if (!space->view) return DECLARATIVE_TOPOLOGY_RESOURCE;
            space->created = true;
        }
        if (!table_try_add(&plan->views, &space->sid, space->view)) return DECLARATIVE_TOPOLOGY_RESOURCE;
    }

    table_for (struct view *old_view, g_space_manager.view, {
        bool survives = false;
        for (int i = 0; i < plan->space_count; ++i) if (plan->spaces[i].view == old_view) survives = true;
        if (!survives) plan->stale_views[plan->stale_count++] = old_view;
    })
    plan->space_label_count = buf_len(g_space_manager.labels);
    plan->space_labels = event_loop_topology_allocate((size_t) plan->space_label_count, sizeof(*plan->space_labels));
    if (plan->space_label_count && !plan->space_labels) return DECLARATIVE_TOPOLOGY_RESOURCE;
    for (int i = 0; i < plan->space_label_count; ++i) {
        struct event_loop_topology_space_label *label = &plan->space_labels[i];
        label->index = i;
        label->old_sid = g_space_manager.labels[i].sid;
        for (int j = 0; j < plan->space_count; ++j) {
            if (plan->spaces[j].old_sid == label->old_sid && !plan->spaces[j].created) {
                label->survives = true;
                label->new_sid = plan->spaces[j].sid;
                break;
            }
        }
    }

    plan->display_label_count = buf_len(g_display_manager.labels);
    plan->display_label_dids = event_loop_topology_allocate((size_t) plan->display_label_count, sizeof(*plan->display_label_dids));
    if (plan->display_label_count && !plan->display_label_dids) return DECLARATIVE_TOPOLOGY_RESOURCE;
    for (int i = 0; i < plan->display_label_count; ++i) {
        plan->display_label_dids[i] = declarative_topology_display_id_for_uuid(&plan->topology,
                                                                               g_display_manager.labels[i].uuid);
    }

    const char *last_display_uuid = g_display_manager.last_display_uuid;
    if (!last_display_uuid[0]) {
        last_display_uuid = event_loop_topology_previous_display_uuid(g_display_manager.last_display_id);
    }
    plan->mapped_last_did = declarative_topology_display_id_for_uuid(&plan->topology, last_display_uuid);
    /* Without a surviving identity, do not trust a recycled numeric ID. */
    if (!plan->mapped_last_did) plan->mapped_last_did = plan->active_did;
    plan->mapped_last_sid = plan->active_sid;
    for (int i = 0; i < plan->space_count; ++i) {
        if (!plan->spaces[i].created && plan->spaces[i].old_sid == g_space_manager.last_space_id) {
            plan->mapped_last_sid = plan->spaces[i].sid;
            break;
        }
    }

    int managed_capacity = g_window_manager.managed_window.count > 11 ? g_window_manager.managed_window.count * 2 + 1 : 23;
    if (!table_try_init(&plan->managed, managed_capacity,
                        g_window_manager.managed_window.hash, g_window_manager.managed_window.cmp))
        return DECLARATIVE_TOPOLOGY_RESOURCE;
    plan->removed_windows = event_loop_topology_allocate((size_t) g_window_manager.managed_window.count,
                                                          sizeof(*plan->removed_windows));
    if (g_window_manager.managed_window.count && !plan->removed_windows) return DECLARATIVE_TOPOLOGY_RESOURCE;
    for (int bucket_index = 0; bucket_index < g_window_manager.managed_window.capacity; ++bucket_index) {
        for (struct bucket *bucket = g_window_manager.managed_window.buckets[bucket_index]; bucket; bucket = bucket->next) {
            if (!bucket->value) continue;
            struct view *replacement = NULL;
            for (int i = 0; i < plan->space_count; ++i) if (plan->spaces[i].view == bucket->value) replacement = plan->spaces[i].view;
            uint32_t wid = *(uint32_t *) bucket->key;
            if (replacement) {
                if (!table_try_add(&plan->managed, &wid, replacement)) return DECLARATIVE_TOPOLOGY_RESOURCE;
            } else {
                plan->removed_windows[plan->removed_count++] = wid;
            }
        }
    }
    return DECLARATIVE_TOPOLOGY_OK;
}

/* Resource-only feedback teardown from view.c, without unlinking a WID. */
static void insert_feedback_abandon(struct window_node *node);

static void event_loop_topology_retire_stale_root(struct window_node *node)
{
    if (!node) return;
    event_loop_topology_retire_stale_root(node->left);
    event_loop_topology_retire_stale_root(node->right);
    /* The new tables are already published. Release only resources still
     * owned by this node, without touching another node's window mappings. */
    struct window_node *owner = node->feedback_window.id
        ? table_find(&g_window_manager.insert_feedback, &node->window_order[0]) : NULL;
    if (owner && owner != node) insert_feedback_abandon(node);
    else insert_feedback_destroy(node);
    legacy_allocation_free(node);
}

static bool event_loop_recover_topology(struct event_loop *event_loop)
{
#ifdef TESTS
    if (event_loop_topology_resync_test_hook) {
        event_loop_topology_resync_test_hook(event_loop);
        return event_loop_topology_resync_test_result;
    }
#endif
    if (event_loop != &g_event_loop) return false;

    struct event_loop_topology_plan plan;
    if (event_loop_prepare_topology_plan(&plan) != DECLARATIVE_TOPOLOGY_OK) {
        event_loop_topology_plan_destroy(&plan, false);
        return false;
    }

    struct table old_views = g_space_manager.view;
    struct table old_managed = g_window_manager.managed_window;
    g_space_manager.view = plan.views;
    g_window_manager.managed_window = plan.managed;
    plan.views = (struct table) {0};
    plan.managed = (struct table) {0};
    /* Publish every SID/table mapping before touching labels. The immutable
     * label plan below is therefore safe for swaps and longer SID cycles. */
    for (int i = 0; i < plan.space_count; ++i) {
        struct event_loop_topology_space *space = &plan.spaces[i];
        if (!space->created) {
            if (space->view->uuid) CFRelease(space->view->uuid);
            space->view->uuid = space->published_uuid;
            space->published_uuid = NULL;
            space->view->sid = space->sid;
        }
        space->view->declarative_identity = space->identity;
        /* A surviving Desktop can have different bounds even when its UUID
         * and windows are identical. The next inventory must reflow tracks. */
        if (view_layout_is_tracks(space->view->layout)) view_clear_flag(space->view, VIEW_IS_VALID);
    }
    for (int i = plan.space_label_count - 1; i >= 0; --i) {
        struct event_loop_topology_space_label *label = &plan.space_labels[i];
        if (label->survives) {
            g_space_manager.labels[label->index].sid = label->new_sid;
        } else {
            free(g_space_manager.labels[label->index].label);
            buf_del(g_space_manager.labels, label->index);
        }
    }
    for (int i = plan.display_label_count - 1; i >= 0; --i) {
        uint32_t did = plan.display_label_dids[i];
        if (did) {
            g_display_manager.labels[i].did = did;
        } else {
            free(g_display_manager.labels[i].label);
            buf_del(g_display_manager.labels, i);
        }
    }
    display_manager_set_focus_state(&g_display_manager,
        plan.active_did, declarative_topology_display_uuid_for_id(&plan.topology, plan.active_did),
        plan.mapped_last_did, declarative_topology_display_uuid_for_id(&plan.topology, plan.mapped_last_did));
    g_space_manager.last_space_id = plan.mapped_last_sid;
    g_space_manager.current_space_id = plan.active_sid;
    table_free(&old_views);
    table_free(&old_managed);
    layout_history_confirm_retirements(&plan.topology);

    for (int i = 0; i < plan.stale_count; ++i) {
        struct view *view = plan.stale_views[i];
        event_loop_topology_retire_stale_root(view->root);
        if (view->uuid) CFRelease(view->uuid);
        legacy_allocation_free(view);
    }
    for (int i = 0; i < plan.removed_count; ++i) {
        struct window *window = window_manager_find_window(&g_window_manager, plan.removed_windows[i]);
        if (window) {
            event_loop_cancel_managed_window_correction(window);
            window_manager_adjust_layer(window, LAYER_NORMAL);
            window_manager_purify_window(&g_window_manager, window);
        }
    }

#ifdef TESTS
    if (event_loop_topology_postcommit_hook) {
        event_loop_topology_postcommit_hook();
    } else
#endif
    {
        float animation_duration = g_window_manager.window_animation_duration;
        g_window_manager.window_animation_duration = 0.0f;
        for (int i = 0; i < plan.space_count; ++i) {
            struct view *view = plan.spaces[i].view;
            if (plan.spaces[i].sid == plan.active_sid) {
                window_manager_validate_and_check_for_windows_on_space(&g_space_manager, &g_window_manager,
                                                                        plan.spaces[i].sid);
            } else if (view && view->layout != VIEW_FLOAT) {
                view_clear_flag(view, VIEW_IS_VALID);
            }
        }
        g_window_manager.window_animation_duration = animation_duration;
        if (space_manager_refresh_application_windows(&g_space_manager)) event_loop_window_inventory_did_change();
        mission_control_ensure_observed();
        mission_control_schedule_poll(0.1);
        menu_bar_manager_mark_dirty(MENU_BAR_DIRTY_TOPOLOGY | MENU_BAR_DIRTY_DISPLAY |
                                    MENU_BAR_DIRTY_SPACE | MENU_BAR_DIRTY_WINDOW | MENU_BAR_DIRTY_FOCUS);
        declarative_configuration_request_reconcile();
    }
    event_loop_topology_plan_destroy(&plan, true);
    return true;
}

void event_loop_recover_topology_once(void)
{
    if (event_loop_is_worker_thread(&g_event_loop)) (void) event_loop_recover_topology(&g_event_loop);
}

static void event_loop_cancel_topology_retry(struct event_loop *event_loop)
{
    if (event_loop) __atomic_store_n(&event_loop->topology_resync_retry_scheduled, 0, __ATOMIC_RELEASE);
}

static void event_loop_fire_topology_retry(struct event_loop *event_loop, uint64_t generation)
{
    uint64_t token = generation;
    if (!__atomic_compare_exchange_n(&event_loop->topology_resync_retry_scheduled, &token, 0, false,
                                     __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    uint64_t live_generation = __atomic_load_n(&event_loop->generation, __ATOMIC_ACQUIRE);
    if (__atomic_load_n(&event_loop->is_running, __ATOMIC_ACQUIRE) &&
        (live_generation == generation || (!live_generation && generation == 1)) &&
        __atomic_load_n(&event_loop->topology_resync_pending, __ATOMIC_ACQUIRE)) {
        sem_post(event_loop->semaphore);
    }
}

static void event_loop_schedule_topology_retry(struct event_loop *event_loop)
{
    if (!event_loop || !event_loop->semaphore ||
        !__atomic_load_n(&event_loop->is_running, __ATOMIC_ACQUIRE)) return;
    uint64_t generation = __atomic_load_n(&event_loop->generation, __ATOMIC_ACQUIRE);
    if (!generation) generation = 1;
    uint64_t expected = 0;
    if (!__atomic_compare_exchange_n(&event_loop->topology_resync_retry_scheduled, &expected, generation, false,
                                     __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
#ifdef TESTS
    if (event_loop_topology_retry_test_scheduler) {
        event_loop_topology_retry_test_scheduler(event_loop, generation);
        return;
    }
#endif
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 0.1 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        event_loop_fire_topology_retry(event_loop, generation);
    });
}

static bool event_loop_consume_topology_resync(struct event_loop *event_loop)
{
    if (!event_loop || !__atomic_exchange_n(&event_loop->topology_resync_pending, 0, __ATOMIC_ACQ_REL)) return false;
    bool recovered = event_loop_recover_topology(event_loop);
    bool follow_up = __atomic_load_n(&event_loop->topology_resync_pending, __ATOMIC_ACQUIRE) != 0;
    if (!recovered) {
        if (!follow_up) {
            __atomic_store_n(&event_loop->topology_resync_pending, 1, __ATOMIC_RELEASE);
            event_loop_schedule_topology_retry(event_loop);
        }
        return false;
    }
    event_loop_cancel_topology_retry(event_loop);
    /* A trigger observed during recovery is deliberately handled by the next
     * semaphore pass, never by a busy-spin in this pass. */
    return !follow_up;
}

// High-frequency events that cannot change Space or display topology. Every
// other event, including mouse-up drops that may move a window between Spaces,
// drops the highlight's cached Space visibility so its fast path re-queries.
static bool event_loop_event_preserves_space_topology(enum event_type type)
{
    switch (type) {
    case WINDOW_MOVED:
    case WINDOW_RESIZED:
    case WINDOW_TITLE_CHANGED:
    case ACTIVE_WINDOW_HIGHLIGHT_REFRESH:
    case MANAGED_WINDOW_CORRECTION_HINT:
    case SLS_WINDOW_ORDERED:
    case MOUSE_DRAGGED:
    case MOUSE_MOVED:
    case DROP_PREVIEW_TICK:
    case STRIP_PAN:
    case STRIP_PAN_CANCEL:
    case NATIVE_RESIZE_FINALIZE:
    case NATIVE_RESIZE_CANCEL:
    case MENU_BAR_REFRESH: {
        return true;
    } break;
    default: {
        return false;
    } break;
    }
}

static void event_loop_dispatch_event(struct event event)
{
    if (!event_loop_event_preserves_space_topology(event.type)) {
        window_manager_invalidate_active_window_highlight_space(&g_window_manager);
    }
    switch (event.type) {
    case DISPLAY_ADDED:
        strip_pan_cancel(strip_pan_can_flush());
        native_resize_abort(&g_mouse_state, true);
        break;
    case SPACE_CHANGED:
    case DISPLAY_REMOVED:
    case DISPLAY_MOVED:
    case DISPLAY_RESIZED:
    case DISPLAY_CHANGED:
        strip_pan_cancel(false);
        native_resize_abort(&g_mouse_state, true);
        break;
    case MOUSE_DOWN:
        if (!strip_pan.target) strip_pan_cancel(strip_pan_can_flush());
        break;
    case MISSION_CONTROL_ENTER:
    case MISSION_CONTROL_SHOW_ALL_WINDOWS:
    case MISSION_CONTROL_SHOW_FRONT_WINDOWS:
    case MISSION_CONTROL_SHOW_DESKTOP:
        strip_pan_cancel(false);
        break;
    default:
        break;
    }
    switch (event.type) {
#define EVENT_TYPE_ENTRY(value) case value: EVENT_HANDLER_##value(event.context, event.param1); break;
        EVENT_TYPE_LIST
#undef EVENT_TYPE_ENTRY
    }
}

static void event_loop_execute_final_sync(struct event_loop *event_loop)
{
    pthread_mutex_lock(&event_loop->producer_lock);
    if (!event_loop->final_sync_pending) {
        pthread_mutex_unlock(&event_loop->producer_lock);
        return;
    }
    bool (*callback)(void *) = event_loop->final_sync_callback;
    void *context = event_loop->final_sync_context;
    event_loop->final_sync_pending = false;
    pthread_mutex_unlock(&event_loop->producer_lock);

    bool result = !callback || callback(context);

    pthread_mutex_lock(&event_loop->producer_lock);
    event_loop->final_sync_result = result;
    event_loop->final_sync_completed = true;
    pthread_cond_broadcast(&event_loop->producer_cond);
    pthread_mutex_unlock(&event_loop->producer_lock);
}

// Update only the affected tile on high-frequency geometry and ordering events.
// Coalesce focus, inventory, Space and configuration changes into one pass after
// the queue drains, including a final pass to remove tint and restore opacity when disabled.
static bool event_loop_refresh_window_dim(struct window_manager *wm, struct event event)
{
    switch (event.type) {
    case WINDOW_MOVED:
    case WINDOW_RESIZED:
    case SLS_WINDOW_ORDERED: {
        uint32_t wid = (uint32_t) (uintptr_t) event.context;
        struct window *window = window_manager_find_window(wm, wid);
        if (window) {
            if (event.type == SLS_WINDOW_ORDERED) active_window_highlight_invalidate_order(&window->dim);
            window_manager_refresh_window_dim(wm, window, NULL);
        }
        return event.type == SLS_WINDOW_ORDERED && window_manager_inactive_opacity_enabled(wm);
    }
    case MOUSE_MOVED:
    case MOUSE_DRAGGED:
    case STRIP_PAN:
    case STRIP_PAN_CANCEL:
    case WINDOW_TITLE_CHANGED:
    case MENU_BAR_REFRESH:
    case WINDOW_DIM_OPACITY_RESUME:
        return false;
    default:
        return true;
    }
}

static void event_loop_fire_dim_opacity_retry(uint64_t generation)
{
    uint64_t token = generation;
    if (!__atomic_compare_exchange_n(&g_event_loop.dim_opacity_retry_scheduled, &token, 0, false,
                                     __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    (void) event_loop_try_post_generation(&g_event_loop, generation, WINDOW_DIM_OPACITY_RESUME, NULL, 0);
}

static void event_loop_schedule_dim_opacity_retry(struct event_loop *event_loop, struct window_manager *wm)
{
    if (__atomic_load_n(&event_loop->dim_opacity_retry_scheduled, __ATOMIC_ACQUIRE) ||
        !window_manager_dim_opacity_has_restore_state(wm)) return;

    uint64_t generation = event_loop_generation_snapshot(event_loop);
    if (!generation) return;
    uint64_t token = 0;
    if (!__atomic_compare_exchange_n(&event_loop->dim_opacity_retry_scheduled, &token, generation, false,
                                     __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    uint64_t now = socket_io_monotonic_ns();
    uint64_t remaining = wm->dim_opacity_retry_after > now ? wm->dim_opacity_retry_after - now : 0;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t) remaining), dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        event_loop_fire_dim_opacity_retry(generation);
    });
}

static void event_loop_finish_window_dimming(struct event_loop *event_loop, struct window_manager *wm,
                                             bool had_dims, bool refresh_dims)
{
    if ((had_dims && (refresh_dims || !window_manager_window_dimming_enabled(wm))) ||
        window_manager_dim_opacity_retry_due(wm)) {
        window_manager_refresh_window_dims(wm);
        ts_reset();
    }
    if (wm->dim_opacity_retry_after == WINDOW_DIM_OPACITY_CONTINUE) {
        event_loop_post(event_loop, WINDOW_DIM_OPACITY_RESUME, NULL, 0);
    } else if (wm->dim_opacity_retry_after) {
        event_loop_schedule_dim_opacity_retry(event_loop, wm);
    }
}

static bool event_loop_admit_producer(struct event_loop *event_loop);
static void event_loop_leave_producer(struct event_loop *event_loop);

static dispatch_source_t event_loop_subscription_timer;
static uint64_t event_loop_subscription_deadline;
static bool event_loop_subscription_timer_fired;

static void event_loop_service_subscriptions(void)
{
    if (!subscription_state_count && !event_loop_subscription_deadline) return;
    uint64_t deadline = subscription_state_service();
    bool fired = __atomic_exchange_n(&event_loop_subscription_timer_fired, false, __ATOMIC_ACQ_REL);
    if (deadline == event_loop_subscription_deadline && !fired) return;

    if (!event_loop_subscription_timer) {
        if (!deadline) return;
        dispatch_source_t timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0,
                                                         dispatch_get_global_queue(QOS_CLASS_UTILITY, 0));
        if (!timer) {
            subscription_close_state();
            return;
        }
        uint64_t generation = event_loop_generation_snapshot(&g_event_loop);
        dispatch_source_set_event_handler(timer, ^{
            // The timer only wakes the worker; it never touches inventory or sockets.
            if (!event_loop_admit_producer(&g_event_loop)) return;
            if (event_loop_generation_snapshot(&g_event_loop) == generation) {
                __atomic_store_n(&event_loop_subscription_timer_fired, true, __ATOMIC_RELEASE);
                sem_post(g_event_loop.semaphore);
            }
            event_loop_leave_producer(&g_event_loop);
        });
        event_loop_subscription_timer = timer;
        dispatch_resume(timer);
    }

    event_loop_subscription_deadline = deadline;
    uint64_t now = socket_io_monotonic_ns();
    int64_t delay = deadline > now ? (int64_t) (deadline - now) : 0;
    dispatch_time_t when = deadline ? dispatch_time(DISPATCH_TIME_NOW, delay) : DISPATCH_TIME_FOREVER;
    dispatch_source_set_timer(event_loop_subscription_timer, when, DISPATCH_TIME_FOREVER, NSEC_PER_MSEC);
}

static bool event_loop_event_affects_subscription_state(enum event_type type)
{
    switch (type) {
    case MOUSE_DOWN:
    case MOUSE_MOVED:
    case DROP_PREVIEW_TICK:
    case STRIP_PAN:
    case STRIP_PAN_CANCEL:
    case ACTIVE_WINDOW_HIGHLIGHT_REFRESH:
    case MANAGED_WINDOW_CORRECTION_HINT:
    case WINDOW_TITLE_CHANGED:
    case MENU_BAR_REFRESH:
    case HOTKEY_MODE_CHANGED:
    case WINDOW_DIM_OPACITY_RESUME:
        return false;
    default:
        // Includes mutations that don't produce a signal, e.g. IPC layout commands.
        return true;
    }
}

static void event_loop_stop_subscription_timer(void)
{
    if (!event_loop_subscription_timer) return;
    dispatch_source_cancel(event_loop_subscription_timer);
    dispatch_release(event_loop_subscription_timer);
    event_loop_subscription_timer = NULL;
    event_loop_subscription_deadline = 0;
    __atomic_store_n(&event_loop_subscription_timer_fired, false, __ATOMIC_RELEASE);
}

static void *event_loop_run(void *context)
{
    struct event event;
    struct event_loop_bootstrap *bootstrap = context;
    struct event_loop *event_loop = bootstrap->event_loop;
    event_loop_worker = event_loop;

    NSAutoreleasePool *bootstrap_pool = [[NSAutoreleasePool alloc] init];
    bool bootstrap_result = !bootstrap->callback || bootstrap->callback(bootstrap->context);
    [bootstrap_pool drain];

    pthread_mutex_lock(&bootstrap->mutex);
    bootstrap->result = bootstrap_result;
    bootstrap->completed = true;
    if (!bootstrap_result) __atomic_store_n(&event_loop->is_running, false, __ATOMIC_RELEASE);
    pthread_cond_signal(&bootstrap->cond);
    pthread_mutex_unlock(&bootstrap->mutex);

    while (__atomic_load_n(&event_loop->is_running, __ATOMIC_ACQUIRE)) {
        while (sem_wait(event_loop->semaphore) == -1 && errno == EINTR) {}
        if (!__atomic_load_n(&event_loop->is_running, __ATOMIC_ACQUIRE)) break;

        NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
        bool had_dims = window_manager_window_dimming_enabled(&g_window_manager);
        bool refresh_dims = false;
        for (;;) {
            while (event_queue_pop(&event_loop->queue, &event)) {
                profile_begin();

                event_loop_dispatch_event(event);
                if (window_manager_window_dimming_enabled(&g_window_manager)) {
                    had_dims = true;
                    refresh_dims |= event_loop_refresh_window_dim(&g_window_manager, event);
                }

                event_signal_flush();
                ts_reset();

                if (event_loop == &g_event_loop && subscription_state_count) {
                    if (event_loop_event_affects_subscription_state(event.type)) {
                        subscription_state_mark_dirty(socket_io_monotonic_ns());
                    }
                    event_loop_service_subscriptions();
                }
                profile_end_and_print();
            }
            bool topology_work = event_loop_consume_topology_resync(event_loop);
            bool correction_work = managed_window_correction_consume(event_loop);
            if (!topology_work && !correction_work) break;
            refresh_dims = true;
            event_signal_flush();
            ts_reset();
            if (event_loop == &g_event_loop && subscription_state_count) {
                subscription_state_mark_dirty(socket_io_monotonic_ns());
            }
        }
        if (event_loop == &g_event_loop) event_loop_service_subscriptions();
        event_loop_finish_window_dimming(event_loop, &g_window_manager, had_dims, refresh_dims);
        event_loop_execute_final_sync(event_loop);

        [pool drain];
    }

    event_loop_worker = NULL;
    return NULL;
}

static void event_loop_release_event_context(enum event_type type, void *context)
{
    if (type == WINDOW_FOCUS_FALLBACK) {
        __atomic_store_n(&window_focus_fallback_reserved, 0, __ATOMIC_RELEASE);
        return;
    }
    if (type == CONFIGURATION_RECONCILE) {
        declarative_configuration_reconcile_cancel((uint64_t) (uintptr_t) context);
        return;
    }
    if (!context) return;

    switch (type) {
    case APPLICATION_FRONT_SWITCHED: {
        free(context);
    } break;
    case MISSION_CONTROL_SHOW_ALL_WINDOWS:
    case MISSION_CONTROL_SHOW_FRONT_WINDOWS:
    case MISSION_CONTROL_SHOW_DESKTOP:
    case MISSION_CONTROL_EXIT: {
        mission_control_event_context_destroy(context);
    } break;
    case MISSION_CONTROL_CHECK_FOR_EXIT: {
        mission_control_poll_context_destroy(context);
    } break;
    case WINDOW_CREATED:
    case MOUSE_DOWN:
    case MOUSE_UP:
    case MOUSE_DRAGGED:
    case MOUSE_MOVED: {
        CFRelease(context);
    } break;
    case MANAGED_WINDOW_CORRECTION_HINT: {
        managed_window_correction_hint_context_destroy(context);
    } break;
    case WINDOW_CREATED_RETRY: {
        window_manager_destroy_window_created_retry(context);
    } break;
    case WINDOW_RECONCILE: {
        window_reconcile_context_destroy(context);
    } break;
    case MENU_BAR_ACTION: {
        menu_bar_manager_release_action(context);
    } break;
    case HOTKEY_ACTION: {
        hotkey_action_job_destroy(context);
    } break;
    case HOTKEY_MODE_CHANGED: {
        free(context);
    } break;
    case EVENT_LOOP_SYNC: {
        event_loop_sync_complete(context, false);
    } break;
    default: {
    } break;
    }
}

static bool event_loop_rejected_event_is_fatal(enum event_type type)
{
    switch (type) {
    case APPLICATION_TERMINATED:
    case WINDOW_DESTROYED:
    case SLS_WINDOW_DESTROYED:
    case SLS_SPACE_DESTROYED:
    case DISPLAY_REMOVED: {
        return true;
    } break;
    default: {
        return false;
    } break;
    }
}

static void event_loop_discard_event(enum event_type type, void *context, int param1, bool rejected)
{
    if (rejected && event_loop_rejected_event_is_fatal(type)) {
        error("fatal error: event queue rejected destructive event %d\n", type);
    }

    switch (type) {
    case DAEMON_MESSAGE: {
        if (context) {
            daemon_io_reject(context);
        } else {
            /* Compatibility for events queued before the transport handoff. */
            daemon_message_admission_release(&g_daemon_message_admission);
            if (param1 >= 0) socket_close(param1);
        }
    } break;
    default: {
        event_loop_release_event_context(type, context);
    } break;
    }
}

#define EVENT_LOOP_ADMISSION_OPEN       (1u << 31)
#define EVENT_LOOP_ADMISSION_COUNT_MASK (~EVENT_LOOP_ADMISSION_OPEN)

#ifdef TESTS
static void (*event_loop_admit_producer_test_hook)(void);
static void (*event_loop_leave_producer_test_hook)(void);
static void (*event_loop_shutdown_admitted_test_hook)(struct event_loop *);
static void (*event_loop_shutdown_owner_test_hook)(bool);
#endif

static uint32_t event_loop_admission_count(uint32_t state)
{
    return state & EVENT_LOOP_ADMISSION_COUNT_MASK;
}

static bool event_loop_admission_is_open(uint32_t state)
{
    return (state & EVENT_LOOP_ADMISSION_OPEN) != 0;
}

static bool event_loop_admit_producer(struct event_loop *event_loop)
{
#ifdef TESTS
    if (event_loop_admit_producer_test_hook) event_loop_admit_producer_test_hook();
#endif

    if (!event_loop) return false;

    uint32_t state = __atomic_load_n(&event_loop->producer_admission, __ATOMIC_ACQUIRE);
    while (event_loop_admission_is_open(state)) {
        if (event_loop_admission_count(state) == EVENT_LOOP_ADMISSION_COUNT_MASK) return false;
        if (__atomic_compare_exchange_n(&event_loop->producer_admission, &state, state + 1, false,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return true;
    }

    return false;
}

static void event_loop_leave_producer(struct event_loop *event_loop)
{
    pthread_mutex_lock(&event_loop->producer_lock);
    uint32_t previous = __atomic_fetch_sub(&event_loop->producer_admission, 1, __ATOMIC_ACQ_REL);
    uint32_t current = previous - 1;
#ifdef TESTS
    if (event_loop_leave_producer_test_hook) event_loop_leave_producer_test_hook();
#endif
    if (!event_loop_admission_is_open(current)) pthread_cond_broadcast(&event_loop->producer_cond);
    pthread_mutex_unlock(&event_loop->producer_lock);
}

static void event_loop_wait_for_producer_count(struct event_loop *event_loop, uint32_t count)
{
    if (!event_loop->producer_sync_initialized) return;

    pthread_mutex_lock(&event_loop->producer_lock);
    while (event_loop_admission_count(__atomic_load_n(&event_loop->producer_admission, __ATOMIC_ACQUIRE)) > count) {
        pthread_cond_wait(&event_loop->producer_cond, &event_loop->producer_lock);
    }
    pthread_mutex_unlock(&event_loop->producer_lock);
}

static void event_loop_wait_for_producers_closed(struct event_loop *event_loop)
{
    event_loop_wait_for_producer_count(event_loop, 0);
}

static void event_loop_close_producer_admission(struct event_loop *event_loop)
{
    __atomic_fetch_and(&event_loop->producer_admission, EVENT_LOOP_ADMISSION_COUNT_MASK, __ATOMIC_ACQ_REL);
    event_loop_wait_for_producers_closed(event_loop);
}

static void event_loop_close_producer_admission_after_admitted_self(struct event_loop *event_loop)
{
    __atomic_fetch_and(&event_loop->producer_admission, EVENT_LOOP_ADMISSION_COUNT_MASK, __ATOMIC_ACQ_REL);
    event_loop_leave_producer(event_loop);
    event_loop_wait_for_producers_closed(event_loop);
}

static bool event_loop_enqueue(struct event_loop *event_loop, enum event_type type, void *context, int param1)
{
    struct event replaced;
    uint32_t capacity = 0;
    bool post_wake = false;
    struct event event = { .type = type, .param1 = param1, .context = context };
    bool merge = type == MOUSE_DRAGGED || type == MOUSE_MOVED || type == MENU_BAR_REFRESH ||
                 type == WINDOW_DIM_OPACITY_RESUME;
    enum event_queue_result result = event_queue_push(&event_loop->queue, event, merge, &replaced, &capacity, &post_wake);

    if (result == EVENT_QUEUE_MERGED) {
        event_loop_release_event_context(replaced.type, replaced.context);
    } else if (result == EVENT_QUEUE_GREW) {
        warn("%s: the event loop is falling behind, its queue now holds %u events\n", __FUNCTION__, capacity);
    } else if (result == EVENT_QUEUE_FULL) {
        warn("%s: could not grow the event queue, event %d dropped\n", __FUNCTION__, type);
        if (event_loop_event_requires_topology_resync(type)) event_loop_reserve_topology_resync(event_loop);
        event_loop_discard_event(type, context, param1, true);
        return false;
    }

    if (post_wake && event_loop->semaphore) sem_post(event_loop->semaphore);
    return true;
}

bool event_loop_try_post_generation(struct event_loop *event_loop, uint64_t generation,
                                    enum event_type type, void *context, int param1)
{
    if (!event_loop_admit_producer(event_loop)) {
        event_loop_discard_event(type, context, param1, true);
        return false;
    }
    if (__atomic_load_n(&event_loop->generation, __ATOMIC_ACQUIRE) != generation) {
        event_loop_discard_event(type, context, param1, true);
        event_loop_leave_producer(event_loop);
        return false;
    }
    bool result = event_loop_enqueue(event_loop, type, context, param1);
    event_loop_leave_producer(event_loop);
    return result;
}

bool event_loop_try_post(struct event_loop *event_loop, enum event_type type, void *context, int param1)
{
    if (!event_loop_admit_producer(event_loop)) {
        event_loop_discard_event(type, context, param1, true);
        return false;
    }

    bool result = event_loop_enqueue(event_loop, type, context, param1);
    event_loop_leave_producer(event_loop);
    return result;
}

void event_loop_post(struct event_loop *event_loop, enum event_type type, void *context, int param1)
{
    (void) event_loop_try_post(event_loop, type, context, param1);
}

#define APPLICATION_LAUNCH_RETRY_LIMIT 5

#ifdef TESTS
static void (*event_loop_test_application_retry_scheduler)(struct process *);
#endif

void event_loop_schedule_application_launch_retry(struct process *process)
{
    if (!process) return;
    if (!process_launch_retry_reserve(process, APPLICATION_LAUNCH_RETRY_LIMIT)) {
        debug("%s: exhausted application launch retry for pid %d; a later front/process event may restart recovery\n",
              __FUNCTION__, process->pid);
        return;
    }
#ifdef TESTS
    if (event_loop_test_application_retry_scheduler) {
        event_loop_test_application_retry_scheduler(process);
        return;
    }
#endif
    __block ProcessSerialNumber psn = process->psn;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 0.1f * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        struct process *current = process_manager_find_process(&g_process_manager, &psn);
        if (current && psn_equals(&current->psn, &psn)) event_loop_post_application_launched(current);
    });
}

bool event_loop_post_application_launched(struct process *process)
{
    if (!process) return false;
    if (event_loop_try_post(&g_event_loop, APPLICATION_LAUNCHED, process, 0)) return true;
    event_loop_schedule_application_launch_retry(process);
    return false;
}

#ifdef TESTS
static int (*event_loop_thread_create)(pthread_t *, const pthread_attr_t *, void *(*)(void *), void *) = pthread_create;
#else
#define event_loop_thread_create pthread_create
#endif

static void event_loop_cleanup(struct event_loop *event_loop)
{
    pthread_mutex_lock(&window_reconcile_lock);
    memset(window_reconcile_slots, 0, sizeof(window_reconcile_slots));
    pthread_mutex_unlock(&window_reconcile_lock);
    __atomic_store_n(&event_loop->managed_window_correction_pending, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&event_loop->managed_window_correction_hint_pending, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&event_loop->managed_window_correction_scheduled, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&event_loop->dim_opacity_retry_scheduled, 0, __ATOMIC_RELEASE);
    event_loop_close_producer_admission(event_loop);

    if (event_loop->queue.events) {
        struct event event;
        while (event_queue_pop(&event_loop->queue, &event)) {
            event_loop_discard_event(event.type, event.context, event.param1, false);
        }
        event_queue_destroy(&event_loop->queue);
    }
    if (event_loop->semaphore) sem_close(event_loop->semaphore);
    event_loop->semaphore = NULL;
    if (event_loop->producer_sync_initialized) {
        pthread_cond_destroy(&event_loop->producer_cond);
        pthread_mutex_destroy(&event_loop->producer_lock);
    }
    memset(&event_loop->thread, 0, sizeof(event_loop->thread));
    event_loop->final_sync_pending = false;
    event_loop->final_sync_completed = false;
    event_loop->final_sync_result = false;
    event_loop->final_sync_callback = NULL;
    event_loop->final_sync_context = NULL;
    event_loop->producer_sync_initialized = false;
    __atomic_store_n(&event_loop->producer_admission, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&event_loop->shutdown_owner, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&event_loop->topology_resync_pending, 0, __ATOMIC_RELEASE);
    event_loop_cancel_topology_retry(event_loop);
}

static volatile uint64_t event_loop_generation_counter;

bool event_loop_begin_bootstrap(struct event_loop *event_loop, event_loop_bootstrap_callback callback, void *context)
{
    /* Cleanup leaves producer admission closed; publish the new generation
     * atomically so generation-bound transports can safely reject stale work
     * while this lifetime is being initialized. */
    __atomic_store_n(&event_loop->producer_admission, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&event_loop->shutdown_owner, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&event_loop->is_running, false, __ATOMIC_RELEASE);
    __atomic_store_n(&event_loop->dim_opacity_retry_scheduled, 0, __ATOMIC_RELEASE);
    event_loop->producer_sync_initialized = false;
    event_loop->semaphore = NULL;
    event_loop->queue = (struct event_queue) {0};
    memset(&event_loop->thread, 0, sizeof(event_loop->thread));
    uint64_t generation = __atomic_add_fetch(&event_loop_generation_counter, 1, __ATOMIC_RELAXED);
    if (!generation) generation = __atomic_add_fetch(&event_loop_generation_counter, 1, __ATOMIC_RELAXED);
    __atomic_store_n(&event_loop->generation, generation, __ATOMIC_RELEASE);
    if (!event_queue_init(&event_loop->queue, EVENT_QUEUE_CAPACITY)) return false;

    event_loop->semaphore = sem_open("yabai_event_loop_semaphore", O_CREAT, 0600, 0);
    sem_unlink("yabai_event_loop_semaphore");
    if (event_loop->semaphore == SEM_FAILED) {
        event_loop->semaphore = NULL;
        event_queue_destroy(&event_loop->queue);
        return false;
    }

    if (pthread_mutex_init(&event_loop->producer_lock, NULL) != 0) {
        event_loop_cleanup(event_loop);
        return false;
    }
    if (pthread_cond_init(&event_loop->producer_cond, NULL) != 0) {
        pthread_mutex_destroy(&event_loop->producer_lock);
        event_loop_cleanup(event_loop);
        return false;
    }
    event_loop->producer_sync_initialized = true;
    __atomic_store_n(&event_loop->producer_admission, EVENT_LOOP_ADMISSION_OPEN, __ATOMIC_RELEASE);

    struct event_loop_bootstrap bootstrap = {
        .event_loop = event_loop,
        .callback = callback,
        .context = context,
        .mutex = PTHREAD_MUTEX_INITIALIZER,
        .cond = PTHREAD_COND_INITIALIZER
    };

    __atomic_store_n(&event_loop->is_running, true, __ATOMIC_RELEASE);
    if (event_loop_thread_create(&event_loop->thread, NULL, &event_loop_run, &bootstrap) != 0) {
        __atomic_store_n(&event_loop->is_running, false, __ATOMIC_RELEASE);
        event_loop_close_producer_admission(event_loop);
        pthread_cond_destroy(&bootstrap.cond);
        pthread_mutex_destroy(&bootstrap.mutex);
        event_loop_cleanup(event_loop);
        return false;
    }

    pthread_mutex_lock(&bootstrap.mutex);
    while (!bootstrap.completed) pthread_cond_wait(&bootstrap.cond, &bootstrap.mutex);
    bool result = bootstrap.result;
    pthread_mutex_unlock(&bootstrap.mutex);
    pthread_cond_destroy(&bootstrap.cond);
    pthread_mutex_destroy(&bootstrap.mutex);

    if (!result) {
        event_loop_close_producer_admission(event_loop);
        pthread_join(event_loop->thread, NULL);
        event_loop_cleanup(event_loop);
    } else if (event_loop == &g_event_loop) {
        mission_control_admission_open(generation);
        if (event_loop_admit_producer(event_loop)) {
            __atomic_store_n(&event_loop->managed_window_correction_pending, 1, __ATOMIC_RELEASE);
            __atomic_store_n(&event_loop->managed_window_correction_hint_pending, 1, __ATOMIC_RELEASE);
            if (event_loop->semaphore) sem_post(event_loop->semaphore);
            event_loop_leave_producer(event_loop);
        }
    }
    return result;
}

bool event_loop_begin(struct event_loop *event_loop)
{
    return event_loop_begin_bootstrap(event_loop, NULL, NULL);
}

bool event_loop_is_worker_thread(struct event_loop *event_loop)
{
    return event_loop && event_loop_worker == event_loop;
}

uint64_t event_loop_generation_snapshot(struct event_loop *event_loop)
{
    return event_loop ? __atomic_load_n(&event_loop->generation, __ATOMIC_ACQUIRE) : 0;
}

bool event_loop_perform_sync(struct event_loop *event_loop, event_loop_sync_callback callback, void *context)
{
    struct event_loop_sync sync = {
        .callback = callback,
        .context = context,
        .mutex = PTHREAD_MUTEX_INITIALIZER,
        .cond = PTHREAD_COND_INITIALIZER
    };

    if (!event_loop_admit_producer(event_loop)) {
        pthread_cond_destroy(&sync.cond);
        pthread_mutex_destroy(&sync.mutex);
        return false;
    }

    if (event_loop_is_worker_thread(event_loop)) {
        event_loop_leave_producer(event_loop);
        pthread_cond_destroy(&sync.cond);
        pthread_mutex_destroy(&sync.mutex);
        return false;
    }

    (void) event_loop_enqueue(event_loop, EVENT_LOOP_SYNC, &sync, 0);
    event_loop_leave_producer(event_loop);

    pthread_mutex_lock(&sync.mutex);
    while (!sync.completed) pthread_cond_wait(&sync.cond, &sync.mutex);
    bool result = sync.result;
    pthread_mutex_unlock(&sync.mutex);

    pthread_cond_destroy(&sync.cond);
    pthread_mutex_destroy(&sync.mutex);
    return result;
}

static bool event_loop_cancel_native_resize(void *context)
{
    (void) context;
    strip_pan_cancel(strip_pan_can_flush());
    native_resize_abort(&g_mouse_state, true);
    return true;
}

static bool event_loop_close_with_final_sync(struct event_loop *event_loop,
                                             bool (*callback)(void *), void *context)
{
    __atomic_fetch_and(&event_loop->producer_admission, EVENT_LOOP_ADMISSION_COUNT_MASK, __ATOMIC_ACQ_REL);
    event_loop_wait_for_producer_count(event_loop, 1);

    pthread_mutex_lock(&event_loop->producer_lock);
    event_loop->final_sync_callback = callback;
    event_loop->final_sync_context = context;
    event_loop->final_sync_result = false;
    event_loop->final_sync_completed = false;
    event_loop->final_sync_pending = true;
    pthread_mutex_unlock(&event_loop->producer_lock);

    event_loop_leave_producer(event_loop);
    event_loop_wait_for_producers_closed(event_loop);
    sem_post(event_loop->semaphore);

    pthread_mutex_lock(&event_loop->producer_lock);
    while (!event_loop->final_sync_completed) {
        pthread_cond_wait(&event_loop->producer_cond, &event_loop->producer_lock);
    }
    bool result = event_loop->final_sync_result;
    event_loop->final_sync_callback = NULL;
    event_loop->final_sync_context = NULL;
    pthread_mutex_unlock(&event_loop->producer_lock);
    return result;
}

void event_loop_end(struct event_loop *event_loop)
{
    if (!event_loop_admit_producer(event_loop)) return;
    if (event_loop_is_worker_thread(event_loop)) {
        event_loop_leave_producer(event_loop);
        warn("%s: ignoring event-loop shutdown requested from the event-loop thread\n", __FUNCTION__);
        return;
    }
#ifdef TESTS
    if (event_loop_shutdown_admitted_test_hook) event_loop_shutdown_admitted_test_hook(event_loop);
#endif

    uint32_t expected_owner = 0;
    if (!__atomic_compare_exchange_n(&event_loop->shutdown_owner, &expected_owner, 1, false,
                                     __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
#ifdef TESTS
        if (event_loop_shutdown_owner_test_hook) event_loop_shutdown_owner_test_hook(false);
#endif
        event_loop_leave_producer(event_loop);
        return;
    }
#ifdef TESTS
    if (event_loop_shutdown_owner_test_hook) event_loop_shutdown_owner_test_hook(true);
#endif

    if (event_loop == &g_event_loop) {
        declarative_configuration_reconcile_shutdown();
        mission_control_shutdown();
    }
    bool running = __atomic_load_n(&event_loop->is_running, __ATOMIC_ACQUIRE);
    if (event_loop == &g_event_loop && running) {
        (void) event_loop_close_with_final_sync(event_loop, event_loop_cancel_native_resize, NULL);
    } else {
        event_loop_close_producer_admission_after_admitted_self(event_loop);
    }
    __atomic_store_n(&event_loop->is_running, false, __ATOMIC_RELEASE);
    sem_post(event_loop->semaphore);
    pthread_join(event_loop->thread, NULL);
    if (event_loop == &g_event_loop) {
        event_loop_stop_subscription_timer();
        subscription_close_all();
        mission_control_session_reset();
        g_mission_control_mode = MISSION_CONTROL_MODE_INACTIVE;
    }
    event_loop_cleanup(event_loop);
}
