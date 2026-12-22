static int active_window_highlight_refresh_calls;
static int active_window_highlight_hide_calls;
static uint32_t active_window_highlight_refresh_target_wid;
static CGRect active_window_highlight_refresh_target_frame;
static bool active_window_highlight_refresh_target_frame_valid;

static void active_window_highlight_test_refresh_observer(struct window_manager *wm,
                                                           uint32_t target_wid,
                                                           const CGRect *target_frame)
{
    (void) wm;
    active_window_highlight_refresh_target_wid = target_wid;
    active_window_highlight_refresh_target_frame_valid = target_frame != NULL;
    if (target_frame) active_window_highlight_refresh_target_frame = *target_frame;
    ++active_window_highlight_refresh_calls;
}

static void active_window_highlight_test_hide_observer(struct window_manager *wm)
{
    (void) wm;
    ++active_window_highlight_hide_calls;
}

TEST_FUNC(inactive_window_dim_fills_tile_without_border_or_outset,
{
    uint8_t pixels[20 * 20] = {0};
    struct active_window_highlight dim = {
        .context = CGBitmapContextCreate(pixels, 20, 20, 8, 20, NULL, (CGBitmapInfo) kCGImageAlphaOnly)
    };
    TEST_CHECK(dim.context != NULL, true);
    if (!dim.context) return result;
    struct active_window_highlight_geometry geometry =
        active_window_highlight_geometry_make(CGRectMake(10, 10, 20, 20), 0, 8);
    TEST_CHECK(CGRectEqualToRect(geometry.frame, CGRectMake(10, 10, 20, 20)), true);
    TEST_CHECK(active_window_highlight_draw(&dim, &geometry, 0x40000000), true);
    TEST_CHECK(pixels[0], 0);
    TEST_CHECK(pixels[210], 64);
    TEST_CHECK(active_window_highlight_draw(&dim, &geometry, 0x80000000), true);
    TEST_CHECK(pixels[210], 128);
    CGContextRelease(dim.context);
});

TEST_FUNC(active_window_highlight_geometry_is_bounded_and_outset,
{
    TEST_CHECK(ACTIVE_WINDOW_HIGHLIGHT_COLOR_DEFAULT, 0xffd75f5fU);
    TEST_CHECK(ACTIVE_WINDOW_HIGHLIGHT_RADIUS_DEFAULT, 9.0f);
    TEST_CHECK(ACTIVE_WINDOW_HIGHLIGHT_WIDTH_DEFAULT, 4.0f);

    struct active_window_highlight_geometry geometry =
        active_window_highlight_geometry_make(CGRectMake(10.0, 20.0, 100.0, 40.0), 4.0f, 9.0f);
    TEST_CHECK(geometry.frame.origin.x, 8.0);
    TEST_CHECK(geometry.frame.origin.y, 18.0);
    TEST_CHECK(geometry.frame.size.width, 104.0);
    TEST_CHECK(geometry.frame.size.height, 44.0);
    TEST_CHECK(geometry.stroke_width, 4.0);
    TEST_CHECK(geometry.stroke_rect.origin.x, 2.0);
    TEST_CHECK(geometry.stroke_rect.origin.y, 2.0);
    TEST_CHECK(geometry.stroke_rect.size.width, 100.0);
    TEST_CHECK(geometry.stroke_rect.size.height, 40.0);
    TEST_CHECK(geometry.corner_radius_x, 11.0);
    TEST_CHECK(geometry.corner_radius_y, 11.0);

    struct active_window_highlight_geometry odd_width =
        active_window_highlight_geometry_make(CGRectMake(10.0, 20.0, 100.0, 40.0), 3.0f, 9.0f);
    TEST_CHECK(odd_width.frame.origin.x, 8.0);
    TEST_CHECK(odd_width.frame.origin.y, 18.0);
    TEST_CHECK(odd_width.frame.size.width, 104.0);
    TEST_CHECK(odd_width.frame.size.height, 44.0);
    TEST_CHECK(odd_width.stroke_rect.origin.x, 2.0);
    TEST_CHECK(odd_width.stroke_rect.origin.y, 2.0);
    TEST_CHECK(odd_width.stroke_rect.size.width, 100.0);
    TEST_CHECK(odd_width.stroke_rect.size.height, 40.0);
    TEST_CHECK(CGRectGetMinX(odd_width.frame) + CGRectGetMinX(odd_width.stroke_rect) -
               0.5 * odd_width.stroke_width, 8.5);
    TEST_CHECK(CGRectGetMinY(odd_width.frame) + CGRectGetMinY(odd_width.stroke_rect) -
               0.5 * odd_width.stroke_width, 18.5);
    TEST_CHECK(CGRectGetMinX(odd_width.frame) + CGRectGetMaxX(odd_width.stroke_rect) +
               0.5 * odd_width.stroke_width, 111.5);
    TEST_CHECK(CGRectGetMinY(odd_width.frame) + CGRectGetMaxY(odd_width.stroke_rect) +
               0.5 * odd_width.stroke_width, 61.5);

    struct active_window_highlight_geometry clamped =
        active_window_highlight_geometry_make(CGRectMake(0.0, 0.0, 8.0, 4.0), 100.0f, 100.0f);
    TEST_CHECK(clamped.stroke_width, 2.0);
    TEST_CHECK(clamped.frame.size.width, 10.0);
    TEST_CHECK(clamped.frame.size.height, 6.0);
    TEST_CHECK(clamped.stroke_rect.size.width, 8.0);
    TEST_CHECK(clamped.stroke_rect.size.height, 4.0);
    TEST_CHECK(clamped.corner_radius_x, 4.0);
    TEST_CHECK(clamped.corner_radius_y, 2.0);

    struct active_window_highlight_geometry empty =
        active_window_highlight_geometry_make(CGRectMake(3.0, 4.0, -8.0, -4.0), 4.0f, 9.0f);
    TEST_CHECK(empty.stroke_width, 0.0);
    TEST_CHECK(empty.frame.size.width, 0.0);
    TEST_CHECK(empty.frame.size.height, 0.0);
    TEST_CHECK(empty.stroke_rect.size.width, 0.0);
    TEST_CHECK(empty.stroke_rect.size.height, 0.0);

    struct active_window_highlight state = {
        .id = 7,
        .context = (CGContextRef) (uintptr_t) 1,
        .target_wid = 42,
        .ordered = true
    };
    TEST_CHECK(active_window_highlight_can_fast_update(&state, 42), true);
    TEST_CHECK(active_window_highlight_can_fast_update(&state, 99), false);
    active_window_highlight_invalidate_order(&state);
    TEST_CHECK(state.ordered, true);
    TEST_CHECK(state.needs_reorder, true);
    TEST_CHECK(active_window_highlight_can_fast_update(&state, 42), false);
});

