TEST_FUNC(bsp_split_areas_preserve_truncation_and_handle_extreme_geometry,
{
    struct area parent = { .x = 10.0f, .y = 20.0f, .w = 101.0f, .h = 81.0f };
    struct area view_left, view_right;
    struct window_node declarative_left = {0}, declarative_right = {0};
    struct window_node node = {
        .area = parent,
        .left = &declarative_left,
        .right = &declarative_right,
        .split = SPLIT_Y,
        .ratio = 0.3f
    };

    area_make_pair(SPLIT_Y, 7, 0.3f, &parent, &view_left, &view_right);
    declarative_space_split_areas(&node, 7);
    TEST_CHECK(view_left.w, 28.0f);
    TEST_CHECK(view_right.w, 65.0f);
    TEST_CHECK(view_right.x, 45.0f);
    TEST_CHECK(declarative_left.area.w, view_left.w);
    TEST_CHECK(declarative_right.area.w, view_right.w);
    TEST_CHECK(declarative_right.area.x, view_right.x);

    node.split = SPLIT_X;
    node.ratio = 0.3f;
    area_make_pair(SPLIT_X, 7, 0.3f, &parent, &view_left, &view_right);
    declarative_space_split_areas(&node, 7);
    TEST_CHECK(view_left.h, 22.0f);
    TEST_CHECK(view_right.h, 51.0f);
    TEST_CHECK(view_right.y, 49.0f);
    TEST_CHECK(declarative_left.area.h, view_left.h);
    TEST_CHECK(declarative_right.area.h, view_right.h);
    TEST_CHECK(declarative_right.area.y, view_right.y);

    const enum window_node_split splits[] = { SPLIT_Y, SPLIT_X };
    const int gaps[] = { INT_MIN, INT_MAX };
    const float ratios[] = { 0.9f, 0.1f };
    for (int i = 0; i < 2; ++i) {
        parent = (struct area) {
            .x = 100.0f,
            .y = 200.0f,
            .w = (float) (1920.0 - view_padding_sum(INT_MIN, INT_MIN)),
            .h = (float) (1080.0 - view_padding_sum(INT_MIN, INT_MIN))
        };
        node.area = parent;
        node.split = splits[i];
        node.ratio = ratios[i];

        area_make_pair(splits[i], gaps[i], ratios[i], &parent, &view_left, &view_right);
        declarative_space_split_areas(&node, gaps[i]);

        TEST_CHECK(isfinite(view_left.x) && isfinite(view_left.y) &&
                   isfinite(view_left.w) && isfinite(view_left.h), true);
        TEST_CHECK(isfinite(view_right.x) && isfinite(view_right.y) &&
                   isfinite(view_right.w) && isfinite(view_right.h), true);
        TEST_CHECK(declarative_left.area.x, view_left.x);
        TEST_CHECK(declarative_left.area.y, view_left.y);
        TEST_CHECK(declarative_left.area.w, view_left.w);
        TEST_CHECK(declarative_left.area.h, view_left.h);
        TEST_CHECK(declarative_right.area.x, view_right.x);
        TEST_CHECK(declarative_right.area.y, view_right.y);
        TEST_CHECK(declarative_right.area.w, view_right.w);
        TEST_CHECK(declarative_right.area.h, view_right.h);

        float available = (splits[i] == SPLIT_Y ? parent.w : parent.h) - (float) gaps[i];
        float expected_left = truncf(available * ratios[i]);
        float expected_right = truncf(available * (1.0f - ratios[i]));
        float expected_offset = truncf(available * ratios[i] + 0.5f) + (float) gaps[i];
        if (splits[i] == SPLIT_Y) {
            TEST_CHECK(view_left.w, expected_left);
            TEST_CHECK(view_right.w, expected_right);
            TEST_CHECK(view_right.x, parent.x + expected_offset);
        } else {
            TEST_CHECK(view_left.h, expected_left);
            TEST_CHECK(view_right.h, expected_right);
            TEST_CHECK(view_right.y, parent.y + expected_offset);
        }

        struct area repeated_left, repeated_right;
        area_make_pair(splits[i], gaps[i], ratios[i], &parent, &repeated_left, &repeated_right);
        TEST_CHECK(repeated_left.x, view_left.x);
        TEST_CHECK(repeated_left.y, view_left.y);
        TEST_CHECK(repeated_left.w, view_left.w);
        TEST_CHECK(repeated_left.h, view_left.h);
        TEST_CHECK(repeated_right.x, view_right.x);
        TEST_CHECK(repeated_right.y, view_right.y);
        TEST_CHECK(repeated_right.w, view_right.w);
        TEST_CHECK(repeated_right.h, view_right.h);
    }

    parent = (struct area) { .x = 0, .y = 0, .w = 100, .h = 80 };
    area_make_pair(SPLIT_Y, 1000, 0.5f, &parent, &view_left, &view_right);
    TEST_CHECK(view_left.w, 0.0f);
    TEST_CHECK(view_right.w, 0.0f);
    TEST_CHECK(view_left.w >= 0.0f && view_right.w >= 0.0f, true);
});

TEST_FUNC(single_window_width_ratio_scales_and_combines_with_absolute_ceiling,
{
    const struct area full = { .x = 100.0f, .y = 20.0f, .w = 3000.0f, .h = 1200.0f };
    struct window_node root = {
        .area = full, .window_count = 1, .window_list = { 7 }, .window_order = { 7 }
    };
    struct view view = {
        .layout = VIEW_BSP, .root = &root, .single_window_max_width = 1600,
        .single_window_width_ratio = 1.0f
    };

    view_apply_single_window_width(&view);
    TEST_CHECK(root.area.x, 800.0f);
    TEST_CHECK(root.area.y, full.y);
    TEST_CHECK(root.area.w, 1600.0f);
    TEST_CHECK(root.area.h, full.h);

    root.area = full;
    view.single_window_max_width = 4000;
    view_apply_single_window_width(&view);
    TEST_CHECK(memcmp(&root.area, &full, sizeof(full)), 0);

    root.area = full;
    view.single_window_max_width = 0;
    view_apply_single_window_width(&view);
    TEST_CHECK(memcmp(&root.area, &full, sizeof(full)), 0);

    root.area = full;
    view.single_window_width_ratio = 0.8f;
    view_apply_single_window_width(&view);
    TEST_CHECK(fabsf(root.area.x - 400.0f) < 0.001f, true);
    TEST_CHECK(root.area.w, 2400.0f);

    view.single_window_min_width = 1200;
    root.area = (struct area) { .x = 0.0f, .y = 20.0f, .w = 1280.0f, .h = 800.0f };
    view_apply_single_window_width(&view);
    TEST_CHECK(root.area.x, 40.0f);
    TEST_CHECK(root.area.w, 1200.0f);

    root.area = (struct area) { .x = 0.0f, .y = 20.0f, .w = 1024.0f, .h = 768.0f };
    view_apply_single_window_width(&view);
    TEST_CHECK(root.area.x, 0.0f);
    TEST_CHECK(root.area.w, 1024.0f);

    root.area = (struct area) { .x = 0.0f, .y = 20.0f, .w = 1440.0f, .h = 900.0f };
    view_apply_single_window_width(&view);
    TEST_CHECK(root.area.x, 120.0f);
    TEST_CHECK(root.area.w, 1200.0f);

    root.area = (struct area) { .x = 0.0f, .y = 20.0f, .w = 3440.0f, .h = 1440.0f };
    view_apply_single_window_width(&view);
    TEST_CHECK(fabsf(root.area.x - 344.0f) < 0.001f, true);
    TEST_CHECK(fabsf(root.area.w - 2752.0f) < 0.001f, true);

    root.area = full;
    view.single_window_max_width = 1600;
    view_apply_single_window_width(&view);
    TEST_CHECK(root.area.x, 800.0f);
    TEST_CHECK(root.area.w, 1600.0f);

    root.area = full;
    view.single_window_min_width = 2000;
    view_apply_single_window_width(&view);
    TEST_CHECK(root.area.x, 600.0f);
    TEST_CHECK(root.area.w, 2000.0f);
    view.single_window_min_width = 1200;

    root.area = full;
    root.window_count = 2;
    view_apply_single_window_width(&view);
    TEST_CHECK(memcmp(&root.area, &full, sizeof(full)), 0);

    root.window_count = 1;
    view.layout = VIEW_FLOAT;
    view_apply_single_window_width(&view);
    TEST_CHECK(memcmp(&root.area, &full, sizeof(full)), 0);

    view.layout = VIEW_ACCORDION_HORIZONTAL;
    view_apply_single_window_width(&view);
    view_update_accordion(&view);
    TEST_CHECK(root.window_area[0].x, 800.0f);
    TEST_CHECK(root.window_area[0].w, 1600.0f);
    TEST_CHECK(root.window_area[0].h, full.h);

    view.layout = VIEW_BSP;
    root.area.w = NAN;
    view_apply_single_window_width(&view);
    TEST_CHECK(isnan(root.area.w), true);
});

