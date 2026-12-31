#include <inttypes.h>
#include "layout_decision.h"

extern int g_connection;
extern struct display_manager g_display_manager;
extern struct space_manager g_space_manager;
extern struct window_manager g_window_manager;
extern struct mouse_state g_mouse_state;

#ifdef TESTS
static struct view_test_platform_ops view_test_platform_ops;
static CGError (*insert_feedback_new_region)(CGRect *, CFTypeRef *) = CGSNewRegionWithRect;
static CFTypeRef (*insert_feedback_empty_region)(void) = CGRegionCreateEmptyRegion;
static CGError (*insert_feedback_new_window)(int, int, CFTypeRef, CFTypeRef, int, uint64_t *,
                                             float, float, int, uint32_t *, void *) =
    SLSNewWindowWithOpaqueShapeAndContext;
static CGContextRef (*insert_feedback_new_context)(int, uint32_t, CFDictionaryRef) = SLWindowContextCreate;
static bool (*insert_feedback_disable_shadow)(uint32_t) = sls_window_disable_shadow;
static int (*insert_feedback_window_level)(uint32_t) = window_level;
static int (*insert_feedback_window_sub_level)(uint32_t) = window_sub_level;
static CGError (*insert_feedback_set_resolution)(int, uint32_t, double) = SLSSetWindowResolution;
static CGError (*insert_feedback_set_opacity)(int, uint32_t, bool) = SLSSetWindowOpacity;
static CGError (*insert_feedback_set_level)(int, uint32_t, int) = SLSSetWindowLevel;
static CGError (*insert_feedback_set_sub_level)(int, uint32_t, int) = SLSSetWindowSubLevel;
static CGError (*insert_feedback_set_shape)(int, uint32_t, float, float, CFTypeRef) = SLSSetWindowShape;
static CGError (*insert_feedback_order_window)(int, uint32_t, int, uint32_t) = SLSOrderWindow;
static CGError (*insert_feedback_release_window)(int, uint32_t) = SLSReleaseWindow;
#else
#define insert_feedback_new_region CGSNewRegionWithRect
#define insert_feedback_empty_region CGRegionCreateEmptyRegion
#define insert_feedback_new_window SLSNewWindowWithOpaqueShapeAndContext
#define insert_feedback_new_context SLWindowContextCreate
#define insert_feedback_disable_shadow sls_window_disable_shadow
#define insert_feedback_window_level window_level
#define insert_feedback_window_sub_level window_sub_level
#define insert_feedback_set_resolution SLSSetWindowResolution
#define insert_feedback_set_opacity SLSSetWindowOpacity
#define insert_feedback_set_level SLSSetWindowLevel
#define insert_feedback_set_sub_level SLSSetWindowSubLevel
#define insert_feedback_set_shape SLSSetWindowShape
#define insert_feedback_order_window SLSOrderWindow
#define insert_feedback_release_window SLSReleaseWindow
#endif

struct insert_feedback_geometry insert_feedback_geometry_make(CGRect frame, float configured_width, float configured_radius)
{
    frame.size.width = fmax(0.0, frame.size.width);
    frame.size.height = fmax(0.0, frame.size.height);
    CGFloat minimum_dimension = fmin(frame.size.width, frame.size.height);
    CGFloat stroke_width = fmin((CGFloat) configured_width, 0.5 * minimum_dimension);
    CGFloat radius_inset = 0.5 * stroke_width;
    CGRect stroke_rect = CGRectInset(frame, radius_inset, radius_inset);
    CGRect fill_rect = CGRectInset(stroke_rect, radius_inset, radius_inset);
    CGFloat corner_radius_x = cgrect_clamp_x_radius(stroke_rect, configured_radius);
    CGFloat corner_radius_y = cgrect_clamp_y_radius(stroke_rect, configured_radius);
    return (struct insert_feedback_geometry) {
        .stroke_width = stroke_width,
        .corner_radius_x = corner_radius_x,
        .corner_radius_y = corner_radius_y,
        .fill_radius_x = cgrect_clamp_x_radius(fill_rect, fmax(0.0, corner_radius_x - radius_inset)),
        .fill_radius_y = cgrect_clamp_y_radius(fill_rect, fmax(0.0, corner_radius_y - radius_inset)),
        .stroke_rect = stroke_rect,
        .fill_rect = fill_rect
    };
}

#ifdef TESTS
void insert_feedback_refresh_all_with(void (*refresh)(struct window_node *))
#else
static void insert_feedback_refresh_all_with(void (*refresh)(struct window_node *))
#endif
{
    table_for (struct window_node *node, g_window_manager.insert_feedback, {
        refresh(node);
    });
}

static int insert_feedback_direction(struct window_node *node)
{
    return g_mouse_state.feedback_node == node && g_mouse_state.feedback_direction
        ? g_mouse_state.feedback_direction : node->insert_dir;
}

static void insert_feedback_refresh_node(struct window_node *node)
{
    int direction = insert_feedback_direction(node);
    if (node->feedback_window.id &&
        (direction == DIR_NORTH || direction == DIR_EAST ||
         direction == DIR_SOUTH || direction == DIR_WEST ||
         direction == STACK)) {
        insert_feedback_show(node);
    }
}

void insert_feedback_refresh_all(void)
{
    insert_feedback_refresh_all_with(insert_feedback_refresh_node);
}

static void insert_feedback_release_resources(struct window_node *node)
{
    if (node->feedback_window.id) {
        (void) insert_feedback_order_window(g_connection, node->feedback_window.id, 0, 0);
    }
    if (node->feedback_window.context) CGContextRelease(node->feedback_window.context);
    if (node->feedback_window.id) {
        (void) insert_feedback_release_window(g_connection, node->feedback_window.id);
    }
    memset(&node->feedback_window, 0, sizeof(node->feedback_window));
}

static void insert_feedback_abandon(struct window_node *node)
{
    if (g_mouse_state.feedback_node == node) g_mouse_state.feedback_node = NULL;
    insert_feedback_release_resources(node);
}

static bool insert_feedback_create(struct window_node *node, CFTypeRef frame_region, bool transient)
{
    uint64_t tags = (1ULL << 1) | (1ULL << 9);
    CFTypeRef empty_region = insert_feedback_empty_region();
    if (!empty_region) return false;

    CGError result = insert_feedback_new_window(g_connection, 2, frame_region, empty_region,
                                                13, &tags, 0, 0, 64,
                                                &node->feedback_window.id, NULL);
    CFRelease(empty_region);
    if (result != kCGErrorSuccess || !node->feedback_window.id) {
        node->feedback_window.id = 0;
        return false;
    }

    // Shadow suppression is cosmetic; keep insertion feedback usable if it fails.
    (void) insert_feedback_disable_shadow(node->feedback_window.id);
    if (insert_feedback_set_resolution(g_connection, node->feedback_window.id, 1.0f) != kCGErrorSuccess ||
        insert_feedback_set_opacity(g_connection, node->feedback_window.id, false) != kCGErrorSuccess ||
        insert_feedback_set_level(g_connection, node->feedback_window.id,
                                  transient ? CGWindowLevelForKey(kCGModalPanelWindowLevelKey)
                                            : insert_feedback_window_level(node->window_order[0])) != kCGErrorSuccess ||
        insert_feedback_set_sub_level(g_connection, node->feedback_window.id,
                                      transient ? 0 : insert_feedback_window_sub_level(node->window_order[0])) != kCGErrorSuccess) {
        insert_feedback_release_resources(node);
        return false;
    }

    node->feedback_window.context = insert_feedback_new_context(g_connection,
                                                                node->feedback_window.id, NULL);
    if (!node->feedback_window.context ||
        (!transient && insert_feedback_order_window(g_connection, node->feedback_window.id,
                                                    1, node->window_order[0]) != kCGErrorSuccess) ||
        (!transient && !table_try_add(&g_window_manager.insert_feedback, &node->window_order[0], node))) {
        insert_feedback_release_resources(node);
        return false;
    }

    return true;
}

void insert_feedback_show(struct window_node *node)
{
#ifdef TESTS
    if (view_test_platform_ops.feedback_show_observer &&
        view_test_platform_ops.feedback_show_observer(node, view_test_platform_ops.context)) return;
#endif
    int direction = insert_feedback_direction(node);
    if (direction != DIR_NORTH && direction != DIR_EAST &&
        direction != DIR_SOUTH && direction != DIR_WEST && direction != STACK) {
        insert_feedback_destroy(node);
        return;
    }

    CFTypeRef frame_region = NULL;
    CGRect frame = CGRectMake(node->area.x, node->area.y, node->area.w, node->area.h);
    if (insert_feedback_new_region(&frame, &frame_region) != kCGErrorSuccess || !frame_region) return;
    frame.origin.x = 0; frame.origin.y = 0;

    if (!node->feedback_window.id && !insert_feedback_create(node, frame_region, false)) {
        CFRelease(frame_region);
        return;
    }

    struct insert_feedback_geometry geometry = insert_feedback_geometry_make(frame,
                                                                              g_window_manager.insert_feedback_width,
                                                                              g_window_manager.insert_feedback_radius);
    CGFloat width = geometry.stroke_width;
    CGFloat clip_x = 0, clip_y = 0, clip_w = 0, clip_h = 0;
    CGFloat midx = CGRectGetMidX(frame);
    CGFloat midy = CGRectGetMidY(frame);

    switch (direction) {
    case DIR_NORTH: {
        clip_x = -0.5f * width;
        clip_y = midy - 0.5f * width;
        clip_w = width;
        clip_h = width;
    } break;
    case DIR_EAST: {
        clip_x = midx - 0.5f * width;
        clip_y = -0.5f * width;
        clip_w = width;
        clip_h = width;
    } break;
    case DIR_SOUTH: {
        clip_x = -0.5f * width;
        clip_y = -0.5f * width;
        clip_w = width;
        clip_h = -midy + width;
    } break;
    case DIR_WEST: {
        clip_x = -0.5f * width;
        clip_y = -0.5f * width;
        clip_w = -midx + width;
        clip_h = width;
    } break;
    case STACK: {
        clip_x = -0.5f * width;
        clip_y = -0.5f * width;
        clip_w = width;
        clip_h = width;
    } break;
    }

    CGRect rect = geometry.stroke_rect;
    CGRect fill = geometry.fill_rect;
    CGRect clip = { { rect.origin.x + clip_x, rect.origin.y + clip_y }, { rect.size.width + clip_w, rect.size.height + clip_h } };
    CGPathRef path = CGPathCreateWithRoundedRect(rect, geometry.corner_radius_x, geometry.corner_radius_y, NULL);
    CGPathRef fill_path = CGPathCreateWithRoundedRect(fill, geometry.fill_radius_x, geometry.fill_radius_y, NULL);
    if (!path || !fill_path ||
        insert_feedback_set_shape(g_connection, node->feedback_window.id, 0.0f, 0.0f,
                                  frame_region) != kCGErrorSuccess) {
        if (fill_path) CGPathRelease(fill_path);
        if (path) CGPathRelease(path);
        CFRelease(frame_region);
        insert_feedback_destroy(node);
        return;
    }

    CGContextSetLineWidth(node->feedback_window.context, width);
    CGContextSetRGBFillColor(node->feedback_window.context,
                             g_window_manager.insert_feedback_color.r,
                             g_window_manager.insert_feedback_color.g,
                             g_window_manager.insert_feedback_color.b,
                             g_window_manager.insert_feedback_color.a*0.25f);
    CGContextSetRGBStrokeColor(node->feedback_window.context,
                               g_window_manager.insert_feedback_color.r,
                               g_window_manager.insert_feedback_color.g,
                               g_window_manager.insert_feedback_color.b,
                               g_window_manager.insert_feedback_color.a);
    bool update_disabled = SLSDisableUpdate(g_connection) == kCGErrorSuccess;
    CGContextClearRect(node->feedback_window.context, frame);
    CGContextClipToRect(node->feedback_window.context, clip);
    CGContextAddPath(node->feedback_window.context, fill_path);
    CGContextFillPath(node->feedback_window.context);
    CGContextAddPath(node->feedback_window.context, path);
    CGContextStrokePath(node->feedback_window.context);
    CGContextResetClip(node->feedback_window.context);
    CGContextFlush(node->feedback_window.context);
    if (update_disabled) (void) SLSReenableUpdate(g_connection);
    CGPathRelease(fill_path);
    CGPathRelease(path);
    CFRelease(frame_region);
}