TEST_FUNC(active_window_highlight_moves_without_redrawing_unchanged_geometry,
{
    struct active_window_highlight highlight = {
        .id = 7,
        .frame = CGRectMake(8.0, 18.0, 104.0, 44.0),
        .color = 0xff9ccfd8U,
        .width = 4.0f,
        .radius = 9.0f
    };
    struct active_window_highlight_geometry same =
        active_window_highlight_geometry_make(CGRectMake(10.0, 20.0, 100.0, 40.0), 4.0f, 9.0f);
    struct active_window_highlight_geometry moved =
        active_window_highlight_geometry_make(CGRectMake(10.0, 120.0, 100.0, 40.0), 4.0f, 9.0f);
    struct active_window_highlight_geometry resized =
        active_window_highlight_geometry_make(CGRectMake(10.0, 120.0, 120.0, 60.0), 4.0f, 9.0f);

    TEST_CHECK(active_window_highlight_needs_redraw(&highlight, &same,
                                                    highlight.color, highlight.width,
                                                    highlight.radius), false);
    TEST_CHECK(CGSizeEqualToSize(highlight.frame.size, moved.frame.size), true);
    TEST_CHECK(active_window_highlight_needs_redraw(&highlight, &moved,
                                                    highlight.color, highlight.width,
                                                    highlight.radius), false);
    TEST_CHECK(active_window_highlight_needs_redraw(&highlight, &resized,
                                                    highlight.color, highlight.width,
                                                    highlight.radius), true);
});

TEST_FUNC(active_window_highlight_pending_geometry_rejects_stale_server_frame,
{
    CGRect old_frame = CGRectMake(10.0, 20.0, 100.0, 50.0);
    CGRect new_frame = CGRectMake(40.0, 60.0, 300.0, 200.0);
    struct active_window_highlight highlight = {
        .pending_target_frame = new_frame,
        .pending_target_wid = 42,
        .pending_target_frame_valid = true
    };

    CGRect selected = window_manager_active_window_highlight_resolve_frame(&highlight, 42, old_frame);
    TEST_CHECK(CGRectEqualToRect(selected, new_frame), true);
    TEST_CHECK(highlight.pending_target_frame_valid, true);

    selected = window_manager_active_window_highlight_resolve_frame(&highlight, 42, new_frame);
    TEST_CHECK(CGRectEqualToRect(selected, new_frame), true);
    TEST_CHECK(highlight.pending_target_frame_valid, false);

    highlight.pending_target_frame = new_frame;
    highlight.pending_target_wid = 42;
    highlight.pending_target_frame_valid = true;
    selected = window_manager_active_window_highlight_resolve_frame(&highlight, 99, old_frame);
    TEST_CHECK(CGRectEqualToRect(selected, old_frame), true);
    TEST_CHECK(highlight.pending_target_frame_valid, false);
});

static uint64_t *active_window_highlight_test_no_display_spaces(uint32_t did, int *count)
{
    (void) did;
    *count = 0;
    return NULL;
}

TEST_FUNC(active_window_highlight_display_resize_refreshes_without_a_window_event,
{
    TEST_SAVE(g_window_manager.active_window_highlight);
    TEST_SAVE(window_manager_test_active_window_highlight_refresh_observer);
    TEST_SAVE(space_manager_test_display_space_list);
    window_manager_test_active_window_highlight_refresh_observer = active_window_highlight_test_refresh_observer;
    space_manager_test_display_space_list = active_window_highlight_test_no_display_spaces;

    CGRect old_frame = CGRectMake(10, 20, 300, 200);
    CGRect resized_frame = CGRectMake(10, 20, 200, 100);
    struct active_window_highlight *highlight = &g_window_manager.active_window_highlight;
    *highlight = (struct active_window_highlight) {
        .pending_target_wid = 42,
        .pending_target_frame = old_frame,
        .pending_target_frame_valid = true,
    };
    active_window_highlight_refresh_calls = 0;

    // No AX notification and no tiled frame write (e.g. a floating window).
    EVENT_HANDLER_DISPLAY_RESIZED((void *)(uintptr_t) 1, 0);
    TEST_CHECK(active_window_highlight_refresh_calls, 1);
    TEST_CHECK(active_window_highlight_refresh_target_frame_valid, false);
    CGRect selected = window_manager_active_window_highlight_resolve_frame(highlight, 42, resized_frame);
    TEST_CHECK(CGRectEqualToRect(selected, resized_frame), true);

    TEST_RESTORE(space_manager_test_display_space_list);
    TEST_RESTORE(window_manager_test_active_window_highlight_refresh_observer);
    TEST_RESTORE(g_window_manager.active_window_highlight);
});

TEST_FUNC(active_window_highlight_window_events_use_cached_frame,
{
    TEST_SAVE(window_manager_test_active_window_highlight_refresh_observer);
    TEST_SAVE(g_window_manager.focused_window_id);
    TEST_SAVE(g_mouse_state.native_resize);
    window_manager_test_active_window_highlight_refresh_observer = active_window_highlight_test_refresh_observer;
    g_mouse_state.native_resize = (struct native_resize_state) {0};

    struct window window = {
        .id = 42,
        .frame = CGRectMake(40.0, 60.0, 300.0, 200.0)
    };
    g_window_manager.focused_window_id = window.id;
    active_window_highlight_refresh_calls = 0;
    active_window_highlight_refresh_target_wid = 0;
    active_window_highlight_refresh_target_frame = CGRectZero;
    active_window_highlight_refresh_target_frame_valid = false;

    window_event_refresh_overlays(&window);
    TEST_CHECK(active_window_highlight_refresh_calls, 1);
    TEST_CHECK(active_window_highlight_refresh_target_wid, window.id);
    TEST_CHECK(active_window_highlight_refresh_target_frame_valid, true);
    TEST_CHECK(CGRectEqualToRect(active_window_highlight_refresh_target_frame, window.frame), true);

    g_window_manager.focused_window_id = 99;
    window_event_refresh_overlays(&window);
    TEST_CHECK(active_window_highlight_refresh_calls, 1);

    TEST_RESTORE(g_mouse_state.native_resize);
    TEST_RESTORE(g_window_manager.focused_window_id);
    TEST_RESTORE(window_manager_test_active_window_highlight_refresh_observer);
});