struct single_window_lifecycle_context
{
    struct area full;
    int updates;
};

static void single_window_lifecycle_update(struct view *view, void *context)
{
    struct single_window_lifecycle_context *state = context;
    ++state->updates;
    view->root->area = state->full;
    view_apply_single_window_width(view);
    if (!window_node_is_leaf(view->root)) window_node_update(view, view->root);
}

static struct area bsp_fit_test_root_area(struct view *view, void *context)
{
    return context ? *(struct area *) context : view->root->area;
}

TEST_FUNC(bsp_fit_automatic_orientation_gap_ratio_and_legacy_placement,
{
    struct space_manager saved = g_space_manager;
    g_space_manager.window_placement = CHILD_SECOND;
    struct space_manager sm = { .split_overflow = SPLIT_OVERFLOW_STACK, .minimum_tile_width = 450,
                                .minimum_tile_height = 250, .window_placement = CHILD_SECOND };
    struct window incoming = { .id = 2 };
    struct view_test_platform_ops ops = { .bsp_root_area = bsp_fit_test_root_area };
    view_test_set_platform_ops(&ops);
    struct window_node root = { .area = {0, 0, 1000, 700}, .window_count = 1,
                                .window_list = { 1 }, .window_order = { 1 } };
    struct view view = { .root = &root, .layout = VIEW_BSP, .split_type = SPLIT_Y,
                         .split_ratio = 0.4f, .window_gap = 50, .flags = VIEW_ENABLE_GAP };
    TEST_CHECK(view_add_window_node_automatically(&view, &incoming, 1, &sm) == &root, true);
    TEST_CHECK(root.split, SPLIT_X);
    TEST_CHECK(root.left->area.h, 260.0f);
    TEST_CHECK(root.right->area.h, 390.0f);
    TEST_CHECK(root.right->window_list[0], 2u);
    window_node_destroy(root.left);
    window_node_destroy(root.right);

    root.left = root.right = NULL;
    root.split = SPLIT_NONE;
    root.window_count = 1;
    root.window_list[0] = root.window_order[0] = 1;
    sm.split_overflow = SPLIT_OVERFLOW_SPLIT;
    TEST_CHECK(view_add_window_node_automatically(&view, &incoming, 1, &sm) == &root, true);
    TEST_CHECK(root.split, SPLIT_Y);
    TEST_CHECK(root.left->area.w, 380.0f);
    window_node_destroy(root.left);
    window_node_destroy(root.right);
    view_test_set_platform_ops(NULL);
    g_space_manager = saved;
});

TEST_FUNC(bsp_fit_stacks_when_splitting_cannot_fit_and_falls_back_when_full,
{
    struct space_manager saved = g_space_manager;
    g_space_manager.window_placement = CHILD_SECOND;
    struct space_manager sm = { .split_overflow = SPLIT_OVERFLOW_STACK, .minimum_tile_width = 650,
                                .minimum_tile_height = 450, .window_placement = CHILD_SECOND };
    struct view_test_platform_ops ops = { .bsp_root_area = bsp_fit_test_root_area };
    view_test_set_platform_ops(&ops);
    struct window_node root = { .area = {0, 0, 600, 400}, .window_count = 1,
                                .window_list = { 1 }, .window_order = { 1 } };
    struct view view = { .root = &root, .layout = VIEW_BSP, .split_ratio = 0.5f, .split_type = SPLIT_AUTO };
    struct window incoming = { .id = NODE_MAX_WINDOW_COUNT + 1 };
    if (view_add_window_node_automatically(&view, &incoming, 1, &sm) != &root || root.left) {
        TEST_CHECK(root.left == NULL, true);
        if (root.left) window_node_destroy(root.left);
        if (root.right) window_node_destroy(root.right);
    } else {
        TEST_CHECK(root.window_count, 2);
        TEST_CHECK(root.window_order[0], incoming.id);
        for (int i = 0; i < NODE_MAX_WINDOW_COUNT; ++i) root.window_list[i] = root.window_order[i] = (uint32_t) i + 1;
        root.window_count = NODE_MAX_WINDOW_COUNT;
        TEST_CHECK(view_add_window_node_automatically(&view, &incoming, 1, &sm) == &root, true);
        TEST_CHECK(root.left != NULL, true);
        TEST_CHECK(root.left->window_count, NODE_MAX_WINDOW_COUNT);
        TEST_CHECK(root.right->window_count, 1);
        window_node_destroy(root.left);
        window_node_destroy(root.right);
    }
    view_test_set_platform_ops(NULL);
    g_space_manager = saved;
});

TEST_FUNC(bsp_fit_uses_stable_leaf_order_and_preserves_explicit_insertion,
{
    struct space_manager saved = g_space_manager;
    g_space_manager.window_placement = CHILD_SECOND;
    struct space_manager sm = { .split_overflow = SPLIT_OVERFLOW_STACK, .minimum_tile_width = 400,
                                .minimum_tile_height = 340 };
    struct view_test_platform_ops ops = { .bsp_root_area = bsp_fit_test_root_area };
    view_test_set_platform_ops(&ops);
    struct window_node root = { .area = {0, 0, 1200, 1000}, .split = SPLIT_X, .ratio = 0.7f };
    struct window_node top = { .parent = &root, .split = SPLIT_Y, .ratio = 0.5f };
    struct window_node left = { .parent = &top, .window_count = 1, .window_list = { 1 }, .window_order = { 1 } };
    struct window_node right = { .parent = &top, .window_count = 1, .window_list = { 2 }, .window_order = { 2 } };
    struct window_node bottom = { .parent = &root, .window_count = 1, .window_list = { 3 }, .window_order = { 3 } };
    top.left = &left; top.right = &right;
    root.left = &top; root.right = &bottom;
    struct view view = { .root = &root, .layout = VIEW_BSP, .split_ratio = 0.5f, .split_type = SPLIT_Y };
    window_node_update(&view, &root);
    struct window incoming = { .id = 4 };
    TEST_CHECK(view_add_window_node_automatically(&view, &incoming, 3, &sm) == &root, true);
    TEST_CHECK(left.split, SPLIT_X);
    TEST_CHECK(view_find_window_node(&view, 4) == left.right, true);
    TEST_CHECK(right.window_count, 1);
    TEST_CHECK(bottom.window_count, 1);
    window_node_destroy(left.left);
    window_node_destroy(left.right);
    left.left = left.right = NULL;
    left.window_count = 1;
    left.window_list[0] = left.window_order[0] = 1;

    bottom.insert_dir = DIR_EAST;
    bottom.split = SPLIT_Y;
    bottom.child = CHILD_SECOND;
    view.insertion_point = 3;
    TEST_CHECK(view_add_window_node_automatically(&view, &incoming, 2, &sm) == &bottom, true);
    TEST_CHECK(view.insertion_point, 0u);
    TEST_CHECK(bottom.insert_dir, 0);
    TEST_CHECK(view_find_window_node(&view, 4) == bottom.right, true);
    window_node_destroy(bottom.left);
    window_node_destroy(bottom.right);
    view_test_set_platform_ops(NULL);
    g_space_manager = saved;
});

static const struct window *bsp_fit_test_lookup(void *context, uint32_t wid)
{
    const struct window *window = context;
    return window->id == wid ? window : NULL;
}

