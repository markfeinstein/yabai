static bool accordion_area_is_valid(struct area area, struct area bounds)
{
    return isfinite(area.x) && isfinite(area.y) && isfinite(area.w) && isfinite(area.h) &&
           area.w >= 0.0f && area.h >= 0.0f &&
           area.x >= bounds.x && area.y >= bounds.y &&
           area.x + area.w <= bounds.x + bounds.w + 0.001f &&
           area.y + area.h <= bounds.y + bounds.h + 0.001f;
}

TEST_FUNC(accordion_geometry_matrix_is_bounded_overlapping_and_focus_stable,
{
    const enum view_type layouts[] = { VIEW_ACCORDION_HORIZONTAL, VIEW_ACCORDION_VERTICAL };
    const int counts[] = { 0, 1, 2, 5, NODE_MAX_WINDOW_COUNT };
    const int paddings[] = { 0, 24, 40, 1000 };
    size_t rows = 0;
    for (size_t layout_index = 0; layout_index < sizeof(layouts) / sizeof(*layouts); ++layout_index) {
        for (size_t count_index = 0; count_index < sizeof(counts) / sizeof(*counts); ++count_index) {
            int count = counts[count_index];
            for (size_t padding_index = 0; padding_index < sizeof(paddings) / sizeof(*paddings); ++padding_index) {
                struct window_node root = { .area = { 10.0f, 20.0f, 200.0f, 120.0f }, .window_count = count };
                struct view view = { .layout = layouts[layout_index], .root = &root,
                                     .accordion_padding = paddings[padding_index] };
                for (int i = 0; i < count; ++i) {
                    root.window_list[i] = root.window_order[i] = (uint32_t) (100 + i);
                }
                struct area first_focus_areas[NODE_MAX_WINDOW_COUNT] = { 0 };
                int focus_positions[] = { 0, count / 2, count > 0 ? count - 1 : 0 };
                for (size_t focus_case = 0; focus_case < sizeof(focus_positions) / sizeof(*focus_positions); ++focus_case) {
                    uint32_t order_before[NODE_MAX_WINDOW_COUNT] = { 0 };
                    memcpy(order_before, root.window_list, sizeof(order_before));
                    g_window_manager.focused_window_id = count ? root.window_list[focus_positions[focus_case]] : 0;
                    view_update_accordion(&view);
                    TEST_CHECK(root.has_window_areas, count > 0);
                    TEST_CHECK(memcmp(order_before, root.window_list, sizeof(order_before)), 0);
                    float start = layouts[layout_index] == VIEW_ACCORDION_HORIZONTAL ? root.area.x : root.area.y;
                    float axis = layouts[layout_index] == VIEW_ACCORDION_HORIZONTAL ? root.area.w : root.area.h;
                    float expected_strip = count > 1 ? fminf((float) paddings[padding_index], axis / (float) count) : 0.0f;
                    float expected_length = count > 0 ? axis - expected_strip * (float) (count - 1) : 0.0f;
                    for (int i = 0; i < count; ++i) {
                        struct area area = root.window_area[i];
                        TEST_CHECK(accordion_area_is_valid(area, root.area), true);
                        float origin = layouts[layout_index] == VIEW_ACCORDION_HORIZONTAL ? area.x : area.y;
                        float length = layouts[layout_index] == VIEW_ACCORDION_HORIZONTAL ? area.w : area.h;
                        TEST_CHECK(fabsf(origin - (start + expected_strip * (float) i)) < 0.001f, true);
                        TEST_CHECK(fabsf(length - expected_length) < 0.001f, true);
                        if (layouts[layout_index] == VIEW_ACCORDION_HORIZONTAL) {
                            TEST_CHECK(area.y, root.area.y); TEST_CHECK(area.h, root.area.h);
                        } else {
                            TEST_CHECK(area.x, root.area.x); TEST_CHECK(area.w, root.area.w);
                        }
                    }
                    if (count > 0) {
                        struct area last = root.window_area[count - 1];
                        float last_edge = layouts[layout_index] == VIEW_ACCORDION_HORIZONTAL
                                        ? last.x + last.w : last.y + last.h;
                        TEST_CHECK(fabsf(last_edge - (start + axis)) < 0.001f, true);
                    }
                    if (focus_case == 0) {
                        memcpy(first_focus_areas, root.window_area, sizeof(first_focus_areas));
                    } else {
                        TEST_CHECK(memcmp(first_focus_areas, root.window_area, sizeof(first_focus_areas)), 0);
                    }
                    ++rows;
                }
                if (count) {
                    g_window_manager.focused_window_id = UINT32_MAX;
                    view_update_accordion(&view);
                    TEST_CHECK(memcmp(first_focus_areas, root.window_area, sizeof(first_focus_areas)), 0);
                }
            }
        }
    }
    TEST_CHECK(rows, 120UL);
})

