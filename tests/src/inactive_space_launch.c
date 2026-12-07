static uint32_t launch_test_inventory[8];
static int launch_test_inventory_count;
static bool launch_test_inventory_success;
static bool launch_test_snapshot_missing;
static bool launch_test_snapshot_mismatch;
static int launch_test_probe_count;
static int launch_test_probe_limit;
static int launch_test_server_record_count;
static int launch_test_server_record_mismatch_count;
static struct window launch_test_windows[8];

static bool launch_test_inventory_op(struct application *application, uint32_t **window_list,
                                     int *window_count, struct window_server_snapshot **snapshot_out)
{
    (void) application;
    *window_list = launch_test_inventory;
    *window_count = launch_test_inventory_count;
    *snapshot_out = NULL;
    if (!launch_test_inventory_success || launch_test_inventory_count == 0 ||
        launch_test_snapshot_missing) {
        return launch_test_inventory_success;
    }

    window_server_snapshot_fake_begin(launch_test_inventory_count);
    uint32_t ids[8];
    for (int i = 0; i < launch_test_inventory_count; ++i) {
        int source_index = launch_test_inventory_count - i - 1;
        uint32_t id = launch_test_inventory[source_index];
        ids[i] = id;
        window_server_snapshot_fake.records[i] = (struct window_server_snapshot_fake_record) {
            .id = launch_test_snapshot_mismatch && i == 0 ? id + 10000 : id,
            .parent_id = id + 100,
            .level = i,
            .tags = (id & 1) ? UINT64_C(0x8) : 0,
            .attributes = 0
        };
    }
    CFArrayRef id_array = cfarray_of_cfnumbers(ids, sizeof(ids[0]), launch_test_inventory_count,
                                                kCFNumberSInt32Type);
    *snapshot_out = window_server_snapshot_create(17, id_array, launch_test_inventory_count);
    if (id_array) CFRelease(id_array);
    window_server_snapshot_fake_end();
    return *snapshot_out != NULL;
}

static CFArrayRef launch_test_ax_list_op(struct application *application)
{
    (void) application;
    return NULL;
}

static int launch_test_release_count;
static int launch_test_retain_count;
static uint64_t launch_test_last_element_id;

static CFTypeRef launch_test_retry_retain_op(CFTypeRef value)
{
    ++launch_test_retain_count;
    return value;
}

static void launch_test_retry_release_op(CFTypeRef value)
{
    (void) value;
    ++launch_test_release_count;
}

static AXUIElementRef launch_test_remote_token_op(CFDataRef data_ref)
{
    uint8_t *data = CFDataGetMutableBytePtr((CFMutableDataRef) data_ref);
    memcpy(&launch_test_last_element_id, data + 0xc, sizeof(launch_test_last_element_id));
    ++launch_test_probe_count;
    bool wanted = false;
    for (int i = 0; i < launch_test_inventory_count; ++i) {
        if (launch_test_inventory[i] == launch_test_last_element_id) { wanted = true; break; }
    }
    if (!wanted) return NULL;
    return (AXUIElementRef) (uintptr_t) (launch_test_last_element_id + 1);
}

static AXError launch_test_copy_role_op(AXUIElementRef element_ref, CFTypeRef *role)
{
    (void) element_ref;
    *role = (CFTypeRef) (uintptr_t) 1;
    return kAXErrorSuccess;
}

static bool launch_test_role_is_window_op(CFTypeRef role)
{
    return role != NULL;
}

static uint32_t launch_test_ax_window_id_op(AXUIElementRef element_ref)
{
    return (uint32_t) ((uintptr_t) element_ref - 1);
}

static void launch_test_cf_release_op(CFTypeRef value)
{
    (void) value;
    ++launch_test_release_count;
}

static struct window *launch_test_create_window_op(
    struct space_manager *sm, struct window_manager *wm, struct application *application,
    AXUIElementRef element_ref, uint32_t window_id,
    const struct window_server_window_record *server_record,
    bool one_shot_rules, pid_t one_shot_owner_pid)
{
    (void) sm;
    (void) element_ref;
    (void) one_shot_rules;
    (void) one_shot_owner_pid;
    if (server_record && server_record->id == window_id) {
        ++launch_test_server_record_count;
    } else {
        ++launch_test_server_record_mismatch_count;
    }
    if (launch_test_probe_limit <= 0) return NULL;
    --launch_test_probe_limit;
    struct window *window = &launch_test_windows[window_id % array_count(launch_test_windows)];
    *window = (struct window) { .id = window_id, .application = application };
    table_add(&wm->window, &window->id, window);
    return window;
}

static void launch_test_begin(struct window_manager *wm)
{
    if (!g_temp_storage.memory) ts_init(MEGABYTES(1));
    memset(wm, 0, sizeof(*wm));
    table_init(&wm->window, 16, hash_wm, compare_wm);
    launch_test_inventory_count = 0;
    launch_test_inventory_success = true;
    launch_test_snapshot_missing = false;
    launch_test_snapshot_mismatch = false;
    launch_test_probe_count = 0;
    launch_test_release_count = 0;
    launch_test_retain_count = 0;
    launch_test_probe_limit = 8;
    launch_test_server_record_count = 0;
    launch_test_server_record_mismatch_count = 0;
    memset(launch_test_windows, 0, sizeof(launch_test_windows));
    window_manager_test_existing_application_window_list = launch_test_inventory_op;
    window_manager_test_application_window_list = launch_test_ax_list_op;
    window_manager_test_remote_token = launch_test_remote_token_op;
    window_manager_test_copy_role = launch_test_copy_role_op;
    window_manager_test_role_is_window = launch_test_role_is_window_op;
    window_manager_test_ax_window_id = launch_test_ax_window_id_op;
    window_manager_test_cf_release = launch_test_cf_release_op;
    window_manager_test_create_window = launch_test_create_window_op;
    window_manager_test_retry_retain = launch_test_retry_retain_op;
    window_manager_test_retry_release = launch_test_retry_release_op;
}