TEST_FUNC(active_window_highlight_native_move_waits_for_window_motion_before_hiding,
{
    struct table saved_windows = g_window_manager.window;
    TEST_SAVE(g_mouse_state);
    TEST_SAVE(g_window_manager.focused_window_id);
    TEST_SAVE(g_mission_control_mode);
    TEST_SAVE(window_manager_test_active_window_highlight_refresh_observer);
    TEST_SAVE(window_manager_test_active_window_highlight_hide_observer);

    g_window_manager.window = (struct table) {0};
    table_init(&g_window_manager.window, 4, hash_wm, compare_wm);
    struct window window = {
        .id = 42,
        .frame = CGRectMake(100.0, 200.0, 300.0, 150.0)
    };
    table_add(&g_window_manager.window, &window.id, &window);
    g_window_manager.focused_window_id = window.id;
    g_mission_control_mode = MISSION_CONTROL_MODE_INACTIVE;
    g_mouse_state = (struct mouse_state) { .active_button = MOUSE_BUTTON_NONE };
    window_manager_test_active_window_highlight_refresh_observer = active_window_highlight_test_refresh_observer;
    window_manager_test_active_window_highlight_hide_observer = active_window_highlight_test_hide_observer;
    active_window_highlight_refresh_calls = 0;
    active_window_highlight_hide_calls = 0;

    native_move_candidate_begin(&g_mouse_state, &window, kCGMouseButtonLeft);
    TEST_CHECK(native_move_drag(&g_mouse_state, kCGMouseButtonLeft), false);
    TEST_CHECK(g_mouse_state.native_move.dragging, true);
    TEST_CHECK(g_mouse_state.native_move.claimed, false);
    TEST_CHECK(active_window_highlight_hide_calls, 0);
    native_move_end(&g_mouse_state, kCGMouseButtonLeft);
    TEST_CHECK(active_window_highlight_refresh_calls, 0);

    native_move_candidate_begin(&g_mouse_state, &window, kCGMouseButtonLeft);
    TEST_CHECK(native_move_drag(&g_mouse_state, kCGMouseButtonLeft), false);
    window.frame.origin = CGPointMake(110.0, 210.0);
    TEST_CHECK(native_move_observe(&g_mouse_state, &window), true);
    TEST_CHECK(g_mouse_state.native_move.claimed, true);
    TEST_CHECK(active_window_highlight_hide_calls, 1);
    TEST_CHECK(active_window_highlight_refresh_calls, 0);
    TEST_CHECK(native_move_observe(&g_mouse_state, &window), true);
    TEST_CHECK(active_window_highlight_hide_calls, 1);

    TEST_CHECK(native_move_drag(&g_mouse_state, kCGMouseButtonLeft), true);
    TEST_CHECK(active_window_highlight_hide_calls, 1);
    TEST_CHECK(active_window_highlight_refresh_calls, 0);
    TEST_CHECK(native_move_drag(&g_mouse_state, kCGMouseButtonRight), false);

    window.frame.origin = CGPointMake(138.0, 238.0);
    native_move_end(&g_mouse_state, kCGMouseButtonLeft);
    TEST_CHECK(g_mouse_state.native_move.window_id, 0U);
    TEST_CHECK(active_window_highlight_hide_calls, 1);
    TEST_CHECK(active_window_highlight_refresh_calls, 1);
    TEST_CHECK(CGRectEqualToRect(active_window_highlight_refresh_target_frame,
                                 window.frame), true);

    native_move_candidate_begin(&g_mouse_state, &window, kCGMouseButtonLeft);
    g_mouse_state.native_resize.window_id = window.id;
    TEST_CHECK(native_move_drag(&g_mouse_state, kCGMouseButtonLeft), false);
    TEST_CHECK(g_mouse_state.native_move.window_id, 0U);
    TEST_CHECK(native_move_observe(&g_mouse_state, &window), false);
    TEST_CHECK(g_mouse_state.native_move.claimed, false);
    TEST_CHECK(active_window_highlight_hide_calls, 1);
    TEST_CHECK(active_window_highlight_refresh_calls, 1);

    table_free(&g_window_manager.window);
    g_window_manager.window = saved_windows;
    TEST_RESTORE(window_manager_test_active_window_highlight_hide_observer);
    TEST_RESTORE(window_manager_test_active_window_highlight_refresh_observer);
    TEST_RESTORE(g_mission_control_mode);
    TEST_RESTORE(g_window_manager.focused_window_id);
    TEST_RESTORE(g_mouse_state);
});