TEST_FUNC(accordion_geometry_handles_fractional_and_degenerate_axes,
{
    const enum view_type layouts[] = { VIEW_ACCORDION_HORIZONTAL, VIEW_ACCORDION_VERTICAL };
    for (size_t layout_index = 0; layout_index < sizeof(layouts) / sizeof(*layouts); ++layout_index) {
        bool horizontal = layouts[layout_index] == VIEW_ACCORDION_HORIZONTAL;
        struct window_node root = { .area = { 5.5f, 7.25f, 100.25f, 80.75f }, .window_count = 3,
                                    .window_list = { 1, 2, 3 }, .window_order = { 1, 2, 3 } };
        struct view view = { .layout = layouts[layout_index], .root = &root, .accordion_padding = 7 };
        view_update_accordion(&view);
        float axis = horizontal ? root.area.w : root.area.h;
        float start = horizontal ? root.area.x : root.area.y;
        float expected_length = axis - 14.0f;
        for (int i = 0; i < root.window_count; ++i) {
            struct area area = root.window_area[i];
            float origin = horizontal ? area.x : area.y;
            float length = horizontal ? area.w : area.h;
            TEST_CHECK(fabsf(origin - (start + 7.0f * (float) i)) < 0.001f, true);
            TEST_CHECK(fabsf(length - expected_length) < 0.001f, true);
            TEST_CHECK(accordion_area_is_valid(area, root.area), true);
        }
        struct area last = root.window_area[2];
        TEST_CHECK(fabsf((horizontal ? last.x + last.w : last.y + last.h) - (start + axis)) < 0.001f, true);

        view.accordion_padding = INT_MAX;
        view_update_accordion(&view);
        float equal_share = axis / 3.0f;
        for (int i = 0; i < root.window_count; ++i) {
            float length = horizontal ? root.window_area[i].w : root.window_area[i].h;
            TEST_CHECK(fabsf(length - equal_share) < 0.001f, true);
        }

        if (horizontal) root.area.w = NAN; else root.area.h = NAN;
        view_update_accordion(&view);
        for (int i = 0; i < root.window_count; ++i) {
            float origin = horizontal ? root.window_area[i].x : root.window_area[i].y;
            float length = horizontal ? root.window_area[i].w : root.window_area[i].h;
            TEST_CHECK(isfinite(origin), true);
            TEST_CHECK(length, 0.0f);
        }

        if (horizontal) root.area.w = -10.0f; else root.area.h = -10.0f;
        view_update_accordion(&view);
        for (int i = 0; i < root.window_count; ++i) {
            float length = horizontal ? root.window_area[i].w : root.window_area[i].h;
            TEST_CHECK(length, 0.0f);
        }
    }
})

