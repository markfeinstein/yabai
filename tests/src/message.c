static struct token message_test_token(char *text)
{
    return (struct token) { .text = text, .length = (int) strlen(text) };
}

static uint64_t message_test_layout_history_active(void)
{
    return 987654;
}

static bool message_test_layout_history_response(char *wire, const char *expected)
{
    FILE *response = tmpfile();
    if (!response) return false;
    handle_domain_space(response, message_test_token("space"), wire);
    rewind(response);
    char output[512] = {0};
    fread(output, 1, sizeof(output) - 1, response);
    fclose(response);
    return expected ? strstr(output, expected) != NULL : output[0] == '\0';
}

TEST_FUNC(message_layout_history_commands_report_empty_history,
{
    TEST_OVERRIDE(message_space_active, message_test_layout_history_active);
    char undo[] = "--undo\0";
    char redo[] = "--redo\0";
    TEST_CHECK(message_test_layout_history_response(undo, "no layout history to undo"), true);
    TEST_CHECK(message_test_layout_history_response(redo, "no layout history to redo"), true);
});

struct message_test_layout
{
    struct table saved_views, saved_windows, saved_managed;
    struct view_test_platform_ops saved_platform;
    struct view view;
    struct application application;
    struct window windows[3];
    struct area area;
    unsigned updates, flushes;
    bool owns_tables;
};

static void message_test_layout_update(struct view *view, void *context)
{
    struct message_test_layout *test = context;
    ++test->updates;
    view->root->area = test->area;
    if (view_layout_is_tracks(view->layout)) view_update_tracks(view);
    else window_node_update(view, view->root);
}

static void message_test_layout_flush(struct window_node *root, void *context)
{
    (void) root;
    struct message_test_layout *test = context;
    ++test->flushes;
}

static bool message_test_layout_visible(uint64_t sid, void *context)
{
    struct message_test_layout *test = context;
    return sid == test->view.sid;
}

static bool message_test_layout_feedback(struct window_node *node, void *context)
{
    (void) node; (void) context;
    return true;
}

static void message_test_layout_destroy(struct message_test_layout *test)
{
    if (!test->owns_tables) return;
    layout_history_clear_space(test->view.sid);
    for (unsigned i = 0; i < LAYOUT_HISTORY_SNAPSHOT_LIMIT; ++i) {
        legacy_allocation_free(layout_history_snapshots[i].image);
        layout_history_snapshots[i] = (struct layout_history_snapshot) {0};
    }
    layout_history_release_tree(test->view.root);
    table_free(&g_space_manager.view);
    table_free(&g_window_manager.window);
    table_free(&g_window_manager.managed_window);
    g_space_manager.view = test->saved_views;
    g_window_manager.window = test->saved_windows;
    g_window_manager.managed_window = test->saved_managed;
    view_test_set_platform_ops(&test->saved_platform);
}

static bool message_test_layout_init(struct message_test_layout *test)
{
    test->view = (struct view) {
        .sid = message_test_layout_history_active(), .layout = VIEW_BSP,
        .uuid = CFSTR("F1004321-4321-1234-ABCD-000000000000"),
        .split_ratio = 0.31f, .window_gap = 8, .flags = VIEW_ENABLE_GAP,
    };
    test->saved_views = g_space_manager.view;
    test->saved_windows = g_window_manager.window;
    test->saved_managed = g_window_manager.managed_window;
    test->saved_platform = view_test_platform_ops;
    test->owns_tables = true;
    g_space_manager.view = (struct table) {0};
    g_window_manager.window = (struct table) {0};
    g_window_manager.managed_window = (struct table) {0};
    if (!table_try_init(&g_space_manager.view, 8, hash_view, compare_view) ||
        !table_try_init(&g_window_manager.window, 8, hash_wm, compare_wm) ||
        !table_try_init(&g_window_manager.managed_window, 8, hash_wm, compare_wm) ||
        !table_try_add(&g_space_manager.view, &test->view.sid, &test->view)) return false;

    test->area = (struct area) {.w = 800.0f, .h = 500.0f};
    view_test_set_platform_ops(&(struct view_test_platform_ops) {
        .update_windows = message_test_layout_update,
        .flush_windows = message_test_layout_flush,
        .space_is_visible = message_test_layout_visible,
        .feedback_show_observer = message_test_layout_feedback,
        .feedback_destroy_observer = message_test_layout_feedback,
        .context = test,
    });
    test->application = (struct application) {.pid = 12345, .psn = {.lowLongOfPSN = 555}};
    for (unsigned i = 0; i < array_count(test->windows); ++i) {
        struct window *window = &test->windows[i];
        window->application = &test->application;
        window->id = 12300 + i;
        window->id_ptr = &window->id;
        if (!window_manager_add_window(&g_window_manager, window) ||
            !table_try_add(&g_window_manager.managed_window, &window->id, &test->view)) return false;
    }
    struct window_node *root = test->view.root = legacy_allocation_calloc(1, sizeof(*root));
    if (!root) return false;
    root->left = legacy_allocation_calloc(1, sizeof(*root->left));
    root->right = legacy_allocation_calloc(1, sizeof(*root->right));
    if (!root->left || !root->right) return false;
    root->split = SPLIT_Y;
    root->ratio = test->view.split_ratio;
    *root->left = (struct window_node) {
        .parent = root, .window_count = 2,
        .window_list = {test->windows[0].id, test->windows[1].id},
        .window_order = {test->windows[1].id, test->windows[0].id},
    };
    *root->right = (struct window_node) {
        .parent = root, .window_count = 1,
        .window_list = {test->windows[2].id}, .window_order = {test->windows[2].id},
    };
    view_update(&test->view);
    return true;
}

static uint32_t message_test_pan_display_count;
static uint32_t message_test_pan_raised;
static unsigned message_test_pan_flushes;

static CGError message_test_pan_displays(uint32_t capacity, CGDirectDisplayID *displays, uint32_t *count)
{
    (void) capacity; (void) displays;
    *count = message_test_pan_display_count;
    return kCGErrorSuccess;
}

static void message_test_pan_focus(ProcessSerialNumber *psn, uint32_t wid, AXUIElementRef ref)
{
    (void) psn; (void) ref;
    message_test_pan_raised = wid;
}

static void message_test_pan_count_flush(struct window_node *node, void *ctx)
{
    (void) node; (void) ctx;
    ++message_test_pan_flushes;
}

TEST_FUNC(message_scroll_snap_previews_cancels_and_focuses_on_release,
{
    struct message_test_layout test = {0};
    bool ready = message_test_layout_init(&test);
    TEST_CHECK(ready, true);
    if (!ready) {
        message_test_layout_destroy(&test);
        return false;
    }
    TEST_OVERRIDE(strip_wheel_mode, STRIP_WHEEL_OFF);
    TEST_OVERRIDE(strip_pan_focus_window, message_test_pan_focus);
    TEST_OVERRIDE(g_window_manager.focused_window_id, test.windows[0].id);
    TEST_OVERRIDE(g_space_manager.current_space_id, test.view.sid);
    TEST_OVERRIDE(g_mouse_state.window, NULL);
    TEST_OVERRIDE(g_mouse_state.native_resize.window_id, 0U);
    TEST_OVERRIDE(message_test_pan_display_count, 1U);
    TEST_OVERRIDE(message_test_pan_raised, 0U);
    display_manager_test_set_active_display_list_fn(message_test_pan_displays);

    char snap[] = "--scroll\0wheel\0snap\0";
    char invalid[] = "--scroll\0wheel\0invalid\0";
    char step[] = "--scroll\0wheel\0on\0";
    char off[] = "--scroll\0wheel\0off\0";
    TEST_CHECK(message_test_layout_history_response(snap, NULL), true);
    TEST_CHECK(strip_wheel_mode, STRIP_WHEEL_SNAP);
    TEST_CHECK(message_test_layout_history_response(invalid, "wheel on|snap|off"), true);
    TEST_CHECK(strip_wheel_mode, STRIP_WHEEL_SNAP);

    struct window_node *root = test.view.root;
    layout_history_release_tree(root->left);
    layout_history_release_tree(root->right);
    *root = (struct window_node) { .window_count = 3,
        .window_list = {test.windows[0].id, test.windows[1].id, test.windows[2].id},
        .window_order = {test.windows[0].id, test.windows[1].id, test.windows[2].id},
    };
    test.view.layout = VIEW_SCROLLING;
    test.view.strip.default_width = 50;
    test.view.strip.mode = STRIP_REVEAL;
    view_update(&test.view);
    TEST_CHECK(root->window_area[1].x, 400.0f);

    message_test_pan_display_count = 2;
    EVENT_HANDLER_STRIP_PAN((void *) (intptr_t) -250, kCGScrollPhaseBegan);
    TEST_CHECK(test.view.strip_panning, false);
    message_test_pan_display_count = 1;
    EVENT_HANDLER_STRIP_PAN((void *) (intptr_t) -250, kCGScrollPhaseBegan);
    TEST_CHECK(test.view.strip_panning, true);
    TEST_CHECK(root->window_area[1].x, 158.0f);
    TEST_CHECK(test.view.strip_offset, 0.0);
    TEST_CHECK(message_test_pan_raised, 0U);
    EVENT_HANDLER_STRIP_PAN(NULL, kCGScrollPhaseCancelled);
    TEST_CHECK(test.view.strip_panning, false);
    TEST_CHECK(root->window_area[1].x, 400.0f);
    TEST_CHECK(message_test_pan_raised, 0U);

    EVENT_HANDLER_STRIP_PAN(NULL, kCGScrollPhaseBegan);
    EVENT_HANDLER_STRIP_PAN((void *) (intptr_t) -250, kCGScrollPhaseChanged);
    TEST_CHECK(message_test_pan_raised, 0U);
    EVENT_HANDLER_STRIP_PAN(NULL, kCGScrollPhaseEnded);
    TEST_CHECK(message_test_pan_raised, test.windows[1].id);
    TEST_CHECK(test.view.strip_offset, 0.0);
    g_window_manager.focused_window_id = test.windows[1].id;
    strip_pan_focus_changed(&test.view, test.windows[1].id);
    view_update(&test.view);
    TEST_CHECK(test.view.strip_offset, 250.0);
    TEST_CHECK(test.view.strip_panning, false);

    // Panning to either end in reveal mode must stay clamped to [0, total - span].
    g_window_manager.focused_window_id = test.windows[0].id;
    test.view.strip_offset = 0.0;
    view_update(&test.view);
    EVENT_HANDLER_STRIP_PAN((void *) (intptr_t) -9999, kCGScrollPhaseBegan);
    EVENT_HANDLER_STRIP_PAN(NULL, kCGScrollPhaseEnded);
    TEST_CHECK(message_test_pan_raised, test.windows[2].id);
    g_window_manager.focused_window_id = test.windows[2].id;
    strip_pan_focus_changed(&test.view, test.windows[2].id);
    view_update(&test.view);
    TEST_CHECK(test.view.strip_offset, 416.0);
    TEST_CHECK(root->window_area[1].x, 0.0f);
    TEST_CHECK(root->window_area[2].x, 400.0f);

    g_window_manager.focused_window_id = test.windows[1].id;
    test.view.strip_offset = 0.0;
    view_update(&test.view);
    EVENT_HANDLER_STRIP_PAN((void *) (intptr_t) 9999, kCGScrollPhaseBegan);
    EVENT_HANDLER_STRIP_PAN(NULL, kCGScrollPhaseEnded);
    TEST_CHECK(message_test_pan_raised, test.windows[0].id);
    g_window_manager.focused_window_id = test.windows[0].id;
    strip_pan_focus_changed(&test.view, test.windows[0].id);
    view_update(&test.view);
    TEST_CHECK(test.view.strip_offset, 0.0);
    TEST_CHECK(root->window_area[0].x, 0.0f);
    TEST_CHECK(root->window_area[1].x, 400.0f);

    // Connecting a second display mid-pan cancels and restores canonical frames.
    EVENT_HANDLER_STRIP_PAN((void *) (intptr_t) -250, kCGScrollPhaseBegan);
    TEST_CHECK(test.view.strip_panning, true);
    message_test_pan_display_count = 2;
    EVENT_HANDLER_STRIP_PAN((void *) (intptr_t) -10, kCGScrollPhaseChanged);
    TEST_CHECK(test.view.strip_panning, false);
    TEST_CHECK(root->window_area[1].x, 400.0f);
    message_test_pan_display_count = 1;

    // A committed pan awaiting async focus must not snap back on MOUSE_DOWN or a chained swipe.
    g_window_manager.focused_window_id = test.windows[0].id;
    test.view.strip_offset = 0.0;
    view_update(&test.view);
    message_test_pan_raised = 0;
    EVENT_HANDLER_STRIP_PAN((void *) (intptr_t) -250, kCGScrollPhaseBegan);
    EVENT_HANDLER_STRIP_PAN(NULL, kCGScrollPhaseEnded);
    TEST_CHECK(message_test_pan_raised, test.windows[1].id);
    TEST_CHECK(test.view.strip_panning, true);
    TEST_CHECK(root->window_area[1].x, 158.0f);
    // Clicking the snapped window before AXFocusedWindowChanged arrives must keep its frames.
    CGEventRef click = CGEventCreateMouseEvent(NULL, kCGEventLeftMouseDown, CGPointMake(10, 10), kCGMouseButtonLeft);
    TEST_CHECK(click != NULL, true);
    if (click) event_loop_dispatch_event((struct event) { .type = MOUSE_DOWN, .context = click, .param1 = MOUSE_MODE_NONE });
    TEST_CHECK(test.view.strip_panning, true);
    TEST_CHECK(root->window_area[1].x, 158.0f);
    // Starting a second swipe before focus arrives chains from target without mutating committed view state.
    EVENT_HANDLER_STRIP_PAN((void *) (intptr_t) -250, kCGScrollPhaseBegan);
    TEST_CHECK(test.view.strip_panning, true);
    TEST_CHECK(test.view.strip_offset, 0.0);
    TEST_CHECK(strip_pan.base_offset, 250.0);
    // Late focus notification for the chained origin keeps the second pan alive.
    g_window_manager.focused_window_id = test.windows[1].id;
    TEST_CHECK(strip_pan_focus_changed(&test.view, test.windows[1].id), STRIP_PAN_FOCUS_KEEP_PAN);
    TEST_CHECK(test.view.strip_panning, true);
    EVENT_HANDLER_STRIP_PAN(NULL, kCGScrollPhaseEnded);
    TEST_CHECK(message_test_pan_raised, test.windows[2].id);
    g_window_manager.focused_window_id = test.windows[2].id;
    TEST_CHECK(strip_pan_focus_changed(&test.view, test.windows[2].id), STRIP_PAN_FOCUS_COMMIT_DIRECT);
    view_update(&test.view);
    TEST_CHECK(test.view.strip_offset, 416.0);
    TEST_CHECK(test.view.strip_panning, false);

    // Rapid reverse flick (W0 -> W1, then W1 -> W0 before W1 focus arrives) commits immediately without hanging.
    g_window_manager.focused_window_id = test.windows[0].id;
    test.view.strip_offset = 0.0;
    view_update(&test.view);
    message_test_pan_raised = 0;
    EVENT_HANDLER_STRIP_PAN((void *) (intptr_t) -250, kCGScrollPhaseBegan);
    EVENT_HANDLER_STRIP_PAN(NULL, kCGScrollPhaseEnded);
    TEST_CHECK(message_test_pan_raised, test.windows[1].id);
    EVENT_HANDLER_STRIP_PAN((void *) (intptr_t) 250, kCGScrollPhaseBegan);
    EVENT_HANDLER_STRIP_PAN(NULL, kCGScrollPhaseEnded);
    TEST_CHECK(message_test_pan_raised, test.windows[0].id);
    TEST_CHECK(test.view.strip_panning, false);
    TEST_CHECK(strip_pan.sid, 0ULL);
    TEST_CHECK(test.view.strip_offset, 0.0);

    // Cancelled chained swipe restores the uncommitted pre-gesture viewport instead of mutating strip_offset.
    test.view.strip.mode = STRIP_OVERFLOW;
    g_window_manager.focused_window_id = test.windows[0].id;
    test.view.strip_offset = 0.0;
    view_update(&test.view);
    EVENT_HANDLER_STRIP_PAN((void *) (intptr_t) -250, kCGScrollPhaseBegan);
    EVENT_HANDLER_STRIP_PAN(NULL, kCGScrollPhaseEnded);
    EVENT_HANDLER_STRIP_PAN((void *) (intptr_t) -20, kCGScrollPhaseBegan);
    EVENT_HANDLER_STRIP_PAN(NULL, kCGScrollPhaseCancelled);
    TEST_CHECK(test.view.strip_panning, false);
    TEST_CHECK(test.view.strip_offset, 0.0);
    TEST_CHECK(test.view.strip_focus, test.windows[0].id);
    test.view.strip.mode = STRIP_REVEAL;

    // 3-hop chain (W0 -> W1 -> W2) keeps Swipe 3 alive when delayed W1 focus arrives,
    // and same-column release while origin_pending_focus snaps back to base_offset without drift.
    g_window_manager.focused_window_id = test.windows[0].id;
    test.view.strip_offset = 0.0;
    view_update(&test.view);
    EVENT_HANDLER_STRIP_PAN((void *) (intptr_t) -250, kCGScrollPhaseBegan);
    EVENT_HANDLER_STRIP_PAN(NULL, kCGScrollPhaseEnded);
    EVENT_HANDLER_STRIP_PAN((void *) (intptr_t) -250, kCGScrollPhaseBegan);
    EVENT_HANDLER_STRIP_PAN(NULL, kCGScrollPhaseEnded);
    EVENT_HANDLER_STRIP_PAN((void *) (intptr_t) 20, kCGScrollPhaseBegan);
    TEST_CHECK(strip_pan_focus_changed(&test.view, test.windows[1].id), STRIP_PAN_FOCUS_KEEP_PAN);
    TEST_CHECK(test.view.strip_panning, true);
    double expected_base = strip_pan.base_offset;
    EVENT_HANDLER_STRIP_PAN(NULL, kCGScrollPhaseEnded);
    TEST_CHECK(strip_pan.snap_offset, expected_base);
    strip_pan_cancel(false);

    // Trailing WINDOW_MOVED/RESIZED frame correction must not arm while strip_panning is active,
    // and MOUSE_MOVED must not trigger FFM while strip_pan is active.
    g_window_manager.focused_window_id = test.windows[0].id;
    test.view.strip_offset = 0.0;
    view_update(&test.view);
    EVENT_HANDLER_STRIP_PAN((void *) (intptr_t) -120, kCGScrollPhaseBegan);
    TEST_CHECK(test.view.strip_panning, true);
    managed_window_correction_update(&test.windows[0], &test.view, root, true, false);
    TEST_CHECK(test.windows[0].frame_correction_pending, false);
    TEST_CHECK(strip_pan_is_active(), true);
    struct focus_follows_mouse_state saved_ffm = g_window_manager.ffm_state;
    focus_follows_mouse_set_mode(&g_window_manager.ffm_state, FFM_AUTOFOCUS);
    g_mouse_state.ffm_window_id = 0;
    CGEventRef move_ev = CGEventCreateMouseEvent(NULL, kCGEventMouseMoved, CGPointMake(10, 10), kCGMouseButtonLeft);
    if (move_ev) {
        EVENT_HANDLER_MOUSE_MOVED((void *) CFRetain(move_ev), 0);
        CFRelease(move_ev);
    }
    TEST_CHECK(g_mouse_state.ffm_window_id, 0U);
    TEST_CHECK(test.view.strip_panning, true);
    g_window_manager.ffm_state = saved_ffm;

    // Switching frontmost app to an app with no tracked window cancels the active pan.
    struct application empty_app = {0};
    event_loop_application_front_commit_focus(&empty_app, 0);
    TEST_CHECK(test.view.strip_panning, false);
    TEST_CHECK(strip_pan.sid, 0ULL);
    g_window_manager.focused_window_id = test.windows[0].id;

    // 0-delta gesture must not emit redundant AX flushes on Ended.
    struct view_test_platform_ops saved_ops = view_test_platform_ops;
    message_test_pan_flushes = 0;
    view_test_platform_ops.flush_windows = message_test_pan_count_flush;
    EVENT_HANDLER_STRIP_PAN(NULL, kCGScrollPhaseBegan);
    EVENT_HANDLER_STRIP_PAN(NULL, kCGScrollPhaseEnded);
    TEST_CHECK(test.view.strip_panning, false);
    TEST_CHECK(message_test_pan_flushes, 0U);

    // DISPLAY_ADDED mid-pan restores and flushes canonical frames on the original display.
    EVENT_HANDLER_STRIP_PAN((void *) (intptr_t) -120, kCGScrollPhaseBegan);
    unsigned flushes_before_display_add = message_test_pan_flushes;
    TEST_CHECK(flushes_before_display_add > 0U, true);
    strip_pan_cancel(strip_pan_can_flush());
    TEST_CHECK(message_test_pan_flushes, flushes_before_display_add + 1U);
    TEST_CHECK(root->window_area[1].x, 400.0f);

    // App Exposé / Show Desktop suppresses flush during MC, then flushes the dirty active view on exit.
    EVENT_HANDLER_STRIP_PAN((void *) (intptr_t) -120, kCGScrollPhaseBegan);
    unsigned flushes_before_expose = message_test_pan_flushes;
    mission_control_begin_session(MISSION_CONTROL_MODE_SHOW_FRONT_WINDOWS, 0, 0, false);
    TEST_CHECK(test.view.strip_panning, false);
    TEST_CHECK(message_test_pan_flushes, flushes_before_expose);
    TEST_CHECK(view_is_dirty(&test.view), true);
    mission_control_finish_exit(g_mission_control_session.generation);
    TEST_CHECK(message_test_pan_flushes, flushes_before_expose + 1U);
    TEST_CHECK(view_is_dirty(&test.view), false);

    // event_loop_abort_native_resize (used by Golden Gate mission_control_begin_session) cancels strip_pan.
    EVENT_HANDLER_STRIP_PAN((void *) (intptr_t) -120, kCGScrollPhaseBegan);
    TEST_CHECK(test.view.strip_panning, true);
    event_loop_abort_native_resize(true);
    TEST_CHECK(test.view.strip_panning, false);

    // Cancelled pan during a mouse drag and Mission Control entry must not flush AX frames.
    g_window_manager.focused_window_id = test.windows[0].id;
    test.view.strip_offset = 0.0;
    view_update(&test.view);
    message_test_pan_flushes = 0;
    view_test_platform_ops.flush_windows = message_test_pan_count_flush;
    EVENT_HANDLER_STRIP_PAN((void *) (intptr_t) -9999, kCGScrollPhaseBegan);
    unsigned flushes_after_clamp = message_test_pan_flushes;
    TEST_CHECK(flushes_after_clamp, 1U);
    // Further deltas while clamped at the edge must not emit redundant flushes.
    strip_pan.last_frame = 0;
    EVENT_HANDLER_STRIP_PAN((void *) (intptr_t) -50, kCGScrollPhaseChanged);
    TEST_CHECK(message_test_pan_flushes, flushes_after_clamp);
    g_mouse_state.window = &test.windows[0];
    EVENT_HANDLER_STRIP_PAN(NULL, kCGScrollPhaseCancelled);
    TEST_CHECK(test.view.strip_panning, false);
    TEST_CHECK(message_test_pan_flushes, flushes_after_clamp);
    g_mouse_state.window = NULL;

    EVENT_HANDLER_STRIP_PAN((void *) (intptr_t) -120, kCGScrollPhaseBegan);
    TEST_CHECK(test.view.strip_panning, true);
    unsigned flushes_before_mc = message_test_pan_flushes;
    event_loop_dispatch_event((struct event) { .type = MISSION_CONTROL_ENTER });
    TEST_CHECK(test.view.strip_panning, false);
    TEST_CHECK(message_test_pan_flushes, flushes_before_mc);
    mission_control_finish_exit(g_mission_control_session.generation);
    view_test_platform_ops = saved_ops;

    // STRIP_OVERFLOW preserves a centered end column across a cancelled snap pan.
    test.view.strip.mode = STRIP_OVERFLOW;
    g_window_manager.focused_window_id = test.windows[0].id;
    test.view.strip_offset = 0.0;
    view_update(&test.view);
    g_window_manager.focused_window_id = test.windows[2].id;
    view_update(&test.view);
    double centered_offset = test.view.strip_offset;
    TEST_CHECK(centered_offset > 416.0, true);
    EVENT_HANDLER_STRIP_PAN((void *) (intptr_t) 40, kCGScrollPhaseBegan);
    EVENT_HANDLER_STRIP_PAN(NULL, kCGScrollPhaseCancelled);
    TEST_CHECK(test.view.strip_offset, centered_offset);
    test.view.strip.mode = STRIP_REVEAL;

    char query_wheel[] = "--scroll\0wheel\0";
    EVENT_HANDLER_STRIP_PAN((void *) (intptr_t) -80, kCGScrollPhaseBegan);
    TEST_CHECK(test.view.strip_panning, true);
    TEST_CHECK(message_test_layout_history_response(query_wheel, "snap"), true);
    TEST_CHECK(message_test_layout_history_response(step, NULL), true);
    TEST_CHECK(test.view.strip_panning, false);
    TEST_CHECK(strip_wheel_mode, STRIP_WHEEL_STEP);
    TEST_CHECK(message_test_layout_history_response(query_wheel, "on"), true);
    TEST_CHECK(message_test_layout_history_response(off, NULL), true);
    TEST_CHECK(strip_wheel_mode, STRIP_WHEEL_OFF);
    TEST_CHECK(message_test_layout_history_response(query_wheel, "off"), true);

    strip_pan_cancel(false);
    display_manager_test_set_active_display_list_fn(NULL);
    message_test_layout_destroy(&test);
});

static enum layout_history_result message_test_layout_live_space(uint64_t sid, const char *uuid)
{
    return sid && uuid[0] ? LAYOUT_HISTORY_OK : LAYOUT_HISTORY_UNAVAILABLE;
}

static enum layout_history_result message_test_layout_live_window(uint64_t sid, const struct layout_history_window *identity)
{
    return sid && identity->wid && identity->pid > 0 ? LAYOUT_HISTORY_OK : LAYOUT_HISTORY_UNAVAILABLE;
}

static enum layout_history_result message_test_layout_unavailable(uint64_t sid, const char *uuid)
{
    (void) sid; (void) uuid;
    return LAYOUT_HISTORY_UNAVAILABLE;
}

static void message_test_layout_animate(struct window_capture *captures, int count)
{
    (void) captures; (void) count;
}

static uint64_t message_test_layout_window_space(uint32_t wid)
{
    return wid ? message_test_layout_history_active() : 0;
}

static bool message_test_layout_is_user(uint64_t sid)
{
    return sid == message_test_layout_history_active();
}

/* The existing layout transaction has its own coverage. Use a deterministic
 * replacement here to exercise the actual runtime ownership writer and parser. */
static bool message_test_layout_set_stack(void *manager, void *target, int layout)
{
    struct view *view = target;
    if (manager != &g_space_manager || layout != VIEW_STACK || view->layout != VIEW_BSP) return false;
    struct window_node *root = legacy_allocation_calloc(1, sizeof(*root));
    if (!root) return false;
    root->window_count = 3;
    root->window_list[0] = view->root->left->window_list[0];
    root->window_list[1] = view->root->left->window_list[1];
    root->window_list[2] = view->root->right->window_list[0];
    memcpy(root->window_order, root->window_list, sizeof(root->window_order));
    layout_history_release_tree(view->root);
    view->root = root;
    view->layout = VIEW_STACK;
    return true;
}

static CFStringRef message_test_layout_parent(int cid, uint64_t sid)
{
    return CFRetain(CFSTR("00000000-0000-0000-0000-000000000007"));
}

#define MESSAGE_TEST_LAYOUT_FIXTURE \
    TEST_OVERRIDE(test_space_platform.copy_space_display, message_test_layout_parent); \
    struct message_test_layout fixture __attribute__((cleanup(message_test_layout_destroy))) = {0}; \
    bool initialized = message_test_layout_init(&fixture); \
    TEST_CHECK(initialized, true); \
    if (!initialized) return false; \
    TEST_OVERRIDE(message_space_active, message_test_layout_history_active); \
    TEST_OVERRIDE(layout_history_live_space, message_test_layout_live_space); \
    TEST_OVERRIDE(layout_history_live_window, message_test_layout_live_window); \
    TEST_OVERRIDE(window_manager_test_animate_observer, message_test_layout_animate); \
    TEST_OVERRIDE(window_test_space_for_id, message_test_layout_window_space); \
    TEST_OVERRIDE(g_window_manager.focused_window_id, 0);

static NSDictionary *message_test_template_preview(char *wire)
{
    FILE *response = tmpfile();
    if (!response) return nil;
    handle_domain_space(response, message_test_token("space"), wire);
    long length = ftell(response);
    if (length <= 0) { fclose(response); return nil; }
    rewind(response);
    NSMutableData *data = [NSMutableData dataWithLength:(NSUInteger)length];
    bool ok = fread(data.mutableBytes, 1, data.length, response) == data.length;
    fclose(response);
    return ok ? [NSJSONSerialization JSONObjectWithData:data options:0 error:NULL] : nil;
}

#define MESSAGE_TEST_TEMPLATE_FIXTURE \
    MESSAGE_TEST_LAYOUT_FIXTURE; \
    char directory[] = "/tmp/yabai-template.XXXXXX"; \
    if (!mkdtemp(directory)) return false; \
    TEST_OVERRIDE(layout_template_directory, @(directory)); \
    NSString *path = [@(directory) stringByAppendingPathComponent:@"desk.json"]; \
    strcpy(fixture.windows[0].mark, "editor"); \
    strcpy(fixture.windows[1].mark, "shell"); \
    strcpy(fixture.windows[2].mark, "web"); \
    char save[] = "--save-template\0desk\0"; \
    TEST_CHECK(message_test_layout_history_response(save, NULL), true);

TEST_FUNC(message_workspace_template,
{
    MESSAGE_TEST_TEMPLATE_FIXTURE;
    char preview[] = "--preview-template\0desk\0";
    char apply[] = "--apply-template\0desk\0";
    strcpy(fixture.windows[0].mark, "web");
    TEST_CHECK(message_test_layout_history_response(apply, "unmatched"), true);
    TEST_CHECK(fixture.flushes, 0);
    strcpy(fixture.windows[2].mark, "editor");
    TEST_CHECK([message_test_template_preview(preview)[@"windows"] isEqual:(@[@12302, @12301, @12300])], true);
    TEST_CHECK(fixture.flushes, 0);
    TEST_CHECK(message_test_layout_history_response(apply, NULL), true);
    TEST_CHECK(fixture.view.root->left->window_list[0], 12302U);
    TEST_CHECK(fixture.view.root->left->window_order[0], 12301U);
    layout_history_live_space = message_test_layout_unavailable;
    TEST_CHECK(message_test_layout_history_response(apply, "preflight failed"), true);
    layout_history_live_space = message_test_layout_live_space;
    TEST_CHECK(message_test_layout_history_response(apply, NULL), true);
    char undo[] = "--undo\0";
    TEST_CHECK(message_test_layout_history_response(undo, NULL), true);
    TEST_CHECK(fixture.view.root->left->window_list[0], 12300U);
    [[NSFileManager defaultManager] removeItemAtPath:path error:NULL];
    rmdir(directory);
});

