TEST_FUNC(drop_preview_draws_at_display_relative_coordinates,
{
    uint8_t pixels[100 * 100 * 4] = {0};
    CGColorSpaceRef rgb = CGColorSpaceCreateDeviceRGB();
    CGContextRef ctx = CGBitmapContextCreate(pixels, 100, 100, 8, 400, rgb,
                                             kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
    CGColorSpaceRelease(rgb);
    struct drop_canvas canvas = { .bounds = CGRectMake(-200, 20, 100, 100) };
    canvas.overlay.feedback_window.context = ctx;
    TEST_OVERRIDE(g_window_manager.insert_feedback_color.a, 1.0f);
    TEST_OVERRIDE(g_window_manager.insert_feedback_width, 2.0f);
    drop_draw_rect(&canvas, CGRectMake(-150, 30, 40, 40), true);
    TEST_CHECK(pixels[(30 * 100 + 70) * 4 + 3] > 0, true);
    TEST_CHECK(pixels[(70 * 100 + 70) * 4 + 3], 0);
    TEST_CHECK(pixels[(30 * 100 + 20) * 4 + 3], 0);
    CGContextRelease(ctx);
    TEST_RESTORE(g_window_manager.insert_feedback_width);
    TEST_RESTORE(g_window_manager.insert_feedback_color.a);
    CGRect a = CGRectMake(0, 0, 600, 800), b = CGRectMake(600, 0, 600, 400);
    TEST_CHECK(CGRectEqualToRect(drop_interpolate(a, b, 0), a), true);
    TEST_CHECK(CGRectEqualToRect(drop_interpolate(a, b, 1), b), true);
    CGRect halfway = drop_interpolate(a, b, 0.5);
    TEST_CHECK(halfway.origin.x > 0 && halfway.origin.x < 600, true);
})

TEST_FUNC(drop_preview_stabilizes_edges_without_crossing_targets,
{
    struct mouse_state ms = { .preview_target = 42, .preview_action = MOUSE_DROP_ACTION_SWAP };
    struct window_node node = { .window_count = 1 };
    struct window target = { .id = 42, .frame = CGRectMake(0, 0, 400, 400) };
    TEST_CHECK(mouse_drag_choice(&ms, &node, &target, CGPointMake(98, 200)), MOUSE_DROP_ACTION_SWAP);
    TEST_CHECK(mouse_drag_choice(&ms, &node, &target, CGPointMake(90, 200)), MOUSE_DROP_ACTION_WARP_LEFT);
    ms.preview_action = MOUSE_DROP_ACTION_WARP_LEFT;
    TEST_CHECK(mouse_drag_choice(&ms, &node, &target, CGPointMake(101, 200)), MOUSE_DROP_ACTION_WARP_LEFT);
    target.id++;
    TEST_CHECK(mouse_drag_choice(&ms, &node, &target, CGPointMake(101, 200)), MOUSE_DROP_ACTION_SWAP);
})

static struct area drop_test_full_bounds(struct view *view, void *context)
{
    return (struct area) {-1000, 30, 1000, 700};
}

static void drop_test_update(struct view *view, void *context) {}

TEST_FUNC(drop_projection_tracks_nested_swaps_rebalance_and_empty_displays,
{
    struct window drag = { .id = 1 };
    struct window_node root = { .area = {0, 0, 1200, 800}, .split = SPLIT_Y, .ratio = 0.5f };
    struct window_node pair = { .parent = &root, .area = {600, 0, 600, 800}, .split = SPLIT_X, .ratio = 0.5f };
    struct window_node a = { .parent = &root, .area = {0, 0, 600, 800}, .window_count = 1, .window_list = {1}, .window_order = {1} };
    struct window_node b = { .parent = &pair, .area = {600, 0, 600, 400}, .window_count = 1, .window_list = {2}, .window_order = {2} };
    struct window_node c = { .parent = &pair, .area = {600, 400, 600, 400}, .window_count = 1, .window_list = {3}, .window_order = {3} };
    root.left = &a; root.right = &pair;
    pair.left = &b; pair.right = &c;
    struct view view = { .root = &root, .layout = VIEW_BSP, .split_ratio = 0.5f, .auto_balance = SPLIT_X | SPLIT_Y };
    struct drop_projection plan = {0};
    TEST_CHECK(drop_project(&view, &view, &drag, 2, MOUSE_DROP_ACTION_WARP_RIGHT, &plan), true);
    TEST_CHECK(CGRectEqualToRect(plan.destination, CGRectMake(600, 0, 600, 400)), true);
    TEST_CHECK(plan.count, 2);
    TEST_CHECK(CGRectEqualToRect(plan.affected[1].frame, CGRectMake(0, 400, 1200, 400)), true);
    TEST_CHECK(drop_project(&view, &view, &drag, 2, MOUSE_DROP_ACTION_STACK, &plan), true);
    TEST_CHECK(CGRectEqualToRect(plan.destination, CGRectMake(0, 0, 1200, 400)), true);
    drag.id = 2;
    TEST_CHECK(drop_project(&view, &view, &drag, 3, MOUSE_DROP_ACTION_WARP_TOP, &plan), true);
    TEST_CHECK(plan.action, MOUSE_DROP_ACTION_SWAP);
    TEST_CHECK(CGRectEqualToRect(plan.destination, CGRectMake(600, 400, 600, 400)), true);
    TEST_CHECK(plan.count, 1);
    TEST_CHECK(CGRectEqualToRect(plan.affected[0].frame, CGRectMake(600, 0, 600, 400)), true);
    struct window_node empty = { .area = {-1000, 30, 1000, 700} };
    struct view dst = { .layout = VIEW_BSP, .root = &empty, .single_window_max_width = 800 };
    TEST_CHECK(drop_project(&view, &dst, &drag, 0, MOUSE_DROP_ACTION_NONE, &plan), true);
    TEST_CHECK(CGRectEqualToRect(plan.destination, CGRectMake(-900, 30, 800, 700)), true);
    TEST_CHECK(plan.count, 1);
    TEST_CHECK(CGRectEqualToRect(plan.affected[0].frame, CGRectMake(600, 0, 600, 800)), true);
    TEST_CHECK(drop_project(&view, &view, &drag, 0, MOUSE_DROP_ACTION_NONE, &plan), false);
    TEST_CHECK(root.right == &pair && pair.left == &b && pair.right == &c, true);
    TEST_CHECK(empty.window_count, 0);
    TEST_CHECK(b.window_list[0], 2U);

    TEST_OVERRIDE(view_test_platform_ops.bsp_root_area, drop_test_full_bounds);
    TEST_OVERRIDE(view_test_platform_ops.update_windows, drop_test_update);
    empty.window_count = 1;
    empty.window_list[0] = empty.window_order[0] = 4;
    empty.insert_dir = STACK;
    empty.area = (struct area) {-900, 30, 800, 700};
    view.sid = 101;
    dst.sid = 202;
    TEST_CHECK(drop_project(&view, &dst, &drag, 4, MOUSE_DROP_ACTION_WARP_BOTTOM, &plan), true);
    TEST_CHECK(CGRectEqualToRect(plan.destination, CGRectMake(-1000, 30, 1000, 700)), true);
    TEST_CHECK(drop_overlay_show(&view, &dst, &plan), true);
    TEST_CHECK(drop_overlay.canvas[0].sid, dst.sid);
    TEST_CHECK(drop_overlay.canvas[1].sid, view.sid);
    view_update(&view);
    TEST_CHECK(drop_overlay.active, false);
    drop_overlay_clear();
    TEST_RESTORE(view_test_platform_ops.update_windows);
    TEST_RESTORE(view_test_platform_ops.bsp_root_area);
})

#include "layout_properties.c"