TEST_FUNC(active_window_highlight_manager_routes_enable_refresh_and_hide,
{
    __auto_type saved_refresh = window_manager_test_active_window_highlight_refresh_observer;
    bool saved_enabled = g_window_manager.enable_active_window_highlight;
    active_window_highlight_refresh_calls = 0;
    active_window_highlight_hide_calls = 0;
    window_manager_test_active_window_highlight_refresh_observer = active_window_highlight_test_refresh_observer;
    TEST_OVERRIDE(window_manager_test_active_window_highlight_hide_observer, active_window_highlight_test_hide_observer);

    window_manager_set_active_window_highlight_enabled(&g_window_manager, true);
    TEST_CHECK(g_window_manager.enable_active_window_highlight, true);
    TEST_CHECK(active_window_highlight_refresh_calls, 1);
    EVENT_HANDLER_ACTIVE_WINDOW_HIGHLIGHT_REFRESH(NULL, 0);
    TEST_CHECK(active_window_highlight_refresh_calls, 2);
    window_manager_hide_active_window_highlight(&g_window_manager);
    TEST_CHECK(active_window_highlight_hide_calls, 1);
    window_manager_set_active_window_highlight_enabled(&g_window_manager, false);
    TEST_CHECK(g_window_manager.enable_active_window_highlight, false);
    TEST_CHECK(active_window_highlight_refresh_calls, 3);

    uint32_t saved_focused_window_id = g_window_manager.focused_window_id;
    window_manager_test_active_window_highlight_refresh_observer = NULL;
    window_manager_refresh_active_window_highlight(&g_window_manager);
    TEST_CHECK(active_window_highlight_hide_calls, 2);
    g_window_manager.enable_active_window_highlight = true;
    g_window_manager.focused_window_id = 0;
    window_manager_refresh_active_window_highlight(&g_window_manager);
    TEST_CHECK(active_window_highlight_hide_calls, 3);

    g_window_manager.focused_window_id = saved_focused_window_id;
    g_window_manager.enable_active_window_highlight = saved_enabled;
    window_manager_test_active_window_highlight_refresh_observer = saved_refresh;
    TEST_RESTORE(window_manager_test_active_window_highlight_hide_observer);
});

static int active_window_highlight_space_visible_calls;
static bool active_window_highlight_space_visible_result;
static bool active_window_highlight_test_space_visible(uint64_t sid)
{
    (void) sid;
    ++active_window_highlight_space_visible_calls;
    return active_window_highlight_space_visible_result;
}

static CFArrayRef inactive_window_dim_test_spaces(int cid, int mask, CFArrayRef windows)
{
    uint64_t sid = 42;
    return cfarray_of_cfnumbers(&sid, sizeof(sid), 1, kCFNumberSInt64Type);
}

static bool inactive_window_dim_test_show(struct window *window, uint64_t sid, uint32_t color)
{
    window->dim.target_wid = window->id;
    window->dim.sid = sid;
    window->dim.color = color;
    return true;
}

static bool inactive_window_dim_test_ordered = true;
static CGError inactive_window_dim_test_window_is_ordered_in(int cid, uint32_t wid, uint8_t *ordered)
{
    *ordered = inactive_window_dim_test_ordered;
    return kCGErrorSuccess;
}

static uint32_t inactive_window_dim_test_main_window(struct application *app)
{
    return 2;
}

TEST_FUNC(inactive_window_dim_keeps_dialog_owner_bright,
{
    TEST_OVERRIDE(window_manager_test_show_dim, inactive_window_dim_test_show);
    TEST_OVERRIDE(window_manager_dim_window_is_ordered_in, inactive_window_dim_test_window_is_ordered_in);
    TEST_OVERRIDE(window_manager_dim_main_window, inactive_window_dim_test_main_window);
    TEST_OVERRIDE(window_test_membership_copy_spaces, inactive_window_dim_test_spaces);
    TEST_OVERRIDE(g_process_manager.front_pid, 123);
    TEST_OVERRIDE(g_mission_control_mode, MISSION_CONTROL_MODE_INACTIVE);
    TEST_OVERRIDE(window_manager_test_highlight_space_is_visible, active_window_highlight_test_space_visible);
    TEST_OVERRIDE(active_window_highlight_space_visible_result, true);

    struct application app = { .pid = 123 };
    struct window owner = { .id = 2, .application = &app };
    struct window peer = { .id = 3, .application = &app };
    struct window palette = { .id = 4, .application = &app, .role = kAXWindowRole,
                              .subrole = kAXSystemDialogSubrole, .is_root = true, .flags = WINDOW_FLOAT };
    struct window sheet = { .id = 5, .application = &app, .role = kAXSheetRole };
    struct view view = { .sid = 42, .layout = VIEW_BSP };
    struct window_manager wm = { .inactive_window_dim = 0.4f, .last_window_id = peer.id };
    pthread_mutex_init(&wm.window_animations_lock, NULL);
    table_init(&wm.window, 8, hash_wm, compare_wm);
    table_init(&wm.managed_window, 4, hash_wm, compare_wm);
    table_add(&wm.window, &owner.id, &owner);
    table_add(&wm.window, &peer.id, &peer);
    table_add(&wm.window, &palette.id, &palette);
    table_add(&wm.window, &sheet.id, &sheet);
    table_add(&wm.managed_window, &owner.id, &view);
    table_add(&wm.managed_window, &peer.id, &view);

    // Rex's root system dialog and SolidCraft's sheet both leave AXMainWindow
    // on the document. Only that tile should be exempt, not every app window.
    uint32_t dialogs[] = { palette.id, sheet.id };
    for (int i = 0; i < array_count(dialogs); ++i) {
        wm.focused_window_id = dialogs[i];
        owner.dim.color = peer.dim.color = 0;
        window_manager_refresh_window_dim(&wm, &owner, NULL);
        window_manager_refresh_window_dim(&wm, &peer, NULL);
        TEST_CHECK(owner.dim.color, 0U);
        TEST_CHECK(peer.dim.color, 0x66000000U);
        TEST_CHECK(wm.focused_window_id, dialogs[i]);
    }

    // A rule-managed dialog is itself the active tile, not a transient.
    table_add(&wm.managed_window, &sheet.id, &view);
    owner.dim.color = 0;
    window_manager_refresh_window_dim(&wm, &owner, NULL);
    TEST_CHECK(owner.dim.color, 0x66000000U);
    table_remove(&wm.managed_window, &sheet.id);

    owner.dim.color = 0;
    g_process_manager.front_pid = 456;
    window_manager_refresh_window_dim(&wm, &owner, NULL);
    TEST_CHECK(owner.dim.color, 0x66000000U);
    g_process_manager.front_pid = app.pid;
    owner.dim.color = 0;
    palette.subrole = kAXStandardWindowSubrole;
    wm.focused_window_id = palette.id;
    window_manager_refresh_window_dim(&wm, &owner, NULL);
    TEST_CHECK(owner.dim.color, 0x66000000U);

    table_free(&wm.window);
    table_free(&wm.managed_window);
    pthread_mutex_destroy(&wm.window_animations_lock);
});