TEST_FUNC(accordion_single_window_normalizes_only_invalid_selected_axis,
{
    const enum view_type layouts[] = { VIEW_ACCORDION_HORIZONTAL, VIEW_ACCORDION_VERTICAL };
    const float invalid_axes[] = { -10.0f, NAN, INFINITY, -INFINITY };

    for (size_t layout_index = 0; layout_index < sizeof(layouts) / sizeof(*layouts); ++layout_index) {
        bool horizontal = layouts[layout_index] == VIEW_ACCORDION_HORIZONTAL;
        for (size_t axis_index = 0; axis_index < sizeof(invalid_axes) / sizeof(*invalid_axes); ++axis_index) {
            struct area supplied = horizontal
                                 ? (struct area) { 11.0f, 22.0f, invalid_axes[axis_index], 44.0f }
                                 : (struct area) { 11.0f, 22.0f, 33.0f, invalid_axes[axis_index] };
            struct window_node root = { .area = supplied, .window_count = 1,
                                        .window_list = { 1 }, .window_order = { 1 } };
            struct view view = { .layout = layouts[layout_index], .root = &root,
                                 .accordion_padding = 30 };
            view_update_accordion(&view);

            struct area output = root.window_area[0];
            TEST_CHECK(root.has_window_areas, true);
            TEST_CHECK(output.x, supplied.x);
            TEST_CHECK(output.y, supplied.y);
            if (horizontal) {
                TEST_CHECK(output.w, 0.0f);
                TEST_CHECK(output.h, supplied.h);
            } else {
                TEST_CHECK(output.w, supplied.w);
                TEST_CHECK(output.h, 0.0f);
            }
        }
    }
})

TEST_FUNC(accordion_geometry_large_origins_keep_equal_finite_frames,
{
    const enum view_type layouts[] = { VIEW_ACCORDION_HORIZONTAL, VIEW_ACCORDION_VERTICAL };
    const struct { float origin, axis; } cases[] = {
        { 16777216.0f, 4.0f },
        { -16777216.0f, 4.0f },
        { FLT_MAX * 0.5f, FLT_MAX * 0.25f },
        { -FLT_MAX * 0.5f, FLT_MAX * 0.25f },
        { FLT_MAX, FLT_MAX },
        { -FLT_MAX, FLT_MAX }
    };

    for (size_t layout_index = 0; layout_index < sizeof(layouts) / sizeof(*layouts); ++layout_index) {
        bool horizontal = layouts[layout_index] == VIEW_ACCORDION_HORIZONTAL;
        for (size_t case_index = 0; case_index < sizeof(cases) / sizeof(*cases); ++case_index) {
            struct area bounds = horizontal
                               ? (struct area) { cases[case_index].origin, -12.0f, cases[case_index].axis, 80.0f }
                               : (struct area) { -12.0f, cases[case_index].origin, 80.0f, cases[case_index].axis };
            struct window_node root = { .area = bounds, .window_count = 3,
                                        .window_list = { 1, 2, 3 }, .window_order = { 1, 2, 3 } };
            struct view view = { .layout = layouts[layout_index], .root = &root,
                                 .accordion_padding = INT_MAX };
            view_update_accordion(&view);

            float expected_length = horizontal ? root.window_area[0].w : root.window_area[0].h;
            if (cases[case_index].axis == 4.0f) TEST_CHECK(expected_length, 4.0f / 3.0f);
            double start = cases[case_index].origin;
            double end = start + cases[case_index].axis;
            double previous_origin = start;
            for (int i = 0; i < root.window_count; ++i) {
                struct area area = root.window_area[i];
                float frame_origin = horizontal ? area.x : area.y;
                float frame_length = horizontal ? area.w : area.h;
                TEST_CHECK(isfinite(frame_origin), true);
                TEST_CHECK(isfinite(frame_length), true);
                TEST_CHECK(frame_length, expected_length);
                TEST_CHECK((double) frame_origin >= start, true);
                TEST_CHECK((double) frame_origin >= previous_origin, true);
                TEST_CHECK((double) frame_origin + (double) frame_length <= end, true);
                if (horizontal) {
                    TEST_CHECK(area.y, bounds.y); TEST_CHECK(area.h, bounds.h);
                } else {
                    TEST_CHECK(area.x, bounds.x); TEST_CHECK(area.w, bounds.w);
                }
                previous_origin = frame_origin;
            }

            double strip = fmin((double) INT_MAX, (double) cases[case_index].axis / 3.0);
            double max_offset = fmax(0.0, (double) cases[case_index].axis - expected_length);
            for (int i = 0; i < root.window_count; ++i) {
                double desired = start + fmin(strip * (double) i, max_offset);
                float rounded = (float) desired;
                float lower = nextafterf(rounded, -INFINITY);
                float upper = nextafterf(rounded, INFINITY);
                double tolerance = fmax(fabs((double) rounded - lower), fabs((double) upper - rounded));
                if (!isfinite(tolerance)) tolerance = fabs((double) rounded - lower);
                float frame_origin = horizontal ? root.window_area[i].x : root.window_area[i].y;
                TEST_CHECK(fabs((double) frame_origin - desired) <= tolerance, true);
            }
        }

        struct window_node single = { .area = horizontal
                                               ? (struct area) { 16777216.0f, 3.0f, 4.0f, 9.0f }
                                               : (struct area) { 3.0f, -16777216.0f, 9.0f, 4.0f },
                                      .window_count = 1, .window_list = { 1 }, .window_order = { 1 } };
        struct view single_view = { .layout = layouts[layout_index], .root = &single,
                                    .accordion_padding = INT_MAX };
        view_update_accordion(&single_view);
        TEST_CHECK(memcmp(&single.window_area[0], &single.area, sizeof(single.area)), 0);
    }
})