TEST_FUNC(message_workspace_template_diagnostics,
{
    MESSAGE_TEST_TEMPLATE_FIXTURE;
    char preview[] = "--preview-template\0desk\0";
    NSDictionary *report = message_test_template_preview(preview);
    TEST_CHECK([report[@"applicable"] boolValue], true);
    TEST_CHECK([report[@"match"] isEqual:@"strict"], true);
    TEST_CHECK([report[@"windows"] isEqual:(@[@12300, @12301, @12302])], true);
    TEST_CHECK([report[@"slots"][1][@"selector"] isEqual:@"mark"], true);
    TEST_CHECK([report[@"slots"][1][@"window"] isEqual:@12301], true);
    struct window_node empty = {0};
    struct window_node *saved_root = fixture.view.root;
    fixture.view.root = &empty;
    report = message_test_template_preview(preview);
    TEST_CHECK([report[@"applicable"] isEqual:@NO], true);
    TEST_CHECK([report[@"missing"] isEqual:(@[@1, @2, @3])], true);
    TEST_CHECK(message_test_layout_history_response(save, "nonempty"), true);
    fixture.view.root = saved_root;
    strcpy(fixture.windows[0].mark, "web");
    report = message_test_template_preview(preview);
    TEST_CHECK([report[@"applicable"] isEqual:@NO], true);
    TEST_CHECK([report[@"missing"] isEqual:@[@1]], true);
    TEST_CHECK([report[@"ambiguous"] isEqual:@[@3]], true);
    TEST_CHECK([report[@"extra"] isEqual:(@[@12300, @12302])], true);
    TEST_CHECK([report[@"slots"][0][@"window"] isEqual:[NSNull null]], true);
    TEST_CHECK([report[@"slots"][2][@"status"] isEqual:@"ambiguous"], true);
    TEST_CHECK([report[@"slots"][2][@"candidates"] isEqual:(@[@12300, @12302])], true);
    TEST_CHECK(message_test_layout_history_response(save, "ambiguous"), true);
    TEST_CHECK(fixture.updates, 1U);
    TEST_CHECK(layout_history_find_journal(fixture.view.sid), NULL);
    [[NSFileManager defaultManager] removeItemAtPath:path error:NULL];
    rmdir(directory);
});

TEST_FUNC(message_workspace_template_sid_guard,
{
    MESSAGE_TEST_TEMPLATE_FIXTURE;
    strcpy(fixture.windows[0].mark, "web");
    strcpy(fixture.windows[2].mark, "editor");
    char mismatch[] = "--apply-template\0desk\0--if-sid\0" "987655\0";
    char overflow[] = "--apply-template\0desk\0--if-sid\0" "18446744073710539270\0";
    char zero[] = "--apply-template\0desk\0--if-sid\0" "0\0";
    char sign[] = "--apply-template\0desk\0--if-sid\0+987654\0";
    char absent[] = "--apply-template\0desk\0--if-sid\0";
    char trailing[] = "--apply-template\0desk\0--if-sid\0" "987654\0--if-sid\0" "987654\0";
    char preview[] = "--preview-template\0desk\0--if-sid\0" "987654\0";
    char guarded[] = "--apply-template\0desk\0--if-sid\0" "987654\0";
    TEST_CHECK(message_test_layout_history_response(mismatch, "Space ID mismatch"), true);
    TEST_CHECK(message_test_layout_history_response(overflow, "invalid Space ID"), true);
    TEST_CHECK(message_test_layout_history_response(zero, "invalid Space ID"), true);
    TEST_CHECK(message_test_layout_history_response(sign, "invalid Space ID"), true);
    TEST_CHECK(message_test_layout_history_response(absent, "invalid Space ID"), true);
    TEST_CHECK(message_test_layout_history_response(trailing, "unexpected"), true);
    TEST_CHECK(message_test_layout_history_response(preview, "unexpected"), true);
    TEST_CHECK(fixture.updates, 1U);
    TEST_CHECK([message_test_template_preview(guarded)[@"changed"] isEqual:@YES], true);
    TEST_CHECK([message_test_template_preview(guarded)[@"changed"] isEqual:@NO], true);
    TEST_CHECK(fixture.view.root->left->window_list[0], 12302U);
    [[NSFileManager defaultManager] removeItemAtPath:path error:NULL];
    rmdir(directory);
});

TEST_FUNC(message_workspace_template_recent,
{
    MESSAGE_TEST_TEMPLATE_FIXTURE;
    strcpy(fixture.windows[0].mark, "different");
    TEST_OVERRIDE(g_window_manager.last_window_id, 12300);
    g_window_manager.focused_window_id = 12302;
    char strict[] = "--preview-template\0desk\0--match\0strict\0";
    char preview[] = "--preview-template\0desk\0--match\0recent\0";
    char apply[] = "--apply-template\0desk\0--match\0recent\0--if-sid\0" "987654\0";
    char undo[] = "--undo\0";
    TEST_CHECK([message_test_template_preview(strict)[@"applicable"] isEqual:@NO], true);
    NSDictionary *report = message_test_template_preview(preview);
    TEST_CHECK([report[@"match"] isEqual:@"recent"], true);
    TEST_CHECK([report[@"applicable"] boolValue], true);
    TEST_CHECK([report[@"windows"] isEqual:(@[@12302, @12300, @12301])], true);
    TEST_CHECK([report[@"slots"][2][@"candidates"] isEqual:@[@12301]], true);
    TEST_CHECK(fixture.updates, 1U);
    layout_history_live_space = message_test_layout_unavailable;
    TEST_CHECK(message_test_layout_history_response(apply, "preflight failed"), true);
    TEST_CHECK(layout_history_find_journal(fixture.view.sid), NULL);
    layout_history_live_space = message_test_layout_live_space;
    TEST_CHECK([message_test_template_preview(apply)[@"changed"] isEqual:@YES], true);
    TEST_CHECK(fixture.view.root->left->window_list[0], 12302U);
    TEST_CHECK(fixture.view.root->left->window_order[0], 12300U);
    TEST_CHECK(message_test_layout_history_response(undo, NULL), true);
    TEST_CHECK(fixture.view.root->left->window_list[0], 12300U);
    g_window_manager.focused_window_id = g_window_manager.last_window_id = 0;
    TEST_CHECK([message_test_template_preview(preview)[@"windows"] isEqual:(@[@12301, @12300, @12302])], true);
    [[NSFileManager defaultManager] removeItemAtPath:path error:NULL];
    rmdir(directory);
});

TEST_FUNC(message_workspace_template_nearest,
{
    MESSAGE_TEST_TEMPLATE_FIXTURE;
    /* Two stacked on the left and one on the right become two across the
     * top and one below. The second slot is closer to the right window. */
    NSDictionary *leaf = @{@"slots": @[@{@"mark": @"different"}], @"order": @[@0]};
    NSDictionary *top = @{@"split": @(SPLIT_Y), @"ratio": @0.31, @"left": leaf, @"right": leaf};
    NSDictionary *root = @{@"split": @(SPLIT_X), @"ratio": @0.5, @"left": top, @"right": leaf};
    NSDictionary *document = @{@"version": @1, @"layout": @"bsp", @"titles": @NO, @"root": root};
    TEST_CHECK(template_write(@(directory), path, document), true);
    char preview[] = "--preview-template\0desk\0--match\0nearest\0";
    char apply[] = "--apply-template\0desk\0--match\0nearest\0";
    char undo[] = "--undo\0";
    NSDictionary *report = message_test_template_preview(preview);
    TEST_CHECK([report[@"match"] isEqual:@"nearest"], true);
    TEST_CHECK([report[@"windows"] isEqual:(@[@12300, @12302, @12301])], true);
    TEST_CHECK(message_test_layout_history_response(apply, NULL), true);
    TEST_CHECK(fixture.view.root->right->window_list[0], 12301U);
    TEST_CHECK(message_test_layout_history_response(undo, NULL), true);
    TEST_CHECK(fixture.view.root->right->window_list[0], 12302U);
    /* Even selector-independent matching must validate the saved schema. */
    NSDictionary *invalid = @{@"slots": @[@{@"id": @12300}], @"order": @[@0]};
    TEST_CHECK(template_write(@(directory), path, (@{@"version": @1, @"layout": @"bsp", @"titles": @NO, @"root": invalid})), true);
    TEST_CHECK(message_test_layout_history_response(apply, "invalid template"), true);
    [[NSFileManager defaultManager] removeItemAtPath:path error:NULL];
    rmdir(directory);
});

TEST_FUNC(message_workspace_template_track_order_undo,
{
    MESSAGE_TEST_TEMPLATE_FIXTURE;
    TEST_CHECK(message_test_layout_set_stack(&g_space_manager, &fixture.view, VIEW_STACK), true);
    fixture.view.layout = VIEW_COLUMNS;
    fixture.view.tracks.limit = 2;
    fixture.view.root->area = fixture.area;
    for (int i = 0; i < 3; ++i) fixture.view.root->window_order[i] = 12302 - i;
    NSDictionary *leaf = @{@"slots": @[@{@"mark": @"editor"}], @"order": @[@0]};
    NSDictionary *document = @{@"version": @1, @"layout": @"columns", @"titles": @NO, @"root": leaf};
    TEST_CHECK(template_write(@(directory), path, document), true);
    char apply[] = "--apply-template\0desk\0--partial\0";
    char undo[] = "--undo\0", redo[] = "--redo\0";
    TEST_CHECK(message_test_layout_history_response(apply, NULL), true);
    TEST_CHECK(fixture.view.root->window_order[0], 12300U);
    TEST_CHECK(message_test_layout_history_response(undo, NULL), true);
    TEST_CHECK(fixture.view.root->window_order[0], 12302U);
    TEST_CHECK(message_test_layout_history_response(redo, NULL), true);
    TEST_CHECK(fixture.view.root->window_order[0], 12300U);
    [[NSFileManager defaultManager] removeItemAtPath:path error:NULL];
    rmdir(directory);
});

TEST_FUNC(message_workspace_template_nearest_flat_layouts,
{
    MESSAGE_TEST_TEMPLATE_FIXTURE;
    TEST_CHECK(message_test_layout_set_stack(&g_space_manager, &fixture.view, VIEW_STACK), true);
    fixture.view.root->area = fixture.area;
    fixture.view.tracks.limit = 2;
    fixture.view.tracks.weights.values[0] = 3;
    fixture.view.accordion_padding = 20;
    char preview[] = "--preview-template\0desk\0--match\0nearest\0";
    enum view_type layouts[] = {VIEW_STACK, VIEW_COLUMNS, VIEW_ROWS, VIEW_ACCORDION_HORIZONTAL, VIEW_ACCORDION_VERTICAL};
    for (unsigned i = 0; i < array_count(layouts); ++i) {
        fixture.view.layout = layouts[i];
        TEST_CHECK(message_test_layout_history_response(save, NULL), true);
        NSDictionary *report = message_test_template_preview(preview);
        TEST_CHECK([report[@"windows"] isEqual:(@[@12300, @12301, @12302])], true);
        TEST_CHECK([report[@"applicable"] boolValue], true);
        TEST_CHECK(fixture.view.root->has_window_areas, false);
    }
    TEST_CHECK(fixture.updates, 1U);
    [[NSFileManager defaultManager] removeItemAtPath:path error:NULL];
    rmdir(directory);
});

TEST_FUNC(message_workspace_template_invalid_option,
{
    MESSAGE_TEST_TEMPLATE_FIXTURE;
    char absent[] = "--apply-template\0desk\0--match\0";
    char unknown[] = "--preview-template\0desk\0--match\0random\0";
    char duplicate[] = "--apply-template\0desk\0--match\0strict\0--match\0recent\0";
    char wrong_command[] = "--save-template\0desk\0--match\0recent\0";
    TEST_CHECK(message_test_layout_history_response(absent, "expected --match"), true);
    TEST_CHECK(message_test_layout_history_response(unknown, "expected --match"), true);
    TEST_CHECK(message_test_layout_history_response(duplicate, "unexpected"), true);
    TEST_CHECK(message_test_layout_history_response(wrong_command, "unexpected"), true);
    TEST_CHECK(fixture.updates, 1U);
    [[NSFileManager defaultManager] removeItemAtPath:path error:NULL];
    rmdir(directory);
});

TEST_FUNC(message_workspace_template_partial,
{
    MESSAGE_TEST_TEMPLATE_FIXTURE;
    strcpy(fixture.windows[2].mark, "other");
    char strict[] = "--apply-template\0desk\0";
    char preview[] = "--preview-template\0desk\0--partial\0";
    char apply[] = "--apply-template\0desk\0--partial\0--if-sid\0" "987654\0";
    char undo[] = "--undo\0";
    char redo[] = "--redo\0";
    TEST_CHECK(message_test_layout_history_response(strict, "unmatched"), true);
    NSDictionary *report = message_test_template_preview(preview);
    TEST_CHECK([report[@"partial"] boolValue], true);
    TEST_CHECK([report[@"applicable"] boolValue], true);
    TEST_CHECK([report[@"missing"] isEqual:@[@3]], true);
    TEST_CHECK([report[@"extra"] isEqual:@[@12302]], true);
    TEST_CHECK([report[@"windows"] isEqual:(@[@12300, @12301, @12302])], true);
    TEST_CHECK(fixture.updates, 1U);
    layout_history_live_space = message_test_layout_unavailable;
    TEST_CHECK(message_test_layout_history_response(apply, "preflight failed"), true);
    TEST_CHECK(layout_history_find_journal(fixture.view.sid), NULL);
    layout_history_live_space = message_test_layout_live_space;
    TEST_CHECK([message_test_template_preview(apply)[@"changed"] isEqual:@YES], true);
    TEST_CHECK(fixture.view.root->left, NULL);
    TEST_CHECK(fixture.view.root->window_count, 3);
    TEST_CHECK(fixture.view.root->window_order[0], 12301U);
    TEST_CHECK(fixture.view.root->window_order[2], 12302U);
    layout_history_live_space = message_test_layout_unavailable;
    TEST_CHECK(message_test_layout_history_response(apply, "preflight failed"), true);
    layout_history_live_space = message_test_layout_live_space;
    TEST_CHECK(message_test_layout_history_response(undo, NULL), true);
    TEST_CHECK(fixture.view.root->right->window_list[0], 12302U);
    TEST_CHECK(message_test_layout_history_response(redo, NULL), true);
    TEST_CHECK(fixture.view.root->window_count, 3);
    [[NSFileManager defaultManager] removeItemAtPath:path error:NULL];
    rmdir(directory);
});

TEST_FUNC(message_workspace_template_partial_nested,
{
    MESSAGE_TEST_TEMPLATE_FIXTURE;
    NSDictionary *missing = @{@"slots": @[@{@"mark": @"absent"}], @"order": @[@0]};
    NSDictionary *stack = @{@"slots": @[@{@"mark": @"shell"}, @{@"mark": @"other"}, @{@"mark": @"web"}],
                            @"order": @[@1, @2, @0]};
    NSDictionary *editor = @{@"slots": @[@{@"mark": @"editor"}], @"order": @[@0]};
    NSDictionary *branch = @{@"split": @(SPLIT_X), @"ratio": @0.25, @"left": stack, @"right": editor};
    NSDictionary *root = @{@"split": @(SPLIT_Y), @"ratio": @0.55, @"left": missing, @"right": branch};
    NSDictionary *document = @{@"version": @1, @"layout": @"bsp", @"titles": @NO, @"root": root};
    TEST_CHECK(template_write(@(directory), path, document), true);
    char strict[] = "--preview-template\0desk\0";
    char preview[] = "--preview-template\0desk\0--partial\0--match\0strict\0";
    char apply[] = "--apply-template\0desk\0--match\0strict\0--partial\0";
    char undo[] = "--undo\0";
    TEST_CHECK([message_test_template_preview(strict)[@"applicable"] isEqual:@NO], true);
    NSDictionary *report = message_test_template_preview(preview);
    TEST_CHECK([report[@"missing"] isEqual:(@[@1, @3])], true);
    TEST_CHECK([report[@"windows"] isEqual:(@[@12301, @12302, @12300])], true);
    TEST_CHECK(message_test_layout_history_response(apply, NULL), true);
    TEST_CHECK(fixture.view.root->split, SPLIT_X);
    TEST_CHECK(fixture.view.root->ratio, 0.25f);
    TEST_CHECK(fixture.view.root->left->window_order[0], 12302U);
    TEST_CHECK(fixture.view.root->left->window_order[1], 12301U);
    TEST_CHECK(fixture.view.root->right->window_list[0], 12300U);
    TEST_CHECK(message_test_layout_history_response(undo, NULL), true);
    TEST_CHECK(fixture.view.root->split, SPLIT_Y);
    [[NSFileManager defaultManager] removeItemAtPath:path error:NULL];
    rmdir(directory);
});

TEST_FUNC(message_workspace_template_partial_extras,
{
    MESSAGE_TEST_TEMPLATE_FIXTURE;
    NSDictionary *leaf = @{@"slots": @[@{@"mark": @"web"}], @"order": @[@0]};
    NSDictionary *document = @{@"version": @1, @"layout": @"bsp", @"titles": @NO, @"root": leaf};
    TEST_CHECK(template_write(@(directory), path, document), true);
    char strict[] = "--apply-template\0desk\0--match\0recent\0";
    char preview[] = "--preview-template\0desk\0--match\0recent\0--partial\0";
    char apply[] = "--apply-template\0desk\0--partial\0--match\0recent\0";
    TEST_OVERRIDE(g_window_manager.last_window_id, 0);
    g_window_manager.focused_window_id = 12302;
    TEST_CHECK(message_test_layout_history_response(strict, "extra"), true);
    NSDictionary *report = message_test_template_preview(preview);
    TEST_CHECK([report[@"extra"] isEqual:(@[@12301, @12300])], true);
    TEST_CHECK([report[@"windows"] isEqual:(@[@12302, @12301, @12300])], true);
    TEST_CHECK(message_test_layout_history_response(apply, NULL), true);
    TEST_CHECK(fixture.view.root->window_count, 3);
    TEST_CHECK(fixture.view.root->window_list[0], 12302U);
    TEST_CHECK(fixture.view.root->window_list[2], 12300U);
    [[NSFileManager defaultManager] removeItemAtPath:path error:NULL];
    rmdir(directory);
});

TEST_FUNC(message_workspace_template_partial_rejects_unsafe_matches,
{
    MESSAGE_TEST_TEMPLATE_FIXTURE;
    char preview[] = "--preview-template\0desk\0--partial\0";
    char apply[] = "--apply-template\0desk\0--partial\0";
    char duplicate[] = "--apply-template\0desk\0--partial\0--partial\0";
    char wrong_command[] = "--save-template\0desk\0--partial\0";
    TEST_CHECK(message_test_layout_history_response(duplicate, "unexpected"), true);
    TEST_CHECK(message_test_layout_history_response(wrong_command, "unexpected"), true);
    strcpy(fixture.windows[0].mark, "web");
    TEST_CHECK([message_test_template_preview(preview)[@"applicable"] isEqual:@NO], true);
    TEST_CHECK(message_test_layout_history_response(apply, "ambiguous"), true);
    /* Two saved slots must not fight over a single live candidate. */
    NSDictionary *shell = @{@"mark": @"shell"};
    NSDictionary *leaf = @{@"slots": @[shell, shell, @{@"mark": @"editor"}], @"order": @[@0, @1, @2]};
    NSDictionary *document = @{@"version": @1, @"layout": @"bsp", @"titles": @NO, @"root": leaf};
    TEST_CHECK(template_write(@(directory), path, document), true);
    strcpy(fixture.windows[0].mark, "editor");
    TEST_CHECK([message_test_template_preview(preview)[@"ambiguous"] isEqual:(@[@1, @2])], true);
    TEST_CHECK(message_test_layout_history_response(apply, "ambiguous"), true);
    for (int i = 0; i < 3; ++i) strcpy(fixture.windows[i].mark, "other");
    TEST_CHECK([message_test_template_preview(preview)[@"applicable"] isEqual:@NO], true);
    TEST_CHECK(message_test_layout_history_response(apply, "unmatched"), true);
    TEST_CHECK(fixture.updates, 1U);
    TEST_CHECK(layout_history_find_journal(fixture.view.sid), NULL);
    [[NSFileManager defaultManager] removeItemAtPath:path error:NULL];
    rmdir(directory);
});

TEST_FUNC(message_workspace_template_partial_redacts_unmatched_selectors,
{
    MESSAGE_TEST_TEMPLATE_FIXTURE;
    NSDictionary *absent = @{@"bundle": @"com.example.editor", @"identifier": @"private-identifier", @"title": @"private-title"};
    NSDictionary *leaf = @{@"slots": @[absent, @{@"mark": @"web"}], @"order": @[@1, @0]};
    NSDictionary *document = @{@"version": @1, @"layout": @"bsp", @"titles": @YES, @"root": leaf};
    TEST_CHECK(template_write(@(directory), path, document), true);
    char preview[] = "--preview-template\0desk\0--partial\0";
    NSDictionary *report = message_test_template_preview(preview);
    TEST_CHECK([report[@"applicable"] boolValue], true);
    TEST_CHECK([report[@"slots"][0][@"selector"] isEqual:@"bundle"], true);
    TEST_CHECK([report[@"slots"][0][@"title"] boolValue], true);
    TEST_CHECK([report[@"slots"][0][@"identifier"] boolValue], true);
    for (NSString *value in absent.allValues) TEST_CHECK([report.description containsString:value], false);
    [[NSFileManager defaultManager] removeItemAtPath:path error:NULL];
    rmdir(directory);
});

TEST_FUNC(message_workspace_template_partial_capacity,
{
    MESSAGE_TEST_TEMPLATE_FIXTURE;
    NSDictionary *leaf = @{@"slots": @[@{@"mark": @"editor"}], @"order": @[@0]};
    NSDictionary *document = @{@"version": @1, @"layout": @"bsp", @"titles": @NO, @"root": leaf};
    TEST_CHECK(template_write(@(directory), path, document), true);
    char preview[] = "--preview-template\0desk\0--partial\0";
    char apply[] = "--apply-template\0desk\0--partial\0";
    struct window extra[NODE_MAX_WINDOW_COUNT - 2] = {0};
    struct window_node *left = fixture.view.root->left;
    for (unsigned i = 0; i < array_count(extra); ++i) {
        struct window *window = &extra[i];
        window->application = &fixture.application;
        window->id = 12400 + i;
        window->id_ptr = &window->id;
        snprintf(window->mark, sizeof(window->mark), "extra%u", i);
        TEST_CHECK(window_manager_add_window(&g_window_manager, window), true);
        TEST_CHECK(table_try_add(&g_window_manager.managed_window, &window->id, &fixture.view), true);
        left->window_list[left->window_count] = left->window_order[left->window_count] = window->id;
        ++left->window_count;
        if (left->window_count == NODE_MAX_WINDOW_COUNT - 1)
            TEST_CHECK([message_test_template_preview(preview)[@"applicable"] boolValue], true);
    }
    NSDictionary *report = message_test_template_preview(preview);
    TEST_CHECK([report[@"applicable"] isEqual:@NO], true);
    TEST_CHECK([report[@"reason"] isEqual:@"capacity"], true);
    TEST_CHECK(message_test_layout_history_response(apply, "extra windows exceed"), true);
    TEST_CHECK(fixture.updates, 1U);
    TEST_CHECK(layout_history_find_journal(fixture.view.sid), NULL);
    [[NSFileManager defaultManager] removeItemAtPath:path error:NULL];
    rmdir(directory);
});

TEST_FUNC(message_workspace_preferences,
{
    const char *json = "{\"version\":1,\"display_preferences\":{\"desk\":[{\"name\":\"Wide\"},{\"builtin\":true,\"min_width\":800}]},"
                       "\"rules\":[{\"match\":{\"app\":{\"pattern\":\"Editor\"}},\"effects\":{\"display\":{\"preference\":\"desk\"}}}]}";
    struct declarative_config_model *model = NULL;
    struct declarative_error error = {0};
    TEST_CHECK(declarative_config_parse_bytes((const uint8_t *)json, strlen(json), "prefs.jsonc", &model, &error), true);
    if (model) {
        struct declarative_topology_display displays[] = {
            {.did=1, .facts.builtin=DECLARATIVE_DISPLAY_YES, .facts.logical_size.width=1280}, {.did=2, .name="Wide"}
        };
        struct declarative_topology topology = {.displays=displays, .display_count=2};
        TEST_CHECK(preferred_display(model->preferences, &topology), 2U);
        topology.display_count = 1;
        TEST_CHECK(preferred_display(model->preferences, &topology), 1U);
        topology.display_count = 0;
        TEST_CHECK(preferred_display(model->preferences, &topology), 0U);
        struct declarative_config_model without = *model;
        without.preference_count = 0;
        struct declarative_reload_summary summary;
        declarative_reload_summary_build(&summary, &without, model);
        TEST_CHECK(summary.change_count, 1U);
    }
    declarative_config_destroy(model);
});

TEST_FUNC(message_workspace_mark,
{
    MESSAGE_TEST_LAYOUT_FIXTURE;
    FILE *out = tmpfile();
    char first[] = "12300\0--mark\0editor\0";
    char second[] = "12301\0--mark\0editor\0";
    handle_domain_window(out, message_test_token("window"), first);
    TEST_CHECK(ftell(out), 0L);
    handle_domain_window(out, message_test_token("window"), second);
    TEST_CHECK(ftell(out) > 0, true);
    char selector[] = "mark:editor\0";
    char *ptr = selector;
    TEST_CHECK(parse_window_selector(out, &ptr, NULL, false).window, &fixture.windows[0]);
    char clear[] = "mark:editor\0--unmark\0";
    handle_domain_window(out, message_test_token("window"), clear);
    ptr = selector;
    TEST_CHECK(parse_window_selector(out, &ptr, NULL, false).window, NULL);
    TEST_CHECK(fixture.flushes, 0);
    fclose(out);
});

TEST_FUNC(message_workspace_inspection,
{
    MESSAGE_TEST_LAYOUT_FIXTURE;
    char explain[] = "--explain\0";
    TEST_CHECK(message_test_layout_history_response(explain, "\"layout\":{\"value\":\"bsp\""), true);
    FILE *response = tmpfile();
    char wire[] = "--tree\0";
    handle_domain_query(response, message_test_token("query"), wire, sizeof(wire));
    rewind(response);
    char output[4096] = {0};
    fread(output, 1, sizeof(output)-1, response);
    fclose(response);
    NSDictionary *tree = [NSJSONSerialization JSONObjectWithData:[NSData dataWithBytes:output length:strlen(output)] options:0 error:NULL];
    TEST_CHECK([tree[@"root"][@"children"] count], 2);
    TEST_CHECK(fixture.flushes, 0);
});

TEST_FUNC(message_layout_history_rejects_invalid_tree_before_replacing_root,
{
    MESSAGE_TEST_LAYOUT_FIXTURE;
    struct view *view = &fixture.view;
    struct window_node *root = view->root;
    struct layout_history_image current = {0};
    TEST_CHECK(layout_history_capture(&g_window_manager, view, &current), true);
    struct layout_history_image target = current;

    /* The left leaf has only one ancestor. */
    for (unsigned depth = 2; depth <= 3; ++depth) {
        target.nodes[1].zoom_up = (uint16_t) depth;
        TEST_CHECK(layout_history_apply(view, &current, &target, target.window_order), LAYOUT_HISTORY_STALE);
        TEST_CHECK(view->root, root);
    }

    target = current;
    target.node_count = 0;
    TEST_CHECK(layout_history_apply(view, &current, &target, target.window_order), LAYOUT_HISTORY_STALE);
    TEST_CHECK(view->root, root);
    target.node_count = LAYOUT_HISTORY_NODE_LIMIT + 1;
    TEST_CHECK(layout_history_apply(view, &current, &target, target.window_order), LAYOUT_HISTORY_STALE);
    TEST_CHECK(view->root, root);
});

TEST_FUNC(message_layout_history_round_trip_uses_current_bounds_and_managed_owners,
{
    MESSAGE_TEST_LAYOUT_FIXTURE;
    struct view *view = &fixture.view;
    view->root->left->zoom = view->root;
    view->insertion_point = fixture.windows[0].id;
    view->root->left->insert_dir = DIR_WEST;
    view->root->left->split = SPLIT_Y;
    view->root->left->child = CHILD_FIRST;
    struct bucket **managed = g_window_manager.managed_window.buckets;
    char rotate[] = "--rotate\0" "90\0";
    char undo[] = "--undo\0";
    char redo[] = "--redo\0";
    TEST_CHECK(message_test_layout_history_response(rotate, NULL), true);
    TEST_CHECK(view->root->split, SPLIT_X);
    TEST_CHECK(view->root->left->window_list[0], fixture.windows[2].id);
    TEST_CHECK(view->root->right->zoom, view->root);

    TEST_OVERRIDE(window_manager_test_focused_window, &fixture.windows[0]);
    struct hotkey_action ratio = {
        .type = HOTKEY_ACTION_CHANGE_WINDOW_RATIO, .data.change_window_ratio.delta = 0.1f,
    };
    TEST_CHECK(hotkey_execute_action(&ratio), true);
    TEST_CHECK(fabsf(view->root->ratio - 0.79f) < 0.001f, true);
    fixture.area = (struct area) {.x = 700.0f, .y = 30.0f, .w = 700.0f, .h = 400.0f};
    TEST_CHECK(window_node_make_window_order_head(view->root->right, fixture.windows[0].id), true);

    struct hotkey_action hotkey_undo = { .type = HOTKEY_ACTION_YABAI_COMMAND };
    const char wire[] = "space\0--undo\0";
    memcpy(hotkey_undo.data.yabai_command.bytes, wire, sizeof(wire));
    hotkey_undo.data.yabai_command.length = sizeof(wire);
    TEST_CHECK(hotkey_execute_action(&hotkey_undo), true);
    TEST_CHECK(fabsf(view->root->ratio - 0.69f) < 0.001f, true);
    TEST_CHECK(message_test_layout_history_response(undo, NULL), true);
    TEST_CHECK(view->root->split, SPLIT_Y);
    TEST_CHECK(view->root->ratio, 0.31f);
    TEST_CHECK(view->root->left->window_list[0], fixture.windows[0].id);
    TEST_CHECK(view->root->left->window_order[0], fixture.windows[1].id);
    TEST_CHECK(view->root->left->zoom, view->root);
    TEST_CHECK(view->root->left->insert_dir, DIR_WEST);
    TEST_CHECK(view->root->left->child, CHILD_FIRST);
    TEST_CHECK(view->root->left->area.x, 700.0f);
    TEST_CHECK(view->root->left->area.w, truncf((700.0f - 8.0f) * 0.31f));
    TEST_CHECK(view->insertion_point, fixture.windows[0].id);
    TEST_CHECK(g_window_manager.managed_window.buckets, managed);
    TEST_CHECK(window_manager_find_managed_window(&g_window_manager, &fixture.windows[1]), view);
    TEST_CHECK(message_test_layout_history_response(redo, NULL), true);
    TEST_CHECK(message_test_layout_history_response(redo, NULL), true);
    TEST_CHECK(fabsf(view->root->ratio - 0.79f) < 0.001f, true);
});