TEST_FUNC(bsp_fit_uses_realized_balance_and_trusted_minima_of_stack_members,
{
    struct window_node root = { .split = SPLIT_Y, .ratio = 0.5f };
    struct window_node left = { .parent = &root, .window_count = 1, .window_list = { 1 } };
    struct window_node right = { .parent = &root, .window_count = 2, .window_list = { 2, 3 } };
    root.left = &left; root.right = &right;
    struct window incoming = { .id = 4 };
    struct window member = { .id = 3, .frame = { .size = { 500, 700 } } };
    struct view_bsp_fit_options options = {
        .root_area = {0, 0, 1000, 700}, .minimum = { 300, 300 },
        .placement = CHILD_SECOND, .split_type = SPLIT_Y, .split_ratio = 0.5f,
        .now = 1, .find_window = bsp_fit_test_lookup, .context = &member
    };
    struct view_bsp_fit_choice choice = view_bsp_fit_choose(&root, &left, &incoming, &options);
    TEST_CHECK(choice.leaf == &left, true);
    TEST_CHECK(choice.split, SPLIT_X); /* Unbalanced vertical split only gives 250 pt. */
    options.auto_balance = SPLIT_Y;
    choice = view_bsp_fit_choose(&root, &left, &incoming, &options);
    TEST_CHECK(choice.split, SPLIT_Y); /* With balance, all three columns get 333 pt. */

    struct window_constraint_observation observation = {
        .minimum = { 450, 100 }, .maximum = { 1000, 1000 }, .current = { 500, 700 }
    };
    window_constraints_update(&member.constraints, &observation, WINDOW_CONSTRAINT_SOURCE_ITERATOR,
                              &member.frame.size, options.now);
    options.minimum = CGSizeZero; /* Zero configured floors still use corroborated evidence. */
    choice = view_bsp_fit_choose(&root, &left, &incoming, &options);
    TEST_CHECK(choice.leaf == &left, true);
    TEST_CHECK(choice.split, SPLIT_X); /* Vertical would shrink the non-head stack member below 450 pt. */
    choice = view_bsp_fit_choose(&root, &right, &incoming, &options);
    TEST_CHECK(choice.leaf == &right, true);
    TEST_CHECK(choice.split, SPLIT_X);

    member.frame.size.width = 501; /* Cached state no longer corroborates the observation. */
    choice = view_bsp_fit_choose(&root, &left, &incoming, &options);
    TEST_CHECK(choice.split, SPLIT_Y);
});

TEST_FUNC(bsp_fit_restores_full_single_window_width_only_after_allocation_preflight,
{
    struct space_manager saved = g_space_manager;
    g_space_manager.window_placement = CHILD_SECOND;
    struct space_manager sm = { .split_overflow = SPLIT_OVERFLOW_STACK, .minimum_tile_width = 450,
                                .minimum_tile_height = 250 };
    struct area full = { .x = 10, .y = 20, .w = 1000, .h = 700 };
    struct view_test_platform_ops ops = { .bsp_root_area = bsp_fit_test_root_area, .context = &full };
    view_test_set_platform_ops(&ops);
    struct window_node root = { .area = full, .window_count = 1, .window_list = { 1 }, .window_order = { 1 } };
    struct view view = { .root = &root, .layout = VIEW_BSP, .split_type = SPLIT_AUTO, .split_ratio = 0.5f,
                         .single_window_width_ratio = 0.5f };
    view_apply_single_window_width(&view);
    struct window_node root_before = root;
    uint64_t flags_before = view.flags;
    size_t outstanding_before = legacy_allocation_test_outstanding();
    struct window incoming = { .id = 2 };
    for (int at = 1; at <= 2; ++at) {
        legacy_allocation_test_fail_at(at);
        TEST_CHECK(view_add_window_node_automatically(&view, &incoming, 1, &sm) == NULL, true);
        TEST_CHECK(memcmp(&root_before, &root, sizeof(root)), 0);
        TEST_CHECK(view.flags, flags_before);
        TEST_CHECK(legacy_allocation_test_outstanding(), outstanding_before);
    }
    legacy_allocation_test_reset();
    TEST_CHECK(view_add_window_node_automatically(&view, &incoming, 1, &sm) == &root, true);
    TEST_CHECK(root.split, SPLIT_Y);
    TEST_CHECK(root.area.w, full.w);
    TEST_CHECK(root.left->area.w, 500.0f);
    TEST_CHECK(root.right->area.x, 510.0f);
    window_node_destroy(root.left);
    window_node_destroy(root.right);
    view_test_set_platform_ops(NULL);
    g_space_manager = saved;
});

TEST_FUNC(bsp_fit_prefers_a_fitting_or_least_undersized_nonfull_stack,
{
    struct window_node root = { .split = SPLIT_Y, .ratio = 0.25f };
    struct window_node left = { .parent = &root, .window_count = 1 };
    struct window_node right = { .parent = &root, .window_count = 1 };
    root.left = &left; root.right = &right;
    struct view_bsp_fit_options options = { .root_area = {0, 0, 800, 600}, .minimum = { 400, 400 },
        .placement = CHILD_SECOND, .split_type = SPLIT_Y, .split_ratio = 0.5f };
    struct window incoming = { .id = 3 };
    struct view_bsp_fit_choice choice = view_bsp_fit_choose(&root, &left, &incoming, &options);
    TEST_CHECK(choice.stack && choice.leaf == &right, true);
    options.minimum.width = 900; /* No stack fits; minimize the deficit. */
    choice = view_bsp_fit_choose(&root, &left, &incoming, &options);
    TEST_CHECK(choice.stack && choice.leaf == &right, true);
    right.window_count = NODE_MAX_WINDOW_COUNT;
    choice = view_bsp_fit_choose(&root, &right, &incoming, &options);
    TEST_CHECK(choice.stack && choice.leaf == &left, true);
    options.root_area = (struct area) {0};
    choice = view_bsp_fit_choose(&root, &right, &incoming, &options);
    TEST_CHECK(choice.stack && choice.leaf == &left, true);
    left.window_count = NODE_MAX_WINDOW_COUNT;
    choice = view_bsp_fit_choose(&root, &right, &incoming, &options);
    TEST_CHECK(!choice.stack && !choice.leaf, true);
});

struct bsp_fit_tile_fixture
{
    struct window_node *flushed;
    int flushes;
    struct area bounds;
    float flushed_width;
};

static bool bsp_fit_test_visible(uint64_t sid, void *context)
{
    (void) context;
    return sid == 19;
}

static struct area bsp_fit_tile_bounds(struct view *view, void *context)
{
    (void) context;
    return view->root->area;
}

static void bsp_fit_test_flush(struct window_node *root, void *context)
{
    struct bsp_fit_tile_fixture *fixture = context;
    fixture->flushed = root;
    fixture->flushed_width = root->area.w;
    ++fixture->flushes;
}

TEST_FUNC(bsp_fit_space_manager_automatic_tile_flushes_the_balanced_tree,
{
    struct space_manager saved = g_space_manager;
    g_space_manager.window_placement = CHILD_SECOND;
    g_space_manager.split_overflow = SPLIT_OVERFLOW_STACK;
    struct bsp_fit_tile_fixture fixture = {0};
    struct view_test_platform_ops ops = {
        .bsp_root_area = bsp_fit_tile_bounds, .space_is_visible = bsp_fit_test_visible,
        .flush_windows = bsp_fit_test_flush, .context = &fixture
    };
    struct window_node root = { .area = {0, 0, 1000, 700}, .window_count = 1,
                                .window_list = { 1 }, .window_order = { 1 } };
    struct view view = { .sid = 19, .root = &root, .layout = VIEW_BSP, .auto_balance = SPLIT_Y,
                         .split_type = SPLIT_Y, .split_ratio = 0.5f };
    struct space_manager sm = { .split_overflow = SPLIT_OVERFLOW_STACK, .minimum_tile_width = 400,
                                .minimum_tile_height = 400 };
    view_test_set_platform_ops(&ops);
    table_init(&sm.view, 8, hash_view, compare_view);
    table_add(&sm.view, &view.sid, &view);
    struct window incoming = { .id = 2, .layer = LAYER_NORMAL };
    TEST_CHECK(space_manager_tile_window_on_space_with_insertion_point(&sm, &incoming, view.sid, 1) == &view, true);
    TEST_CHECK(root.left && root.right && root.right->area.w == 500.0f, true);
    TEST_CHECK(view_is_dirty(&view), true);
    space_manager_flush_tiled_window(&view, &incoming);
    TEST_CHECK(fixture.flushes, 1);
    TEST_CHECK(fixture.flushed == &root, true);
    TEST_CHECK(view_is_dirty(&view), false);
    table_free(&sm.view);
    if (root.left) window_node_destroy(root.left);
    if (root.right) window_node_destroy(root.right);
    view_test_set_platform_ops(NULL);
    g_space_manager = saved;
});

static struct area bsp_fit_retry_bounds(struct view *view, void *context)
{
    (void) view;
    return ((struct bsp_fit_tile_fixture *) context)->bounds;
}