static void launch_test_end(struct window_manager *wm)
{
    window_manager_test_existing_application_window_list = NULL;
    window_manager_test_application_window_list = NULL;
    window_manager_test_remote_token = NULL;
    window_manager_test_copy_role = NULL;
    window_manager_test_role_is_window = NULL;
    window_manager_test_ax_window_id = NULL;
    window_manager_test_cf_release = NULL;
    window_manager_test_create_window = NULL;
    window_manager_test_retry_retain = NULL;
    window_manager_test_retry_release = NULL;
    buf_free(wm->applications_to_refresh);
    buf_free(wm->rules);
    table_free(&wm->window);
}

static struct rule launch_test_app_rule(const char *pattern)
{
    struct rule rule = { .flags = RULE_ONE_SHOT | RULE_APP_VALID };
    regcomp(&rule.app_regex, pattern, REG_EXTENDED | REG_NOSUB);
    return rule;
}

TEST_FUNC(inactive_space_launch_partial_inventory_reprobes_and_removes_real_queue_entry,
{
    struct window_manager wm;
    launch_test_begin(&wm);
    struct application application = { .pid = 41, .name = "Partial", .launch_refresh = true };
    launch_test_inventory_count = 3;
    launch_test_inventory[0] = 1;
    launch_test_inventory[1] = 2;
    launch_test_inventory[2] = 4097;
    launch_test_probe_limit = 2;

    struct window **created = NULL;
    int created_count = 0;
    TEST_CHECK(window_manager_add_existing_application_windows(&g_space_manager, &wm, &application, -1, &created, &created_count), false);
    TEST_CHECK(created_count, 2);
    TEST_CHECK(buf_len(wm.applications_to_refresh), 1);
    TEST_CHECK(launch_test_server_record_count > 0, true);
    TEST_CHECK(launch_test_server_record_mismatch_count, 0);
    TEST_CHECK(window_server_snapshot_allocator.outstanding_allocations, 0UL);
    TEST_CHECK(window_server_snapshot_allocator.current_bytes, 0UL);
    TEST_CHECK(window_server_snapshot_allocator.deallocation_calls, 2UL);
    TEST_CHECK(application.launch_refresh, true);
    buf_free(created);

    launch_test_probe_limit = 8;
    created = NULL;
    created_count = 0;
    window_manager_begin_inactive_probe_pass(4096);
    TEST_CHECK(window_manager_add_existing_application_windows(&g_space_manager, &wm, &application, 0, &created, &created_count), true);
    TEST_CHECK(launch_test_probe_count > 0, true);
    TEST_CHECK(launch_test_release_count > 0, true);
    TEST_CHECK(created_count, 1);
    TEST_CHECK(buf_len(wm.applications_to_refresh), 0);
    TEST_CHECK(application.launch_refresh, false);
    buf_free(created);
    launch_test_end(&wm);
})

TEST_FUNC(inactive_space_launch_inventory_failure_is_deduplicated_and_retried,
{
    struct window_manager wm;
    launch_test_begin(&wm);
    struct application application = { .pid = 42, .name = "Retry", .launch_refresh = true };
    launch_test_inventory_success = false;
    window_manager_add_existing_application_windows(&g_space_manager, &wm, &application, -1, NULL, NULL);
    window_manager_add_existing_application_windows(&g_space_manager, &wm, &application, -1, NULL, NULL);
    TEST_CHECK(buf_len(wm.applications_to_refresh), 1);
    launch_test_inventory_success = true;
    launch_test_inventory_count = 0;
    TEST_CHECK(window_manager_add_existing_application_windows(&g_space_manager, &wm, &application, 0, NULL, NULL), true);
    TEST_CHECK(buf_len(wm.applications_to_refresh), 0);
    launch_test_end(&wm);
})

TEST_FUNC(inactive_space_launch_invalid_snapshot_is_atomic_and_retried,
{
    struct window_manager wm;
    launch_test_begin(&wm);
    struct application application = { .pid = 43, .name = "Snapshot", .launch_refresh = true };
    launch_test_inventory_count = 2;
    launch_test_inventory[0] = 11;
    launch_test_inventory[1] = 12;
    launch_test_snapshot_missing = true;
    TEST_CHECK(window_manager_add_existing_application_windows(
        &g_space_manager, &wm, &application, -1, NULL, NULL), false);
    TEST_CHECK(launch_test_probe_count, 0);
    TEST_CHECK(wm.window.count, 0U);
    TEST_CHECK(buf_len(wm.applications_to_refresh), 1);

    launch_test_snapshot_missing = false;
    launch_test_snapshot_mismatch = true;
    TEST_CHECK(window_manager_add_existing_application_windows(
        &g_space_manager, &wm, &application, 0, NULL, NULL), false);
    TEST_CHECK(launch_test_probe_count, 0);
    TEST_CHECK(wm.window.count, 0U);
    TEST_CHECK(buf_len(wm.applications_to_refresh), 1);
    TEST_CHECK(window_server_snapshot_allocator.outstanding_allocations, 0UL);
    TEST_CHECK(window_server_snapshot_allocator.current_bytes, 0UL);
    TEST_CHECK(window_server_snapshot_allocator.deallocation_calls, 2UL);
    launch_test_end(&wm);
})