void insert_feedback_destroy(struct window_node *node)
{
    if (g_mouse_state.feedback_node == node) {
        g_mouse_state.feedback_node = NULL;
    }
#ifdef TESTS
    if (view_test_platform_ops.feedback_destroy_observer &&
        view_test_platform_ops.feedback_destroy_observer(node, view_test_platform_ops.context)) return;
#endif

    if (node->feedback_window.id) {
        table_remove(&g_window_manager.insert_feedback, &node->window_order[0]);
        insert_feedback_release_resources(node);
    }
}

void insert_feedback_rekey(struct window_node *node, uint32_t prev_window_id)
{
    if (node->feedback_window.id && prev_window_id != node->window_order[0]) {
        table_remove(&g_window_manager.insert_feedback, &prev_window_id);
        if (!table_try_add(&g_window_manager.insert_feedback, &node->window_order[0], node)) {
            insert_feedback_abandon(node);
        }
    }
}

static void insert_feedback_adopt(struct window_node *parent, struct window_node *child)
{
    bool had_feedback = child->feedback_window.id != 0;
    bool adopted = false;
    if (had_feedback) {
        table_remove(&g_window_manager.insert_feedback, &child->window_order[0]);
        parent->feedback_window = child->feedback_window;
        memset(&child->feedback_window, 0, sizeof(struct feedback_window));
        adopted = table_try_add(&g_window_manager.insert_feedback, &parent->window_order[0], parent);
        if (!adopted) insert_feedback_abandon(parent);
    }

    if (g_mouse_state.feedback_node == child) {
        g_mouse_state.feedback_node = !had_feedback || adopted ? parent : NULL;
    }
}

static inline struct area area_from_cgrect(CGRect rect)
{
    return (struct area) { rect.origin.x, rect.origin.y, rect.size.width, rect.size.height };
}

static inline CGPoint area_max_point(struct area area)
{
    return (CGPoint) { area.x + area.w - 1, area.y + area.h - 1 };
}

static inline enum window_node_child window_node_get_child(struct window_node *node)
{
    return node->child != CHILD_NONE ? node->child : g_space_manager.window_placement;
}

static inline enum window_node_split window_node_get_split(struct view *view, struct window_node *node)
{
    if (node->split != SPLIT_NONE) return node->split;

    if (view->split_type != SPLIT_NONE) {
        if (view->split_type != SPLIT_AUTO) {
            return view->split_type;
        }
    } else if (g_space_manager.split_type != SPLIT_AUTO) {
        return g_space_manager.split_type;
    }

    return node->area.w >= node->area.h ? SPLIT_Y : SPLIT_X;
}

static inline bool window_node_uses_auto_split(struct view *view, struct window_node *node)
{
    if (node->split != SPLIT_NONE) return false;
    if (view->split_type != SPLIT_NONE) return view->split_type == SPLIT_AUTO;
    return g_space_manager.split_type == SPLIT_AUTO;
}

static inline float window_node_get_ratio(struct view *view, struct window_node *node)
{
    return in_range_ii(node->ratio, 0.1f, 0.9f) ? node->ratio : view->split_ratio;
}

static inline int window_node_get_gap(struct view *view)
{
    return view_check_flag(view, VIEW_ENABLE_GAP) ? view->window_gap : 0;
}

static void area_make_pair(enum window_node_split split, int gap, float ratio, struct area *parent_area, struct area *left_area, struct area *right_area)
{
    area_split_pair(split, gap, ratio, parent_area, left_area, right_area);
}

static void area_make_pair_for_node(struct view *view, struct window_node *node)
{
    enum window_node_split split = window_node_get_split(view, node);
    float ratio = window_node_get_ratio(view, node);
    int gap     = window_node_get_gap(view);

    area_make_pair(split, gap, ratio, &node->area, &node->left->area, &node->right->area);
    layout_decision_capture_split(split, gap, ratio, &node->area, &node->left->area, &node->right->area);

    node->split = split;
    node->ratio = ratio;
}

static inline bool window_node_is_occupied(struct window_node *node)
{
    return node->window_count != 0;
}

static inline bool window_node_is_intermediate(struct window_node *node)
{
    return node->parent != NULL;
}

static inline bool window_node_is_leaf(const struct window_node *node)
{
    return node->left == NULL && node->right == NULL;
}

static bool view_has_single_managed_window(struct view *view)
{
    return view && view->layout != VIEW_FLOAT && view->root &&
           window_node_is_leaf(view->root) && view->root->window_count == 1;
}

static bool view_single_window_width_enabled(struct view *view)
{
    if (!view) return false;
    bool proportional = view->single_window_width_ratio > 0.0f &&
                        view->single_window_width_ratio < 1.0f &&
                        isfinite(view->single_window_width_ratio);
    return proportional || view->single_window_max_width > 0;
}

bool view_single_window_width_is_active(struct view *view)
{
    return view_has_single_managed_window(view) && view_single_window_width_enabled(view);
}

void view_apply_single_window_width(struct view *view)
{
    if (!view_single_window_width_is_active(view) || view_check_flag(view, VIEW_SINGLE_WINDOW_ZOOM)) return;

    struct area *area = &view->root->area;
    double available = area->w;
    if (!isfinite(available) || available <= 0.0) return;
    double ratio = view->single_window_width_ratio > 0.0f &&
                   view->single_window_width_ratio <= 1.0f &&
                   isfinite(view->single_window_width_ratio)
                 ? view->single_window_width_ratio : 1.0;
    double requested = available * ratio;
    if (view->single_window_max_width > 0) {
        requested = fmin(requested, (double) view->single_window_max_width);
    }
    if (view->single_window_min_width > 0) {
        requested = fmax(requested, (double) view->single_window_min_width);
    }
    requested = fmin(requested, available);
    if (available <= requested) return;

    double centered_x = (double) area->x + (available - requested) * 0.5;
    if (!isfinite(centered_x) || centered_x > FLT_MAX || centered_x < -FLT_MAX) return;
    area->x = (float) centered_x;
    area->w = (float) requested;
}

bool view_toggle_single_window_zoom(struct view *view)
{
    if (!view_single_window_width_is_active(view)) return false;
    if (view_check_flag(view, VIEW_SINGLE_WINDOW_ZOOM)) view_clear_flag(view, VIEW_SINGLE_WINDOW_ZOOM);
    else view_set_flag(view, VIEW_SINGLE_WINDOW_ZOOM);
    view_update(view);
    return true;
}

static bool view_reconcile_single_window_geometry(struct view *view, bool was_single)
{
    bool is_single = view_has_single_managed_window(view);
    if (was_single && !is_single) view_clear_flag(view, VIEW_SINGLE_WINDOW_ZOOM);
    if (!view_single_window_width_enabled(view)) return false;
    if (was_single == is_single) return false;
    view_update(view);
    return true;
}

static void view_restore_single_window_root_for_auto_split(struct view *view)
{
    if (!view_single_window_width_is_active(view) || view_check_flag(view, VIEW_SINGLE_WINDOW_ZOOM)) return;
    view_set_flag(view, VIEW_SINGLE_WINDOW_ZOOM);
    view_update(view);
    view_clear_flag(view, VIEW_SINGLE_WINDOW_ZOOM);
}

static inline bool window_node_is_left_child(struct window_node *node)
{
    return node->parent && node->parent->left == node;
}

static inline bool window_node_is_right_child(struct window_node *node)
{
    return node->parent && node->parent->right == node;
}

static void window_node_equalize(struct window_node *node, uint32_t axis_flag, float split_ratio)
{
    if (node->left)  window_node_equalize(node->left, axis_flag, split_ratio);
    if (node->right) window_node_equalize(node->right, axis_flag, split_ratio);

    if ((axis_flag & SPLIT_Y) && node->split == SPLIT_Y) {
        node->ratio = split_ratio;
    }

    if ((axis_flag & SPLIT_X) && node->split == SPLIT_X) {
        node->ratio = split_ratio;
    }
}

static inline struct balance_node balance_node_add(struct balance_node a, struct balance_node b)
{
    return (struct balance_node) { a.y_count + b.y_count, a.x_count + b.x_count, };
}

static struct balance_node window_node_balance(struct window_node *node, uint32_t axis_flag)
{
    if (window_node_is_leaf(node)) {
        return (struct balance_node) {
            node->parent ? node->parent->split == SPLIT_Y : 0,
            node->parent ? node->parent->split == SPLIT_X : 0
        };
    }

    struct balance_node left_leafs  = window_node_balance(node->left, axis_flag);
    struct balance_node right_leafs = window_node_balance(node->right, axis_flag);
    struct balance_node total_leafs = balance_node_add(left_leafs, right_leafs);

    if (axis_flag & SPLIT_Y) {
        if (node->split == SPLIT_Y) {
            node->ratio = (float) left_leafs.y_count / total_leafs.y_count;
            --total_leafs.y_count;
        }
    }

    if (axis_flag & SPLIT_X) {
        if (node->split == SPLIT_X) {
            node->ratio = (float) left_leafs.x_count / total_leafs.x_count;
            --total_leafs.x_count;
        }
    }

    if (node->parent) {
        total_leafs.y_count += node->parent->split == SPLIT_Y;
        total_leafs.x_count += node->parent->split == SPLIT_X;
    }

    return total_leafs;
}

static bool window_node_split_prepared(struct view *view, struct window_node *node, struct window *window,
                                       struct window_node *left, struct window_node *right)
{
    if (!view || !node || !window || !left || !right) return false;

    struct window_node *zoom = !g_space_manager.window_zoom_persist
                             ? NULL
                             : !node->zoom
                             ? NULL
                             : node->zoom == node->parent
                             ? node
                             : view->root;

    if (window_node_get_child(node) == CHILD_SECOND) {
        memcpy(left->window_list, node->window_list, sizeof(uint32_t) * node->window_count);
        memcpy(left->window_order, node->window_order, sizeof(uint32_t) * node->window_count);
        left->window_count = node->window_count;
        left->zoom = zoom;

        right->window_list[0] = window->id;
        right->window_order[0] = window->id;
        right->window_count = 1;
    } else {
        memcpy(right->window_list, node->window_list, sizeof(uint32_t) * node->window_count);
        memcpy(right->window_order, node->window_order, sizeof(uint32_t) * node->window_count);
        right->window_count = node->window_count;
        right->zoom = zoom;

        left->window_list[0] = window->id;
        left->window_order[0] = window->id;
        left->window_count = 1;
    }

    left->parent  = node;
    right->parent = node;

    node->window_count = 0;
    node->left  = left;
    node->right = right;
    node->zoom  = NULL;

    area_make_pair_for_node(view, node);
    return true;
}

static bool view_bsp_fit_has_area(struct area area)
{
    return isfinite(area.x) && isfinite(area.y) && isfinite(area.w) && isfinite(area.h) &&
           area.w > 0.0f && area.h > 0.0f;
}

static CGSize view_bsp_fit_minimum(const struct window *window, const struct view_bsp_fit_options *options)
{
    CGSize minimum = options->minimum, native;
    if (window && window_constraints_bsp_minimum(&window->constraints, window->frame.size, options->now, &native)) {
        minimum.width = fmax(minimum.width, native.width);
        minimum.height = fmax(minimum.height, native.height);
    }
    return minimum;
}

static CGSize view_bsp_fit_leaf_minimum(const struct window_node *leaf, const struct view_bsp_fit_options *options)
{
    CGSize minimum = options->minimum;
    if (!options->find_window) return minimum;
    for (int i = 0; i < leaf->window_count; ++i) {
        const struct window *window = options->find_window(options->context, leaf->window_list[i]);
        CGSize member = view_bsp_fit_minimum(window, options);
        minimum.width = fmax(minimum.width, member.width);
        minimum.height = fmax(minimum.height, member.height);
    }
    return minimum;
}

static bool view_bsp_fit_area_meets_minimum(struct area area, CGSize minimum)
{
    return view_bsp_fit_has_area(area) && area.w >= minimum.width && area.h >= minimum.height;
}

struct view_bsp_fit_split
{
    const struct window_node *leaf;
    enum window_node_split orientation;
    const struct view_bsp_fit_options *options;
};

static enum window_node_split view_bsp_fit_orientation(const struct window_node *node, struct area area,
                                                        const struct view_bsp_fit_options *options)
{
    if (node->split == SPLIT_Y || node->split == SPLIT_X) return node->split;
    if (options->split_type == SPLIT_Y || options->split_type == SPLIT_X) return options->split_type;
    return area.w >= area.h ? SPLIT_Y : SPLIT_X;
}

/* On an enabled axis, each split contributes one net stop to its subtree:
 * two child contributions minus one at the split itself (window_node_balance). */
