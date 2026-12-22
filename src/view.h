#ifndef VIEW_H
#define VIEW_H

#include <math.h>

#include "declarative_space_identity.h"
#include "window_corner_geometry.h"

#define AX_ABS(a, b) (((a) - (b) < 0) ? (((a) - (b)) * -1) : ((a) - (b)))
#define AX_DIFF(a, b) (AX_ABS(a, b) >= 1.5f)

#define SPACE_PROPERTY_LIST \
    SPACE_PROPERTY_ENTRY("id",                   SPACE_PROPERTY_ID,            0x001) \
    SPACE_PROPERTY_ENTRY("uuid",                 SPACE_PROPERTY_UUID,          0x002) \
    SPACE_PROPERTY_ENTRY("index",                SPACE_PROPERTY_INDEX,         0x004) \
    SPACE_PROPERTY_ENTRY("label",                SPACE_PROPERTY_LABEL,         0x008) \
    SPACE_PROPERTY_ENTRY("type",                 SPACE_PROPERTY_TYPE,          0x010) \
    SPACE_PROPERTY_ENTRY("display",              SPACE_PROPERTY_DISPLAY,       0x020) \
    SPACE_PROPERTY_ENTRY("windows",              SPACE_PROPERTY_WINDOWS,       0x040) \
    SPACE_PROPERTY_ENTRY("first-window",         SPACE_PROPERTY_FIRST_WINDOW,  0x080) \
    SPACE_PROPERTY_ENTRY("last-window",          SPACE_PROPERTY_LAST_WINDOW,   0x100) \
    SPACE_PROPERTY_ENTRY("has-focus",            SPACE_PROPERTY_HAS_FOCUS,     0x200) \
    SPACE_PROPERTY_ENTRY("is-visible",           SPACE_PROPERTY_IS_VISIBLE,    0x400) \
    SPACE_PROPERTY_ENTRY("is-native-fullscreen", SPACE_PROPERTY_IS_FULLSCREEN, 0x800)

enum space_property
{
#define SPACE_PROPERTY_ENTRY(n, p, v) p = v,
    SPACE_PROPERTY_LIST
#undef SPACE_PROPERTY_ENTRY
};

static uint64_t space_property_val[] =
{
#define SPACE_PROPERTY_ENTRY(n, p, v) p,
    SPACE_PROPERTY_LIST
#undef SPACE_PROPERTY_ENTRY
};

static char *space_property_str[] =
{
#define SPACE_PROPERTY_ENTRY(n, p, v) n,
    SPACE_PROPERTY_LIST
#undef SPACE_PROPERTY_ENTRY
};

struct area
{
    float x;
    float y;
    float w;
    float h;
};

struct window;
struct space_manager;
struct window_manager;
struct window_capture
{
    struct window *window;
    float x, y, w, h;
};

struct window_proxy
{
    uint32_t id;
    CGContextRef context;
    float tx, ty, tw, th;
    CGRect frame;
    int level;
    int sub_level;
    struct window_corner_geometry corner_geometry;
    CGImageRef image;
};

struct window_animation
{
    struct window *window;
    uint32_t wid;
    float x, y, w, h;
    int cid;
    struct window_proxy proxy;
    volatile bool skip;
};

struct window_animation_context
{
    int animation_connection;
    int animation_easing;
    float animation_duration;
    struct animation_clock *clock;
    struct window_animation *animation_list;
    int animation_count;
    volatile bool completion_claimed;
    bool proxies_may_be_installed;
    uint8_t teardown_attempts;
};

struct balance_node
{
    int y_count;
    int x_count;
};

enum window_insertion_point
{
    INSERT_FOCUSED,
    INSERT_FIRST,
    INSERT_LAST
};

static const char *window_insertion_point_str[] =
{
    "focused",
    "first",
    "last"
};

enum window_node_child
{
    CHILD_NONE,
    CHILD_SECOND,
    CHILD_FIRST,
};

static const char *window_node_child_str[] =
{
    "none",
    "second_child",
    "first_child"
};

enum window_node_split
{
    SPLIT_NONE,
    SPLIT_Y,
    SPLIT_X,
    SPLIT_AUTO
};

static const char *window_node_split_str[] =
{
    "none",
    "vertical",
    "horizontal",
    "auto"
};