TEST_FUNC(inactive_space_launch_overlapping_reservations_are_application_owned,
{
    struct window_manager wm;
    launch_test_begin(&wm);
    buf_push(wm.rules, launch_test_app_rule("^Alpha$"));
    buf_push(wm.rules, launch_test_app_rule("^Beta$"));
    struct window_manager saved = g_window_manager;
    g_window_manager.rules = wm.rules;
    struct application alpha = { .pid = 51, .name = "Alpha" };
    struct application beta = { .pid = 52, .name = "Beta" };
    rule_reserve_one_shots(&alpha);
    rule_reserve_one_shots(&beta);
    TEST_CHECK(wm.rules[0].one_shot_owner_pid, 51);
    TEST_CHECK(wm.rules[1].one_shot_owner_pid, 52);
    TEST_CHECK(window_manager_rule_is_available(&wm.rules[0], &alpha, true, 51, 1), true);
    TEST_CHECK(window_manager_rule_is_available(&wm.rules[0], &beta, true, 52, 1), false);
    rule_cancel_one_shots(&alpha);
    rule_cancel_one_shots(&beta);
    g_window_manager = saved;
    rule_destroy(&wm.rules[0]);
    rule_destroy(&wm.rules[1]);
    launch_test_end(&wm);
})

TEST_FUNC(inactive_space_launch_reserved_one_shot_is_available_to_only_one_window,
{
    struct window_manager wm;
    launch_test_begin(&wm);
    buf_push(wm.rules, launch_test_app_rule("^Owner$"));
    struct window_manager saved = g_window_manager;
    g_window_manager.rules = wm.rules;
    struct application owner = { .pid = 60, .name = "Owner" };
    rule_reserve_one_shots(&owner);
    TEST_CHECK(window_manager_rule_is_available(&wm.rules[0], &owner, true, 60, 100), true);
    wm.rules[0].one_shot_window_id = 100;
    rule_set_flag(&wm.rules[0], RULE_ONE_SHOT_REMOVE);
    TEST_CHECK(window_manager_rule_is_available(&wm.rules[0], &owner, true, 60, 100), true);
    TEST_CHECK(window_manager_rule_is_available(&wm.rules[0], &owner, true, 60, 101), false);
    rule_cleanup_consumed_one_shots(&owner);
    TEST_CHECK(buf_len(wm.rules), 0);
    g_window_manager = saved;
    launch_test_end(&wm);
})

TEST_FUNC(inactive_space_launch_reserved_rule_ignores_ordinary_window_created_cleanup,
{
    struct window_manager wm;
    launch_test_begin(&wm);
    buf_push(wm.rules, launch_test_app_rule("^Owner$"));
    struct window_manager saved = g_window_manager;
    g_window_manager.rules = wm.rules;
    struct application owner = { .pid = 61, .name = "Owner" };
    rule_reserve_one_shots(&owner);
    rule_set_flag(&wm.rules[0], RULE_ONE_SHOT_REMOVE);
    TEST_CHECK(window_manager_rule_is_available(&wm.rules[0], &owner, true, 0, 1), false);
    rule_cleanup_one_shots();
    TEST_CHECK(buf_len(wm.rules), 1);
    rule_cancel_one_shots(&owner);
    TEST_CHECK(rule_check_flag(&wm.rules[0], RULE_ONE_SHOT_REMOVE), false);
    g_window_manager = saved;
    rule_destroy(&wm.rules[0]);
    launch_test_end(&wm);
})

static void launch_test_reset_refresh_queue(struct window_manager *wm,
                                            struct application *a, struct application *b,
                                            struct application *c, struct application *d, int cursor)
{
    buf_free(wm->applications_to_refresh);
    wm->applications_to_refresh = NULL;
    buf_push(wm->applications_to_refresh, a);
    buf_push(wm->applications_to_refresh, b);
    buf_push(wm->applications_to_refresh, c);
    buf_push(wm->applications_to_refresh, d);
    wm->application_refresh_cursor = cursor;
}

TEST_FUNC(inactive_space_launch_refresh_cursor_tracks_swap_deleted_identity,
{
    struct application a = { .pid = 610, .name = "A" };
    struct application b = { .pid = 611, .name = "B" };
    struct application c = { .pid = 612, .name = "C" };
    struct application d = { .pid = 613, .name = "D" };
    struct window_manager wm = {0};
    launch_test_reset_refresh_queue(&wm, &a, &b, &c, &d, 2);
    TEST_CHECK(window_manager_remove_application_refresh(&wm, &b), true);
    TEST_CHECK(wm.applications_to_refresh[wm.application_refresh_cursor], &c);
    launch_test_reset_refresh_queue(&wm, &a, &b, &c, &d, 1);
    TEST_CHECK(window_manager_remove_application_refresh(&wm, &b), true);
    TEST_CHECK(wm.applications_to_refresh[wm.application_refresh_cursor], &d);
    launch_test_reset_refresh_queue(&wm, &a, &b, &c, &d, 1);
    TEST_CHECK(window_manager_remove_application_refresh(&wm, &c), true);
    TEST_CHECK(wm.applications_to_refresh[wm.application_refresh_cursor], &b);
    launch_test_reset_refresh_queue(&wm, &a, &b, &c, &d, 3);
    TEST_CHECK(window_manager_remove_application_refresh(&wm, &b), true);
    TEST_CHECK(wm.applications_to_refresh[wm.application_refresh_cursor], &d);
    launch_test_reset_refresh_queue(&wm, &a, &b, &c, &d, 1);
    TEST_CHECK(window_manager_remove_application_refresh(&wm, &d), true);
    TEST_CHECK(wm.applications_to_refresh[wm.application_refresh_cursor], &b);
    launch_test_reset_refresh_queue(&wm, &a, &b, &c, &d, 3);
    TEST_CHECK(window_manager_remove_application_refresh(&wm, &d), true);
    TEST_CHECK(wm.applications_to_refresh[wm.application_refresh_cursor], &a);
    launch_test_reset_refresh_queue(&wm, &a, &b, &c, &d, 5);
    TEST_CHECK(window_manager_remove_application_refresh(&wm, &b), true);
    TEST_CHECK(wm.applications_to_refresh[wm.application_refresh_cursor], &d);
    buf_free(wm.applications_to_refresh);

    launch_test_begin(&wm);
    table_init(&wm.application, 4, hash_wm, compare_wm);
    struct window_manager saved = g_window_manager;
    g_window_manager = wm;
    a.launch_refresh = true; b.launch_refresh = true; c.launch_refresh = true;
    window_manager_add_application(&g_window_manager, &a);
    window_manager_add_application(&g_window_manager, &b);
    window_manager_add_application(&g_window_manager, &c);
    buf_push(g_window_manager.applications_to_refresh, &a);
    buf_push(g_window_manager.applications_to_refresh, &b);
    buf_push(g_window_manager.applications_to_refresh, &c);
    g_window_manager.application_refresh_cursor = 2;
    struct rule title_only = { .flags = RULE_ONE_SHOT | RULE_TITLE_VALID };
    TEST_CHECK(regcomp(&title_only.title_regex, "^Next$", REG_EXTENDED | REG_NOSUB), 0);
    buf_push(g_window_manager.rules, title_only);
    TEST_CHECK(rule_reserve_one_shots(&b), true);
    TEST_CHECK(window_manager_add_existing_application_windows(&g_space_manager, &g_window_manager,
                                                               &b, 1, NULL, NULL), true);
    TEST_CHECK(buf_len(g_window_manager.applications_to_refresh), 2);
    TEST_CHECK(g_window_manager.applications_to_refresh[g_window_manager.application_refresh_cursor], &c);
    TEST_CHECK(g_window_manager.rules[0].one_shot_owner_pid, c.pid);
    window_manager_remove_application(&g_window_manager, a.pid);
    window_manager_remove_application(&g_window_manager, b.pid);
    window_manager_remove_application(&g_window_manager, c.pid);
    table_free(&g_window_manager.application);
    wm = g_window_manager;
    g_window_manager = saved;
    rule_destroy(&wm.rules[0]);
    launch_test_end(&wm);
})