TEST_FUNC(inactive_window_dim_tracks_focus_visibility_and_management,
{
    TEST_SAVE(window_manager_test_show_dim);
    TEST_OVERRIDE(window_manager_dim_window_is_ordered_in, inactive_window_dim_test_window_is_ordered_in);
    TEST_OVERRIDE(window_test_membership_copy_spaces, inactive_window_dim_test_spaces);
    TEST_OVERRIDE(g_process_manager.front_pid, 123);
    TEST_OVERRIDE(g_window_manager.inactive_window_dim, 0.25f);
    TEST_OVERRIDE(g_window_manager.focused_window_id, 1U);
    TEST_SAVE(window_manager_test_highlight_space_is_visible);
    TEST_SAVE(g_mission_control_mode);
    window_manager_test_show_dim = inactive_window_dim_test_show;
    window_manager_test_highlight_space_is_visible = active_window_highlight_test_space_visible;
    active_window_highlight_space_visible_result = true;
    g_mission_control_mode = MISSION_CONTROL_MODE_INACTIVE;

    struct window_manager wm = { .focused_window_id = 1, .inactive_window_dim = 0.25f };
    struct application app = { .pid = 123 };
    struct window window = { .id = 2, .application = &app };
    struct view view = { .sid = 42, .layout = VIEW_BSP };
    pthread_mutex_init(&wm.window_animations_lock, NULL);
    table_init(&wm.window, 4, hash_wm, compare_wm);
    table_init(&wm.managed_window, 4, hash_wm, compare_wm);
    table_add(&wm.window, &window.id, &window);

    window_manager_refresh_window_dim(&wm, &window, NULL);
    TEST_CHECK(window.dim.target_wid, 0U);
    table_add(&wm.managed_window, &window.id, &view);
    window.frame = CGRectMake(20, 40, 200, 150);
    window_event_refresh_overlays(&window);
    CGRect selected = window_manager_active_window_highlight_resolve_frame(&window.dim, window.id, CGRectZero);
    TEST_CHECK(CGRectEqualToRect(selected, window.frame), true);
    struct event moved = { .type = WINDOW_MOVED, .context = (void *) (uintptr_t) window.id };
    TEST_CHECK(event_loop_refresh_window_dim(&wm, moved), false);
    TEST_CHECK(window.dim.target_wid, window.id);
    TEST_CHECK(window.dim.sid, view.sid);
    TEST_CHECK(window.dim.color, 0x40000000U);
    TEST_CHECK(event_loop_refresh_window_dim(&wm, (struct event) { .type = WINDOW_FOCUSED }), true);

    window.dim.color = 0;
    wm.focused_window_id = window.id;
    window_manager_refresh_window_dim(&wm, &window, NULL);
    TEST_CHECK(window.dim.color, 0U);
    // A failed adoption leaves the old focused ID cached after an app switch.
    g_process_manager.front_pid = 456;
    window_manager_refresh_window_dim(&wm, &window, NULL);
    TEST_CHECK(window.dim.color, 0x40000000U);
    window.dim.color = 0;
    wm.focused_window_id = 1;
    view.sid = 99;
    window_manager_refresh_window_dim(&wm, &window, NULL);
    TEST_CHECK(window.dim.color, 0U);
    view.sid = 42;
    uint16_t excluded[] = { WINDOW_FLOAT, WINDOW_MINIMIZE, WINDOW_FULLSCREEN, WINDOW_ORDERED_OUT };
    for (size_t i = 0; i < array_count(excluded); ++i) {
        window.flags = excluded[i];
        window_manager_refresh_window_dim(&wm, &window, NULL);
        TEST_CHECK(window.dim.color, 0U);
    }
    window.flags = 0;
    active_window_highlight_space_visible_result = false;
    window_manager_refresh_window_dim(&wm, &window, NULL);
    TEST_CHECK(window.dim.color, 0U);
    active_window_highlight_space_visible_result = true;
    g_mission_control_mode = MISSION_CONTROL_MODE_SHOW;
    window_manager_refresh_window_dim(&wm, &window, NULL);
    TEST_CHECK(window.dim.color, 0U);
    g_mission_control_mode = MISSION_CONTROL_MODE_INACTIVE;
    window_manager_refresh_window_dim(&wm, &window, NULL);
    TEST_CHECK(window.dim.color, 0x40000000U);
    view.layout = VIEW_FLOAT;
    window_manager_refresh_window_dim(&wm, &window, NULL);
    TEST_CHECK(window.dim.target_wid, 0U);
    view.layout = VIEW_ACCORDION_HORIZONTAL;
    window_manager_refresh_window_dim(&wm, &window, NULL);
    TEST_CHECK(window.dim.target_wid, window.id);
    wm.inactive_window_dim = 0.0f;
    window_manager_refresh_window_dims(&wm);
    TEST_CHECK(window.dim.target_wid, 0U);

    table_free(&wm.window);
    table_free(&wm.managed_window);
    pthread_mutex_destroy(&wm.window_animations_lock);
    TEST_RESTORE(g_mission_control_mode);
    TEST_RESTORE(window_manager_test_highlight_space_is_visible);
    TEST_RESTORE(window_manager_test_show_dim);
});

static struct {
    unsigned calls;
    uint32_t wid;
    float alpha;
    float duration;
    bool accept;
    bool unconfirmed;
    bool reject_once;
    uint64_t deadline;
} inactive_window_opacity_wire;

static bool inactive_window_opacity_capture(const uint8_t *bytes, size_t length)
{
    if (length != 15 || !sa_message_is_valid(bytes + 2, length - 2)) return false;
    memcpy(&inactive_window_opacity_wire.wid, bytes + 3, sizeof(uint32_t));
    memcpy(&inactive_window_opacity_wire.alpha, bytes + 7, sizeof(float));
    memcpy(&inactive_window_opacity_wire.duration, bytes + 11, sizeof(float));
    ++inactive_window_opacity_wire.calls;
    return inactive_window_opacity_wire.accept;
}

static bool inactive_window_opacity_test_transport(char *bytes, size_t length)
{
    return inactive_window_opacity_capture((const uint8_t *) bytes, length);
}