TEST_FUNC(bsp_fit_tile_flushes_retry_invalid_geometry_without_applying_stale_frames,
{
    struct space_manager saved = g_space_manager;
    g_space_manager.split_overflow = SPLIT_OVERFLOW_STACK;
    g_space_manager.minimum_tile_width = 600;
    g_space_manager.minimum_tile_height = 400;
    table_init(&g_space_manager.view, 8, hash_view, compare_view);

    struct bsp_fit_tile_fixture fixture = {0};
    struct view_test_platform_ops ops = {
        .bsp_root_area = bsp_fit_retry_bounds, .space_is_visible = bsp_fit_test_visible,
        .flush_windows = bsp_fit_test_flush, .node_flush_observer = bsp_fit_test_flush, .context = &fixture
    };
    view_test_set_platform_ops(&ops);
    struct application application = {0};
    struct window incoming = { .id = 42, .application = &application, .is_root = true,
                               .rule_flags = WINDOW_RULE_MANAGED, .layer = LAYER_NORMAL };
    const struct area invalid_bounds[] = { {0}, {NAN, 0, 1000, 700}, {0, 0, INFINITY, 700} };
    for (int batched = 0; batched <= 1; ++batched) {
        for (size_t i = 0; i < array_count(invalid_bounds); ++i) {
            fixture = (struct bsp_fit_tile_fixture) { .bounds = invalid_bounds[i] };
            struct window_manager wm = { .purify_mode = PURIFY_DISABLED };
            table_init(&wm.window, 4, hash_wm, compare_wm);
            table_init(&wm.managed_window, 4, hash_wm, compare_wm);
            table_add(&wm.window, &incoming.id, &incoming);
            struct window_node root = { .area = {300, 0, 400, 700}, .window_count = 1,
                                        .window_list = {77}, .window_order = {77} };
            struct view view = { .sid = 19, .root = &root, .layout = VIEW_BSP,
                                 .flags = VIEW_IS_VALID, .single_window_max_width = 400, .split_ratio = 0.5f };
            struct window_node src_root = { .window_count = 1, .window_list = {42}, .window_order = {42} };
            struct view src = { .sid = 101, .layout = VIEW_BSP, .root = &src_root };
            uint32_t wids[] = {77, incoming.id};
            if (batched) {
                table_add(&wm.managed_window, &incoming.id, &src);
                TEST_CHECK(window_manager_reconcile_windows_on_space(&wm, &view, wids, 2, true), true);
            } else {
                table_add(&g_space_manager.view, &view.sid, &view);
                TEST_CHECK(window_manager_tile_window_on_space(&g_space_manager, &wm, &incoming, view.sid, 0, true),
                           MANAGED_WINDOW_SUCCESS);
                table_remove(&g_space_manager.view, &view.sid);
            }
            TEST_CHECK(window_manager_find_managed_window(&wm, &incoming), &view);
            TEST_CHECK(root.window_count, 2);
            TEST_CHECK(view_is_invalid(&view), true);
            TEST_CHECK(view_is_dirty(&view), true);
            TEST_CHECK(fixture.flushes, 0);

            event_loop_flush_active_view(&view);
            TEST_CHECK(view_is_dirty(&view), true);
            TEST_CHECK(fixture.flushes, 0);

            // Repeated flush attempts cannot consume the retry, even if fit is now disabled.
            g_space_manager.split_overflow = SPLIT_OVERFLOW_SPLIT;
            if (batched) TEST_CHECK(window_manager_reconcile_windows_on_space(&wm, &view, wids, 2, true), true);
            else space_manager_flush_tiled_window(&view, &incoming);
            TEST_CHECK(view_is_dirty(&view), true);
            TEST_CHECK(fixture.flushes, 0);

            fixture.bounds = (struct area) {0, 0, 1000, 700};
            if (batched) TEST_CHECK(window_manager_reconcile_windows_on_space(&wm, &view, wids, 2, true), true);
            else space_manager_flush_tiled_window(&view, &incoming);
            TEST_CHECK(fixture.flushes, 1);
            TEST_CHECK(fixture.flushed, &root);
            TEST_CHECK(fixture.flushed_width, 1000.0f);
            TEST_CHECK(view_is_invalid(&view), false);
            TEST_CHECK(view_is_dirty(&view), false);
            g_space_manager.split_overflow = SPLIT_OVERFLOW_STACK;
            table_free(&wm.managed_window);
            table_free(&wm.window);
        }
    }
    table_free(&g_space_manager.view);
    g_space_manager = saved;
    view_test_set_platform_ops(NULL);
});

TEST_FUNC(single_window_zoom_bypasses_and_restores_responsive_width,
{
    struct window_node root = {
        .window_count = 1, .window_list = { 1 }, .window_order = { 1 }
    };
    struct view view = {
        .layout = VIEW_BSP, .root = &root, .single_window_width_ratio = 0.8f
    };
    struct single_window_lifecycle_context context = {
        .full = { .x = 100.0f, .y = 20.0f, .w = 3000.0f, .h = 1200.0f }
    };
    struct view_test_platform_ops ops = {
        .update_windows = single_window_lifecycle_update, .context = &context
    };
    view_test_set_platform_ops(&ops);

    view_update(&view);
    TEST_CHECK(fabsf(root.area.x - 400.0f) < 0.001f, true);
    TEST_CHECK(root.area.w, 2400.0f);
    TEST_CHECK(view_toggle_single_window_zoom(&view), true);
    TEST_CHECK(view_check_flag(&view, VIEW_SINGLE_WINDOW_ZOOM) != 0, true);
    TEST_CHECK(memcmp(&root.area, &context.full, sizeof(context.full)), 0);
    TEST_CHECK(view_toggle_single_window_zoom(&view), true);
    TEST_CHECK(view_check_flag(&view, VIEW_SINGLE_WINDOW_ZOOM) != 0, false);
    TEST_CHECK(fabsf(root.area.x - 400.0f) < 0.001f, true);
    TEST_CHECK(root.area.w, 2400.0f);

    view.single_window_width_ratio = 1.0f;
    view_update(&view);
    TEST_CHECK(view_toggle_single_window_zoom(&view), false);
    TEST_CHECK(memcmp(&root.area, &context.full, sizeof(context.full)), 0);
    view_test_set_platform_ops(NULL);
});

TEST_FUNC(single_window_width_ratio_reconciles_stack_membership_transitions,
{
    struct window_node root = {0};
    struct view view = {
        .layout = VIEW_STACK, .root = &root, .single_window_width_ratio = 0.8f
    };
    struct single_window_lifecycle_context context = {
        .full = { .x = 100.0f, .y = 20.0f, .w = 3000.0f, .h = 1200.0f }
    };
    struct view_test_platform_ops ops = {
        .update_windows = single_window_lifecycle_update, .context = &context
    };
    view_test_set_platform_ops(&ops);

    struct window first = { .id = 1 };
    struct view_insertion_plan plan;
    TEST_CHECK(view_prepare_window_node_insertion(&view, &first, 0, &plan), true);
    TEST_CHECK(view_commit_window_node_insertion(&view, &first, 0, &plan), &root);
    view_abort_window_node_insertion(&plan);
    TEST_CHECK(context.updates, 1);
    TEST_CHECK(fabsf(root.area.x - 400.0f) < 0.001f, true);
    TEST_CHECK(root.area.w, 2400.0f);
    TEST_CHECK(view_toggle_single_window_zoom(&view), true);
    TEST_CHECK(view_check_flag(&view, VIEW_SINGLE_WINDOW_ZOOM) != 0, true);
    TEST_CHECK(memcmp(&root.area, &context.full, sizeof(context.full)), 0);

    struct window second = { .id = 2 };
    TEST_CHECK(view_prepare_window_node_insertion(&view, &second, 0, &plan), true);
    TEST_CHECK(view_commit_window_node_insertion(&view, &second, 0, &plan), &root);
    view_abort_window_node_insertion(&plan);
    TEST_CHECK(context.updates, 3);
    TEST_CHECK(view_check_flag(&view, VIEW_SINGLE_WINDOW_ZOOM) != 0, false);
    TEST_CHECK(memcmp(&root.area, &context.full, sizeof(context.full)), 0);

    TEST_CHECK(view_remove_window_node(&view, &second), &root);
    TEST_CHECK(context.updates, 4);
    TEST_CHECK(fabsf(root.area.x - 400.0f) < 0.001f, true);
    TEST_CHECK(root.area.w, 2400.0f);

    TEST_CHECK(view_remove_window_node(&view, &first), NULL);
    TEST_CHECK(context.updates, 5);
    TEST_CHECK(memcmp(&root.area, &context.full, sizeof(context.full)), 0);
    view_test_set_platform_ops(NULL);
});