TEST_FUNC(inactive_space_launch_global_probe_budget_round_robins_queue,
{
    struct window_manager wm;
    launch_test_begin(&wm);
    struct window_manager saved = g_window_manager;
    g_window_manager = wm;
    struct application first = { .pid = 91, .name = "First" };
    struct application second = { .pid = 92, .name = "Second" };
    launch_test_inventory_count = 1;
    launch_test_inventory[0] = 5000;
    buf_push(g_window_manager.applications_to_refresh, &first);
    buf_push(g_window_manager.applications_to_refresh, &second);
    space_manager_refresh_application_windows(&g_space_manager);
    TEST_CHECK(first.inactive_probe_cursor, 4096);
    TEST_CHECK(second.inactive_probe_cursor, 0);
    TEST_CHECK(g_window_manager.application_refresh_cursor, 1);
    space_manager_refresh_application_windows(&g_space_manager);
    TEST_CHECK(second.inactive_probe_cursor, 4096);
    wm = g_window_manager;
    g_window_manager = saved;
    launch_test_end(&wm);
})

TEST_FUNC(inactive_space_launch_retry_survives_finalization_and_rejects_stale_pid_reuse,
{
    struct window_manager wm;
    launch_test_begin(&wm);
    table_init(&wm.application, 4, hash_wm, compare_wm);
    struct application application = { .pid = 81, .psn = { .highLongOfPSN = 1, .lowLongOfPSN = 2 }, .name = "Retry", .launch_refresh = true };
    table_add(&wm.application, &application.pid, &application);
    struct window_created_retry *owned_retry = window_manager_create_window_created_retry(
        (AXUIElementRef)(uintptr_t) 99, &application, 0, false, 0, true, 81, true);
    TEST_CHECK(launch_test_retain_count, 1);
    struct window_created_retry retry = *owned_retry;
    TEST_CHECK(window_manager_resolve_window_created_retry(&wm, &retry) == &application, true);
    TEST_CHECK(window_manager_window_created_retry_owner(&application, &retry), 81);
    TEST_CHECK(window_manager_window_created_retry_uses_one_shots(&application, &retry), true);
    TEST_CHECK(retry.suppress_rule_follow, true);
    retry.application_psn.lowLongOfPSN = 3;
    TEST_CHECK(window_manager_resolve_window_created_retry(&wm, &retry) == NULL, true);
    retry.application_psn = application.psn;
    application.launch_refresh = false;
    TEST_CHECK(window_manager_resolve_window_created_retry(&wm, &retry) == &application, true);
    TEST_CHECK(window_manager_window_created_retry_owner(&application, &retry), 0);
    TEST_CHECK(window_manager_window_created_retry_uses_one_shots(&application, &retry), false);
    window_manager_destroy_window_created_retry(owned_retry);
    TEST_CHECK(launch_test_release_count, 1);
    table_free(&wm.application);
    launch_test_end(&wm);
})