struct accordion_focus_counts { int update, flush, visible; bool is_visible; };
static bool accordion_focus_visible(uint64_t sid, void *context)
{
    (void) sid;
    struct accordion_focus_counts *counts = context;
    ++counts->visible;
    return counts->is_visible;
}
static void accordion_focus_update(struct view *view, void *context)
{ (void) view; ++((struct accordion_focus_counts *) context)->update; }
static void accordion_focus_flush(struct window_node *root, void *context)
{ (void) root; ++((struct accordion_focus_counts *) context)->flush; }

TEST_FUNC(accordion_focus_change_updates_and_flushes_once_without_reordering,
{
    bool initialized_window = false, initialized_managed = false;
    if (!g_window_manager.window.buckets) {
        table_init(&g_window_manager.window, 8, hash_wm, compare_wm);
        initialized_window = true;
    }
    if (!g_window_manager.managed_window.buckets) {
        table_init(&g_window_manager.managed_window, 8, hash_wm, compare_wm);
        initialized_managed = true;
    }
    struct application application = { 0 };
    struct window window = { .id = 72, .application = &application };
    struct window_node root = { .window_count = 2, .window_list = { 71, 72 }, .window_order = { 71, 72 } };
    struct view view = { .sid = 9, .layout = VIEW_ACCORDION_HORIZONTAL, .root = &root, .accordion_padding = 30 };
    table_add(&g_window_manager.window, &window.id, &window);
    table_add(&g_window_manager.managed_window, &window.id, &view);
    struct accordion_focus_counts counts = { .is_visible = true };
    struct view_test_platform_ops platform = { accordion_focus_visible, accordion_focus_update,
                                               accordion_focus_flush, &counts, NULL, NULL };
    view_test_set_platform_ops(&platform);
    g_window_manager.focused_window_id = 0;
    g_mouse_state.ffm_window_id = window.id;
    window_did_receive_focus(&g_window_manager, &g_mouse_state, &window);
    TEST_CHECK(counts.update, 1); TEST_CHECK(counts.flush, 1); TEST_CHECK(counts.visible, 1);
    TEST_CHECK(root.window_list[0], 71U); TEST_CHECK(root.window_list[1], 72U);
    TEST_CHECK(root.window_order[0], 71U); TEST_CHECK(root.window_order[1], 72U);
    window_did_receive_focus(&g_window_manager, &g_mouse_state, &window);
    TEST_CHECK(counts.update, 1); TEST_CHECK(counts.flush, 1);
    view_test_set_platform_ops(NULL);
    table_remove(&g_window_manager.managed_window, &window.id);
    table_remove(&g_window_manager.window, &window.id);
    if (initialized_managed) { table_free(&g_window_manager.managed_window); memset(&g_window_manager.managed_window, 0, sizeof(g_window_manager.managed_window)); }
    if (initialized_window) { table_free(&g_window_manager.window); memset(&g_window_manager.window, 0, sizeof(g_window_manager.window)); }
    g_window_manager.focused_window_id = 0;
})

