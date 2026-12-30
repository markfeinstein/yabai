#ifndef LAYOUT_HISTORY_H
#define LAYOUT_HISTORY_H

/* History stores only logical layout values, never the view, node, AX, or
 * WindowServer objects used to render them. */
#define LAYOUT_HISTORY_NODE_LIMIT 127
#define LAYOUT_HISTORY_WINDOW_LIMIT 128
#define LAYOUT_HISTORY_UUID_CAPACITY 64
#define LAYOUT_HISTORY_NAME_LIMIT 63

struct layout_history_node
{
    float ratio;
    uint16_t left, right; /* 1-based node indices, zero for no child */
    uint16_t first_window, window_count;
    uint16_t zoom_up;
    uint16_t insert_dir;
    enum window_node_split split;
    enum window_node_child child;
};

struct layout_history_window
{
    uint32_t wid;
    pid_t pid;
    uint32_t psn_high, psn_low;
    uint64_t ax_generation;
};

struct layout_history_image
{
    uint64_t sid;
    char uuid[LAYOUT_HISTORY_UUID_CAPACITY];
    enum view_type layout;
    struct strip_settings strip;
    bool explicit_layout;
    bool single_window_zoom;
    struct declarative_runtime_cell layout_ownership;
    uint32_t insertion_point;
    uint64_t scaffold_fingerprint;
    uint32_t scaffold_primary[3];
    uint16_t node_count, window_count;
    struct layout_history_node nodes[LAYOUT_HISTORY_NODE_LIMIT];
    uint32_t window_list[LAYOUT_HISTORY_WINDOW_LIMIT];
    uint32_t window_order[LAYOUT_HISTORY_WINDOW_LIMIT];
    struct layout_history_window inventory[LAYOUT_HISTORY_WINDOW_LIMIT]; /* sorted by wid */
};

enum layout_history_result
{
    LAYOUT_HISTORY_OK,
    LAYOUT_HISTORY_EMPTY,
    LAYOUT_HISTORY_STALE,
    LAYOUT_HISTORY_UNAVAILABLE,
    LAYOUT_HISTORY_RESOURCE,
    LAYOUT_HISTORY_INCOMPATIBLE,
    LAYOUT_HISTORY_LIMIT,
};

/* Final AX frame writes are synchronous even when proxy animation is enabled.
 * During this phase a stale element must not be replaced and flushed recursively. */
static _Thread_local struct view *layout_history_applying_frames;

static void layout_history_begin(struct window_manager *wm, struct view *view,
                                 struct layout_history_image *before);
static void layout_history_record(struct window_manager *wm, struct view *view,
                                  const struct layout_history_image *before);
static void layout_history_clear_space(uint64_t sid);
static void layout_history_window_retired(uint32_t wid);
static void layout_history_space_retired(uint64_t sid, CFStringRef known_uuid);
static bool layout_history_defer_retirement(struct view *view);
static void layout_history_confirm_retirements(const struct declarative_topology *topology);
static enum layout_history_result layout_history_step(uint64_t sid, bool redo);
static bool layout_history_name_is_valid(const char *name, size_t length);
static enum layout_history_result layout_history_take_snapshot(uint64_t sid, const char *name);
static enum layout_history_result layout_history_restore_snapshot(uint64_t sid, const char *name);
static enum declarative_apply_result layout_history_set_space_layout(uint64_t sid, enum view_type layout);
static enum window_op_error layout_history_resize_window(struct window *window, int direction, float dx, float dy);

#endif