TEST_FUNC(inactive_space_launch_window_creation_defers_all_rule_effects_until_retry,
{
    struct window_manager wm;
    launch_test_begin(&wm);
    table_init(&wm.application, 4, hash_wm, compare_wm);
    struct window_manager saved = g_window_manager;
    g_window_manager = wm;
    struct application terminated = { .pid = 570, .psn = { 3, 1 }, .name = "Old", .launch_refresh = true };
    struct application pending = { .pid = 571, .psn = { 3, 2 }, .name = "New", .launch_refresh = true };
    window_manager_add_application(&g_window_manager, &terminated);
    window_manager_add_application(&g_window_manager, &pending);
    buf_push(g_window_manager.applications_to_refresh, &pending);

    struct rule rule = {
        .flags = RULE_ONE_SHOT | RULE_APP_VALID,
        .effects = { .manage = RULE_PROP_ON, .mff = RULE_PROP_ON }
    };
    TEST_CHECK(regcomp(&rule.app_regex, ".*", REG_EXTENDED | REG_NOSUB), 0);
    buf_push(g_window_manager.rules, rule);
    TEST_CHECK(rule_reserve_one_shots(&terminated), true);
    window_manager_remove_application(&g_window_manager, terminated.pid);
    rule_test_fail_reservation_match_at(1, REG_ESPACE);
    TEST_CHECK(rule_cancel_one_shots(&terminated), false);
    rule_test_fail_reservation_match_at(1, REG_ESPACE);

    struct window test_window = {0};
    window_manager_test_rule_window = &test_window;
    bool retry = false;
    AXUIElementRef owned_ref = (AXUIElementRef) (uintptr_t) 99;
    TEST_CHECK(window_manager_create_and_add_window(&g_space_manager, &g_window_manager,
                                                    &pending, owned_ref, 900, true,
                                                    pending.pid, false, &retry), NULL);
    TEST_CHECK(retry, true);
    TEST_CHECK(g_window_manager.window.count, 0);
    TEST_CHECK(window_check_rule_flag(&test_window, WINDOW_RULE_MANAGED), false);
    TEST_CHECK(window_check_rule_flag(&test_window, WINDOW_RULE_MFF), false);
    TEST_CHECK(g_window_manager.rules[0].one_shot_window_id, 0U);

    rule_test_set_reservation_match_result(-1);
    retry = false;
    TEST_CHECK(window_manager_create_and_add_window(&g_space_manager, &g_window_manager,
                                                    &pending, owned_ref, 900, true,
                                                    pending.pid, false, &retry), &test_window);
    TEST_CHECK(retry, false);
    TEST_CHECK(g_window_manager.window.count, 1);
    TEST_CHECK(window_check_rule_flag(&test_window, WINDOW_RULE_MANAGED), true);
    TEST_CHECK(window_check_rule_flag(&test_window, WINDOW_RULE_MFF), true);
    TEST_CHECK(window_check_rule_flag(&test_window, WINDOW_RULE_MFF_VALUE), true);
    TEST_CHECK(buf_len(g_window_manager.rules), 0);

    window_manager_remove_window(&g_window_manager, test_window.id);
    test_window.ref = NULL;
    window_manager_test_rule_window = NULL;
    window_manager_remove_application(&g_window_manager, pending.pid);
    table_free(&g_window_manager.application);
    wm = g_window_manager;
    g_window_manager = saved;
    launch_test_end(&wm);
})

static uint64_t initial_rule_space_membership(uint32_t wid)
{
    return 3;
}

static uint32_t initial_rule_space_window_id(AXUIElementRef ref)
{
    return 9001;
}

static bool initial_rule_space_send_failed(struct space_manager *sm, struct window_manager *wm,
                                           struct window *window, uint64_t sid, bool moved_by_rule)
{
    return false;
}

static void initial_rule_space_record_flush(struct window_node *node, void *context)
{
    struct window_node **first = context;
    if (!*first) *first = node;
}

static void initial_rule_space_update(struct view *view, void *context)
{
    if (view_layout_is_accordion(view->layout)) view_update_accordion(view);
}

static bool initial_rule_space_visible(uint64_t sid, void *context)
{
    return true;
}

