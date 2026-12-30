#ifndef MOUSE_H
#define MOUSE_H

#define MOUSE_EVENT_MASK_FFM (1 << kCGEventScrollWheel) | (1 << kCGEventMouseMoved) | \
                             (1 << kCGEventLeftMouseDown) | \
                             (1 << kCGEventLeftMouseUp) | \
                             (1 << kCGEventLeftMouseDragged) | \
                             (1 << kCGEventRightMouseDown) | \
                             (1 << kCGEventRightMouseUp) | \
                             (1 << kCGEventRightMouseDragged) | \
                             (1 << /* kCGSEventGesture */ 29) | \
                             (1 << /* kCGSEventDockControl */ 30)

#define MOUSE_EVENT_MASK     (1 << kCGEventScrollWheel) | (1 << kCGEventLeftMouseDown) | \
                             (1 << kCGEventLeftMouseUp) | \
                             (1 << kCGEventLeftMouseDragged) | \
                             (1 << kCGEventRightMouseDown) | \
                             (1 << kCGEventRightMouseUp) | \
                             (1 << kCGEventRightMouseDragged) | \
                             (1 << /* kCGSEventGesture */ 29) | \
                             (1 << /* kCGSEventDockControl */ 30)

#define MOUSE_HANDLER(name) CGEventRef name(CGEventTapProxy proxy, CGEventType type, CGEventRef event, void *context)
#define MOUSE_BUTTON_NONE   -1

enum mouse_drop_action
{
    MOUSE_DROP_ACTION_NONE,
    MOUSE_DROP_ACTION_STACK,
    MOUSE_DROP_ACTION_SWAP,
    MOUSE_DROP_ACTION_WARP_TOP,
    MOUSE_DROP_ACTION_WARP_RIGHT,
    MOUSE_DROP_ACTION_WARP_BOTTOM,
    MOUSE_DROP_ACTION_WARP_LEFT
};

// Snapshots contain no pointers into the live layout and can survive animation ticks.
#define DROP_PREVIEW_TILES 64
struct drop_outline {
    uint32_t id;
    CGRect frame;
};
struct drop_projection {
    enum mouse_drop_action action;
    CGRect destination;
    struct drop_outline affected[DROP_PREVIEW_TILES];
    int count;
};

static bool drop_project(struct view *src, struct view *dst, struct window *drag, uint32_t target,
                         enum mouse_drop_action action, struct drop_projection *out);

static void drop_overlay_clear(void);
static void drop_overlay_invalidate(struct view *view);
static void drop_overlay_tick(uint32_t generation);
static bool drop_overlay_show(struct view *src, struct view *dst,
                              const struct drop_projection *plan);

enum mouse_mod
{
    MOUSE_MOD_NONE  = 0x01,
    MOUSE_MOD_ALT   = 0x02,
    MOUSE_MOD_SHIFT = 0x04,
    MOUSE_MOD_CMD   = 0x08,
    MOUSE_MOD_CTRL  = 0x10,
    MOUSE_MOD_FN    = 0x20
};

enum mouse_mode
{
    MOUSE_MODE_NONE,
    MOUSE_MODE_MOVE,
    MOUSE_MODE_RESIZE,
    MOUSE_MODE_SWAP,
    MOUSE_MODE_STACK
};

struct mouse_window_info
{
    float dx, dy, dw, dh;
    bool changed_x, changed_y;
    bool changed_w, changed_h;
    bool changed_position;
    bool changed_size;
};

struct mouse_click_state
{
    bool consume;
    bool drag_detected;
    CGEventRef down_event;
};

struct native_move_state
{
    CGRect initial_frame;
    bool tile_drop;
    uint32_t window_id;
    int64_t button;
    bool dragging;
    bool claimed;
};

struct native_resize_state
{
    uint32_t window_id;
    uint32_t generation;
    CGPoint down_location;
    CGPoint observed_origin;
    CGSize observed_size;
    CGRect initial_frame;
    CGRect latest_frame;
    uint8_t edges;
    bool released;
    bool claimed;
    bool provisional;
    bool pending_size;
    bool saw_resize;
    bool highlight_suppressed;
};