TEST_FUNC(message_layout_history_preflight_failure_keeps_root_geometry_and_cursor,
{
    MESSAGE_TEST_LAYOUT_FIXTURE;
    char rotate[] = "--rotate\0" "90\0";
    char undo[] = "--undo\0";
    char redo[] = "--redo\0";
    TEST_CHECK(message_test_layout_history_response(rotate, NULL), true);
    struct window_node *live_root = fixture.view.root;
    unsigned updates = fixture.updates, flushes = fixture.flushes;
    size_t outstanding = legacy_allocation_test_outstanding();
    TEST_OVERRIDE(layout_history_live_space, message_test_layout_unavailable);
    TEST_CHECK(message_test_layout_history_response(undo, "could not be verified"), true);
    TEST_RESTORE(layout_history_live_space);
    TEST_OVERRIDE(g_temp_storage.used, g_temp_storage.size);
    TEST_CHECK(message_test_layout_history_response(undo, "could not allocate a replacement layout"), true);
    TEST_RESTORE(g_temp_storage.used);
    for (size_t i = 1; i <= 3; ++i) {
        legacy_allocation_test_fail_at(i);
        TEST_CHECK(message_test_layout_history_response(undo, "could not allocate a replacement layout"), true);
        legacy_allocation_test_reset();
        TEST_CHECK(fixture.view.root, live_root);
        TEST_CHECK(fixture.updates, updates);
        TEST_CHECK(fixture.flushes, flushes);
        TEST_CHECK(legacy_allocation_test_outstanding(), outstanding);
        TEST_CHECK(message_test_layout_history_response(redo, "no layout history to redo"), true);
    }
    TEST_CHECK(message_test_layout_history_response(undo, NULL), true);
    TEST_CHECK(fixture.view.root->split, SPLIT_Y);
    TEST_CHECK(message_test_layout_history_response(redo, NULL), true);
    TEST_CHECK(fixture.view.root->split, SPLIT_X);

    /* Same WIDs and tree, different process lifetime. */
    live_root = fixture.view.root;
    ++fixture.application.psn.lowLongOfPSN;
    TEST_CHECK(message_test_layout_history_response(undo, "layout history is stale"), true);
    TEST_CHECK(fixture.view.root, live_root);
    --fixture.application.psn.lowLongOfPSN;
    TEST_CHECK(message_test_layout_history_response(undo, "no layout history to undo"), true);
});

TEST_FUNC(message_layout_history_redo_survives_noop_but_not_new_edit,
{
    MESSAGE_TEST_LAYOUT_FIXTURE;
    char rotate[] = "--rotate\0" "90\0";
    char rotate_invalid[] = "--rotate\0" "45\0";
    char equalize[] = "--equalize\0";
    char undo[] = "--undo\0";
    char redo[] = "--redo\0";
    char invalid_undo[] = "--undo\0trailing\0";
    TEST_CHECK(message_test_layout_history_response(rotate, NULL), true);
    TEST_CHECK(message_test_layout_history_response(invalid_undo, "does not take arguments"), true);
    TEST_CHECK(fixture.view.root->split, SPLIT_X);
    TEST_CHECK(message_test_layout_history_response(undo, NULL), true);
    TEST_CHECK(message_test_layout_history_response(equalize, NULL), true);
    TEST_CHECK(message_test_layout_history_response(rotate_invalid, "unknown value '45'"), true);
    TEST_CHECK(message_test_layout_history_response(redo, NULL), true);
    TEST_CHECK(message_test_layout_history_response(undo, NULL), true);
    window_manager_toggle_window_zoom_parent(&g_window_manager, &fixture.windows[2]);
    TEST_CHECK(fixture.view.root->right->zoom, fixture.view.root);
    TEST_CHECK(message_test_layout_history_response(redo, "no layout history to redo"), true);
    TEST_CHECK(message_test_layout_history_response(undo, NULL), true);
    TEST_CHECK(fixture.view.root->right->zoom == NULL, true);

    /* Editing still succeeds on allocation failure, but cannot bridge an unrecorded edit. */
    legacy_allocation_test_fail_at(1);
    TEST_CHECK(message_test_layout_history_response(rotate, NULL), true);
    legacy_allocation_test_reset();
    TEST_CHECK(fixture.view.root->split, SPLIT_X);
    TEST_CHECK(message_test_layout_history_response(undo, "no layout history to undo"), true);
    TEST_CHECK(message_test_layout_history_response(redo, "no layout history to redo"), true);
});

TEST_FUNC(message_layout_history_rejects_unrepresented_or_retired_inventory_and_bounds_depth,
{
    MESSAGE_TEST_LAYOUT_FIXTURE;
    char rotate[] = "--rotate\0" "90\0";
    char undo[] = "--undo\0";
    for (unsigned i = 0; i < LAYOUT_HISTORY_DEPTH + 3; ++i) {
        TEST_CHECK(message_test_layout_history_response(rotate, NULL), true);
    }
    for (unsigned i = 0; i < LAYOUT_HISTORY_DEPTH; ++i) {
        TEST_CHECK(message_test_layout_history_response(undo, NULL), true);
    }
    TEST_CHECK(message_test_layout_history_response(undo, "no layout history to undo"), true);

    TEST_CHECK(message_test_layout_history_response(rotate, NULL), true);
    struct window_node *root = fixture.view.root;
    uint32_t extra = 54321;
    TEST_CHECK(table_try_add(&g_window_manager.managed_window, &extra, &fixture.view), true);
    TEST_CHECK(message_test_layout_history_response(undo, "layout history is stale"), true);
    TEST_CHECK(fixture.view.root, root);
    table_remove(&g_window_manager.managed_window, &extra);

    TEST_CHECK(message_test_layout_history_response(rotate, NULL), true);
    window_manager_remove_window(&g_window_manager, fixture.windows[0].id);
    TEST_CHECK(window_manager_add_window(&g_window_manager, &fixture.windows[0]), true);
    TEST_CHECK(message_test_layout_history_response(undo, "no layout history to undo"), true);
});

TEST_FUNC(message_layout_history_reversible_tiled_mode_restores_layout_ownership,
{
    MESSAGE_TEST_LAYOUT_FIXTURE;
    TEST_OVERRIDE(declarative_runtime_operation_ops.space_is_user, message_test_layout_is_user);
    TEST_OVERRIDE(declarative_runtime_operation_ops.set_layout_for_view, message_test_layout_set_stack);
    char stack[] = "--layout\0stack\0";
    char undo[] = "--undo\0";
    char redo[] = "--redo\0";
    TEST_CHECK(message_test_layout_history_response(stack, NULL), true);
    TEST_CHECK(fixture.view.layout, VIEW_STACK);
    TEST_CHECK(fixture.view.root->window_count, 3);
    TEST_CHECK(view_check_flag(&fixture.view, VIEW_LAYOUT), VIEW_LAYOUT);
    TEST_CHECK(fixture.view.runtime_ownership[DECLARATIVE_RUNTIME_SPACE_LAYOUT].present, true);
    TEST_CHECK(message_test_layout_history_response(undo, NULL), true);
    TEST_CHECK(fixture.view.layout, VIEW_BSP);
    TEST_CHECK(fixture.view.root->left && fixture.view.root->right, true);
    TEST_CHECK(fixture.view.root->left->window_order[0], fixture.windows[1].id);
    TEST_CHECK(view_check_flag(&fixture.view, VIEW_LAYOUT), 0);
    TEST_CHECK(fixture.view.runtime_ownership[DECLARATIVE_RUNTIME_SPACE_LAYOUT].present, false);
    TEST_CHECK(message_test_layout_history_response(redo, NULL), true);
    TEST_CHECK(fixture.view.layout, VIEW_STACK);
    TEST_CHECK(fixture.view.root->window_count, 3);
    TEST_CHECK(fixture.view.runtime_ownership[DECLARATIVE_RUNTIME_SPACE_LAYOUT].value.integer, VIEW_STACK);
    TEST_CHECK(fixture.view.runtime_ownership[DECLARATIVE_RUNTIME_SPACE_LAYOUT].source, DECLARATIVE_SETTING_RUNTIME_SPACE);
});

static uint32_t *message_test_weighted_tracks_inventory(uint64_t *sids, int sid_count, int cid,
                                                        int *count, bool mode, bool *succeeded)
{
    static uint32_t reversed[] = { 12302, 12301, 12300 };
    *succeeded = sid_count == 1 && message_test_layout_is_user(*sids);
    *count = *succeeded ? (int) array_count(reversed) : 0;
    return reversed;
}

static CFArrayRef message_test_weighted_tracks_not_sticky(int cid, int selector, CFArrayRef windows)
{
    return NULL;
}

static bool message_test_weighted_tracks_transport(char *message, size_t length)
{
    (void) message; (void) length;
    return true;
}

static uint32_t *message_test_layout_single_inventory(uint64_t *sids, int sid_count, int cid,
                                                      int *count, bool mode, bool *succeeded)
{
    static uint32_t wid = 12300;
    *succeeded = sid_count == 1 && message_test_layout_is_user(*sids);
    *count = *succeeded ? 1 : 0;
    return &wid;
}

TEST_FUNC(message_layout_history_does_not_cross_layout_policy_or_inventory_changes,
{
    MESSAGE_TEST_LAYOUT_FIXTURE;
    struct view *view = &fixture.view;
    TEST_OVERRIDE(declarative_runtime_operation_ops.space_is_user, message_test_layout_is_user);
    TEST_OVERRIDE(space_manager_test_layout_space_is_user, message_test_layout_is_user);
    TEST_OVERRIDE(space_manager_test_layout_window_list, message_test_layout_single_inventory);
    TEST_OVERRIDE(space_manager_test_active_space_id, view->sid);
    TEST_OVERRIDE(scripting_addition_transport, message_test_weighted_tracks_transport);
    TEST_OVERRIDE(test_space_platform.copy_window_spaces, message_test_weighted_tracks_not_sticky);
    TEST_OVERRIDE(g_space_manager.layout, VIEW_BSP);
    TEST_SAVE(g_declarative_runtime_state);
    TEST_OVERRIDE(g_window_manager.purify_mode, PURIFY_DISABLED);
    TEST_OVERRIDE(g_window_manager.disable_window_sublayer_auto, true);
    fixture.windows[0].is_root = true;
    window_set_rule_flag(&fixture.windows[0], WINDOW_RULE_MANAGED);
    for (unsigned i = 1; i < array_count(fixture.windows); ++i) {
        table_remove(&g_window_manager.managed_window, &fixture.windows[i].id);
    }
    layout_history_release_tree(view->root->left);
    layout_history_release_tree(view->root->right);
    *view->root = (struct window_node) { .window_count = 1, .window_list = {12300}, .window_order = {12300} };

    struct declarative_value floating = { .present = true, .enumeration = VIEW_FLOAT };
    struct declarative_value stack = { .present = true, .enumeration = VIEW_STACK };
    char command[] = "--layout\0stack\0";
    TEST_CHECK(message_test_layout_history_response(command, NULL), true);
    TEST_CHECK(layout_history_find_journal(view->sid) != NULL, true);
    TEST_CHECK(declarative_apply_runtime_setting(DECLARATIVE_CONFIG_LAYOUT, &floating, 0), DECLARATIVE_APPLY_OK);
    TEST_CHECK(view->layout, VIEW_STACK);
    struct window_node *root = view->root;
    TEST_CHECK(layout_history_step(view->sid, false), LAYOUT_HISTORY_EMPTY);
    TEST_CHECK(view->root, root);
    TEST_CHECK(view->layout, VIEW_STACK);
    TEST_CHECK(view_check_flag(view, VIEW_LAYOUT), VIEW_LAYOUT);

    TEST_CHECK(layout_history_set_space_layout(view->sid, VIEW_BSP), DECLARATIVE_APPLY_OK);
    TEST_CHECK(layout_history_set_space_layout(view->sid, VIEW_STACK), DECLARATIVE_APPLY_OK);
    TEST_CHECK(layout_history_find_journal(view->sid) != NULL, true);
    TEST_CHECK(declarative_apply_runtime_setting(DECLARATIVE_CONFIG_LAYOUT, &floating, view->sid), DECLARATIVE_APPLY_OK);
    TEST_CHECK(g_window_manager.managed_window.count, 0);
    TEST_CHECK(declarative_apply_runtime_setting(DECLARATIVE_CONFIG_LAYOUT, &stack, view->sid), DECLARATIVE_APPLY_OK);
    TEST_CHECK(g_window_manager.managed_window.count, 1);
    root = view->root;
    TEST_CHECK(layout_history_step(view->sid, false), LAYOUT_HISTORY_EMPTY);
    TEST_CHECK(view->root, root);
    TEST_CHECK(view->layout, VIEW_STACK);
});

TEST_FUNC(weighted_tracks_window_query_stack_index_is_local_to_overflow,
{
    MESSAGE_TEST_LAYOUT_FIXTURE;
    if (!message_test_layout_set_stack(&g_space_manager, &fixture.view, VIEW_STACK)) return false;
    fixture.view.layout = VIEW_COLUMNS;
    fixture.view.tracks.limit = 2;
    const char *expected[] = { "{\n\t\"stack-index\":0\n}", "{\n\t\"stack-index\":1\n}", "{\n\t\"stack-index\":2\n}" };
    for (size_t i = 0; i < array_count(fixture.windows); ++i) {
        char *output = NULL;
        size_t length = 0;
        FILE *response = open_memstream(&output, &length);
        if (!response) return false;
        window_serialize(response, &fixture.windows[i], WINDOW_PROPERTY_STACK_INDEX);
        fclose(response);
        TEST_CHECK(strcmp(output, expected[i]), 0);
        free(output);
    }
})

TEST_FUNC(weighted_tracks_mouse_swap_keeps_focus_recency_and_records_slots,
{
    MESSAGE_TEST_LAYOUT_FIXTURE;
    if (!message_test_layout_set_stack(&g_space_manager, &fixture.view, VIEW_STACK)) return false;
    struct view *view = &fixture.view;
    view->layout = VIEW_COLUMNS;
    struct window *first = &fixture.windows[0], *last = &fixture.windows[2];
    view->tracks.limit = 2;
    g_window_manager.focused_window_id = first->id;
    unsigned updates = fixture.updates;
    TEST_CHECK(mouse_drop_action_swap(&g_window_manager, view, view->root, first, view, view->root, last), true);
    TEST_CHECK(fixture.updates, updates + 1);
    TEST_CHECK(view->root->window_list[0], last->id);
    TEST_CHECK(view->root->window_list[2], first->id);
    TEST_CHECK(view_track_top_window(view, 1), first->id);

    char undo[] = "--undo\0";
    TEST_CHECK(message_test_layout_history_response(undo, NULL), true);
    TEST_CHECK(view->root->window_list[0], first->id);
    TEST_CHECK(view->root->window_list[2], last->id);
})

TEST_FUNC(weighted_tracks_slot_edits_and_undo_preserve_overflow_focus,
{
    MESSAGE_TEST_LAYOUT_FIXTURE;
    struct view *view = &fixture.view;
    if (!message_test_layout_set_stack(&g_space_manager, view, VIEW_STACK)) return false;
    view->layout = VIEW_COLUMNS;
    view->tracks.limit = 2;
    struct window *a = &fixture.windows[0], *b = &fixture.windows[1], *c = &fixture.windows[2];
    g_window_manager.focused_window_id = a->id;
    TEST_CHECK(window_node_make_window_order_head(view->root, b->id), true);
    TEST_CHECK(window_node_make_window_order_head(view->root, a->id), true);
    TEST_CHECK(window_manager_swap_window(&g_space_manager, &g_window_manager, b, c), WINDOW_OP_ERROR_SUCCESS);
    TEST_CHECK(view->root->window_list[1], c->id);
    TEST_CHECK(view_track_top_window(view, 1), b->id);
    g_window_manager.focused_window_id = c->id;
    TEST_CHECK(window_node_make_window_order_head(view->root, c->id), true);
    TEST_CHECK(layout_history_step(view->sid, false), LAYOUT_HISTORY_OK);
    TEST_CHECK(view->root->window_list[1], b->id);
    TEST_CHECK(view_track_top_window(view, 1), c->id);
    TEST_CHECK(window_node_make_window_order_head(view->root, b->id), true);
    g_window_manager.focused_window_id = b->id;
    TEST_CHECK(layout_history_step(view->sid, true), LAYOUT_HISTORY_OK);
    TEST_CHECK(view->root->window_list[1], c->id);
    TEST_CHECK(view_track_top_window(view, 1), b->id);
})

TEST_FUNC(weighted_tracks_reject_explicit_cross_space_stack_without_mutation,
{
    MESSAGE_TEST_LAYOUT_FIXTURE;
    if (!message_test_layout_set_stack(&g_space_manager, &fixture.view, VIEW_STACK)) return false;
    struct view *destination = &fixture.view;
    struct window *incoming = &fixture.windows[2];
    struct window_node source_root = { .window_count = 1, .window_list = { incoming->id }, .window_order = { incoming->id } };
    struct view source = { .sid = destination->sid + 1, .layout = VIEW_BSP, .root = &source_root };
    destination->root->window_count = 2;
    TEST_OVERRIDE(g_window_manager.disable_window_sublayer_auto, true);
    TEST_OVERRIDE(g_window_manager.purify_mode, PURIFY_DISABLED);
    TEST_OVERRIDE(declarative_installed.has_scaffold, false);
    TEST_OVERRIDE(scripting_addition_transport, message_test_weighted_tracks_transport);
    const struct window_node original_source = source_root, original_destination = *destination->root;
    const enum view_type layouts[] = { VIEW_COLUMNS, VIEW_ROWS, VIEW_BSP, VIEW_STACK };
    for (size_t i = 0; i < array_count(layouts); ++i) {
        source_root = original_source;
        *destination->root = original_destination;
        TEST_CHECK(table_replace(&g_window_manager.managed_window, &incoming->id, &source), true);
        destination->layout = layouts[i];
        char message[] = "12300\0--stack\0" "12302\0";
        char *output = NULL;
        size_t length = 0;
        FILE *rsp = open_memstream(&output, &length);
        if (!rsp) return false;
        handle_domain_window(rsp, message_test_token("window"), message);
        fclose(rsp);
        if (view_layout_is_tracks(destination->layout)) {
            TEST_CHECK(strstr(output, "columns and rows only stack overflow automatically") != NULL, true);
            TEST_CHECK(memcmp(&source_root, &original_source, sizeof(source_root)), 0);
            TEST_CHECK(memcmp(destination->root, &original_destination, sizeof(*destination->root)), 0);
            TEST_CHECK(window_manager_find_managed_window(&g_window_manager, incoming), &source);
        } else {
            TEST_CHECK(length, 0UL);
            TEST_CHECK(source_root.window_count, 0);
            TEST_CHECK(destination->root->window_count, 3);
            TEST_CHECK(window_manager_find_managed_window(&g_window_manager, incoming), destination);
        }
        free(output);
    }
})

TEST_FUNC(weighted_tracks_cli_native_actions_focus_and_history_use_live_settings,
{
    MESSAGE_TEST_LAYOUT_FIXTURE;
    struct view *view = &fixture.view;
    struct window *first = &fixture.windows[0], *second = &fixture.windows[1], *last = &fixture.windows[2];
    TEST_OVERRIDE(declarative_runtime_operation_ops.space_is_user, message_test_layout_is_user);
    TEST_OVERRIDE(space_manager_test_layout_space_is_user, message_test_layout_is_user);
    TEST_OVERRIDE(space_manager_test_layout_window_list, message_test_weighted_tracks_inventory);
    TEST_OVERRIDE(space_manager_test_active_space_id, view->sid);
    TEST_OVERRIDE(scripting_addition_transport, message_test_weighted_tracks_transport);
    TEST_OVERRIDE(test_space_platform.copy_window_spaces, message_test_weighted_tracks_not_sticky);
    view->tracks = (struct view_track_settings) { .limit = 2, .weights.values = { 3, 1 } };
    for (size_t i = 0; i < array_count(fixture.windows); ++i) {
        fixture.windows[i].is_root = true;
        window_set_rule_flag(&fixture.windows[i], WINDOW_RULE_MANAGED);
    }
    char columns[] = "--layout\0columns\0";
    char undo[] = "--undo\0";
    char redo[] = "--redo\0";
    TEST_CHECK(message_test_layout_history_response(columns, NULL), true);
    TEST_CHECK(view->layout, VIEW_COLUMNS);
    if (view->layout != VIEW_COLUMNS) return false;
    TEST_CHECK(view->root->window_count, 3);
    const uint32_t membership[] = { first->id, second->id, last->id };
    TEST_CHECK(memcmp(view->root->window_list, membership, sizeof(membership)), 0);
    TEST_CHECK(view->root->window_area[0].w, 594.0f);
    TEST_CHECK(view->root->window_area[1].w, 198.0f);
    TEST_CHECK(window_manager_find_largest_managed_window(&g_space_manager, &g_window_manager), first);
    TEST_CHECK(window_manager_find_smallest_managed_window(&g_space_manager, &g_window_manager), second);
    TEST_CHECK(window_manager_find_closest_managed_window_in_direction(&g_window_manager, first, DIR_EAST), second);
    TEST_CHECK(window_manager_find_closest_managed_window_in_direction(&g_window_manager, first, DIR_NORTH), NULL);
    TEST_CHECK(window_manager_find_next_window_in_stack(&g_space_manager, &g_window_manager, first), NULL);
    TEST_CHECK(window_manager_find_next_window_in_stack(&g_space_manager, &g_window_manager, second), last);
    TEST_CHECK(window_manager_find_first_window_in_stack(&g_space_manager, &g_window_manager, last), second);

    unsigned updates = fixture.updates, flushes = fixture.flushes;
    TEST_OVERRIDE(g_mouse_state.ffm_window_id, last->id);
    window_did_receive_focus(&g_window_manager, &g_mouse_state, last);
    // Exercise the inventory pass queued by focus, not only the callback.
    uint32_t present[] = { first->id, second->id, last->id };
    TEST_CHECK(window_manager_reconcile_windows_on_space(&g_window_manager, view, present, 3, true), true);
    TEST_CHECK(fixture.updates, updates);
    TEST_CHECK(fixture.flushes, flushes);
    TEST_CHECK(memcmp(view->root->window_list, membership, sizeof(membership)), 0);
    TEST_CHECK(window_manager_find_closest_managed_window_in_direction(&g_window_manager, first, DIR_EAST), last);
    TEST_CHECK(window_manager_find_recent_window_in_stack(&g_space_manager, &g_window_manager, last), second);

    struct hotkey_action rows = { .type = HOTKEY_ACTION_SET_SPACE_LAYOUT, .data.set_space_layout.layout = HOTKEY_SPACE_LAYOUT_ROWS };
    TEST_CHECK(hotkey_execute_action(&rows), true);
    TEST_CHECK(view->layout, VIEW_ROWS);
    TEST_CHECK(view->root->window_area[0].h, 369.0f);
    TEST_CHECK(window_manager_find_closest_managed_window_in_direction(&g_window_manager, first, DIR_SOUTH), last);
    TEST_CHECK(window_manager_find_closest_managed_window_in_direction(&g_window_manager, first, DIR_EAST), NULL);
    TEST_CHECK(memcmp(view->root->window_list, membership, sizeof(membership)), 0);

    /* Undo/redo realizes the logical layout at current bounds and weights. */
    fixture.area.w = 1008.0f;
    struct view_track_weights weights = { .values = { 1, 1 } };
    TEST_CHECK(declarative_apply_runtime_setting(DECLARATIVE_CONFIG_TRACK_WEIGHTS,
        &(struct declarative_value) { .present = true, .track_weights = &weights }, view->sid), DECLARATIVE_APPLY_OK);
    TEST_CHECK(message_test_layout_history_response(undo, NULL), true);
    TEST_CHECK(view->layout, VIEW_COLUMNS);
    TEST_CHECK(view->root->window_area[0].w, 500.0f);
    TEST_CHECK(view->root->window_area[2].x, 508.0f);
    TEST_CHECK(message_test_layout_history_response(redo, NULL), true);
    TEST_CHECK(view->layout, VIEW_ROWS);
    TEST_CHECK(view->root->window_area[2].y, 254.0f);
    TEST_CHECK(window_manager_find_managed_window(&g_window_manager, last), view);

    struct hotkey_action cycle = { .type = HOTKEY_ACTION_CYCLE_SPACE_LAYOUT };
    const enum view_type legacy_cycle[] = { VIEW_BSP, VIEW_STACK, VIEW_ACCORDION_HORIZONTAL, VIEW_ACCORDION_VERTICAL, VIEW_BSP };
    for (size_t i = 0; i < array_count(legacy_cycle); ++i) {
        TEST_CHECK(hotkey_execute_action(&cycle), true);
        TEST_CHECK(view->layout, legacy_cycle[i]);
    }
})

TEST_FUNC(message_layout_history_records_split_resize_insert_swap_and_warp,
{
    MESSAGE_TEST_LAYOUT_FIXTURE;
    struct view *view = &fixture.view;
    struct window *a = &fixture.windows[0], *c = &fixture.windows[2];
    char undo[] = "--undo\0";
    char redo[] = "--redo\0";
    window_manager_toggle_window_zoom_fullscreen(&g_window_manager, c);
    TEST_CHECK(view->root->right->zoom, view->root);
    TEST_CHECK(message_test_layout_history_response(undo, NULL), true);
    TEST_CHECK(view->root->right->zoom == NULL, true);

    space_manager_toggle_window_split(&g_space_manager, c);
    TEST_CHECK(view->root->split, SPLIT_X);
    TEST_CHECK(layout_history_resize_window(c, HANDLE_TOP, 0.0f, 50.0f), WINDOW_OP_ERROR_SUCCESS);
    TEST_CHECK(fabsf(view->root->ratio - 0.41f) < 0.001f, true);
    TEST_CHECK(message_test_layout_history_response(undo, NULL), true);
    TEST_CHECK(view->root->ratio, 0.31f);
    TEST_CHECK(message_test_layout_history_response(undo, NULL), true);
    TEST_CHECK(view->root->split, SPLIT_Y);

    TEST_CHECK(window_manager_set_window_insertion(&g_space_manager, a, DIR_EAST), WINDOW_OP_ERROR_SUCCESS);
    TEST_CHECK(view->root->left->insert_dir, DIR_EAST);
    TEST_CHECK(message_test_layout_history_response(undo, NULL), true);
    TEST_CHECK(view->root->left->insert_dir, 0);
    TEST_CHECK(view->insertion_point, 0U);

    TEST_CHECK(window_manager_swap_window(&g_space_manager, &g_window_manager, a, c), WINDOW_OP_ERROR_SUCCESS);
    TEST_CHECK(view->root->left->window_list[0], c->id);
    TEST_CHECK(message_test_layout_history_response(undo, NULL), true);
    TEST_CHECK(view->root->left->window_list[0], a->id);
    TEST_CHECK(message_test_layout_history_response(redo, NULL), true);
    TEST_CHECK(view->root->left->window_list[0], c->id);
    TEST_CHECK(window_manager_warp_window(&g_space_manager, &g_window_manager, c, a), WINDOW_OP_ERROR_SUCCESS);
    TEST_CHECK(view->root->left->window_list[0], a->id);
    TEST_CHECK(message_test_layout_history_response(undo, NULL), true);
    TEST_CHECK(view->root->left->window_list[0], c->id);
});

static uint64_t message_test_layout_reconnected_space(void)
{
    return message_test_layout_history_active() + 1;
}

TEST_FUNC(message_layout_history_named_snapshot_recovers_on_reconnected_space,
{
    MESSAGE_TEST_LAYOUT_FIXTURE;
    struct view *view = &fixture.view;
    char snapshot[] = "--snapshot\0before-dock\0";
    char restore[] = "--restore\0before-dock\0";
    char rotate[] = "--rotate\0" "90\0";
    char undo[] = "--undo\0";
    TEST_CHECK(message_test_layout_history_response(snapshot, NULL), true);
    TEST_CHECK(message_test_layout_history_response(rotate, NULL), true);
    TEST_CHECK(view->root->split, SPLIT_X);

    table_remove(&g_space_manager.view, &view->sid);
    layout_history_clear_space(view->sid);
    view->sid = message_test_layout_reconnected_space();
    TEST_CHECK(table_try_add(&g_space_manager.view, &view->sid, view), true);
    fixture.area = (struct area) {.x = -1200.0f, .w = 1000.0f, .h = 700.0f};
    TEST_OVERRIDE(message_space_active, message_test_layout_reconnected_space);
    view_set_flag(view, VIEW_LAYOUT);
    view->runtime_ownership[DECLARATIVE_RUNTIME_SPACE_LAYOUT] = (struct declarative_runtime_cell) {
        .present = true, .source = DECLARATIVE_SETTING_RUNTIME_SPACE, .value.integer = VIEW_BSP,
    };
    TEST_CHECK(message_test_layout_history_response(restore, NULL), true);
    TEST_CHECK(view->root->split, SPLIT_Y);
    TEST_CHECK(view->root->ratio, 0.31f);
    TEST_CHECK(view->root->left->area.x, -1200.0f);
    TEST_CHECK(view->root->left->window_order[0], fixture.windows[1].id);
    TEST_CHECK(view_check_flag(view, VIEW_LAYOUT), VIEW_LAYOUT);
    TEST_CHECK(view->runtime_ownership[DECLARATIVE_RUNTIME_SPACE_LAYOUT].present, true);

    /* Explicit recovery also reflows an identical logical layout, without
     * creating another undo entry. */
    fixture.area.x = 800.0f;
    TEST_CHECK(message_test_layout_history_response(restore, NULL), true);
    TEST_CHECK(view->root->left->area.x, 800.0f);
    TEST_CHECK(message_test_layout_history_response(undo, NULL), true);
    TEST_CHECK(view->root->split, SPLIT_X);
});

TEST_FUNC(message_layout_history_named_snapshot_rejects_invalid_names_and_trailing_tokens,
{
    MESSAGE_TEST_LAYOUT_FIXTURE;
    char missing[] = "--snapshot\0";
    char invalid[] = "--snapshot\0../oops\0";
    char extra[] = "--snapshot\0safe-name\0--undo\0";
    char restore[] = "--restore\0safe-name\0";
    TEST_CHECK(message_test_layout_history_response(missing, "invalid snapshot name"), true);
    TEST_CHECK(message_test_layout_history_response(invalid, "invalid snapshot name"), true);
    TEST_CHECK(message_test_layout_history_response(extra, "takes exactly one name"), true);
    TEST_CHECK(message_test_layout_history_response(restore, "no named layout snapshot"), true);
});

static enum layout_history_result message_test_layout_window_moved(uint64_t sid, const struct layout_history_window *identity)
{
    (void) sid;
    return identity->wid == 12301 ? LAYOUT_HISTORY_STALE : LAYOUT_HISTORY_OK;
}

static struct area message_test_layout_bounds(struct view *view, void *context)
{
    return ((struct message_test_layout *) context)->area;
}