TEST_FUNC(accordion_batched_lifecycle_recomputes_before_visibility_and_deduplicates,
{
    struct window_node root = { .window_count = 2, .window_list = { 1, 2 }, .window_order = { 1, 2 } };
    struct view view = { .sid = 9, .layout = VIEW_ACCORDION_VERTICAL, .root = &root,
                         .accordion_padding = 30, .flags = VIEW_IS_DIRTY };
    struct view *views[] = { &view, &view };
    struct accordion_focus_counts counts = { .is_visible = false };
    struct view_test_platform_ops platform = { accordion_focus_visible, accordion_focus_update,
                                               accordion_focus_flush, &counts, NULL, NULL };
    view_test_set_platform_ops(&platform);
    event_loop_flush_batched_views(views, 2);
    TEST_CHECK(counts.update, 1); TEST_CHECK(counts.visible, 1); TEST_CHECK(counts.flush, 0);
    TEST_CHECK(view_is_dirty(&view), true);
    counts.is_visible = true;
    event_loop_flush_batched_views(views, 2);
    TEST_CHECK(counts.update, 2); TEST_CHECK(counts.visible, 2); TEST_CHECK(counts.flush, 1);
    TEST_CHECK(view_is_dirty(&view), false);
    view_test_set_platform_ops(NULL);
})

TEST_FUNC(accordion_swap_flush_defers_only_when_focus_notification_will_recompute,
{
    struct view horizontal = { .layout = VIEW_ACCORDION_HORIZONTAL };
    struct view vertical = { .layout = VIEW_ACCORDION_VERTICAL };
    struct view stack = { .layout = VIEW_STACK };
    TEST_CHECK(window_manager_defer_accordion_swap_flush(&horizontal, 10, 10, 11), true);
    TEST_CHECK(window_manager_defer_accordion_swap_flush(&vertical, 11, 10, 11), true);
    TEST_CHECK(window_manager_defer_accordion_swap_flush(&horizontal, 12, 10, 11), false);
    TEST_CHECK(window_manager_defer_accordion_swap_flush(&stack, 10, 10, 11), false);
})

TEST_FUNC(scrolling_reveals_focus_and_preserves_overflow_stack,
{
    struct window_node root = { .window_count = 4, .window_list = { 1, 2, 3, 4 },
                                .area = { .x = -1000, .w = 1000, .h = 700 } };
    struct view view = { .root = &root, .layout = VIEW_SCROLLING, .tracks.limit = 3,
                         .strip = { .widths = { 33, 67, 50 }, .mode = STRIP_OVERFLOW } };
    TEST_OVERRIDE(g_window_manager.focused_window_id, 1U);
    view_update_tracks(&view);
    TEST_CHECK(root.window_area[0].x, -1000.0f);
    TEST_CHECK(root.window_area[1].w, 670.0f);
    g_window_manager.focused_window_id = 4;
    view_update_tracks(&view);
    TEST_CHECK(root.window_area[2].x, -750.0f);
    TEST_CHECK(memcmp(&root.window_area[2], &root.window_area[3], sizeof(struct area)), 0);
    view.strip.fit = 3;
    view_update_tracks(&view);
    TEST_CHECK(root.window_area[3].w, 1000.0f);
    TEST_CHECK(root.window_area[3].x, -1000.0f);
})