static size_t view_bsp_fit_axis_count(const struct window_node *node, enum window_node_split axis,
                                      const struct view_bsp_fit_split *insertion)
{
    if (node == insertion->leaf) return insertion->orientation == axis;
    if (window_node_is_leaf(node)) return 0;
    return (node->split == axis) + view_bsp_fit_axis_count(node->left, axis, insertion) +
                                 view_bsp_fit_axis_count(node->right, axis, insertion);
}

static void view_bsp_fit_pair(const struct window_node *node, struct area area,
                              const struct view_bsp_fit_split *insertion,
                              struct area *left, struct area *right)
{
    const struct view_bsp_fit_options *options = insertion->options;
    bool target = node == insertion->leaf;
    enum window_node_split split = target ? insertion->orientation : view_bsp_fit_orientation(node, area, options);
    float ratio = node->ratio;
    if (insertion->leaf && (options->auto_balance & split)) {
        if (target) {
            ratio = 0.5f;
        } else {
            size_t left_count = 1 + view_bsp_fit_axis_count(node->left, split, insertion);
            size_t right_count = 1 + view_bsp_fit_axis_count(node->right, split, insertion);
            ratio = (float) left_count / (float) (left_count + right_count);
        }
    }
    if (!in_range_ii(ratio, 0.1f, 0.9f)) ratio = options->split_ratio;
    area_split_pair(split, options->gap, ratio, &area, left, right);
}

static struct area view_bsp_fit_projected_area(const struct window_node *node, const struct view_bsp_fit_split *insertion)
{
    if (!node->parent) return insertion->options->root_area;
    struct area parent = view_bsp_fit_projected_area(node->parent, insertion), left, right;
    view_bsp_fit_pair(node->parent, parent, insertion, &left, &right);
    return node == node->parent->left ? left : right;
}

static bool view_bsp_fit_preserves_other_leaves(const struct window_node *node, struct area area, struct area before,
                                                const struct view_bsp_fit_split *insertion)
{
    if (node == insertion->leaf) return true;
    if (!node->left) {
        bool shrank_width = area.w < before.w;
        bool shrank_height = area.h < before.h;
        if (!shrank_width && !shrank_height) return true;
        CGSize minimum = view_bsp_fit_leaf_minimum(node, insertion->options);
        /* Do not let an unrelated, already undersized tile block progress
         * unless this insertion would make that axis smaller still. */
        return (!shrank_width || (area.w > 0.0f && area.w >= minimum.width)) &&
               (!shrank_height || (area.h > 0.0f && area.h >= minimum.height));
    }
    struct area left, right, old_left, old_right;
    const struct view_bsp_fit_split unchanged = { .options = insertion->options };
    view_bsp_fit_pair(node, area, insertion, &left, &right);
    view_bsp_fit_pair(node, before, &unchanged, &old_left, &old_right);
    return view_bsp_fit_preserves_other_leaves(node->left, left, old_left, insertion) &&
           view_bsp_fit_preserves_other_leaves(node->right, right, old_right, insertion);
}

static enum window_node_split view_bsp_fit_try_split(const struct window_node *root, const struct window_node *leaf,
                                                     CGSize incoming, const struct view_bsp_fit_options *options)
{
    struct view_bsp_fit_split insertion = { .options = options };
    struct area current = view_bsp_fit_projected_area(leaf, &insertion);
    enum window_node_split preferred = view_bsp_fit_orientation(leaf, current, options);
    insertion.leaf = leaf;
    CGSize existing = view_bsp_fit_leaf_minimum(leaf, options);
    enum window_node_child placement = leaf->child != CHILD_NONE ? leaf->child : options->placement;
    for (int i = 0; i < 2; ++i) {
        insertion.orientation = !i ? preferred : preferred == SPLIT_Y ? SPLIT_X : SPLIT_Y;
        struct area area = view_bsp_fit_projected_area(leaf, &insertion), left, right;
        view_bsp_fit_pair(leaf, area, &insertion, &left, &right);
        struct area old_tile = placement == CHILD_SECOND ? left : right;
        struct area new_tile = placement == CHILD_SECOND ? right : left;
        if (view_bsp_fit_area_meets_minimum(old_tile, existing) &&
            view_bsp_fit_area_meets_minimum(new_tile, incoming) &&
            (!options->auto_balance || view_bsp_fit_preserves_other_leaves(root, options->root_area, options->root_area, &insertion))) {
            return insertion.orientation;
        }
    }
    return SPLIT_NONE;
}

struct view_bsp_fit_choice view_bsp_fit_choose(struct window_node *root, struct window_node *preferred,
                                               const struct window *incoming, const struct view_bsp_fit_options *options)
{
    if (!preferred || preferred->insert_dir) return (struct view_bsp_fit_choice) {0};
    CGSize minimum = view_bsp_fit_minimum(incoming, options);
    bool has_geometry = view_bsp_fit_has_area(options->root_area);
    struct window_node *stack = NULL;
    double stack_shortfall = INFINITY;
    /* Preferred first, then stable in-order traversal of the other leaves. */
    for (struct window_node *leaf = preferred; leaf;) {
        if (leaf->window_count && !leaf->insert_dir) {
            enum window_node_split split = has_geometry ? view_bsp_fit_try_split(root, leaf, minimum, options) : SPLIT_NONE;
            if (split != SPLIT_NONE) return (struct view_bsp_fit_choice) { .leaf = leaf, .split = split };
            if (leaf->window_count < NODE_MAX_WINDOW_COUNT) {
                const struct view_bsp_fit_split unchanged = { .options = options };
                struct area area = has_geometry ? view_bsp_fit_projected_area(leaf, &unchanged) : (struct area) {0};
                CGSize existing = view_bsp_fit_leaf_minimum(leaf, options);
                double shortfall = view_bsp_fit_has_area(area)
                    ? fmax(0.0, fmax(minimum.width, existing.width) - area.w) +
                      fmax(0.0, fmax(minimum.height, existing.height) - area.h) : INFINITY;
                if (!stack || shortfall < stack_shortfall) {
                    stack = leaf;
                    stack_shortfall = shortfall;
                }
            }
        }
        leaf = leaf == preferred ? window_node_find_first_leaf(root) : window_node_find_next_leaf(leaf);
        if (leaf == preferred) leaf = window_node_find_next_leaf(leaf);
    }
    /* An all-full tree still accepts a legacy split rather than dropping a window. */
    return (struct view_bsp_fit_choice) { .leaf = stack, .stack = stack != NULL };
}

bool window_node_split(struct view *view, struct window_node *node, struct window *window)
{
    if (!view || !node || !window) return false;
    struct window_node *left = legacy_allocation_calloc(1, sizeof(struct window_node));
    if (!left) return false;
    struct window_node *right = legacy_allocation_calloc(1, sizeof(struct window_node));
    if (!right) {
        legacy_allocation_free(left);
        return false;
    }
    return window_node_split_prepared(view, node, window, left, right);
}

void window_node_update(struct view *view, struct window_node *node)
{
    if (window_node_is_leaf(node)) {
        if (node->insert_dir) insert_feedback_show(node);
    } else {
        area_make_pair_for_node(view, node);
        window_node_update(view, node->left);
        window_node_update(view, node->right);
    }
}

static void window_node_destroy(struct window_node *node)
{
    if (node->left)  window_node_destroy(node->left);
    if (node->right) window_node_destroy(node->right);

    for (int i = 0; i < node->window_count; ++i) {
        window_manager_remove_managed_window(&g_window_manager, node->window_list[i]);
    }

    insert_feedback_destroy(node);
    legacy_allocation_free(node);
}

static void window_node_clear_zoom(struct window_node *node)
{
    node->zoom = NULL;

    if (!window_node_is_leaf(node)) {
        window_node_clear_zoom(node->left);
        window_node_clear_zoom(node->right);
    }
}

void window_node_capture_windows(struct window_node *node, struct window_capture **window_list)
{
    if (window_node_is_leaf(node)) {
        for (int i = 0; i < node->window_count; ++i) {
            struct window *window = window_manager_find_window(&g_window_manager, node->window_list[i]);
            if (window) {
                struct area area = node->has_window_areas ? node->window_area[i]
                                 : node->zoom ? node->zoom->area : node->area;
                ts_buf_push(*window_list, ((struct window_capture) { .window = window, .x = area.x, .y = area.y, .w = area.w, .h = area.h }));
            }
        }
    } else {
        window_node_capture_windows(node->left, window_list);
        window_node_capture_windows(node->right, window_list);
    }
}

void window_node_flush(struct window_node *node)
{
#ifdef TESTS
    if (view_test_platform_ops.node_flush_observer) {
        view_test_platform_ops.node_flush_observer(node, view_test_platform_ops.context);
    }
#endif
    struct window_capture *window_list = NULL;
    window_node_capture_windows(node, &window_list);
    if (window_list) window_manager_animate_window_list(window_list, ts_buf_len(window_list));
}

void window_node_flush_direct(struct window_node *node)
{
    struct window_capture *window_list = NULL;
    window_node_capture_windows(node, &window_list);
    int window_count = window_list ? ts_buf_len(window_list) : 0;
    bool refreshed_highlight = false;
    window_manager_set_window_frames(window_list, window_count);
    for (int i = 0; i < window_count; ++i) {
        struct window_capture *capture = &window_list[i];
        if (capture->window->id == g_window_manager.focused_window_id) {
            CGRect frame = CGRectMake(capture->x, capture->y, capture->w, capture->h);
            window_manager_refresh_active_window_highlight_for_frame(&g_window_manager, capture->window->id, frame);
            refreshed_highlight = true;
        }
    }
    if (!refreshed_highlight) window_manager_refresh_active_window_highlight(&g_window_manager);
}

bool window_node_contains_window(struct window_node *node, uint32_t window_id)
{
    for (int i = 0; i < node->window_count; ++i) {
        if (node->window_list[i] == window_id) return true;
    }

    return false;
}

int window_node_index_of_window(struct window_node *node, uint32_t window_id)
{
    for (int i = 0; i < node->window_count; ++i) {
        if (node->window_list[i] == window_id) return i;
    }

    return 0;
}

bool window_node_make_window_order_head(struct window_node *node, uint32_t window_id)
{
    uint32_t prev_order_head = node->window_order[0];

    for (int i = 0; i < node->window_count; ++i) {
        if (node->window_order[i] != window_id) continue;

        memmove(node->window_order + 1, node->window_order, sizeof(uint32_t) * i);
        node->window_order[0] = window_id;
        insert_feedback_rekey(node, prev_order_head);
        return true;
    }

    return false;
}

void window_node_swap_window_slots(struct window_node *node, uint32_t first, uint32_t second, bool swap_order)
{
    uint32_t prev_order_head = node->window_order[0];
    for (int i = 0; i < node->window_count; ++i) {
        if (node->window_list[i] == first) node->window_list[i] = second;
        else if (node->window_list[i] == second) node->window_list[i] = first;
        if (!swap_order) continue;
        if (node->window_order[i] == first) node->window_order[i] = second;
        else if (node->window_order[i] == second) node->window_order[i] = first;
    }
    if (swap_order) insert_feedback_rekey(node, prev_order_head);
}

void window_node_swap_window_list(struct window_node *a_node, struct window_node *b_node)
{
    uint32_t a_prev_order_head = a_node->window_order[0];
    uint32_t b_prev_order_head = b_node->window_order[0];
    uint32_t tmp_window_list[NODE_MAX_WINDOW_COUNT];
    uint32_t tmp_window_order[NODE_MAX_WINDOW_COUNT];
    uint32_t tmp_window_count;

    memcpy(tmp_window_list, a_node->window_list, sizeof(uint32_t) * a_node->window_count);
    memcpy(tmp_window_order, a_node->window_order, sizeof(uint32_t) * a_node->window_count);
    tmp_window_count = a_node->window_count;

    memcpy(a_node->window_list, b_node->window_list, sizeof(uint32_t) * b_node->window_count);
    memcpy(a_node->window_order, b_node->window_order, sizeof(uint32_t) * b_node->window_count);
    a_node->window_count = b_node->window_count;

    memcpy(b_node->window_list, tmp_window_list, sizeof(uint32_t) * tmp_window_count);
    memcpy(b_node->window_order, tmp_window_order, sizeof(uint32_t) * tmp_window_count);
    b_node->window_count = tmp_window_count;

    a_node->zoom = NULL;
    b_node->zoom = NULL;

    if (a_node->feedback_window.id || b_node->feedback_window.id) {
        if (a_node->feedback_window.id) table_remove(&g_window_manager.insert_feedback, &a_prev_order_head);
        if (b_node->feedback_window.id) table_remove(&g_window_manager.insert_feedback, &b_prev_order_head);
        if (a_node->feedback_window.id &&
            !table_try_add(&g_window_manager.insert_feedback, &a_node->window_order[0], a_node)) {
            insert_feedback_abandon(a_node);
        }
        if (b_node->feedback_window.id &&
            !table_try_add(&g_window_manager.insert_feedback, &b_node->window_order[0], b_node)) {
            insert_feedback_abandon(b_node);
        }
    }
}