static inline void area_split_pair(enum window_node_split split, int gap, float ratio,
                                   const struct area *parent_area,
                                   struct area *left_area, struct area *right_area)
{
    *left_area = *parent_area;
    *right_area = *parent_area;

    float parent_extent = fmaxf(0.0f, split == SPLIT_Y ? parent_area->w : parent_area->h);
    float effective_gap = gap > 0 ? fminf((float) gap, parent_extent) : (float) gap;
    float available_extent = fmaxf(0.0f, parent_extent - effective_gap);
    float left_extent = available_extent * ratio;
    float right_extent = available_extent * (1.0f - ratio);
    float right_offset = truncf(left_extent + 0.5f) + effective_gap;

    if (split == SPLIT_Y) {
        left_area->w = truncf(left_extent);
        right_area->w = truncf(right_extent);
        right_area->x += right_offset;
    } else {
        left_area->h = truncf(left_extent);
        right_area->h = truncf(right_extent);
        right_area->y += right_offset;
    }
}

static const char *auto_balance_str[] = {
    "off",
    "vertical",
    "horizontal",
    "on"
};

struct feedback_window
{
    uint32_t id;
    CGContextRef context;
};

#define NODE_MAX_WINDOW_COUNT 32
struct window_node
{
    struct area area;
    struct window_node *parent;
    struct window_node *left;
    struct window_node *right;
    struct window_node *zoom;
    uint32_t window_list[NODE_MAX_WINDOW_COUNT];
    uint32_t window_order[NODE_MAX_WINDOW_COUNT];
    int window_count;
    float ratio;
    enum window_node_split split;
    enum window_node_child child;
    int insert_dir;
    struct feedback_window feedback_window;
    struct area window_area[NODE_MAX_WINDOW_COUNT];
    bool has_window_areas;
};

enum split_overflow
{
    SPLIT_OVERFLOW_SPLIT,
    SPLIT_OVERFLOW_STACK
};

static const char *split_overflow_str[] = { "split", "stack" };

enum view_type
{
    VIEW_DEFAULT,
    VIEW_BSP,
    VIEW_STACK,
    VIEW_FLOAT,
    VIEW_ACCORDION_HORIZONTAL,
    VIEW_ACCORDION_VERTICAL,
    VIEW_COLUMNS,
    VIEW_ROWS,
    VIEW_LAYOUT_COUNT
};

static const char *view_type_str[] =
{
    "default",
    "bsp",
    "stack",
    "float",
    "accordion_horizontal",
    "accordion_vertical",
    "columns",
    "rows"
};

static inline bool view_layout_is_valid(int layout)
{
    return layout >= VIEW_BSP && layout < VIEW_LAYOUT_COUNT;
}

struct view_track_weights
{
    uint32_t values[NODE_MAX_WINDOW_COUNT]; /* zero suffix: unspecified weights */
};

struct view_track_settings
{
    int limit;
    struct view_track_weights weights;
};

static inline double view_padding_sum(int first, int second)
{
    return (double) first + (double) second;
}

static inline bool view_layout_is_accordion(enum view_type layout)
{
    return layout == VIEW_ACCORDION_HORIZONTAL || layout == VIEW_ACCORDION_VERTICAL;
}

static inline bool view_layout_is_tracks(enum view_type layout)
{
    return layout == VIEW_COLUMNS || layout == VIEW_ROWS;
}

static inline bool view_layout_has_window_areas(enum view_type layout)
{
    return view_layout_is_accordion(layout) || view_layout_is_tracks(layout);
}

static inline bool view_layout_is_single_root(enum view_type layout)
{
    return layout == VIEW_STACK || view_layout_has_window_areas(layout);
}

enum view_flag
{
    VIEW_LAYOUT         = 0x001,
    VIEW_TOP_PADDING    = 0x002,
    VIEW_BOTTOM_PADDING = 0x004,
    VIEW_LEFT_PADDING   = 0x008,
    VIEW_RIGHT_PADDING  = 0x010,
    VIEW_WINDOW_GAP     = 0x020,
    VIEW_AUTO_BALANCE   = 0x040,
    VIEW_ENABLE_PADDING = 0x080,
    VIEW_ENABLE_GAP     = 0x100,
    VIEW_IS_VALID       = 0x200,
    VIEW_IS_DIRTY         = 0x400,
    VIEW_SPLIT_TYPE       = 0x800,
    VIEW_ACCORDION_PADDING = 0x1000,
    VIEW_SPLIT_RATIO       = 0x2000,
    VIEW_SINGLE_WINDOW_MAX_WIDTH = 0x4000,
    VIEW_SINGLE_WINDOW_WIDTH_RATIO = 0x8000,
    VIEW_SINGLE_WINDOW_MIN_WIDTH = 0x10000,
    VIEW_SINGLE_WINDOW_ZOOM = 0x20000,
    VIEW_BSP_GEOMETRY_PENDING = 0x40000,
};