TEST_FUNC(single_window_width_ratio_reconciles_bsp_split_and_collapse,
{
    struct window_node root = {0};
    struct view view = {
        .layout = VIEW_BSP, .root = &root, .single_window_width_ratio = 0.8f,
        .split_type = SPLIT_Y, .split_ratio = 0.5f
    };
    struct single_window_lifecycle_context context = {
        .full = { .x = 100.0f, .y = 20.0f, .w = 3000.0f, .h = 1200.0f }
    };
    struct view_test_platform_ops ops = {
        .update_windows = single_window_lifecycle_update, .context = &context
    };
    view_test_set_platform_ops(&ops);

    struct window first = { .id = 1 };
    struct view_insertion_plan plan;
    TEST_CHECK(view_prepare_window_node_insertion(&view, &first, 0, &plan), true);
    TEST_CHECK(view_commit_window_node_insertion(&view, &first, 0, &plan), &root);
    view_abort_window_node_insertion(&plan);
    TEST_CHECK(fabsf(root.area.x - 400.0f) < 0.001f, true);
    TEST_CHECK(root.area.w, 2400.0f);

    struct window second = { .id = 2 };
    TEST_CHECK(view_prepare_window_node_insertion(&view, &second, 0, &plan), true);
    TEST_CHECK(view_commit_window_node_insertion(&view, &second, 0, &plan), &root);
    view_abort_window_node_insertion(&plan);
    TEST_CHECK(context.updates, 2);
    TEST_CHECK(memcmp(&root.area, &context.full, sizeof(context.full)), 0);
    TEST_CHECK(root.left != NULL && root.right != NULL, true);
    TEST_CHECK(root.left ? root.left->area.w : 0.0f, 1500.0f);
    TEST_CHECK(root.right ? root.right->area.x : 0.0f, 1600.0f);
    TEST_CHECK(root.right ? root.right->area.w : 0.0f, 1500.0f);

    TEST_CHECK(view_remove_window_node(&view, &second), &root);
    TEST_CHECK(context.updates, 3);
    TEST_CHECK(root.window_count, 1);
    TEST_CHECK(fabsf(root.area.x - 400.0f) < 0.001f, true);
    TEST_CHECK(root.area.w, 2400.0f);
    view_test_set_platform_ops(NULL);
});

TEST_FUNC(single_window_auto_split_uses_ordinary_root_geometry,
{
    struct window_node root = {
        .window_count = 1, .window_list = { 1 }, .window_order = { 1 }
    };
    struct view view = {
        .layout = VIEW_BSP, .root = &root, .single_window_width_ratio = 0.3f,
        .split_type = SPLIT_AUTO, .split_ratio = 0.5f
    };
    struct single_window_lifecycle_context context = {
        .full = { .x = 100.0f, .y = 20.0f, .w = 3000.0f, .h = 1200.0f }
    };
    struct view_test_platform_ops ops = {
        .update_windows = single_window_lifecycle_update, .context = &context
    };
    view_test_set_platform_ops(&ops);

    view_update(&view);
    TEST_CHECK(fabsf(root.area.w - 900.0f) < 0.001f, true);

    struct window second = { .id = 2 };
    struct view_insertion_plan plan;
    TEST_CHECK(view_prepare_window_node_insertion(&view, &second, 0, &plan), true);
    TEST_CHECK(view_commit_window_node_insertion(&view, &second, 0, &plan), &root);
    view_abort_window_node_insertion(&plan);

    TEST_CHECK(root.split, SPLIT_Y);
    TEST_CHECK(memcmp(&root.area, &context.full, sizeof(context.full)), 0);
    TEST_CHECK(root.left != NULL && root.right != NULL, true);
    TEST_CHECK(root.left ? root.left->area.w : 0.0f, 1500.0f);
    TEST_CHECK(root.right ? root.right->area.x : 0.0f, 1600.0f);
    TEST_CHECK(root.right ? root.right->area.w : 0.0f, 1500.0f);

    legacy_allocation_free(root.left);
    legacy_allocation_free(root.right);
    root.left = root.right = NULL;
    view_test_set_platform_ops(NULL);
});

static size_t insert_feedback_refresh_test_calls;
static struct window_node *insert_feedback_refresh_test_nodes[2];
static void insert_feedback_refresh_test_record(struct window_node *node)
{
    if (insert_feedback_refresh_test_calls < 2) insert_feedback_refresh_test_nodes[insert_feedback_refresh_test_calls] = node;
    ++insert_feedback_refresh_test_calls;
}

TEST_FUNC(insert_feedback_refresh_visits_each_active_node_once,
{
    struct table saved = g_window_manager.insert_feedback;
    memset(&g_window_manager.insert_feedback, 0, sizeof(g_window_manager.insert_feedback));
    table_init(&g_window_manager.insert_feedback, 4, hash_wm, compare_wm);
    struct window_node first = { .window_order = { 101 } };
    struct window_node second = { .window_order = { 202 } };
    table_add(&g_window_manager.insert_feedback, &first.window_order[0], &first);
    table_add(&g_window_manager.insert_feedback, &second.window_order[0], &second);
    insert_feedback_refresh_test_calls = 0;
    memset(insert_feedback_refresh_test_nodes, 0, sizeof(insert_feedback_refresh_test_nodes));
    insert_feedback_refresh_all_with(insert_feedback_refresh_test_record);
    TEST_CHECK(insert_feedback_refresh_test_calls, 2U);
    TEST_CHECK((insert_feedback_refresh_test_nodes[0] == &first && insert_feedback_refresh_test_nodes[1] == &second) ||
               (insert_feedback_refresh_test_nodes[0] == &second && insert_feedback_refresh_test_nodes[1] == &first), true);
    table_free(&g_window_manager.insert_feedback);
    g_window_manager.insert_feedback = saved;
});

TEST_FUNC(insert_feedback_geometry_clamps_configured_values_to_safe_rectangles,
{
    TEST_CHECK(INSERT_FEEDBACK_RADIUS_DEFAULT, 9.0f);
    TEST_CHECK(INSERT_FEEDBACK_WIDTH_DEFAULT, 2.0f);
    CGRect frame = CGRectMake(0.0, 0.0, 100.0, 40.0);
    struct insert_feedback_geometry defaults = insert_feedback_geometry_make(frame, INSERT_FEEDBACK_WIDTH_DEFAULT, INSERT_FEEDBACK_RADIUS_DEFAULT);
    TEST_CHECK(defaults.stroke_width, 2.0);
    TEST_CHECK(defaults.corner_radius_x, 9.0);
    TEST_CHECK(defaults.corner_radius_y, 9.0);
    TEST_CHECK(defaults.fill_radius_x, 8.0);
    TEST_CHECK(defaults.fill_radius_y, 8.0);
    TEST_CHECK(defaults.stroke_rect.size.width, 98.0);
    TEST_CHECK(defaults.stroke_rect.size.height, 38.0);
    TEST_CHECK(defaults.fill_rect.size.width, 96.0);
    TEST_CHECK(defaults.fill_rect.size.height, 36.0);

    struct insert_feedback_geometry clamped = insert_feedback_geometry_make(CGRectMake(0.0, 0.0, 8.0, 4.0), 100.0f, 100.0f);
    TEST_CHECK(clamped.stroke_width, 2.0);
    TEST_CHECK(clamped.stroke_rect.size.width, 6.0);
    TEST_CHECK(clamped.stroke_rect.size.height, 2.0);
    TEST_CHECK(clamped.fill_rect.size.width, 4.0);
    TEST_CHECK(clamped.fill_rect.size.height, 0.0);
    TEST_CHECK(clamped.corner_radius_x, 3.0);
    TEST_CHECK(clamped.corner_radius_y, 1.0);
    TEST_CHECK(clamped.fill_radius_x, 2.0);
    TEST_CHECK(clamped.fill_radius_y, 0.0);

    struct insert_feedback_geometry rounded = insert_feedback_geometry_make(CGRectMake(0.0, 0.0, 20.0, 20.0), 2.0f, 100.0f);
    TEST_CHECK(rounded.corner_radius_x, 9.0);
    TEST_CHECK(rounded.corner_radius_y, 9.0);
    TEST_CHECK(rounded.fill_radius_x, 8.0);
    TEST_CHECK(rounded.fill_radius_y, 8.0);
    CGPathRef fill_path = CGPathCreateWithRoundedRect(rounded.fill_rect, rounded.fill_radius_x, rounded.fill_radius_y, NULL);
    TEST_CHECK(CGPathContainsPoint(fill_path, NULL, CGPointMake(rounded.fill_rect.origin.x, rounded.fill_rect.origin.y), false), false);
    TEST_CHECK(CGPathContainsPoint(fill_path, NULL, CGPointMake(CGRectGetMidX(rounded.fill_rect), CGRectGetMidY(rounded.fill_rect)), false), true);
    CGPathRelease(fill_path);

    struct insert_feedback_geometry zero = insert_feedback_geometry_make(CGRectMake(3.0, 4.0, 0.0, 0.0), FLT_MAX, FLT_MAX);
    TEST_CHECK(zero.stroke_width, 0.0);
    TEST_CHECK(zero.stroke_rect.size.width, 0.0);
    TEST_CHECK(zero.stroke_rect.size.height, 0.0);
    TEST_CHECK(zero.fill_rect.size.width, 0.0);
    TEST_CHECK(zero.fill_rect.size.height, 0.0);
    TEST_CHECK(zero.corner_radius_x, 0.0);
    TEST_CHECK(zero.corner_radius_y, 0.0);
    TEST_CHECK(zero.fill_radius_x, 0.0);
    TEST_CHECK(zero.fill_radius_y, 0.0);

    struct insert_feedback_geometry negative = insert_feedback_geometry_make(CGRectMake(3.0, 4.0, -8.0, -4.0), 2.0f, 9.0f);
    TEST_CHECK(negative.stroke_rect.size.width, 0.0);
    TEST_CHECK(negative.stroke_rect.size.height, 0.0);
    TEST_CHECK(negative.fill_rect.size.width, 0.0);
    TEST_CHECK(negative.fill_rect.size.height, 0.0);
});