TEST_FUNC(initial_rule_space_wins_over_focused_origin,
{
    TEST_SAVE(g_window_manager.window);
    TEST_SAVE(g_window_manager.managed_window);
    TEST_SAVE(g_window_manager.rules);
    TEST_SAVE(g_window_manager.window_origin_mode);
    TEST_SAVE(g_space_manager.view);
    TEST_SAVE(g_space_manager.current_space_id);
    TEST_SAVE(window_test_space_for_id);
    TEST_SAVE(window_manager_rule_window_is_fullscreen);
    TEST_SAVE(window_manager_rule_space_is_fullscreen);
    TEST_SAVE(window_manager_rule_send_window_to_space);
    TEST_SAVE(window_manager_rule_focus_space);
    TEST_SAVE(startup_rule_focus_count);
    TEST_SAVE(startup_rule_last_sid);
    TEST_SAVE(rule_native_state);
    TEST_SAVE(window_manager_test_rule_window);
    TEST_SAVE(window_manager_test_ax_window_id);
    TEST_SAVE(view_test_platform_ops);
    TEST_SAVE(scripting_addition_transport);
    TEST_SAVE(g_window_notification_rebuild_count);

    g_window_manager.rules = NULL;
    g_window_manager.window_origin_mode = WINDOW_ORIGIN_FOCUSED;
    g_space_manager.current_space_id = 9;
    window_test_space_for_id = initial_rule_space_membership;
    window_manager_rule_window_is_fullscreen = startup_rule_not_fullscreen;
    window_manager_rule_space_is_fullscreen = startup_rule_space_not_fullscreen;
    window_manager_rule_focus_space = startup_rule_focus;
    window_manager_test_ax_window_id = initial_rule_space_window_id;
    scripting_addition_transport = window_move_sa_transport_acknowledges;

    const struct declarative_rule_display_entry displays[] = {
        { 1, "primary", { 1680, 945 }, 0 }, { 2, "built-in", { 4388, 664 }, 1 }
    };
    const struct declarative_rule_space_entry spaces[] = {
        { 3, "rule-desktop", 0, 0, 1, "primary", 0 }, { 9, "focused-desktop", 0, 1, 2, "built-in", 1 }
    };
    struct rule_fold_context *context = declarative_rule_fold_context_create(
        &(struct declarative_rule_topology_snapshot) { displays, 2, spaces, 2 });
    TEST_CHECK(context != NULL, true);
    if (!context) return false;
    rule_native_generation_install(1, 1, NULL, 0, context);

    const struct {
        bool ordinary_create;
        bool preserve_existing_space;
        bool stale_target;
        bool send_failed;
        bool expect_rule_view;
        int expect_focus_count;
    } cases[] = {
        { .expect_rule_view = true },
        { .ordinary_create = true, .expect_rule_view = true, .expect_focus_count = 1 },
        { .preserve_existing_space = true, .stale_target = true, .expect_rule_view = true },
        { .ordinary_create = true, .stale_target = true },
        { .ordinary_create = true, .send_failed = true, .expect_focus_count = 1 },
    };
    for (size_t i = 0; i < array_count(cases); ++i) {
        struct application app = { .pid = 4001, .name = "Rex", .initial_window_inventory = !cases[i].ordinary_create };
        struct window window = { .layer = LAYER_NORMAL };
        struct window_node rule_root = { .area = { 0, 0, 3200, 1855 } };
        struct window_node focused_root = {
            .area = { 3362, 42, 2052, 1285 }, .window_count = 1,
            .window_list = { 8100 }, .window_order = { 8100 }
        };
        struct view rule_view = { .sid = 3, .layout = VIEW_BSP, .root = &rule_root };
        struct view focused_view = { .sid = 9, .layout = VIEW_ACCORDION_HORIZONTAL,
                                     .root = &focused_root, .accordion_padding = 40 };
        struct window_node *first_flush = NULL;
        view_test_set_platform_ops(&(struct view_test_platform_ops) {
            .space_is_visible = initial_rule_space_visible,
            .update_windows = initial_rule_space_update,
            .flush_windows = initial_rule_space_record_flush,
            .node_flush_observer = initial_rule_space_record_flush,
            .context = &first_flush
        });
        window_manager_test_rule_window = &window;
        startup_rule_focus_count = 0;
        window_manager_rule_send_window_to_space = cases[i].send_failed
            ? initial_rule_space_send_failed : window_manager_send_window_to_space;
        table_init(&g_window_manager.window, 4, hash_wm, compare_wm);
        table_init(&g_window_manager.managed_window, 4, hash_wm, compare_wm);
        table_init(&g_space_manager.view, 4, hash_view, compare_view);
        table_add(&g_space_manager.view, &rule_view.sid, &rule_view);
        table_add(&g_space_manager.view, &focused_view.sid, &focused_view);

        struct rule rule = {
            .owner = RULE_OWNER_NATIVE, .generation = 1, .flags = RULE_APP_VALID,
            .space_uuid = strdup(cases[i].stale_target ? "stale-desktop" : spaces[0].uuid),
            .effects = { .sid = 3, .manage = RULE_PROP_ON, .flags = RULE_FOLLOW_SPACE }
        };
        TEST_CHECK(regcomp(&rule.app_regex, "^Rex$", REG_EXTENDED | REG_NOSUB), 0);
        buf_push(g_window_manager.rules, rule);
        AXUIElementRef ref = (AXUIElementRef) CFRetain(CFSTR("rule-space-window"));
        if (cases[i].ordinary_create) {
            event_loop_handle_window_created(ref, &app, 9, true, 0, false, 0, false);
        } else {
            struct window *created = window_manager_create_and_add_window(&g_space_manager, &g_window_manager,
                                                                           &app, ref, 9001, false, 0, true, NULL);
            TEST_CHECK(created == &window, true);
            if (created) event_loop_process_application_windows(&created, 1, cases[i].preserve_existing_space);
        }

        struct view *expected_view = cases[i].expect_rule_view ? &rule_view : &focused_view;
        TEST_CHECK(window_manager_find_managed_window(&g_window_manager, &window), expected_view);
        TEST_CHECK(first_flush, expected_view->root);
        TEST_CHECK(rule_root.window_count, cases[i].expect_rule_view ? 1 : 0);
        TEST_CHECK(focused_root.window_count, cases[i].expect_rule_view ? 1 : 2);
        TEST_CHECK(startup_rule_focus_count, cases[i].expect_focus_count);
        TEST_CHECK(window.initial_rule_space_id, 0);
        if (window.ref) CFRelease(window.ref);
        rule_destroy(&g_window_manager.rules[0]);
        buf_free(g_window_manager.rules);
        g_window_manager.rules = NULL;
        table_free(&g_space_manager.view);
        table_free(&g_window_manager.managed_window);
        table_free(&g_window_manager.window);
    }
    declarative_rule_fold_context_destroy(context);
})

TEST_FUNC(inactive_space_launch_unreserved_one_shots_preserve_ordinary_semantics,
{
    struct window_manager wm;
    launch_test_begin(&wm);
    struct window_manager saved = g_window_manager;
    g_window_manager = wm;
    struct application running = { .pid = 580, .psn = { 1, 8 }, .name = "Running" };

    struct rule runtime = { .flags = RULE_ONE_SHOT | RULE_TITLE_VALID };
    TEST_CHECK(regcomp(&runtime.title_regex, "^Runtime$", REG_EXTENDED | REG_NOSUB), 0);
    TEST_CHECK(rule_add(&runtime), RULE_ADD_OK);
    struct window first = { .id = 800, .application = &running };
    window_manager_apply_rules_to_window(&g_space_manager, &g_window_manager, &first,
                                         "Runtime", "AXWindow", "AXStandardWindow", true, 0);
    TEST_CHECK(g_window_manager.rules[0].one_shot_window_id, first.id);
    rule_cleanup_one_shots();
    TEST_CHECK(buf_len(g_window_manager.rules), 0);

    struct application launcher = { .pid = 581, .psn = { 1, 9 }, .name = "Launcher" };
    struct rule native = { .flags = RULE_ONE_SHOT | RULE_TITLE_VALID };
    TEST_CHECK(regcomp(&native.title_regex, "^Native$", REG_EXTENDED | REG_NOSUB), 0);
    buf_push(g_window_manager.rules, native);
    TEST_CHECK(rule_reserve_one_shots(&launcher), true);
    TEST_CHECK(rule_finalize_one_shots(&launcher), true);
    TEST_CHECK(g_window_manager.rules[0].one_shot_owner_pid, 0);
    struct window nonmatch = { .id = 801, .application = &running };
    window_manager_apply_rules_to_window(&g_space_manager, &g_window_manager, &nonmatch,
                                         "Other", "AXWindow", "AXStandardWindow", true, 0);
    TEST_CHECK(g_window_manager.rules[0].one_shot_window_id, 0U);
    struct window match = { .id = 802, .application = &running };
    window_manager_apply_rules_to_window(&g_space_manager, &g_window_manager, &match,
                                         "Native", "AXWindow", "AXStandardWindow", true, 0);
    TEST_CHECK(g_window_manager.rules[0].one_shot_window_id, match.id);
    rule_cleanup_one_shots();
    TEST_CHECK(buf_len(g_window_manager.rules), 0);

    wm = g_window_manager;
    g_window_manager = saved;
    launch_test_end(&wm);
})