TEST_FUNC(message_layout_history_defers_frame_writes_when_fit_bounds_disappear,
{
    MESSAGE_TEST_LAYOUT_FIXTURE;
    char rotate[] = "--rotate\0" "90\0";
    TEST_CHECK(message_test_layout_history_response(rotate, NULL), true);
    TEST_OVERRIDE(g_space_manager.split_overflow, SPLIT_OVERFLOW_STACK);
    view_test_platform_ops.update_windows = NULL;
    view_test_platform_ops.bsp_root_area = message_test_layout_bounds;
    fixture.area = (struct area) {0};
    TEST_CHECK(layout_history_step(fixture.view.sid, false), LAYOUT_HISTORY_OK);
    TEST_CHECK(view_is_invalid(&fixture.view), true);
    TEST_CHECK(view_is_dirty(&fixture.view), true);
    fixture.area = (struct area) {0, 0, 1000, 700};
    event_loop_flush_active_view(&fixture.view);
    TEST_CHECK(view_is_dirty(&fixture.view), false);
    TEST_CHECK(fixture.view.root->area.w, 1000.0f);
});

TEST_FUNC(message_layout_history_retires_unverified_ax_replacements,
{
    MESSAGE_TEST_LAYOUT_FIXTURE;
    TEST_OVERRIDE(window_manager_test_window_observe, stale_ref_test_observe);
    TEST_OVERRIDE(window_manager_test_window_unobserve, stale_ref_test_unobserve);
    TEST_SAVE(stale_ref_test_observe_calls);
    TEST_SAVE(stale_ref_test_unobserve_calls);
    struct window *member = &fixture.windows[0];
    member->ref = (AXUIElementRef) CFRetain(CFSTR("original"));
    struct view *view = &fixture.view;
    TEST_CHECK(layout_history_take_snapshot(view->sid, "before"), LAYOUT_HISTORY_OK);
    char rotate[] = "--rotate\0" "90\0";
    TEST_CHECK(message_test_layout_history_response(rotate, NULL), true);
    struct window_node *root = view->root;
    TEST_CHECK(window_manager_replace_window_ref(&g_window_manager, member,
               (AXUIElementRef) CFRetain(CFSTR("replacement"))), true);
    TEST_CHECK(layout_history_restore_snapshot(view->sid, "before"), LAYOUT_HISTORY_STALE);
    TEST_CHECK(layout_history_step(view->sid, false), LAYOUT_HISTORY_EMPTY);
    TEST_CHECK(view->root, root);
    CFRelease(member->ref);
});

TEST_FUNC(message_layout_history_stale_frame_never_rebinds_with_exact_scratch_budget,
{
    MESSAGE_TEST_LAYOUT_FIXTURE;
    struct window *member = &fixture.windows[0];
    TEST_OVERRIDE(stale_ref_test_old, (AXUIElementRef) CFSTR("original"));
    TEST_OVERRIDE(stale_ref_test_fresh, (AXUIElementRef) CFSTR("replacement"));
    member->ref = (AXUIElementRef) CFRetain(stale_ref_test_old);
    TEST_OVERRIDE(stale_ref_test_window_id, member->id);
    TEST_OVERRIDE(stale_ref_test_set_calls, 0);
    TEST_OVERRIDE(stale_ref_test_observe_calls, 0);
    TEST_SAVE(stale_ref_test_unobserve_calls);
    TEST_OVERRIDE(window_manager_test_application_window_list, stale_ref_test_window_list);
    TEST_OVERRIDE(window_manager_test_ax_window_id, stale_ref_test_id);
    TEST_OVERRIDE(window_manager_test_window_observe, stale_ref_test_observe);
    TEST_OVERRIDE(window_manager_test_window_unobserve, stale_ref_test_unobserve);
    TEST_OVERRIDE(window_manager_test_set_attribute_value, stale_ref_test_set_attribute);
    TEST_OVERRIDE(window_manager_test_enhanced_ui_enabled, eui_test_enabled);
    TEST_SAVE(eui_test_reads);
    TEST_OVERRIDE(eui_test_enabled_app, (AXUIElementRef) CFSTR("other"));
    TEST_OVERRIDE(g_space_manager.split_overflow, SPLIT_OVERFLOW_SPLIT);
    char rotate[] = "--rotate\0" "90\0";
    TEST_CHECK(message_test_layout_history_response(rotate, NULL), true);
    TEST_OVERRIDE(window_manager_test_animate_observer, window_manager_set_window_frames);
    TEST_SAVE(g_temp_storage);
    uint64_t start = g_temp_storage.used;
    struct window_capture *probe = NULL;
    TEST_CHECK(ts_buf_try_fit(probe, 3), true);
    g_temp_storage.size = g_temp_storage.used;
    g_temp_storage.used = start;
    TEST_CHECK(layout_history_step(fixture.view.sid, false), LAYOUT_HISTORY_OK);
    TEST_CHECK(g_temp_storage.used, g_temp_storage.size);
    TEST_CHECK(stale_ref_test_set_calls, 9);
    TEST_CHECK(stale_ref_test_observe_calls, 0);
    TEST_CHECK(member->ref == stale_ref_test_old, true);
    TEST_CHECK(view_is_dirty(&fixture.view) != 0, true);
    TEST_RESTORE(g_temp_storage);

    /* Ordinary edits may repair the element between capture and record.
     * Neither the original journal nor the edit in flight may cross this. */
    view_test_platform_ops.flush_windows = NULL;
    TEST_CHECK(space_manager_rotate_space(&g_space_manager, fixture.view.sid, 90), true);
    TEST_CHECK(stale_ref_test_observe_calls, 1);
    TEST_CHECK(member->ref == stale_ref_test_fresh, true);
    TEST_CHECK(layout_history_step(fixture.view.sid, false), LAYOUT_HISTORY_EMPTY);
    CFRelease(member->ref);
});

static AXError message_test_history_invalid_element(AXUIElementRef ref, uint32_t *wid)
{
    *wid = 0;
    return kAXErrorInvalidUIElement;
}

TEST_FUNC(message_layout_history_validates_ax_identity_before_publishing_root,
{
    MESSAGE_TEST_LAYOUT_FIXTURE;
    struct view *view = &fixture.view;
    TEST_CHECK(layout_history_take_snapshot(view->sid, "saved"), LAYOUT_HISTORY_OK);
    char rotate[] = "--rotate\0" "90\0";
    TEST_CHECK(message_test_layout_history_response(rotate, NULL), true);
    struct window_node *root = view->root;
    TEST_OVERRIDE(layout_history_live_window, layout_history_verify_window);
    TEST_OVERRIDE(window_test_membership_copy_spaces, message_test_weighted_tracks_not_sticky);
    fixture.windows[0].ref = (AXUIElementRef) CFSTR("invalid-window");
    TEST_OVERRIDE(window_manager_test_ax_window_id_status, message_test_history_invalid_element);
    TEST_CHECK(layout_history_restore_snapshot(view->sid, "saved"), LAYOUT_HISTORY_STALE);
    TEST_CHECK(view->root, root);
    TEST_RESTORE(window_manager_test_ax_window_id_status);
    TEST_OVERRIDE(window_manager_test_ax_window_id, stale_ref_test_id);
    TEST_OVERRIDE(stale_ref_test_window_id, fixture.windows[1].id);
    TEST_CHECK(layout_history_step(view->sid, false), LAYOUT_HISTORY_STALE);
    TEST_CHECK(view->root, root);
});

TEST_FUNC(message_layout_history_named_snapshot_requires_matching_live_space_and_windows,
{
    MESSAGE_TEST_LAYOUT_FIXTURE;
    struct view *view = &fixture.view;
    char snapshot[] = "--snapshot\0same-space\0";
    char restore[] = "--restore\0same-space\0";
    char rotate[] = "--rotate\0" "90\0";
    TEST_CHECK(message_test_layout_history_response(snapshot, NULL), true);
    TEST_CHECK(message_test_layout_history_response(rotate, NULL), true);
    struct window_node *root = view->root;
    TEST_OVERRIDE(view->uuid, CFSTR("F1004321-4321-1234-ABCD-000000000001"));
    TEST_CHECK(message_test_layout_history_response(restore, "no named layout snapshot"), true);
    TEST_RESTORE(view->uuid);
    TEST_OVERRIDE(layout_history_live_window, message_test_layout_window_moved);
    TEST_CHECK(message_test_layout_history_response(restore, "window inventory is stale"), true);
    TEST_RESTORE(layout_history_live_window);
    TEST_OVERRIDE(view->scaffold_fingerprint, 1);
    TEST_CHECK(message_test_layout_history_response(restore, "same layout mode and scaffold"), true);
    TEST_RESTORE(view->scaffold_fingerprint);
    TEST_CHECK(view->root, root);
    TEST_CHECK(message_test_layout_history_response(restore, NULL), true);

    /* Reusing an ID (even within the same application lifetime) must not
     * attach an old snapshot to the new window. */
    window_manager_remove_window(&g_window_manager, fixture.windows[1].id);
    TEST_CHECK(window_manager_add_window(&g_window_manager, &fixture.windows[1]), true);
    TEST_CHECK(message_test_layout_history_response(restore, "window inventory is stale"), true);
    TEST_CHECK(message_test_layout_history_response(snapshot, NULL), true);
    TEST_CHECK(message_test_layout_history_response(restore, NULL), true);
});

TEST_FUNC(message_layout_history_named_snapshot_replacement_and_restore_are_atomic,
{
    MESSAGE_TEST_LAYOUT_FIXTURE;
    char snapshot[] = "--snapshot\0checkpoint\0";
    char restore[] = "--restore\0checkpoint\0";
    char rotate[] = "--rotate\0" "90\0";
    char undo[] = "--undo\0";
    TEST_CHECK(message_test_layout_history_response(snapshot, NULL), true);
    TEST_CHECK(message_test_layout_history_response(rotate, NULL), true);
    struct window_node *root = fixture.view.root;
    size_t outstanding = legacy_allocation_test_outstanding();

    legacy_allocation_test_fail_at(1);
    TEST_CHECK(message_test_layout_history_response(snapshot, "could not allocate snapshot storage"), true);
    legacy_allocation_test_reset();
    TEST_CHECK(legacy_allocation_test_outstanding(), outstanding);
    for (size_t i = 1; i <= 4; ++i) {
        legacy_allocation_test_fail_at(i);
        TEST_CHECK(message_test_layout_history_response(restore, "could not allocate a replacement layout"), true);
        legacy_allocation_test_reset();
        TEST_CHECK(fixture.view.root, root);
        TEST_CHECK(fixture.view.root->split, SPLIT_X);
        TEST_CHECK(legacy_allocation_test_outstanding(), outstanding);
    }
    TEST_CHECK(message_test_layout_history_response(restore, NULL), true);
    TEST_CHECK(fixture.view.root->split, SPLIT_Y);
    TEST_CHECK(message_test_layout_history_response(undo, NULL), true);
    TEST_CHECK(fixture.view.root->split, SPLIT_X);
    TEST_CHECK(message_test_layout_history_response(snapshot, NULL), true);
    TEST_CHECK(message_test_layout_history_response(undo, NULL), true);
    TEST_CHECK(fixture.view.root->split, SPLIT_Y);
    TEST_CHECK(message_test_layout_history_response(restore, NULL), true);
    TEST_CHECK(fixture.view.root->split, SPLIT_X);
});

TEST_FUNC(message_layout_history_named_snapshot_bound_never_evicts_a_live_checkpoint,
{
    MESSAGE_TEST_LAYOUT_FIXTURE;
    for (unsigned i = 0; i < LAYOUT_HISTORY_SNAPSHOT_LIMIT; ++i) {
        char name[32];
        snprintf(name, sizeof(name), "recovery-%u", i);
        TEST_CHECK(layout_history_take_snapshot(fixture.view.sid, name), LAYOUT_HISTORY_OK);
    }
    char extra[] = "--snapshot\0one-more\0";
    char replace[] = "--snapshot\0recovery-0\0";
    char restore[] = "--restore\0recovery-0\0";
    TEST_CHECK(message_test_layout_history_response(extra, "snapshot limit reached"), true);
    TEST_CHECK(message_test_layout_history_response(restore, NULL), true);
    TEST_CHECK(message_test_layout_history_response(replace, NULL), true);
    window_manager_remove_window(&g_window_manager, fixture.windows[1].id);
    TEST_CHECK(window_manager_add_window(&g_window_manager, &fixture.windows[1]), true);
    TEST_CHECK(message_test_layout_history_response(extra, NULL), true);
});

TEST_FUNC(message_layout_history_desktop_destruction_reclaims_only_deleted_space_snapshots,
{
    MESSAGE_TEST_LAYOUT_FIXTURE;
    TEST_OVERRIDE(g_event_loop, ((struct event_loop) {0}));
    TEST_OVERRIDE(g_display_manager, ((struct display_manager) { .current_display_id = 7 }));
    TEST_OVERRIDE(event_loop_topology_capture_test, topology_fixture_capture);
    TEST_OVERRIDE(event_loop_topology_postcommit_hook, topology_fixture_postcommit);
    TEST_OVERRIDE(g_space_manager.labels, NULL);
    TEST_OVERRIDE(g_signal_event[SIGNAL_SPACE_DESTROYED], NULL);
    table_remove(&g_space_manager.view, &fixture.view.sid);
    for (unsigned i = 0; i < array_count(fixture.windows); ++i) {
        table_remove(&g_window_manager.managed_window, &fixture.windows[i].id);
    }
    struct view *deleted = topology_fixture_view(98);
    struct view *detached = topology_fixture_view(99);
    struct view *remapped = topology_fixture_view(10);
    struct view *desktops[] = { deleted, detached, remapped };
    for (unsigned i = 0; i < array_count(desktops); ++i) {
        desktops[i]->layout = VIEW_BSP;
        table_add(&g_space_manager.view, &desktops[i]->sid, desktops[i]);
        TEST_CHECK(layout_history_take_snapshot(desktops[i]->sid, "saved"), LAYOUT_HISTORY_OK);
    }
    for (unsigned i = 3; i < LAYOUT_HISTORY_SNAPSHOT_LIMIT; ++i) {
        char name[32];
        snprintf(name, sizeof(name), "empty-%u", i);
        TEST_CHECK(layout_history_take_snapshot(98, name), LAYOUT_HISTORY_OK);
    }
    TEST_CHECK(layout_history_take_snapshot(10, "new"), LAYOUT_HISTORY_LIMIT);
    detached->declarative_identity.parent_did = 8;
    strlcpy(detached->declarative_identity.parent_display_uuid, "detached-display",
            sizeof(detached->declarative_identity.parent_display_uuid));
    detached->declarative_identity.fingerprint = declarative_space_identity_fingerprint(&detached->declarative_identity);
    // Destruction can arrive before creation of 20 with the same UUID as 10.
    EVENT_HANDLER_SLS_SPACE_DESTROYED((void *)(uintptr_t) 10, 0);
    TEST_CHECK(g_event_loop.topology_resync_pending, 1U);
    TEST_CHECK(layout_history_find_snapshot("space-A", "saved")->retired, false);
    g_event_loop.topology_resync_pending = 1;
    EVENT_HANDLER_SLS_SPACE_DESTROYED((void *)(uintptr_t) 99, 0);
    EVENT_HANDLER_SLS_SPACE_DESTROYED((void *)(uintptr_t) 98, 0);
    TEST_OVERRIDE(topology_fixture_fail_capture, true);
    TEST_CHECK(event_loop_recover_topology(&g_event_loop), false);
    TEST_CHECK(layout_history_snapshot_slot(), NULL);
    topology_fixture_fail_capture = false;
    TEST_CHECK(event_loop_consume_topology_resync(&g_event_loop), true);
    TEST_CHECK(space_manager_lookup_view(&g_space_manager, 20), remapped);
    TEST_CHECK(layout_history_find_snapshot("space-A", "saved")->retired, false);
    TEST_CHECK(layout_history_find_snapshot("space-B", "saved")->retired, false);
    TEST_CHECK(layout_history_find_snapshot("space-D", "saved")->retired, true);
    TEST_CHECK(layout_history_take_snapshot(20, "new"), LAYOUT_HISTORY_OK);
    table_for (struct view *owned, g_space_manager.view, {
        view_destroy(owned);
        legacy_allocation_free(owned);
    })
});

#include "placement_history.c"
#undef MESSAGE_TEST_LAYOUT_FIXTURE

static bool message_test_parse_rule_grid(char *grid)
{
    char buffer[256];
    int app_length = snprintf(buffer, sizeof(buffer), "app=.*");
    if (app_length <= 0 || app_length + 1 >= (int) sizeof(buffer)) return false;

    int grid_length = snprintf(buffer + app_length + 1, sizeof(buffer) - (size_t) app_length - 1, "grid=%s", grid);
    if (grid_length <= 0 || app_length + grid_length + 2 >= (int) sizeof(buffer)) return false;
    buffer[app_length + grid_length + 2] = '\0';

    char *message = buffer + app_length + 1;
    struct rule rule = {0};
    bool result = parse_rule(NULL, &message, &rule, message_test_token(buffer));
    rule_destroy(&rule);
    return result;
}

TEST_FUNC(message_utf8_ingress_validation,
{
    char malformed_label_bytes[] = { (char) 0xc0, (char) 0xaf, 0 };
    struct token malformed_label_token = {
        .text = malformed_label_bytes,
        .length = (int) sizeof(malformed_label_bytes) - 1
    };
    char *label = NULL;
    FILE *label_response = tmpfile();
    TEST_CHECK(label_response != NULL, true);
    if (label_response) {
        TEST_CHECK(parse_label(label_response, malformed_label_token, LABEL_SPACE, &label), false);
        TEST_CHECK(label == NULL, true);
        rewind(label_response);
        char response[512] = {0};
        size_t response_length = fread(response, 1, sizeof(response) - 1, label_response);
        fclose(label_response);
        TEST_CHECK(strstr(response, "label is not valid UTF-8") != NULL, true);
        TEST_CHECK(memchr(response, 0xc0, response_length) == NULL, true);
        TEST_CHECK(memchr(response, 0xaf, response_length) == NULL, true);
    }

    char valid_label_bytes[] = { (char) 0xe6, (char) 0xb5, (char) 0x8b,
                                 (char) 0xe8, (char) 0xaf, (char) 0x95, 0 };
    TEST_CHECK(parse_label(NULL, message_test_token(valid_label_bytes), LABEL_SPACE, &label), true);
    TEST_CHECK(label != NULL, true);
    if (label) {
        TEST_CHECK(strcmp(label, valid_label_bytes), 0);
        free(label);
        label = NULL;
    }

    char malformed_rule[] = { 'a', 'p', 'p', '=', 'x', (char) 0xc0, (char) 0xaf, 0, 0 };
    char *rule_message = malformed_rule + sizeof(malformed_rule) - 2;
    struct rule rule = {0};
    FILE *rule_response = tmpfile();
    TEST_CHECK(rule_response != NULL, true);
    if (rule_response) {
        TEST_CHECK(parse_rule(rule_response, &rule_message, &rule, message_test_token(malformed_rule)), false);
        rewind(rule_response);
        char response[512] = {0};
        size_t response_length = fread(response, 1, sizeof(response) - 1, rule_response);
        fclose(rule_response);
        TEST_CHECK(strstr(response, "value is not valid UTF-8") != NULL, true);
        TEST_CHECK(memchr(response, 0xc0, response_length) == NULL, true);
        TEST_CHECK(memchr(response, 0xaf, response_length) == NULL, true);
    }
    rule_destroy(&rule);

    char valid_rule[] = "label=\xe6\xb5\x8b\xe8\xaf\x95\0app=.*\0";
    rule_message = valid_rule + strlen(valid_rule) + 1;
    memset(&rule, 0, sizeof(rule));
    TEST_CHECK(parse_rule(NULL, &rule_message, &rule, message_test_token(valid_rule)), true);
    TEST_CHECK(rule.label != NULL, true);
    if (rule.label) TEST_CHECK(strcmp(rule.label, valid_label_bytes), 0);
    rule_destroy(&rule);

    struct signal *original_signal_buffer = g_signal_event[SIGNAL_APPLICATION_LAUNCHED];
    int original_signal_count = buf_len(original_signal_buffer);
    char malformed_signal[] = "--add\0event=application_launched\0action=x\xc0\xaf\0label=utf8-malformed-signal\0";
    FILE *signal_response = tmpfile();
    TEST_CHECK(signal_response != NULL, true);
    if (signal_response) {
        handle_domain_signal(signal_response, message_test_token("signal"), malformed_signal);
        rewind(signal_response);
        char response[512] = {0};
        size_t response_length = fread(response, 1, sizeof(response) - 1, signal_response);
        fclose(signal_response);
        TEST_CHECK(strstr(response, "value is not valid UTF-8") != NULL, true);
        TEST_CHECK(memchr(response, 0xc0, response_length) == NULL, true);
        TEST_CHECK(memchr(response, 0xaf, response_length) == NULL, true);
    }
    TEST_CHECK(buf_len(g_signal_event[SIGNAL_APPLICATION_LAUNCHED]), original_signal_count);

    char valid_signal[] = "--add\0event=application_launched\0action=echo-\xe6\xb5\x8b\xe8\xaf\x95\0label=utf8-signal-\xe6\xb5\x8b\xe8\xaf\x95\0";
    char valid_signal_label[] = "utf8-signal-\xe6\xb5\x8b\xe8\xaf\x95";
    handle_domain_signal(NULL, message_test_token("signal"), valid_signal);
    TEST_CHECK(buf_len(g_signal_event[SIGNAL_APPLICATION_LAUNCHED]), original_signal_count + 1);
    if (buf_len(g_signal_event[SIGNAL_APPLICATION_LAUNCHED]) == original_signal_count + 1) {
        struct signal *signal = &g_signal_event[SIGNAL_APPLICATION_LAUNCHED][original_signal_count];
        TEST_CHECK(strcmp(signal->label, valid_signal_label), 0);
        TEST_CHECK(strcmp(signal->command, "echo-\xe6\xb5\x8b\xe8\xaf\x95"), 0);
    }
    TEST_CHECK(event_signal_remove(valid_signal_label), true);
    TEST_CHECK(buf_len(g_signal_event[SIGNAL_APPLICATION_LAUNCHED]), original_signal_count);
    if (!original_signal_buffer) {
        buf_free(g_signal_event[SIGNAL_APPLICATION_LAUNCHED]);
        g_signal_event[SIGNAL_APPLICATION_LAUNCHED] = NULL;
    }
});

static bool message_test_empty_scratchpad_inventory(struct application *application,
                                                     uint32_t **window_list, int *window_count)
{
    (void) application;
    *window_list = NULL;
    *window_count = 0;
    return true;
}

TEST_FUNC(message_scratchpad_recover_requires_no_window,
{
    TEST_OVERRIDE(window_manager_scratchpad_existing_application_window_list, message_test_empty_scratchpad_inventory);
    TEST_OVERRIDE(g_window_manager.focused_window_id, 0);
    char message[] = "--scratchpad\0recover\0";
    FILE *response = tmpfile();
    TEST_CHECK(response != NULL, true);
    if (response) {
        handle_domain_window(response, message_test_token("window"), message);
        TEST_CHECK(fseek(response, 0, SEEK_END), 0);
        TEST_CHECK(ftell(response), 0L);
        fclose(response);
    }
    TEST_RESTORE(window_manager_scratchpad_existing_application_window_list);
    TEST_RESTORE(g_window_manager.focused_window_id);
});

static char *message_test_string_copy_failure(char *value)
{
    (void) value;
    return NULL;
}

TEST_FUNC(message_rule_and_signal_allocation_failures_are_atomic,
{
    TEST_SAVE(message_string_copy);
    message_string_copy = message_test_string_copy_failure;

    char rule_wire[] = "app=^App$\0\0";
    char *rule_message = rule_wire + strlen(rule_wire) + 1;
    struct rule rule = {0};
    FILE *rule_response = tmpfile();
    TEST_CHECK(rule_response != NULL, true);
    if (rule_response) {
        TEST_CHECK(parse_rule(rule_response, &rule_message, &rule, message_test_token(rule_wire)), false);
        rewind(rule_response);
        char output[256] = {0};
        fread(output, 1, sizeof(output) - 1, rule_response);
        TEST_CHECK(strstr(output, "could not allocate value for key 'app'") != NULL, true);
        fclose(rule_response);
    }
    TEST_CHECK(rule.app == NULL, true);
    TEST_CHECK(rule_check_flag(&rule, RULE_APP_VALID), false);
    rule_destroy(&rule);

    struct signal *original_signal_buffer = g_signal_event[SIGNAL_APPLICATION_LAUNCHED];
    int original_signal_count = buf_len(original_signal_buffer);
    char signal_wire[] = "--add\0event=application_launched\0action=echo test\0";
    FILE *signal_response = tmpfile();
    TEST_CHECK(signal_response != NULL, true);
    if (signal_response) {
        handle_domain_signal(signal_response, message_test_token("signal"), signal_wire);
        rewind(signal_response);
        char output[256] = {0};
        fread(output, 1, sizeof(output) - 1, signal_response);
        TEST_CHECK(strstr(output, "could not allocate value for key 'action'") != NULL, true);
        fclose(signal_response);
    }
    TEST_CHECK(buf_len(g_signal_event[SIGNAL_APPLICATION_LAUNCHED]), original_signal_count);
    if (!original_signal_buffer) {
        buf_free(g_signal_event[SIGNAL_APPLICATION_LAUNCHED]);
        g_signal_event[SIGNAL_APPLICATION_LAUNCHED] = NULL;
    }

});

TEST_FUNC(message_rule_and_signal_buffer_growth_failures_are_atomic,
{
    struct rule *saved_rules = g_window_manager.rules;
    struct signal *saved_signals = g_signal_event[SIGNAL_APPLICATION_LAUNCHED];
    g_window_manager.rules = NULL;
    g_signal_event[SIGNAL_APPLICATION_LAUNCHED] = NULL;
    g_test_buffer_realloc_fail = true;

    char rule_wire[] = "--add\0app=^App$\0";
    FILE *rule_response = tmpfile();
    TEST_CHECK(rule_response != NULL, true);
    if (rule_response) {
        handle_domain_rule(rule_response, message_test_token("rule"), rule_wire);
        rewind(rule_response);
        char output[256] = {0};
        fread(output, 1, sizeof(output) - 1, rule_response);
        TEST_CHECK(strstr(output, "could not allocate rule storage") != NULL, true);
        fclose(rule_response);
    }
    TEST_CHECK(g_window_manager.rules == NULL, true);

    char signal_wire[] = "--add\0event=application_launched\0action=echo test\0";
    FILE *signal_response = tmpfile();
    TEST_CHECK(signal_response != NULL, true);
    if (signal_response) {
        handle_domain_signal(signal_response, message_test_token("signal"), signal_wire);
        rewind(signal_response);
        char output[256] = {0};
        fread(output, 1, sizeof(output) - 1, signal_response);
        TEST_CHECK(strstr(output, "could not allocate signal storage") != NULL, true);
        fclose(signal_response);
    }
    TEST_CHECK(g_signal_event[SIGNAL_APPLICATION_LAUNCHED] == NULL, true);

    g_test_buffer_realloc_fail = false;
    g_window_manager.rules = saved_rules;
    g_signal_event[SIGNAL_APPLICATION_LAUNCHED] = saved_signals;
})

TEST_FUNC(message_rule_and_signal_reject_duplicate_fields,
{
    char duplicate_rule[] = "app=first\0app=second\0";
    char *rule_message = duplicate_rule + strlen(duplicate_rule) + 1;
    struct rule rule = {0};
    FILE *rule_response = tmpfile();
    TEST_CHECK(rule_response != NULL, true);
    if (rule_response) {
        TEST_CHECK(parse_rule(rule_response, &rule_message, &rule, message_test_token(duplicate_rule)), false);
        rewind(rule_response);
        char output[256] = {0};
        fread(output, 1, sizeof(output) - 1, rule_response);
        TEST_CHECK(strstr(output, "duplicate key 'app'") != NULL, true);
        fclose(rule_response);
    }
    rule_destroy(&rule);

    struct signal *original_signal_buffer = g_signal_event[SIGNAL_APPLICATION_LAUNCHED];
    int original_signal_count = buf_len(original_signal_buffer);
    char duplicate_signal[] = "--add\0event=application_launched\0action=first\0action=second\0";
    FILE *signal_response = tmpfile();
    TEST_CHECK(signal_response != NULL, true);
    if (signal_response) {
        handle_domain_signal(signal_response, message_test_token("signal"), duplicate_signal);
        rewind(signal_response);
        char output[256] = {0};
        fread(output, 1, sizeof(output) - 1, signal_response);
        TEST_CHECK(strstr(output, "duplicate key 'action'") != NULL, true);
        fclose(signal_response);
    }
    TEST_CHECK(buf_len(g_signal_event[SIGNAL_APPLICATION_LAUNCHED]), original_signal_count);
    if (!original_signal_buffer) {
        buf_free(g_signal_event[SIGNAL_APPLICATION_LAUNCHED]);
        g_signal_event[SIGNAL_APPLICATION_LAUNCHED] = NULL;
    }
});

static char *message_test_repeat_pattern(const char *unit, size_t count)
{
    size_t unit_length = strlen(unit);
    if (!unit_length || count > (SIZE_MAX - 1) / unit_length) return NULL;
    char *pattern = malloc(unit_length * count + 1);
    if (!pattern) return NULL;
    char *cursor = pattern;
    for (size_t i = 0; i < count; ++i, cursor += unit_length) memcpy(cursor, unit, unit_length);
    *cursor = '\0';
    return pattern;
}

TEST_FUNC(message_regex_compilation_is_bounded,
{
    const char *accepted[] = {
        "", "^Finder$", "[[:alpha:]][^[:space:]]*", ".*foo.*bar.*", "(a?){255}", "(a{50}){50}"
    };
    for (int i = 0; i < array_count(accepted); ++i) {
        TEST_CHECK(pattern_cost(accepted[i]) <= PATTERN_COST_LIMIT, true);
    }

    size_t literal_length = DAEMON_MESSAGE_MAX_LENGTH - 64;
    char *literal = malloc(literal_length + 1);
    TEST_CHECK(literal != NULL, true);
    if (literal) {
        memset(literal, 'a', literal_length);
        literal[literal_length] = '\0';
        TEST_CHECK(pattern_cost(literal) <= PATTERN_COST_LIMIT, true);
        free(literal);
    }

    const char *nested = "((a{255}){255}){255}";
    TEST_CHECK(pattern_cost(nested) > PATTERN_COST_LIMIT, true);
    char *optional = message_test_repeat_pattern("a?", 5000);
    TEST_CHECK(optional != NULL, true);
    if (optional) TEST_CHECK(pattern_cost(optional) > PATTERN_COST_LIMIT, true);

    regex_t regex = {0};
    TEST_CHECK(pattern_compile(&regex, "^(alpha|beta)+$") == PATTERN_COMPILE_OK, true);
    regfree(&regex);
    TEST_CHECK(pattern_compile(&regex, "(") == PATTERN_COMPILE_INVALID, true);
    if (optional) TEST_CHECK(pattern_compile(&regex, optional) == PATTERN_COMPILE_TOO_COMPLEX, true);

    FILE *response = tmpfile();
    TEST_CHECK(response != NULL, true);
    if (response && optional) {
        TEST_CHECK(message_compile_pattern(response, &regex, "app", optional), false);
        rewind(response);
        char output[256] = {0};
        fread(output, 1, sizeof(output) - 1, response);
        TEST_CHECK(strstr(output, "regex pattern for key 'app' is too complex") != NULL, true);
        fclose(response);
    } else if (response) {
        fclose(response);
    }
    free(optional);
});