struct window_node *window_node_find_first_leaf(struct window_node *root)
{
    struct window_node *node = root;
    while (!window_node_is_leaf(node)) {
        node = node->left;
    }
    return node;
}

struct window_node *window_node_find_last_leaf(struct window_node *root)
{
    struct window_node *node = root;
    while (!window_node_is_leaf(node)) {
        node = node->right;
    }
    return node;
}

struct window_node *window_node_find_prev_leaf(struct window_node *node)
{
    if (!node->parent) return NULL;

    if (window_node_is_left_child(node)) {
        return window_node_find_prev_leaf(node->parent);
    }

    if (window_node_is_leaf(node->parent->left)) {
        return node->parent->left;
    }

    return window_node_find_last_leaf(node->parent->left->right);
}

struct window_node *window_node_find_next_leaf(struct window_node *node)
{
    if (!node->parent) return NULL;

    if (window_node_is_right_child(node)) {
        return window_node_find_next_leaf(node->parent);
    }

    if (window_node_is_leaf(node->parent->right)) {
        return node->parent->right;
    }

    return window_node_find_first_leaf(node->parent->right->left);
}

void window_node_rotate(struct window_node *node, int degrees)
{
    if ((degrees ==  90 && node->split == SPLIT_Y) ||
        (degrees == 270 && node->split == SPLIT_X) ||
        (degrees == 180)) {
        struct window_node *temp = node->left;
        node->left  = node->right;
        node->right = temp;
        node->ratio = 1 - node->ratio;
    }

    if (degrees != 180) {
        if (node->split == SPLIT_X) {
            node->split = SPLIT_Y;
        } else if (node->split == SPLIT_Y) {
            node->split = SPLIT_X;
        }
    }

    if (!window_node_is_leaf(node)) {
        window_node_rotate(node->left, degrees);
        window_node_rotate(node->right, degrees);
    }
}

struct window_node *window_node_mirror(struct window_node *node, enum window_node_split axis)
{
    if (!window_node_is_leaf(node)) {
        struct window_node *left = window_node_mirror(node->left, axis);
        struct window_node *right = window_node_mirror(node->right, axis);

        if (node->split == axis) {
            node->left = right;
            node->right = left;
        }
    }

    return node;
}

struct window_node *window_node_fence(struct window_node *node, int dir)
{
    if (!node) return NULL;

    for (struct window_node *parent = node->parent; parent; parent = parent->parent) {
        if ((dir == DIR_NORTH && parent->split == SPLIT_X && parent->area.y < node->area.y) ||
            (dir == DIR_WEST  && parent->split == SPLIT_Y && parent->area.x < node->area.x) ||
            (dir == DIR_SOUTH && parent->split == SPLIT_X && (parent->area.y + parent->area.h) > (node->area.y + node->area.h)) ||
            (dir == DIR_EAST  && parent->split == SPLIT_Y && (parent->area.x + parent->area.w) > (node->area.x + node->area.w))) {
                return parent;
        }
    }

    return NULL;
}

static void view_find_min_depth_leaf_node_recursive(struct window_node *node, size_t depth, struct window_node **leaf, size_t *leaf_depth)
{
    if (!node || depth >= *leaf_depth) return;

    if (window_node_is_leaf(node)) {
        *leaf = node;
        *leaf_depth = depth;
        return;
    }

    view_find_min_depth_leaf_node_recursive(node->left, depth + 1, leaf, leaf_depth);
    view_find_min_depth_leaf_node_recursive(node->right, depth + 1, leaf, leaf_depth);
}

struct window_node *view_find_min_depth_leaf_node(struct window_node *node)
{
    struct window_node *leaf = NULL;
    size_t leaf_depth = SIZE_MAX;

    view_find_min_depth_leaf_node_recursive(node, 0, &leaf, &leaf_depth);
    return leaf;
}

static inline bool area_is_in_direction(struct area *r1, CGPoint r1_max, struct area *r2, CGPoint r2_max, int direction)
{
    if (direction == DIR_NORTH && r1_max.y <= r2->y) return false;
    if (direction == DIR_EAST  && r2_max.x <= r1->x) return false;
    if (direction == DIR_SOUTH && r2_max.y <= r1->y) return false;
    if (direction == DIR_WEST  && r1_max.x <= r2->x) return false;

    if (direction == DIR_NORTH || direction == DIR_SOUTH) {
        return ((r2_max.x >  r1->x && r2_max.x <= r1_max.x) ||
                (r2->x    <  r1->x && r2_max.x >  r1_max.x) ||
                (r2->x    >= r1->x && r2->x    <  r1_max.x));
    }

    if (direction == DIR_EAST || direction == DIR_WEST) {
        return ((r2_max.y >  r1->y && r2_max.y <= r1_max.y) ||
                (r2->y    <  r1->y && r2_max.y >  r1_max.y) ||
                (r2->y    >= r1->y && r2->y    <  r1_max.y));
    }

    return false;
}

static inline int area_distance_in_direction(struct area *r1, CGPoint r1_max, struct area *r2, CGPoint r2_max, int direction)
{
    switch (direction) {
    case DIR_NORTH: {
        return r2_max.y > r1->y ? r2_max.y - r1->y : r1->y - r2_max.y;
    } break;
    case DIR_EAST: {
        return r2->x < r1_max.x ? r1_max.x - r2->x : r2->x - r1_max.x;
    } break;
    case DIR_SOUTH: {
        return r2->y < r1_max.y ? r1_max.y - r2->y : r2->y - r1_max.y;
    } break;
    case DIR_WEST: {
        return r2_max.x > r1->x ? r2_max.x - r1->x : r1->x - r2_max.x;
    } break;
    }

    return INT_MAX;
}

struct window_node *view_find_window_node_in_direction(struct view *view, struct window_node *source, int direction)
{
    int window_count;
    uint32_t *window_list = space_window_list(view->sid, &window_count, false);
    if (!window_list) return NULL;

    int best_distance = INT_MAX;
    int best_rank = INT_MAX;
    struct window_node *best_node = NULL;
    CGPoint source_area_max = area_max_point(source->area);

    for (struct window_node *target = window_node_find_first_leaf(view->root); target; target = window_node_find_next_leaf(target)) {
        if (source == target) continue;

        CGPoint target_area_max = area_max_point(target->area);
        if (area_is_in_direction(&source->area, source_area_max, &target->area, target_area_max, direction)) {
            int distance = area_distance_in_direction(&source->area, source_area_max, &target->area, target_area_max, direction);
            int rank = window_manager_find_rank_of_window_in_list(target->window_order[0], window_list, window_count);
            if ((distance < best_distance) || (distance == best_distance && rank < best_rank)) {
                best_node = target;
                best_distance = distance;
                best_rank = rank;
            }
        }
    }

    return best_node;
}

struct window_node *view_find_window_node(struct view *view, uint32_t window_id)
{
    for (struct window_node *node = window_node_find_first_leaf(view->root); node; node = window_node_find_next_leaf(node)) {
        if (window_node_contains_window(node, window_id)) return node;
    }

    return NULL;
}

struct window_node *view_remove_window_node(struct view *view, struct window *window)
{
    drop_overlay_invalidate(view);
    bool was_single = view_has_single_managed_window(view);
    struct window_node *node = view_find_window_node(view, window->id);
    if (!node) return NULL;
    if (node == view->root) view_clear_flag(view, VIEW_SINGLE_WINDOW_ZOOM);

    if (node->window_count > 1) {
        uint32_t prev_order_head = node->window_order[0];
        int entry_index = -1;
        int order_index = -1;

        for (int i = 0; i < node->window_count; ++i) {
            if (entry_index < 0 && node->window_list[i] == window->id) entry_index = i;
            if (order_index < 0 && node->window_order[i] == window->id) order_index = i;
        }

        if (entry_index < 0 || order_index < 0) {
            warn("%s: refusing to mutate inconsistent stack membership\n", __FUNCTION__);
            return NULL;
        }

        memmove(node->window_list + entry_index, node->window_list + entry_index + 1,
                sizeof(uint32_t) * (node->window_count - entry_index - 1));
        memmove(node->window_order + order_index, node->window_order + order_index + 1,
                sizeof(uint32_t) * (node->window_count - order_index - 1));
        --node->window_count;
        insert_feedback_rekey(node, prev_order_head);

        if (view->insertion_point == window->id) {
            view->insertion_point = node->window_order[0];
        }

        if (view_reconcile_single_window_geometry(view, was_single)) return view->root;
        return NULL;
    }

    if (node == view->root) {
        view->insertion_point = 0;
        insert_feedback_destroy(node);
        memset(node, 0, sizeof(struct window_node));
        view_update(view);
        return NULL;
    }

    struct window_node *parent = node->parent;
    struct window_node *child  = window_node_is_right_child(node)
                               ? parent->left
                               : parent->right;


    memcpy(parent->window_list, child->window_list, sizeof(uint32_t) * child->window_count);
    memcpy(parent->window_order, child->window_order, sizeof(uint32_t) * child->window_count);
    parent->window_count = child->window_count;

    parent->left      = NULL;
    parent->right     = NULL;
    parent->zoom      = !g_space_manager.window_zoom_persist
                      ? NULL
                      : !child->zoom
                      ? NULL
                      : child->zoom == parent
                      ? parent->parent
                      : view->root;

    if (child->insert_dir) {
        insert_feedback_adopt(parent, child);
        parent->insert_dir      = child->insert_dir;
        parent->split           = child->split;
        parent->child           = child->child;
        insert_feedback_show(parent);
    }

    if (window_node_is_intermediate(child) && !window_node_is_leaf(child)) {
        parent->split         = child->split;
        parent->ratio         = child->ratio;
        parent->left          = child->left;
        parent->left->parent  = parent;
        parent->left->zoom    = !g_space_manager.window_zoom_persist
                              ? NULL
                              : !child->left->zoom
                              ? NULL
                              : child->left->zoom == child
                              ? parent
                              : view->root;

        parent->right         = child->right;
        parent->right->parent = parent;
        parent->right->zoom   = !g_space_manager.window_zoom_persist
                              ? NULL
                              : !child->right->zoom
                              ? NULL
                              : child->right->zoom == child
                              ? parent
                              : view->root;

        if (!g_space_manager.window_zoom_persist) {
            window_node_clear_zoom(parent);
        }

        window_node_update(view, parent);
    }

    insert_feedback_destroy(node);
    legacy_allocation_free(child);
    legacy_allocation_free(node);

    bool was_dirty = view_is_dirty(view);
    if (view->auto_balance != SPLIT_NONE) {
        window_node_balance(view->root, view->auto_balance);
    }

    // A cached root area can predate a change to usable display bounds. Refresh
    // the complete tree even without auto-balance so surviving windows do not
    // retain stale Dock, menu-bar, or external-bar geometry. view_update keeps
    // the user's split ratios intact.
    view_update(view);
    if (!was_dirty && !view_check_flag(view, VIEW_BSP_GEOMETRY_PENDING)) view_clear_flag(view, VIEW_IS_DIRTY);
    return view->root;
}

/* In a track layout slot order and focus history are independent. Arrival
 * through inventory is not evidence of focus. */
static void window_node_insert_recency(struct window_node *node, uint32_t wid, bool tracks, uint32_t focused)
{
    if (tracks && wid != focused) {
        node->window_order[node->window_count] = wid;
    } else {
        memmove(node->window_order + 1, node->window_order, sizeof(uint32_t) * node->window_count);
        node->window_order[0] = wid;
    }
}

static bool view_stack_window_node_at(struct window_node *node, struct window *window, bool append)
{
    if (node->window_count >= NODE_MAX_WINDOW_COUNT) return false;

    uint32_t prev_order_head = node->window_order[0];
    int insert_index = node->window_count;

    for (int i = 0; !append && i < node->window_count; ++i) {
        if (node->window_list[i] == node->window_order[0]) {
            insert_index = i+1;
            break;
        }
    }

    if (insert_index < node->window_count) {
        memmove(node->window_list + insert_index + 1, node->window_list + insert_index, sizeof(uint32_t) * (node->window_count - insert_index));
    }

    node->window_list[insert_index] = window->id;
    window_node_insert_recency(node, window->id, append, g_window_manager.focused_window_id);
    ++node->window_count;
    insert_feedback_rekey(node, prev_order_head);

    return true;
}