TEST_FUNC(weighted_tracks_geometry_normalizes_present_weights_and_stacks_overflow,
{
    struct window_node root = { .window_count = 4, .window_list = { 1, 2, 3, 4 } };
    struct view view = { .root = &root, .layout = VIEW_COLUMNS, .window_gap = 10,
                         .flags = VIEW_ENABLE_PADDING | VIEW_ENABLE_GAP,
                         .left_padding = 10, .right_padding = 20, .top_padding = 8, .bottom_padding = 9,
                         .tracks = { .limit = 2, .weights.values = { 2, 1, 20 } } };
    CGRect bounds = CGRectMake(-100, 20, 330, 207);
    root.area = view_layout_area(&view, bounds);
    view_update_tracks(&view);
    TEST_CHECK(root.has_window_areas, true);
    TEST_CHECK(root.window_area[0].x, -90.0f);
    TEST_CHECK(root.window_area[0].w, 193.0f);
    TEST_CHECK(root.window_area[0].h, 190.0f);
    TEST_CHECK(root.window_area[1].x, 113.0f);
    TEST_CHECK(root.window_area[1].w, 97.0f);
    TEST_CHECK(memcmp(&root.window_area[1], &root.window_area[2], sizeof(struct area)), 0);
    TEST_CHECK(memcmp(&root.window_area[1], &root.window_area[3], sizeof(struct area)), 0);

    view.layout = VIEW_ROWS;
    view_update_tracks(&view);
    TEST_CHECK(root.window_area[0].y, 28.0f);
    TEST_CHECK(root.window_area[0].h, 120.0f);
    TEST_CHECK(root.window_area[0].w, 300.0f);
    TEST_CHECK(root.window_area[1].y, 158.0f);
    TEST_CHECK(root.window_area[1].h, 60.0f);
    TEST_CHECK(memcmp(&root.window_area[1], &root.window_area[3], sizeof(struct area)), 0);

    view.tracks = (struct view_track_settings) {0};
    view.layout = VIEW_COLUMNS;
    view_update_tracks(&view);
    const float origins[] = { -90.0f, -12.0f, 65.0f, 143.0f };
    const float widths[] = { 68.0f, 67.0f, 68.0f, 67.0f };
    for (int i = 0; i < root.window_count; ++i) {
        TEST_CHECK(root.window_area[i].x, origins[i]);
        TEST_CHECK(root.window_area[i].w, widths[i]);
    }
    view_clear_flag(&view, VIEW_ENABLE_GAP);
    view.tracks.weights.values[0] = 3;
    view_update_tracks(&view);
    TEST_CHECK(root.window_area[0].w, 150.0f);
    TEST_CHECK(root.window_area[1].w, 50.0f);
    TEST_CHECK(root.window_area[3].x + root.window_area[3].w, 210.0f);
    view.tracks.limit = 1;
    view_update_tracks(&view);
    for (int i = 0; i < root.window_count; ++i) {
        TEST_CHECK(memcmp(&root.area, &root.window_area[i], sizeof(struct area)), 0);
    }
    root.window_count = 0;
    view_update_tracks(&view);
    TEST_CHECK(root.has_window_areas, false);
})

TEST_FUNC(weighted_tracks_append_after_focus_and_fill_vacated_slots_in_order,
{
    struct window_node root = { .area = { 0, 0, 800, 600 }, .window_count = 3,
                                .window_list = { 11, 12, 13 }, .window_order = { 11, 12, 13 } };
    struct view view = { .root = &root, .layout = VIEW_COLUMNS, .tracks.limit = 3 };
    struct window add = { .id = 14 }, remove = { .id = 12 };
    TEST_OVERRIDE(g_window_manager.focused_window_id, 12);
    TEST_CHECK(window_node_make_window_order_head(&root, 12), true);
    TEST_CHECK(view_add_window_node_with_insertion_point(&view, &add, 11), &root);
    TEST_CHECK(root.window_count, 4);
    TEST_CHECK(root.window_list[0], 11U);
    TEST_CHECK(root.window_list[1], 12U);
    TEST_CHECK(root.window_list[2], 13U);
    TEST_CHECK(root.window_list[3], 14U);
    TEST_CHECK(root.window_order[0], 12U);
    TEST_CHECK(view_track_top_window(&view, 2), 13U);
    view_update_tracks(&view);
    TEST_CHECK(root.window_area[2].x, 533.0f);
    TEST_CHECK(root.window_area[3].x, 533.0f);
    TEST_CHECK(view_remove_window_node(&view, &remove), NULL);
    view_update_tracks(&view);
    TEST_CHECK(root.window_count, 3);
    TEST_CHECK(root.window_list[0], 11U);
    TEST_CHECK(root.window_list[1], 13U);
    TEST_CHECK(root.window_list[2], 14U);
    TEST_CHECK(root.window_area[1].x, 267.0f);
    TEST_CHECK(root.window_area[2].x, 533.0f);
    g_window_manager.focused_window_id = remove.id;
    TEST_CHECK(view_add_window_node_with_insertion_point(&view, &remove, 0), &root);
    TEST_CHECK(view_track_top_window(&view, 2), 12U);
})