struct message_reload_test_context
{
    FILE *response;
};

static size_t message_space_lifecycle_create_calls;
static size_t message_space_lifecycle_destroy_calls;
static uint64_t message_space_lifecycle_active(void) { return 11; }
static enum space_op_error message_space_lifecycle_create(uint64_t sid)
{
    ++message_space_lifecycle_create_calls;
    return sid == 11 ? SPACE_OP_ERROR_SUCCESS : SPACE_OP_ERROR_MISSING_SRC;
}
static enum space_op_error message_space_lifecycle_destroy(uint64_t sid)
{
    ++message_space_lifecycle_destroy_calls;
    return sid == 11 ? SPACE_OP_ERROR_SUCCESS : SPACE_OP_ERROR_MISSING_SRC;
}

static bool message_test_reload_on_worker(void *context)
{
    struct message_reload_test_context *test = context;
    char exact[] = "reload\0";
    handle_domain_config(test->response, message_test_token("config"), exact);
    return true;
}

TEST_FUNC(declarative_reload_grammar_rejects_scoped_trailing_and_mixed_before_mutation,
{
    TEST_SAVE(g_verbose);
    int saved_window_gap = g_space_manager.window_gap;
    enum ffm_mode saved_ffm = g_window_manager.configured_ffm_mode;
    struct rule *saved_rules = g_window_manager.rules;
    struct bucket **saved_views = g_space_manager.view.buckets;
    struct bucket **saved_managed = g_window_manager.managed_window.buckets;
    struct declarative_runtime_cell saved_runtime =
        g_declarative_runtime_state.global[DECLARATIVE_CONFIG_WINDOW_GAP];
    struct menu_bar_settings saved_menu = menu_bar_manager_settings();
    int saved_mouse_modifier = g_mouse_state.modifier;
    uint64_t saved_generation = declarative_installed_generation();
    g_verbose = false;
    char scoped[] = "--space\0focused\0reload\0";
    char trailing[] = "reload\0trailing\0";
    char mixed_before[] = "debug_output\0on\0reload\0";
    char mixed_after[] = "reload\0debug_output\0on\0";
    char *invalid_messages[] = { scoped, trailing, mixed_before, mixed_after };

    for (size_t i = 0; i < array_count(invalid_messages); ++i) {
        FILE *response = tmpfile();
        TEST_CHECK(response != NULL, true);
        if (!response) continue;
        handle_domain_config(response, message_test_token("config"), invalid_messages[i]);
        rewind(response);
        char output[256] = {0};
        fread(output, 1, sizeof(output) - 1, response);
        fclose(response);
        TEST_CHECK(output[0], FAILURE_MESSAGE[0]);
        if (i != 0) TEST_CHECK(strstr(output, "must be unscoped") != NULL, true);
        TEST_CHECK(g_verbose, false);
        TEST_CHECK(g_space_manager.window_gap, saved_window_gap);
        TEST_CHECK(g_window_manager.configured_ffm_mode, saved_ffm);
        TEST_CHECK(g_window_manager.rules, saved_rules);
        TEST_CHECK(g_space_manager.view.buckets, saved_views);
        TEST_CHECK(g_window_manager.managed_window.buckets, saved_managed);
        TEST_CHECK(g_declarative_runtime_state.global[DECLARATIVE_CONFIG_WINDOW_GAP].present,
                   saved_runtime.present);
        TEST_CHECK(g_declarative_runtime_state.global[DECLARATIVE_CONFIG_WINDOW_GAP].source,
                   saved_runtime.source);
        TEST_CHECK(menu_bar_manager_settings().enabled, saved_menu.enabled);
        TEST_CHECK(menu_bar_manager_settings().style, saved_menu.style);
        TEST_CHECK(g_mouse_state.modifier, saved_mouse_modifier);
        TEST_CHECK(declarative_installed_generation(), saved_generation);
    }

    // Own the lookup fixture instead of relying on a previous test's table.
    struct table saved_label_views = g_space_manager.view;
    struct space_label *saved_labels = g_space_manager.labels;
    g_space_manager.view = (struct table) {0};
    table_init(&g_space_manager.view, 4, hash_view, compare_view);
    g_space_manager.labels = NULL;
    uint64_t reload_label_sid = UINT64_MAX - 109;
    struct view reload_label_view = { .sid = reload_label_sid, .split_type = SPLIT_AUTO };
    table_add(&g_space_manager.view, &reload_label_sid, &reload_label_view);
    space_manager_set_label_for_space(&g_space_manager, reload_label_sid, strdup("reload"));
    char label_query[] = "--space\0reload\0split_type\0";
    FILE *label_response = tmpfile();
    TEST_CHECK(label_response != NULL, true);
    if (label_response) {
        handle_domain_config(label_response, message_test_token("config"), label_query);
        rewind(label_response);
        char output[64] = {0};
        fread(output, 1, sizeof(output) - 1, label_response);
        TEST_CHECK(strcmp(output, "auto\n"), 0);
        fclose(label_response);
    }
    char label_mutation[] = "--space\0reload\0split_type\0horizontal\0";
    handle_domain_config(NULL, message_test_token("config"), label_mutation);
    TEST_CHECK(reload_label_view.split_type, SPLIT_X);
    space_manager_remove_label_for_space(&g_space_manager, reload_label_sid);
    table_remove(&g_space_manager.view, &reload_label_sid);
    table_free(&g_space_manager.view);
    g_space_manager.view = saved_label_views;
    buf_free(g_space_manager.labels);
    g_space_manager.labels = saved_labels;

    TEST_SAVE(g_event_loop);
    g_event_loop = (struct event_loop) {0};
    declarative_install_test_set_generation(UINT64_MAX);
    FILE *exact_response = tmpfile();
    TEST_CHECK(exact_response != NULL, true);
    if (exact_response) {
        struct message_reload_test_context exact = { .response = exact_response };
        TEST_CHECK(event_loop_begin_bootstrap(&g_event_loop, message_test_reload_on_worker, &exact), true);
        event_loop_end(&g_event_loop);
        rewind(exact_response);
        unsigned char marker = 0;
        TEST_CHECK(fread(&marker, 1, 1, exact_response), 1UL);
        TEST_CHECK(marker, (unsigned char) FAILURE_MESSAGE[0]);
        fclose(exact_response);
    }
    TEST_CHECK(declarative_installed_generation(), UINT64_MAX);
    declarative_install_test_set_generation(0);
});

TEST_FUNC(message_space_create_destroy_success_requests_one_reconcile,
{
    TEST_SAVE(g_event_loop);
    TEST_SAVE(g_menu_bar_manager);
    __auto_type saved_active = message_space_active;
    __auto_type saved_add = message_space_add;
    __auto_type saved_destroy = message_space_destroy;
    g_event_loop = (struct event_loop) {0};
    g_menu_bar_manager = (struct menu_bar_manager_state) {0};
    declarative_install_test_set_generation(1);
    TEST_CHECK(event_queue_init(&g_event_loop.queue, 4), true);
    char semaphore_name[64];
    snprintf(semaphore_name, sizeof(semaphore_name), "/yabai_message_lifecycle_%d", getpid());
    g_event_loop.semaphore = sem_open(semaphore_name, O_CREAT, 0600, 0);
    sem_unlink(semaphore_name);
    pthread_mutex_init(&g_event_loop.producer_lock, NULL);
    pthread_cond_init(&g_event_loop.producer_cond, NULL);
    g_event_loop.producer_sync_initialized = true;
    __atomic_store_n(&g_event_loop.producer_admission, EVENT_LOOP_ADMISSION_OPEN, __ATOMIC_RELEASE);
    message_space_active = message_space_lifecycle_active;
    message_space_add = message_space_lifecycle_create;
    message_space_destroy = message_space_lifecycle_destroy;
    message_space_lifecycle_create_calls = 0;
    message_space_lifecycle_destroy_calls = 0;

    TEST_OVERRIDE(g_space_manager.labels, NULL);
    char missing[] = "missing-label\0--destroy\0";
    handle_domain_space(NULL, message_test_token("space"), missing);
    TEST_CHECK(message_space_lifecycle_destroy_calls, 0U);
    TEST_CHECK(g_event_loop.queue.count, 0U);

    char create[] = "--create\0";
    char destroy[] = "--destroy\0";
    handle_domain_space(NULL, message_test_token("space"), create);
    handle_domain_space(NULL, message_test_token("space"), destroy);
    TEST_CHECK(message_space_lifecycle_create_calls, 1U);
    TEST_CHECK(message_space_lifecycle_destroy_calls, 1U);
    TEST_CHECK(declarative_reload_test_reconcile_reservation(), 1U);
    TEST_CHECK(g_event_loop.queue.count, 1U);

    struct event event = {0};
    TEST_CHECK(event_queue_pop(&g_event_loop.queue, &event), true);
    declarative_reload_test_clear_reconcile_reservation();
    event_loop_close_producer_admission(&g_event_loop);
    pthread_cond_destroy(&g_event_loop.producer_cond);
    pthread_mutex_destroy(&g_event_loop.producer_lock);
    sem_close(g_event_loop.semaphore);
    event_queue_destroy(&g_event_loop.queue);
    message_space_active = saved_active;
    message_space_add = saved_add;
    message_space_destroy = saved_destroy;
    declarative_install_test_set_generation(0);
});

TEST_FUNC(message_stack_index_token_boundaries,
{
    int index;
    struct token invalid_length = { .text = "1", .length = -1 };
    struct token missing_text = { .text = NULL, .length = 1 };
    TEST_CHECK(token_is_positive_integer(invalid_length, &index), false);
    TEST_CHECK(token_is_positive_integer(missing_text, &index), false);
    TEST_CHECK(token_is_positive_integer(message_test_token(""), &index), false);
    TEST_CHECK(token_is_positive_integer(message_test_token("+1"), &index), false);
    TEST_CHECK(token_is_positive_integer(message_test_token("-1"), &index), false);
    TEST_CHECK(token_is_positive_integer(message_test_token("2147483648"), &index), false);
    TEST_CHECK(token_is_positive_integer(message_test_token("2147483647"), &index), true);
    TEST_CHECK(index, INT_MAX);
});

TEST_FUNC(message_numeric_token_boundaries,
{
    struct token_value value = token_to_value(message_test_token("2147483647"));
    TEST_CHECK(value.type, TOKEN_TYPE_INT);
    TEST_CHECK(value.int_value, INT_MAX);

    value = token_to_value(message_test_token("-2147483648"));
    TEST_CHECK(value.type, TOKEN_TYPE_INT);
    TEST_CHECK(value.int_value, INT_MIN);

    value = token_to_value(message_test_token("2147483648"));
    TEST_CHECK(value.type, TOKEN_TYPE_UNKNOWN);
    value = token_to_value(message_test_token("-2147483649"));
    TEST_CHECK(value.type, TOKEN_TYPE_UNKNOWN);

    value = token_to_value(message_test_token("-1"));
    TEST_CHECK(value.type, TOKEN_TYPE_INT);
    TEST_CHECK(value.int_value, -1);

    float real;
    value = token_to_value(message_test_token("1"));
    TEST_CHECK(token_value_to_float(value, &real), true);
    TEST_CHECK(real == 1.0f, true);

    value = token_to_value(message_test_token("-2.5"));
    TEST_CHECK(value.type, TOKEN_TYPE_FLOAT);
    TEST_CHECK(value.float_value == -2.5f, true);

    value = token_to_value(message_test_token("nan"));
    TEST_CHECK(value.type, TOKEN_TYPE_STRING);

    value = token_to_value(message_test_token("inf"));
    TEST_CHECK(value.type, TOKEN_TYPE_STRING);

    value = token_to_value(message_test_token("1e999"));
    TEST_CHECK(value.type, TOKEN_TYPE_STRING);
});

TEST_FUNC(event_signal_pool_drops_records_when_full_without_overwriting,
{
    enum signal_type type = SIGNAL_DOCK_DID_RESTART;
    struct memory_pool saved_storage = g_signal_storage;
    struct signal *saved_signals = g_signal_event[type];
    size_t record_size = sizeof(struct event_signal);
    uint64_t sentinel_value = 0xfeedfacecafebeefULL;
    uint8_t *storage = calloc(1, record_size + sizeof(sentinel_value));
    TEST_CHECK(storage != NULL, true);
    if (storage) {
        memcpy(storage + record_size, &sentinel_value, sizeof(sentinel_value));
        g_signal_storage = (struct memory_pool) { .memory = storage, .size = record_size, .used = 0 };
        g_signal_event[type] = NULL;
        buf_push(g_signal_event[type], ((struct signal) {0}));

        event_signal_push(type, NULL);
        TEST_CHECK(g_signal_storage.used, record_size);
        TEST_CHECK(((struct event_signal *) storage)->type, type);

        event_signal_push(type, NULL);
        TEST_CHECK(g_signal_storage.used, record_size);
        uint64_t sentinel_after = 0;
        memcpy(&sentinel_after, storage + record_size, sizeof(sentinel_after));
        TEST_CHECK(sentinel_after, sentinel_value);

        buf_free(g_signal_event[type]);
        g_signal_event[type] = saved_signals;
        g_signal_storage = saved_storage;
        free(storage);
    }
});

TEST_FUNC(event_signal_keyboard_mode_preserves_maximum_multibyte_name,
    struct event_signal record = {0};
    TEST_OVERRIDE(g_signal_storage, ((struct memory_pool) { .memory = &record, .size = sizeof(record) }));
    TEST_OVERRIDE(g_signal_event[SIGNAL_KEYBOARD_MODE_CHANGED], NULL);
    TEST_CHECK(buf_try_push(g_signal_event[SIGNAL_KEYBOARD_MODE_CHANGED], ((struct signal) {0})), true);
    char name[DECLARATIVE_CONFIG_MAX_KEY_BYTES + 1];
    memset(name, 'x', sizeof(name) - 3);
    memcpy(name + sizeof(name) - 3, "\xc3\xa9", 3);
    ts_reset();
    event_signal_push(SIGNAL_KEYBOARD_MODE_CHANGED, name);
    TEST_CHECK(record.arg_value[0] && strcmp(record.arg_value[0], name) == 0, true);
    buf_free(g_signal_event[SIGNAL_KEYBOARD_MODE_CHANGED]);
    ts_reset();
)

TEST_FUNC(event_signal_identifiers_preserve_full_unsigned_domains,
{
    bool temp_storage_ready = test_temp_storage_ensure(KILOBYTES(8));
    TEST_CHECK(temp_storage_ready, true);
    if (!temp_storage_ready) return result;

    enum signal_type display_type = SIGNAL_DISPLAY_REMOVED;
    enum signal_type space_type = SIGNAL_SPACE_DESTROYED;
    struct memory_pool saved_storage = g_signal_storage;
    struct signal *saved_display_signals = g_signal_event[display_type];
    struct signal *saved_space_signals = g_signal_event[space_type];
    struct event_signal storage = {0};
    g_signal_storage = (struct memory_pool) {
        .memory = &storage, .size = sizeof(storage), .used = 0
    };
    g_signal_event[display_type] = NULL;
    g_signal_event[space_type] = NULL;
    TEST_CHECK(buf_try_push(g_signal_event[display_type], ((struct signal) {0})), true);
    TEST_CHECK(buf_try_push(g_signal_event[space_type], ((struct signal) {0})), true);

    ts_reset();
    event_signal_push(display_type, (void *)(uintptr_t)UINT32_MAX);
    TEST_CHECK(storage.arg_value[0] != NULL, true);
    if (storage.arg_value[0]) TEST_CHECK(strcmp(storage.arg_value[0], "4294967295"), 0);

    memset(&storage, 0, sizeof(storage));
    g_signal_storage.used = 0;
    ts_reset();
    event_signal_push(space_type, (void *)(uintptr_t)UINT64_MAX);
    TEST_CHECK(storage.arg_value[0] != NULL, true);
    if (storage.arg_value[0]) TEST_CHECK(strcmp(storage.arg_value[0], "18446744073709551615"), 0);

    buf_free(g_signal_event[display_type]);
    buf_free(g_signal_event[space_type]);
    g_signal_event[display_type] = saved_display_signals;
    g_signal_event[space_type] = saved_space_signals;
    g_signal_storage = saved_storage;
    ts_reset();
})

TEST_FUNC(event_signal_dispatch_uses_isolated_spawn_environment_and_descriptors,
{
    int descriptor = open("/dev/null", O_RDONLY);
    TEST_CHECK(descriptor >= 0, true);
    if (descriptor < 0) return result;

    TEST_CHECK(setenv("YABAI_TEST_SIGNAL_VALUE", "parent", 1), 0);
    struct event_signal event = {0};
    event.arg_name[0] = "YABAI_TEST_SIGNAL_VALUE";
    event.arg_value[0] = "event value";
    event.arg_name[1] = "YABAI_TEST_SIGNAL_EQUALS";
    event.arg_value[1] = "left=right";

    char command[256];
    snprintf(command, sizeof(command),
             "[ \"$YABAI_TEST_SIGNAL_VALUE\" = 'event value' ] && "
             "[ \"$YABAI_TEST_SIGNAL_EQUALS\" = 'left=right' ] && "
             "[ -e /dev/fd/1 ] && [ -e /dev/fd/2 ] && [ ! -e /dev/fd/%d ]",
             descriptor);
    pid_t child = -1;
    TEST_CHECK(event_signal_spawn_command(command, &event, &child), 0);
    if (child > 0) {
        int status = 0;
        while (waitpid(child, &status, 0) == -1 && errno == EINTR) {}
        TEST_CHECK(WIFEXITED(status), true);
        TEST_CHECK(WEXITSTATUS(status), 0);
    }
    TEST_CHECK(strcmp(getenv("YABAI_TEST_SIGNAL_VALUE"), "parent"), 0);
    unsetenv("YABAI_TEST_SIGNAL_VALUE");
    close(descriptor);
});

enum signal_spawn_test_stage {
    SIGNAL_SPAWN_TEST_ACTIONS,
    SIGNAL_SPAWN_TEST_ATTRIBUTES,
    SIGNAL_SPAWN_TEST_DUP_STDIN,
    SIGNAL_SPAWN_TEST_DUP_STDOUT,
    SIGNAL_SPAWN_TEST_DUP_STDERR,
    SIGNAL_SPAWN_TEST_FLAGS,
    SIGNAL_SPAWN_TEST_SPAWN
};
static enum signal_spawn_test_stage signal_spawn_test_stage;
static int signal_spawn_test_error;
static int signal_spawn_test_calls;

static int signal_spawn_test_actions_init(posix_spawn_file_actions_t *actions)
{
    return signal_spawn_test_stage == SIGNAL_SPAWN_TEST_ACTIONS ? signal_spawn_test_error :
           posix_spawn_file_actions_init(actions);
}

static int signal_spawn_test_attributes_init(posix_spawnattr_t *attributes)
{
    return signal_spawn_test_stage == SIGNAL_SPAWN_TEST_ATTRIBUTES ? signal_spawn_test_error :
           posix_spawnattr_init(attributes);
}

static int signal_spawn_test_adddup2(posix_spawn_file_actions_t *actions, int source, int destination)
{
    return (int) signal_spawn_test_stage == SIGNAL_SPAWN_TEST_DUP_STDIN + source ? signal_spawn_test_error :
           posix_spawn_file_actions_adddup2(actions, source, destination);
}

static int signal_spawn_test_setflags(posix_spawnattr_t *attributes, short flags)
{
    return signal_spawn_test_stage == SIGNAL_SPAWN_TEST_FLAGS ? signal_spawn_test_error :
           posix_spawnattr_setflags(attributes, flags);
}

static int signal_spawn_test_spawn(pid_t *child, const char *path, const posix_spawn_file_actions_t *actions,
                                   const posix_spawnattr_t *attributes, char *const *arguments, char *const *environment)
{
    (void) child; (void) path; (void) actions; (void) attributes; (void) arguments; (void) environment;
    ++signal_spawn_test_calls;
    errno = EIO; // POSIX spawn errors are returned directly, not through errno.
    return signal_spawn_test_error;
}

TEST_FUNC(event_signal_spawn_reports_validation_setup_and_spawn_errors,
{
    TEST_OVERRIDE(event_signal_actions_init, signal_spawn_test_actions_init);
    TEST_OVERRIDE(event_signal_attributes_init, signal_spawn_test_attributes_init);
    TEST_OVERRIDE(event_signal_actions_adddup2, signal_spawn_test_adddup2);
    TEST_OVERRIDE(event_signal_attributes_setflags, signal_spawn_test_setflags);
    TEST_OVERRIDE(event_signal_spawn, signal_spawn_test_spawn);

    const int errors[] = { ENOMEM, ENOMEM, EBADF, EBADF, EBADF, EINVAL, EAGAIN };
    for (int i = 0; i < array_count(errors); ++i) {
        signal_spawn_test_stage = (enum signal_spawn_test_stage) i;
        signal_spawn_test_error = errors[i];
        signal_spawn_test_calls = 0;
        pid_t child = 999;
        TEST_CHECK(event_signal_spawn_command("private-command", NULL, &child), errors[i]);
        TEST_CHECK(child, -1);
        TEST_CHECK(signal_spawn_test_calls, i == SIGNAL_SPAWN_TEST_SPAWN ? 1 : 0);
    }

    signal_spawn_test_calls = 0;
    pid_t child = 999;
    TEST_CHECK(event_signal_spawn_command(NULL, NULL, &child), EINVAL);
    TEST_CHECK(child, -1);
    struct event_signal event = { .arg_name = { "PRIVATE_ENV" } };
    TEST_CHECK(event_signal_spawn_command("private-command", &event, &child), EINVAL);
    char oversized[256];
    memset(oversized, 's', sizeof(oversized) - 1);
    oversized[sizeof(oversized) - 1] = '\0';
    event.arg_value[0] = oversized;
    TEST_CHECK(event_signal_spawn_command("private-command", &event, &child), E2BIG);
    TEST_CHECK(child, -1);
    TEST_CHECK(signal_spawn_test_calls, 0);

    TEST_RESTORE(event_signal_actions_init);
    TEST_RESTORE(event_signal_attributes_init);
    TEST_RESTORE(event_signal_actions_adddup2);
    TEST_RESTORE(event_signal_attributes_setflags);
    TEST_RESTORE(event_signal_spawn);
});

static int signal_dispatch_test_spawn(pid_t *child, const char *path, const posix_spawn_file_actions_t *actions,
                                      const posix_spawnattr_t *attributes, char *const *arguments, char *const *environment)
{
    (void) path; (void) actions; (void) attributes; (void) arguments; (void) environment;
    int attempt = signal_spawn_test_calls++;
    errno = EIO;
    if (attempt == 0) return EAGAIN;
    if (attempt == 2) return ENOENT;
    *child = 42;
    return 0;
}

TEST_FUNC(event_signal_flush_warns_without_private_data_and_continues,
{
    FILE *diagnostic = tmpfile();
    TEST_CHECK(diagnostic != NULL, true);
    if (!diagnostic) return result;
    fflush(stderr);
    int saved_stderr = dup(STDERR_FILENO);
    TEST_CHECK(saved_stderr >= 0, true);
    if (saved_stderr < 0) { fclose(diagnostic); return result; }
    int redirected = dup2(fileno(diagnostic), STDERR_FILENO);
    TEST_CHECK(redirected, STDERR_FILENO);
    if (redirected < 0) { close(saved_stderr); fclose(diagnostic); return result; }

    enum signal_type type = SIGNAL_DOCK_DID_RESTART;
    TEST_SAVE(g_signal_storage);
    struct signal *saved_signals = g_signal_event[type];
    TEST_SAVE(event_signal_spawn);
    TEST_SAVE(g_verbose);
    struct event_signal event = {
        .type = type,
        .arg_name = { "PRIVATE_ENV" },
        .arg_value = { "private-value" }
    };
    g_signal_storage = (struct memory_pool) { .memory = &event, .size = sizeof(event), .used = sizeof(event) };
    g_signal_event[type] = NULL;
    for (int i = 0; i < 3; ++i) {
        buf_push(g_signal_event[type], ((struct signal) { .command = "private-command", .label = "private-label" }));
    }
    event_signal_spawn = signal_dispatch_test_spawn;
    signal_spawn_test_calls = 0;
    g_verbose = false;
    event_signal_flush();
    TEST_CHECK(signal_spawn_test_calls, 3);
    TEST_CHECK(g_signal_storage.used, 0ULL);
    event_signal_flush();
    TEST_CHECK(signal_spawn_test_calls, 3);

    fflush(stderr);
    TEST_CHECK(dup2(saved_stderr, STDERR_FILENO), STDERR_FILENO);
    close(saved_stderr);
    rewind(diagnostic);
    char output[1024] = {0};
    fread(output, 1, sizeof(output) - 1, diagnostic);
    fclose(diagnostic);
    char expected[1024];
    snprintf(expected, sizeof(expected),
             "event_signal_flush: could not spawn dock_did_restart subscriber 0: %s (%d)\n"
             "event_signal_flush: could not spawn dock_did_restart subscriber 2: %s (%d)\n",
             strerror(EAGAIN), EAGAIN, strerror(ENOENT), ENOENT);
    TEST_CHECK(strcmp(output, expected), 0);
    TEST_CHECK(strstr(output, "private-") == NULL, true);
    TEST_CHECK(strstr(output, "PRIVATE_ENV") == NULL, true);
    buf_free(g_signal_event[type]);
    g_signal_event[type] = saved_signals;
});

TEST_FUNC(message_hexadecimal_token_boundaries,
{
    uint32_t u32_value;
    TEST_CHECK(token_is_hexadecimal(message_test_token("0x"), &u32_value), false);
    TEST_CHECK(token_is_hexadecimal(message_test_token("0xG"), &u32_value), false);

    struct token_value value = token_to_value(message_test_token("0xFFFFFFFF"));
    TEST_CHECK(value.type, TOKEN_TYPE_U32);
    TEST_CHECK(value.u32_value, UINT32_MAX);

    value = token_to_value(message_test_token("0x100000000"));
    TEST_CHECK(value.type, TOKEN_TYPE_UNKNOWN);

    value = token_to_value(message_test_token("0x80FFAA00"));
    TEST_CHECK(value.type, TOKEN_TYPE_U32);
    TEST_CHECK(value.u32_value, 0x80FFAA00U);
});

TEST_FUNC(message_duration_values_must_be_finite_and_nonnegative,
{
    float saved_duration = g_window_manager.window_opacity_duration;
    struct declarative_runtime_cell saved_ownership =
        g_declarative_runtime_state.global[DECLARATIVE_CONFIG_OPACITY_DURATION];
    const char *invalid[] = { "-0.25", "nan", "inf", "2147483.75", "2147484" };

    for (int i = 0; i < array_count(invalid); ++i) {
        size_t value_length = strlen(invalid[i]);
        char message[sizeof("window_opacity_duration") + value_length + 2];
        memset(message, 0, sizeof(message));
        memcpy(message, "window_opacity_duration", sizeof("window_opacity_duration"));
        memcpy(message + sizeof("window_opacity_duration"), invalid[i], value_length);
        FILE *rsp = tmpfile();
        TEST_CHECK(rsp != NULL, true);
        if (rsp) {
            handle_domain_config(rsp, message_test_token("config"), message);
            rewind(rsp);
            char output[256] = {0};
            fread(output, 1, sizeof(output) - 1, rsp);
            fclose(rsp);
            char expected[256];
            snprintf(expected, sizeof(expected), FAILURE_MESSAGE "unknown value '%s' given to command 'window_opacity_duration' for domain 'config'\n", invalid[i]);
            TEST_CHECK(strcmp(output, expected), 0);
        }
        TEST_CHECK(g_window_manager.window_opacity_duration == saved_duration, true);
        TEST_CHECK(memcmp(&g_declarative_runtime_state.global[DECLARATIVE_CONFIG_OPACITY_DURATION],
                          &saved_ownership, sizeof(saved_ownership)), 0);
    }

    TEST_CHECK(sa_opacity_duration_is_safe(2147483.5f), true);
    TEST_CHECK(sa_opacity_duration_is_safe(2147483.75f), false);
    g_window_manager.window_opacity_duration = saved_duration;
    g_declarative_runtime_state.global[DECLARATIVE_CONFIG_OPACITY_DURATION] = saved_ownership;
});

TEST_FUNC(message_window_grid_numeric_validation,
{
    unsigned r, c, x, y, w, h;
    TEST_CHECK(parse_window_grid_command("1:2:3:4:5:6", &r, &c, &x, &y, &w, &h), true);
    TEST_CHECK(r, 1U);
    TEST_CHECK(c, 2U);
    TEST_CHECK(x, 3U);
    TEST_CHECK(y, 4U);
    TEST_CHECK(w, 5U);
    TEST_CHECK(h, 6U);

    TEST_CHECK(parse_window_grid_command("0:2:3:4:5:6", &r, &c, &x, &y, &w, &h), false);
    TEST_CHECK(parse_window_grid_command("1:0:3:4:5:6", &r, &c, &x, &y, &w, &h), false);
    TEST_CHECK(parse_window_grid_command("-1:2:3:4:5:6", &r, &c, &x, &y, &w, &h), false);
    TEST_CHECK(parse_window_grid_command("1:2:3:4:5:6:7", &r, &c, &x, &y, &w, &h), false);
    TEST_CHECK(parse_window_grid_command("1:2::4:5:6", &r, &c, &x, &y, &w, &h), false);
    TEST_CHECK(parse_window_grid_command("4294967296:2:3:4:5:6", &r, &c, &x, &y, &w, &h), false);
});

TEST_FUNC(message_rule_grid_numeric_validation,
{
    TEST_CHECK(message_test_parse_rule_grid("1:2:3:4:5:6"), true);
    TEST_CHECK(message_test_parse_rule_grid("0:2:3:4:5:6"), false);
    TEST_CHECK(message_test_parse_rule_grid("1:0:3:4:5:6"), false);
    TEST_CHECK(message_test_parse_rule_grid("-1:2:3:4:5:6"), false);
    TEST_CHECK(message_test_parse_rule_grid("1:2:3:4:5:6:7"), false);
    TEST_CHECK(message_test_parse_rule_grid("1:2::4:5:6"), false);
    TEST_CHECK(message_test_parse_rule_grid("4294967296:2:3:4:5:6"), false);
});

TEST_FUNC(message_direct_opacity_numeric_validation,
{
    struct opacity_case { const char *value; bool valid; } cases[] = {
        { "0", true }, { "1", true }, { "0.5", true },
        { "-0.01", false }, { "1.01", false },
        { "nan", false }, { "inf", false }, { "1e999", false }
    };
    for (size_t i = 0; i < array_count(cases); ++i) {
        float opacity = -1.0f;
        TEST_CHECK(parse_window_opacity_token(message_test_token((char *) cases[i].value), &opacity), cases[i].valid);
    }
});