bool view_stack_window_node(struct window_node *node, struct window *window)
{
    return view_stack_window_node_at(node, window, false);
}

void view_abort_window_node_insertion(struct view_insertion_plan *plan)
{
    if (!plan) return;
    legacy_allocation_free(plan->left);
    legacy_allocation_free(plan->right);
    *plan = (struct view_insertion_plan) {0};
}

static bool view_prepare_split(struct view_insertion_plan *plan)
{
    plan->left = legacy_allocation_calloc(1, sizeof(struct window_node));
    if (!plan->left) return false;
    plan->right = legacy_allocation_calloc(1, sizeof(struct window_node));
    if (!plan->right) {
        view_abort_window_node_insertion(plan);
        return false;
    }
    return true;
}

static struct window_node *view_default_insertion_leaf(struct view *view)
{
    struct window_node *leaf = NULL;
    if (g_space_manager.window_insertion_point == INSERT_FOCUSED) {
        leaf = view_find_window_node(view, g_window_manager.focused_window_id);
    } else if (g_space_manager.window_insertion_point == INSERT_FIRST) {
        leaf = window_node_find_first_leaf(view->root);
    } else if (g_space_manager.window_insertion_point == INSERT_LAST) {
        leaf = window_node_find_last_leaf(view->root);
    }
    return leaf ? leaf : view_find_min_depth_leaf_node(view->root);
}

bool view_prepare_window_node_insertion(struct view *view, struct window *window, uint32_t insertion_point, struct view_insertion_plan *plan)
{
    if (!view || !view->root || !window || !plan) return false;
    *plan = (struct view_insertion_plan) { .insertion_point = insertion_point };

    bool empty_root = !window_node_is_occupied(view->root) && window_node_is_leaf(view->root);
    if (view_layout_is_single_root(view->layout)) {
        return empty_root || view->root->window_count < NODE_MAX_WINDOW_COUNT;
    }
    if (view->layout != VIEW_BSP) return false;
    if (empty_root) return true;

    uint32_t target = insertion_point ? insertion_point : view->insertion_point;
    struct window_node *leaf = target ? view_find_window_node(view, target) : NULL;
    if (leaf && leaf->insert_dir == STACK) return leaf->window_count < NODE_MAX_WINDOW_COUNT;

    return view_prepare_split(plan);
}

struct window_node *view_commit_window_node_insertion(struct view *view, struct window *window, uint32_t insertion_point, struct view_insertion_plan *plan)
{
    if (!view || !window || !plan) return NULL;
    drop_overlay_invalidate(view);
    bool was_single = view_has_single_managed_window(view);
    if (!window_node_is_occupied(view->root) &&
        window_node_is_leaf(view->root)) {
        view->root->window_list[0] = window->id;
        view->root->window_order[0] = window->id;
        view->root->window_count = 1;
        view_reconcile_single_window_geometry(view, was_single);
        return view->root;
    } else if (view->layout == VIEW_BSP) {
        uint32_t prev_insertion_point = 0;
        struct window_node *leaf = NULL;

        if (insertion_point) {
            prev_insertion_point = view->insertion_point;
            view->insertion_point = insertion_point;
        }

        if (view->insertion_point) {
            leaf = view_find_window_node(view, view->insertion_point);
            view->insertion_point = prev_insertion_point;

            if (leaf) {
                bool do_stack = leaf->insert_dir == STACK;

                if (do_stack) {
                    if (!view_stack_window_node(leaf, window)) return NULL;

                    leaf->insert_dir = 0;
                    insert_feedback_destroy(leaf);
                    view_reconcile_single_window_geometry(view, was_single);
                    return leaf;
                }

            }
        }

        if (!leaf) leaf = view_default_insertion_leaf(view);

        if (was_single && window_node_uses_auto_split(view, leaf)) {
            view_restore_single_window_root_for_auto_split(view);
        }
        if (!plan->left || !plan->right) return NULL;
        struct window_node *left = plan->left;
        struct window_node *right = plan->right;
        plan->left = plan->right = NULL;
        if (!window_node_split_prepared(view, leaf, window, left, right)) {
            legacy_allocation_free(left);
            legacy_allocation_free(right);
            return NULL;
        }
        if (leaf->insert_dir) {
            leaf->insert_dir = 0;
            insert_feedback_destroy(leaf);
        }

        if (view->auto_balance != SPLIT_NONE) {
            window_node_balance(view->root, view->auto_balance);
            view_update(view);
            return view->root;
        }

        view_reconcile_single_window_geometry(view, was_single);
        return leaf;
    } else if (view_layout_is_single_root(view->layout)) {
        if (!view_stack_window_node_at(view->root, window, view_layout_is_tracks(view->layout))) return NULL;
        view_reconcile_single_window_geometry(view, was_single);
        return view->root;
    }

    return NULL;
}

struct window_node *view_add_window_node_with_insertion_point(struct view *view, struct window *window, uint32_t insertion_point)
{
    struct view_insertion_plan plan;
    if (!view_prepare_window_node_insertion(view, window, insertion_point, &plan)) return NULL;
    struct window_node *node = view_commit_window_node_insertion(view, window, insertion_point, &plan);
    view_abort_window_node_insertion(&plan);
    return node;
}

struct area view_padded_area(CGRect bounds, int left, int right, int top, int bottom)
{
    struct area area = area_from_cgrect(bounds);
    area.x += left;
    area.y += top;
    area.w = fmaxf(0.0f, area.w - view_padding_sum(left, right));
    area.h = fmaxf(0.0f, area.h - view_padding_sum(top, bottom));
    return area;
}

struct area view_layout_area(struct view *view, CGRect bounds)
{
    if (!view_check_flag(view, VIEW_ENABLE_PADDING)) return view_padded_area(bounds, 0, 0, 0, 0);
    if (!view_layout_is_tracks(view->layout)) {
        return view_padded_area(bounds, view->left_padding, view->right_padding, view->top_padding, view->bottom_padding);
    }

    double width = fmax(0.0, bounds.size.width), height = fmax(0.0, bounds.size.height);
    double left = fmin(width, fmax(0.0, view->left_padding));
    double top = fmin(height, fmax(0.0, view->top_padding));
    double right = fmax(left, width - fmax(0.0, view->right_padding));
    double bottom = fmax(top, height - fmax(0.0, view->bottom_padding));
    return (struct area) { bounds.origin.x + left, bounds.origin.y + top, right - left, bottom - top };
}

static struct area view_bsp_root_area(struct view *view)
{
#ifdef TESTS
    if (view_test_platform_ops.bsp_root_area) return view_test_platform_ops.bsp_root_area(view, view_test_platform_ops.context);
#endif
    uint32_t did = space_display_id(view->sid);
    if (!did) return (struct area) {0};
    CGRect bounds = display_bounds_constrained(did, false);
    if (!view_bsp_fit_has_area(area_from_cgrect(bounds))) return (struct area) {0};
    return view_layout_area(view, bounds);
}

static const struct window *view_bsp_fit_find_window(void *context, uint32_t wid)
{
    (void) context;
    return window_manager_find_window(&g_window_manager, wid);
}

bool view_requires_bsp_fit_geometry(struct view *view)
{
    return view->layout == VIEW_BSP && (g_space_manager.split_overflow == SPLIT_OVERFLOW_STACK ||
                                       view_check_flag(view, VIEW_BSP_GEOMETRY_PENDING));
}

static void view_defer_bsp_geometry(struct view *view)
{
    view_clear_flag(view, VIEW_IS_VALID);
    view_set_flag(view, VIEW_IS_DIRTY | VIEW_BSP_GEOMETRY_PENDING);
}

static void view_apply_bsp_fit_geometry(struct view *view, struct area root_area)
{
    view->root->area = root_area;
    window_node_update(view, view->root);
    view_clear_flag(view, VIEW_BSP_GEOMETRY_PENDING);
    view_set_flag(view, VIEW_IS_VALID | VIEW_IS_DIRTY);
}

static struct view_bsp_fit_choice view_choose_automatic_bsp_insertion(struct view *view, struct window *window,
                                                                      uint32_t *hint, const struct space_manager *sm,
                                                                      struct area root_area)
{
    if (!window_node_is_occupied(view->root) && window_node_is_leaf(view->root)) return (struct view_bsp_fit_choice) {0};
    struct window_node *explicit_leaf = view->insertion_point ? view_find_window_node(view, view->insertion_point) : NULL;
    if (explicit_leaf && explicit_leaf->insert_dir) {
        *hint = 0;
        return (struct view_bsp_fit_choice) {0};
    }
    struct window_node *preferred = *hint ? view_find_window_node(view, *hint) : explicit_leaf;
    if (!preferred) preferred = view_default_insertion_leaf(view);

    struct view_bsp_fit_options options = {
        .root_area = root_area,
        .minimum = CGSizeMake(sm->minimum_tile_width, sm->minimum_tile_height),
        .split_type = view->split_type != SPLIT_NONE ? view->split_type : g_space_manager.split_type,
        .placement = g_space_manager.window_placement,
        .split_ratio = view->split_ratio,
        .auto_balance = view->auto_balance,
        .gap = window_node_get_gap(view),
        .now = window_constraints_now(),
        .find_window = view_bsp_fit_find_window
    };
    return view_bsp_fit_choose(view->root, preferred, window, &options);
}

bool view_prepare_automatic_window_node_insertion(struct view *view, struct window *window, uint32_t hint,
                                                  const struct space_manager *sm, struct view_insertion_plan *plan)
{
    if (!view || !view->root || !window || !sm || !plan) return false;
    if (sm->split_overflow != SPLIT_OVERFLOW_STACK || view->layout != VIEW_BSP) {
        return view_prepare_window_node_insertion(view, window, hint, plan);
    }

    struct area root_area = view_bsp_root_area(view);
    struct view_bsp_fit_choice choice = view_choose_automatic_bsp_insertion(view, window, &hint, sm, root_area);
    if (choice.leaf) {
        *plan = (struct view_insertion_plan) { .fit = choice, .fit_root_area = root_area, .insertion_point = hint };
        if (!choice.stack && !view_prepare_split(plan)) return false;
    } else if (!view_prepare_window_node_insertion(view, window, hint, plan)) {
        return false;
    }
    plan->fit_geometry_missing = !view_bsp_fit_has_area(root_area);
    return true;
}

struct window_node *view_commit_automatic_window_node_insertion(struct view *view, struct window *window,
                                                                 struct view_insertion_plan *plan)
{
    struct view_bsp_fit_choice choice = plan->fit;
    if (!choice.leaf) {
        struct window_node *node = view_commit_window_node_insertion(view, window, plan->insertion_point, plan);
        if (node && plan->fit_geometry_missing) view_defer_bsp_geometry(view);
        return node;
    }

    if (choice.stack) {
        if (!view_stack_window_node(choice.leaf, window)) return NULL;
    } else {
        choice.leaf->split = choice.split;
        window_node_split_prepared(view, choice.leaf, window, plan->left, plan->right);
        plan->left = plan->right = NULL;
        if (view->auto_balance != SPLIT_NONE) window_node_balance(view->root, view->auto_balance);
    }
    if (!plan->insertion_point) view->insertion_point = 0;
    view_clear_flag(view, VIEW_SINGLE_WINDOW_ZOOM);
    if (plan->fit_geometry_missing) {
        view_defer_bsp_geometry(view);
    } else {
        view_apply_bsp_fit_geometry(view, plan->fit_root_area);
    }
    return view->root;
}

struct window_node *view_add_window_node_automatically(struct view *view, struct window *window, uint32_t hint,
                                                       const struct space_manager *sm)
{
    struct view_insertion_plan plan;
    if (!view_prepare_automatic_window_node_insertion(view, window, hint, sm, &plan)) return NULL;
    struct window_node *node = view_commit_automatic_window_node_insertion(view, window, &plan);
    view_abort_window_node_insertion(&plan);
    return node;
}

// Large layouts take the normal insertion path rather than saving an unbounded tree.
#define FULLSCREEN_SLOT_MAX_NODES 63
#define FULLSCREEN_SLOT_MAX_WINDOWS 64

enum fullscreen_slot_zoom
{
    FULLSCREEN_SLOT_ZOOM_NONE,
    FULLSCREEN_SLOT_ZOOM_PARENT,
    FULLSCREEN_SLOT_ZOOM_ROOT,
};