static CGError insert_feedback_test_region_ok(CGRect *frame, CFTypeRef *region)
{
    (void) frame;
    *region = CFRetain(kCFBooleanTrue);
    return kCGErrorSuccess;
}

static CGError insert_feedback_test_region_fail(CGRect *frame, CFTypeRef *region)
{
    (void) frame;
    (void) region;
    return kCGErrorFailure;
}

static CFTypeRef insert_feedback_test_empty_ok(void) { return CFRetain(kCFBooleanTrue); }
static CFTypeRef insert_feedback_test_empty_fail(void) { return NULL; }
static CGError insert_feedback_test_window_result;
static CGError insert_feedback_test_new_window(int cid, int type, CFTypeRef region, CFTypeRef shape,
                                               int options, uint64_t *tags, float x, float y,
                                               int tag_size, uint32_t *wid, void *context)
{
    (void) cid; (void) type; (void) region; (void) shape; (void) options; (void) tags;
    (void) x; (void) y; (void) tag_size; (void) context;
    if (insert_feedback_test_window_result == kCGErrorSuccess) *wid = 99;
    return insert_feedback_test_window_result;
}

static CGContextRef insert_feedback_test_context_result;
static CGContextRef insert_feedback_test_new_context(int cid, uint32_t wid, CFDictionaryRef options)
{
    (void) cid; (void) wid; (void) options;
    return insert_feedback_test_context_result ? CGContextRetain(insert_feedback_test_context_result) : NULL;
}

static bool insert_feedback_test_shadow(uint32_t wid) { (void) wid; return true; }
static int insert_feedback_test_level(uint32_t wid) { (void) wid; return 1; }
static CGError insert_feedback_test_set_double(int cid, uint32_t wid, double value)
{ (void) cid; (void) wid; (void) value; return kCGErrorSuccess; }
static CGError insert_feedback_test_set_bool(int cid, uint32_t wid, bool value)
{ (void) cid; (void) wid; (void) value; return kCGErrorSuccess; }
static CGError insert_feedback_test_set_int(int cid, uint32_t wid, int value)
{ (void) cid; (void) wid; (void) value; return kCGErrorSuccess; }
static CGError insert_feedback_test_shape_result;
static CGError insert_feedback_test_set_shape(int cid, uint32_t wid, float x, float y, CFTypeRef shape)
{ (void) cid; (void) wid; (void) x; (void) y; (void) shape; return insert_feedback_test_shape_result; }
static CGError insert_feedback_test_order(int cid, uint32_t wid, int order, uint32_t relative)
{ (void) cid; (void) wid; (void) order; (void) relative; return kCGErrorSuccess; }
static int insert_feedback_test_release_count;
static CGError insert_feedback_test_release(int cid, uint32_t wid)
{ (void) cid; (void) wid; ++insert_feedback_test_release_count; return kCGErrorSuccess; }

TEST_FUNC(insert_feedback_creation_failures_unwind_without_publication,
{
    TEST_OVERRIDE(insert_feedback_new_region, insert_feedback_test_region_fail);
    TEST_OVERRIDE(insert_feedback_empty_region, insert_feedback_test_empty_ok);
    TEST_OVERRIDE(insert_feedback_new_window, insert_feedback_test_new_window);
    TEST_OVERRIDE(insert_feedback_new_context, insert_feedback_test_new_context);
    TEST_OVERRIDE(insert_feedback_disable_shadow, insert_feedback_test_shadow);
    TEST_OVERRIDE(insert_feedback_window_level, insert_feedback_test_level);
    TEST_OVERRIDE(insert_feedback_window_sub_level, insert_feedback_test_level);
    TEST_OVERRIDE(insert_feedback_set_resolution, insert_feedback_test_set_double);
    TEST_OVERRIDE(insert_feedback_set_opacity, insert_feedback_test_set_bool);
    TEST_OVERRIDE(insert_feedback_set_level, insert_feedback_test_set_int);
    TEST_OVERRIDE(insert_feedback_set_sub_level, insert_feedback_test_set_int);
    TEST_OVERRIDE(insert_feedback_set_shape, insert_feedback_test_set_shape);
    TEST_OVERRIDE(insert_feedback_order_window, insert_feedback_test_order);
    TEST_OVERRIDE(insert_feedback_release_window, insert_feedback_test_release);

    struct table saved_feedback = g_window_manager.insert_feedback;
    memset(&g_window_manager.insert_feedback, 0, sizeof(g_window_manager.insert_feedback));
    table_init(&g_window_manager.insert_feedback, 1, hash_wm, compare_wm);
    long saved_macos_version = workspace_macos_major_version();
    workspace_set_macos_version(26);
    g_window_manager.insert_feedback_width = 2.0f;
    g_window_manager.insert_feedback_radius = 9.0f;
    g_window_manager.insert_feedback_color = rgba_color_from_hex(0xffffffff);

    CGColorSpaceRef color_space = CGColorSpaceCreateDeviceRGB();
    insert_feedback_test_context_result = color_space
        ? CGBitmapContextCreate(NULL, 16, 16, 8, 64, color_space,
                                (CGBitmapInfo) kCGImageAlphaPremultipliedLast)
        : NULL;
    if (color_space) CGColorSpaceRelease(color_space);
    TEST_CHECK(insert_feedback_test_context_result != NULL, true);

    struct window_node node = {
        .window_order = { 42 }, .window_count = 1, .insert_dir = STACK,
        .area = { 0, 0, 100, 50 }
    };
    insert_feedback_test_release_count = 0;
    insert_feedback_show(&node);
    TEST_CHECK(node.feedback_window.id, 0U);
    TEST_CHECK(insert_feedback_test_release_count, 0);

    insert_feedback_new_region = insert_feedback_test_region_ok;
    insert_feedback_empty_region = insert_feedback_test_empty_fail;
    insert_feedback_show(&node);
    TEST_CHECK(node.feedback_window.id, 0U);
    TEST_CHECK(insert_feedback_test_release_count, 0);

    insert_feedback_empty_region = insert_feedback_test_empty_ok;
    insert_feedback_test_window_result = kCGErrorFailure;
    insert_feedback_show(&node);
    TEST_CHECK(node.feedback_window.id, 0U);
    TEST_CHECK(insert_feedback_test_release_count, 0);

    insert_feedback_test_window_result = kCGErrorSuccess;
    if (insert_feedback_test_context_result) CGContextRelease(insert_feedback_test_context_result);
    insert_feedback_test_context_result = NULL;
    insert_feedback_show(&node);
    TEST_CHECK(node.feedback_window.id, 0U);
    TEST_CHECK(insert_feedback_test_release_count, 1);

    color_space = CGColorSpaceCreateDeviceRGB();
    insert_feedback_test_context_result = color_space
        ? CGBitmapContextCreate(NULL, 16, 16, 8, 64, color_space,
                                (CGBitmapInfo) kCGImageAlphaPremultipliedLast)
        : NULL;
    if (color_space) CGColorSpaceRelease(color_space);
    table_test_fail_allocation_after(0);
    insert_feedback_show(&node);
    table_test_fail_allocation_after(-1);
    TEST_CHECK(node.feedback_window.id, 0U);
    TEST_CHECK(insert_feedback_test_release_count, 2);
    TEST_CHECK(table_find(&g_window_manager.insert_feedback, &node.window_order[0]) == NULL, true);

    insert_feedback_test_shape_result = kCGErrorFailure;
    insert_feedback_show(&node);
    TEST_CHECK(node.feedback_window.id, 0U);
    TEST_CHECK(insert_feedback_test_release_count, 3);
    TEST_CHECK(table_find(&g_window_manager.insert_feedback, &node.window_order[0]) == NULL, true);

    if (insert_feedback_test_context_result) CGContextRelease(insert_feedback_test_context_result);
    insert_feedback_test_context_result = NULL;
    workspace_set_macos_version(saved_macos_version);
    table_free(&g_window_manager.insert_feedback);
    g_window_manager.insert_feedback = saved_feedback;
});

