#ifndef LAYOUT_HISTORY_H
#define LAYOUT_HISTORY_H

/* History stores only logical layout values, never the view, node, AX, or
 * WindowServer objects used to render them. */
#define LAYOUT_HISTORY_NODE_LIMIT 127
#define LAYOUT_HISTORY_WINDOW_LIMIT 128
#define LAYOUT_HISTORY_UUID_CAPACITY 64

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
};

struct layout_history_image
{
    uint64_t sid;
    char uuid[LAYOUT_HISTORY_UUID_CAPACITY];
    enum view_type layout;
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
};

static void layout_history_begin(struct window_manager *wm, struct view *view,
                                 struct layout_history_image *before);
static void layout_history_record(struct window_manager *wm, struct view *view,
                                  const struct layout_history_image *before);
static void layout_history_clear_space(uint64_t sid);
static void layout_history_window_retired(uint32_t wid);
static enum layout_history_result layout_history_step(uint64_t sid, bool redo);
static enum declarative_apply_result layout_history_set_space_layout(uint64_t sid, enum view_type layout);
static enum window_op_error layout_history_resize_window(struct window *window, int direction, float dx, float dy);

#endif