TEST_FUNC(message_rule_opacity_numeric_validation,
{
    float opacity;
    TEST_CHECK(parse_rule_opacity("0", &opacity), true);
    TEST_CHECK(opacity == 0.0f, true);
    TEST_CHECK(parse_rule_opacity("0.5", &opacity), true);
    TEST_CHECK(opacity == 0.5f, true);
    TEST_CHECK(parse_rule_opacity("1", &opacity), true);
    TEST_CHECK(opacity == 1.0f, true);

    char *invalid[] = { "-0.1", "1.1", "nan", "inf", "1e-1000", "0.5junk", "0.5:1", "" };
    for (int i = 0; i < array_count(invalid); ++i) {
        TEST_CHECK(parse_rule_opacity(invalid[i], &opacity), false);
    }
});

TEST_FUNC(message_external_bar_parser_is_strict,
{
    enum external_bar_mode mode;
    int top, bottom;

    TEST_CHECK(parse_external_bar_command("main:2147483647:-2147483648", &mode, &top, &bottom), true);
    TEST_CHECK(mode, EXTERNAL_BAR_MAIN);
    TEST_CHECK(top, INT_MAX);
    TEST_CHECK(bottom, INT_MIN);
    TEST_CHECK(parse_external_bar_command("all:+12:-34", &mode, &top, &bottom), true);
    TEST_CHECK(mode, EXTERNAL_BAR_ALL);
    TEST_CHECK(parse_external_bar_command("off:0:0", &mode, &top, &bottom), true);
    TEST_CHECK(mode, EXTERNAL_BAR_OFF);

    char *invalid[] = {
        "unknown:1:2", "main:1", "main:1:2:3", "main:1:2junk",
        "main:2147483648:0", "main:-2147483649:0"
    };
    for (int i = 0; i < array_count(invalid); ++i) {
        TEST_CHECK(parse_external_bar_command(invalid[i], &mode, &top, &bottom), false);
    }
});

TEST_FUNC(message_space_padding_parser_is_strict,
{
    uint8_t type;
    int top, bottom, left, right;

    TEST_CHECK(parse_space_padding_command("abs:2147483647:-2147483648:+3:-4", &type, &top, &bottom, &left, &right), true);
    TEST_CHECK(type, TYPE_ABS);
    TEST_CHECK(top, INT_MAX);
    TEST_CHECK(bottom, INT_MIN);
    TEST_CHECK(left, 3);
    TEST_CHECK(right, -4);
    TEST_CHECK(parse_space_padding_command("rel:-1:2:-3:4", &type, &top, &bottom, &left, &right), true);
    TEST_CHECK(type, TYPE_REL);

    char *invalid[] = {
        "unknown:1:2:3:4", "abs:1:2:3", "abs:1:2:3:4:5", "abs:1:2:3:4junk",
        "abs:2147483648:2:3:4", "abs:-2147483649:2:3:4"
    };
    for (int i = 0; i < array_count(invalid); ++i) {
        TEST_CHECK(parse_space_padding_command(invalid[i], &type, &top, &bottom, &left, &right), false);
    }
});

TEST_FUNC(message_space_gap_parser_is_strict,
{
    uint8_t type;
    int gap;

    TEST_CHECK(parse_space_gap_command("abs:2147483647", &type, &gap), true);
    TEST_CHECK(type, TYPE_ABS);
    TEST_CHECK(gap, INT_MAX);
    TEST_CHECK(parse_space_gap_command("rel:-2147483648", &type, &gap), true);
    TEST_CHECK(type, TYPE_REL);
    TEST_CHECK(gap, INT_MIN);

    char *invalid[] = {
        "unknown:1", "abs", "abs:", "abs:1:2", "rel:1junk",
        "abs:2147483648", "rel:-2147483649"
    };
    for (int i = 0; i < array_count(invalid); ++i) {
        TEST_CHECK(parse_space_gap_command(invalid[i], &type, &gap), false);
    }
});

TEST_FUNC(message_window_float_commands_are_strict,
{
    struct {
        char *text;
        uint8_t type;
        float x;
        float y;
    } valid_move[] = {
        { "abs:-1.5:2.5", TYPE_ABS, -1.5f, 2.5f },
        { "rel:0.25:-0.75", TYPE_REL, 0.25f, -0.75f },
    };
    for (int i = 0; i < array_count(valid_move); ++i) {
        uint8_t type;
        float x, y;
        TEST_CHECK(parse_window_move_command(valid_move[i].text, &type, &x, &y), true);
        TEST_CHECK(type, valid_move[i].type);
        TEST_CHECK(x == valid_move[i].x, true);
        TEST_CHECK(y == valid_move[i].y, true);
    }

    struct {
        char *text;
        uint8_t handle;
    } valid_resize[] = {
        { "abs:-1.5:2.5", HANDLE_ABS },
        { "top_left:0.25:-0.75", HANDLE_TOP | HANDLE_LEFT },
    };
    for (int i = 0; i < array_count(valid_resize); ++i) {
        uint8_t handle;
        float w, h;
        TEST_CHECK(parse_window_resize_command(valid_resize[i].text, &handle, &w, &h), true);
        TEST_CHECK(handle, valid_resize[i].handle);
    }

    uint8_t type;
    float ratio;
    TEST_CHECK(parse_window_ratio_command("rel:-0.25", &type, &ratio), true);
    TEST_CHECK(type, TYPE_REL);
    TEST_CHECK(ratio == -0.25f, true);

    char *invalid_move[] = {
        "unknown:1:2", "abs:nan:2", "rel:1:inf", "abs:1e-1000:2",
        "abs:1", "abs:1:2:3", "abs:1:2junk"
    };
    for (int i = 0; i < array_count(invalid_move); ++i) {
        float x, y;
        TEST_CHECK(parse_window_move_command(invalid_move[i], &type, &x, &y), false);
    }

    char *invalid_resize[] = {
        "unknown:1:2", "top:nan:2", "abs:1:inf", "top:1e-1000:2",
        "left:1", "right:1:2:3", "bottom:1:2junk"
    };
    for (int i = 0; i < array_count(invalid_resize); ++i) {
        uint8_t handle;
        float w, h;
        TEST_CHECK(parse_window_resize_command(invalid_resize[i], &handle, &w, &h), false);
    }

    char *invalid_ratio[] = {
        "unknown:1", "abs:nan", "rel:inf", "abs:1e-1000",
        "abs:", "rel:1:2", "abs:0.5junk"
    };
    for (int i = 0; i < array_count(invalid_ratio); ++i) {
        TEST_CHECK(parse_window_ratio_command(invalid_ratio[i], &type, &ratio), false);
    }
});

static CGError message_query_active_display_failure(uint32_t capacity, CGDirectDisplayID *displays, uint32_t *count)
{
    (void) capacity;
    (void) displays;
    *count = 0;
    return kCGErrorFailure;
}

static bool message_query_window_inventory_returns_snapshot;
static int message_query_window_inventory_calls;
static int message_query_window_inventory_count;
static uint32_t message_query_window_inventory_windows[50];
static struct window_server_window_record message_query_window_inventory_records[50];
static struct window_server_snapshot message_query_window_inventory_snapshot;
static int message_query_window_snapshot_destroy_calls;

static uint32_t *message_query_window_inventory_failure(uint64_t *space_list, int space_count, int cid,
                                                        int *count, bool include_minimized, bool *success,
                                                        struct window_server_snapshot **snapshot)
{
    (void) space_list;
    (void) space_count;
    (void) cid;
    (void) include_minimized;
    *count = 0;
    *success = false;
    *snapshot = message_query_window_inventory_returns_snapshot ?
                &message_query_window_inventory_snapshot : NULL;
    return NULL;
}

static int message_query_topology_call_count;
static int message_query_ordered_display_call_count;
static int message_query_display_fallback_call_count;
static int message_query_display_space_list_call_count;
static uint32_t message_query_display_space_list_failure_did;
static bool message_query_topology_fails;

static CFArrayRef message_query_managed_display_spaces(int cid)
{
    (void) cid;
    ++message_query_topology_call_count;
    if (message_query_topology_fails) return NULL;

    NSArray *topology = @[
        @{ @"Display Identifier": @"display-one", @"Spaces": @[ @{ @"id64": @41 } ] },
        @{ @"Display Identifier": @"display-two", @"Spaces": @[ @{ @"id64": @42 } ] }
    ];
    return CFRetain((CFArrayRef) topology);
}

static uint64_t message_query_window_serialization_space(uint32_t wid)
{
    return wid == UINT32_C(0x7ffffffd) ? 41 : 42;
}

static uint32_t message_query_space_display_id(uint64_t sid)
{
    return sid == 42 ? 99 : 0;
}

static int message_query_display_id_arrangement(uint32_t did)
{
    ++message_query_display_fallback_call_count;
    return did == 99 ? 7 : 0;
}

static CFArrayRef message_query_ordered_display_uuids(void)
{
    ++message_query_ordered_display_call_count;
    const void *values[] = { CFSTR("display-one"), CFSTR("display-two") };
    return CFArrayCreate(NULL, values, 2, &kCFTypeArrayCallBacks);
}

static CGError message_query_active_displays(uint32_t capacity, CGDirectDisplayID *displays,
                                             uint32_t *count)
{
    *count = 2;
    if (!capacity || !displays) return kCGErrorSuccess;
    if (capacity < 2) return kCGErrorRangeCheck;
    displays[0] = 1;
    displays[1] = 2;
    return kCGErrorSuccess;
}

static uint64_t *message_query_display_spaces(uint32_t did, CFArrayRef topology, int *count)
{
    (void) topology;
    ++message_query_display_space_list_call_count;
    *count = 0;
    if (did == message_query_display_space_list_failure_did) return NULL;

    uint64_t *spaces = ts_alloc_list(uint64_t, 1);
    if (!spaces) return NULL;
    spaces[0] = did == 1 ? 41 : 42;
    *count = 1;
    return spaces;
}

static void message_query_window_snapshot_destroy(struct window_server_snapshot *snapshot)
{
    if (snapshot == &message_query_window_inventory_snapshot) {
        ++message_query_window_snapshot_destroy_calls;
    }
}

static uint32_t *message_query_window_inventory_success(uint64_t *space_list, int space_count,
                                                        int cid, int *count,
                                                        bool include_minimized, bool *success,
                                                        struct window_server_snapshot **snapshot)
{
    static uint32_t default_windows[] = { UINT32_C(0x7ffffffd), UINT32_C(0x7ffffffe), UINT32_C(0x7fffffff) };
    (void) space_list;
    (void) space_count;
    (void) cid;
    (void) include_minimized;
    ++message_query_window_inventory_calls;
    if (message_query_window_inventory_count) {
        *count = message_query_window_inventory_count;
        *success = true;
        *snapshot = message_query_window_inventory_returns_snapshot ?
                    &message_query_window_inventory_snapshot : NULL;
        return message_query_window_inventory_windows;
    }
    *count = (int) array_count(default_windows);
    *success = true;
    *snapshot = NULL;
    return default_windows;
}

static uint64_t *message_query_window_spaces_empty(uint32_t wid, int *count, bool *success)
{
    (void) wid;
    *count = 0;
    *success = true;
    return NULL;
}

static uint64_t *message_query_window_spaces_failure(uint32_t wid, int *count, bool *success)
{
    (void) wid;
    *count = 0;
    *success = false;
    return NULL;
}

TEST_FUNC(message_query_rejects_trailing_arguments,
{
    char displays[] = "--displays\0--display\0" "1\0extra\0";
    char spaces[] = "--spaces\0--display\0" "1\0extra\0";
    char windows[] = "--windows\0--display\0" "1\0extra\0";
    struct { char *message; size_t length; } cases[] = {
        { displays, sizeof(displays) },
        { spaces, sizeof(spaces) },
        { windows, sizeof(windows) }
    };

    for (size_t i = 0; i < array_count(cases); ++i) {
        FILE *response = tmpfile();
        TEST_CHECK(response != NULL, true);
        if (!response) continue;
        handle_domain_query(response, message_test_token("query"), cases[i].message, cases[i].length);
        rewind(response);
        unsigned char marker = 0;
        TEST_CHECK(fread(&marker, 1, 1, response), 1UL);
        TEST_CHECK(marker, (unsigned char) FAILURE_MESSAGE[0]);
        fclose(response);
    }
});

TEST_FUNC(message_query_backend_failures_are_reported,
{
    bool temp_storage_ready = test_temp_storage_ensure(KILOBYTES(64));
    TEST_CHECK(temp_storage_ready, true);
    if (!temp_storage_ready) return result;
    ts_reset();

    display_manager_test_set_active_display_list_fn(message_query_active_display_failure);
    char *queries[] = { "--displays", "--spaces", "--windows" };
    for (size_t i = 0; i < array_count(queries); ++i) {
        char message[32] = {0};
        size_t length = strlen(queries[i]);
        memcpy(message, queries[i], length);
        FILE *response = tmpfile();
        TEST_CHECK(response != NULL, true);
        if (!response) continue;
        handle_domain_query(response, message_test_token("query"), message, length + 2);
        rewind(response);
        unsigned char marker = 0;
        TEST_CHECK(fread(&marker, 1, 1, response), 1UL);
        TEST_CHECK(marker, (unsigned char) FAILURE_MESSAGE[0]);
        fclose(response);
        ts_reset();
    }
    display_manager_test_set_active_display_list_fn(NULL);

    TEST_OVERRIDE(window_manager_query_window_list, message_query_window_inventory_failure);
    uint64_t sid = 1;
    FILE *response = tmpfile();
    TEST_CHECK(response != NULL, true);
    if (response) {
        TEST_CHECK(window_manager_query_windows_for_spaces(response, &sid, 1, 0), false);
        TEST_CHECK(ftell(response), 0L);
        fclose(response);
    }
    TEST_RESTORE(window_manager_query_window_list);

    __auto_type saved_window_space_list = space_manager_test_query_window_space_list;
    struct window window = { .id = 42 };
    space_manager_test_query_window_space_list = message_query_window_spaces_empty;
    response = tmpfile();
    TEST_CHECK(response != NULL, true);
    if (response) {
        TEST_CHECK(space_manager_query_spaces_for_window(response, &window, 0), true);
        rewind(response);
        char output[8] = {0};
        fread(output, 1, sizeof(output) - 1, response);
        TEST_CHECK(strcmp(output, "[]\n"), 0);
        fclose(response);
    }

    space_manager_test_query_window_space_list = message_query_window_spaces_failure;
    response = tmpfile();
    TEST_CHECK(response != NULL, true);
    if (response) {
        TEST_CHECK(space_manager_query_spaces_for_window(response, &window, 0), false);
        TEST_CHECK(ftell(response), 0L);
        fclose(response);
    }
    space_manager_test_query_window_space_list = saved_window_space_list;
});

static int message_space_query_topology_call_count;
static int message_space_query_ordered_display_call_count;
static int message_space_query_display_space_list_call_count;

static CFArrayRef message_space_query_managed_display_spaces(int cid)
{
    (void) cid;
    ++message_space_query_topology_call_count;
    NSArray *topology = @[
        @{ @"Display Identifier": @"display-one", @"Spaces": @[ @{ @"id64": @41 } ] },
        @{ @"Display Identifier": @"display-two", @"Spaces": @[ @{ @"id64": @42 } ] }
    ];
    return CFRetain((CFArrayRef) topology);
}

static CFArrayRef message_space_query_ordered_display_uuids(void)
{
    ++message_space_query_ordered_display_call_count;
    const void *values[] = { CFSTR("display-two"), CFSTR("display-one") };
    return CFArrayCreate(NULL, values, 2, &kCFTypeArrayCallBacks);
}

static uint64_t *message_space_query_display_spaces(uint32_t did, CFArrayRef topology, int *count)
{
    ++message_space_query_display_space_list_call_count;
    *count = 0;
    if (!topology) return NULL;
    uint64_t *spaces = ts_alloc_list(uint64_t, 1);
    if (!spaces) return NULL;
    spaces[0] = did == 1 ? 41 : 42;
    *count = 1;
    return spaces;
}

TEST_FUNC(message_space_query_reuses_topology_across_serialization,
{
    bool temp_storage_ready = test_temp_storage_ensure(KILOBYTES(64));
    TEST_CHECK(temp_storage_ready, true);
    if (!temp_storage_ready) return result;
    ts_reset();

    __auto_type saved_topology = space_manager_query_managed_display_spaces;
    __auto_type saved_ordered_displays = space_manager_query_ordered_display_uuids;
    __auto_type saved_display_spaces = space_manager_query_display_space_list;
    TEST_OVERRIDE(g_space_manager.view, (struct table) {0});
    table_init(&g_space_manager.view, 8, hash_view, compare_view);
    struct window_node root_a = {0};
    struct window_node root_b = {0};
    struct view view_a = { .sid = 41, .root = &root_a, .layout = VIEW_BSP };
    struct view view_b = { .sid = 42, .root = &root_b, .layout = VIEW_BSP };
    table_add(&g_space_manager.view, &view_a.sid, &view_a);
    table_add(&g_space_manager.view, &view_b.sid, &view_b);
    space_manager_query_managed_display_spaces = message_space_query_managed_display_spaces;
    space_manager_query_ordered_display_uuids = message_space_query_ordered_display_uuids;
    space_manager_query_display_space_list = message_space_query_display_spaces;
    display_manager_test_set_active_display_list_fn(message_query_active_displays);

    uint64_t flags = SPACE_PROPERTY_ID | SPACE_PROPERTY_INDEX | SPACE_PROPERTY_DISPLAY;
    message_space_query_topology_call_count = 0;
    message_space_query_ordered_display_call_count = 0;
    message_space_query_display_space_list_call_count = 0;
    FILE *response = tmpfile();
    TEST_CHECK(response != NULL, true);
    if (response) {
        TEST_CHECK(space_manager_query_spaces_for_displays(response, flags), true);
        TEST_CHECK(message_space_query_topology_call_count, 1);
        TEST_CHECK(message_space_query_ordered_display_call_count, 1);
        TEST_CHECK(message_space_query_display_space_list_call_count, 2);
        rewind(response);
        char output[256] = {0};
        fread(output, 1, sizeof(output) - 1, response);
        TEST_CHECK(strstr(output, "\"id\":41,\n\t\"index\":1,\n\t\"display\":2") != NULL, true);
        TEST_CHECK(strstr(output, "\"id\":42,\n\t\"index\":2,\n\t\"display\":1") != NULL, true);
        fclose(response);
    }

    message_space_query_topology_call_count = 0;
    message_space_query_ordered_display_call_count = 0;
    message_space_query_display_space_list_call_count = 0;
    response = tmpfile();
    TEST_CHECK(response != NULL, true);
    if (response) {
        TEST_CHECK(space_manager_query_spaces_for_display(response, 2, SPACE_PROPERTY_INDEX), true);
        TEST_CHECK(message_space_query_topology_call_count, 1);
        TEST_CHECK(message_space_query_ordered_display_call_count, 0);
        TEST_CHECK(message_space_query_display_space_list_call_count, 1);
        rewind(response);
        char output[64] = {0};
        fread(output, 1, sizeof(output) - 1, response);
        TEST_CHECK(strcmp(output, "[{\n\t\"index\":2\n}]\n"), 0);
        fclose(response);
    }

    display_manager_test_set_active_display_list_fn(NULL);
    space_manager_query_managed_display_spaces = saved_topology;
    space_manager_query_ordered_display_uuids = saved_ordered_displays;
    space_manager_query_display_space_list = saved_display_spaces;
    table_free(&g_space_manager.view);
    TEST_RESTORE(g_space_manager.view);
    ts_reset();
});

TEST_FUNC(space_mission_control_index_pair_copies_topology_once,
{
    TEST_OVERRIDE(space_manager_query_managed_display_spaces, message_space_query_managed_display_spaces);
    int index_a = -1;
    int index_b = -1;

    message_space_query_topology_call_count = 0;
    space_manager_mission_control_index_pair(42, 41, &index_a, &index_b);
    TEST_CHECK(message_space_query_topology_call_count, 1);
    TEST_CHECK(index_a, 2);
    TEST_CHECK(index_b, 1);

    message_space_query_topology_call_count = 0;
    space_manager_mission_control_index_pair(41, 99, &index_a, &index_b);
    TEST_CHECK(message_space_query_topology_call_count, 1);
    TEST_CHECK(index_a, 1);
    TEST_CHECK(index_b, 0);

    message_space_query_topology_call_count = 0;
    space_manager_mission_control_index_pair(0, 41, &index_a, &index_b);
    TEST_CHECK(index_a, 0);
    TEST_CHECK(index_b, 1);

    TEST_RESTORE(space_manager_query_managed_display_spaces);
});

TEST_FUNC(message_window_query_reuses_topology_across_serialization,
{
    bool temp_storage_ready = test_temp_storage_ensure(KILOBYTES(64));
    TEST_CHECK(temp_storage_ready, true);
    if (!temp_storage_ready) return result;
    ts_reset();

    __auto_type saved_window_list = window_manager_query_window_list;
    __auto_type saved_topology = window_manager_query_managed_display_spaces;
    __auto_type saved_ordered_displays = window_manager_query_ordered_display_uuids;
    __auto_type saved_display_spaces = window_manager_query_display_space_list;
    __auto_type saved_serialization_space = window_test_serialization_space;
    __auto_type saved_space_display_id = window_test_space_display_id;
    __auto_type saved_display_id_arrangement = window_test_display_id_arrangement;
    TEST_OVERRIDE(g_window_manager.window, (struct table) {0});
    table_init(&g_window_manager.window, 8, hash_wm, compare_wm);
    struct window tracked = { .id = UINT32_C(0x7ffffffd), .is_root = true };
    table_add(&g_window_manager.window, &tracked.id, &tracked);
    window_manager_query_window_list = message_query_window_inventory_success;
    window_manager_query_managed_display_spaces = message_query_managed_display_spaces;
    window_manager_query_ordered_display_uuids = message_query_ordered_display_uuids;
    window_manager_query_display_space_list = message_query_display_spaces;
    window_test_serialization_space = message_query_window_serialization_space;
    window_test_space_display_id = message_query_space_display_id;
    window_test_display_id_arrangement = message_query_display_id_arrangement;
    uint64_t sid = 1;

    NSArray *display_topology = @[
        @{ @"Display Identifier": @"display-one", @"Spaces": @[ @{ @"id64": @42 } ] }
    ];
    NSArray *ordered_displays = @[ @"display-two", @"display-one" ];
    struct window_serialization_context display_context = {
        .managed_display_spaces = (CFArrayRef) display_topology,
        .ordered_display_uuids = (CFArrayRef) ordered_displays,
        .has_managed_display_spaces_snapshot = true,
        .has_ordered_display_uuids_snapshot = true
    };
    message_query_display_fallback_call_count = 0;
    TEST_CHECK(window_serialization_display_index(&display_context, 42), 2);
    TEST_CHECK(message_query_display_fallback_call_count, 0);

    display_context.managed_display_spaces = NULL;
    TEST_CHECK(window_serialization_display_index(&display_context, 42), 7);
    TEST_CHECK(message_query_display_fallback_call_count, 1);
    display_context.managed_display_spaces = (CFArrayRef) display_topology;
    display_context.ordered_display_uuids = (CFArrayRef) CFSTR("invalid");
    TEST_CHECK(window_serialization_display_index(&display_context, 42), 7);
    TEST_CHECK(message_query_display_fallback_call_count, 2);
    display_context.ordered_display_uuids = (CFArrayRef) ordered_displays;

    message_query_topology_call_count = 0;
    message_query_topology_fails = false;
    FILE *response = tmpfile();
    TEST_CHECK(response != NULL, true);
    if (response) {
        TEST_CHECK(window_manager_query_windows_for_spaces(response, &sid, 1,
                                                            WINDOW_PROPERTY_ID | WINDOW_PROPERTY_SPACE), true);
        TEST_CHECK(message_query_topology_call_count, 1);
        rewind(response);
        char output[256] = {0};
        fread(output, 1, sizeof(output) - 1, response);
        TEST_CHECK(strstr(output, "\"space\":1") != NULL, true);
        TEST_CHECK(strstr(output, "\"space\":2") != NULL, true);
        fclose(response);
    }

    message_query_topology_call_count = 0;
    message_query_ordered_display_call_count = 0;
    response = tmpfile();
    TEST_CHECK(response != NULL, true);
    if (response) {
        TEST_CHECK(window_manager_query_windows_for_spaces(response, &sid, 1, WINDOW_PROPERTY_DISPLAY), true);
        TEST_CHECK(message_query_topology_call_count, 1);
        TEST_CHECK(message_query_ordered_display_call_count, 1);
        rewind(response);
        char output[192] = {0};
        fread(output, 1, sizeof(output) - 1, response);
        TEST_CHECK(strstr(output, "\"display\":2") != NULL, true);
        TEST_CHECK(strstr(output, "\"display\":1") != NULL, true);
        fclose(response);
    }

    message_query_topology_call_count = 0;
    message_query_ordered_display_call_count = 0;
    response = tmpfile();
    TEST_CHECK(response != NULL, true);
    if (response) {
        TEST_CHECK(window_manager_query_windows_for_spaces(response, &sid, 1, WINDOW_PROPERTY_ID), true);
        TEST_CHECK(message_query_topology_call_count, 0);
        TEST_CHECK(message_query_ordered_display_call_count, 0);
        fclose(response);
    }

    message_query_topology_call_count = 0;
    message_query_topology_fails = true;
    response = tmpfile();
    TEST_CHECK(response != NULL, true);
    if (response) {
        TEST_CHECK(window_manager_query_windows_for_spaces(response, &sid, 1, WINDOW_PROPERTY_SPACE), true);
        TEST_CHECK(message_query_topology_call_count, 1);
        rewind(response);
        char output[192] = {0};
        fread(output, 1, sizeof(output) - 1, response);
        TEST_CHECK(strstr(output, "\"space\":0") != NULL, true);
        fclose(response);
    }

    message_query_topology_fails = false;
    message_query_display_space_list_failure_did = 0;
    message_query_topology_call_count = 0;
    message_query_display_space_list_call_count = 0;
    response = tmpfile();
    TEST_CHECK(response != NULL, true);
    if (response) {
        TEST_CHECK(window_manager_query_windows_for_display(response, 1, WINDOW_PROPERTY_SPACE), true);
        TEST_CHECK(message_query_topology_call_count, 1);
        TEST_CHECK(message_query_display_space_list_call_count, 1);
        fclose(response);
    }

    message_query_topology_call_count = 0;
    message_query_display_space_list_call_count = 0;
    response = tmpfile();
    TEST_CHECK(response != NULL, true);
    if (response) {
        TEST_CHECK(window_manager_query_windows_for_display(response, 1, WINDOW_PROPERTY_ID), true);
        TEST_CHECK(message_query_topology_call_count, 1);
        TEST_CHECK(message_query_display_space_list_call_count, 1);
        fclose(response);
    }

    display_manager_test_set_active_display_list_fn(message_query_active_displays);
    message_query_topology_call_count = 0;
    message_query_ordered_display_call_count = 0;
    message_query_display_space_list_call_count = 0;
    response = tmpfile();
    TEST_CHECK(response != NULL, true);
    if (response) {
        TEST_CHECK(window_manager_query_windows_for_displays(response, WINDOW_PROPERTY_DISPLAY), true);
        TEST_CHECK(message_query_topology_call_count, 1);
        TEST_CHECK(message_query_ordered_display_call_count, 1);
        TEST_CHECK(message_query_display_space_list_call_count, 2);
        fclose(response);
    }

    message_query_topology_call_count = 0;
    message_query_ordered_display_call_count = 0;
    message_query_display_space_list_call_count = 0;
    response = tmpfile();
    TEST_CHECK(response != NULL, true);
    if (response) {
        TEST_CHECK(window_manager_query_windows_for_displays(response, WINDOW_PROPERTY_ID), true);
        TEST_CHECK(message_query_topology_call_count, 1);
        TEST_CHECK(message_query_ordered_display_call_count, 0);
        TEST_CHECK(message_query_display_space_list_call_count, 2);
        fclose(response);
    }

    message_query_display_space_list_failure_did = 2;
    message_query_topology_call_count = 0;
    message_query_display_space_list_call_count = 0;
    response = tmpfile();
    TEST_CHECK(response != NULL, true);
    if (response) {
        TEST_CHECK(window_manager_query_windows_for_displays(response, WINDOW_PROPERTY_ID), false);
        TEST_CHECK(message_query_topology_call_count, 1);
        TEST_CHECK(message_query_display_space_list_call_count, 2);
        TEST_CHECK(ftell(response), 0L);
        fclose(response);
    }

    message_query_topology_fails = true;
    message_query_display_space_list_failure_did = 0;
    message_query_topology_call_count = 0;
    message_query_display_space_list_call_count = 0;
    response = tmpfile();
    TEST_CHECK(response != NULL, true);
    if (response) {
        TEST_CHECK(window_manager_query_windows_for_displays(response, WINDOW_PROPERTY_ID), false);
        TEST_CHECK(message_query_topology_call_count, 1);
        TEST_CHECK(message_query_display_space_list_call_count, 0);
        TEST_CHECK(ftell(response), 0L);
        fclose(response);
    }
    display_manager_test_set_active_display_list_fn(NULL);

    window_manager_query_window_list = saved_window_list;
    window_manager_query_managed_display_spaces = saved_topology;
    window_manager_query_ordered_display_uuids = saved_ordered_displays;
    window_manager_query_display_space_list = saved_display_spaces;
    window_test_serialization_space = saved_serialization_space;
    window_test_space_display_id = saved_space_display_id;
    window_test_display_id_arrangement = saved_display_id_arrangement;
    table_free(&g_window_manager.window);
    TEST_RESTORE(g_window_manager.window);
    message_query_topology_fails = false;
    message_query_display_space_list_failure_did = 0;
    ts_reset();
});

static void message_query_prepare_window_snapshot(int count)
{
    message_query_window_inventory_count = count;
    message_query_window_inventory_returns_snapshot = true;
    for (int i = 0; i < count; ++i) {
        uint32_t id = UINT32_C(0x70000000) + (uint32_t) i;
        message_query_window_inventory_windows[i] = id;
        message_query_window_inventory_records[i] = (struct window_server_window_record) {
            .id = id,
            .parent_id = i % 3 == 0 ? 0 : id - 1,
            .level = i % 9,
            .tags = i % 2 ? 0x8 : 0,
            .attributes = 0,
            .valid_fields = WINDOW_SERVER_WINDOW_FIELD_BASE
        };
    }
    message_query_window_inventory_snapshot = (struct window_server_snapshot) {
        .generation = 1,
        .records = message_query_window_inventory_records,
        .count = (size_t) count
    };
    message_query_window_inventory_calls = 0;
    message_query_window_snapshot_destroy_calls = 0;
}