struct fullscreen_slot_node
{
    enum window_node_split split;
    enum window_node_child child;
    enum fullscreen_slot_zoom zoom;
    float ratio;
    int window_count;
    int insert_dir;
};

struct fullscreen_slot_tree
{
    struct fullscreen_slot_node nodes[FULLSCREEN_SLOT_MAX_NODES];
    uint64_t ax_generations[FULLSCREEN_SLOT_MAX_WINDOWS];
    uint32_t windows[FULLSCREEN_SLOT_MAX_WINDOWS];
    int node_count;
    int window_count;
};

struct fullscreen_slot
{
    CFStringRef uuid;
    uint64_t sid;
    uint64_t view_identity;
    uint64_t anchor_path;
    enum window_node_child side;
    int stack_index;
    uint32_t auto_balance;
    bool zoom_persist;
    struct fullscreen_slot_tree before;
    struct fullscreen_slot_tree after;
};

// Event-loop owned. Never retain a pointer to a view or a surviving window.
static uint64_t fullscreen_slot_next_view_identity;

void window_clear_fullscreen_slot(struct window *window)
{
    struct fullscreen_slot *slot = window->fullscreen_slot;
    if (!slot) return;
    CFRelease(slot->uuid);
    legacy_allocation_free(slot);
    window->fullscreen_slot = NULL;
    window->fullscreen_slot_exit_confirmed = false;
    window->fullscreen_slot_exit_pending = false;
}

static bool fullscreen_slot_read_tree(struct window_manager *wm, struct window_node *root, struct window_node *node,
                                     struct fullscreen_slot_tree *tree)
{
    if (!node || node->has_window_areas || tree->node_count == FULLSCREEN_SLOT_MAX_NODES ||
        !isfinite(node->ratio) || node->window_count < 0 || node->window_count > NODE_MAX_WINDOW_COUNT ||
        tree->window_count + node->window_count > FULLSCREEN_SLOT_MAX_WINDOWS) return false;
    if (node->zoom && node->zoom != root && node->zoom != node->parent) return false;
    enum fullscreen_slot_zoom zoom = !node->zoom ? FULLSCREEN_SLOT_ZOOM_NONE :
        node->zoom == root ? FULLSCREEN_SLOT_ZOOM_ROOT : FULLSCREEN_SLOT_ZOOM_PARENT;
    tree->nodes[tree->node_count++] = (struct fullscreen_slot_node) {
        .split = node->split, .child = node->child, .zoom = zoom, .ratio = node->ratio,
        .window_count = node->window_count, .insert_dir = node->insert_dir,
    };
    if (!window_node_is_leaf(node)) {
        return !node->window_count && node->left && node->right &&
               node->left->parent == node && node->right->parent == node &&
               fullscreen_slot_read_tree(wm, root, node->left, tree) &&
               fullscreen_slot_read_tree(wm, root, node->right, tree);
    }
    if (!node->window_count) return false;
    for (int i = 0; i < node->window_count; ++i) {
        uint32_t wid = node->window_list[i];
        struct window *window = window_manager_find_window(wm, wid);
        if (!window || !window->ax_generation || __atomic_load_n(&window->id_ptr, __ATOMIC_ACQUIRE) != &window->id) return false;
        tree->windows[tree->window_count] = wid;
        tree->ax_generations[tree->window_count++] = window->ax_generation;
    }
    return true;
}

static bool fullscreen_slot_tree_matches(const struct fullscreen_slot_tree *a, const struct fullscreen_slot_tree *b)
{
    if (a->node_count != b->node_count || a->window_count != b->window_count) return false;
    for (int i = 0; i < a->node_count; ++i) {
        const struct fullscreen_slot_node *left = &a->nodes[i], *right = &b->nodes[i];
        if (left->split != right->split || left->child != right->child || left->zoom != right->zoom ||
            left->ratio != right->ratio || left->window_count != right->window_count ||
            left->insert_dir != right->insert_dir) return false;
    }
    return memcmp(a->windows, b->windows, sizeof(*a->windows) * a->window_count) == 0 &&
           memcmp(a->ax_generations, b->ax_generations, sizeof(*a->ax_generations) * a->window_count) == 0;
}

static uint64_t fullscreen_slot_anchor_path(struct window_node *anchor)
{
    if (!anchor) return 0;
    uint64_t path = 0, bit = 1;
    for (struct window_node *node = anchor; node->parent; node = node->parent) {
        if (window_node_is_right_child(node)) path |= bit;
        bit <<= 1;
        if (!bit) return 0;
    }
    return path | bit; // The leading one identifies the root, not a child direction.
}

static struct window_node *fullscreen_slot_find_anchor(struct window_node *root, uint64_t path)
{
    if (path <= 1) return path ? root : NULL;
    struct window_node *parent = fullscreen_slot_find_anchor(root, path >> 1);
    return !parent ? NULL : (path & 1) ? parent->right : parent->left;
}

struct window_node *view_remove_window_node_for_fullscreen(struct window_manager *wm, struct view *view, struct window *window)
{
    window_clear_fullscreen_slot(window);
    if (view->layout != VIEW_BSP || !view->uuid || !CFStringGetLength(view->uuid)) return view_remove_window_node(view, window);
    struct window_node *node = view_find_window_node(view, window->id);
    if (!node || (!node->parent && node->window_count == 1)) return view_remove_window_node(view, window);

    struct fullscreen_slot *slot = legacy_allocation_calloc(1, sizeof(*slot));
    if (!slot) return view_remove_window_node(view, window);
    bool stacked = node->window_count > 1;
    slot->anchor_path = fullscreen_slot_anchor_path(stacked ? node : node->parent);
    slot->side = stacked ? CHILD_NONE : window_node_is_right_child(node) ? CHILD_SECOND : CHILD_FIRST;
    slot->stack_index = window_node_index_of_window(node, window->id);
    slot->zoom_persist = g_space_manager.window_zoom_persist;
    slot->auto_balance = view->auto_balance;
    bool captured = slot->anchor_path && fullscreen_slot_read_tree(wm, view->root, view->root, &slot->before);

    struct window_node *changed = view_remove_window_node(view, window);
    if (captured && !view_find_window_node(view, window->id) &&
        fullscreen_slot_read_tree(wm, view->root, view->root, &slot->after)) {
        if (!view->fullscreen_slot_identity) view->fullscreen_slot_identity = ++fullscreen_slot_next_view_identity;
        slot->sid = view->sid;
        slot->uuid = CFRetain(view->uuid);
        slot->view_identity = view->fullscreen_slot_identity;
        window->fullscreen_slot = slot;
    } else {
        legacy_allocation_free(slot);
    }
    return changed;
}

static bool fullscreen_slot_tree_fits(struct window_manager *wm, const struct fullscreen_slot_tree *tree, struct area area,
                                      const struct view_bsp_fit_options *options, int *node_index, int *window_index)
{
    const struct fullscreen_slot_node *saved = &tree->nodes[(*node_index)++];
    if (saved->window_count) {
        for (int i = 0; i < saved->window_count; ++i) {
            const struct window *window = window_manager_find_window(wm, tree->windows[(*window_index)++]);
            if (!window || !view_bsp_fit_area_meets_minimum(area, view_bsp_fit_minimum(window, options))) return false;
        }
        return true;
    }
    if (saved->split != SPLIT_X && saved->split != SPLIT_Y) return false;
    float ratio = in_range_ii(saved->ratio, 0.1f, 0.9f) ? saved->ratio : options->split_ratio;
    struct area left, right;
    area_split_pair(saved->split, options->gap, ratio, &area, &left, &right);
    return fullscreen_slot_tree_fits(wm, tree, left, options, node_index, window_index) &&
           fullscreen_slot_tree_fits(wm, tree, right, options, node_index, window_index);
}

static void fullscreen_slot_restore_geometry(struct window_node *root, struct window_node *node,
                                             const struct fullscreen_slot_tree *before, int *index, bool zoom_persist)
{
    const struct fullscreen_slot_node *saved = &before->nodes[(*index)++];
    node->split = saved->split;
    node->child = saved->child;
    node->ratio = saved->ratio;
    if (zoom_persist) {
        node->zoom = saved->zoom == FULLSCREEN_SLOT_ZOOM_ROOT ? root :
                     saved->zoom == FULLSCREEN_SLOT_ZOOM_PARENT ? node->parent : NULL;
    }
    if (!window_node_is_leaf(node)) {
        fullscreen_slot_restore_geometry(root, node->left, before, index, zoom_persist);
        fullscreen_slot_restore_geometry(root, node->right, before, index, zoom_persist);
    }
}

struct window_node *view_restore_fullscreen_slot(struct space_manager *sm, struct window_manager *wm,
                                                 struct view *view, struct window *window, bool *space_unverified)
{
    *space_unverified = false;
    struct fullscreen_slot *slot = window->fullscreen_slot;
    if (!slot || !window->fullscreen_slot_exit_confirmed || view->layout != VIEW_BSP ||
        view->sid != slot->sid || view->fullscreen_slot_identity != slot->view_identity ||
        !view->uuid || !CFEqual(view->uuid, slot->uuid) || view->auto_balance != slot->auto_balance ||
        g_space_manager.window_zoom_persist != slot->zoom_persist ||
        window_manager_find_window(wm, window->id) != window) return NULL;
    struct fullscreen_slot_tree current = {0};
    if (!fullscreen_slot_read_tree(wm, view->root, view->root, &current) ||
        !fullscreen_slot_tree_matches(&slot->after, &current)) return NULL;
    struct window_node *anchor = fullscreen_slot_find_anchor(view->root, slot->anchor_path);
    if (!anchor) return NULL;

    bool fit = sm->split_overflow == SPLIT_OVERFLOW_STACK;
    bool requires_geometry = fit || view_check_flag(view, VIEW_BSP_GEOMETRY_PENDING);
    struct area root_area = {0};
    if (requires_geometry) {
        root_area = view_bsp_root_area(view);
        if (!view_bsp_fit_has_area(root_area)) return NULL;
    }
    if (fit) {
        // Exact recovery must prove every reconstructed tile fits. Otherwise the
        // regular admission path can select a different split or stack and defer geometry.
        struct view_bsp_fit_options options = {
            .minimum = CGSizeMake(sm->minimum_tile_width, sm->minimum_tile_height),
            .split_ratio = view->split_ratio, .gap = window_node_get_gap(view), .now = window_constraints_now(),
        };
        int node_index = 0, window_index = 0;
        if (!fullscreen_slot_tree_fits(wm, &slot->before, root_area, &options, &node_index, &window_index)) return NULL;
    }

    // The target Space may have come from window_space's current-display fallback.
    *space_unverified = !space_is_user(view->sid) || !window_is_on_space(window->id, view->sid);
    if (*space_unverified || !window_manager_window_has_ax_identity(wm, window)) return NULL;
    if (slot->side == CHILD_NONE) {
        int count = anchor->window_count;
        int index = slot->stack_index;
        if (!window_node_is_leaf(anchor) || count == NODE_MAX_WINDOW_COUNT || index < 0 || index > count) return NULL;
        uint32_t prev_order_head = anchor->window_order[0];
        memmove(anchor->window_list + index + 1, anchor->window_list + index,
                sizeof(uint32_t) * (count - index));
        anchor->window_list[index] = window->id;
        memmove(anchor->window_order + 1, anchor->window_order, sizeof(uint32_t) * count);
        anchor->window_order[0] = window->id;
        ++anchor->window_count;
        insert_feedback_rekey(anchor, prev_order_head);
    } else {
        struct view_insertion_plan plan = {0};
        if (!view_prepare_split(&plan)) return NULL;
        struct window_node *added = plan.left, *moved = plan.right;
        *moved = *anchor;
        moved->feedback_window = (struct feedback_window) {0};
        insert_feedback_adopt(moved, anchor);
        moved->parent = anchor;
        if (moved->left) moved->left->parent = moved;
        if (moved->right) moved->right->parent = moved;
        added->parent = anchor;
        added->window_list[0] = added->window_order[0] = window->id;
        added->window_count = 1;
        anchor->left = slot->side == CHILD_FIRST ? added : moved;
        anchor->right = slot->side == CHILD_SECOND ? added : moved;
        anchor->insert_dir = 0;
        anchor->window_count = 0;
        anchor->zoom = NULL;
    }