static enum sa_opacity_result inactive_window_opacity_test_bounded_transport(const uint8_t *bytes, size_t length,
                                                                             uint64_t deadline)
{
    if (length < 3 || bytes[2] != SA_OPCODE_WINDOW_OPACITY_NOW) return SA_OPACITY_FAILED;
    bool accepted = inactive_window_opacity_capture(bytes, length);
    inactive_window_opacity_wire.deadline = deadline;
    if (inactive_window_opacity_wire.reject_once) {
        inactive_window_opacity_wire.reject_once = false;
        return SA_OPACITY_REJECTED;
    }
    if (accepted) return SA_OPACITY_ACKNOWLEDGED;
    return inactive_window_opacity_wire.unconfirmed ? SA_OPACITY_UNCONFIRMED : SA_OPACITY_FAILED;
}

TEST_FUNC(inactive_window_opacity_follows_tile_dimming_without_replacing_window_opacity,
{
    TEST_OVERRIDE(window_manager_test_show_dim, inactive_window_dim_test_show);
    TEST_OVERRIDE(window_manager_dim_window_is_ordered_in, inactive_window_dim_test_window_is_ordered_in);
    TEST_OVERRIDE(inactive_window_dim_test_ordered, true);
    TEST_OVERRIDE(window_test_membership_copy_spaces, inactive_window_dim_test_spaces);
    TEST_OVERRIDE(g_process_manager.front_pid, 123);
    TEST_OVERRIDE(g_mission_control_mode, MISSION_CONTROL_MODE_INACTIVE);
    TEST_OVERRIDE(window_manager_test_highlight_space_is_visible, active_window_highlight_test_space_visible);
    TEST_OVERRIDE(active_window_highlight_space_visible_result, true);
    TEST_OVERRIDE(scripting_addition_transport, inactive_window_opacity_test_transport);
    TEST_OVERRIDE(scripting_addition_opacity_transport, inactive_window_opacity_test_bounded_transport);
    inactive_window_opacity_wire.calls = 0;
    inactive_window_opacity_wire.accept = true;

    struct window_manager wm = { .focused_window_id = 1, .inactive_window_opacity = 0.5f,
                                 .window_opacity_duration = 0.25f };
    struct application app = { .pid = 123 };
    struct window window = { .id = 2, .application = &app };
    struct view view = { .sid = 42, .layout = VIEW_BSP };
    pthread_mutex_init(&wm.window_animations_lock, NULL);
    table_init(&wm.window, 4, hash_wm, compare_wm);
    table_init(&wm.managed_window, 4, hash_wm, compare_wm);
    table_add(&wm.window, &window.id, &window);
    table_add(&wm.managed_window, &window.id, &view);

    window_manager_refresh_window_dims(&wm);
    TEST_CHECK(inactive_window_opacity_wire.wid, window.id);
    TEST_CHECK(inactive_window_opacity_wire.alpha, 0.5f);
    TEST_CHECK(window_manager_set_opacity(&wm, &window, 0.8f), true);
    TEST_CHECK(inactive_window_opacity_wire.alpha, 0.4f);
    TEST_CHECK(inactive_window_opacity_wire.duration, wm.window_opacity_duration);
    TEST_CHECK(window.dim.target_wid, 0U);
    wm.inactive_window_dim = 0.25f;
    window_manager_refresh_window_dims(&wm);
    TEST_CHECK(window.dim.color, 0x40000000U);
    TEST_CHECK(inactive_window_opacity_wire.calls, 2U);

    TEST_CHECK(window_manager_set_opacity(&wm, &window, 0.6f), true);
    TEST_CHECK(inactive_window_opacity_wire.alpha, 0.3f);
    wm.focused_window_id = window.id;
    window_manager_refresh_window_dims(&wm);
    TEST_CHECK(inactive_window_opacity_wire.alpha, 0.6f);

    wm.focused_window_id = 1;
    window_manager_refresh_window_dims(&wm);
    TEST_CHECK(inactive_window_opacity_wire.alpha, 0.3f);
    view.layout = VIEW_FLOAT;
    window_manager_refresh_window_dims(&wm);
    TEST_CHECK(inactive_window_opacity_wire.alpha, 0.6f);
    view.layout = VIEW_BSP;
    window_manager_refresh_window_dims(&wm);
    TEST_CHECK(inactive_window_opacity_wire.alpha, 0.3f);

    inactive_window_dim_test_ordered = false;
    window_manager_refresh_window_dims(&wm);
    TEST_CHECK(inactive_window_opacity_wire.alpha, 0.6f);
    inactive_window_dim_test_ordered = true;
    window_manager_refresh_window_dims(&wm);
    TEST_CHECK(inactive_window_opacity_wire.alpha, 0.3f);

    wm.inactive_window_opacity = 1.0f;
    window_manager_refresh_window_dims(&wm);
    TEST_CHECK(inactive_window_opacity_wire.alpha, 0.6f);
    TEST_CHECK(window.dim.color, 0x40000000U);

    table_free(&wm.window);
    table_free(&wm.managed_window);
    pthread_mutex_destroy(&wm.window_animations_lock);
});

static bool inactive_window_opacity_disable_command_succeeds(void)
{
    char request[] = "config\0inactive_window_opacity\0" "1\0";
    FILE *response = tmpfile();
    if (!response) return false;
    handle_message(response, request, sizeof(request));
    rewind(response);
    bool success = fgetc(response) == EOF && !ferror(response);
    fclose(response);
    return success;
}