TEST_FUNC(message_window_query_reuses_inventory_snapshot_for_serialization,
{
    __auto_type saved_window_list = window_manager_query_window_list;
    __auto_type saved_snapshot_destroy = window_manager_query_snapshot_destroy;
    __auto_type saved_parent = window_test_serialization_parent;
    __auto_type saved_level = window_test_serialization_level;
    __auto_type saved_tags = window_test_serialization_tags;
    __auto_type saved_shadow = window_test_serialization_shadow;
    struct table saved_windows = g_window_manager.window;
    g_window_manager.window = (struct table) {0};
    table_init(&g_window_manager.window, 4, hash_wm, compare_wm);

    message_query_prepare_window_snapshot(3);
    struct window tracked = { .id = message_query_window_inventory_windows[0], .is_root = true };
    table_add(&g_window_manager.window, &tracked.id, &tracked);
    window_manager_query_window_list = message_query_window_inventory_success;
    window_manager_query_snapshot_destroy = message_query_window_snapshot_destroy;
    window_test_serialization_parent = window_serialization_snapshot_parent;
    window_test_serialization_level = window_serialization_snapshot_level;
    window_test_serialization_tags = window_serialization_snapshot_tags;
    window_test_serialization_shadow = window_serialization_snapshot_shadow;
    window_serialization_snapshot_reset_calls();

    uint64_t flags = WINDOW_PROPERTY_ID | WINDOW_PROPERTY_ROOT_WINDOW | WINDOW_PROPERTY_PARENT |
                     WINDOW_PROPERTY_LEVEL | WINDOW_PROPERTY_LAYER | WINDOW_PROPERTY_TAGS |
                     WINDOW_PROPERTY_HAS_SHADOW;
    uint64_t sid = 1;
    FILE *response = tmpfile();
    TEST_CHECK(response != NULL, true);
    if (response) {
        TEST_CHECK(window_manager_query_windows_for_spaces(response, &sid, 1, flags), true);
        rewind(response);
        char output[4096] = {0};
        fread(output, 1, sizeof(output) - 1, response);
        TEST_CHECK(strstr(output, "\"id\":1879048192") != NULL, true);
        TEST_CHECK(strstr(output, "\"root-window\":true") != NULL, true);
        TEST_CHECK(strstr(output, "\"parent\":1879048192") != NULL, true);
        TEST_CHECK(strstr(output, "\"has-shadow\":false") != NULL, true);
        fclose(response);
    }
    TEST_CHECK(message_query_window_inventory_calls, 1);
    TEST_CHECK(message_query_window_snapshot_destroy_calls, 1);
    TEST_CHECK(window_serialization_snapshot_parent_calls, 0);
    TEST_CHECK(window_serialization_snapshot_level_calls, 0);
    TEST_CHECK(window_serialization_snapshot_tags_calls, 0);
    TEST_CHECK(window_serialization_snapshot_shadow_calls, 0);

    window_manager_query_window_list = message_query_window_inventory_failure;
    message_query_window_snapshot_destroy_calls = 0;
    response = tmpfile();
    TEST_CHECK(response != NULL, true);
    if (response) {
        TEST_CHECK(window_manager_query_windows_for_spaces(response, &sid, 1, flags), false);
        TEST_CHECK(ftell(response), 0L);
        fclose(response);
    }
    TEST_CHECK(message_query_window_snapshot_destroy_calls, 1);

    window_manager_query_window_list = saved_window_list;
    window_manager_query_snapshot_destroy = saved_snapshot_destroy;
    window_test_serialization_parent = saved_parent;
    window_test_serialization_level = saved_level;
    window_test_serialization_tags = saved_tags;
    window_test_serialization_shadow = saved_shadow;
    table_free(&g_window_manager.window);
    g_window_manager.window = saved_windows;
    message_query_window_inventory_count = 0;
    message_query_window_inventory_returns_snapshot = false;
});

static int window_query_snapshot_benchmark_compare_u64(const void *left, const void *right)
{
    uint64_t a = *(const uint64_t *) left;
    uint64_t b = *(const uint64_t *) right;
    return (a > b) - (a < b);
}

static bool window_query_snapshot_benchmark_case(int window_count)
{
    enum { sample_count = 20, iterations_per_sample = 20 };
    uint64_t elapsed[sample_count];
    uint64_t checksum = 0;
    __auto_type saved_window_list = window_manager_query_window_list;
    __auto_type saved_snapshot_destroy = window_manager_query_snapshot_destroy;
    __auto_type saved_parent = window_test_serialization_parent;
    __auto_type saved_level = window_test_serialization_level;
    __auto_type saved_tags = window_test_serialization_tags;
    __auto_type saved_shadow = window_test_serialization_shadow;
    struct table saved_windows = g_window_manager.window;
    g_window_manager.window = (struct table) {0};
    table_init(&g_window_manager.window, 1, hash_wm, compare_wm);

    message_query_prepare_window_snapshot(window_count);
    window_manager_query_window_list = message_query_window_inventory_success;
    window_manager_query_snapshot_destroy = message_query_window_snapshot_destroy;
    window_test_serialization_parent = window_serialization_snapshot_parent;
    window_test_serialization_level = window_serialization_snapshot_level;
    window_test_serialization_tags = window_serialization_snapshot_tags;
    window_test_serialization_shadow = window_serialization_snapshot_shadow;
    window_serialization_snapshot_reset_calls();
    uint64_t flags = WINDOW_PROPERTY_ID | WINDOW_PROPERTY_ROOT_WINDOW | WINDOW_PROPERTY_PARENT |
                     WINDOW_PROPERTY_LEVEL | WINDOW_PROPERTY_LAYER | WINDOW_PROPERTY_TAGS |
                     WINDOW_PROPERTY_HAS_SHADOW;
    uint64_t sid = 1;
    int successes = 0;

    for (int sample = 0; sample < sample_count; ++sample) {
        uint64_t start = read_os_timer();
        for (int iteration = 0; iteration < iterations_per_sample; ++iteration) {
            char *output = NULL;
            size_t length = 0;
            FILE *response = open_memstream(&output, &length);
            bool success = response && window_manager_query_windows_for_spaces(response, &sid, 1, flags);
            if (response) fclose(response);
            if (success) {
                ++successes;
                checksum += length;
            }
            free(output);
        }
        elapsed[sample] = (read_os_timer() - start) / iterations_per_sample;
    }

    qsort(elapsed, sample_count, sizeof(elapsed[0]), window_query_snapshot_benchmark_compare_u64);
    int total = sample_count * iterations_per_sample;
    int p95_index = (sample_count * 95 + 99) / 100 - 1;
    printf("{\"case\":\"window-query-snapshot\",\"windows\":%d,\"iterations\":%d,"
           "\"p50_ns\":%llu,\"p95_ns\":%llu,\"inventory_calls\":%d,"
           "\"snapshot_destroys\":%d,\"legacy_parent_calls\":%d,\"legacy_level_calls\":%d,"
           "\"legacy_tag_calls\":%d,\"legacy_shadow_calls\":%d,\"checksum\":%llu}\n",
           window_count, total,
           (unsigned long long) elapsed[sample_count / 2],
           (unsigned long long) elapsed[p95_index],
           message_query_window_inventory_calls,
           message_query_window_snapshot_destroy_calls,
           window_serialization_snapshot_parent_calls,
           window_serialization_snapshot_level_calls,
           window_serialization_snapshot_tags_calls,
           window_serialization_snapshot_shadow_calls,
           (unsigned long long) checksum);

    bool valid = successes == total &&
                 message_query_window_inventory_calls == total &&
                 message_query_window_snapshot_destroy_calls == total &&
                 window_serialization_snapshot_parent_calls == 0 &&
                 window_serialization_snapshot_level_calls == 0 &&
                 window_serialization_snapshot_tags_calls == 0 &&
                 window_serialization_snapshot_shadow_calls == 0 && checksum != 0;

    window_manager_query_window_list = saved_window_list;
    window_manager_query_snapshot_destroy = saved_snapshot_destroy;
    window_test_serialization_parent = saved_parent;
    window_test_serialization_level = saved_level;
    window_test_serialization_tags = saved_tags;
    window_test_serialization_shadow = saved_shadow;
    table_free(&g_window_manager.window);
    g_window_manager.window = saved_windows;
    message_query_window_inventory_count = 0;
    message_query_window_inventory_returns_snapshot = false;
    return valid;
}

static bool window_query_snapshot_benchmark_run(void)
{
    bool valid = true;
    valid &= window_query_snapshot_benchmark_case(1);
    valid &= window_query_snapshot_benchmark_case(10);
    valid &= window_query_snapshot_benchmark_case(50);
    return valid;
}

TEST_FUNC(message_rule_filter_diagnostic_lists_all_matchers,
{
    char missing_filter[] = "manage=off\0\0";
    char *message = missing_filter + strlen(missing_filter) + 1;
    struct rule rule = {0};
    FILE *response = tmpfile();
    TEST_CHECK(response != NULL, true);
    if (response) {
        TEST_CHECK(parse_rule(response, &message, &rule, message_test_token(missing_filter)), false);
        rewind(response);
        char output[256] = {0};
        fread(output, 1, sizeof(output) - 1, response);
        TEST_CHECK(strstr(output, "'app[!]=..', 'title[!]=..', 'role[!]=..', 'subrole[!]=..', or 'identifier[!]=..'") != NULL, true);
        fclose(response);
    }
    rule_destroy(&rule);

    char role_filter[] = "role=^AXWindow$\0manage=off\0\0";
    message = role_filter + strlen(role_filter) + 1;
    memset(&rule, 0, sizeof(rule));
    TEST_CHECK(parse_rule(NULL, &message, &rule, message_test_token(role_filter)), true);
    rule_destroy(&rule);

    char identifier_filter[] = "identifier=Settings\0manage=off\0\0";
    message = identifier_filter + strlen(identifier_filter) + 1;
    memset(&rule, 0, sizeof(rule));
    TEST_CHECK(parse_rule(NULL, &message, &rule, message_test_token(identifier_filter)), true);
    TEST_CHECK(rule_check_flag(&rule, RULE_IDENTIFIER_VALID), true);
    TEST_CHECK(strcmp(rule.identifier, "Settings"), 0);
    rule_destroy(&rule);
});

static size_t message_mode_test_activate_calls;
static size_t message_mode_test_deactivate_calls;
static enum declarative_modes_error_code message_mode_test_error;
static bool message_mode_test_fail;
static bool message_mode_test_name_ok;
static bool message_mode_test_activate(const char *name, struct declarative_modes_error *error)
{
    ++message_mode_test_activate_calls;
    message_mode_test_name_ok = strcmp(name, "work") == 0;
    if (message_mode_test_fail) { error->code = message_mode_test_error; return false; }
    return true;
}
static bool message_mode_test_deactivate(struct declarative_modes_error *error)
{
    ++message_mode_test_deactivate_calls;
    if (message_mode_test_fail) { error->code = message_mode_test_error; return false; }
    return true;
}
static bool message_mode_test_snapshot(struct declarative_mode_snapshot *snapshot)
{
    static char *names[] = { "plain", "quo\"te\\line\n", "模式" };
    *snapshot = (struct declarative_mode_snapshot) { .names = names, .count = 3, .active_name = names[1] };
    return true;
}
static void message_mode_test_snapshot_destroy(struct declarative_mode_snapshot *snapshot) { (void) snapshot; }

static void message_test_run(char *message, size_t message_length, char *output, size_t capacity)
{
    FILE *response = tmpfile();
    if (!response) { if (capacity) output[0] = '\0'; return; }
    handle_message(response, message, message_length);
    rewind(response);
    size_t count = fread(output, 1, capacity - 1, response);
    output[count] = '\0';
    fclose(response);
}

static CFStringRef message_switch_copy_display(int cid, uint64_t sid)
{
    return CFRetain(sid == 101 ? CFSTR("00000000-0000-0000-0000-000000000001")
                               : CFSTR("00000000-0000-0000-0000-000000000002"));
}

static CGDirectDisplayID message_switch_display_id(CFUUIDRef uuid)
{
    return CFUUIDGetUUIDBytes(uuid).byte15;
}

static uint32_t *message_switch_inventory(uint64_t *spaces, int space_count, int cid,
                                           int *count, bool include_minimized, bool *success)
{
    static uint32_t windows[] = { 11, 22 };
    *count = 1;
    *success = true;
    return &windows[spaces[0] == 101 ? 0 : 1];
}

static int message_switch_move_calls;
static bool message_switch_rollback_succeeds;
static bool message_switch_move(uint64_t sid, uint32_t *windows, int count)
{
    ++message_switch_move_calls;
    // Move the first window, fail to move the second, then try to restore the first.
    return windows[0] == 11 && (sid == 202 || message_switch_rollback_succeeds);
}

TEST_FUNC(message_space_switch_reports_failed_rollback_and_requests_reconcile,
    TEST_OVERRIDE(g_mission_control_mode, MISSION_CONTROL_MODE_INACTIVE);
    TEST_OVERRIDE(space_manager_test_active_space_id, 101);
    TEST_OVERRIDE(g_space_manager, (struct space_manager) { .last_space_id = 202 });
    TEST_OVERRIDE(test_space_platform, (struct test_space_platform_ops) {
        .copy_space_display = message_switch_copy_display, .get_display_id = message_switch_display_id
    });
    TEST_OVERRIDE(space_manager_test_swap_window_list, message_switch_inventory);
    TEST_OVERRIDE(space_manager_test_move_window_list_to_space, message_switch_move);
    TEST_OVERRIDE(g_event_loop, (struct event_loop) {0});
    TEST_OVERRIDE(declarative_installed.generation, 1);
    TEST_OVERRIDE(declarative_reconcile_test_reservation_count, 0);
    TEST_OVERRIDE(g_menu_bar_manager, (struct menu_bar_manager_state) {
        .initialized = true, .settings.enabled = MENU_BAR_ENABLED, .refresh_pending = true
    });
    struct view a = { .sid = 101 }, b = { .sid = 202 };
    table_init(&g_space_manager.view, 4, hash_view, compare_view);
    table_add(&g_space_manager.view, &a.sid, &a);
    table_add(&g_space_manager.view, &b.sid, &b);

    char frame[] = "space\0--switch\0recent\0";
    char output[256];
    message_switch_rollback_succeeds = true;
    message_switch_move_calls = 0;
    message_test_run(frame, sizeof(frame), output, sizeof(output));
    TEST_CHECK(message_switch_move_calls, 3);
    TEST_CHECK(output[0], FAILURE_MESSAGE[0]);
    TEST_CHECK(declarative_reconcile_test_reservation_count, 0ULL);
    TEST_CHECK(g_menu_bar_manager.dirty_reasons, 0U);

    message_switch_rollback_succeeds = false;
    message_switch_move_calls = 0;
    message_test_run(frame, sizeof(frame), output, sizeof(output));
    TEST_CHECK(message_switch_move_calls, 3);
    TEST_CHECK(output[0], FAILURE_MESSAGE[0]);
    TEST_CHECK(strstr(output, "rollback failed") != NULL, true);
    TEST_CHECK(declarative_reconcile_test_reservation_count, 1ULL);
    TEST_CHECK(g_menu_bar_manager.dirty_reasons, MENU_BAR_DIRTY_TOPOLOGY | MENU_BAR_DIRTY_SPACE);
    table_free(&g_space_manager.view);
)

TEST_FUNC(message_window_preserves_unsigned_ids_in_dispatch_and_errors,
    TEST_CHECK(message_window_selector_is_absolute_id("2147483648\0"), true);
    TEST_CHECK(message_window_selector_is_absolute_id("+4294967295\0"), true);
    TEST_CHECK(message_window_selector_is_absolute_id("4294967296\0"), false);
    TEST_CHECK(message_window_selector_is_absolute_id("next\0"), false);

    TEST_OVERRIDE(g_window_manager.window, (struct table) {0});
    table_init(&g_window_manager.window, 4, hash_wm, compare_wm);
    struct window window = { .id = UINT32_MAX };
    table_add(&g_window_manager.window, &window.id, &window);
    char frame[] = "window\0" "4294967295\0--deminimize\0" "4294967295\0";
    char output[256];
    message_test_run(frame, sizeof(frame), output, sizeof(output));
    TEST_CHECK(output[0], FAILURE_MESSAGE[0]);
    TEST_CHECK(strstr(output, "window with id '4294967295' is not minimized") != NULL, true);

    char query[] = "query\0--windows\0id\0--window\0" "4294967295\0";
    message_test_run(query, sizeof(query), output, sizeof(output));
    NSData *json = [NSData dataWithBytes:output length:strlen(output)];
    NSDictionary *details = [NSJSONSerialization JSONObjectWithData:json options:0 error:NULL];
    TEST_CHECK([details[@"id"] unsignedIntValue], UINT32_MAX);
    table_free(&g_window_manager.window);
)

TEST_FUNC(message_window_rejects_invalid_selectors_without_closing,
    TEST_OVERRIDE(g_window_manager.window, (struct table) {0});
    table_init(&g_window_manager.window, 4, hash_wm, compare_wm);
    struct window window = { .id = 4242, .ref = (AXUIElementRef) CFSTR("close-test-window") };
    table_add(&g_window_manager.window, &window.id, &window);
    TEST_OVERRIDE(window_manager_close_copy_attribute, window_close_test_copy);
    TEST_OVERRIDE(window_manager_close_perform_action, window_close_test_press);
    TEST_OVERRIDE(window_close_test, (__typeof__(window_close_test)) { .provide_button = true, .arguments_valid = true });

    char output[256];
    char invalid[] = "window\0" "4242\0--close\0stack.\0";
    message_test_run(invalid, sizeof(invalid), output, sizeof(output));
    TEST_CHECK(output[0], FAILURE_MESSAGE[0]);
    TEST_CHECK(strstr(output, "'stack.'") != NULL, true);
    TEST_CHECK(window_close_test.copy_calls, 0);
    TEST_CHECK(window_close_test.press_calls, 0);

    TEST_OVERRIDE(window_manager_test_focused_window, &window);
    char leading[] = "window\0stack.\0--close\0";
    char suffix[] = "window\0stack.--close\0";
    message_test_run(leading, sizeof(leading), output, sizeof(output));
    TEST_CHECK(output[0], FAILURE_MESSAGE[0]);
    TEST_CHECK(strstr(output, "'stack.'") != NULL, true);
    message_test_run(suffix, sizeof(suffix), output, sizeof(output));
    TEST_CHECK(output[0], FAILURE_MESSAGE[0]);
    TEST_CHECK(strstr(output, "'stack.--close'") != NULL, true);
    TEST_CHECK(window_close_test.copy_calls, 0);
    TEST_CHECK(window_close_test.press_calls, 0);

    char overflow[] = "window\0" "4294967296\0--close\0";
    message_test_run(overflow, sizeof(overflow), output, sizeof(output));
    TEST_CHECK(output[0], FAILURE_MESSAGE[0]);
    TEST_CHECK(strstr(output, "'4294967296'") != NULL, true);
    TEST_CHECK(window_close_test.press_calls, 0);

    char missing[] = "window\0" "9999\0--close\0" "4242\0";
    message_test_run(missing, sizeof(missing), output, sizeof(output));
    TEST_CHECK(output[0], FAILURE_MESSAGE[0]);
    TEST_CHECK(strstr(output, "'9999'") != NULL, true);
    TEST_CHECK(window_close_test.press_calls, 0);

    char omitted[] = "window\0" "4242\0--close\0";
    message_test_run(omitted, sizeof(omitted), output, sizeof(output));
    TEST_CHECK(output[0], '\0');
    TEST_CHECK(window_close_test.press_calls, 1);
    TEST_CHECK(window_close_test.arguments_valid, true);
    table_free(&g_window_manager.window);
)

TEST_FUNC(message_rule_long_labels_round_trip_through_list_and_remove,
    TEST_OVERRIDE(g_window_manager.rules, NULL);
    // Cross the scratch-string cutoff inside a UTF-8 character. The labels
    // differ only after the cutoff and also require JSON escaping.
    const char *suffixes[] = { "\xc3\xa9\"\\\nx", "\xc3\xa9\"\\\ny" };
    char labels[2][TS_UNBOUNDED_STRING_MAX_BYTES + 16];
    char output[8192];
    for (size_t i = 0; i < array_count(labels); ++i) {
        memset(labels[i], 'a', TS_UNBOUNDED_STRING_MAX_BYTES - 1);
        strcpy(labels[i] + TS_UNBOUNDED_STRING_MAX_BYTES - 1, suffixes[i]);
        char add[sizeof(labels[i]) + 64] = "rule\0--add\0app=Editor\0label=";
        size_t at = sizeof("rule\0--add\0app=Editor\0label=") - 1;
        strcpy(add + at, labels[i]);
        message_test_run(add, at + strlen(labels[i]) + 2, output, sizeof(output));
        TEST_CHECK(output[0], '\0');
    }

    char list[] = "rule\0--list\0";
    message_test_run(list, sizeof(list), output, sizeof(output));
    NSData *json = [NSData dataWithBytes:output length:strlen(output)];
    NSArray *rules = [NSJSONSerialization JSONObjectWithData:json options:0 error:NULL];
    TEST_CHECK(rules.count, array_count(labels));
    for (NSUInteger i = 0; i < rules.count && i < array_count(labels); ++i) {
        const char *label = [rules[i][@"label"] UTF8String];
        TEST_CHECK(string_equals(label, labels[i]), true);
        if (!label || strlen(label) >= sizeof(labels[i])) continue;
        char remove[sizeof(labels[i]) + 32] = "rule\0--remove\0";
        size_t at = sizeof("rule\0--remove");
        strcpy(remove + at, label);
        message_test_run(remove, at + strlen(label) + 2, output, sizeof(output));
        TEST_CHECK(output[0], '\0');
    }
    TEST_CHECK(buf_len(g_window_manager.rules), 0);
    for (int i = 0; i < buf_len(g_window_manager.rules); ++i) rule_destroy(&g_window_manager.rules[i]);
    buf_free(g_window_manager.rules);
)

TEST_FUNC(message_rule_grid_round_trips_unsigned_components,
    TEST_OVERRIDE(g_window_manager.rules, NULL);
    char add[] = "rule\0--add\0app=Editor\0grid=4294967295:2147483648:0:1:2147483648:4294967294\0";
    char list[] = "rule\0--list\0";
    char output[1024];
    message_test_run(add, sizeof(add), output, sizeof(output));
    TEST_CHECK(output[0], '\0');
    message_test_run(list, sizeof(list), output, sizeof(output));
    NSData *json = [NSData dataWithBytes:output length:strlen(output)];
    NSArray *rules = [NSJSONSerialization JSONObjectWithData:json options:0 error:NULL];
    TEST_CHECK(rules.count, 1UL);
    TEST_CHECK([rules.firstObject[@"grid"] isEqual:@"4294967295:2147483648:0:1:2147483648:4294967294"], true);
    for (int i = 0; i < buf_len(g_window_manager.rules); ++i) rule_destroy(&g_window_manager.rules[i]);
    buf_free(g_window_manager.rules);
)

static NSDictionary *message_rule_explain_test_query(uint32_t wid)
{
    char frame[64] = "rule\0--explain\0";
    size_t at = sizeof("rule\0--explain");
    int length = snprintf(frame + at, sizeof(frame) - at, "%" PRIu32, wid);
    char output[8192];
    message_test_run(frame, at + length + 2, output, sizeof(output));
    NSData *json = [NSData dataWithBytes:output length:strlen(output)];
    return [NSJSONSerialization JSONObjectWithData:json options:0 error:NULL];
}

TEST_FUNC(message_rule_explain_reports_winners_without_mutation,
    TEST_OVERRIDE(g_window_manager.rules, NULL);
    TEST_OVERRIDE(g_window_manager.window, (struct table) {0});
    table_init(&g_window_manager.window, 4, hash_wm, compare_wm);
    struct application app = { .name = "Editor" };
    struct window window = { .id = UINT32_MAX, .is_root = true, .application = &app,
        .title = CFSTR("Notes"), .identifier = CFSTR("main"), .role = kAXWindowRole, .subrole = kAXStandardWindowSubrole };
    window.id_ptr = &window.id;
    table_add(&g_window_manager.window, &window.id, &window);
    NSDictionary *empty = message_rule_explain_test_query(window.id);
    TEST_CHECK(empty != nil, true);
    TEST_CHECK([empty[@"rules"] count], 0UL);
    TEST_CHECK([empty[@"effects"] count], 0UL);

    struct rule_warning_state warning = {0};
    struct rule stale = { .owner = RULE_OWNER_NATIVE, .generation = 7, .warning_state = &warning,
        .target_unavailable = true, .effects = { .sticky = RULE_PROP_ON, .flags = RULE_FOLLOW_SPACE } };
    buf_push(g_window_manager.rules, stale);
    char first[] = "--add\0label=quoted\"é\0app=^Editor$\0title!=^Temp\0identifier=main\0manage=off\0opacity=0.5\0";
    char second[] = "--add\0role=AXWindow\0subrole=AXStandardWindow\0opacity=0.5\0";
    char miss[] = "--add\0app=^Other$\0title!=Notes\0identifier=main\0sticky=off\0";
    char once[] = "--add\0--one-shot\0app=Editor\0manage=on\0";
    char *commands[] = { first, second, miss, once };
    for (size_t i = 0; i < array_count(commands); ++i) handle_domain_rule(NULL, message_test_token("rule"), commands[i]);
    TEST_CHECK(buf_len(g_window_manager.rules), 5);
    if (buf_len(g_window_manager.rules) == 5) {
        g_window_manager.rules[1].effects.sid = 7000000000ULL;
        struct window before = window;
        char frame[] = "rule\0--explain\0" "4294967295\0";
        char a[8192], b[8192];
        message_test_run(frame, sizeof(frame), a, sizeof(a));
        message_test_run(frame, sizeof(frame), b, sizeof(b));
        TEST_CHECK(strcmp(a, b), 0);
        NSDictionary *report = message_rule_explain_test_query(window.id);
        TEST_CHECK([report[@"window"] unsignedIntValue], UINT32_MAX);
        TEST_CHECK([report[@"eligible"] boolValue], true);
        NSArray *entries = report[@"rules"];
        TEST_CHECK(entries.count, 5UL);
        if (entries.count == 5) {
            TEST_CHECK([entries[0][@"owner"] isEqual:@"native"], true);
            TEST_CHECK([entries[0][@"target-error"] isEqual:@"index-unavailable-at-load"], true);
            TEST_CHECK([entries[1][@"label"] isEqual:@"quoted\"é"], true);
            TEST_CHECK([entries[1][@"conditions"][@"title"] isEqual:@YES], true);
            TEST_CHECK([entries[3][@"conditions"][@"app"] isEqual:@NO], true);
            TEST_CHECK([entries[3][@"conditions"][@"title"] isEqual:@NO], true);
            TEST_CHECK([entries[3][@"conditions"][@"identifier"] isEqual:@YES], true);
            TEST_CHECK([entries[3][@"effects-skip"] isEqual:@"conditions"], true);
            TEST_CHECK([entries[4][@"manage-skip"] isEqual:@"one-shot"], true);
        }
        NSDictionary *effects = report[@"effects"];
        TEST_CHECK([effects[@"manage"][@"value"] isEqual:@NO], true);
        TEST_CHECK([effects[@"manage"][@"rule"] intValue], 1);
        TEST_CHECK([effects[@"opacity"][@"rule"] intValue], 2);
        TEST_CHECK([effects[@"opacity"][@"value"] floatValue], 0.5f);
        TEST_CHECK([effects[@"sticky"][@"value"] isEqual:@YES], true);
        TEST_CHECK([effects[@"space"][@"value"] unsignedLongLongValue], 7000000000ULL);
        TEST_CHECK([effects[@"follow_space"][@"value"] isEqual:@NO], true);
        TEST_CHECK(warning.pending_generation, 0ULL);
        TEST_CHECK(warning.emitted_generation, 0ULL);
        TEST_CHECK(memcmp(&before, &window, sizeof(window)), 0);
        TEST_CHECK(buf_len(g_window_manager.rules), 5);
        TEST_CHECK(rule_check_flag(&g_window_manager.rules[4], RULE_ONE_SHOT_REMOVE), false);
        TEST_CHECK(g_window_manager.rules[4].one_shot_window_id, 0U);

        struct rule_effects *last = &g_window_manager.rules[2].effects;
        last->did = 91;
        last->flags |= RULE_FOLLOW_SPACE | RULE_LAYER;
        last->layer = LAYER_ABOVE;
        last->mff = RULE_PROP_OFF;
        last->fullscreen = RULE_PROP_ON;
        last->grid[0] = last->grid[1] = last->grid[4] = last->grid[5] = 1;
        last->scratchpad = string_copy("pad");
        effects = message_rule_explain_test_query(window.id)[@"effects"];
        TEST_CHECK(effects[@"space"] == nil, true);
        TEST_CHECK([effects[@"display"][@"value"] intValue], 91);
        TEST_CHECK([effects[@"follow_space"][@"value"] isEqual:@YES], true);
        TEST_CHECK([effects[@"sub-layer"][@"value"] isEqual:@"above"], true);
        TEST_CHECK([effects[@"mouse_follows_focus"][@"value"] isEqual:@NO], true);
        TEST_CHECK([effects[@"native-fullscreen"][@"value"] isEqual:@YES], true);
        TEST_CHECK([effects[@"grid"][@"value"] count], 6UL);
        TEST_CHECK([effects[@"scratchpad"][@"value"] isEqual:@"pad"], true);
        TEST_OVERRIDE(rule_effects_string_copy, message_test_string_copy_failure);
        message_test_run(frame, sizeof(frame), a, sizeof(a));
        TEST_CHECK(a[0], FAILURE_MESSAGE[0]);
        TEST_CHECK(strcmp(last->scratchpad, "pad"), 0);
    }
    for (int i = 0; i < buf_len(g_window_manager.rules); ++i) rule_destroy(&g_window_manager.rules[i]);
    buf_free(g_window_manager.rules);
    table_free(&g_window_manager.window);
)

TEST_FUNC(message_rule_explain_observes_the_two_different_role_gates,
    TEST_OVERRIDE(g_window_manager.rules, NULL);
    TEST_OVERRIDE(g_window_manager.window, (struct table) {0});
    table_init(&g_window_manager.window, 4, hash_wm, compare_wm);
    struct application app = { .name = "Editor" };
    struct window window = { .id = 17, .is_root = true, .application = &app,
                             .role = kAXWindowRole, .subrole = kAXDialogSubrole };
    window.id_ptr = &window.id;
    table_add(&g_window_manager.window, &window.id, &window);
    char implicit[] = "--add\0app=Editor\0manage=on\0sticky=on\0";
    char explicit[] = "--add\0subrole=AXDialog\0manage=on\0";
    char disable[] = "--add\0app=Editor\0manage=off\0";
    handle_domain_rule(NULL, message_test_token("rule"), implicit);
    NSDictionary *report = message_rule_explain_test_query(window.id);
    TEST_CHECK([report[@"rules"][0][@"manage-skip"] isEqual:@"implicit-subrole"], true);
    TEST_CHECK([report[@"rules"][0][@"effects-skip"] isEqual:@"implicit-subrole"], true);
    TEST_CHECK([report[@"effects"] count], 0UL);
    handle_domain_rule(NULL, message_test_token("rule"), explicit);
    report = message_rule_explain_test_query(window.id);
    TEST_CHECK([report[@"effects"][@"manage"][@"rule"] intValue], 1);
    TEST_CHECK([report[@"effects"][@"sticky"][@"value"] isEqual:@YES], true);
    TEST_CHECK(window_check_rule_flag(&window, WINDOW_RULE_MANAGED), false);
    handle_domain_rule(NULL, message_test_token("rule"), disable);
    report = message_rule_explain_test_query(window.id);
    TEST_CHECK([report[@"effects"][@"manage"][@"rule"] intValue], 2);
    TEST_CHECK(report[@"effects"][@"sticky"] == nil, true);
    window.is_root = false;
    report = message_rule_explain_test_query(window.id);
    TEST_CHECK([report[@"rules"][0][@"effects-skip"] isEqual:@"not-root"], true);
    TEST_CHECK([report[@"effects"] count], 0UL);
    for (int i = 0; i < buf_len(g_window_manager.rules); ++i) rule_destroy(&g_window_manager.rules[i]);
    buf_free(g_window_manager.rules);
    table_free(&g_window_manager.window);
)