    // Even for a stack restore, the usable display bounds may have changed.
    bool only_stack = slot->side == CHILD_NONE && !view_is_dirty(view) && !view_is_invalid(view);
    struct area other_areas[FULLSCREEN_SLOT_MAX_NODES];
    if (only_stack) {
        int i = 0;
        for (struct window_node *leaf = window_node_find_first_leaf(view->root); leaf; leaf = window_node_find_next_leaf(leaf)) {
            if (leaf == anchor) continue;
            other_areas[i++] = leaf->zoom ? leaf->zoom->area : leaf->area;
        }
    }

    // Undo the removal's rebalance without rebalancing unrelated splits again.
    int index = 0;
    fullscreen_slot_restore_geometry(view->root, view->root, &slot->before, &index, slot->zoom_persist);
    assert(index == slot->before.node_count);
    view_clear_flag(view, VIEW_SINGLE_WINDOW_ZOOM);
    // Commit the same display bounds used for the fit proof rather than sampling them again.
    if (requires_geometry) view_apply_bsp_fit_geometry(view, root_area);
    else view_update(view);
    if (only_stack) {
        int i = 0;
        for (struct window_node *leaf = window_node_find_first_leaf(view->root); leaf; leaf = window_node_find_next_leaf(leaf)) {
            if (leaf == anchor) continue;
            struct area before = other_areas[i++];
            struct area after = leaf->zoom ? leaf->zoom->area : leaf->area;
            if (before.x != after.x || before.y != after.y || before.w != after.w || before.h != after.h) {
                only_stack = false;
                break;
            }
        }
    }
    return only_stack ? anchor : view->root;
}

uint32_t *view_find_window_list(struct view *view, int *window_count)
{
    *window_count = 0;

    int capacity = 13;
    uint32_t *window_list = ts_alloc_list(uint32_t, capacity);

    for (struct window_node *node = window_node_find_first_leaf(view->root); node; node = window_node_find_next_leaf(node)) {
        while (*window_count + node->window_count > capacity) {
            window_list = ts_expand(window_list, sizeof(uint32_t) * capacity, sizeof(uint32_t) * capacity);
            capacity *= 2;
        }

        for (int i = 0; i < node->window_count; ++i) {
            window_list[(*window_count)++] = node->window_list[i];
        }
    }

    return window_list;
}

bool view_is_invalid(struct view *view)
{
    return !view_check_flag(view, VIEW_IS_VALID);
}

bool view_is_dirty(struct view *view)
{
    return view_check_flag(view, VIEW_IS_DIRTY);
}

#ifdef TESTS
void view_test_set_platform_ops(const struct view_test_platform_ops *ops)
{
    view_test_platform_ops = ops ? *ops : (struct view_test_platform_ops) { 0 };
}
#endif

bool view_space_is_visible(uint64_t sid)
{
#ifdef TESTS
    if (view_test_platform_ops.space_is_visible) {
        return view_test_platform_ops.space_is_visible(sid, view_test_platform_ops.context);
    }
#endif
    return space_is_visible(sid);
}

static bool view_can_flush(struct view *view)
{
    if (!view_space_is_visible(view->sid)) return false;
    if (view_requires_bsp_fit_geometry(view) &&
        (view_is_invalid(view) || view_check_flag(view, VIEW_BSP_GEOMETRY_PENDING))) {
        view_update(view);
        return !view_is_invalid(view);
    }
    return true;
}

void view_flush_node(struct view *view, struct window_node *node)
{
    if (node != view->root && view_requires_bsp_fit_geometry(view) &&
        (view_is_invalid(view) || view_check_flag(view, VIEW_BSP_GEOMETRY_PENDING))) node = view->root;
    if (view_can_flush(view)) {
#ifdef TESTS
        if (view_test_platform_ops.flush_windows) {
            view_test_platform_ops.flush_windows(node, view_test_platform_ops.context);
        } else
#endif
        window_node_flush(node);
        view_clear_flag(view, VIEW_IS_DIRTY);
    } else {
        view_set_flag(view, VIEW_IS_DIRTY);
    }
}

void view_flush(struct view *view)
{
    view_flush_node(view, view->root);
}

void view_flush_direct(struct view *view)
{
    if (view_can_flush(view)) {
#ifdef TESTS
        if (view_test_platform_ops.flush_windows) {
            view_test_platform_ops.flush_windows(view->root, view_test_platform_ops.context);
        } else
#endif
        window_node_flush_direct(view->root);
        view_clear_flag(view, VIEW_IS_DIRTY);
    } else {
        view_set_flag(view, VIEW_IS_DIRTY);
    }
}

static int view_serialization_index(const struct view_serialization_context *context, uint64_t sid)
{
    if (context && cf_is_type(context->managed_display_spaces, CFArrayGetTypeID())) {
        return managed_space_index(context->managed_display_spaces, sid);
    }
    return space_manager_mission_control_index(sid);
}

static int view_serialization_display(const struct view_serialization_context *context, uint64_t sid)
{
    if (context && cf_is_type(context->managed_display_spaces, CFArrayGetTypeID()) &&
        cf_is_type(context->ordered_display_uuids, CFArrayGetTypeID())) {
        CFStringRef uuid = managed_space_display_identifier_for_space(context->managed_display_spaces, sid);
        int arrangement = display_manager_display_uuid_arrangement(context->ordered_display_uuids, uuid);
        if (arrangement) return arrangement;
    }
    return display_manager_display_id_arrangement(space_display_id(sid));
}

static bool view_serialization_is_visible(const struct view_serialization_context *context, uint64_t sid)
{
    bool visible = false;
    if (context && managed_space_is_visible(context->managed_display_spaces, sid, &visible)) return visible;
    return space_is_visible(sid);
}

void view_serialize(FILE *rsp, struct view *view, uint64_t flags)
{
    view_serialize_with_context(rsp, view, flags, NULL);
}

void view_serialize_with_context(FILE *rsp, struct view *view, uint64_t flags,
                                 const struct view_serialization_context *context)
{
    TIME_FUNCTION;

    if (flags == 0x0) flags |= ~flags;

    bool did_output = false;
    fprintf(rsp, "{\n");

    if (flags & SPACE_PROPERTY_ID) {
        fprintf(rsp, "\t\"id\":%" PRIu64, view->sid);
        did_output = true;
    }

    if (flags & SPACE_PROPERTY_UUID) {
        if (did_output) fprintf(rsp, ",\n");

        char *uuid = ts_cfstring_copy(view->uuid);
        fprintf(rsp, "\t\"uuid\":\"%s\"", uuid ? uuid : "<unknown>");
        did_output = true;
    }

    if (flags & SPACE_PROPERTY_INDEX) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"index\":%d", view_serialization_index(context, view->sid));
        did_output = true;
    }

    if (flags & SPACE_PROPERTY_LABEL) {
        if (did_output) fprintf(rsp, ",\n");

        struct space_label *space_label = space_manager_get_label_for_space(&g_space_manager, view->sid);
        char *label = space_label ? space_label->label : NULL;
        char *escaped_label = label ? ts_string_escape(label) : NULL;
        fprintf(rsp, "\t\"label\":\"%s\"", escaped_label ? escaped_label : label ? label : "");
        did_output = true;
    }

    if (flags & SPACE_PROPERTY_TYPE) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"type\":\"%s\"", view_type_str[view->layout]);
        did_output = true;
    }

    if (flags & SPACE_PROPERTY_DISPLAY) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"display\":%d", view_serialization_display(context, view->sid));
        did_output = true;
    }

    if (flags & SPACE_PROPERTY_WINDOWS) {
        if (did_output) fprintf(rsp, ",\n");

        int window_count = 0;
        bool available = false;
        uint64_t sid = view->sid;
        uint32_t *window_list = space_window_list_for_connection_with_status(&sid, 1, 0, &window_count, true, &available);
        if (!available) workspace_capture_incomplete();

        fprintf(rsp, "\t\"windows\":[");
        for (int i = 0; i < window_count; ++i) {
            if (i < window_count - 1) {
                fprintf(rsp, "%" PRIu32 ", ", window_list[i]);
            } else {
                fprintf(rsp, "%" PRIu32, window_list[i]);
            }
        }
        fprintf(rsp, "]");
        did_output = true;
    }

    if (flags & SPACE_PROPERTY_FIRST_WINDOW) {
        if (did_output) fprintf(rsp, ",\n");

        struct window_node *first_leaf = window_node_find_first_leaf(view->root);
        uint32_t wid = view_layout_is_tracks(view->layout) ? view_track_top_window(view, 0)
                     : first_leaf ? first_leaf->window_order[0] : 0;
        fprintf(rsp, "\t\"first-window\":%" PRIu32, wid);
        did_output = true;
    }

    if (flags & SPACE_PROPERTY_LAST_WINDOW) {
        if (did_output) fprintf(rsp, ",\n");

        struct window_node *last_leaf = window_node_find_last_leaf(view->root);
        uint32_t wid = view_layout_is_tracks(view->layout) ? view_track_top_window(view, view_track_count(view) - 1)
                     : last_leaf ? last_leaf->window_order[0] : 0;
        fprintf(rsp, "\t\"last-window\":%" PRIu32, wid);
        did_output = true;
    }

    if (flags & SPACE_PROPERTY_HAS_FOCUS) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"has-focus\":%s", json_bool(view->sid == g_space_manager.current_space_id));
        did_output = true;
    }

    if (flags & SPACE_PROPERTY_IS_VISIBLE) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"is-visible\":%s", json_bool(view_serialization_is_visible(context, view->sid)));
        did_output = true;
    }

    if (flags & SPACE_PROPERTY_IS_FULLSCREEN) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"is-native-fullscreen\":%s", json_bool(space_is_fullscreen(view->sid)));
    }

    fprintf(rsp, "\n}");
}

static void window_node_clear_window_areas(struct window_node *node)
{
    node->has_window_areas = false;
    if (node->left) window_node_clear_window_areas(node->left);
    if (node->right) window_node_clear_window_areas(node->right);
}

static void view_update_accordion(struct view *view)
{
    struct window_node *root = view->root;
    int count = root->window_count;
    root->has_window_areas = count > 0;
    if (count <= 0) return;

    bool horizontal = view->layout == VIEW_ACCORDION_HORIZONTAL;
    double axis = horizontal ? root->area.w : root->area.h;
    if (!isfinite(axis) || axis < 0.0) axis = 0.0;

    if (count == 1) {
        root->window_area[0] = root->area;
        if (horizontal) {
            root->window_area[0].w = (float) axis;
        } else {
            root->window_area[0].h = (float) axis;
        }
        return;
    }
    double request = view->accordion_padding;
    if (!isfinite(request) || request < 0.0) request = 0.0;
    double strip = fmin(request, axis / (double) count);
    double computed_length = axis - strip * (double) (count - 1);
    float frame_length = (float) fmax(0.0, computed_length);
    if (!isfinite(frame_length) || frame_length < 0.0f) frame_length = 0.0f;

    double origin = horizontal ? root->area.x : root->area.y;
    double max_offset = fmax(0.0, axis - (double) frame_length);
    double max_origin = origin + max_offset;
    for (int i = 0; i < count; ++i) {
        double local_offset = fmin(strip * (double) i, max_offset);
        double computed_origin = origin + local_offset;
        float frame_origin = computed_origin > FLT_MAX ? FLT_MAX :
                             computed_origin < -FLT_MAX ? -FLT_MAX : (float) computed_origin;
        if ((double) frame_origin > max_origin) frame_origin = nextafterf(frame_origin, -INFINITY);
        if ((double) frame_origin < origin) frame_origin = nextafterf(frame_origin, INFINITY);

        struct area area = root->area;
        if (horizontal) {
            area.x = frame_origin;
            area.w = frame_length;
        } else {
            area.y = frame_origin;
            area.h = frame_length;
        }
        root->window_area[i] = area;
    }
}

enum view_type view_layout_for_name(const char *text, size_t length)
{
    for (enum view_type layout = VIEW_BSP; layout < VIEW_LAYOUT_COUNT; ++layout) {
        const char *name = view_type_str[layout];
        if (strlen(name) == length && memcmp(text, name, length) == 0) return layout;
    }
    return VIEW_DEFAULT;
}

bool view_track_weights_parse(const char *text, size_t length, struct view_track_weights *out)
{
    struct view_track_weights weights = {0};
    if (length == sizeof("default") - 1 && memcmp(text, "default", length) == 0) {
        *out = weights;
        return true;
    }
    size_t at = 0;
    for (int i = 0; i < NODE_MAX_WINDOW_COUNT; ++i) {
        while (at < length && (text[at] == ' ' || text[at] == '\t')) ++at;
        uint32_t weight = 0;
        while (at < length && text[at] >= '0' && text[at] <= '9') {
            uint32_t digit = (uint32_t) (text[at++] - '0');
            if (weight > (UINT32_MAX - digit) / 10) return false;
            weight = weight * 10 + digit;
        }
        if (!weight) return false;
        weights.values[i] = weight;
        while (at < length && (text[at] == ' ' || text[at] == '\t')) ++at;
        if (at == length) {
            *out = weights;
            return true;
        }
        if (text[at++] != ',') return false;
    }
    return false;
}