struct mouse_state
{
    CFMachPortRef handle;
    CFRunLoopSourceRef runloop_source;
    CFRunLoopRef runloop;
    pthread_t thread;
    bool thread_started;
    void *handler_context;
    CFRunLoopTimerRef retry_timer;
    uint32_t requested_mask;
    struct mouse_click_state left_click;
    struct mouse_click_state right_click;
    enum mouse_mode action1;
    enum mouse_mode action2;
    uint8_t modifier;
    enum mouse_mode drop_action;
    bool native_edge_resize;
    bool bsp_live_resize;
    struct native_move_state native_move;
    struct native_resize_state native_resize;
    enum mouse_mode current_action;
    int64_t active_button;
    bool dragged;
    CGPoint down_location;
    CGPoint drag_location;
    CGPoint resize_requested_location;
    uint64_t resize_requested_time;
    struct window *window;
    CGRect window_frame;
    CGRect resize_requested_frame;
    uint32_t ffm_window_id;
    uint8_t direction;
    bool bsp_live_resize_active;
    bool bsp_live_resize_applied;
    struct window_node *feedback_node;
    int feedback_direction;
    uint32_t preview_target;
    enum mouse_drop_action preview_action;
    // Per-drag cache of the display containing the dragged window origin and its
    // constrained top edge; display and Dock geometry are WindowServer and Dock
    // round trips that do not change while a single drag is in progress.
    bool drag_clamp_valid;
    uint32_t drag_clamp_did;
    CGRect drag_clamp_display_frame;
    CGFloat drag_clamp_min_y;
};

static char *mouse_mod_str[] =
{
    [MOUSE_MOD_NONE]  = "none",
    [MOUSE_MOD_ALT]   = "alt",
    [MOUSE_MOD_SHIFT] = "shift",
    [MOUSE_MOD_CMD]   = "cmd",
    [MOUSE_MOD_CTRL]  = "ctrl",
    [MOUSE_MOD_FN]    = "fn",
};

static char *mouse_mode_str[] =
{
    [MOUSE_MODE_NONE]   = "none",
    [MOUSE_MODE_MOVE]   = "move",
    [MOUSE_MODE_RESIZE] = "resize",
    [MOUSE_MODE_SWAP]   = "swap",
    [MOUSE_MODE_STACK]  = "stack"
};

void mouse_window_info_populate_frame(struct mouse_state *ms, CGRect frame, struct mouse_window_info *info);
static inline uint8_t mouse_mod_from_cgflags(CGEventFlags cgflags);
enum mouse_drop_action mouse_determine_drop_action(struct mouse_state *ms, struct window_node *src_node, struct window *dst_window, CGPoint point);
void mouse_drop_action_stack(struct window_manager *wm, struct view *src_view, struct window *src_window, struct view *dst_view, struct window *dst_window);
bool mouse_drop_action_swap(struct window_manager *wm, struct view *src_view, struct window_node *src_node, struct window *src_window, struct view *dst_view, struct window_node *dst_node, struct window *dst_window);
void mouse_drop_action_warp(struct window_manager *wm, struct view *src_view, struct window_node *src_node, struct window *src_window, struct view *dst_view, struct window_node *dst_node, struct window *dst_window, enum window_node_split split, enum window_node_child child);
void mouse_drop_no_target(struct space_manager *sm, struct window_manager *wm, struct view *src_view, struct view *dst_view, struct window *window, struct window_node *node);
void mouse_drop_try_adjust_bsp_grid(struct window_manager *wm, struct view *view, struct window *window, struct mouse_window_info *info);

enum mouse_mode mouse_action_for_event(CGEventType type, CGEventFlags flags, uint8_t modifier, enum mouse_mode action1, enum mouse_mode action2);
void mouse_state_init(struct mouse_state *mouse_state);
void mouse_state_set_modifier(struct mouse_state *mouse_state, uint8_t modifier);
void mouse_state_set_action1(struct mouse_state *mouse_state, enum mouse_mode action);
void mouse_state_set_action2(struct mouse_state *mouse_state, enum mouse_mode action);
bool mouse_handler_begin(struct mouse_state *mouse_state, uint32_t mask);
// Called on the main thread before the mouse state goes away.
void mouse_handler_end(struct mouse_state *mouse_state);

#endif