struct view
{
    CFStringRef uuid;
    uint64_t sid;
    uint64_t fullscreen_slot_identity;
    struct declarative_space_identity declarative_identity;
    struct window_node *root;
    uint32_t insertion_point;
    enum view_type layout;
    enum window_node_split split_type;
    int top_padding;
    int bottom_padding;
    int left_padding;
    int right_padding;
    int window_gap;
    int accordion_padding;
    int single_window_max_width;
    int single_window_min_width;
    float single_window_width_ratio;
    float split_ratio;
    uint32_t auto_balance;
    uint64_t scaffold_fingerprint;
    uint32_t scaffold_primary[3];
    uint64_t flags;
    struct declarative_runtime_cell runtime_ownership[DECLARATIVE_RUNTIME_SPACE_FIELD_COUNT];
};

#define view_check_flag(v, x) ((v)->flags  &  (x))
#define view_clear_flag(v, x) ((v)->flags &= ~(x))
#define view_set_flag(v, x)   ((v)->flags |=  (x))

struct insert_feedback_geometry {
    CGFloat stroke_width;
    CGFloat corner_radius_x;
    CGFloat corner_radius_y;
    CGFloat fill_radius_x;
    CGFloat fill_radius_y;
    CGRect stroke_rect;
    CGRect fill_rect;
};
struct insert_feedback_geometry insert_feedback_geometry_make(CGRect frame, float configured_width, float configured_radius);
void insert_feedback_refresh_all(void);
#ifdef TESTS
void insert_feedback_refresh_all_with(void (*refresh)(struct window_node *));
#endif
void insert_feedback_show(struct window_node *node);
void insert_feedback_destroy(struct window_node *node);
void insert_feedback_rekey(struct window_node *node, uint32_t prev_window_id);

void window_node_flush(struct window_node *node);
void window_node_flush_direct(struct window_node *node);
void window_node_update(struct view *view, struct window_node *node);
bool window_node_contains_window(struct window_node *node, uint32_t window_id);
int window_node_index_of_window(struct window_node *node, uint32_t window_id);
bool window_node_make_window_order_head(struct window_node *node, uint32_t window_id);
void window_node_swap_window_list(struct window_node *a_node, struct window_node *b_node);
void window_node_swap_window_slots(struct window_node *node, uint32_t first, uint32_t second, bool swap_order);
struct window_node *window_node_find_first_leaf(struct window_node *root);
struct window_node *window_node_find_last_leaf(struct window_node *root);
struct window_node *window_node_find_prev_leaf(struct window_node *node);
struct window_node *window_node_find_next_leaf(struct window_node *node);
struct window_node *window_node_fence(struct window_node *node, int direction);
void window_node_capture_windows(struct window_node *node, struct window_capture **window_list);

struct window_node *view_find_window_node_in_direction(struct view *view, struct window_node *source, int direction);
struct window_node *view_find_window_node(struct view *view, uint32_t window_id);
bool view_stack_window_node(struct window_node *node, struct window *window);
struct view_bsp_fit_options
{
    struct area root_area; /* full padded area, before single-window width limits */
    CGSize minimum;
    enum window_node_split split_type;
    enum window_node_child placement;
    float split_ratio;
    uint32_t auto_balance;
    int gap;
    uint64_t now;
    const struct window *(*find_window)(void *context, uint32_t wid);
    void *context;
};
struct view_bsp_fit_choice
{
    struct window_node *leaf;
    enum window_node_split split; /* SPLIT_NONE when stacking or using the legacy insertion. */
    bool stack;
};
struct view_bsp_fit_choice view_bsp_fit_choose(struct window_node *root, struct window_node *preferred,
                                               const struct window *incoming, const struct view_bsp_fit_options *options);