TEST_FUNC(weighted_tracks_query_reports_type_and_first_and_last_track,
{
    struct window_node root = { .window_count = 4, .window_list = { 1, 2, 3, 4 }, .window_order = { 1, 4, 3, 2 } };
    struct view view = { .root = &root, .layout = VIEW_ROWS, .tracks.limit = 2 };
    char *output = NULL;
    size_t length = 0;
    FILE *rsp = open_memstream(&output, &length);
    TEST_CHECK(rsp != NULL, true);
    if (rsp) {
        view_serialize(rsp, &view, SPACE_PROPERTY_TYPE | SPACE_PROPERTY_FIRST_WINDOW | SPACE_PROPERTY_LAST_WINDOW);
        fclose(rsp);
        TEST_CHECK(strcmp(output, "{\n\t\"type\":\"rows\",\n\t\"first-window\":1,\n\t\"last-window\":4\n}"), 0);
        free(output);
    }
})

static CFStringRef weighted_tracks_test_space_display(int connection, uint64_t sid)
{
    return NULL;
}

static CGRect weighted_tracks_test_display_bounds(uint32_t did, void *context)
{
    return CGRectMake(-200, 0, 600, 400);
}

static bool weighted_tracks_test_bar_hidden(void *context)
{
    return true;
}

static int weighted_tracks_test_notch_height(uint32_t did, void *context)
{
    return 0;
}

TEST_FUNC(weighted_tracks_view_update_and_frame_correction_use_window_areas,
{
    TEST_OVERRIDE(test_space_platform.copy_space_display, weighted_tracks_test_space_display);
    TEST_OVERRIDE(display_bounds_test_ops, ((struct display_bounds_platform_ops) {
        .display_bounds = weighted_tracks_test_display_bounds,
        .menu_bar_hidden = weighted_tracks_test_bar_hidden, .dock_hidden = weighted_tracks_test_bar_hidden,
        .notch_height = weighted_tracks_test_notch_height
    }));
    TEST_OVERRIDE(g_display_manager.mode, EXTERNAL_BAR_OFF);
    TEST_OVERRIDE(view_test_platform_ops, ((struct view_test_platform_ops) {0}));
    struct window_node root = { .window_count = 3, .window_list = { 11, 12, 13 }, .window_order = { 13, 12, 11 } };
    struct view view = { .root = &root, .layout = VIEW_ROWS, .flags = VIEW_ENABLE_GAP | VIEW_ENABLE_PADDING,
        .left_padding = 10, .right_padding = 20, .top_padding = 30, .bottom_padding = 40, .window_gap = 12,
        .tracks = { .limit = 2, .weights.values = { 1, 2 } } };
    view_update(&view);
    TEST_CHECK(view_is_invalid(&view), false);
    TEST_CHECK(view_is_dirty(&view), true);
    TEST_CHECK(accordion_area_is_valid(root.window_area[0], root.area), true);
    const CGRect first = CGRectMake(-190, 30, 570, 106), overflow = CGRectMake(-190, 148, 570, 212);
    TEST_CHECK(managed_window_frame_differs(&root, 11, first), false);
    TEST_CHECK(managed_window_frame_differs(&root, 12, overflow), false);
    TEST_CHECK(managed_window_frame_differs(&root, 13, overflow), false);
    TEST_CHECK(managed_window_frame_differs(&root, 13, first), true);
})