TEST_FUNC(message_rule_explain_rejects_bad_ids_trailing_arguments_and_stale_windows,
    TEST_OVERRIDE(g_window_manager.window, (struct table) {0});
    table_init(&g_window_manager.window, 4, hash_wm, compare_wm);
    struct application app = { .name = "Editor" };
    struct window window = { .id = 1, .application = &app };
    table_add(&g_window_manager.window, &window.id, &window);
    char *inputs[] = { "", "0", "4294967296", "-1", "1", "2", "recent" };
    char output[256];
    for (size_t i = 0; i < array_count(inputs); ++i) {
        char frame[64] = "rule\0--explain\0";
        size_t at = sizeof("rule\0--explain");
        strcpy(frame + at, inputs[i]);
        message_test_run(frame, at + strlen(inputs[i]) + 2, output, sizeof(output));
        TEST_CHECK(output[0], FAILURE_MESSAGE[0]);
    }
    window.id_ptr = &window.id;
    char trailing[] = "rule\0--explain\0" "1\0extra\0";
    message_test_run(trailing, sizeof(trailing), output, sizeof(output));
    TEST_CHECK(output[0], FAILURE_MESSAGE[0]);
    table_free(&g_window_manager.window);
)

#define MESSAGE_MODE_RUN(frame) message_test_run((frame), sizeof(frame), output, sizeof(output))
#define MESSAGE_MODE_REJECT(frame) do { MESSAGE_MODE_RUN(frame); TEST_CHECK((unsigned char) output[0], (unsigned char) FAILURE_MESSAGE[0]); } while (0)
TEST_FUNC(message_mode_domain_is_exclusive_strict_and_json_safe,
{
    TEST_OVERRIDE(message_mode_activate, message_mode_test_activate);
    TEST_OVERRIDE(message_mode_deactivate, message_mode_test_deactivate);
    TEST_OVERRIDE(message_mode_snapshot_create, message_mode_test_snapshot);
    TEST_OVERRIDE(message_mode_snapshot_destroy, message_mode_test_snapshot_destroy);
    message_mode_test_activate_calls = 0;
    message_mode_test_deactivate_calls = 0;
    message_mode_test_error = DECLARATIVE_MODES_ERROR_NONE;
    message_mode_test_fail = false;
    message_mode_test_name_ok = false;
    char output[512];

    char activate[] = "mode\0--activate\0work\0";
    MESSAGE_MODE_RUN(activate);
    TEST_CHECK(output[0], '\0');
    TEST_CHECK(message_mode_test_activate_calls, 1UL);
    TEST_CHECK(message_mode_test_name_ok, true);

    char invalid_missing[] = "mode\0--activate\0";
    char invalid_trailing[] = "mode\0--activate\0work\0extra\0";
    char invalid_combined[] = "mode\0--activate\0work\0--query\0";
    char invalid_deactivate[] = "mode\0--deactivate\0extra\0";
    char invalid_query[] = "mode\0--query\0extra\0";
    char invalid_list[] = "mode\0--list\0extra\0";
    char invalid_empty[] = "mode\0";
    char activate_hidden[] = "mode\0--activate\0work\0\0--query\0";
    char deactivate_hidden[] = "mode\0--deactivate\0\0ignored\0";
    char query_hidden[] = "mode\0--query\0\0ignored\0";
    char list_hidden[] = "mode\0--list\0\0ignored\0";
    MESSAGE_MODE_REJECT(invalid_missing); MESSAGE_MODE_REJECT(invalid_trailing); MESSAGE_MODE_REJECT(invalid_combined);
    MESSAGE_MODE_REJECT(invalid_deactivate); MESSAGE_MODE_REJECT(invalid_query); MESSAGE_MODE_REJECT(invalid_list);
    MESSAGE_MODE_REJECT(invalid_empty); MESSAGE_MODE_REJECT(activate_hidden); MESSAGE_MODE_REJECT(deactivate_hidden);
    MESSAGE_MODE_REJECT(query_hidden); MESSAGE_MODE_REJECT(list_hidden);
    TEST_CHECK(message_mode_test_activate_calls, 1UL);
    TEST_CHECK(message_mode_test_deactivate_calls, 0UL);

    char deactivate[] = "mode\0--deactivate\0";
    MESSAGE_MODE_RUN(deactivate);
    TEST_CHECK(output[0], '\0');
    TEST_CHECK(message_mode_test_deactivate_calls, 1UL);

    char query[] = "mode\0--query\0";
    MESSAGE_MODE_RUN(query);
    TEST_CHECK(strcmp(output, "\"quo\\\"te\\\\line\\u000a\"\n"), 0);
    char list[] = "mode\0--list\0";
    MESSAGE_MODE_RUN(list);
    TEST_CHECK(strcmp(output, "{\"modes\":[\"plain\",\"quo\\\"te\\\\line\\u000a\",\"模式\"],\"active\":\"quo\\\"te\\\\line\\u000a\"}\n"), 0);

    struct declarative_mode_snapshot null_snapshot = { .names = (char *[]) { "plain" }, .count = 1 };
    char *null_json = mode_json_snapshot(&null_snapshot, true);
    TEST_CHECK(null_json != NULL, true);
    if (null_json) { TEST_CHECK(strcmp(null_json, "{\"modes\":[\"plain\"],\"active\":null}\n"), 0); free(null_json); }

    struct error_case { enum declarative_modes_error_code code; const char *text; bool retry; } errors[] = {
        { DECLARATIVE_MODES_ERROR_EXPLICIT_MODE_NOT_FOUND, "not declared", false },
        { DECLARATIVE_MODES_ERROR_INVALID_MODEL, "terminal runtime invariant", false },
        { DECLARATIVE_MODES_ERROR_ACTIVE_MODE_NOT_FOUND, "terminal runtime invariant", false },
        { DECLARATIVE_MODES_ERROR_TERMINAL, "terminal runtime invariant", false },
        { DECLARATIVE_MODES_ERROR_NONE, "terminal runtime invariant", false },
        { DECLARATIVE_MODES_ERROR_RESOURCE, "runtime resource is unavailable", true },
        { DECLARATIVE_MODES_ERROR_UNAVAILABLE, "mode runtime is unavailable", false },
        { DECLARATIVE_MODES_ERROR_RECONCILIATION_REQUIRED, "asynchronous reconciliation settles", true }
    };
    message_mode_test_fail = true;
    for (size_t i = 0; i < array_count(errors); ++i) {
        message_mode_test_error = errors[i].code;
        char failure[] = "mode\0--activate\0work\0";
        MESSAGE_MODE_RUN(failure);
        TEST_CHECK(strstr(output, errors[i].text) != NULL, true);
        TEST_CHECK(strstr(output, "retry") != NULL, errors[i].retry);
    }
    TEST_CHECK(message_mode_test_activate_calls, 1UL + array_count(errors));
    message_mode_test_error = DECLARATIVE_MODES_ERROR_RESOURCE;
    char deactivate_failure[] = "mode\0--deactivate\0";
    MESSAGE_MODE_RUN(deactivate_failure);
    TEST_CHECK(strstr(output, "runtime resource is unavailable") != NULL, true);
    TEST_CHECK(message_mode_test_deactivate_calls, 2UL);
    TEST_RESTORE(message_mode_activate);
    TEST_RESTORE(message_mode_deactivate);
    TEST_RESTORE(message_mode_snapshot_create);
    TEST_RESTORE(message_mode_snapshot_destroy);
});
#undef MESSAGE_MODE_REJECT
#undef MESSAGE_MODE_RUN

static int message_serialization_visible_fallback_calls;
static bool message_serialization_visible_fallback(uint64_t sid)
{
    (void) sid;
    ++message_serialization_visible_fallback_calls;
    return true;
}

TEST_FUNC(message_window_visibility_uses_topology_snapshot_before_live_query,
{
    TEST_SAVE(window_test_serialization_space_is_visible);
    window_test_serialization_space_is_visible = message_serialization_visible_fallback;
    NSArray *topology = @[
        @{ @"Display Identifier": @"one", @"Current Space": @{ @"id64": @3 },
           @"Spaces": @[ @{ @"id64": @3 }, @{ @"id64": @4 } ] }
    ];
    struct window_serialization_context context = {
        .managed_display_spaces = (CFArrayRef) topology,
        .has_managed_display_spaces_snapshot = true
    };

    message_serialization_visible_fallback_calls = 0;
    TEST_CHECK(window_serialization_space_is_visible(&context, 3), true);
    TEST_CHECK(window_serialization_space_is_visible(&context, 4), false);
    TEST_CHECK(message_serialization_visible_fallback_calls, 0);

    // Unknown Space, missing snapshot, or no context fall back to the live query.
    TEST_CHECK(window_serialization_space_is_visible(&context, 99), true);
    context.managed_display_spaces = NULL;
    TEST_CHECK(window_serialization_space_is_visible(&context, 3), true);
    context.managed_display_spaces = (CFArrayRef) topology;
    context.has_managed_display_spaces_snapshot = false;
    TEST_CHECK(window_serialization_space_is_visible(&context, 4), true);
    TEST_CHECK(window_serialization_space_is_visible(NULL, 4), true);
    TEST_CHECK(message_serialization_visible_fallback_calls, 4);

    // The visibility property alone captures topology for the query.
    TEST_CHECK(window_manager_query_needs_topology(WINDOW_PROPERTY_IS_VISIBLE), true);
    TEST_CHECK(window_manager_query_needs_topology(WINDOW_PROPERTY_ID), false);

});

TEST_FUNC(message_keyboard_mode_query_is_strict_and_json_safe,
{
    const char json[] =
      "{\"version\":3,\"keyboard\":{\"bindings\":[{\"key\":\"r\",\"cases\":[{"
      "\"disposition\":\"consume\",\"transition\":\"resize\\\"mode\"}]}],"
      "\"modes\":[{\"name\":\"resize\\\"mode\",\"bindings\":[]}]}}";
    struct declarative_config_model *model = NULL;
    struct declarative_error error = {0};
    TEST_CHECK(declarative_config_parse_bytes((const uint8_t *)json, strlen(json), "mode-query.jsonc", &model, &error), true);
    if (model) {
        TEST_CHECK(model->keyboard.bindings[0].keystroke.keycode, kVK_ANSI_R);
        hotkey_manager_install_config(&model->keyboard);
        TEST_CHECK(hotkey_test_active_mode(), HOTKEY_TRANSITION_DEFAULT);
        struct hotkey_match_result direct_match;
        TEST_CHECK(hotkey_test_match(&model->keyboard, HOTKEY_TRANSITION_DEFAULT, kVK_ANSI_R,
                                     0, NULL, NULL, NULL, &direct_match), true);
        CGEventRef enter = CGEventCreateKeyboardEvent(NULL, kVK_ANSI_R, true);
        CGEventSetFlags(enter, 0);
        TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyDown, enter, NULL) == NULL, true);
        CFRelease(enter);

        char message[] = "--keyboard-mode\0";
        FILE *response = tmpfile();
        TEST_CHECK(response != NULL, true);
        if (response) {
            handle_domain_query(response, message_test_token("query"), message, sizeof(message));
            rewind(response);
            char output[256] = {0};
            fread(output, 1, sizeof(output) - 1, response);
            TEST_CHECK(strcmp(output, "{\"name\":\"resize\\\"mode\"}\n"), 0);
            fclose(response);
        }

        char trailing[] = "--keyboard-mode\0extra\0";
        response = tmpfile();
        TEST_CHECK(response != NULL, true);
        if (response) {
            handle_domain_query(response, message_test_token("query"), trailing, sizeof(trailing));
            rewind(response);
            char output[256] = {0};
            fread(output, 1, sizeof(output) - 1, response);
            TEST_CHECK(strstr(output, "does not accept trailing arguments") != NULL, true);
            fclose(response);
        }
        hotkey_manager_install_config(NULL);
        declarative_config_destroy(model);
    }
})

static NSDictionary *message_test_keyboard_json(const char *wire, size_t length)
{
    char *message = malloc(length);
    if (!message) return nil;
    memcpy(message, wire, length);
    char *output = NULL;
    size_t size = 0;
    FILE *response = open_memstream(&output, &size);
    if (response) handle_message(response, message, length);
    free(message);
    NSDictionary *json = nil;
    if (response && fclose(response) == 0 && size && output[0] != DAEMON_MESSAGE_FAILURE_MARKER) {
        id object = [NSJSONSerialization JSONObjectWithData:[NSData dataWithBytes:output length:size] options:0 error:NULL];
        if ([object isKindOfClass:[NSDictionary class]]) json = object;
    }
    free(output);
    return json;
}

#define TEST_KEYBOARD_JSON(wire) message_test_keyboard_json(wire, sizeof(wire))

TEST_FUNC(message_keyboard_inspector_explains_overrides_and_lists_loaded_bindings,
{
    const char json[] =
        "{\"version\":3,\"keyboard\":{\"bindings\":[{\"key\":\"h\",\"modifiers\":[\"ctrl\"],\"repeat\":false,\"cases\":["
        "{\"application\":{\"name\":\"Rex Beta\"},\"window\":{\"title_prefix\":\"Settings - \"},"
        "\"disposition\":\"consume\",\"transition\":\"resize\\\"mode\",\"action\":["
        "{\"type\":\"focus_window\",\"direction\":\"west\",\"robust\":true},"
        "{\"type\":\"yabai_command\",\"arguments\":[\"rule\",\"literal=\\\"a\\\\b\\n\"]}]},"
        "{\"application\":{\"name\":\"Rex Beta\"},\"disposition\":\"pass_through\"},"
        "{\"disposition\":\"consume_only\"}]}],"
        "\"modes\":[{\"name\":\"resize\\\"mode\",\"capture_unbound\":true,\"timeout_ms\":400,\"bindings\":["
        "{\"key\":\"escape\",\"cases\":[{\"disposition\":\"consume\",\"transition\":\"default\"}]}]}]}}";
    struct declarative_config_model *model = NULL;
    struct declarative_error error = {0};
    TEST_CHECK(declarative_config_parse_bytes((const uint8_t *)json, strlen(json), "inspector.jsonc", &model, &error), true);
    if (!model) return false;
    hotkey_manager_install_config(&model->keyboard);
    TEST_SAVE(hotkey_manager.front_pid);
    TEST_SAVE(hotkey_manager.front_name);
    TEST_SAVE(hotkey_manager.front_bundle_id);
    TEST_SAVE(hotkey_manager.front_window_title);
    hotkey_manager_set_frontmost(123, "com.example.rex", "Rex Beta");
    hotkey_manager_update_focused_window_title(123, "Settings - PRIVATE-TITLE");

    NSDictionary *list = TEST_KEYBOARD_JSON("keyboard\0--list\0");
    TEST_CHECK([list[@"mode"] isEqual:@"default"], true);
    TEST_CHECK([list[@"bindings"] count], 1U);
    NSDictionary *binding = [list[@"bindings"] firstObject];
    TEST_CHECK([binding[@"keycode"] unsignedIntValue], kVK_ANSI_H);
    TEST_CHECK([binding[@"modifiers"] isEqual:@[@"ctrl"]], true);
    NSArray *cases = binding[@"cases"];
    TEST_CHECK([cases count], 3U);
    NSDictionary *first = [cases firstObject];
    TEST_CHECK([first[@"transition"] isEqual:@"resize\"mode"], true);
    TEST_CHECK([first[@"window"][@"title_prefix"] isEqual:@"Settings - "], true);
    NSDictionary *focus = [first[@"actions"] firstObject];
    TEST_CHECK([focus[@"type"] isEqual:@"focus_window"], true);
    TEST_CHECK([focus[@"direction"] isEqual:@"west"], true);
    TEST_CHECK([focus[@"robust"] boolValue], true);
    NSDictionary *command = [first[@"actions"] lastObject];
    TEST_CHECK([command[@"arguments"] isEqual:(@[@"rule", @"literal=\"a\\b\n"])], true);

    NSDictionary *explain = TEST_KEYBOARD_JSON("keyboard\0--explain\0ctrl+h\0");
    TEST_CHECK([explain[@"matched"] boolValue], true);
    TEST_CHECK([explain[@"case_index"] unsignedIntValue], 0U);
    TEST_CHECK([explain[@"disposition"] isEqual:@"consume"], true);
    TEST_CHECK([explain[@"delivery"] isEqual:@"consumed"], true);
    TEST_CHECK([explain[@"actions"] isEqual:first[@"actions"]], true);
    TEST_CHECK([explain[@"transition"] isEqual:first[@"transition"]], true);
    TEST_CHECK([[explain description] containsString:@"PRIVATE-TITLE"], false);
    TEST_CHECK([[list description] containsString:@"PRIVATE-TITLE"], false);
    TEST_CHECK([explain[@"case_reasons"] isEqual:(@[@"matched", @"not_reached", @"not_reached"])], true);

    hotkey_manager_update_focused_window_title(123, "Terminal - ANOTHER-PRIVATE-TITLE");
    explain = TEST_KEYBOARD_JSON("keyboard\0--explain\0ctrl+h\0");
    TEST_CHECK([explain[@"case_index"] unsignedIntValue], 1U);
    TEST_CHECK([explain[@"disposition"] isEqual:@"pass_through"], true);
    TEST_CHECK([explain[@"delivery"] isEqual:@"passed_through"], true);
    TEST_CHECK([explain[@"case_reasons"] isEqual:(@[@"title_prefix_mismatch", @"matched", @"not_reached"])], true);
    TEST_CHECK([[explain description] containsString:@"ANOTHER-PRIVATE-TITLE"], false);
    hotkey_manager_set_frontmost(124, "com.example.mail", "Mail");
    explain = TEST_KEYBOARD_JSON("keyboard\0--explain\0ctrl+0x04\0");
    TEST_CHECK([explain[@"case_index"] unsignedIntValue], 2U);
    TEST_CHECK([explain[@"case_reasons"] isEqual:(@[@"application_name_mismatch", @"application_name_mismatch", @"matched"])], true);

    TEST_OVERRIDE(hotkey_manager.active_mode, 0);
    list = TEST_KEYBOARD_JSON("keyboard\0--list\0");
    TEST_CHECK([list[@"mode"] isEqual:@"resize\"mode"], true);
    TEST_CHECK([list[@"capture_unbound"] boolValue], true);
    TEST_CHECK([list[@"timeout_ms"] unsignedIntValue], 400U);
    TEST_CHECK([list[@"bindings"] count], 1U);
    binding = [list[@"bindings"] firstObject];
    TEST_CHECK([binding[@"keycode"] unsignedIntValue], kVK_Escape);
    explain = TEST_KEYBOARD_JSON("keyboard\0--explain\0ctrl+h\0");
    TEST_CHECK([explain[@"outcome"] isEqual:@"unbound"], true);
    TEST_CHECK([explain[@"matched"] boolValue], false);
    TEST_CHECK([explain[@"capture_unbound"] boolValue], true);
    TEST_CHECK([explain[@"delivery"] isEqual:@"consumed"], true);
    TEST_CHECK([explain[@"disposition"] isEqual:[NSNull null]], true);
    explain = TEST_KEYBOARD_JSON("keyboard\0--explain\0escape\0");
    TEST_CHECK([explain[@"transition"] isEqual:@"default"], true);
    TEST_CHECK(hotkey_test_active_mode(), 0);
    hotkey_manager_install_config(NULL);
    declarative_config_destroy(model);
})

#define BAD_KEYBOARD_WIRE(wire, error) { wire, sizeof(wire), error }
TEST_FUNC(message_keyboard_inspector_rejects_bad_frames_and_chords,
{
    static const struct { const char *wire; size_t length; const char *error; } bad[] = {
        BAD_KEYBOARD_WIRE("keyboard\0", "invalid or trailing arguments"),
        BAD_KEYBOARD_WIRE("keyboard\0--list\0extra\0", "invalid or trailing arguments"),
        BAD_KEYBOARD_WIRE("keyboard\0--list\0\0", "invalid or trailing arguments"),
        BAD_KEYBOARD_WIRE("keyboard\0--explain\0", "invalid or trailing arguments"),
        BAD_KEYBOARD_WIRE("keyboard\0--explain\0h\0extra\0", "invalid or trailing arguments"),
        BAD_KEYBOARD_WIRE("keyboard\0--unknown\0", "unknown keyboard command"),
        BAD_KEYBOARD_WIRE("keyboard\0--explain\0ctrl++h\0", "invalid keyboard chord"),
        BAD_KEYBOARD_WIRE("keyboard\0--explain\0ctrl+\0", "invalid keyboard chord"),
        BAD_KEYBOARD_WIRE("keyboard\0--explain\0+h\0", "invalid keyboard chord"),
        BAD_KEYBOARD_WIRE("keyboard\0--explain\0ctrl\0", "invalid keyboard chord"),
        BAD_KEYBOARD_WIRE("keyboard\0--explain\0ctrl+cmd+ctrl+h\0", "invalid keyboard chord"),
        BAD_KEYBOARD_WIRE("keyboard\0--explain\0hyper+left_ctrl+h\0", "invalid keyboard chord"),
        BAD_KEYBOARD_WIRE("keyboard\0--explain\0ctrl+0x10000\0", "invalid keyboard chord"),
        BAD_KEYBOARD_WIRE("keyboard\0--explain\0ctrl+0x+1\0", "invalid keyboard chord"),
        BAD_KEYBOARD_WIRE("keyboard\0--explain\0ctrl+0x\0", "invalid keyboard chord"),
        BAD_KEYBOARD_WIRE("keyboard\0--explain\0ctrl+0x 1\0", "invalid keyboard chord"),
        BAD_KEYBOARD_WIRE("keyboard\0--explain\0ctrl+ h\0", "invalid keyboard chord"),
        BAD_KEYBOARD_WIRE("keyboard\0--explain\0ctrl+\xff\0", "invalid keyboard chord"),
    };
    for (size_t i = 0; i < array_count(bad); ++i) {
        char wire[128];
        memcpy(wire, bad[i].wire, bad[i].length);
        char *output = NULL;
        size_t length = 0;
        FILE *response = open_memstream(&output, &length);
        if (!response) return false;
        handle_message(response, wire, bad[i].length);
        TEST_CHECK(fclose(response), 0);
        TEST_CHECK(length > 0 && output[0] == DAEMON_MESSAGE_FAILURE_MARKER, true);
        TEST_CHECK(output && strstr(output, bad[i].error) != NULL, true);
        free(output);
    }
    hotkey_manager_install_config(NULL);
    NSDictionary *disabled = TEST_KEYBOARD_JSON("keyboard\0--explain\0h\0");
    TEST_CHECK([disabled[@"outcome"] isEqual:@"disabled"], true);
    TEST_CHECK([disabled[@"delivery"] isEqual:@"passed_through"], true);
})

#undef BAD_KEYBOARD_WIRE
#undef TEST_KEYBOARD_JSON

TEST_FUNC(message_keyboard_show_checks_arity_and_lifecycle_before_requesting_ui,
{
    TEST_OVERRIDE(hotkey_manager.lifecycle_started, false);
    char show[] = "keyboard\0--show\0";
    char trailing[] = "keyboard\0--show\0extra\0";
    struct { char *wire; size_t length; const char *error; } requests[] = {
        { show, sizeof(show), "keyboard cheat sheet is unavailable" },
        { trailing, sizeof(trailing), "invalid or trailing arguments" }
    };
    for (size_t i = 0; i < array_count(requests); ++i) {
        char *output = NULL;
        size_t size = 0;
        FILE *response = open_memstream(&output, &size);
        if (!response) return false;
        handle_message(response, requests[i].wire, requests[i].length);
        TEST_CHECK(fclose(response), 0);
        TEST_CHECK(size && output[0] == DAEMON_MESSAGE_FAILURE_MARKER, true);
        TEST_CHECK(output && strstr(output, requests[i].error) != NULL, true);
        free(output);
    }
})

static dispatch_function_t message_test_keyboard_show_callback;
static int message_test_keyboard_show_submissions;

static void message_test_keyboard_show_submit(dispatch_function_t callback)
{
    message_test_keyboard_show_callback = callback;
    ++message_test_keyboard_show_submissions;
}

TEST_FUNC(message_keyboard_show_yabai_command_queues_one_main_thread_request,
{
    TEST_OVERRIDE(hotkey_manager.lifecycle_started, true);
    TEST_OVERRIDE(hotkey_cheat_sheet_submit, message_test_keyboard_show_submit);
    TEST_OVERRIDE(hotkey_cheat_sheet_pending, false);
    TEST_OVERRIDE(message_test_keyboard_show_callback, NULL);
    TEST_OVERRIDE(message_test_keyboard_show_submissions, 0);
    struct hotkey_action show = { .type = HOTKEY_ACTION_YABAI_COMMAND };
    const char arguments[] = "keyboard\0--show\0";
    memcpy(show.data.yabai_command.bytes, arguments, sizeof(arguments));
    show.data.yabai_command.length = sizeof(arguments);
    TEST_CHECK(hotkey_execute_yabai_command(&show), true);
    TEST_CHECK(message_test_keyboard_show_callback, hotkey_cheat_sheet_show_main);
    TEST_CHECK(message_test_keyboard_show_submissions, 1);
    TEST_CHECK(hotkey_execute_yabai_command(&show), true);
    TEST_CHECK(message_test_keyboard_show_submissions, 1);
    TEST_CHECK(hotkey_cheat_sheet_panel, nil);

    const char bad_arguments[] = "keyboard\0--show\0extra\0";
    memcpy(show.data.yabai_command.bytes, bad_arguments, sizeof(bad_arguments));
    show.data.yabai_command.length = sizeof(bad_arguments);
    TEST_CHECK(hotkey_execute_yabai_command(&show), false);
    TEST_CHECK(message_test_keyboard_show_submissions, 1);
})

struct message_hotkey_action_capture
{
    int count;
    bool result;
    struct hotkey_action action;
};

static bool message_test_capture_hotkey_action(const struct hotkey_action *action, void *context)
{
    struct message_hotkey_action_capture *capture = context;
    capture->action = *action;
    ++capture->count;
    return capture->result;
}

TEST_FUNC(message_zones_replace_preserves_ordinary_drag_and_settings,
{
    struct zone_set saved = drag_zones;
    float dim = g_window_manager.inactive_window_dim;
    enum view_type layout = g_space_manager.layout;
    uint32_t balance = g_space_manager.auto_balance;
    uint32_t generation = drop_overlay.generation;
    char wire[] = "zones\0--set\0[{\"rect\":[0,0,50,100],\"float\":true},{\"rect\":[50,0,50,100],\"float\":true}]\0";
    FILE *response = tmpfile();
    TEST_CHECK(response != NULL, true);
    if (response) {
        g_window_manager.inactive_window_dim = 0.4f;
        g_space_manager.layout = VIEW_BSP;
        g_space_manager.auto_balance = 1;
        handle_message(response, wire, sizeof(wire));
        TEST_CHECK(ftell(response), 0L);
        TEST_CHECK(drag_zones.count, 2);
        TEST_CHECK(g_window_manager.inactive_window_dim == 0.4f, true);
        TEST_CHECK(g_space_manager.layout, VIEW_BSP);
        TEST_CHECK(g_space_manager.auto_balance, 1u);
        TEST_CHECK(drop_overlay.generation, generation);
        fclose(response);
    }
    g_window_manager.inactive_window_dim = dim;
    g_space_manager.layout = layout;
    g_space_manager.auto_balance = balance;
    drag_zones = saved;
})

TEST_FUNC(message_window_focus_boundary_options_are_atomic,
{
    struct message_hotkey_action_capture capture = {.result = true};
    hotkey_test_set_action_executor(message_test_capture_hotkey_action, &capture);
    char valid[] = "--focus\0east\0--boundary\0display\0--on-boundary\0wrap\0--include-floating\0off\0";
    char invalid[] = "--focus-robust\0west\0--boundary\0space\0--boundary\0display\0";
    FILE *response = tmpfile();
    TEST_CHECK(response != NULL, true);
    if (response) {
        handle_domain_window(response, message_test_token("window"), valid);
        TEST_CHECK(ftell(response), 0L);
        TEST_CHECK(capture.count, 1);
        TEST_CHECK(capture.action.data.focus_window.boundary, HOTKEY_FOCUS_BOUNDARY_DISPLAY);
        TEST_CHECK(capture.action.data.focus_window.on_boundary, HOTKEY_FOCUS_ON_BOUNDARY_WRAP);
        TEST_CHECK(capture.action.data.focus_window.include_floating, HOTKEY_FOCUS_FLOATING_EXCLUDE);
        handle_domain_window(response, message_test_token("window"), invalid);
        TEST_CHECK(capture.count, 1);
        TEST_CHECK(ftell(response) > 0, true);
        fclose(response);
    }
    hotkey_test_set_action_executor(NULL, NULL);
})

TEST_FUNC(message_window_focus_robust_dispatches_typed_native_action,
{
    struct message_hotkey_action_capture capture = {.result = true};
    hotkey_test_set_action_executor(message_test_capture_hotkey_action, &capture);
    char message[] = "--focus-robust\0west\0";
    FILE *response = tmpfile();
    TEST_CHECK(response != NULL, true);
    if (response) {
        handle_domain_window(response, message_test_token("window"), message);
        TEST_CHECK(fseek(response, 0, SEEK_END), 0);
        TEST_CHECK(ftell(response), 0L);
        fclose(response);
    }
    TEST_CHECK(capture.count, 1);
    TEST_CHECK(capture.action.type, HOTKEY_ACTION_FOCUS_WINDOW);
    TEST_CHECK(capture.action.data.focus_window.robust, true);
    TEST_CHECK(capture.action.data.focus_window.direction, HOTKEY_DIRECTION_WEST);
    capture = (struct message_hotkey_action_capture){.result = false};
    char failure[] = "--focus-robust\0east\0";
    response = tmpfile();
    TEST_CHECK(response != NULL, true);
    if (response) {
        handle_domain_window(response, message_test_token("window"), failure);
        rewind(response);
        char output[256] = {0};
        fread(output, 1, sizeof(output) - 1, response);
        TEST_CHECK(strstr(output, "could not focus a window in the requested direction") != NULL, true);
        fclose(response);
    }
    TEST_CHECK(capture.count, 1);
    hotkey_test_set_action_executor(NULL, NULL);

    char invalid[] = "--focus-robust\0diagonal\0";
    response = tmpfile();
    TEST_CHECK(response != NULL, true);
    if (response) {
        handle_domain_window(response, message_test_token("window"), invalid);
        rewind(response);
        char output[256] = {0};
        fread(output, 1, sizeof(output) - 1, response);
        TEST_CHECK(strstr(output, "unknown value 'diagonal'") != NULL, true);
        fclose(response);
    }
})