struct area view_padded_area(CGRect bounds, int left, int right, int top, int bottom);
struct area view_layout_area(struct view *view, CGRect bounds);
enum view_type view_layout_for_name(const char *text, size_t length);
bool view_track_weights_parse(const char *text, size_t length, struct view_track_weights *out);
int view_track_count(const struct view *view);
int view_track_index(const struct view *view, uint32_t wid);
int view_track_stack_start(const struct view *view, int window_index);
uint32_t view_track_top_window(const struct view *view, int track);
struct window_node *view_add_window_node_automatically(struct view *view, struct window *window, uint32_t hint,
                                                       const struct space_manager *sm);
struct view_insertion_plan
{
    struct window_node *left;
    struct window_node *right;
    struct view_bsp_fit_choice fit;
    struct area fit_root_area;
    uint32_t insertion_point;
    bool fit_geometry_missing;
};
bool view_prepare_window_node_insertion(struct view *view, struct window *window, uint32_t insertion_point, struct view_insertion_plan *plan);
struct window_node *view_commit_window_node_insertion(struct view *view, struct window *window, uint32_t insertion_point, struct view_insertion_plan *plan);
bool view_prepare_automatic_window_node_insertion(struct view *view, struct window *window, uint32_t hint,
                                                  const struct space_manager *sm, struct view_insertion_plan *plan);
struct window_node *view_commit_automatic_window_node_insertion(struct view *view, struct window *window,
                                                                 struct view_insertion_plan *plan);
void view_abort_window_node_insertion(struct view_insertion_plan *plan);
struct window_node *view_add_window_node_with_insertion_point(struct view *view, struct window *window, uint32_t insertion_point);
struct window_node *view_remove_window_node(struct view *view, struct window *window);
struct window_node *view_remove_window_node_for_fullscreen(struct window_manager *wm, struct view *view, struct window *window);
// Returns the subtree to flush. A failed live Space check also disallows strict fallback.
struct window_node *view_restore_fullscreen_slot(struct space_manager *sm, struct window_manager *wm,
                                                 struct view *view, struct window *window, bool *space_unverified);
uint32_t *view_find_window_list(struct view *view, int *window_count);

struct view_serialization_context
{
    CFArrayRef managed_display_spaces;
    CFArrayRef ordered_display_uuids;
};

void view_serialize_with_context(FILE *rsp, struct view *view, uint64_t flags,
                                 const struct view_serialization_context *context);
void view_serialize(FILE *rsp, struct view *view, uint64_t flags);
bool view_is_invalid(struct view *view);
bool view_is_dirty(struct view *view);
bool view_space_is_visible(uint64_t sid);
/* Failed fit geometry must still be refreshed if the setting changes before retry. */
bool view_requires_bsp_fit_geometry(struct view *view);
// The subtree must cover all pending frame updates for the view.
void view_flush_node(struct view *view, struct window_node *node);
void view_flush(struct view *view);
void view_flush_direct(struct view *view);
void view_update(struct view *view);
bool view_single_window_width_is_active(struct view *view);
bool view_toggle_single_window_zoom(struct view *view);
void view_apply_single_window_width(struct view *view);
#ifdef TESTS
struct view_test_platform_ops
{
    bool (*space_is_visible)(uint64_t sid, void *context);
    void (*update_windows)(struct view *view, void *context);
    void (*flush_windows)(struct window_node *node, void *context);
    void *context;
    CFStringRef (*copy_space_uuid)(uint64_t sid, void *context);
    bool (*space_is_user)(uint64_t sid, void *context);
    void (*node_flush_observer)(struct window_node *node, void *context);
    bool (*feedback_show_observer)(struct window_node *node, void *context);
    bool (*feedback_destroy_observer)(struct window_node *node, void *context);
    struct area (*bsp_root_area)(struct view *view, void *context);
};
void view_test_set_platform_ops(const struct view_test_platform_ops *ops);
#endif
/* Returns a fully initialized owned view, or NULL. view_destroy releases owned
 * members; the caller then frees the view storage, matching legacy callers. */
struct view *view_create(uint64_t sid);
void view_destroy(struct view *view);
/* On failure, leaves node and all view/feedback state unchanged. */
bool window_node_split(struct view *view, struct window_node *node, struct window *window);
void view_clear(struct view *view);

#endif