static bool lifecycle_test_space_is_user(uint64_t sid, void *context)
{
    (void) sid; (void) context;
    return false;
}

static CFStringRef lifecycle_test_copy_space_uuid(uint64_t sid, void *context)
{
    (void) sid; (void) context;
    return CFRetain(CFSTR("lifecycle-test"));
}

TEST_FUNC(legacy_view_and_split_allocations_are_transactional,
{
    struct view_test_platform_ops ops = {
        .space_is_user = lifecycle_test_space_is_user,
        .copy_space_uuid = lifecycle_test_copy_space_uuid
    };
    view_test_set_platform_ops(&ops);

    for (size_t ordinal = 1; ordinal <= 2; ++ordinal) {
        legacy_allocation_test_fail_at(ordinal);
        TEST_CHECK(view_create(91) == NULL, true);
        TEST_CHECK(legacy_allocation_test_outstanding(), 0UL);
    }
    legacy_allocation_test_reset();
    struct view *created = view_create(91);
    TEST_CHECK(created != NULL && created->root != NULL, true);
    view_destroy(created);
    legacy_allocation_free(created);
    TEST_CHECK(legacy_allocation_test_outstanding(), 0UL);

    struct window_node leaf = {
        .area = { 1, 2, 300, 200 }, .window_list = { 17, 18 },
        .window_order = { 18, 17 }, .window_count = 2, .ratio = 0.63f,
        .split = SPLIT_Y, .child = CHILD_SECOND, .insert_dir = DIR_EAST
    };
    struct view view = { .root = &leaf, .window_gap = 9, .split_type = SPLIT_X, .insertion_point = 17 };
    struct window window = { .id = 44 };
    struct window_node before = leaf;
    for (size_t ordinal = 1; ordinal <= 2; ++ordinal) {
        legacy_allocation_test_fail_at(ordinal);
        TEST_CHECK(window_node_split(&view, &leaf, &window), false);
        TEST_CHECK(memcmp(&leaf, &before, sizeof(leaf)), 0);
        TEST_CHECK(view.insertion_point, 17U);
        TEST_CHECK(legacy_allocation_test_outstanding(), 0UL);
    }
    legacy_allocation_test_reset();
    TEST_CHECK(window_node_split(&view, &leaf, &window), true);
    TEST_CHECK(leaf.left != NULL && leaf.right != NULL, true);
    TEST_CHECK(leaf.left->parent == &leaf && leaf.right->parent == &leaf, true);
    legacy_allocation_free(leaf.left);
    legacy_allocation_free(leaf.right);
    TEST_CHECK(legacy_allocation_test_outstanding(), 0UL);

    void *tracked = legacy_allocation_calloc(1, 8);
    void *raw = calloc(1, 8);
    TEST_CHECK(legacy_allocation_test_outstanding(), 1UL);
    legacy_allocation_free(raw);
    TEST_CHECK(legacy_allocation_test_outstanding(), 1UL);
    legacy_allocation_free(tracked);
    TEST_CHECK(legacy_allocation_test_outstanding(), 0UL);
    view_test_set_platform_ops(NULL);
});

TEST_FUNC(view_insertion_preparation_enforces_single_root_capacity_and_layout,
{
    const enum view_type single_root_layouts[] = {
        VIEW_STACK, VIEW_ACCORDION_HORIZONTAL, VIEW_ACCORDION_VERTICAL, VIEW_COLUMNS, VIEW_ROWS
    };
    struct window window = { .id = 99 };

    for (size_t i = 0; i < array_count(single_root_layouts); ++i) {
        struct window_node root = {0};
        struct view view = { .layout = single_root_layouts[i], .root = &root };
        struct view_insertion_plan plan = {0};

        root.window_count = NODE_MAX_WINDOW_COUNT - 1;
        TEST_CHECK(view_prepare_window_node_insertion(&view, &window, 0, &plan), true);
        TEST_CHECK(plan.left == NULL && plan.right == NULL, true);
        TEST_CHECK(view_commit_window_node_insertion(&view, &window, 0, &plan), &root);
        TEST_CHECK(root.window_count, NODE_MAX_WINDOW_COUNT);

        struct window_node full_before = root;
        TEST_CHECK(view_prepare_window_node_insertion(&view, &window, 0, &plan), false);
        TEST_CHECK(memcmp(&root, &full_before, sizeof(root)), 0);
        TEST_CHECK(plan.left == NULL && plan.right == NULL, true);
    }

    const enum view_type unsupported_layouts[] = { VIEW_FLOAT, VIEW_DEFAULT };
    for (size_t i = 0; i < array_count(unsupported_layouts); ++i) {
        struct window_node root = {0};
        struct view view = { .layout = unsupported_layouts[i], .root = &root };
        struct view_insertion_plan plan = {0};
        TEST_CHECK(view_prepare_window_node_insertion(&view, &window, 0, &plan), false);
        TEST_CHECK(plan.left == NULL && plan.right == NULL, true);
    }
});

static uint32_t *lifecycle_test_no_active_displays(int *count)
{
    *count = 0;
    return NULL;
}

static uint32_t *lifecycle_test_one_active_display(int *count)
{
    static uint32_t display = 1;
    *count = 1;
    return &display;
}

static uint64_t *lifecycle_test_one_space(uint32_t did, int *count)
{
    static uint64_t sid = 91;
    (void) did;
    *count = 1;
    return &sid;
}

static uint32_t *lifecycle_test_two_active_displays(int *count)
{
    static uint32_t displays[] = { 1, 2 };
    *count = 2;
    return displays;
}

static uint64_t *lifecycle_test_second_space_failure(uint32_t did, int *count)
{
    static uint64_t sid = 91;
    if (did == 2) return NULL;
    *count = 1;
    return &sid;
}

static uint64_t *lifecycle_test_duplicate_space(uint32_t did, int *count)
{
    static uint64_t sid = 91;
    (void) did;
    *count = 1;
    return &sid;
}

TEST_FUNC(space_manager_begin_reports_and_cleans_initialization_failures,
{
    struct view_test_platform_ops view_ops = {
        .space_is_user = lifecycle_test_space_is_user,
        .copy_space_uuid = lifecycle_test_copy_space_uuid
    };
    view_test_set_platform_ops(&view_ops);
    struct space_manager manager = {0};
    table_test_fail_allocation_after(0);
    TEST_CHECK(space_manager_begin(&manager), false);
    TEST_CHECK(manager.did_begin, false);
    TEST_CHECK(manager.view.buckets == NULL, true);
    table_test_fail_allocation_after(-1);

    space_manager_test_active_display_list = lifecycle_test_no_active_displays;
    TEST_CHECK(space_manager_begin(&manager), false);
    TEST_CHECK(manager.did_begin, false);
    TEST_CHECK(manager.view.buckets == NULL, true);

    space_manager_test_active_display_list = lifecycle_test_one_active_display;
    space_manager_test_display_space_list = lifecycle_test_one_space;
    legacy_allocation_test_fail_at(1);
    TEST_CHECK(space_manager_begin(&manager), false);
    TEST_CHECK(manager.did_begin, false);
    TEST_CHECK(manager.view.buckets == NULL, true);
    TEST_CHECK(legacy_allocation_test_outstanding(), 0UL);
    legacy_allocation_test_reset();

    space_manager_test_active_display_list = lifecycle_test_two_active_displays;
    space_manager_test_display_space_list = lifecycle_test_second_space_failure;
    TEST_CHECK(space_manager_begin(&manager), false);
    TEST_CHECK(manager.did_begin, false);
    TEST_CHECK(manager.view.buckets == NULL, true);
    TEST_CHECK(legacy_allocation_test_outstanding(), 0UL);

    space_manager_test_display_space_list = lifecycle_test_duplicate_space;
    TEST_CHECK(space_manager_begin(&manager), false);
    TEST_CHECK(manager.did_begin, false);
    TEST_CHECK(manager.view.buckets == NULL, true);
    TEST_CHECK(legacy_allocation_test_outstanding(), 0UL);

    space_manager_test_active_display_list = NULL;
    space_manager_test_display_space_list = NULL;
    view_test_set_platform_ops(NULL);
});

struct display_topology_refresh_fixture
{
    struct area active_frames[2];
    int update_count[2];
    int flush_count[2];
};

static uint32_t *display_topology_refresh_active_displays(int *count)
{
    static uint32_t displays[] = { 1, 2 };
    *count = 2;
    return displays;
}

static uint64_t *display_topology_refresh_spaces(uint32_t did, int *count)
{
    static uint64_t first[] = { 101, 102 };
    static uint64_t second[] = { 201, 202 };
    *count = 2;
    return did == 1 ? first : did == 2 ? second : NULL;
}