TEST_FUNC(inactive_window_opacity_disable_reports_and_retries_failed_restore_without_overlay,
{
    TEST_SAVE(g_window_manager.window);
    TEST_SAVE(g_declarative_runtime_state);
    TEST_OVERRIDE(g_window_manager.inactive_window_dim, 0.0f);
    TEST_OVERRIDE(g_window_manager.inactive_window_opacity, 0.5f);
    TEST_OVERRIDE(g_window_manager.dim_opacity_retry_after, 0);
    TEST_OVERRIDE(scripting_addition_opacity_transport, inactive_window_opacity_test_bounded_transport);
    table_init(&g_window_manager.window, 4, hash_wm, compare_wm);
    struct window window = { .id = 2, .opacity_target = 0.8f, .dim_opacity_factor = 0.5f };
    struct window peer = { .id = 3, .opacity_target = 0.8f, .dim_opacity_factor = 0.5f };
    table_add(&g_window_manager.window, &window.id, &window);
    table_add(&g_window_manager.window, &peer.id, &peer);
    inactive_window_opacity_wire.calls = 0;
    inactive_window_opacity_wire.accept = false;

    TEST_CHECK(inactive_window_opacity_disable_command_succeeds(), false);
    TEST_CHECK(g_window_manager.inactive_window_opacity, 1.0f);
    TEST_CHECK(window.dim_opacity_factor, 0.5f);
    TEST_CHECK(inactive_window_opacity_wire.calls, 1U);

    // No new settings transition is needed. A pass after backoff restores both.
    struct event_loop inactive_loop = {0};
    inactive_window_opacity_wire.accept = true;
    g_window_manager.dim_opacity_retry_after = socket_io_monotonic_ns() + NSEC_PER_SEC;
    event_loop_finish_window_dimming(&inactive_loop, &g_window_manager, false, false);
    TEST_CHECK(inactive_window_opacity_wire.calls, 1U);
    g_window_manager.dim_opacity_retry_after = 0;
    struct window_dim_opacity_pass expired = { .deadline = 1 };
    window_manager_set_dim_opacity(&g_window_manager, &window, 0.0f, &expired);
    TEST_CHECK(g_window_manager.dim_opacity_retry_after, WINDOW_DIM_OPACITY_CONTINUE);
    TEST_CHECK(inactive_window_opacity_wire.calls, 1U);
    event_loop_finish_window_dimming(&inactive_loop, &g_window_manager, false, false);
    TEST_CHECK(inactive_window_opacity_wire.calls, 3U);
    TEST_CHECK(window.dim_opacity_factor, 0.0f);
    TEST_CHECK(peer.dim_opacity_factor, 0.0f);
    TEST_CHECK(g_window_manager.dim_opacity_retry_after, 0);
    TEST_CHECK(inactive_window_opacity_wire.alpha, 0.8f);
    TEST_CHECK(inactive_window_opacity_wire.duration, 0.0f);

    // A request sent without an acknowledgement may have changed the window.
    inactive_window_opacity_wire.accept = false;
    TEST_OVERRIDE(inactive_window_opacity_wire.unconfirmed, true);
    struct window_dim_opacity_pass pass = {0};
    window_manager_set_dim_opacity(&g_window_manager, &window, 0.5f, &pass);
    TEST_CHECK(window.dim_opacity_uncertain, true);
    TEST_CHECK(window.dim_opacity_factor, 0.0f);
    TEST_CHECK(inactive_window_opacity_wire.deadline, pass.deadline);
    inactive_window_opacity_wire.accept = true;
    TEST_CHECK(inactive_window_opacity_disable_command_succeeds(), true);
    TEST_CHECK(window.dim_opacity_uncertain, false);
    TEST_CHECK(inactive_window_opacity_wire.alpha, 0.8f);

    // A negative response to one window must not block the peer's restore.
    window.dim_opacity_factor = peer.dim_opacity_factor = 0.5f;
    TEST_OVERRIDE(inactive_window_opacity_wire.reject_once, true);
    unsigned calls = inactive_window_opacity_wire.calls;
    TEST_CHECK(inactive_window_opacity_disable_command_succeeds(), false);
    TEST_CHECK(inactive_window_opacity_wire.calls, calls + 2);
    TEST_CHECK((window.dim_opacity_factor == 0.0f) != (peer.dim_opacity_factor == 0.0f), true);
    TEST_CHECK(inactive_window_opacity_disable_command_succeeds(), true);
    table_free(&g_window_manager.window);
});

static dispatch_semaphore_t inactive_window_opacity_retry_restored;

static enum sa_opacity_result inactive_window_opacity_idle_retry_transport(const uint8_t *bytes, size_t length,
                                                                         uint64_t deadline)
{
    if (inactive_window_opacity_wire.calls) inactive_window_opacity_wire.accept = true;
    enum sa_opacity_result status = inactive_window_opacity_test_bounded_transport(bytes, length, deadline);
    if (status == SA_OPACITY_ACKNOWLEDGED) dispatch_semaphore_signal(inactive_window_opacity_retry_restored);
    return status;
}

static bool inactive_window_opacity_disable_on_event_loop(void *context)
{
    (void) context;
    return inactive_window_opacity_disable_command_succeeds();
}

TEST_FUNC(inactive_window_opacity_retries_restore_when_event_loop_is_idle,
{
    TEST_SAVE(g_window_manager.window);
    TEST_SAVE(g_declarative_runtime_state);
    TEST_OVERRIDE(g_window_manager.inactive_window_dim, 0.0f);
    TEST_OVERRIDE(g_window_manager.inactive_window_opacity, 0.5f);
    TEST_OVERRIDE(g_window_manager.dim_opacity_retry_after, 0);
    TEST_OVERRIDE(scripting_addition_opacity_transport, inactive_window_opacity_idle_retry_transport);
    table_init(&g_window_manager.window, 4, hash_wm, compare_wm);
    struct window window = { .id = 2, .opacity_target = 0.8f, .dim_opacity_factor = 0.5f };
    table_add(&g_window_manager.window, &window.id, &window);
    inactive_window_opacity_wire.calls = 0;
    inactive_window_opacity_wire.accept = false;
    inactive_window_opacity_retry_restored = dispatch_semaphore_create(0);

    bool started = event_loop_begin(&g_event_loop);
    TEST_CHECK(started, true);
    if (started) {
        TEST_CHECK(event_loop_perform_sync(&g_event_loop, inactive_window_opacity_disable_on_event_loop, NULL), false);
        TEST_CHECK(dispatch_semaphore_wait(inactive_window_opacity_retry_restored,
                                           dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC)), 0L);
        event_loop_end(&g_event_loop);
        TEST_CHECK(inactive_window_opacity_wire.calls, 2U);
        TEST_CHECK(window.dim_opacity_factor, 0.0f);
        TEST_CHECK(inactive_window_opacity_wire.alpha, 0.8f);
    }
    dispatch_release(inactive_window_opacity_retry_restored);
    table_free(&g_window_manager.window);
});