TEST_FUNC(weighted_tracks_geometry_handles_extreme_padding_gaps_and_weights,
{
    struct window_node root = { .window_count = NODE_MAX_WINDOW_COUNT };
    struct view view = { .root = &root, .layout = VIEW_COLUMNS, .window_gap = INT_MAX,
                         .flags = VIEW_ENABLE_PADDING | VIEW_ENABLE_GAP,
                         .left_padding = INT_MAX, .right_padding = INT_MIN, .top_padding = INT_MIN,
                         .tracks = { .limit = INT_MAX, .weights.values = { UINT32_MAX, 1 } } };
    CGRect bounds = CGRectMake(-500, 100, 400, 250);
    root.area = view_layout_area(&view, bounds);
    view_update_tracks(&view);
    for (int i = 0; i < root.window_count; ++i) {
        TEST_CHECK(root.window_area[i].x, -100.0f);
        TEST_CHECK(root.window_area[i].w, 0.0f);
        TEST_CHECK(root.window_area[i].y, 100.0f);
        TEST_CHECK(root.window_area[i].h, 250.0f);
    }
    view_clear_flag(&view, VIEW_ENABLE_PADDING);
    root.area = view_layout_area(&view, bounds);
    view_update_tracks(&view);
    for (int i = 0; i < root.window_count; ++i) {
        struct area area = root.window_area[i];
        TEST_CHECK(isfinite(area.w) && area.w >= 0.9999f, true);
        TEST_CHECK(area.x >= -500.0f && area.x + area.w <= -99.9999f, true);
        if (i > 0) {
            struct area previous = root.window_area[i-1];
            TEST_CHECK(area.x >= previous.x + previous.w, true);
        }
    }
    TEST_CHECK(root.window_area[NODE_MAX_WINDOW_COUNT-1].x + root.window_area[NODE_MAX_WINDOW_COUNT-1].w,
               -100.0f);

    /* Float origins lose point precision at this coordinate. Tracks must not
       overlap or extend past the exact right edge of the stored root. */
    root.area = (struct area) { .x = 2147483648.0f, .w = 300, .h = 250 };
    root.window_count = 3;
    view_clear_flag(&view, VIEW_ENABLE_GAP);
    view.tracks = (struct view_track_settings) {0};
    view_update_tracks(&view);
    double edge = root.area.x;
    for (int i = 0; i < root.window_count; ++i) {
        struct area area = root.window_area[i];
        TEST_CHECK(area.x >= edge && area.w >= 0.0f, true);
        edge = (double) area.x + area.w;
        TEST_CHECK(edge <= (double) root.area.x + root.area.w, true);
    }
    TEST_CHECK(edge, (double) root.area.x + root.area.w);
})

TEST_FUNC(accordion_membership_insertion_removal_and_focus_preserve_order,
{
    struct window_node root = { .area = { 0, 0, 300, 200 }, .window_count = 3 };
    root.window_list[0] = root.window_order[0] = 1;
    root.window_list[1] = root.window_order[1] = 2;
    root.window_list[2] = root.window_order[2] = 3;
    struct view view = { .layout = VIEW_ACCORDION_HORIZONTAL, .root = &root, .accordion_padding = 30 };
    uint32_t expected[] = { 1, 2, 3 };
    for (int focus = 1; focus <= 3; ++focus) {
        g_window_manager.focused_window_id = (uint32_t) focus;
        view_update_accordion(&view);
        TEST_CHECK(memcmp(root.window_list, expected, sizeof(expected)), 0);
    }

    struct window remove = { .id = 2 };
    TEST_CHECK(view_remove_window_node(&view, &remove), NULL);
    TEST_CHECK(root.window_count, 2);
    TEST_CHECK(root.window_list[0], 1U);
    TEST_CHECK(root.window_list[1], 3U);

    struct window add = { .id = 4 };
    TEST_CHECK(view_add_window_node_with_insertion_point(&view, &add, 0), &root);
    TEST_CHECK(root.window_count, 3);
    TEST_CHECK(root.window_list[0], 1U);
    TEST_CHECK(root.window_list[1], 4U);
    TEST_CHECK(root.window_list[2], 3U);
    g_window_manager.focused_window_id = 3;
    view_update_accordion(&view);
    TEST_CHECK(root.window_list[0], 1U);
    TEST_CHECK(root.window_list[1], 4U);
    TEST_CHECK(root.window_list[2], 3U);
})