TEST_FUNC(inactive_space_launch_initial_reservation_failures_are_atomic_and_retried,
{
    struct window_manager wm;
    launch_test_begin(&wm);
    table_init(&wm.application, 8, hash_wm, compare_wm);
    struct window_manager saved = g_window_manager;
    g_window_manager = wm;
    buf_push(g_window_manager.rules, launch_test_app_rule("^Pending$"));
    buf_push(g_window_manager.rules, launch_test_app_rule("^Pending$"));
    struct application pending = { .pid = 590, .psn = { 2, 1 }, .name = "Pending" };
    window_manager_add_application(&g_window_manager, &pending);

    rule_test_fail_reservation_match_at(2, REG_ESPACE);
    int created_count = -1;
    TEST_CHECK(window_manager_add_application_windows(&g_space_manager, &g_window_manager,
                                                      &pending, &created_count), NULL);
    TEST_CHECK(created_count, 0);
    TEST_CHECK(pending.launch_refresh, true);
    TEST_CHECK(buf_len(g_window_manager.applications_to_refresh), 1);
    TEST_CHECK(g_window_manager.rules[0].one_shot_owner_pid, 0);
    TEST_CHECK(g_window_manager.rules[1].one_shot_owner_pid, 0);
    TEST_CHECK(rule_one_shot_reassignment_is_pending(), true);

    rule_test_set_reservation_match_result(-1);
    launch_test_inventory_success = false;
    TEST_CHECK(window_manager_add_existing_application_windows(&g_space_manager, &g_window_manager,
                                                               &pending, 0, NULL, NULL), false);
    TEST_CHECK(g_window_manager.rules[0].one_shot_owner_pid, pending.pid);
    TEST_CHECK(g_window_manager.rules[1].one_shot_owner_pid, pending.pid);
    TEST_CHECK(rule_one_shot_reassignment_is_pending(), false);

    TEST_CHECK(rule_cancel_one_shots(&pending), true);
    window_manager_remove_application_refresh(&g_window_manager, &pending);
    pending.launch_refresh = false;
    TEST_CHECK(g_window_manager.rules[0].one_shot_owner_pid, 0);
    TEST_CHECK(g_window_manager.rules[1].one_shot_owner_pid, 0);

    rule_test_fail_reservation_allocation_at(1);
    pending.launch_refresh = false;
    TEST_CHECK(window_manager_add_application_windows(&g_space_manager, &g_window_manager,
                                                      &pending, &created_count), NULL);
    TEST_CHECK(g_window_manager.rules[0].one_shot_owner_pid, 0);
    TEST_CHECK(g_window_manager.rules[1].one_shot_owner_pid, 0);
    TEST_CHECK(rule_one_shot_reassignment_is_pending(), true);
    rule_test_fail_reservation_allocation_at(0);
    TEST_CHECK(window_manager_add_existing_application_windows(&g_space_manager, &g_window_manager,
                                                               &pending, 0, NULL, NULL), false);
    TEST_CHECK(g_window_manager.rules[0].one_shot_owner_pid, pending.pid);
    TEST_CHECK(g_window_manager.rules[1].one_shot_owner_pid, pending.pid);

    TEST_CHECK(rule_cancel_one_shots(&pending), true);
    window_manager_remove_application(&g_window_manager, pending.pid);
    table_free(&g_window_manager.application);
    wm = g_window_manager;
    g_window_manager = saved;
    rule_destroy(&wm.rules[0]);
    rule_destroy(&wm.rules[1]);
    launch_test_end(&wm);
})