bool view_track_settings_equal(const struct view_track_settings *a, const struct view_track_settings *b)
{
    return a->limit == b->limit && memcmp(a->weights.values, b->weights.values, sizeof(a->weights.values)) == 0;
}

int view_track_count(const struct view *view)
{
    int limit = view->tracks.limit;
    int count = view->root->window_count;
    return limit > 0 && limit < count ? limit : count;
}

uint32_t view_track_top_window(const struct view *view, int track)
{
    int count = view_track_count(view);
    if (track < 0 || track >= count) return 0;
    if (track < count - 1 || count == view->root->window_count) return view->root->window_list[track];

    /* Only the last track can contain more than one window. Use its MRU head. */
    struct window_node *root = view->root;
    for (int i = 0; i < root->window_count; ++i) {
        uint32_t wid = root->window_order[i];
        if (view_track_index(view, wid) == track) return wid;
    }
    return root->window_list[track];
}

int view_track_index(const struct view *view, uint32_t wid)
{
    struct window_node *root = view->root;
    int count = view_track_count(view);
    for (int i = 0; i < root->window_count; ++i) {
        if (root->window_list[i] == wid) return i < count ? i : count - 1;
    }
    return -1;
}

int view_track_stack_start(const struct view *view, int window_index)
{
    int last_track = view_track_count(view) - 1;
    return last_track >= 0 && view->root->window_count - last_track > 1 &&
           window_index >= last_track && window_index < view->root->window_count ? last_track : -1;
}

static uint32_t view_track_weight(const struct view_track_weights *weights, int index)
{
    return weights->values[index] ? weights->values[index] : 1;
}

void view_strip_track_geometry(struct view *view, int count, double *start, double *widths)
{
    for (int i = 0; i < count; ++i) widths[i] = view->root->window_area[i].w;
    strip_track_starts(count, fmax(0, window_node_get_gap(view)), widths, start);
}

void view_strip_set_frames(struct view *view, int count, const double *start, const double *widths)
{
    struct window_node *root = view->root;
    for (int i = 0; i < root->window_count; ++i) {
        int slot = i < count ? i : count-1;
        root->window_area[i] = root->area;
        root->window_area[i].x += (float) start[slot];
        root->window_area[i].w = (float) widths[slot];
    }
}

enum strip_mode view_strip_center_mode(const struct view *view)
{
    const struct declarative_config_model *model = declarative_installed_model();
    return view->strip.mode ?: (model ? model->scrolling.mode : STRIP_INHERIT);
}

static void view_update_tracks(struct view *view)
{
    struct window_node *root = view->root;
    const struct view_track_weights *weights = &view->tracks.weights;
    int count = view_track_count(view);
    root->has_window_areas = count > 0;
    if (!count) return;

    if (view->layout == VIEW_SCROLLING) {
        const struct declarative_config_model *model = declarative_installed_model();
        struct strip_defaults defaults = model ? model->scrolling : (struct strip_defaults){0};
        int focus = view_track_index(view, g_window_manager.focused_window_id);
        int previous = view_track_index(view, view->strip_focus);
        if (focus < 0) focus = previous < 0 ? 0 : previous;
        if (previous < 0) previous = focus;
        unsigned pct[NODE_MAX_WINDOW_COUNT];
        double start[NODE_MAX_WINDOW_COUNT], widths[NODE_MAX_WINDOW_COUNT];
        for (int i = 0; i < count; ++i) {
            pct[i] = view->strip.fit == i+1 ? 100 : view->strip.widths[i];
            if (!pct[i] && strip_app_widths.count && root->window_list[i]) {
                struct window *w = window_manager_find_window(&g_window_manager, root->window_list[i]);
                if (w && w->application) {
                    NSString *bundle = [NSRunningApplication runningApplicationWithProcessIdentifier:w->application->pid].bundleIdentifier;
                    if (bundle) pct[i] = [strip_app_widths[bundle] unsignedIntValue];
                }
            }
            if (!pct[i]) pct[i] = view->strip.default_width ?: defaults.width;
        }
        view->strip_offset = strip_project(count,focus,previous,view_strip_center_mode(view),root->area.w,
            fmax(0,window_node_get_gap(view)),view->strip_offset,pct,start,widths);
        view->strip_focus = root->window_list[focus];
        view_strip_set_frames(view, count, start, widths);
        return;
    }

    bool columns = view->layout == VIEW_COLUMNS;
    double origin = columns ? root->area.x : root->area.y;
    double axis = columns ? root->area.w : root->area.h;
    double upper = origin + axis;
    float max_origin = (float) fmin(upper, FLT_MAX);
    if (max_origin > upper) max_origin = nextafterf(max_origin, -INFINITY);
    double minimum = fmin(1.0, axis / count);
    double gap = count > 1 ? fmin(fmax(0.0, window_node_get_gap(view)),
                                  fmax(0.0, axis - minimum * count) / (count - 1)) : 0.0;
    double available = axis - gap * (count - 1);
    uint64_t total_weight = 0, cumulative_weight = 0;
    for (int i = 0; i < count; ++i) total_weight += view_track_weight(weights, i);

    double start = 0.0;
    for (int i = 0; i < count; ++i) {
        int remaining = count - i - 1;
        cumulative_weight += view_track_weight(weights, i);
        /* Round cumulative boundaries, not individual sizes, and reserve room for later tracks. */
        double end = remaining ? fmin(available - remaining * minimum,
                                      fmax(start + minimum, round(available * (double) cumulative_weight / (double) total_weight)))
                               : available;
        /* Use the same representable edges for adjacent tracks; independent
           rounding of origins and widths can make the frames overlap. */
        float frame_origin = (float) fmin(max_origin, origin + (start + i * gap));
        double edge = remaining ? (float) fmin(max_origin, origin + (end + i * gap)) - origin : axis;
        double extent = fmax(0.0, edge - ((double) frame_origin - origin));
        float frame_extent = (float) fmin(extent, FLT_MAX);
        if (frame_extent > extent) frame_extent = nextafterf(frame_extent, 0.0f);

        struct area area = root->area;
        if (columns) {
            area.x = frame_origin;
            area.w = frame_extent;
        } else {
            area.y = frame_origin;
            area.h = frame_extent;
        }
        root->window_area[i] = area;
        start = end;
    }
    for (int i = count; i < root->window_count; ++i) root->window_area[i] = root->window_area[count-1];
}

void view_update(struct view *view)
{
    view->strip_panning = false;
    drop_overlay_invalidate(view);
#ifdef TESTS
    if (view_test_platform_ops.update_windows) {
        view_test_platform_ops.update_windows(view, view_test_platform_ops.context);
    } else {
#endif
        if (view_requires_bsp_fit_geometry(view)) {
            struct area area = view_bsp_root_area(view);
            if (!view_bsp_fit_has_area(area)) {
                view_defer_bsp_geometry(view);
                return;
            }
            view->root->area = area;
        } else {
            uint32_t did = space_display_id(view->sid);
            CGRect frame = display_bounds_constrained(did, false);
            view->root->area = view_layout_area(view, frame);

            if (view_layout_is_accordion(view->layout)) {
                float min_x = frame.origin.x, max_x = CGRectGetMaxX(frame);
                float min_y = frame.origin.y, max_y = CGRectGetMaxY(frame);
                float x = fminf(max_x, fmaxf(min_x, view->root->area.x));
                float y = fminf(max_y, fmaxf(min_y, view->root->area.y));
                float right = fminf(max_x, fmaxf(min_x, view->root->area.x + view->root->area.w));
                float bottom = fminf(max_y, fmaxf(min_y, view->root->area.y + view->root->area.h));
                view->root->area = (struct area) { x, y, fmaxf(0.0f, right - x), fmaxf(0.0f, bottom - y) };
            }
        }

        view_apply_single_window_width(view);

        window_node_clear_window_areas(view->root);
        if (view_layout_is_accordion(view->layout)) {
            view_update_accordion(view);
        } else if (view_layout_is_tracks(view->layout)) {
            view_update_tracks(view);
        } else {
            window_node_update(view, view->root);
        }
#ifdef TESTS
    }
#endif
    view_clear_flag(view, VIEW_BSP_GEOMETRY_PENDING);
    view_set_flag(view, VIEW_IS_VALID | VIEW_IS_DIRTY);
}

struct view *view_create(uint64_t sid)
{
    struct view *view = legacy_allocation_calloc(1, sizeof(struct view));
    if (!view) return NULL;

    view->root = legacy_allocation_calloc(1, sizeof(struct window_node));
    if (!view->root) {
        legacy_allocation_free(view);
        return NULL;
    }

    view->sid = sid;
#ifdef TESTS
    view->uuid = view_test_platform_ops.copy_space_uuid
        ? view_test_platform_ops.copy_space_uuid(sid, view_test_platform_ops.context)
        : SLSSpaceCopyName(g_connection, sid);
#else
    view->uuid = SLSSpaceCopyName(g_connection, sid);
#endif

    view_set_flag(view, VIEW_ENABLE_PADDING);
    view_set_flag(view, VIEW_ENABLE_GAP);

#ifdef TESTS
    bool is_user_space = view_test_platform_ops.space_is_user
        ? view_test_platform_ops.space_is_user(sid, view_test_platform_ops.context)
        : space_is_user(view->sid);
#else
    bool is_user_space = space_is_user(view->sid);
#endif
    if (is_user_space) {
        if (!view_check_flag(view, VIEW_LAYOUT))         view->layout         = g_space_manager.layout;
        if (!view_check_flag(view, VIEW_TOP_PADDING))    view->top_padding    = g_space_manager.top_padding;
        if (!view_check_flag(view, VIEW_BOTTOM_PADDING)) view->bottom_padding = g_space_manager.bottom_padding;
        if (!view_check_flag(view, VIEW_LEFT_PADDING))   view->left_padding   = g_space_manager.left_padding;
        if (!view_check_flag(view, VIEW_RIGHT_PADDING))  view->right_padding  = g_space_manager.right_padding;
        if (!view_check_flag(view, VIEW_WINDOW_GAP))     view->window_gap     = g_space_manager.window_gap;
        if (!view_check_flag(view, VIEW_ACCORDION_PADDING)) view->accordion_padding = g_space_manager.accordion_padding;
        view->tracks = g_space_manager.tracks;
        if (!view_check_flag(view, VIEW_SINGLE_WINDOW_MAX_WIDTH)) view->single_window_max_width = g_space_manager.single_window_max_width;
        if (!view_check_flag(view, VIEW_SINGLE_WINDOW_MIN_WIDTH)) view->single_window_min_width = g_space_manager.single_window_min_width;
        if (!view_check_flag(view, VIEW_SINGLE_WINDOW_WIDTH_RATIO)) view->single_window_width_ratio = g_space_manager.single_window_width_ratio;
        if (!view_check_flag(view, VIEW_AUTO_BALANCE))   view->auto_balance   = g_space_manager.auto_balance;
        if (!view_check_flag(view, VIEW_SPLIT_RATIO))    view->split_ratio    = g_space_manager.split_ratio;
        if (!view_check_flag(view, VIEW_SPLIT_TYPE))     view->split_type     = g_space_manager.split_type;
        view_update(view);
    } else {
        view->layout = VIEW_FLOAT;
    }

    return view;
}

void view_clear(struct view *view)
{
    view->fullscreen_slot_identity = 0;
    view_clear_flag(view, VIEW_SINGLE_WINDOW_ZOOM);
    if (view->root) {
        if (view->root->left)  window_node_destroy(view->root->left);
        if (view->root->right) window_node_destroy(view->root->right);

        for (int i = 0; i < view->root->window_count; ++i) {
            window_manager_remove_managed_window(&g_window_manager, view->root->window_list[i]);
        }

        insert_feedback_destroy(view->root);
        memset(view->root, 0, sizeof(struct window_node));
        view_update(view);
    }
}

void view_destroy(struct view *view)
{
    drop_overlay_invalidate(view);
    if (view->root) {
        window_node_destroy(view->root);
    }

    if (view->uuid) {
        CFRelease(view->uuid);
    }
}

#include "drop_projection.c"
#include "drop_overlay.c"