TEST_FUNC(active_window_highlight_fast_path_reuses_space_visibility_until_topology_event,
{
    bool initialized_window = false;
    if (!g_window_manager.window.buckets) {
        table_init(&g_window_manager.window, 8, hash_wm, compare_wm);
        initialized_window = true;
    }
    bool initialized_animations = false;
    if (!g_window_manager.window_animations_table.buckets) {
        table_init(&g_window_manager.window_animations_table, 8, hash_wm, compare_wm);
        initialized_animations = true;
    }
    struct window_manager saved = g_window_manager;
    TEST_SAVE(window_manager_test_highlight_space_is_visible);
    TEST_SAVE(window_manager_test_active_window_highlight_refresh_observer);
    TEST_SAVE(window_manager_test_active_window_highlight_hide_observer);
    window_manager_test_active_window_highlight_refresh_observer = NULL;
    window_manager_test_active_window_highlight_hide_observer = active_window_highlight_test_hide_observer;
    window_manager_test_highlight_space_is_visible = active_window_highlight_test_space_visible;

    struct application application = {0};
    struct window window = { .id = 42, .application = &application, .is_root = true };
    window_set_rule_flag(&window, WINDOW_RULE_MANAGED);
    table_add(&g_window_manager.window, &window.id, &window);

    float width = 4.0f;
    float radius = 9.0f;
    CGRect target = CGRectMake(10.0, 20.0, 300.0, 200.0);
    struct active_window_highlight_geometry geometry = active_window_highlight_geometry_make(target, width, radius);
    g_window_manager.enable_active_window_highlight = true;
    g_window_manager.focused_window_id = window.id;
    g_window_manager.active_window_highlight_color.p = 0xff9ccfd8U;
    g_window_manager.active_window_highlight_width = width;
    g_window_manager.active_window_highlight_radius = radius;
    g_window_manager.active_window_highlight = (struct active_window_highlight) {
        .id = 7, .context = (CGContextRef) (uintptr_t) 1, .frame = geometry.frame, .target_wid = window.id,
        .color = 0xff9ccfd8U, .sid = 5, .width = width, .radius = radius, .ordered = true,
        .space_visible_cached = true
    };

    // Cached visibility: no Space query on repeated frame updates.
    active_window_highlight_space_visible_calls = 0;
    active_window_highlight_hide_calls = 0;
    for (int i = 0; i < 4; ++i) {
        window_manager_refresh_active_window_highlight_for_frame(&g_window_manager, window.id, target);
    }
    TEST_CHECK(active_window_highlight_space_visible_calls, 0);
    TEST_CHECK(active_window_highlight_hide_calls, 0);

    // Frame-only events keep the cache; any other event drops it.
    TEST_CHECK(event_loop_event_preserves_space_topology(WINDOW_MOVED), true);
    TEST_CHECK(event_loop_event_preserves_space_topology(WINDOW_RESIZED), true);
    TEST_CHECK(event_loop_event_preserves_space_topology(SPACE_CHANGED), false);
    TEST_CHECK(event_loop_event_preserves_space_topology(DISPLAY_CHANGED), false);
    TEST_CHECK(event_loop_event_preserves_space_topology(WINDOW_FOCUSED), false);
    TEST_CHECK(event_loop_event_preserves_space_topology(DAEMON_MESSAGE), false);
    TEST_CHECK(event_loop_event_preserves_space_topology(MOUSE_UP), false);
    TEST_CHECK(event_loop_event_preserves_space_topology(DIRECT_SPACE_SWIPE), false);
    window_manager_invalidate_active_window_highlight_space(&g_window_manager);
    TEST_CHECK(g_window_manager.active_window_highlight.space_visible_cached, false);

    // Without the cache the fast path queries once per update.
    active_window_highlight_space_visible_result = true;
    window_manager_refresh_active_window_highlight_for_frame(&g_window_manager, window.id, target);
    TEST_CHECK(active_window_highlight_space_visible_calls, 1);
    TEST_CHECK(active_window_highlight_hide_calls, 0);

    // Sticky highlights never query.
    g_window_manager.active_window_highlight.sticky = true;
    window_manager_refresh_active_window_highlight_for_frame(&g_window_manager, window.id, target);
    TEST_CHECK(active_window_highlight_space_visible_calls, 1);

    table_remove(&g_window_manager.window, &window.id);
    struct table window_table = g_window_manager.window;
    struct table animations_table = g_window_manager.window_animations_table;
    g_window_manager = saved;
    g_window_manager.window = window_table;
    g_window_manager.window_animations_table = animations_table;
    if (initialized_window) { table_free(&g_window_manager.window); memset(&g_window_manager.window, 0, sizeof(g_window_manager.window)); }
    if (initialized_animations) { table_free(&g_window_manager.window_animations_table); memset(&g_window_manager.window_animations_table, 0, sizeof(g_window_manager.window_animations_table)); }
});

TEST_FUNC(managed_space_visibility_resolves_from_topology_or_reports_unknown,
{
    NSArray *topology = @[
        @{ @"Display Identifier": @"one", @"Current Space": @{ @"id64": @2 },
           @"Spaces": @[ @{ @"id64": @1 }, @{ @"id64": @2 } ] },
        @{ @"Display Identifier": @"two", @"Current Space": @{ @"id64": @9 },
           @"Spaces": @[ @{ @"id64": @9 } ] },
        @{ @"Display Identifier": @"three", @"Spaces": @[ @{ @"id64": @11 } ] }
    ];
    bool visible = true;
    TEST_CHECK(managed_space_is_visible((CFArrayRef) topology, 1, &visible), true);
    TEST_CHECK(visible, false);
    TEST_CHECK(managed_space_is_visible((CFArrayRef) topology, 2, &visible), true);
    TEST_CHECK(visible, true);
    TEST_CHECK(managed_space_is_visible((CFArrayRef) topology, 9, &visible), true);
    TEST_CHECK(visible, true);
    TEST_CHECK(managed_space_is_visible((CFArrayRef) topology, 11, &visible), false);
    TEST_CHECK(managed_space_is_visible((CFArrayRef) topology, 77, &visible), false);
    TEST_CHECK(managed_space_is_visible((CFArrayRef) topology, 0, &visible), false);
    TEST_CHECK(managed_space_is_visible(NULL, 2, &visible), false);
    TEST_CHECK(managed_space_is_visible((CFTypeRef) CFSTR("bad"), 2, &visible), false);
});