static uint64_t display_topology_refresh_active_space(uint32_t did)
{
    return did == 1 ? 101 : did == 2 ? 201 : 0;
}

static int display_topology_refresh_index(uint64_t sid)
{
    return sid == 101 ? 0 : sid == 201 ? 1 : -1;
}

static void display_topology_refresh_update(struct view *view, void *context)
{
    struct display_topology_refresh_fixture *fixture = context;
    int index = display_topology_refresh_index(view->sid);
    if (index < 0) return;
    ++fixture->update_count[index];
    view->root->area = fixture->active_frames[index];
    view_apply_single_window_width(view);
}

static bool display_topology_refresh_visible(uint64_t sid, void *context)
{
    (void) context;
    return display_topology_refresh_index(sid) >= 0;
}

static void display_topology_refresh_flush(struct window_node *root, void *context)
{
    struct display_topology_refresh_fixture *fixture = context;
    if (root->window_list[0] == 101) ++fixture->flush_count[0];
    if (root->window_list[0] == 201) ++fixture->flush_count[1];
}

TEST_FUNC(display_topology_refresh_recomputes_centered_singleton_on_existing_display,
{
    __auto_type saved_active_display_list = space_manager_test_active_display_list;
    __auto_type saved_display_space_list = space_manager_test_display_space_list;
    __auto_type saved_display_space_id = space_manager_test_display_space_id;
    struct view_test_platform_ops saved_view_ops = view_test_platform_ops;

    struct window_node roots[4] = {
        { .area = { 100, 20, 800, 600 }, .window_list = { 101 }, .window_order = { 101 }, .window_count = 1 },
        { .window_list = { 102 }, .window_order = { 102 }, .window_count = 1 },
        { .area = { 1700, 20, 1600, 1000 }, .window_list = { 201 }, .window_order = { 201 }, .window_count = 1 },
        { .window_list = { 202 }, .window_order = { 202 }, .window_count = 1 }
    };
    struct view views[4] = {
        { .sid = 101, .root = &roots[0], .layout = VIEW_BSP, .single_window_width_ratio = 0.8f, .flags = VIEW_IS_VALID },
        { .sid = 102, .root = &roots[1], .layout = VIEW_BSP, .single_window_width_ratio = 0.8f, .flags = VIEW_IS_VALID },
        { .sid = 201, .root = &roots[2], .layout = VIEW_BSP, .single_window_width_ratio = 0.8f, .flags = VIEW_IS_VALID },
        { .sid = 202, .root = &roots[3], .layout = VIEW_BSP, .single_window_width_ratio = 0.8f, .flags = VIEW_IS_VALID }
    };
    struct space_manager manager = {0};
    table_init(&manager.view, 8, hash_view, compare_view);
    for (size_t i = 0; i < array_count(views); ++i) table_add(&manager.view, &views[i].sid, &views[i]);

    struct display_topology_refresh_fixture fixture = {
        .active_frames = {
            { .x = 0, .y = 20, .w = 1600, .h = 900 },
            { .x = 1600, .y = 20, .w = 3000, .h = 1200 }
        }
    };
    struct view_test_platform_ops view_ops = {
        .space_is_visible = display_topology_refresh_visible,
        .update_windows = display_topology_refresh_update,
        .flush_windows = display_topology_refresh_flush,
        .context = &fixture
    };
    space_manager_test_active_display_list = display_topology_refresh_active_displays;
    space_manager_test_display_space_list = display_topology_refresh_spaces;
    space_manager_test_display_space_id = display_topology_refresh_active_space;
    view_test_set_platform_ops(&view_ops);

    space_manager_mark_other_display_spaces_invalid(&manager, 2);

    TEST_CHECK(fixture.update_count[0], 1);
    TEST_CHECK(fixture.update_count[1], 0);
    TEST_CHECK(fixture.flush_count[0], 1);
    TEST_CHECK(fixture.flush_count[1], 0);
    TEST_CHECK(fabsf(roots[0].area.x - 160.0f) < 0.001f, true);
    TEST_CHECK(roots[0].area.w, 1280.0f);
    TEST_CHECK(roots[2].area.x, 1700.0f);
    TEST_CHECK(roots[2].area.w, 1600.0f);
    TEST_CHECK(view_is_invalid(&views[0]), false);
    TEST_CHECK(view_is_invalid(&views[1]), true);
    TEST_CHECK(view_is_invalid(&views[2]), false);
    TEST_CHECK(view_is_invalid(&views[3]), false);

    view_test_set_platform_ops(&saved_view_ops);
    space_manager_test_active_display_list = saved_active_display_list;
    space_manager_test_display_space_list = saved_display_space_list;
    space_manager_test_display_space_id = saved_display_space_id;
    table_free(&manager.view);
});

TEST_FUNC(view_find_min_depth_leaf_node_handles_complete_tree_boundary,
{
    struct window_node nodes[257] = {0};

    for (int i = 0; i < 128; ++i) {
        nodes[i].left = &nodes[2 * i + 1];
        nodes[i].right = &nodes[2 * i + 2];
        nodes[i].left->parent = &nodes[i];
        nodes[i].right->parent = &nodes[i];
    }

    TEST_CHECK(view_find_min_depth_leaf_node(NULL) == NULL, true);
    TEST_CHECK(view_find_min_depth_leaf_node(nodes) == &nodes[128], true);
});

struct view_removal_refresh_fixture
{
    struct area area;
    int calls;
};

static void view_removal_refresh_update(struct view *view, void *context)
{
    struct view_removal_refresh_fixture *fixture = context;
    ++fixture->calls;
    view->root->area = fixture->area;
    window_node_update(view, view->root);
}

TEST_FUNC(view_remove_promotes_internal_sibling_geometry,
{
    size_t outstanding_before = legacy_allocation_test_outstanding();
    struct window_node root = {
        .split = SPLIT_X,
        .ratio = 0.25f,
        .area = {0, 0, 944, 800}
    };
    struct window_node *removed = legacy_allocation_calloc(1, sizeof(*removed));
    struct window_node *sibling = legacy_allocation_calloc(1, sizeof(*sibling));
    struct window_node *first = legacy_allocation_calloc(1, sizeof(*first));
    struct window_node *second = legacy_allocation_calloc(1, sizeof(*second));
    TEST_CHECK(removed != NULL && sibling != NULL && first != NULL && second != NULL, true);
    if (!removed || !sibling || !first || !second) {
        legacy_allocation_free(removed);
        legacy_allocation_free(sibling);
        legacy_allocation_free(first);
        legacy_allocation_free(second);
        return result;
    }

    root.left = removed;
    root.right = sibling;
    removed->parent = &root;
    sibling->parent = &root;
    removed->window_list[0] = removed->window_order[0] = 41;
    removed->window_count = 1;
    sibling->split = SPLIT_Y;
    sibling->ratio = 0.7f;
    sibling->left = first;
    sibling->right = second;
    first->parent = sibling;
    second->parent = sibling;
    first->window_list[0] = first->window_order[0] = 42;
    first->window_count = 1;
    second->window_list[0] = second->window_order[0] = 43;
    second->window_count = 1;

    struct view_removal_refresh_fixture fixture = {
        .area = {0, 0, 1000, 800}
    };
    struct view_test_platform_ops ops = {
        .update_windows = view_removal_refresh_update,
        .context = &fixture
    };
    view_test_set_platform_ops(&ops);
    struct view view = { .layout = VIEW_BSP, .root = &root };
    struct window window = { .id = 41 };
    TEST_CHECK(view_remove_window_node(&view, &window), &root);
    TEST_CHECK(fixture.calls, 1);
    TEST_CHECK(root.area.w, 1000.0f);
    TEST_CHECK(root.split, SPLIT_Y);
    TEST_CHECK(root.ratio, 0.7f);
    TEST_CHECK(root.left, first);
    TEST_CHECK(root.right, second);
    TEST_CHECK(first->parent, &root);
    TEST_CHECK(second->parent, &root);
    TEST_CHECK(second->area.x + second->area.w, 1000.0f);

    legacy_allocation_free(first);
    legacy_allocation_free(second);
    TEST_CHECK(legacy_allocation_test_outstanding(), outstanding_before);
    view_test_set_platform_ops(NULL);
});

TEST_FUNC(view_remove_rejects_inconsistent_stack_membership_without_mutation,
{
    struct window_node root = {
        .window_list = { 41, 42 },
        .window_order = { 41, 43 },
        .window_count = 2
    };
    struct window_node before = root;
    struct view view = { .layout = VIEW_STACK, .root = &root };
    struct window window = { .id = 42 };

    TEST_CHECK(view_remove_window_node(&view, &window), NULL);
    TEST_CHECK(memcmp(&root, &before, sizeof(root)), 0);
})