TEST_FUNC(inactive_space_launch_one_shot_handoff_is_cursor_ordered_and_psn_stable,
{
    struct window_manager wm;
    launch_test_begin(&wm);
    table_init(&wm.application, 8, hash_wm, compare_wm);
    struct window_manager saved = g_window_manager;
    g_window_manager = wm;

    struct application stale = { .pid = 600, .name = "Stale", .launch_refresh = true };
    struct application first = { .pid = 601, .psn = { 1, 11 }, .name = "First", .launch_refresh = true };
    struct application second = { .pid = 602, .psn = { 1, 12 }, .name = "Second", .launch_refresh = true };
    window_manager_add_application(&g_window_manager, &first);
    window_manager_add_application(&g_window_manager, &second);
    buf_push(g_window_manager.applications_to_refresh, &stale);
    buf_push(g_window_manager.applications_to_refresh, &first);
    buf_push(g_window_manager.applications_to_refresh, &first);
    buf_push(g_window_manager.applications_to_refresh, &second);
    g_window_manager.application_refresh_cursor = 1;

    for (int i = 0; i < 2; ++i) {
        struct rule rule = { .flags = RULE_ONE_SHOT | RULE_APP_VALID | RULE_TITLE_VALID };
        TEST_CHECK(regcomp(&rule.app_regex, ".*", REG_EXTENDED | REG_NOSUB), 0);
        TEST_CHECK(regcomp(&rule.title_regex, "^Wanted$", REG_EXTENDED | REG_NOSUB), 0);
        buf_push(g_window_manager.rules, rule);
    }
    TEST_CHECK(rule_reserve_one_shots(&first), true);
    rule_test_fail_reservation_allocation_at(1);
    TEST_CHECK(window_manager_add_existing_application_windows(&g_space_manager, &g_window_manager,
                                                               &first, 1, NULL, NULL), false);
    TEST_CHECK(g_window_manager.rules[0].one_shot_owner_pid, first.pid);
    TEST_CHECK(g_window_manager.rules[1].one_shot_owner_pid, first.pid);
    TEST_CHECK(rule_one_shot_reassignment_is_pending(), true);
    rule_test_fail_reservation_allocation_at(0);
    rule_test_fail_reservation_match_at(2, REG_ESPACE);
    TEST_CHECK(window_manager_add_existing_application_windows(&g_space_manager, &g_window_manager,
                                                               &first, 1, NULL, NULL), false);
    TEST_CHECK(first.launch_refresh, true);
    TEST_CHECK(buf_len(g_window_manager.applications_to_refresh), 4);
    TEST_CHECK(g_window_manager.rules[0].one_shot_owner_pid, first.pid);
    TEST_CHECK(g_window_manager.rules[1].one_shot_owner_pid, first.pid);
    TEST_CHECK(rule_one_shot_reassignment_is_pending(), true);

    rule_test_set_reservation_match_result(-1);
    TEST_CHECK(window_manager_add_existing_application_windows(&g_space_manager, &g_window_manager,
                                                               &first, 1, NULL, NULL), true);
    TEST_CHECK(first.launch_refresh, false);
    TEST_CHECK(g_window_manager.rules[0].one_shot_owner_pid, second.pid);
    TEST_CHECK(g_window_manager.rules[1].one_shot_owner_pid, second.pid);
    TEST_CHECK(g_window_manager.rules[0].one_shot_owner_psn_low, (uint32_t) second.psn.lowLongOfPSN);

    struct application reused = { .pid = second.pid, .psn = { 9, 99 }, .name = "Reused", .launch_refresh = true };
    TEST_CHECK(window_manager_rule_is_available(&g_window_manager.rules[0], &reused,
                                                true, reused.pid, 700), false);
    struct window matching = { .id = 700, .application = &second };
    window_manager_apply_rules_to_window(&g_space_manager, &g_window_manager, &matching,
                                         "Wanted", "AXWindow", "AXStandardWindow", true, second.pid);
    TEST_CHECK(g_window_manager.rules[0].one_shot_window_id, matching.id);
    TEST_CHECK(g_window_manager.rules[1].one_shot_window_id, matching.id);
    rule_cleanup_consumed_one_shots(&second);
    TEST_CHECK(buf_len(g_window_manager.rules), 0);

    for (int i = 0; i < 2; ++i) {
        struct rule rule = { .flags = RULE_ONE_SHOT | RULE_APP_VALID | RULE_TITLE_VALID };
        TEST_CHECK(regcomp(&rule.app_regex, ".*", REG_EXTENDED | REG_NOSUB), 0);
        TEST_CHECK(regcomp(&rule.title_regex, "^Wanted$", REG_EXTENDED | REG_NOSUB), 0);
        buf_push(g_window_manager.rules, rule);
    }
    first.launch_refresh = true;
    TEST_CHECK(rule_reserve_one_shots(&first), true);
    window_manager_remove_application(&g_window_manager, first.pid);
    rule_test_fail_reservation_match_at(2, REG_ESPACE);
    TEST_CHECK(rule_cancel_one_shots(&first), false);
    TEST_CHECK(g_window_manager.rules[0].one_shot_owner_pid, first.pid);
    TEST_CHECK(g_window_manager.rules[1].one_shot_owner_pid, first.pid);
    TEST_CHECK(rule_one_shot_reassignment_is_pending(), true);

    rule_test_fail_reservation_match_at(2, REG_ESPACE);
    struct window ordinary = { .id = 701, .application = &reused };
    window_manager_apply_rules_to_window(&g_space_manager, &g_window_manager, &ordinary,
                                         "Wanted", "AXWindow", "AXStandardWindow", true, 0);
    TEST_CHECK(g_window_manager.rules[0].one_shot_window_id, 0U);
    TEST_CHECK(g_window_manager.rules[1].one_shot_window_id, 0U);
    TEST_CHECK(g_window_manager.rules[0].one_shot_owner_pid, first.pid);

    rule_test_set_reservation_match_result(-1);
    TEST_CHECK(rule_retry_pending_one_shots(), true);
    matching.id = 702;
    window_manager_apply_rules_to_window(&g_space_manager, &g_window_manager, &matching,
                                         "Wanted", "AXWindow", "AXStandardWindow", true, second.pid);
    TEST_CHECK(g_window_manager.rules[0].one_shot_owner_pid, second.pid);
    TEST_CHECK(g_window_manager.rules[0].one_shot_window_id, matching.id);
    rule_cleanup_consumed_one_shots(&second);
    TEST_CHECK(buf_len(g_window_manager.rules), 0);

    window_manager_remove_application(&g_window_manager, second.pid);
    table_free(&g_window_manager.application);
    wm = g_window_manager;
    g_window_manager = saved;
    launch_test_end(&wm);
})

TEST_FUNC(inactive_space_launch_termination_cancels_reservation_and_real_queue_entry,
{
    struct window_manager wm;
    launch_test_begin(&wm);
    buf_push(wm.rules, launch_test_app_rule("^Terminating$"));
    struct window_manager saved = g_window_manager;
    g_window_manager.rules = wm.rules;
    struct application application = { .pid = 71, .name = "Terminating", .launch_refresh = true };
    rule_reserve_one_shots(&application);
    launch_test_inventory_success = false;
    window_manager_add_existing_application_windows(&g_space_manager, &wm, &application, -1, NULL, NULL);
    TEST_CHECK(buf_len(wm.applications_to_refresh), 1);
    rule_set_flag(&wm.rules[0], RULE_ONE_SHOT_REMOVE);
    wm.rules[0].one_shot_window_id = 900;
    rule_cancel_one_shots(&application);
    TEST_CHECK(window_manager_remove_application_refresh(&wm, &application), true);
    application.launch_refresh = false;
    TEST_CHECK(buf_len(wm.applications_to_refresh), 0);
    TEST_CHECK(buf_len(wm.rules), 0);
    g_window_manager = saved;
    launch_test_end(&wm);
})
