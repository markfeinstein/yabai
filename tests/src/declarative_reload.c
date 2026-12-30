struct declarative_reload_fixture
{
    struct declarative_topology_fixture topology;
    struct declarative_topology_capture_ops topology_ops;
    const char *json;
    const char *path;
    const char *initial_json;
    bool settle_startup_topology;
    char observed_installed_path[PATH_MAX];
    bool observed_installed_path_present;
    char observed_xdg[PATH_MAX];
    char observed_home[PATH_MAX];
    size_t select_calls;
    size_t topology_calls;
    size_t mutate_topology_at_call;
    uint64_t mutate_uuid_sid;
    const char *mutate_uuid;
    size_t query_calls;
    size_t postcommit_calls;
    size_t postcommit_failures;
    size_t probe_calls;
    size_t highlight_refresh_calls;
    size_t refresh_calls;
    struct declarative_space_postcommit_ops postcommit_ops;
    uint32_t wids[NODE_MAX_WINDOW_COUNT + 2];
    struct window windows[NODE_MAX_WINDOW_COUNT + 2];
    size_t window_count;
    struct window second_space_window;
    bool second_space_has_window;
    uint32_t missing_wid;
    bool query_fail;
    bool postcommit_fail;
    bool probe_committed;
    struct declarative_topology_bounds_config captured_bounds[64];
    size_t captured_bounds_count;
};

static CFStringRef declarative_reload_test_copy_space_uuid(uint64_t sid, void *context)
{
    (void) context;
    return CFStringCreateWithFormat(NULL, NULL, CFSTR("space-%llu"), sid);
}

static bool declarative_reload_test_space_is_user(uint64_t sid, void *context)
{
    (void) sid;
    (void) context;
    return true;
}

static void declarative_reload_test_update_created_view(struct view *view, void *context)
{
    (void) context;
    view->root->area = (struct area) { .x = 0.0f, .y = 0.0f, .w = 800.0f, .h = 600.0f };
}

struct declarative_reload_saved_state
{
    struct event_loop event_loop;
    struct declarative_install_test_window_manager_state window_manager;
    struct space_manager space_manager;
    struct display_manager display_manager;
    struct mouse_state mouse_state;
    struct menu_bar_manager_state menu_manager;
    struct declarative_runtime_state runtime;
    bool verbose;
};

static bool declarative_reload_test_select(struct declarative_startup_state *state,
                                           const char *installed_path,
                                           const char *xdg_config_home,
                                           const char *home,
                                           struct declarative_error *error,
                                           void *context)
{
    struct declarative_reload_fixture *fixture = context;
    ++fixture->select_calls;
    fixture->observed_installed_path_present = installed_path != NULL;
    snprintf(fixture->observed_installed_path, sizeof(fixture->observed_installed_path), "%s", installed_path ? installed_path : "");
    snprintf(fixture->observed_xdg, sizeof(fixture->observed_xdg), "%s", xdg_config_home ? xdg_config_home : "");
    snprintf(fixture->observed_home, sizeof(fixture->observed_home), "%s", home ? home : "");
    memset(state, 0, sizeof(*state));
    if (!declarative_config_parse_bytes((const uint8_t *) fixture->json, strlen(fixture->json),
                                        fixture->path, &state->model, error)) return false;
    snprintf(state->path, sizeof(state->path), "%s", fixture->path);
    state->present = true;
    return true;
}

static bool declarative_reload_test_capture_topology(const struct declarative_topology_bounds_config *bounds,
                                                     struct declarative_topology *topology,
                                                     void *context)
{
    struct declarative_reload_fixture *fixture = context;
    ++fixture->topology_calls;
    if (bounds && fixture->captured_bounds_count < array_count(fixture->captured_bounds)) {
        fixture->captured_bounds[fixture->captured_bounds_count++] = *bounds;
    }
    if (fixture->mutate_topology_at_call) {
        if (fixture->topology_calls >= fixture->mutate_topology_at_call) {
            fixture->topology.replacement_uuid_sid = fixture->mutate_uuid_sid;
            fixture->topology.replacement_uuid = fixture->mutate_uuid;
        } else {
            fixture->topology.replacement_uuid_sid = 0;
            fixture->topology.replacement_uuid = NULL;
        }
    }
    return declarative_topology_capture(&fixture->topology_ops, topology);
}

static bool declarative_reload_test_query_sid(uint64_t sid, const uint32_t **wids,
                                              size_t *count, void *context)
{
    struct declarative_reload_fixture *fixture = context;
    ++fixture->query_calls;
    if (fixture->query_fail) return false;
    if (sid == 11 && fixture->window_count) {
        *wids = fixture->wids;
        *count = fixture->window_count;
    } else if (sid == 12 && fixture->second_space_has_window) {
        *wids = &fixture->second_space_window.id;
        *count = 1;
    } else {
        *wids = NULL;
        *count = 0;
    }
    return true;
}

static int declarative_reload_test_query_sid_result(uint64_t sid, const uint32_t **wids,
                                                    size_t *count, void *context)
{
    return declarative_reload_test_query_sid(sid, wids, count, context)
        ? DECLARATIVE_SPACE_QUERY_OK : DECLARATIVE_SPACE_QUERY_RESOURCE;
}

static struct window *declarative_reload_test_find_window(uint32_t wid, void *context)
{
    struct declarative_reload_fixture *fixture = context;
    if (wid == fixture->missing_wid) return NULL;
    if (wid == fixture->second_space_window.id) return &fixture->second_space_window;
    for (size_t i = 0; i < array_count(fixture->windows); ++i) {
        if (fixture->windows[i].id == wid) return &fixture->windows[i];
    }
    return NULL;
}

static bool declarative_reload_test_is_eligible(struct window *window, void *context)
{
    (void) context;
    return window != NULL;
}

static bool declarative_reload_test_postcommit_window(struct window *window, void *context)
{
    (void) window;
    struct declarative_reload_fixture *fixture = context;
    ++fixture->postcommit_calls;
    if (fixture->postcommit_fail) ++fixture->postcommit_failures;
    return !fixture->postcommit_fail;
}

static bool declarative_reload_test_postcommit_view(struct view *view, void *context)
{
    (void) view;
    struct declarative_reload_fixture *fixture = context;
    ++fixture->postcommit_calls;
    if (fixture->postcommit_fail) ++fixture->postcommit_failures;
    return !fixture->postcommit_fail;
}

static bool declarative_reload_test_postcommit_feedback(struct window_node *node, void *context)
{
    (void) node;
    struct declarative_reload_fixture *fixture = context;
    ++fixture->postcommit_calls;
    if (fixture->postcommit_fail) ++fixture->postcommit_failures;
    return !fixture->postcommit_fail;
}

static void declarative_reload_test_refresh_active_window_highlight(void *context)
{
    ++((struct declarative_reload_fixture *) context)->highlight_refresh_calls;
}

static void declarative_reload_test_refresh_insert_feedback(void *context)
{
    ++((struct declarative_reload_fixture *) context)->refresh_calls;
}

static void declarative_reload_test_postcommit_probe(bool committed, void *context)
{
    struct declarative_reload_fixture *fixture = context;
    ++fixture->probe_calls;
    fixture->probe_committed = committed;
}

static struct declarative_reload_test_ops declarative_reload_test_ops(struct declarative_reload_fixture *fixture)
{
    fixture->postcommit_ops = (struct declarative_space_postcommit_ops) {
        .layer_normal = declarative_reload_test_postcommit_window,
        .layer_below = declarative_reload_test_postcommit_window,
        .purify = declarative_reload_test_postcommit_window,
        .update = declarative_reload_test_postcommit_view,
        .flush = declarative_reload_test_postcommit_view,
        .dispose_feedback = declarative_reload_test_postcommit_feedback,
        .context = fixture
    };
    return (struct declarative_reload_test_ops) {
        .select = declarative_reload_test_select,
        .capture_topology = declarative_reload_test_capture_topology,
        .query_sid = declarative_reload_test_query_sid,
        .query_sid_result = declarative_reload_test_query_sid_result,
        .find_window = declarative_reload_test_find_window,
        .is_eligible = declarative_reload_test_is_eligible,
        .postcommit_ops = &fixture->postcommit_ops,
        .refresh_active_window_highlight = declarative_reload_test_refresh_active_window_highlight,
        .refresh_insert_feedback = declarative_reload_test_refresh_insert_feedback,
        .postcommit_probe = declarative_reload_test_postcommit_probe,
        .context = fixture
    };
}

static void declarative_reload_test_save(struct declarative_reload_saved_state *saved)
{
    *saved = (struct declarative_reload_saved_state) {
        .event_loop = g_event_loop,
        .window_manager = declarative_install_test_window_manager_capture(&g_window_manager),
        .space_manager = g_space_manager,
        .display_manager = g_display_manager,
        .mouse_state = g_mouse_state,
        .menu_manager = g_menu_bar_manager,
        .runtime = g_declarative_runtime_state,
        .verbose = g_verbose
    };
}

static void declarative_reload_test_restore(const struct declarative_reload_saved_state *saved)
{
    g_verbose = saved->verbose;
    g_declarative_runtime_state = saved->runtime;
    g_menu_bar_manager = saved->menu_manager;
    g_mouse_state = saved->mouse_state;
    g_display_manager = saved->display_manager;
    g_space_manager = saved->space_manager;
    declarative_install_test_window_manager_restore(&g_window_manager, &saved->window_manager);
    g_event_loop = saved->event_loop;
}

static bool declarative_reload_test_setup(struct declarative_reload_fixture *fixture,
                                          struct declarative_reload_saved_state *saved)
{
    declarative_reload_test_save(saved);
    g_event_loop = (struct event_loop) {0};
    declarative_install_test_window_manager_clear_nonmutex(&g_window_manager);
    g_space_manager = (struct space_manager) {0};
    g_display_manager = (struct display_manager) {0};
    g_mouse_state = (struct mouse_state) {
        .modifier = MOUSE_MOD_FN, .action1 = MOUSE_MODE_MOVE,
        .action2 = MOUSE_MODE_RESIZE, .drop_action = MOUSE_MODE_SWAP
    };
    g_declarative_runtime_state = (struct declarative_runtime_state) {0};
    g_menu_bar_manager = (struct menu_bar_manager_state) { .initialized = true };
    g_menu_bar_manager.settings = (struct menu_bar_settings) {
        .enabled = MENU_BAR_DISABLED, .style = MENU_BAR_STYLE_COMPACT,
        .space_filter = MENU_BAR_SPACE_FILTER_OCCUPIED
    };
    menu_bar_manager_startup_staging_open();
    declarative_install_test_reset();

    uint64_t empty_uuid_sid = fixture->topology.empty_uuid_sid;
    declarative_topology_test_fixture_init(&fixture->topology, fixture->settle_startup_topology);
    fixture->topology.empty_uuid_sid = empty_uuid_sid;
    fixture->topology_ops = declarative_topology_test_ops(&fixture->topology);
    struct declarative_startup_state startup = { .present = true };
    if (fixture->initial_json) {
        (void) declarative_config_parse_bytes((const uint8_t *) fixture->initial_json,
                                              strlen(fixture->initial_json), fixture->path,
                                              &startup.model, NULL);
    } else {
        startup.model = declarative_install_test_model();
    }
    snprintf(startup.path, sizeof(startup.path), "%s", "/tmp/reload-initial.jsonc");
    struct declarative_install_test_context install = { .startup = &startup, .ops = &fixture->topology_ops };
    bool result = startup.model && event_loop_begin_bootstrap(&g_event_loop, declarative_install_test_bootstrap, &install);
    declarative_startup_destroy(&startup);
    return result;
}

static void declarative_reload_test_teardown(struct declarative_reload_fixture *fixture,
                                             const struct declarative_reload_saved_state *saved)
{
    if (g_event_loop.semaphore) event_loop_end(&g_event_loop);
    declarative_reload_test_set_message_ops(NULL);
    declarative_reload_test_fail_stage(DECLARATIVE_RELOAD_TEST_STAGE_NONE);
    declarative_install_test_reset();
    declarative_topology_test_fixture_destroy(&fixture->topology);
    menu_bar_manager_startup_staging_abort();
    declarative_reload_test_restore(saved);
}

struct declarative_reload_worker_context
{
    FILE *response;
    const struct declarative_reload_test_ops *ops;
    bool result;
};

static bool declarative_reload_test_worker(void *context)
{
    struct declarative_reload_worker_context *reload = context;
    reload->result = declarative_config_reload_with_test_ops(reload->response, reload->ops);
    return true;
}

static bool declarative_reload_test_message_worker(void *context)
{
    struct declarative_reload_worker_context *reload = context;
    char message[] = "reload\0";
    handle_domain_config(reload->response, message_test_token("config"), message);
    reload->result = true;
    return true;
}

static bool declarative_reconcile_test_worker(void *context)
{
    struct declarative_reload_worker_context *reconcile = context;
    reconcile->result = declarative_configuration_reconcile_with_test_ops(reconcile->ops);
    return true;
}

struct declarative_mode_worker_context
{
    const char *name;
    bool activate;
    bool result;
    struct declarative_modes_error error;
    size_t install_allocations;
    size_t space_allocations;
    size_t *query_counter;
    size_t query_calls_after;
    char selected[DECLARATIVE_CONFIG_MAX_STRING_BYTES + 1];
};

static bool declarative_mode_test_worker(void *context)
{
    struct declarative_mode_worker_context *mode = context;
    mode->result = mode->activate ? declarative_mode_activate(mode->name, &mode->error)
                                  : declarative_mode_deactivate(&mode->error);
    const char *selected = declarative_installed_selected_mode();
    mode->install_allocations = declarative_install_test_allocation_count();
    mode->space_allocations = declarative_space_test_allocation_count();
    if (mode->query_counter) mode->query_calls_after = *mode->query_counter;
    snprintf(mode->selected, sizeof(mode->selected), "%s", selected ? selected : "");
    return true;
}

static bool declarative_mode_run(struct declarative_mode_worker_context *mode)
{
    return event_loop_perform_sync(&g_event_loop, declarative_mode_test_worker, mode);
}

static bool declarative_mode_layout_message_worker(void *context)
{
    enum view_type layout = (enum view_type) (intptr_t) context;
    enum declarative_apply_result result = declarative_apply_runtime_setting(
        DECLARATIVE_CONFIG_LAYOUT,
        &(struct declarative_value) { .present = true, .enumeration = layout }, 0);
    struct view *view = table_find(&g_space_manager.view, &(uint64_t) { 11 });
    if (result == DECLARATIVE_APPLY_OK && view) {
        view->layout = layout;
        view->scaffold_fingerprint = 0;
    }
    handle_global_layout_result(NULL, result);
    return true;
}

static bool declarative_reload_barrier(void *context)
{
    (void) context;
    return true;
}

static enum declarative_topology_result declarative_mode_fault_topology_result;
static int declarative_mode_fault_capture_result(
    const struct declarative_topology_bounds_config *bounds,
    struct declarative_topology *topology, void *context)
{
    if (declarative_mode_fault_topology_result != DECLARATIVE_TOPOLOGY_OK) {
        return declarative_mode_fault_topology_result;
    }
    struct declarative_reload_fixture *fixture = context;
    return declarative_reload_test_capture_topology(bounds, topology, fixture)
         ? DECLARATIVE_TOPOLOGY_OK : DECLARATIVE_TOPOLOGY_SETTLING;
}

static uint32_t *declarative_mode_inventory_unavailable(
    uint64_t *sids, int sid_count, int flags, int *count, bool include_minimized, bool *success)
{
    (void) sids; (void) sid_count; (void) flags; (void) include_minimized;
    *count = 0;
    *success = false;
    return NULL;
}

static int declarative_mode_production_query_result(
    uint64_t sid, const uint32_t **wids, size_t *count, void *context)
{
    return declarative_reload_query_sid_result(sid, wids, count, context);
}

struct declarative_mode_message_fault_context {
    bool activate;
    char *output;
    size_t output_length;
    uint32_t reservation;
};

static bool declarative_mode_message_fault_worker(void *opaque)
{
    struct declarative_mode_message_fault_context *context = opaque;
    char activate[] = "mode\0--activate\0work\0";
    char deactivate[] = "mode\0--deactivate\0";
    char *wire = context->activate ? activate : deactivate;
    size_t length = context->activate ? sizeof(activate) : sizeof(deactivate);
    FILE *response = open_memstream(&context->output, &context->output_length);
    if (!response) return false;
    handle_message(response, wire, length);
    fclose(response);
    context->reservation = declarative_reload_test_reconcile_reservation();
    return true;
}

struct declarative_reconcile_diagnostic_context
{
    const struct declarative_reload_test_ops *test_ops;
    enum declarative_reconcile_result outcome;
    char diagnostic[160];
};

static bool declarative_reconcile_diagnostic_worker(void *context)
{
    struct declarative_reconcile_diagnostic_context *check = context;
    struct declarative_reload_ops ops = declarative_reload_ops_from_test(check->test_ops);
    check->outcome = declarative_configuration_reconcile_with_ops(
        &ops, check->diagnostic, sizeof(check->diagnostic));
    return true;
}

static bool declarative_reconcile_diagnostic_run(struct declarative_reconcile_diagnostic_context *check)
{
    memset(check->diagnostic, 0, sizeof(check->diagnostic));
    return event_loop_perform_sync(&g_event_loop, declarative_reconcile_diagnostic_worker, check);
}

static bool declarative_reload_run(struct declarative_reload_test_ops *ops, FILE *response)
{
    struct declarative_reload_worker_context reload = { .response = response, .ops = ops };
    if (!event_loop_perform_sync(&g_event_loop, declarative_reload_test_worker, &reload)) return false;
    return reload.result;
}

static bool declarative_reconcile_run(struct declarative_reload_test_ops *ops)
{
    struct declarative_reload_worker_context reconcile = { .ops = ops };
    if (!event_loop_perform_sync(&g_event_loop, declarative_reconcile_test_worker, &reconcile)) return false;
    return reconcile.result;
}

static void declarative_reload_add_runtime_rule(const char *label)
{
    struct rule rule = { .label = strdup(label) };
    if (rule_add(&rule) != RULE_ADD_OK) rule_destroy(&rule);
}

static struct window_node *declarative_reload_find_wid(struct window_node *node, uint32_t wid)
{
    if (!node || (!node->left && !node->right)) {
        for (int i = 0; node && i < node->window_count; ++i) if (node->window_list[i] == wid) return node;
        return NULL;
    }
    struct window_node *found = declarative_reload_find_wid(node->left, wid);
    return found ? found : declarative_reload_find_wid(node->right, wid);
}

static void declarative_reload_set_inventory(struct declarative_reload_fixture *fixture, size_t count)
{
    fixture->window_count = count;
    for (size_t i = 0; i < count; ++i) {
        fixture->wids[i] = (uint32_t) i + 1;
        fixture->windows[i].id = fixture->wids[i];
    }
}

static void declarative_reload_test_update_track_frames(struct view *view, void *context)
{
    if (view_layout_is_tracks(view->layout)) {
        view->root->area = view_layout_area(view, CGRectMake(-100, 0, 800, 600));
        view_update_tracks(view);
    }
}

static bool declarative_reload_test_weighted_tracks_update(struct view *view, void *context)
{
    declarative_reload_test_update_track_frames(view, context);
    return declarative_reload_test_postcommit_view(view, context);
}

TEST_FUNC(placement_history_records_published_policy_changes_only,
{
    const char initial[] = "{\"version\":1,\"config\":{\"layout\":\"bsp\"}}";
    struct declarative_reload_fixture fixture = { .initial_json = initial, .json = initial, .path = "/tmp/history.jsonc" };
    struct declarative_reload_saved_state saved;
    bool setup = declarative_reload_test_setup(&fixture, &saved);
    TEST_CHECK(setup, true);
    if (!setup) { declarative_reload_test_teardown(&fixture, &saved); return false; }
    declarative_reload_set_inventory(&fixture, 1);
    fixture.windows[0].ax_generation = ++window_manager_ax_generation;
    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    uint64_t before = placement_next;
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    TEST_CHECK(placement_next, before + 1);
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    TEST_CHECK(placement_next, before + 1);
    fixture.json = "{\"version\":1,\"config\":{\"layout\":\"float\"}}";
    fixture.query_fail = true;
    TEST_CHECK(declarative_reload_run(&ops, NULL), false);
    TEST_CHECK(placement_next, before + 1);
    fixture.query_fail = false;
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    TEST_CHECK(placement_next, before + 2);
    if (placement_next == before + 2) {
        TEST_CHECK(string_equals(placement_entries[before % PLACEMENT_CAPACITY].event, "tiled"), true);
        TEST_CHECK(string_equals(placement_entries[(before + 1) % PLACEMENT_CAPACITY].event, "untiled"), true);
    }
    declarative_reload_test_teardown(&fixture, &saved);
})

TEST_FUNC(declarative_reload_weighted_tracks_publishes_settings_and_preserves_membership,
{
    const char initial[] = "{\"version\":1,\"config\":{\"layout\":\"columns\",\"window_gap\":8,"
        "\"track_limit\":2,\"track_weights\":\"3,1\"},"
        "\"spaces\":[{\"match\":{\"index\":2},\"settings\":{\"layout\":\"rows\"}}]}";
    const char changed_weights[] = "{\"version\":1,\"config\":{\"layout\":\"columns\",\"window_gap\":8,"
        "\"track_limit\":2,\"track_weights\":\"1,3\"},"
        "\"spaces\":[{\"match\":{\"index\":2},\"settings\":{\"layout\":\"rows\"}}]}";
    struct declarative_reload_fixture fixture = { .initial_json = initial, .json = initial, .path = "/tmp/reload-tracks.jsonc" };
    struct declarative_reload_saved_state saved;
    bool setup = declarative_reload_test_setup(&fixture, &saved);
    TEST_CHECK(setup, true);
    if (!setup) { declarative_reload_test_teardown(&fixture, &saved); return false; }

    struct view *view = table_find(&g_space_manager.view, &(uint64_t) { 11 });
    struct view *rows = table_find(&g_space_manager.view, &(uint64_t) { 12 });
    TEST_CHECK(view->layout, VIEW_COLUMNS);
    TEST_CHECK(rows->layout, VIEW_ROWS);
    TEST_CHECK(g_space_manager.tracks.limit, 2);
    TEST_CHECK(g_space_manager.tracks.weights.values[0], 3U);
    declarative_reload_set_inventory(&fixture, 3);
    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    fixture.postcommit_ops.update = declarative_reload_test_weighted_tracks_update;
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    TEST_CHECK(view->root->window_area[0].w, 594.0f);
    TEST_CHECK(view->root->window_area[2].w, 198.0f);
    TEST_CHECK(window_node_make_window_order_head(view->root, 2), true);
    TEST_CHECK(window_node_make_window_order_head(view->root, 1), true);
    TEST_CHECK(view_track_top_window(view, 1), 2U);

    declarative_reload_set_inventory(&fixture, 4);
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    struct window_node *root = view->root;
    TEST_CHECK(root->window_count, 4);
    TEST_CHECK(view_track_top_window(view, 1), 2U);
    TEST_CHECK(memcmp(root->window_list, fixture.wids, fixture.window_count * sizeof(*fixture.wids)), 0);
    TEST_CHECK(memcmp(&root->window_area[1], &root->window_area[3], sizeof(struct area)), 0);
    TEST_CHECK(g_window_manager.managed_window.count, 4);

    fixture.json = changed_weights;
    fixture.query_fail = true;
    TEST_CHECK(declarative_reload_run(&ops, NULL), false);
    TEST_CHECK(view->root, root);
    TEST_CHECK(g_space_manager.tracks.weights.values[0], 3U);
    TEST_CHECK(root->window_area[0].w, 594.0f);
    fixture.query_fail = false;
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    TEST_CHECK(view->root, root);
    TEST_CHECK(g_space_manager.tracks.weights.values[0], 1U);
    TEST_CHECK(view->root->window_area[0].w, 198.0f);
    TEST_CHECK(view->root->window_area[3].w, 594.0f);
    TEST_CHECK(memcmp(view->root->window_list, fixture.wids, fixture.window_count * sizeof(*fixture.wids)), 0);
    TEST_CHECK(table_find(&g_window_manager.managed_window, &fixture.wids[3]), view);

    fixture.json = "{\"version\":1,\"config\":{\"layout\":\"columns\",\"window_gap\":8}}";
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    TEST_CHECK(view->root, root);
    TEST_CHECK(g_space_manager.tracks.limit, 0);
    TEST_CHECK(g_space_manager.tracks.weights.values[0], 0U);
    TEST_CHECK(view->root->window_area[0].w, 194.0f);
    TEST_CHECK(view->root->window_area[3].w, 194.0f);
    TEST_CHECK(view->root->window_area[3].x, 506.0f);
    declarative_reload_test_teardown(&fixture, &saved);
})

static bool declarative_reload_test_flush_tracks(struct view *view, void *context)
{
    view_clear_flag(view, VIEW_IS_DIRTY);
    return declarative_reload_test_postcommit_view(view, context);
}

static bool declarative_reload_test_tracks_not_visible(uint64_t sid, void *context)
{
    return false;
}

static bool declarative_reload_test_override_tracks(void *context)
{
    struct view_track_weights weights = { .values = { 3, 1 } };
    return declarative_apply_runtime_setting(DECLARATIVE_CONFIG_TRACK_LIMIT,
               &(struct declarative_value) { .present = true, .integer = 2 }, 0) == DECLARATIVE_APPLY_OK &&
           declarative_apply_runtime_setting(DECLARATIVE_CONFIG_TRACK_WEIGHTS,
               &(struct declarative_value) { .present = true, .track_weights = &weights }, 11) == DECLARATIVE_APPLY_OK;
}

TEST_FUNC(declarative_scoped_track_policy_follows_mode_topology_and_reload,
{
    const char initial[] = "{\"version\":2,\"config\":{\"layout\":\"columns\",\"track_limit\":2,\"track_weights\":\"1,1\"},"
        "\"displays\":[{\"match\":{\"uuid\":\"display-a\"},\"settings\":{\"track_limit\":2,\"track_weights\":\"3,1\"}},"
        "{\"match\":{\"uuid\":\"display-a\"},\"settings\":{\"track_weights\":\"4,1\"}},"
        "{\"match\":{\"uuid\":\"display-b\"},\"settings\":{\"track_limit\":0,\"track_weights\":\"2,1\"}}],"
        "\"spaces\":[{\"match\":{\"uuid\":\"space-11\"},\"settings\":{\"track_weights\":\"1,3\"}}],"
        "\"modes\":[{\"name\":\"work\",\"spaces\":[{\"match\":{\"uuid\":\"space-11\"},"
        "\"settings\":{\"track_limit\":1,\"track_weights\":\"default\"}}]}],\"active_mode\":\"work\"}";
    const char changed[] = "{\"version\":1,\"config\":{\"layout\":\"columns\",\"track_limit\":2,\"track_weights\":\"1,1\"},"
        "\"displays\":[{\"match\":{\"uuid\":\"display-b\"},\"settings\":{\"track_limit\":0,\"track_weights\":\"1,2\"}}]}";
    const char changed_weights[] = "{\"version\":1,\"config\":{\"layout\":\"columns\",\"track_limit\":2,\"track_weights\":\"1,1\"},"
        "\"displays\":[{\"match\":{\"uuid\":\"display-b\"},\"settings\":{\"track_limit\":0,\"track_weights\":\"3,2\"}}]}";
    struct declarative_reload_fixture fixture = {
        .initial_json = initial, .json = initial, .path = "/tmp/reload-scoped-tracks.jsonc"
    };
    struct declarative_reload_saved_state saved;
    bool setup = declarative_reload_test_setup(&fixture, &saved);
    TEST_CHECK(setup, true);
    if (!setup) { declarative_reload_test_teardown(&fixture, &saved); return false; }
    struct view *moving = table_find(&g_space_manager.view, &(uint64_t) { 11 });
    struct view *staying = table_find(&g_space_manager.view, &(uint64_t) { 12 });
    struct view *fullscreen = table_find(&g_space_manager.view, &(uint64_t) { 21 });
    TEST_CHECK(moving->tracks.limit, 1);
    TEST_CHECK(moving->tracks.weights.values[0], 0U);
    TEST_CHECK(staying->tracks.limit, 2);
    TEST_CHECK(staying->tracks.weights.values[0], 4U);
    TEST_CHECK(fullscreen->tracks.weights.values[0], 0U);

    declarative_reload_set_inventory(&fixture, 3);
    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    fixture.postcommit_ops.update = declarative_reload_test_weighted_tracks_update;
    fixture.postcommit_ops.flush = declarative_reload_test_flush_tracks;
    declarative_reload_test_set_message_ops(&ops);
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    struct window_node *root = moving->root;
    TEST_CHECK(view_track_count(moving), 1);
    TEST_CHECK(root->window_area[0].w, 800.0f);
    TEST_CHECK(view_is_dirty(moving), false);

    struct declarative_mode_worker_context deactivate = {0};
    TEST_CHECK(declarative_mode_run(&deactivate), true);
    TEST_CHECK(deactivate.result, true);
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
    TEST_CHECK(view_track_count(moving), 2);
    TEST_CHECK(root->window_area[0].w, 200.0f);
    TEST_CHECK(root->window_area[2].w, 600.0f);

    const uint64_t first[] = { 12 }, second[] = { 11, 21 };
    for (size_t i = 0; i < 2; ++i) {
        CFRelease(fixture.topology.topology[i]);
        fixture.topology.topology[i] = declarative_topology_test_topology(CFSTR("display-a"), first, 1,
                                                                          CFSTR("display-b"), second, 2);
        fixture.topology.active_sid[i] = 12;
    }
    TEST_CHECK(declarative_reconcile_run(&ops), true);
    TEST_CHECK(view_track_count(moving), 3);
    TEST_CHECK(root->window_area[0].w, 160.0f);
    TEST_CHECK(staying->tracks.weights.values[0], 4U);

    TEST_OVERRIDE(view_test_platform_ops, ((struct view_test_platform_ops) {
        .update_windows = declarative_reload_test_update_track_frames,
        .space_is_visible = declarative_reload_test_tracks_not_visible, .context = &fixture
    }));
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_test_override_tracks, NULL), true);
    TEST_CHECK(view_track_count(moving), 2);
    TEST_CHECK(root->window_area[0].w, 600.0f);
    TEST_CHECK(staying->tracks.weights.values[0], 4U);
    struct declarative_mode_worker_context activate = { .activate = true, .name = "work" };
    TEST_CHECK(declarative_mode_run(&activate), true);
    TEST_CHECK(activate.result, true);
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
    TEST_CHECK(view_track_count(moving), 2);
    TEST_CHECK(root->window_area[0].w, 600.0f);

    fixture.json = changed;
    fixture.query_fail = true;
    TEST_CHECK(declarative_reload_run(&ops, NULL), false);
    TEST_CHECK(view_track_count(moving), 2);
    TEST_CHECK(root->window_area[0].w, 600.0f);
    TEST_CHECK(g_declarative_runtime_state.global[DECLARATIVE_CONFIG_TRACK_LIMIT].present, true);
    TEST_CHECK(moving->runtime_ownership[DECLARATIVE_RUNTIME_SPACE_TRACK_WEIGHTS].present, true);

    fixture.query_fail = false;
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    TEST_CHECK(view_track_count(moving), 3);
    TEST_CHECK(root->window_area[0].w, 200.0f);
    TEST_CHECK(root->window_area[1].w, 400.0f);
    TEST_CHECK(staying->tracks.weights.values[0], 1U);
    TEST_CHECK(g_declarative_runtime_state.global[DECLARATIVE_CONFIG_TRACK_LIMIT].present, false);
    TEST_CHECK(moving->runtime_ownership[DECLARATIVE_RUNTIME_SPACE_TRACK_WEIGHTS].present, false);

    TEST_CHECK(view_is_dirty(moving), false);
    fixture.json = changed_weights;
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    TEST_CHECK(view_track_count(moving), 3);
    TEST_CHECK(moving->root->window_area[0].w, 400.0f);
    TEST_CHECK(moving->root, root);
    TEST_CHECK(memcmp(moving->root->window_list, fixture.wids, fixture.window_count * sizeof(*fixture.wids)), 0);
    TEST_CHECK(table_find(&g_window_manager.managed_window, &fixture.wids[2]), moving);
    declarative_reload_test_teardown(&fixture, &saved);
})

TEST_FUNC(declarative_reload_track_capacity_preserves_owners_and_fills_free_slot,
{
    const char initial[] = "{\"version\":1,\"config\":{\"layout\":\"columns\",\"track_limit\":2,\"track_weights\":\"3,1\"}}";
    const char changed[] = "{\"version\":1,\"config\":{\"layout\":\"columns\",\"track_limit\":2,\"track_weights\":\"1,3\"},"
        "\"spaces\":[{\"match\":{\"index\":2},\"settings\":{\"window_gap\":17}}]}";
    struct declarative_reload_fixture fixture = { .initial_json = initial, .json = initial, .path = "/tmp/reload-full-tracks.jsonc" };
    struct declarative_reload_saved_state saved;
    bool setup = declarative_reload_test_setup(&fixture, &saved);
    TEST_CHECK(setup, true);
    if (!setup) { declarative_reload_test_teardown(&fixture, &saved); return false; }

    declarative_reload_set_inventory(&fixture, NODE_MAX_WINDOW_COUNT);
    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    struct view *columns = table_find(&g_space_manager.view, &(uint64_t) { 11 });
    struct view *other = table_find(&g_space_manager.view, &(uint64_t) { 12 });
    struct window_node *root = columns->root;
    TEST_CHECK(root->window_count, NODE_MAX_WINDOW_COUNT);

    uint32_t first_new = NODE_MAX_WINDOW_COUNT + 1, second_new = NODE_MAX_WINDOW_COUNT + 2;
    declarative_reload_set_inventory(&fixture, second_new);
    memmove(fixture.wids + 1, fixture.wids, NODE_MAX_WINDOW_COUNT * sizeof(*fixture.wids));
    fixture.wids[0] = first_new;
    fixture.json = changed;
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    TEST_CHECK(columns->root, root);
    TEST_CHECK(g_space_manager.tracks.weights.values[0], 1U);
    TEST_CHECK(other->window_gap, 17);
    TEST_CHECK(g_window_manager.managed_window.count, NODE_MAX_WINDOW_COUNT);
    for (uint32_t wid = 1; wid <= NODE_MAX_WINDOW_COUNT; ++wid) {
        TEST_CHECK(table_find(&g_window_manager.managed_window, &wid), columns);
    }
    TEST_CHECK(table_find(&g_window_manager.managed_window, &first_new), NULL);
    TEST_CHECK(table_find(&g_window_manager.managed_window, &second_new), NULL);

    /* A previously observed owner departs, leaving room for only the first newcomer. */
    memmove(fixture.wids + 1, fixture.wids + 2, NODE_MAX_WINDOW_COUNT * sizeof(*fixture.wids));
    --fixture.window_count;
    TEST_CHECK(declarative_reconcile_run(&ops), true);
    TEST_CHECK(columns->root->window_count, NODE_MAX_WINDOW_COUNT);
    for (uint32_t wid = 2; wid <= NODE_MAX_WINDOW_COUNT; ++wid) {
        TEST_CHECK(columns->root->window_list[wid - 2], wid);
    }
    TEST_CHECK(columns->root->window_list[NODE_MAX_WINDOW_COUNT - 1], first_new);
    TEST_CHECK(g_window_manager.managed_window.count, NODE_MAX_WINDOW_COUNT);
    TEST_CHECK(table_find(&g_window_manager.managed_window, &(uint32_t) { 1 }), NULL);
    TEST_CHECK(table_find(&g_window_manager.managed_window, &first_new), columns);
    TEST_CHECK(table_find(&g_window_manager.managed_window, &second_new), NULL);
    declarative_reload_test_teardown(&fixture, &saved);
})

TEST_FUNC(declarative_reload_track_capacity_lower_limit_and_convert_with_excess,
{
    const char initial[] = "{\"version\":1,\"config\":{\"layout\":\"rows\"}}";
    struct declarative_reload_fixture fixture = { .initial_json = initial, .json = initial, .path = "/tmp/reload-excess-rows.jsonc" };
    struct declarative_reload_saved_state saved;
    bool setup = declarative_reload_test_setup(&fixture, &saved);
    TEST_CHECK(setup, true);
    if (!setup) { declarative_reload_test_teardown(&fixture, &saved); return false; }

    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    fixture.postcommit_ops.update = declarative_reload_test_weighted_tracks_update;
    declarative_reload_set_inventory(&fixture, NODE_MAX_WINDOW_COUNT);
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    struct view *view = table_find(&g_space_manager.view, &(uint64_t) { 11 });
    struct window_node *root = view->root;
    const int last = NODE_MAX_WINDOW_COUNT - 1;
    TEST_CHECK(root->window_area[last].y > root->window_area[0].y, true);

    declarative_reload_set_inventory(&fixture, NODE_MAX_WINDOW_COUNT + 1);
    fixture.json = "{\"version\":1,\"config\":{\"layout\":\"rows\",\"track_limit\":1}}";
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    TEST_CHECK(view->root, root);
    TEST_CHECK(g_space_manager.tracks.limit, 1);
    TEST_CHECK(root->window_count, NODE_MAX_WINDOW_COUNT);
    TEST_CHECK(memcmp(&root->window_area[0], &root->window_area[last], sizeof(struct area)), 0);
    TEST_CHECK(table_find(&g_window_manager.managed_window, &fixture.wids[last + 1]), NULL);

    /* Accordion cannot fit all 33; BSP can and must take the unowned window too. */
    uint64_t generation = declarative_installed.generation;
    fixture.json = "{\"version\":1,\"config\":{\"layout\":\"accordion_horizontal\"}}";
    TEST_CHECK(declarative_reload_run(&ops, NULL), false);
    TEST_CHECK(declarative_installed.generation, generation);
    TEST_CHECK(view->layout, VIEW_ROWS);
    TEST_CHECK(view->root, root);
    TEST_CHECK(g_space_manager.tracks.limit, 1);
    TEST_CHECK(g_window_manager.managed_window.count, NODE_MAX_WINDOW_COUNT);

    fixture.json = "{\"version\":1,\"config\":{\"layout\":\"bsp\"}}";
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    TEST_CHECK(view->layout, VIEW_BSP);
    TEST_CHECK(g_window_manager.managed_window.count, NODE_MAX_WINDOW_COUNT + 1);
    for (size_t i = 0; i < fixture.window_count; ++i) {
        TEST_CHECK(table_find(&g_window_manager.managed_window, &fixture.wids[i]), view);
        TEST_CHECK(declarative_reload_find_wid(view->root, fixture.wids[i]) != NULL, true);
    }
    declarative_reload_test_teardown(&fixture, &saved);
})

TEST_FUNC(declarative_reload_track_capacity_rejects_overfull_conversion_atomically,
{
    const char initial[] = "{\"version\":1,\"config\":{\"layout\":\"bsp\",\"window_gap\":5}}";
    struct declarative_reload_fixture fixture = { .initial_json = initial, .json = initial, .path = "/tmp/reload-track-conversion.jsonc" };
    struct declarative_reload_saved_state saved;
    bool setup = declarative_reload_test_setup(&fixture, &saved);
    TEST_CHECK(setup, true);
    if (!setup) { declarative_reload_test_teardown(&fixture, &saved); return false; }

    declarative_reload_set_inventory(&fixture, NODE_MAX_WINDOW_COUNT + 1);
    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    struct view *view = table_find(&g_space_manager.view, &(uint64_t) { 11 });
    struct window_node *root = view->root;
    struct bucket **buckets = g_window_manager.managed_window.buckets;
    uint64_t generation = declarative_installed.generation;
    TEST_CHECK(view->layout, VIEW_BSP);
    TEST_CHECK(g_window_manager.managed_window.count, NODE_MAX_WINDOW_COUNT + 1);

    fixture.json = "{\"version\":1,\"config\":{\"layout\":\"rows\",\"window_gap\":17}}";
    TEST_CHECK(declarative_reload_run(&ops, NULL), false);
    TEST_CHECK(declarative_installed.generation, generation);
    TEST_CHECK(view->layout, VIEW_BSP);
    TEST_CHECK(view->window_gap, 5);
    TEST_CHECK(view->root, root);
    TEST_CHECK(g_window_manager.managed_window.buckets, buckets);
    TEST_CHECK(g_window_manager.managed_window.count, NODE_MAX_WINDOW_COUNT + 1);
    for (uint32_t wid = 1; wid <= NODE_MAX_WINDOW_COUNT + 1; ++wid) {
        TEST_CHECK(table_find(&g_window_manager.managed_window, &wid), view);
        TEST_CHECK(declarative_reload_find_wid(view->root, wid) != NULL, true);
    }
    declarative_reload_test_teardown(&fixture, &saved);
})

TEST_FUNC(declarative_reload_track_capacity_keeps_managed_transfer_atomic_and_prioritized,
{
    const char initial[] = "{\"version\":1,\"config\":{\"layout\":\"bsp\",\"window_gap\":5},"
        "\"spaces\":[{\"match\":{\"index\":1},\"settings\":{\"layout\":\"rows\"}}]}";
    uint32_t newcomer = NODE_MAX_WINDOW_COUNT + 1, transfer = NODE_MAX_WINDOW_COUNT + 2;
    struct declarative_reload_fixture fixture = {
        .initial_json = initial, .json = initial, .path = "/tmp/reload-track-transfer.jsonc",
        .second_space_window = { .id = transfer }, .second_space_has_window = true
    };
    struct declarative_reload_saved_state saved;
    bool setup = declarative_reload_test_setup(&fixture, &saved);
    TEST_CHECK(setup, true);
    if (!setup) { declarative_reload_test_teardown(&fixture, &saved); return false; }

    declarative_reload_set_inventory(&fixture, NODE_MAX_WINDOW_COUNT);
    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    struct view *rows = table_find(&g_space_manager.view, &(uint64_t) { 11 });
    struct view *source = table_find(&g_space_manager.view, &(uint64_t) { 12 });
    struct window_node *rows_root = rows->root, *source_root = source->root;
    struct bucket **buckets = g_window_manager.managed_window.buckets;
    uint64_t generation = declarative_installed.generation;
    TEST_CHECK(rows->layout, VIEW_ROWS);
    TEST_CHECK(rows_root->window_count, NODE_MAX_WINDOW_COUNT);
    TEST_CHECK(table_find(&g_window_manager.managed_window, &transfer), source);

    declarative_reload_set_inventory(&fixture, newcomer);
    ++fixture.window_count;
    memmove(fixture.wids + 2, fixture.wids, NODE_MAX_WINDOW_COUNT * sizeof(*fixture.wids));
    fixture.wids[0] = newcomer;
    fixture.wids[1] = transfer;
    fixture.second_space_has_window = false;
    fixture.json = "{\"version\":1,\"config\":{\"layout\":\"bsp\",\"window_gap\":17},"
        "\"spaces\":[{\"match\":{\"index\":1},\"settings\":{\"layout\":\"rows\"}}]}";
    TEST_CHECK(declarative_reload_run(&ops, NULL), false);
    TEST_CHECK(declarative_installed.generation, generation);
    TEST_CHECK(source->window_gap, 5);
    TEST_CHECK(rows->root, rows_root);
    TEST_CHECK(source->root, source_root);
    TEST_CHECK(g_window_manager.managed_window.buckets, buckets);
    TEST_CHECK(table_find(&g_window_manager.managed_window, &transfer), source);

    /* The earlier unmanaged candidate must not consume the transfer's only slot. */
    memmove(fixture.wids + 2, fixture.wids + 3, (NODE_MAX_WINDOW_COUNT - 1) * sizeof(*fixture.wids));
    --fixture.window_count;
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    TEST_CHECK(declarative_installed.generation, generation + 1);
    TEST_CHECK(source->window_gap, 17);
    TEST_CHECK(source->root->window_count, 0);
    TEST_CHECK(rows->root->window_count, NODE_MAX_WINDOW_COUNT);
    TEST_CHECK(rows->root->window_list[NODE_MAX_WINDOW_COUNT - 1], transfer);
    TEST_CHECK(table_find(&g_window_manager.managed_window, &transfer), rows);
    TEST_CHECK(table_find(&g_window_manager.managed_window, &newcomer), NULL);
    declarative_reload_test_teardown(&fixture, &saved);
})

static bool declarative_reload_ownership_present(void)
{
    if (!g_declarative_runtime_state.global[DECLARATIVE_CONFIG_WINDOW_GAP].present ||
        !g_declarative_runtime_state.global[DECLARATIVE_CONFIG_WINDOW_FOCUS_FALLBACK].present ||
        g_window_manager.window_focus_fallback != WINDOW_FOCUS_FALLBACK_RECENT) return false;
    uint64_t sid = 11;
    struct view *view = table_find(&g_space_manager.view, &sid);
    return view && view->runtime_ownership[DECLARATIVE_RUNTIME_SPACE_WINDOW_GAP].present;
}

static void declarative_reload_set_ownership(void)
{
    g_declarative_runtime_state.global[DECLARATIVE_CONFIG_WINDOW_GAP] = (struct declarative_runtime_cell) {
        .present = true, .source = DECLARATIVE_SETTING_RUNTIME_GLOBAL, .value.integer = 73
    };
    g_declarative_runtime_state.global[DECLARATIVE_CONFIG_WINDOW_FOCUS_FALLBACK] = (struct declarative_runtime_cell) {
        .present = true, .source = DECLARATIVE_SETTING_RUNTIME_GLOBAL, .value.integer = WINDOW_FOCUS_FALLBACK_RECENT
    };
    g_window_manager.window_focus_fallback = WINDOW_FOCUS_FALLBACK_RECENT;
    uint64_t sid = 11;
    struct view *view = table_find(&g_space_manager.view, &sid);
    if (view) view->runtime_ownership[DECLARATIVE_RUNTIME_SPACE_WINDOW_GAP] = (struct declarative_runtime_cell) {
        .present = true, .source = DECLARATIVE_SETTING_RUNTIME_SPACE, .value.integer = 74
    };
}

TEST_FUNC(declarative_display_policies_recompute_after_space_moves_and_reload,
{
    const char initial[] = "{\"version\":2,\"config\":{\"layout\":\"bsp\",\"window_gap\":5},"
        "\"displays\":[{\"match\":{\"uuid\":\"display-a\"},\"settings\":{\"layout\":\"stack\",\"window_gap\":12,\"top_padding\":22}},"
        "{\"match\":{\"uuid\":\"display-b\",\"name\":\"Desk Display\",\"min_width\":1500,\"orientation\":\"landscape\"},"
        "\"settings\":{\"layout\":\"bsp\",\"window_gap\":15}}],"
        "\"spaces\":[{\"match\":{\"uuid\":\"space-11\"},\"settings\":{\"top_padding\":30}}],"
        "\"modes\":[{\"name\":\"work\",\"spaces\":[{\"match\":{\"uuid\":\"space-11\"},\"settings\":{\"top_padding\":40}}]}]}";
    struct declarative_reload_fixture fixture = {
        .initial_json = initial, .json = "{\"version\":1,\"config\":{\"window_gap\":6}}",
        .path = "/tmp/display-policies.jsonc"
    };
    struct declarative_reload_saved_state saved;
    bool setup = declarative_reload_test_setup(&fixture, &saved);
    TEST_CHECK(setup, true);
    if (!setup) { declarative_reload_test_teardown(&fixture, &saved); return false; }
    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    struct view *moving = table_find(&g_space_manager.view, &(uint64_t) { 11 });
    struct view *staying = table_find(&g_space_manager.view, &(uint64_t) { 12 });
    struct view *system = table_find(&g_space_manager.view, &(uint64_t) { 21 });
    TEST_CHECK(moving->layout, VIEW_STACK);
    TEST_CHECK(moving->window_gap, 12);
    TEST_CHECK(moving->top_padding, 30);
    TEST_CHECK(staying->top_padding, 22);
    TEST_CHECK(system->layout, VIEW_FLOAT);
    TEST_CHECK(system->window_gap, 0);

    declarative_reload_test_set_message_ops(&ops);
    struct declarative_mode_worker_context mode = { .name = "work", .activate = true };
    TEST_CHECK(declarative_mode_run(&mode), true);
    TEST_CHECK(mode.result, true);
    /* Activation queues reconciliation; drain it before changing the fixture. */
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
    TEST_CHECK(moving->top_padding, 40);
    moving->runtime_ownership[DECLARATIVE_RUNTIME_SPACE_TOP_PADDING] = (struct declarative_runtime_cell) {
        .present = true, .source = DECLARATIVE_SETTING_RUNTIME_SPACE, .value.integer = 50
    };

    const uint64_t first[] = { 12 }, second[] = { 11, 21 };
    fixture.topology_ops.display_facts = declarative_topology_test_display_facts;
    fixture.topology_ops.copy_display_name_if_current = declarative_topology_test_display_name;
    for (size_t i = 0; i < 2; ++i) {
        CFRelease(fixture.topology.topology[i]);
        fixture.topology.topology[i] = declarative_topology_test_topology(CFSTR("display-a"), first, 1,
                                                                          CFSTR("display-b"), second, 2);
        fixture.topology.active_sid[i] = 12;
        fixture.topology.display_facts[i][1].logical_size = CGSizeMake(1600, 900);
        fixture.topology.display_names[i][1] = CFSTR("Desk Display");
    }
    TEST_CHECK(declarative_reconcile_run(&ops), true);
    TEST_CHECK(moving->layout, VIEW_BSP);
    TEST_CHECK(moving->window_gap, 15);
    TEST_CHECK(moving->top_padding, 50);
    TEST_CHECK(staying->layout, VIEW_STACK);
    TEST_CHECK(staying->window_gap, 12);
    TEST_CHECK(system->layout, VIEW_FLOAT);
    TEST_CHECK(system->window_gap, 0);

    /* Same display UUID and Desktop, but a reconnected display ID and new geometry. */
    fixture.topology.replacement_display_b_did = 3;
    for (size_t i = 0; i < 2; ++i) {
        fixture.topology.active_displays[i][1] = 3;
        fixture.topology.display_facts[i][1].logical_size = CGSizeMake(900, 1600);
    }
    TEST_CHECK(declarative_reconcile_run(&ops), true);
    TEST_CHECK(moving->window_gap, 5);
    TEST_CHECK(moving->top_padding, 50);
    TEST_CHECK(staying->window_gap, 12);

    for (size_t i = 0; i < 2; ++i) {
        fixture.topology.display_facts[i][1].logical_size = CGSizeMake(1600, 900);
        fixture.topology.display_names[i][1] = NULL;
    }
    TEST_CHECK(declarative_reconcile_run(&ops), true);
    TEST_CHECK(moving->window_gap, 5);

    /* A fresh name snapshot queues a recheck from outside the worker. */
    for (size_t i = 0; i < 2; ++i) fixture.topology.display_names[i][1] = CFSTR("Desk Display");
    declarative_configuration_request_display_reconcile();
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
    TEST_CHECK(moving->window_gap, 15);

    FILE *response = tmpfile();
    TEST_CHECK(response != NULL, true);
    if (response) {
        TEST_CHECK(declarative_reload_run(&ops, response), true);
        fclose(response);
    }
    TEST_CHECK(moving->layout, VIEW_FLOAT);
    TEST_CHECK(moving->window_gap, 6);
    TEST_CHECK(moving->top_padding, 0);
    TEST_CHECK(moving->runtime_ownership[DECLARATIVE_RUNTIME_SPACE_TOP_PADDING].present, false);
    TEST_CHECK(staying->window_gap, 6);
    TEST_CHECK(system->layout, VIEW_FLOAT);
    TEST_CHECK(system->window_gap, 0);
    declarative_reload_test_teardown(&fixture, &saved);
})

static uint32_t declarative_topology_test_swapped_id(CFStringRef uuid, void *context)
{
    return CFEqual(uuid, CFSTR("display-a")) ? 2 : 1;
}

static CFStringRef declarative_topology_test_swapped_uuid(uint32_t did)
{
    return CFRetain(did == 1 ? CFSTR("display-b") : CFSTR("display-a"));
}

static CFStringRef declarative_topology_test_original_uuid(uint32_t did)
{
    return CFRetain(did == 1 ? CFSTR("display-a") : CFSTR("display-b"));
}

static CFStringRef declarative_topology_test_replacement_uuid(uint32_t did)
{
    return CFRetain(did == 1 ? CFSTR("display-c") : CFSTR("display-a"));
}

TEST_FUNC(declarative_reconcile_display_name_waits_for_appkit_after_display_ids_swap,
{
    struct declarative_reload_fixture fixture = {
        .initial_json = "{\"version\":2,\"config\":{\"layout\":\"float\"},"
                        "\"displays\":[{\"match\":{\"name\":\"Panel A\"},\"settings\":{\"layout\":\"bsp\"}}]}",
        .path = "/tmp/swapped-display-names.jsonc"
    };
    struct declarative_reload_saved_state saved;
    bool setup = declarative_reload_test_setup(&fixture, &saved);
    TEST_CHECK(setup, true);
    if (!setup) { declarative_reload_test_teardown(&fixture, &saved); return false; }
    TEST_OVERRIDE(display_names, NULL);
    TEST_SAVE(display_names_revision);
    TEST_SAVE(display_names_pending);
    CFMutableDictionaryRef names = display_name_test_snapshot(1, CFSTR("display-a"), CFSTR("Panel A"));
    display_name_test_add(names, 2, CFSTR("display-b"), CFSTR("Panel B"));
    TEST_CHECK(display_names_replace(names, display_names_revision), true);
    fixture.topology_ops.copy_display_name_if_current = declarative_topology_system_display_name;
    declarative_reload_set_inventory(&fixture, 2);
    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    TEST_CHECK(declarative_reconcile_run(&ops), true);
    struct view *view = table_find(&g_space_manager.view, &(uint64_t) { 11 });
    struct window_node *root = view->root;
    struct bucket **managed = g_window_manager.managed_window.buckets;
    TEST_CHECK(view->layout, VIEW_BSP);

    display_identity_test_public_screen *a = [display_identity_test_public_screen new];
    display_identity_test_public_screen *b = [display_identity_test_public_screen new];
    a.localizedName = @"Panel A";
    b.localizedName = @"Panel B";
    a.modernDisplayID = 1;
    b.modernDisplayID = 2;
    NSArray *screens = @[a, b];
    for (int i = 0; i < 2; ++i) {
        fixture.topology.active_displays[i][0] = 2;
        fixture.topology.active_displays[i][1] = 1;
        fixture.topology.active_did[i] = 2;
    }
    fixture.topology_ops.display_id = declarative_topology_test_swapped_id;
    bool complete = false;
    uint64_t revision = display_names_invalidate();
    // Neither a partial update nor an unrelated AppKit notification proves
    // that the names in these rows belong to the new CG occupants.
    TEST_CHECK(display_names_sample(revision, &complete, @[a], 2, declarative_topology_test_swapped_uuid), false);
    TEST_CHECK(display_names_sample(revision, &complete, screens, 2, declarative_topology_test_swapped_uuid), false);
    uint64_t stale = revision;
    display_handler(1, kCGDisplayBeginConfigurationFlag, NULL);
    TEST_CHECK(display_names_revision != stale, true);
    revision = display_names_revision;
    TEST_CHECK(display_names_sample(revision, &complete, screens, 2, declarative_topology_test_swapped_uuid), false);
    TEST_CHECK(complete, false);
    TEST_CHECK(declarative_reconcile_run(&ops), false);
    TEST_CHECK(view->root, root);
    TEST_CHECK(g_window_manager.managed_window.buckets, managed);
    TEST_CHECK(g_window_manager.managed_window.count, 2);

    a.modernDisplayID = 2;
    b.modernDisplayID = 1;
    revision = display_names_invalidate();
    TEST_CHECK(display_names_sample(stale, &complete, screens, 2, declarative_topology_test_swapped_uuid), false);
    // CG can advance again before the swapped AppKit rows were ever published.
    // It can even return to the original UUIDs before AppKit catches up.
    TEST_CHECK(display_names_sample(revision, &complete, screens, 2, declarative_topology_test_original_uuid), false);
    TEST_CHECK(complete, false);
    revision = display_names_invalidate();
    // A changed name on DID 1 does not identify the previously unseen C.
    TEST_CHECK(display_names_sample(revision, &complete, screens, 2, declarative_topology_test_replacement_uuid), false);
    CFStringRef replacement_name = NULL;
    TEST_CHECK(display_copy_localized_name_if_current(1, CFSTR("display-c"), &replacement_name), false);
    if (replacement_name) CFRelease(replacement_name);
    TEST_CHECK(declarative_reconcile_run(&ops), false);
    TEST_CHECK(view->root, root);
    TEST_CHECK(g_window_manager.managed_window.buckets, managed);
    revision = display_names_invalidate();
    TEST_CHECK(display_names_sample(revision, &complete, screens, 2, declarative_topology_test_swapped_uuid), true);
    TEST_CHECK(complete, true);
    TEST_CHECK(declarative_reconcile_run(&ops), true);
    TEST_CHECK(view->root, root);
    TEST_CHECK(view->layout, VIEW_BSP);
    TEST_CHECK(g_window_manager.managed_window.count, 2);
    [a release];
    [b release];
    if (display_names) CFRelease(display_names);
    declarative_reload_test_teardown(&fixture, &saved);
})

static uint32_t declarative_topology_test_renumber_a(CFStringRef uuid, void *context)
{
    return CFEqual(uuid, CFSTR("display-a")) ? 3 : 2;
}

TEST_FUNC(declarative_reconcile_pending_display_name_preserves_bsp_tree_and_managed_map,
{
    struct declarative_reload_fixture fixture = {
        .initial_json = "{\"version\":2,\"config\":{\"layout\":\"float\"},"
                        "\"displays\":[{\"match\":{\"name\":\"Panel A\"},\"settings\":{\"layout\":\"bsp\"}}]}",
        .path = "/tmp/pending-display-name.jsonc"
    };
    struct declarative_reload_saved_state saved;
    bool setup = declarative_reload_test_setup(&fixture, &saved);
    TEST_CHECK(setup, true);
    if (!setup) { declarative_reload_test_teardown(&fixture, &saved); return false; }
    TEST_OVERRIDE(display_names, NULL);
    TEST_SAVE(display_names_revision);
    TEST_SAVE(display_names_pending);
    uint64_t revision = display_names_revision;
    CFMutableDictionaryRef initial_names = display_name_test_snapshot(1, CFSTR("display-a"), CFSTR("Panel A"));
    display_name_test_add(initial_names, 2, CFSTR("display-b"), NULL);
    TEST_CHECK(display_names_replace(initial_names, revision), true);
    fixture.topology_ops.copy_display_name_if_current = declarative_topology_system_display_name;
    declarative_reload_set_inventory(&fixture, 2);
    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    TEST_CHECK(declarative_reconcile_run(&ops), true);

    struct view *view = table_find(&g_space_manager.view, &(uint64_t) { 11 });
    struct window_node *root = view->root;
    struct bucket **managed_buckets = g_window_manager.managed_window.buckets;
    TEST_CHECK(view->layout, VIEW_BSP);
    TEST_CHECK(root->left && root->right, true);
    TEST_CHECK(g_window_manager.managed_window.count, 2);

    /* Keep the replacement snapshot off the cache across a worker turn. */
    display_names_invalidate();
    TEST_CHECK(declarative_reconcile_run(&ops), false);
    TEST_CHECK(view->layout, VIEW_BSP);
    TEST_CHECK(view->root, root);
    TEST_CHECK(g_window_manager.managed_window.buckets, managed_buckets);
    TEST_CHECK(g_window_manager.managed_window.count, 2);
    TEST_CHECK(table_find(&g_window_manager.managed_window, &fixture.wids[0]), view);
    TEST_CHECK(table_find(&g_window_manager.managed_window, &fixture.wids[1]), view);

    TEST_CHECK(display_names_replace(NULL, revision + 1), false);
    TEST_CHECK(declarative_reconcile_run(&ops), false);
    TEST_CHECK(view->root, root);
    TEST_CHECK(g_window_manager.managed_window.buckets, managed_buckets);

    /* CG has settled on the new DID, while AppKit still lists the old DID. */
    for (size_t i = 0; i < 2; ++i) {
        fixture.topology.active_displays[i][0] = 3;
        fixture.topology.active_did[i] = 3;
    }
    fixture.topology_ops.display_id = declarative_topology_test_renumber_a;
    CFMutableDictionaryRef late_names = display_name_test_snapshot(1, CFSTR("display-a"), CFSTR("Panel A"));
    display_name_test_add(late_names, 2, CFSTR("display-b"), NULL);
    TEST_CHECK(display_names_replace(late_names, revision + 1), true);
    TEST_CHECK(declarative_reconcile_run(&ops), false);
    TEST_CHECK(view->layout, VIEW_BSP);
    TEST_CHECK(view->root, root);
    TEST_CHECK(g_window_manager.managed_window.buckets, managed_buckets);
    TEST_CHECK(table_find(&g_window_manager.managed_window, &fixture.wids[1]), view);

    CFMutableDictionaryRef current_names = display_name_test_snapshot(3, CFSTR("display-a"), CFSTR("Panel A"));
    display_name_test_add(current_names, 2, CFSTR("display-b"), NULL);
    TEST_CHECK(display_names_replace(current_names, revision + 1), true);
    TEST_CHECK(declarative_reconcile_run(&ops), true);
    TEST_CHECK(view->layout, VIEW_BSP);
    TEST_CHECK(view->root, root);
    TEST_CHECK(g_window_manager.managed_window.count, 2);

    /* A sampled display really lacking a name must retain fallback semantics. */
    display_names_invalidate();
    CFMutableDictionaryRef absent_names = display_name_test_snapshot(3, CFSTR("display-a"), NULL);
    display_name_test_add(absent_names, 2, CFSTR("display-b"), NULL);
    TEST_CHECK(display_names_replace(absent_names, revision + 2), true);
    TEST_CHECK(declarative_reconcile_run(&ops), true);
    TEST_CHECK(view->layout, VIEW_FLOAT);
    TEST_CHECK(g_window_manager.managed_window.count, 0);
    if (display_names) CFRelease(display_names);
    declarative_reload_test_teardown(&fixture, &saved);
});

TEST_FUNC(declarative_reconcile_omits_floating_windows_from_published_management,
{
    static const char candidate_json[] = "{\"version\":1,\"config\":{\"layout\":\"bsp\"},\"rules\":[]}";
    struct declarative_reload_fixture fixture = {
        .json = candidate_json, .path = "/tmp/reconcile-floating-window.jsonc"
    };
    struct declarative_reload_saved_state saved;
    TEST_CHECK(declarative_reload_test_setup(&fixture, &saved), true);
    if (!g_event_loop.semaphore) return result;

    const uint32_t floating_wid = UINT32_C(0xfffffff0);
    const uint32_t managed_wid = UINT32_C(0xfffffff1);
    struct application application = {0};
    fixture.window_count = 2;
    fixture.wids[0] = floating_wid;
    fixture.windows[0] = (struct window) {
        .application = &application, .id = floating_wid, .is_root = true,
        .role = kAXWindowRole, .subrole = kAXStandardWindowSubrole,
        .flags = WINDOW_FLOAT | WINDOW_MOVABLE
    };
    fixture.wids[1] = managed_wid;
    fixture.windows[1] = (struct window) {
        .application = &application, .id = managed_wid, .is_root = true,
        .role = kAXWindowRole, .subrole = kAXDialogSubrole,
        .rule_flags = WINDOW_RULE_MANAGED
    };

    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    ops.is_eligible = declarative_reload_window_is_eligible;
    TEST_CHECK(declarative_reconcile_run(&ops), true);

    uint64_t sid = 11;
    struct view *view = table_find(&g_space_manager.view, &sid);
    TEST_CHECK(view != NULL, true);
    TEST_CHECK(view ? declarative_reload_find_wid(view->root, floating_wid) == NULL : false, true);
    TEST_CHECK(view ? declarative_reload_find_wid(view->root, managed_wid) != NULL : false, true);
    TEST_CHECK(table_find(&g_window_manager.managed_window, &fixture.wids[0]) == NULL, true);
    TEST_CHECK(table_find(&g_window_manager.managed_window, &fixture.wids[1]), view);
    TEST_CHECK(g_window_manager.managed_window.count, 1);

    declarative_reload_test_teardown(&fixture, &saved);
    TEST_CHECK(declarative_install_test_outstanding_allocations(), 0U);
});

TEST_FUNC(declarative_reload_omits_skylight_only_windows_until_discovery,
{
    static const char candidate_json[] =
        "{\"version\":1,\"config\":{\"window_gap\":17},\"rules\":[]}";
    struct declarative_reload_fixture fixture = {
        .json = candidate_json, .path = "/tmp/reload-untracked-window.jsonc",
        .wids = { 99 }, .windows = { { .id = 99 } }, .window_count = 1, .missing_wid = 99
    };
    struct declarative_reload_saved_state saved;
    TEST_CHECK(declarative_reload_test_setup(&fixture, &saved), true);
    if (!g_event_loop.semaphore) return result;

    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    TEST_CHECK(g_window_manager.managed_window.count, 0);

    declarative_reload_test_teardown(&fixture, &saved);
    TEST_CHECK(declarative_install_test_outstanding_allocations(), 0U);
});

TEST_FUNC(declarative_preferred_reload_defaults_and_failures_are_transactional,
{
    static const char configured_json[] =
        "{\"version\":1,\"config\":{\"auto_balance\":\"off\",\"native_edge_resize\":true,\"mouse_bsp_live_resize\":true},\"rules\":[]}";
    static const char invalid_json[] =
        "{\"version\":1,\"config\":{\"auto_balance\":\"off\",\"native_edge_resize\":true,\"mouse_bsp_live_resize\":\"on\"},\"rules\":[]}";
    static const char omitted_json[] = "{\"version\":1,\"rules\":[]}";
    struct declarative_reload_fixture fixture = {
        .json = configured_json, .path = "/tmp/native-edge-resize.jsonc"
    };
    struct declarative_reload_saved_state saved;
    TEST_CHECK(declarative_reload_test_setup(&fixture, &saved), true);
    if (!g_event_loop.semaphore) return result;

    TEST_CHECK(g_space_manager.auto_balance, SPLIT_AUTO);
    TEST_CHECK(g_mouse_state.native_edge_resize, false);
    TEST_CHECK(g_mouse_state.bsp_live_resize, false);
    g_mouse_state.native_resize.window_id = 999;
    g_mouse_state.native_resize.generation = 7;
    g_mouse_state.native_resize.claimed = true;
    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    TEST_CHECK(g_space_manager.auto_balance, SPLIT_NONE);
    TEST_CHECK(g_mouse_state.native_edge_resize, true);
    TEST_CHECK(g_mouse_state.bsp_live_resize, true);
    TEST_CHECK(g_mouse_state.native_resize.window_id, 0U);
    TEST_CHECK(g_mouse_state.native_resize.generation != 7U, true);
    uint64_t generation = declarative_installed.generation;

    fixture.json = invalid_json;
    TEST_CHECK(declarative_reload_run(&ops, NULL), false);
    TEST_CHECK(g_space_manager.auto_balance, SPLIT_NONE);
    TEST_CHECK(g_mouse_state.native_edge_resize, true);
    TEST_CHECK(g_mouse_state.bsp_live_resize, true);
    TEST_CHECK(declarative_installed.generation, generation);

    fixture.json = omitted_json;
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    TEST_CHECK(g_space_manager.auto_balance, SPLIT_AUTO);
    TEST_CHECK(g_mouse_state.native_edge_resize, true);
    TEST_CHECK(g_mouse_state.bsp_live_resize, false);
    TEST_CHECK(declarative_installed.generation, generation + 1);

    declarative_reload_test_teardown(&fixture, &saved);
    TEST_CHECK(declarative_install_test_outstanding_allocations(), 0U);
});

TEST_FUNC(declarative_reload_stage_failure_matrix_preserves_installed_state,
{
    static const char candidate_json[] =
        "{\"version\":1,\"config\":{\"layout\":\"accordion_horizontal\",\"accordion_padding\":31,\"window_gap\":17},"
        "\"rules\":[{\"label\":\"native-once\",\"one_shot\":true,"
        "\"match\":{\"app\":{\"pattern\":\"^App$\"}},\"effects\":{\"manage\":true}}]}";
    struct declarative_reload_fixture fixture = {
        .json = candidate_json, .path = "/tmp/reload-next.jsonc"
    };
    struct declarative_reload_saved_state saved;
    TEST_CHECK(declarative_reload_test_setup(&fixture, &saved), true);
    if (!g_event_loop.semaphore) return result;

    declarative_reload_add_runtime_rule("runtime-a");
    declarative_reload_add_runtime_rule("runtime-b");
    declarative_reload_set_ownership();
    uint64_t generation = declarative_installed.generation;
    struct declarative_config_model *model = declarative_installed.model;
    char *path = declarative_installed.path;
    struct rule *rules = g_window_manager.rules;
    struct bucket **managed_buckets = g_window_manager.managed_window.buckets;
    size_t ledger = declarative_install_test_outstanding_allocations();
    size_t topology_ledger = declarative_topology_test_outstanding_allocations();
    size_t rules_ledger = declarative_rules_test_outstanding_allocations();
    size_t space_ledger = declarative_space_test_outstanding_allocations();
    uint64_t sid = 11;
    struct view *view = table_find(&g_space_manager.view, &sid);
    struct window_node *root = view ? view->root : NULL;
    size_t stages = 0;

    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    for (enum declarative_reload_test_stage stage = DECLARATIVE_RELOAD_TEST_STAGE_SELECT;
         stage < DECLARATIVE_RELOAD_TEST_STAGE_COUNT; ++stage) {
        declarative_reload_test_fail_stage(stage);
        char *diagnostic = NULL;
        size_t diagnostic_length = 0;
        FILE *response = stage == DECLARATIVE_RELOAD_TEST_STAGE_SELECT ? open_memstream(&diagnostic, &diagnostic_length) : NULL;
        TEST_CHECK(declarative_reload_run(&ops, response), false);
        if (response) {
            fclose(response);
            TEST_CHECK(diagnostic_length > 1, true);
            TEST_CHECK(diagnostic[0], FAILURE_MESSAGE[0]);
            TEST_CHECK(strstr(diagnostic + 1, "stage=runtime") != NULL, true);
            TEST_CHECK(strstr(diagnostic + 1, "configuration reload failed") == NULL, true);
            free(diagnostic);
        }
        TEST_CHECK(declarative_installed.generation, generation);
        TEST_CHECK(declarative_installed.model, model);
        TEST_CHECK(declarative_installed.path, path);
        TEST_CHECK(g_window_manager.rules, rules);
        TEST_CHECK(g_window_manager.managed_window.buckets, managed_buckets);
        TEST_CHECK(view ? view->root : NULL, root);
        TEST_CHECK(declarative_reload_ownership_present(), true);
        TEST_CHECK(declarative_install_test_outstanding_allocations(), ledger);
        ++stages;
    }

    declarative_reload_test_fail_stage(DECLARATIVE_RELOAD_TEST_STAGE_NONE);
    fixture.query_fail = true;
    TEST_CHECK(declarative_reload_run(&ops, NULL), false);
    TEST_CHECK(declarative_installed.generation, generation);
    TEST_CHECK(declarative_installed.model, model);
    TEST_CHECK(g_window_manager.rules, rules);
    TEST_CHECK(view ? view->root : NULL, root);
    TEST_CHECK(declarative_reload_ownership_present(), true);
    TEST_CHECK(declarative_install_test_outstanding_allocations(), ledger);
    fixture.query_fail = false;

    static const char collision_json[] =
        "{\"version\":1,\"rules\":[{\"label\":\"runtime-a\","
        "\"match\":{\"app\":{\"pattern\":\"^Collision$\"}}}]}";
    fixture.json = collision_json;
    fixture.topology.observation = 0;
    fixture.topology.query_count = 0;
    TEST_CHECK(declarative_reload_run(&ops, NULL), false);
    fixture.json = candidate_json;
    TEST_CHECK(declarative_installed.generation, generation);
    TEST_CHECK(declarative_installed.model, model);
    TEST_CHECK(g_window_manager.rules, rules);
    TEST_CHECK(declarative_reload_ownership_present(), true);

    fixture.topology.observation = 0;
    fixture.topology.query_count = 0;
    fixture.topology.fail_copy_query = 1;
    TEST_CHECK(declarative_reload_run(&ops, NULL), false);
    fixture.topology.fail_copy_query = 0;
    TEST_CHECK(declarative_installed.generation, generation);
    TEST_CHECK(declarative_installed.model, model);
    TEST_CHECK(g_window_manager.rules, rules);
    TEST_CHECK(declarative_reload_ownership_present(), true);

    size_t allocator_failures = 0;
    fixture.topology.observation = 0;
    fixture.topology.query_count = 0;
    declarative_topology_test_fail_allocation_at(1);
    TEST_CHECK(declarative_reload_run(&ops, NULL), false);
    declarative_topology_test_reset_allocator();
    TEST_CHECK(declarative_installed.generation, generation);
    TEST_CHECK(declarative_installed.model, model);
    TEST_CHECK(g_window_manager.rules, rules);
    TEST_CHECK(declarative_reload_ownership_present(), true);
    ++allocator_failures;

    fixture.topology.observation = 0;
    fixture.topology.query_count = 0;
    declarative_rules_test_fail_allocation_at(1);
    TEST_CHECK(declarative_reload_run(&ops, NULL), false);
    declarative_rules_test_reset_allocator();
    TEST_CHECK(declarative_installed.generation, generation);
    TEST_CHECK(g_window_manager.rules, rules);
    TEST_CHECK(declarative_reload_ownership_present(), true);
    ++allocator_failures;

    fixture.topology.observation = 0;
    fixture.topology.query_count = 0;
    declarative_install_test_fail_allocation_at(1);
    TEST_CHECK(declarative_reload_run(&ops, NULL), false);
    declarative_install_test_fail_allocation_at(0);
    TEST_CHECK(declarative_installed.generation, generation);
    TEST_CHECK(g_window_manager.rules, rules);
    TEST_CHECK(declarative_reload_ownership_present(), true);
    ++allocator_failures;

    fixture.topology.observation = 0;
    fixture.topology.query_count = 0;
    declarative_space_test_fail_allocation_at(1);
    TEST_CHECK(declarative_reload_run(&ops, NULL), false);
    declarative_space_test_fail_allocation_at(0);
    TEST_CHECK(declarative_installed.generation, generation);
    TEST_CHECK(g_window_manager.rules, rules);
    TEST_CHECK(declarative_reload_ownership_present(), true);
    ++allocator_failures;

    fixture.topology.observation = 0;
    fixture.topology.query_count = 0;
    declarative_space_test_set_admission(9001, false);
    TEST_CHECK(declarative_reload_run(&ops, NULL), false);
    declarative_space_test_set_admission(9002, true);
    TEST_CHECK(declarative_installed.generation, generation);
    TEST_CHECK(declarative_installed.model, model);
    TEST_CHECK(g_window_manager.rules, rules);
    TEST_CHECK(declarative_reload_ownership_present(), true);

    TEST_CHECK(declarative_install_test_outstanding_allocations(), ledger);
    TEST_CHECK(declarative_topology_test_outstanding_allocations(), topology_ledger);
    TEST_CHECK(declarative_rules_test_outstanding_allocations(), rules_ledger);
    TEST_CHECK(declarative_space_test_outstanding_allocations(), space_ledger);
    printf("                   phase5 reload failure stages=%zu topology_query_failures=1 inventory_failures=1 label_collisions=1 allocator_failures=%zu commit_guard_failures=1\n",
           stages, allocator_failures);
    TEST_CHECK(stages, (size_t) DECLARATIVE_RELOAD_TEST_STAGE_COUNT - 1);
    TEST_CHECK(allocator_failures, 4U);
    TEST_CHECK(fixture.highlight_refresh_calls, 0U);
    TEST_CHECK(fixture.refresh_calls, 0U);
    declarative_reload_test_teardown(&fixture, &saved);
    TEST_CHECK(declarative_install_test_outstanding_allocations(), 0U);
});

static bool reload_preview_worker(void *context)
{
    char wire[] = "--preview-reload\0";
    handle_domain_config(context, message_test_token("config"), wire);
    return true;
}

TEST_FUNC(declarative_reload_preview_is_read_only,
{
    struct declarative_reload_fixture fixture = {
        .json = "{\"version\":1,\"config\":{\"window_gap\":37}}", .path = "/tmp/reload-preview.jsonc"
    };
    struct declarative_reload_saved_state saved;
    if (!declarative_reload_test_setup(&fixture, &saved)) return false;
    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    declarative_reload_test_set_message_ops(&ops);
    uint64_t generation = declarative_installed.generation, sid = 11;
    struct view *view = table_find(&g_space_manager.view, &sid);
    struct window_node *root = view->root;
    int gap = view->window_gap;
    FILE *response = tmpfile();
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, reload_preview_worker, response), true);
    rewind(response);
    char out[8192] = {0};
    fread(out, 1, sizeof(out)-1, response);
    fclose(response);
    TEST_CHECK(strstr(out, "\"window_gap\":37") != NULL, true);
    TEST_CHECK(strstr(out, "\"changed\":[") != NULL, true);
    TEST_CHECK(strstr(out, "\"unmatched_displays\":[]") != NULL, true);
    TEST_CHECK(declarative_installed.generation, generation);
    TEST_CHECK(view->window_gap, gap);
    TEST_CHECK(view->root, root);
    declarative_reload_test_set_message_ops(NULL);
    declarative_reload_test_teardown(&fixture, &saved);
});

TEST_FUNC(declarative_reload_success_is_synchronous_atomic_and_rearms_rules,
{
    static const char candidate_json[] =
        "{\"version\":1,\"config\":{\"layout\":\"accordion_horizontal\",\"accordion_padding\":31,\"window_gap\":17,\"inactive_window_dim\":0.25,\"inactive_window_opacity\":0.75,\"active_window_highlight\":true,\"active_window_highlight_color\":4278255360,\"active_window_highlight_radius\":12,\"active_window_highlight_width\":5,\"insert_feedback_radius\":15,\"insert_feedback_width\":4},"
        "\"rules\":[{\"label\":\"native-once\",\"one_shot\":true,"
        "\"match\":{\"app\":{\"pattern\":\"^App$\"}},\"effects\":{\"manage\":true}}]}";
    struct declarative_reload_fixture fixture = {
        .json = candidate_json, .path = "/tmp/reload-next.jsonc", .postcommit_fail = true
    };
    struct declarative_reload_saved_state saved;
    TEST_CHECK(declarative_reload_test_setup(&fixture, &saved), true);
    if (!g_event_loop.semaphore) return result;

    declarative_reload_add_runtime_rule("runtime-a");
    declarative_reload_add_runtime_rule("runtime-b");
    TEST_CHECK(declarative_apply_runtime_setting(DECLARATIVE_CONFIG_WINDOW_PLACEMENT,
                                                 &(struct declarative_value) { .present = true, .enumeration = CHILD_FIRST }, 0),
               DECLARATIVE_APPLY_OK);
    TEST_CHECK(declarative_apply_runtime_setting(DECLARATIVE_CONFIG_WINDOW_INSERT_POINT,
                                                 &(struct declarative_value) { .present = true, .enumeration = INSERT_LAST }, 0),
               DECLARATIVE_APPLY_OK);
    TEST_CHECK(declarative_apply_runtime_setting(DECLARATIVE_CONFIG_SPLIT_RATIO,
                                                 &(struct declarative_value) { .present = true, .real = 0.73f }, 0),
               DECLARATIVE_APPLY_OK);
    TEST_CHECK(declarative_apply_runtime_setting(DECLARATIVE_CONFIG_WINDOW_ZOOM_PERSIST,
                                                 &(struct declarative_value) { .present = true, .boolean = false }, 0),
               DECLARATIVE_APPLY_OK);
    rule_set_flag(&g_window_manager.rules[0], RULE_ONE_SHOT_REMOVE);
    rule_cleanup_one_shots();
    TEST_CHECK(rule_native_prefix_length(), 0U);
    TEST_CHECK(buf_len(g_window_manager.rules), 2);
    declarative_reload_set_ownership();

    uint64_t old_generation = declarative_installed.generation;
    struct declarative_config_model *old_model = declarative_installed.model;
    char *old_path = declarative_installed.path;
    struct rule_fold_context *old_context = declarative_installed.fold_context;
    struct rule *old_rules = g_window_manager.rules;
    uint64_t sid = 11;
    struct view *old_view = table_find(&g_space_manager.view, &sid);
    struct window_node *old_root = old_view ? old_view->root : NULL;

    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    declarative_reload_test_set_message_ops(&ops);
    FILE *response = tmpfile();
    TEST_CHECK(response != NULL, true);
    struct declarative_reload_worker_context reload = { .response = response, .ops = &ops };
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_test_message_worker, &reload), true);
    declarative_reload_test_set_message_ops(NULL);

    char output[128] = {0};
    if (response) {
        rewind(response);
        fread(output, 1, sizeof(output) - 1, response);
        fclose(response);
    }
    TEST_CHECK(strcmp(output, "configuration reloaded\n"), 0);
    TEST_CHECK(fixture.probe_calls, 1U);
    TEST_CHECK(fixture.probe_committed, true);
    TEST_CHECK(fixture.highlight_refresh_calls, 1U);
    TEST_CHECK(fixture.refresh_calls, 1U);
    TEST_CHECK(g_window_manager.enable_active_window_highlight, true);
    TEST_CHECK(g_window_manager.active_window_highlight_color.p, 0xff00ff00U);
    TEST_CHECK(g_window_manager.active_window_highlight_radius, 12.0f);
    TEST_CHECK(g_window_manager.active_window_highlight_width, 5.0f);
    TEST_CHECK(g_window_manager.inactive_window_dim, 0.25f);
    TEST_CHECK(g_window_manager.inactive_window_opacity, 0.75f);
    TEST_CHECK(g_window_manager.insert_feedback_radius, 15.0f);
    TEST_CHECK(g_window_manager.insert_feedback_width, 4.0f);
    TEST_CHECK(declarative_installed.generation, old_generation + 1);
    TEST_CHECK(declarative_installed.model != old_model, true);
    TEST_CHECK(declarative_installed.path != old_path, true);
    TEST_CHECK(strcmp(declarative_installed.path, "/tmp/reload-next.jsonc"), 0);
    TEST_CHECK(declarative_installed.fold_context != old_context, true);
    TEST_CHECK(g_window_manager.rules != old_rules, true);
    TEST_CHECK(rule_native_prefix_length(), 1U);
    TEST_CHECK(buf_len(g_window_manager.rules), 3);
    TEST_CHECK(strcmp(g_window_manager.rules[0].label, "native-once"), 0);
    TEST_CHECK(strcmp(g_window_manager.rules[1].label, "runtime-a"), 0);
    TEST_CHECK(strcmp(g_window_manager.rules[2].label, "runtime-b"), 0);
    TEST_CHECK(rule_check_flag(&g_window_manager.rules[0], RULE_ONE_SHOT), true);
    TEST_CHECK(rule_native_label_is_protected("native-once"), true);
    TEST_CHECK(declarative_reload_ownership_present(), false);
    TEST_CHECK(g_declarative_runtime_state.global[DECLARATIVE_CONFIG_WINDOW_FOCUS_FALLBACK].present, false);
    TEST_CHECK(g_window_manager.window_focus_fallback, WINDOW_FOCUS_FALLBACK_OFF);
    TEST_CHECK(g_space_manager.window_placement, CHILD_SECOND);
    TEST_CHECK(g_space_manager.window_insertion_point, INSERT_FOCUSED);
    TEST_CHECK(g_space_manager.split_ratio, 0.5f);
    TEST_CHECK(g_space_manager.window_zoom_persist, true);
    TEST_CHECK(fixture.postcommit_calls > 0, true);
    TEST_CHECK(fixture.postcommit_failures, fixture.postcommit_calls);
    struct view *new_view = table_find(&g_space_manager.view, &sid);
    TEST_CHECK(new_view != NULL, true);
    TEST_CHECK(new_view ? new_view->layout : VIEW_FLOAT, VIEW_ACCORDION_HORIZONTAL);
    TEST_CHECK(new_view ? new_view->accordion_padding : 0, 31);
    TEST_CHECK(new_view ? new_view->root != old_root : false, true);

    struct rule_effects effects = {0};
    TEST_CHECK(rule_combine_rule_effects(&g_window_manager.rules[0], &effects, NULL), RULE_FOLD_OK);
    TEST_CHECK(effects.manage, RULE_PROP_ON);
    TEST_CHECK(fixture.observed_installed_path_present, true);
    TEST_CHECK(strcmp(fixture.observed_installed_path, "/tmp/reload-initial.jsonc"), 0);

    declarative_reload_set_ownership();
    uint64_t fixed_generation = declarative_installed.generation;
    struct rule_fold_context *fixed_context = declarative_installed.fold_context;
    struct declarative_config_model *fixed_model = declarative_installed.model;
    char *fixed_path = declarative_installed.path;
    TEST_CHECK(declarative_reconcile_run(&ops), true);
    TEST_CHECK(declarative_reload_ownership_present(), true);
    TEST_CHECK(g_window_manager.window_focus_fallback, WINDOW_FOCUS_FALLBACK_RECENT);
    TEST_CHECK(declarative_installed.generation, fixed_generation);
    TEST_CHECK(declarative_installed.fold_context != fixed_context, true);
    TEST_CHECK(declarative_installed.model, fixed_model);
    TEST_CHECK(declarative_installed.path, fixed_path);
    TEST_CHECK(rule_native_generation(), fixed_generation);
    TEST_CHECK(strcmp(g_window_manager.rules[1].label, "runtime-a"), 0);
    TEST_CHECK(strcmp(g_window_manager.rules[2].label, "runtime-b"), 0);

    static const char exit_accordion_json[] =
        "{\"version\":1,\"config\":{\"layout\":\"bsp\"},\"rules\":[]}";
    fixture.json = exit_accordion_json;
    fixture.topology.observation = 0;
    fixture.topology.query_count = 0;
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    new_view = table_find(&g_space_manager.view, &sid);
    TEST_CHECK(new_view ? new_view->layout : VIEW_FLOAT, VIEW_BSP);
    TEST_CHECK(new_view ? new_view->accordion_padding : 0, 30);

    static const char native_focus_json[] =
        "{\"version\":1,\"config\":{\"window_focus_fallback\":\"recent\"}}";
    TEST_CHECK(declarative_apply_runtime_setting(DECLARATIVE_CONFIG_WINDOW_FOCUS_FALLBACK,
                                                 &(struct declarative_value) { .present = true, .enumeration = WINDOW_FOCUS_FALLBACK_OFF }, 0),
               DECLARATIVE_APPLY_OK);
    TEST_CHECK(g_window_manager.window_focus_fallback, WINDOW_FOCUS_FALLBACK_OFF);
    TEST_CHECK(g_declarative_runtime_state.global[DECLARATIVE_CONFIG_WINDOW_FOCUS_FALLBACK].present, true);
    fixture.json = native_focus_json;
    fixture.topology.observation = 0;
    fixture.topology.query_count = 0;
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    TEST_CHECK(g_window_manager.window_focus_fallback, WINDOW_FOCUS_FALLBACK_RECENT);
    TEST_CHECK(g_declarative_runtime_state.global[DECLARATIVE_CONFIG_WINDOW_FOCUS_FALLBACK].present, false);

    declarative_reload_test_teardown(&fixture, &saved);
    TEST_CHECK(declarative_install_test_outstanding_allocations(), 0U);
});

static size_t declarative_reload_match_calls_before_publish;
static bool declarative_reload_mutate_refresh_cursor;

static bool declarative_reload_drain_bootstrap_correction(void *context)
{
    (void) context;
    (void) managed_window_correction_consume(&g_event_loop);
    return true;
}
static void declarative_reload_refresh_prepublication_hook(void)
{
    declarative_reload_match_calls_before_publish = rule_test_reservation_match_calls();
    if (declarative_reload_mutate_refresh_cursor) ++g_window_manager.application_refresh_cursor;
}

TEST_FUNC(declarative_reload_reserves_fresh_native_one_shots_for_pending_refreshes,
{
    static const char json[] =
        "{\"version\":1,\"rules\":["
        "{\"label\":\"alpha-once\",\"one_shot\":true,\"match\":{\"app\":{\"pattern\":\"^Alpha$\"}}},"
        "{\"label\":\"beta-once\",\"one_shot\":true,\"match\":{\"app\":{\"pattern\":\"^Beta$\"}}}]}";
    struct declarative_reload_fixture fixture = { .json = json, .path = "/tmp/reload-refresh-rules.jsonc" };
    struct declarative_reload_saved_state saved;
    TEST_CHECK(declarative_reload_test_setup(&fixture, &saved), true);
    if (!g_event_loop.semaphore) return result;
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_drain_bootstrap_correction, NULL), true);

    struct application alpha = { .pid = 501, .name = "Alpha", .launch_refresh = true };
    struct application beta = { .pid = 502, .name = "Beta", .launch_refresh = true };
    struct application stale = { .pid = 503, .name = "Alpha", .launch_refresh = true };
    window_manager_add_application(&g_window_manager, &alpha);
    window_manager_add_application(&g_window_manager, &beta);
    buf_push(g_window_manager.applications_to_refresh, &alpha);
    buf_push(g_window_manager.applications_to_refresh, &alpha);
    buf_push(g_window_manager.applications_to_refresh, &stale);
    buf_push(g_window_manager.applications_to_refresh, &beta);

    g_window_manager.application_refresh_cursor = 1;
    struct rule runtime_once = {
        .label = strdup("runtime-refresh-once"),
        .flags = RULE_ONE_SHOT | RULE_APP_VALID,
        .one_shot_owner_pid = beta.pid,
        .one_shot_owner_psn_high = (uint32_t) beta.psn.highLongOfPSN,
        .one_shot_owner_psn_low = (uint32_t) beta.psn.lowLongOfPSN
    };
    TEST_CHECK(regcomp(&runtime_once.app_regex, "^Beta$", REG_EXTENDED | REG_NOSUB), 0);
    TEST_CHECK(rule_add(&runtime_once), RULE_ADD_OK);
    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    struct rule *old_rules = g_window_manager.rules;
    size_t old_native_count = rule_native_prefix_length();
    uint64_t old_generation = declarative_installed.generation;
    uint64_t sid = 11;
    struct view *old_view = table_find(&g_space_manager.view, &sid);
    struct window_node *old_root = old_view ? old_view->root : NULL;
    declarative_reload_test_fail_stage(DECLARATIVE_RELOAD_TEST_STAGE_RULE_BUFFER);
    TEST_CHECK(declarative_reload_run(&ops, NULL), false);
    TEST_CHECK(g_window_manager.rules, old_rules);
    TEST_CHECK(rule_native_prefix_length(), old_native_count);
    declarative_reload_test_fail_stage(DECLARATIVE_RELOAD_TEST_STAGE_NONE);

    rule_test_fail_reservation_allocation_at(1);
    TEST_CHECK(declarative_reload_run(&ops, NULL), false);
    TEST_CHECK(declarative_installed.generation, old_generation);
    TEST_CHECK(g_window_manager.rules, old_rules);
    TEST_CHECK(old_view ? old_view->root : NULL, old_root);
    rule_test_fail_reservation_allocation_at(0);

    rule_test_set_reservation_match_result(REG_ESPACE);
    TEST_CHECK(declarative_reload_run(&ops, NULL), false);
    TEST_CHECK(rule_test_reservation_match_calls() > 0, true);
    TEST_CHECK(declarative_installed.generation, old_generation);
    TEST_CHECK(g_window_manager.rules, old_rules);
    TEST_CHECK(old_view ? old_view->root : NULL, old_root);
    rule_test_set_reservation_match_result(-1);

    declarative_reload_test_set_prepublication_hook(declarative_reload_refresh_prepublication_hook);
    declarative_reload_mutate_refresh_cursor = true;
    TEST_CHECK(declarative_reload_run(&ops, NULL), false);
    TEST_CHECK(declarative_installed.generation, old_generation);
    TEST_CHECK(g_window_manager.rules, old_rules);
    TEST_CHECK(old_view ? old_view->root : NULL, old_root);
    --g_window_manager.application_refresh_cursor;
    declarative_reload_mutate_refresh_cursor = false;

    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    TEST_CHECK(rule_test_reservation_match_calls(), declarative_reload_match_calls_before_publish);
    declarative_reload_test_set_prepublication_hook(NULL);
    TEST_CHECK(rule_native_prefix_length(), 2U);
    TEST_CHECK(g_window_manager.rules[0].one_shot_owner_pid, alpha.pid);
    TEST_CHECK(g_window_manager.rules[1].one_shot_owner_pid, beta.pid);
    TEST_CHECK(g_window_manager.rules[2].one_shot_owner_pid, beta.pid);
    TEST_CHECK(strcmp(g_window_manager.rules[2].label, "runtime-refresh-once"), 0);

    struct window alpha_window = { .id = 7001, .application = &alpha };
    window_manager_apply_rules_to_window(&g_space_manager, &g_window_manager, &alpha_window,
                                         "Alpha", "AXWindow", "AXStandardWindow", true, alpha.pid);
    TEST_CHECK(g_window_manager.rules[0].one_shot_window_id, alpha_window.id);
    rule_cleanup_consumed_one_shots(&alpha);
    TEST_CHECK(rule_native_prefix_length(), 1U);
    TEST_CHECK(g_window_manager.rules[0].one_shot_owner_pid, beta.pid);
    beta.launch_refresh = false;
    rule_finalize_one_shots(&beta);
    TEST_CHECK(g_window_manager.rules[0].one_shot_owner_pid, 0);
    struct application ordinary = { .pid = 504, .psn = { 4, 4 }, .name = "Alpha" };
    struct window nonmatch = { .id = 7002, .application = &ordinary };
    window_manager_apply_rules_to_window(&g_space_manager, &g_window_manager, &nonmatch,
                                         "Alpha", "AXWindow", "AXStandardWindow", true, 0);
    TEST_CHECK(g_window_manager.rules[0].one_shot_window_id, 0U);
    struct application later_beta = { .pid = 505, .psn = { 5, 5 }, .name = "Beta" };
    struct window matching = { .id = 7003, .application = &later_beta };
    window_manager_apply_rules_to_window(&g_space_manager, &g_window_manager, &matching,
                                         "Beta", "AXWindow", "AXStandardWindow", true, 0);
    TEST_CHECK(g_window_manager.rules[0].one_shot_window_id, matching.id);
    rule_cleanup_one_shots();
    TEST_CHECK(rule_native_prefix_length(), 0U);
    TEST_CHECK(buf_len(g_window_manager.rules), 0);

    window_manager_remove_application(&g_window_manager, alpha.pid);
    window_manager_remove_application(&g_window_manager, beta.pid);
    buf_free(g_window_manager.applications_to_refresh);
    declarative_reload_test_teardown(&fixture, &saved);
    TEST_CHECK(declarative_install_test_outstanding_allocations(), 0U);
});

TEST_FUNC(declarative_reload_accepts_unavailable_native_targets_atomically,
{
    static const char candidate_json[] =
        "{\"version\":1,\"spaces\":[{\"match\":{\"index\":4},\"settings\":{\"layout\":\"float\"}}],"
        "\"rules\":["
        "{\"label\":\"future-four\",\"match\":{\"app\":{\"pattern\":\"^Future$\"}},"
        "\"effects\":{\"space\":{\"index\":4},\"follow\":true,\"manage\":true}},"
        "{\"label\":\"future-ten\",\"one_shot\":true,\"match\":{\"app\":{\"pattern\":\"^Once$\"}},"
        "\"effects\":{\"space\":{\"index\":10},\"manage\":true}}]}";
    struct declarative_reload_fixture fixture = {
        .json = candidate_json, .path = "/tmp/reload-unavailable-targets.jsonc"
    };
    struct declarative_reload_saved_state saved;
    TEST_CHECK(declarative_reload_test_setup(&fixture, &saved), true);
    if (!g_event_loop.semaphore) return result;

    declarative_reload_add_runtime_rule("runtime-suffix");
    uint64_t old_generation = declarative_installed.generation;
    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    TEST_CHECK(declarative_installed.generation, old_generation + 1);
    TEST_CHECK(rule_native_prefix_length(), 2U);
    TEST_CHECK(buf_len(g_window_manager.rules), 3);
    TEST_CHECK(strcmp(g_window_manager.rules[0].label, "future-four"), 0);
    TEST_CHECK(strcmp(g_window_manager.rules[1].label, "future-ten"), 0);
    TEST_CHECK(strcmp(g_window_manager.rules[2].label, "runtime-suffix"), 0);
    TEST_CHECK(g_window_manager.rules[0].target_unavailable, true);
    TEST_CHECK(g_window_manager.rules[1].target_unavailable, true);
    TEST_CHECK(rule_check_flag(&g_window_manager.rules[1], RULE_ONE_SHOT), true);

    struct application once = { .pid = 601, .psn = { 6, 1 }, .name = "Once" };
    TEST_CHECK(rule_reserve_one_shots(&once), true);
    TEST_CHECK(g_window_manager.rules[1].one_shot_owner_pid, once.pid);
    struct rule_effects once_effects = {0};
    TEST_CHECK(rule_combine_rule_effects(&g_window_manager.rules[1], &once_effects, NULL), RULE_FOLD_WARNING_NEWLY_REQUIRED);
    TEST_CHECK(once_effects.did, 0U);
    TEST_CHECK(once_effects.sid, 0ULL);
    TEST_CHECK(rule_effects_check_flag(&once_effects, RULE_FOLLOW_SPACE), false);
    TEST_CHECK(once_effects.manage, RULE_PROP_ON);
    free(once_effects.scratchpad);

    struct window once_window = { .id = 7100, .application = &once };
    window_manager_test_rule_window = &once_window;
    window_manager_apply_manage_rules_to_window(&g_space_manager, &g_window_manager, &once_window,
                                                "Once", "AXWindow", "AXStandardWindow", true, once.pid);
    window_manager_test_rule_window = NULL;
    TEST_CHECK(window_check_rule_flag(&once_window, WINDOW_RULE_MANAGED), true);
    TEST_CHECK(g_window_manager.rules[1].one_shot_window_id, once_window.id);
    rule_cleanup_consumed_one_shots(&once);
    TEST_CHECK(rule_native_prefix_length(), 1U);
    TEST_CHECK(buf_len(g_window_manager.rules), 2);
    TEST_CHECK(strcmp(g_window_manager.rules[1].label, "runtime-suffix"), 0);
    TEST_CHECK(rule_native_label_is_protected("future-ten"), true);

    struct rule_effects effects = {0};
    TEST_CHECK(rule_combine_rule_effects(&g_window_manager.rules[0], &effects, NULL), RULE_FOLD_WARNING_NEWLY_REQUIRED);
    TEST_CHECK(effects.sid, 0ULL);
    TEST_CHECK(rule_effects_check_flag(&effects, RULE_FOLLOW_SPACE), false);
    TEST_CHECK(effects.manage, RULE_PROP_ON);
    free(effects.scratchpad);

    uint64_t generation = declarative_installed.generation;
    uint64_t first[] = { 11, 12 };
    uint64_t second[] = { 21, 22 };
    for (int i = 0; i < 2; ++i) {
        CFRelease(fixture.topology.topology[i]);
        fixture.topology.topology[i] = declarative_topology_test_topology(CFSTR("display-a"), first, 2,
                                                                         CFSTR("display-b"), second, 2);
        fixture.topology.active_sid[i] = 11;
    }
    struct view_test_platform_ops view_ops = {
        .update_windows = declarative_reload_test_update_created_view,
        .copy_space_uuid = declarative_reload_test_copy_space_uuid,
        .space_is_user = declarative_reload_test_space_is_user
    };
    view_test_set_platform_ops(&view_ops);
    uint64_t future_sid = 22;
    TEST_CHECK(space_manager_find_view(&g_space_manager, future_sid) != NULL, true);
    view_test_set_platform_ops(NULL);
    fixture.topology.observation = 0;
    fixture.topology.query_count = 0;
    TEST_CHECK(declarative_reconcile_run(&ops), true);
    TEST_CHECK(declarative_installed.generation, generation);
    TEST_CHECK(g_window_manager.rules[0].target_unavailable, true);
    TEST_CHECK(g_window_manager.rules[0].effects.sid, 0ULL);
    struct view *future_view = table_find(&g_space_manager.view, &future_sid);
    TEST_CHECK(future_view != NULL, true);
    TEST_CHECK(future_view ? future_view->layout : VIEW_BSP, VIEW_FLOAT);

    fixture.topology.observation = 0;
    fixture.topology.query_count = 0;
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    TEST_CHECK(declarative_installed.generation, generation + 1);
    TEST_CHECK(g_window_manager.rules[0].target_unavailable, false);
    TEST_CHECK(g_window_manager.rules[0].effects.sid, future_sid);
    TEST_CHECK(strcmp(g_window_manager.rules[2].label, "runtime-suffix"), 0);

    declarative_reload_test_teardown(&fixture, &saved);
    TEST_CHECK(declarative_install_test_outstanding_allocations(), 0U);
});

TEST_FUNC(declarative_reconcile_refreshes_stale_rule_context_without_retargeting,
{
    static const char candidate_json[] =
        "{\"version\":1,\"rules\":[{\"label\":\"fixed-target\","
        "\"match\":{\"app\":{\"pattern\":\"^App$\"}},"
        "\"effects\":{\"display\":{\"index\":2},\"space\":{\"index\":1},"
        "\"follow\":true,\"manage\":true}}]}";
    struct declarative_reload_fixture fixture = {
        .json = candidate_json, .path = "/tmp/reconcile-rule-context.jsonc"
    };
    struct declarative_reload_saved_state saved;
    TEST_CHECK(declarative_reload_test_setup(&fixture, &saved), true);
    if (!g_event_loop.semaphore) return result;

    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    struct rule runtime = { .label = strdup("runtime-target") };
    runtime.effects.did = 2;
    TEST_CHECK(rule_add(&runtime), RULE_ADD_OK);

    uint64_t generation = declarative_installed.generation;
    struct rule *rules = g_window_manager.rules;
    struct rule *native = &rules[0];
    uint64_t fixed_sid = native->effects.sid;
    uint32_t fixed_did = native->effects.did;
    char fixed_space_uuid[64];
    snprintf(fixed_space_uuid, sizeof(fixed_space_uuid), "%s", native->space_uuid);
    int fixed_kind = native->expected_space_kind;
    struct rule_fold_context *context = declarative_installed.fold_context;
    uint64_t topology_fingerprint = declarative_installed.topology.fingerprint;

    /* A fold-context allocation failure cannot publish partial current topology. */
    uint64_t sid = 11;
    struct view *preserved_view = table_find(&g_space_manager.view, &sid);
    struct window_node *preserved_root = preserved_view ? preserved_view->root : NULL;
    declarative_rules_test_fail_allocation_at(1);
    fixture.topology.observation = 0;
    fixture.topology.query_count = 0;
    TEST_CHECK(declarative_reconcile_run(&ops), false);
    declarative_rules_test_reset_allocator();
    TEST_CHECK(declarative_installed.fold_context, context);
    TEST_CHECK(declarative_installed.topology.fingerprint, topology_fingerprint);
    TEST_CHECK(preserved_view ? preserved_view->root : NULL, preserved_root);

    /* Failures after complete topology/context preparation publish nothing. */
    declarative_space_test_fail_allocation_at(1);
    fixture.topology.observation = 0;
    fixture.topology.query_count = 0;
    TEST_CHECK(declarative_reconcile_run(&ops), false);
    declarative_space_test_fail_allocation_at(0);
    TEST_CHECK(declarative_installed.fold_context, context);
    TEST_CHECK(declarative_installed.topology.fingerprint, topology_fingerprint);
    TEST_CHECK(preserved_view ? preserved_view->root : NULL, preserved_root);

    declarative_space_test_set_admission(9101, false);
    fixture.topology.observation = 0;
    fixture.topology.query_count = 0;
    TEST_CHECK(declarative_reconcile_run(&ops), false);
    declarative_space_test_set_admission(9102, true);
    TEST_CHECK(declarative_installed.fold_context, context);
    TEST_CHECK(declarative_installed.topology.fingerprint, topology_fingerprint);
    TEST_CHECK(preserved_view ? preserved_view->root : NULL, preserved_root);

    /* Reusing the numeric SID with another identity makes only move/follow stale. */
    fixture.topology.replacement_uuid_sid = 11;
    fixture.topology.replacement_uuid = "space-reused";
    if (preserved_view && preserved_view->uuid) CFRelease(preserved_view->uuid);
    if (preserved_view) preserved_view->uuid = CFStringCreateWithCString(NULL, "space-reused", kCFStringEncodingUTF8);
    fixture.topology.observation = 0;
    fixture.topology.query_count = 0;
    TEST_CHECK(declarative_reconcile_run(&ops), true);
    TEST_CHECK(declarative_installed.generation, generation);
    TEST_CHECK(declarative_installed.fold_context != context, true);
    TEST_CHECK(g_window_manager.rules, rules);
    TEST_CHECK(native->effects.sid, fixed_sid);
    TEST_CHECK(native->effects.did, fixed_did);
    TEST_CHECK(strcmp(native->space_uuid, fixed_space_uuid), 0);
    TEST_CHECK(native->expected_space_kind, fixed_kind);

    struct rule_effects effects = {0};
    TEST_CHECK(rule_combine_rule_effects(native, &effects, NULL), RULE_FOLD_WARNING_NEWLY_REQUIRED);
    TEST_CHECK(effects.sid, 0ULL);
    TEST_CHECK(effects.did, 0U);
    TEST_CHECK(rule_effects_check_flag(&effects, RULE_FOLLOW_SPACE), false);
    TEST_CHECK(effects.manage, RULE_PROP_ON);
    TEST_CHECK(rule_acknowledge_stale_warning(native), true);
    struct rule_effects repeated = {0};
    TEST_CHECK(rule_combine_rule_effects(native, &repeated, NULL), RULE_FOLD_OK);
    TEST_CHECK(repeated.manage, RULE_PROP_ON);
    TEST_CHECK(repeated.sid, 0ULL);
    TEST_CHECK(repeated.did, 0U);

    struct rule_effects layered = {0};
    TEST_CHECK(rule_combine_rule_effects(native, &layered, NULL), RULE_FOLD_OK);
    TEST_CHECK(rule_combine_rule_effects(&rules[1], &layered, NULL), RULE_FOLD_OK);
    TEST_CHECK(layered.did, 2U);
    TEST_CHECK(layered.sid, 0ULL);
    TEST_CHECK(layered.manage, RULE_PROP_ON);

    /* A kind change is stale under the same generation and does not rearm the warning. */
    context = declarative_installed.fold_context;
    fixture.topology.replacement_uuid_sid = 0;
    fixture.topology.replacement_uuid = NULL;
    fixture.topology.replacement_kind_sid = 11;
    fixture.topology.replacement_kind = 4;
    if (preserved_view && preserved_view->uuid) CFRelease(preserved_view->uuid);
    if (preserved_view) preserved_view->uuid = CFStringCreateWithCString(NULL, "space-11", kCFStringEncodingUTF8);
    fixture.topology.observation = 0;
    fixture.topology.query_count = 0;
    TEST_CHECK(declarative_reconcile_run(&ops), true);
    TEST_CHECK(declarative_installed.generation, generation);
    TEST_CHECK(declarative_installed.fold_context != context, true);
    TEST_CHECK(g_window_manager.rules, rules);
    struct rule_effects kind_changed = {0};
    TEST_CHECK(rule_combine_rule_effects(native, &kind_changed, NULL), RULE_FOLD_OK);
    TEST_CHECK(kind_changed.sid, 0ULL);
    TEST_CHECK(kind_changed.did, 0U);
    TEST_CHECK(kind_changed.manage, RULE_PROP_ON);

    /* Removing the captured target also refreshes validation without changing the rule. */
    uint64_t first[] = { 12 };
    uint64_t second[] = { 21 };
    for (int i = 0; i < 2; ++i) {
        CFRelease(fixture.topology.topology[i]);
        fixture.topology.topology[i] = declarative_topology_test_topology(CFSTR("display-a"), first, 1,
                                                                         CFSTR("display-b"), second, 1);
        fixture.topology.active_sid[i] = 12;
    }
    fixture.topology.replacement_kind_sid = 0;
    fixture.topology.observation = 0;
    fixture.topology.query_count = 0;
    uint64_t removed_sid = 11;
    struct view *removed = table_find(&g_space_manager.view, &removed_sid);
    TEST_CHECK(removed != NULL, true);
    table_remove(&g_space_manager.view, &removed_sid);
    if (removed) { view_destroy(removed); legacy_allocation_free(removed); }
    g_space_manager.current_space_id = 12;
    context = declarative_installed.fold_context;
    TEST_CHECK(declarative_reconcile_run(&ops), true);
    TEST_CHECK(declarative_installed.generation, generation);
    TEST_CHECK(declarative_installed.fold_context != context, true);
    TEST_CHECK(g_window_manager.rules, rules);
    TEST_CHECK(native->effects.sid, fixed_sid);
    TEST_CHECK(strcmp(native->space_uuid, fixed_space_uuid), 0);
    struct rule_effects removed_effects = {0};
    TEST_CHECK(rule_combine_rule_effects(native, &removed_effects, NULL), RULE_FOLD_OK);
    TEST_CHECK(removed_effects.sid, 0ULL);
    TEST_CHECK(removed_effects.did, 0U);
    TEST_CHECK(removed_effects.manage, RULE_PROP_ON);

    declarative_reload_test_teardown(&fixture, &saved);
    TEST_CHECK(declarative_install_test_outstanding_allocations(), 0U);
});

TEST_FUNC(declarative_reconcile_uuidless_tuple_drift_stales_rules_without_space_transfer,
{
    static const char candidate_json[] =
        "{\"version\":1,\"rules\":[{\"label\":\"uuidless-target\","
        "\"match\":{\"app\":{\"pattern\":\"^App$\"}},"
        "\"effects\":{\"space\":{\"index\":1},\"follow\":true,\"manage\":true}}]}";
    struct declarative_reload_fixture fixture = {
        .json = candidate_json, .path = "/tmp/reconcile-uuidless-drift.jsonc"
    };
    fixture.topology.empty_uuid_sid = 11;
    struct declarative_reload_saved_state saved;
    TEST_CHECK(declarative_reload_test_setup(&fixture, &saved), true);
    if (!g_event_loop.semaphore) return result;

    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    uint64_t generation = declarative_installed.generation;
    struct rule *native = &g_window_manager.rules[0];
    TEST_CHECK(native->space_identity.has_uuid, false);
    TEST_CHECK(native->space_identity.sid, 11ULL);
    TEST_CHECK(native->space_identity.mission_control_ordinal, 0);

    uint64_t sid = 11;
    struct view *view = table_find(&g_space_manager.view, &sid);
    TEST_CHECK(view != NULL, true);
    struct window_node *root = view ? view->root : NULL;
    struct bucket **managed_buckets = g_window_manager.managed_window.buckets;
    int managed_count = g_window_manager.managed_window.count;
    struct declarative_runtime_cell ownership = {
        .present = true, .source = DECLARATIVE_SETTING_RUNTIME_SPACE,
        .value.integer = VIEW_STACK
    };
    if (view) view->runtime_ownership[DECLARATIVE_RUNTIME_SPACE_LAYOUT] = ownership;

    uint64_t reordered[] = { 12, 11 };
    uint64_t second[] = { 21 };
    for (int i = 0; i < 2; ++i) {
        CFRelease(fixture.topology.topology[i]);
        fixture.topology.topology[i] = declarative_topology_test_topology(
            CFSTR("display-a"), reordered, 2, CFSTR("display-b"), second, 1);
        fixture.topology.active_sid[i] = 12;
    }
    fixture.topology.observation = 0;
    fixture.topology.query_count = 0;
    struct rule_fold_context *context = declarative_installed.fold_context;
    uint64_t topology_fingerprint = declarative_installed.topology.fingerprint;

    declarative_rules_test_fail_allocation_at(1);
    TEST_CHECK(declarative_reconcile_run(&ops), false);
    declarative_rules_test_reset_allocator();
    TEST_CHECK(declarative_installed.fold_context, context);
    TEST_CHECK(declarative_installed.topology.fingerprint, topology_fingerprint);
    TEST_CHECK(view ? view->root : NULL, root);

    fixture.topology.observation = 0;
    fixture.topology.query_count = 0;
    TEST_CHECK(declarative_reconcile_run(&ops), false);
    TEST_CHECK(declarative_installed.generation, generation);
    TEST_CHECK(declarative_installed.fold_context != context, true);
    TEST_CHECK(declarative_installed.topology.fingerprint != topology_fingerprint, true);
    TEST_CHECK(view ? view->root : NULL, root);
    TEST_CHECK(g_window_manager.managed_window.buckets, managed_buckets);
    TEST_CHECK(g_window_manager.managed_window.count, managed_count);
    TEST_CHECK(view ? memcmp(&view->runtime_ownership[DECLARATIVE_RUNTIME_SPACE_LAYOUT],
                             &ownership, sizeof(ownership)) : -1, 0);
    TEST_CHECK(native->effects.sid, 11ULL);
    TEST_CHECK(native->space_identity.mission_control_ordinal, 0);

    struct rule_effects effects = {0};
    TEST_CHECK(rule_combine_rule_effects(native, &effects, NULL), RULE_FOLD_WARNING_NEWLY_REQUIRED);
    TEST_CHECK(effects.sid, 0ULL);
    TEST_CHECK(rule_effects_check_flag(&effects, RULE_FOLLOW_SPACE), false);
    TEST_CHECK(effects.manage, RULE_PROP_ON);

    uint64_t missing[] = { 12, 99 };
    for (int i = 0; i < 2; ++i) {
        CFRelease(fixture.topology.topology[i]);
        fixture.topology.topology[i] = declarative_topology_test_topology(
            CFSTR("display-a"), missing, 2, CFSTR("display-b"), second, 1);
        fixture.topology.active_sid[i] = 12;
    }
    fixture.topology.observation = 0;
    fixture.topology.query_count = 0;
    context = declarative_installed.fold_context;
    int view_count = g_space_manager.view.count;
    struct bucket **view_buckets = g_space_manager.view.buckets;
    uint64_t missing_sid = 99;
    TEST_CHECK(declarative_reconcile_run(&ops), false);
    TEST_CHECK(declarative_installed.fold_context, context);
    TEST_CHECK(g_space_manager.view.count, view_count);
    TEST_CHECK(g_space_manager.view.buckets, view_buckets);
    TEST_CHECK(table_find(&g_space_manager.view, &missing_sid) == NULL, true);
    TEST_CHECK(view ? view->root : NULL, root);
    TEST_CHECK(g_window_manager.managed_window.buckets, managed_buckets);
    TEST_CHECK(g_window_manager.managed_window.count, managed_count);
    TEST_CHECK(view ? memcmp(&view->runtime_ownership[DECLARATIVE_RUNTIME_SPACE_LAYOUT],
                             &ownership, sizeof(ownership)) : -1, 0);

    fixture.topology.observation = 0;
    fixture.topology.query_count = 0;
    context = declarative_installed.fold_context;
    generation = declarative_installed.generation;
    TEST_CHECK(declarative_reload_run(&ops, NULL), false);
    TEST_CHECK(declarative_installed.fold_context, context);
    TEST_CHECK(declarative_installed.generation, generation);
    TEST_CHECK(g_space_manager.view.count, view_count);
    TEST_CHECK(g_space_manager.view.buckets, view_buckets);
    TEST_CHECK(table_find(&g_space_manager.view, &missing_sid) == NULL, true);
    TEST_CHECK(view ? view->root : NULL, root);

    declarative_reload_test_teardown(&fixture, &saved);
    TEST_CHECK(declarative_install_test_outstanding_allocations(), 0U);
    TEST_CHECK(declarative_rules_test_outstanding_allocations(), 0U);
    TEST_CHECK(declarative_topology_test_outstanding_allocations(), 0U);
});

TEST_FUNC(declarative_reconcile_preserves_live_imperative_bsp_defaults_across_lifecycle_triggers,
{
    static const char candidate_json[] = "{\"version\":1,\"rules\":[]}";
    struct declarative_reload_fixture fixture = {
        .json = candidate_json, .path = "/tmp/reconcile-live-defaults.jsonc"
    };
    struct declarative_reload_saved_state saved;
    TEST_CHECK(declarative_reload_test_setup(&fixture, &saved), true);
    if (!g_event_loop.semaphore) return result;

    declarative_reload_set_inventory(&fixture, 3);
    TEST_CHECK(declarative_apply_runtime_setting(DECLARATIVE_CONFIG_WINDOW_PLACEMENT,
                                                 &(struct declarative_value) { .present = true, .enumeration = CHILD_FIRST }, 0),
               DECLARATIVE_APPLY_OK);
    TEST_CHECK(declarative_apply_runtime_setting(DECLARATIVE_CONFIG_WINDOW_INSERT_POINT,
                                                 &(struct declarative_value) { .present = true, .enumeration = INSERT_FOCUSED }, 0),
               DECLARATIVE_APPLY_OK);
    TEST_CHECK(declarative_apply_runtime_setting(DECLARATIVE_CONFIG_SPLIT_RATIO,
                                                 &(struct declarative_value) { .present = true, .real = 0.73f }, 0),
               DECLARATIVE_APPLY_OK);
    TEST_CHECK(declarative_apply_runtime_setting(DECLARATIVE_CONFIG_AUTO_BALANCE,
                                                 &(struct declarative_value) { .present = true, .u32 = SPLIT_NONE }, 0),
               DECLARATIVE_APPLY_OK);
    TEST_CHECK(declarative_apply_runtime_setting(DECLARATIVE_CONFIG_WINDOW_ZOOM_PERSIST,
                                                 &(struct declarative_value) { .present = true, .boolean = false }, 0),
               DECLARATIVE_APPLY_OK);
    g_window_manager.focused_window_id = 2;
    uint64_t sid = 11;
    g_space_manager.current_space_id = sid;
    struct view *view = table_find(&g_space_manager.view, &sid);
    TEST_CHECK(view != NULL, true);
    if (view) view_clear_flag(view, VIEW_ENABLE_GAP);

    struct declarative_space_defaults live = declarative_reconcile_view_defaults();
    TEST_CHECK(live.split_ratio, 0.73f);
    TEST_CHECK(live.window_placement, CHILD_FIRST);
    TEST_CHECK(live.window_insertion_point, INSERT_FOCUSED);
    TEST_CHECK(live.window_zoom_persist, false);
    TEST_CHECK(live.focused_window_id, 2U);
    TEST_CHECK(live.window_gap_enabled, false);

    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    /* Dock restart and system wake both converge through this same reserved event-turn operation. */
    TEST_CHECK(declarative_reconcile_run(&ops), true);
    view = table_find(&g_space_manager.view, &sid);
    struct window_node *focused = view ? declarative_reload_find_wid(view->root, 2) : NULL;
    TEST_CHECK(focused != NULL, true);
    TEST_CHECK(focused && focused->parent ? focused->parent->right : NULL, focused);
    TEST_CHECK(focused && focused->parent ? focused->parent->left->window_list[0] : 0U, 3U);
    TEST_CHECK(focused && focused->parent ? focused->parent->ratio : 0.0f, 0.73f);
    if (focused) focused->zoom = focused->parent;

    declarative_reload_set_inventory(&fixture, 4);
    TEST_CHECK(declarative_reconcile_run(&ops), true);
    view = table_find(&g_space_manager.view, &sid);
    focused = view ? declarative_reload_find_wid(view->root, 2) : NULL;
    TEST_CHECK(focused != NULL, true);
    TEST_CHECK(focused && focused->parent ? focused->parent->right : NULL, focused);
    TEST_CHECK(focused && focused->parent ? focused->parent->left->window_list[0] : 0U, 4U);
    TEST_CHECK(focused ? focused->zoom : NULL, NULL);
    TEST_CHECK(g_space_manager.window_placement, CHILD_FIRST);
    TEST_CHECK(g_space_manager.window_insertion_point, INSERT_FOCUSED);
    TEST_CHECK(g_space_manager.split_ratio, 0.73f);
    TEST_CHECK(g_space_manager.auto_balance, SPLIT_NONE);
    TEST_CHECK(g_space_manager.window_zoom_persist, false);

    declarative_reload_test_teardown(&fixture, &saved);
    TEST_CHECK(declarative_install_test_outstanding_allocations(), 0U);
})

TEST_FUNC(declarative_preserve_runtime_topology_uses_effective_external_bar,
{
    static const char json[] =
        "{\"version\":2,\"config\":{\"external_bar\":{\"mode\":\"all\","
        "\"top_padding\":3,\"bottom_padding\":4}},"
        "\"modes\":[{\"name\":\"work\",\"spaces\":[]}],\"rules\":[]}";
    struct declarative_reload_fixture fixture = { .json = json, .path = "/tmp/effective-bar.jsonc" };
    struct declarative_reload_saved_state saved;
    TEST_CHECK(declarative_reload_test_setup(&fixture, &saved), true);
    if (!g_event_loop.semaphore) return result;
    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    TEST_CHECK(fixture.captured_bounds_count, 1U);
    TEST_CHECK(fixture.captured_bounds[0].external_bar_mode, EXTERNAL_BAR_ALL);
    TEST_CHECK(fixture.captured_bounds[0].external_bar_top_padding, 3);
    TEST_CHECK(fixture.captured_bounds[0].external_bar_bottom_padding, 4);

    declarative_reload_test_set_message_ops(&ops);
    g_display_manager.mode = EXTERNAL_BAR_MAIN;
    g_display_manager.top_padding = 17;
    g_display_manager.bottom_padding = 19;
    g_declarative_runtime_state.global[DECLARATIVE_CONFIG_EXTERNAL_BAR] =
        (struct declarative_runtime_cell) {
            .present = true, .source = DECLARATIVE_SETTING_RUNTIME_GLOBAL,
            .value.external_bar = { .mode = EXTERNAL_BAR_MAIN,
                                    .top_padding = 17, .bottom_padding = 19 }
        };
    size_t preserve_start = 1;
    struct declarative_mode_worker_context activate = { .name = "work", .activate = true };
    TEST_CHECK(declarative_mode_run(&activate), true);
    TEST_CHECK(activate.result, true);
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
    struct declarative_mode_worker_context deactivate = { .activate = false };
    TEST_CHECK(declarative_mode_run(&deactivate), true);
    TEST_CHECK(deactivate.result, true);
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
    TEST_CHECK(fixture.captured_bounds_count > preserve_start, true);
    for (size_t i = preserve_start; i < fixture.captured_bounds_count; ++i) {
        TEST_CHECK(fixture.captured_bounds[i].external_bar_mode, EXTERNAL_BAR_MAIN);
        TEST_CHECK(fixture.captured_bounds[i].external_bar_top_padding, 17);
        TEST_CHECK(fixture.captured_bounds[i].external_bar_bottom_padding, 19);
    }
    TEST_CHECK(g_display_manager.mode, EXTERNAL_BAR_MAIN);
    TEST_CHECK(g_display_manager.top_padding, 17);
    TEST_CHECK(g_display_manager.bottom_padding, 19);
    TEST_CHECK(g_declarative_runtime_state.global[DECLARATIVE_CONFIG_EXTERNAL_BAR].present, true);

    declarative_reload_test_teardown(&fixture, &saved);
    TEST_CHECK(declarative_install_test_outstanding_allocations(), 0U);
});

static bool declarative_mode_layout_user_space(uint64_t sid) { return sid != 21; }
static bool declarative_mode_test_set_global_layout(void *manager, int layout)
{
    struct space_manager *sm = manager;
    sm->layout = layout;
    table_for (struct view *view, sm->view, {
        if (!view_check_flag(view, VIEW_LAYOUT) && declarative_mode_layout_user_space(view->sid)) view->layout = layout;
    })
    return true;
}

TEST_FUNC(declarative_modes_runtime_worker_transaction_and_topology_gate,
{
    static const char candidate_json[] =
        "{\"version\":2,\"config\":{\"layout\":\"bsp\",\"window_gap\":1},"
        "\"spaces\":[{\"match\":{\"index\":1},\"settings\":{\"window_gap\":2},"
        "\"scaffold\":[{\"pattern\":\"^Base$\"}]}],"
        "\"modes\":[{\"name\":\"home\",\"spaces\":[{\"match\":{\"index\":1},"
        "\"settings\":{\"window_gap\":3}}]},{\"name\":\"work\",\"spaces\":[{\"match\":{\"index\":1},"
        "\"settings\":{\"window_gap\":4},\"scaffold\":[]}]}],\"active_mode\":\"home\","
        "\"rules\":[{\"label\":\"mode-invariant\",\"one_shot\":true,"
        "\"match\":{\"app\":{\"pattern\":\"^Never$\"}},\"effects\":{\"manage\":true}}]}";
    struct declarative_reload_fixture fixture = {
        .json = candidate_json, .path = "/tmp/modes-runtime.jsonc"
    };
    struct declarative_reload_saved_state saved;
    TEST_CHECK(declarative_reload_test_setup(&fixture, &saved), true);
    if (!g_event_loop.semaphore) return result;
    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    TEST_CHECK(strcmp(declarative_installed_selected_mode(), "home"), 0);
    uint64_t sid = 11;
    struct view *view = table_find(&g_space_manager.view, &sid);
    TEST_CHECK(view != NULL, true);
    TEST_CHECK(view ? view->window_gap : 0, 3);
    TEST_CHECK(view && view->scaffold_fingerprint != 0, true);
    declarative_reload_test_set_message_ops(&ops);

    int inventory_count = g_window_manager.managed_window.count;
    struct declarative_runtime_operation_ops layout_ops = declarative_test_operation_ops;
    layout_ops.set_layout_for_all_spaces = declarative_mode_test_set_global_layout;
    declarative_runtime_set_operation_ops(&layout_ops);
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_mode_layout_message_worker, (void *) (intptr_t) VIEW_STACK), true);
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
    TEST_CHECK(view ? view->layout : VIEW_FLOAT, VIEW_STACK);
    TEST_CHECK(g_declarative_runtime_state.global[DECLARATIVE_CONFIG_LAYOUT].present, true);
    TEST_CHECK(g_declarative_runtime_state.global[DECLARATIVE_CONFIG_LAYOUT].value.integer, VIEW_STACK);
    TEST_CHECK(g_window_manager.managed_window.count, inventory_count);
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_mode_layout_message_worker, (void *) (intptr_t) VIEW_BSP), true);
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
    TEST_CHECK(view ? view->layout : VIEW_FLOAT, VIEW_BSP);
    TEST_CHECK(view ? view->scaffold_fingerprint != 0 : false, true);
    TEST_CHECK(g_declarative_runtime_state.global[DECLARATIVE_CONFIG_LAYOUT].present, true);
    TEST_CHECK(g_declarative_runtime_state.global[DECLARATIVE_CONFIG_LAYOUT].value.integer, VIEW_BSP);
    TEST_CHECK(g_window_manager.managed_window.count, inventory_count);

    struct rule *rules = g_window_manager.rules;
    uint64_t generation = rule_native_generation();
    size_t native_count = rule_native_prefix_length();
    if (view) view->runtime_ownership[DECLARATIVE_RUNTIME_SPACE_WINDOW_GAP] =
        (struct declarative_runtime_cell) { .present = true, .source = DECLARATIVE_SETTING_RUNTIME_SPACE,
                                            .value.integer = 77 };
    size_t topology_before = fixture.topology_calls;
    char mutable_name[] = "work";
    struct declarative_mode_worker_context mode = { .name = mutable_name, .activate = true };
    TEST_CHECK(declarative_mode_run(&mode), true);
    TEST_CHECK(mode.result, true);
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
    mutable_name[0] = 'X';
    TEST_CHECK(strcmp(mode.selected, "work"), 0);
    TEST_CHECK(strcmp(declarative_installed_selected_mode(), "work"), 0);
    TEST_CHECK(view ? view->window_gap : 0, 77);
    TEST_CHECK(view ? view->scaffold_fingerprint : 1, 0ULL);
    TEST_CHECK(g_window_manager.rules, rules);
    TEST_CHECK(rule_native_generation(), generation);
    TEST_CHECK(rule_native_prefix_length(), native_count);
    TEST_CHECK(fixture.topology_calls, topology_before + 4);

    struct window_node *root_before = view ? view->root : NULL;
    struct declarative_mode_worker_context invalid = { .name = "", .activate = true };
    TEST_CHECK(declarative_mode_run(&invalid), true);
    TEST_CHECK(invalid.result, false);
    TEST_CHECK(invalid.error.code, DECLARATIVE_MODES_ERROR_TERMINAL);
    TEST_CHECK(strcmp(declarative_installed_selected_mode(), "work"), 0);
    struct declarative_mode_worker_context unknown = { .name = "missing", .activate = true };
    TEST_CHECK(declarative_mode_run(&unknown), true);
    TEST_CHECK(unknown.result, false);
    TEST_CHECK(unknown.error.code, DECLARATIVE_MODES_ERROR_EXPLICIT_MODE_NOT_FOUND);
    TEST_CHECK(strcmp(unknown.error.detail.json_path, "$.selected_mode"), 0);
    TEST_CHECK(strcmp(declarative_installed_selected_mode(), "work"), 0);
    TEST_CHECK(view ? view->root : NULL, root_before);
    TEST_CHECK(g_window_manager.rules, rules);

    fixture.postcommit_fail = true;
    struct declarative_mode_worker_context committed = { .name = "home", .activate = true };
    TEST_CHECK(declarative_mode_run(&committed), true);
    TEST_CHECK(committed.result, true);
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
    fixture.postcommit_fail = false;
    TEST_CHECK(strcmp(declarative_installed_selected_mode(), "home"), 0);
    TEST_CHECK(fixture.postcommit_failures > 0, true);

    struct declarative_mode_worker_context deactivate = { .activate = false };
    TEST_CHECK(declarative_mode_run(&deactivate), true);
    TEST_CHECK(deactivate.result, true);
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
    TEST_CHECK(declarative_installed_selected_mode(), NULL);
    TEST_CHECK(view ? view->window_gap : 0, 77);
    TEST_CHECK(g_window_manager.rules, rules);
    TEST_CHECK(rule_native_generation(), generation);

    struct declarative_modes_error worker_error = {0};
    TEST_CHECK(declarative_mode_activate("work", &worker_error), false);
    TEST_CHECK(worker_error.code, DECLARATIVE_MODES_ERROR_UNAVAILABLE);
    TEST_CHECK(declarative_installed_selected_mode(), NULL);

    fixture.topology.replacement_uuid_sid = 11;
    fixture.topology.replacement_uuid = "changed-space-uuid";
    fixture.query_fail = true;
    root_before = view ? view->root : NULL;
    struct declarative_mode_worker_context stale = { .name = "work", .activate = true };
    TEST_CHECK(declarative_mode_run(&stale), true);
    TEST_CHECK(stale.result, false);
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
    TEST_CHECK(stale.error.code, DECLARATIVE_MODES_ERROR_RECONCILIATION_REQUIRED);
    TEST_CHECK(declarative_installed_selected_mode(), NULL);
    TEST_CHECK(view ? view->root : NULL, root_before);
    TEST_CHECK(g_window_manager.rules, rules);
    TEST_CHECK(rule_native_generation(), generation);
    TEST_CHECK(declarative_installed_selected_mode(), NULL);
    TEST_CHECK(view ? view->root : NULL, root_before);

    declarative_runtime_reset_operation_ops();
    declarative_reload_test_teardown(&fixture, &saved);
    TEST_CHECK(declarative_install_test_outstanding_allocations(), 0U);
})

TEST_FUNC(declarative_mode_messages_classify_typed_failures_without_spurious_reconcile,
{
    static const char json[] =
        "{\"version\":2,\"modes\":[{\"name\":\"work\",\"spaces\":[{\"match\":{\"index\":1},"
        "\"settings\":{\"window_gap\":9}}]}],\"rules\":[]}";
    struct declarative_reload_fixture fixture = { .json = json, .path = "/tmp/mode-faults.jsonc" };
    struct declarative_reload_saved_state saved;
    TEST_CHECK(declarative_reload_test_setup(&fixture, &saved), true);
    if (!g_event_loop.semaphore) return result;
    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    ops.capture_topology_result = declarative_mode_fault_capture_result;
    declarative_reload_test_set_message_ops(&ops);

    enum fault_kind { FAULT_TOPOLOGY_RESOURCE, FAULT_TOPOLOGY_TERMINAL,
                      FAULT_TOPOLOGY_SETTLING, FAULT_INVENTORY_RESOURCE,
                      FAULT_SPACE_RESOURCE, FAULT_SPACE_TERMINAL };
    struct fault_case { enum fault_kind kind; const char *activate; const char *deactivate; bool reconcile; } cases[] = {
        { FAULT_TOPOLOGY_RESOURCE,
          FAILURE_MESSAGE "could not activate mode because a runtime resource is unavailable; retry later.\n",
          FAILURE_MESSAGE "could not deactivate mode because a runtime resource is unavailable; retry later.\n", false },
        { FAULT_TOPOLOGY_TERMINAL,
          FAILURE_MESSAGE "could not activate mode because a terminal runtime invariant failed.\n",
          FAILURE_MESSAGE "could not deactivate mode because a terminal runtime invariant failed.\n", false },
        { FAULT_TOPOLOGY_SETTLING,
          FAILURE_MESSAGE "could not activate mode; retry after asynchronous reconciliation settles.\n",
          FAILURE_MESSAGE "could not deactivate mode; retry after asynchronous reconciliation settles.\n", true },
        { FAULT_INVENTORY_RESOURCE,
          FAILURE_MESSAGE "could not activate mode because a runtime resource is unavailable; retry later.\n",
          FAILURE_MESSAGE "could not deactivate mode because a runtime resource is unavailable; retry later.\n", false },
        { FAULT_SPACE_RESOURCE,
          FAILURE_MESSAGE "could not activate mode because a runtime resource is unavailable; retry later.\n",
          FAILURE_MESSAGE "could not deactivate mode because a runtime resource is unavailable; retry later.\n", false },
        { FAULT_SPACE_TERMINAL,
          FAILURE_MESSAGE "could not activate mode because a terminal runtime invariant failed.\n",
          FAILURE_MESSAGE "could not deactivate mode because a terminal runtime invariant failed.\n", false }
    };
    __auto_type saved_window_list = declarative_mode_space_window_list;
    for (size_t i = 0; i < array_count(cases); ++i) {
        for (int activate = 0; activate <= 1; ++activate) {
            declarative_mode_fault_topology_result = DECLARATIVE_TOPOLOGY_OK;
            declarative_topology_test_fail_allocation_at(0);
            declarative_space_test_fail_allocation_at(0);
            declarative_space_test_set_admission(0, true);
            ops.query_sid_result = NULL;
            declarative_mode_space_window_list = saved_window_list;
            if (cases[i].kind == FAULT_TOPOLOGY_RESOURCE) {
                declarative_mode_fault_topology_result = DECLARATIVE_TOPOLOGY_RESOURCE;
            } else if (cases[i].kind == FAULT_TOPOLOGY_TERMINAL) {
                declarative_mode_fault_topology_result = DECLARATIVE_TOPOLOGY_INVALID;
            } else if (cases[i].kind == FAULT_TOPOLOGY_SETTLING) {
                declarative_mode_fault_topology_result = DECLARATIVE_TOPOLOGY_SETTLING;
            } else if (cases[i].kind == FAULT_INVENTORY_RESOURCE) {
                ops.query_sid_result = declarative_mode_production_query_result;
                declarative_mode_space_window_list = declarative_mode_inventory_unavailable;
            } else if (cases[i].kind == FAULT_SPACE_RESOURCE) {
                declarative_space_test_fail_allocation_at(1);
            } else {
                declarative_space_test_set_admission(1, false);
            }
            struct declarative_mode_message_fault_context message = { .activate = activate };
            TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_mode_message_fault_worker, &message), true);
            TEST_CHECK(strcmp(message.output, activate ? cases[i].activate : cases[i].deactivate), 0);
            TEST_CHECK(message.reservation != 0, cases[i].reconcile);
            TEST_CHECK(declarative_installed_selected_mode(), NULL);
            free(message.output);
            TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
            TEST_CHECK(declarative_reload_test_reconcile_reservation(), 0U);
            declarative_mode_fault_topology_result = DECLARATIVE_TOPOLOGY_OK;
            declarative_space_test_fail_allocation_at(0);
            declarative_space_test_set_admission(0, true);
            ops.query_sid_result = NULL;
            declarative_mode_space_window_list = saved_window_list;
        }
    }
    declarative_mode_space_window_list = saved_window_list;
    declarative_reload_test_teardown(&fixture, &saved);
    TEST_CHECK(declarative_install_test_outstanding_allocations(), 0U);
    TEST_CHECK(declarative_space_test_outstanding_allocations(), 0U);
})

static bool declarative_mode_stale_topology_case(int scenario)
{
    static const char json[] =
        "{\"version\":2,\"modes\":[{\"name\":\"work\",\"spaces\":[{\"match\":{\"index\":1},"
        "\"settings\":{\"window_gap\":9}}]}],\"rules\":[]}";
    struct declarative_reload_fixture fixture = { .json = json, .path = "/tmp/mode-stale.jsonc" };
    struct declarative_reload_saved_state saved;
    bool ok = declarative_reload_test_setup(&fixture, &saved);
    if (!ok || !g_event_loop.semaphore) return false;
    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    ok = declarative_reload_run(&ops, NULL);
    uint64_t sid = 11;
    struct view *view = table_find(&g_space_manager.view, &sid);
    struct window_node *root = view ? view->root : NULL;
    struct rule *rules = g_window_manager.rules;
    uint64_t generation = rule_native_generation();
    if (scenario <= 2) {
        uint64_t reordered[] = { 12, 11 }, added[] = { 11, 12, 13 }, removed[] = { 11 };
        const uint64_t *first = scenario == 0 ? reordered : scenario == 1 ? added : removed;
        size_t first_count = scenario == 1 ? 3 : scenario == 0 ? 2 : 1;
        uint64_t second[] = { 21 };
        for (int i = 0; i < 2; ++i) {
            CFRelease(fixture.topology.topology[i]);
            fixture.topology.topology[i] = declarative_topology_test_topology(
                CFSTR("display-a"), first, first_count, CFSTR("display-b"), second, 1);
        }
    } else if (scenario == 3) {
        fixture.topology.replacement_uuid_sid = 11;
        fixture.topology.replacement_uuid = "replacement-space";
    } else {
        fixture.topology.empty_uuid_sid = 11;
    }
    declarative_reload_test_set_message_ops(&ops);
    size_t query_before = fixture.query_calls;
    struct declarative_mode_worker_context mode = {
        .name = "work", .activate = true, .query_counter = &fixture.query_calls
    };
    bool mode_completed = declarative_mode_run(&mode);
    bool reconcile_completed = mode_completed &&
        event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL);
    ok = ok && mode_completed && reconcile_completed && !mode.result &&
         mode.query_calls_after == query_before &&
         mode.error.code == DECLARATIVE_MODES_ERROR_RECONCILIATION_REQUIRED &&
         declarative_installed_selected_mode() == NULL &&
         (!view || view->root == root) && g_window_manager.rules == rules &&
         rule_native_generation() == generation;
    declarative_reload_test_teardown(&fixture, &saved);
    return ok && declarative_install_test_outstanding_allocations() == 0;
}

TEST_FUNC(declarative_modes_runtime_stale_topology_matrix,
{
    const char *names[] = { "reorder", "add", "remove", "uuid-change", "uuidless-drift" };
    for (int scenario = 0; scenario < 5; ++scenario) {
        TEST_CHECK(declarative_mode_stale_topology_case(scenario), true);
        if (!result) fprintf(stderr, "mode stale topology scenario: %s\n", names[scenario]);
    }
})

struct declarative_reload_teardown_lifecycle
{
    struct declarative_reload_fixture *fixture;
    const struct declarative_reload_saved_state *saved;
    pthread_mutex_t mutex;
    pthread_cond_t cond;
    bool reconcile_entered;
    bool release_reconcile;
    bool shutdown_admitted;
    bool teardown_completed;
};

static struct declarative_reload_teardown_lifecycle *declarative_reload_teardown_active;

static void declarative_reload_teardown_reconcile_hook(void)
{
    struct declarative_reload_teardown_lifecycle *lifecycle = declarative_reload_teardown_active;
    if (!lifecycle) return;
    pthread_mutex_lock(&lifecycle->mutex);
    lifecycle->reconcile_entered = true;
    pthread_cond_broadcast(&lifecycle->cond);
    while (!lifecycle->release_reconcile) pthread_cond_wait(&lifecycle->cond, &lifecycle->mutex);
    pthread_mutex_unlock(&lifecycle->mutex);
}

static void declarative_reload_teardown_shutdown_hook(struct event_loop *event_loop)
{
    (void) event_loop;
    struct declarative_reload_teardown_lifecycle *lifecycle = declarative_reload_teardown_active;
    if (!lifecycle) return;
    pthread_mutex_lock(&lifecycle->mutex);
    lifecycle->shutdown_admitted = true;
    pthread_cond_broadcast(&lifecycle->cond);
    pthread_mutex_unlock(&lifecycle->mutex);
}

static void *declarative_reload_teardown_thread(void *context)
{
    struct declarative_reload_teardown_lifecycle *lifecycle = context;
    declarative_reload_test_teardown(lifecycle->fixture, lifecycle->saved);
    pthread_mutex_lock(&lifecycle->mutex);
    lifecycle->teardown_completed = true;
    pthread_cond_broadcast(&lifecycle->cond);
    pthread_mutex_unlock(&lifecycle->mutex);
    return NULL;
}

TEST_FUNC(declarative_reload_teardown_joins_reconcile_before_clearing_test_state,
{
    static const char json[] = "{\"version\":2,\"modes\":[],\"rules\":[]}";
    struct declarative_reload_fixture fixture = {
        .json = json, .path = "/tmp/reload-teardown-lifecycle.jsonc"
    };
    struct declarative_reload_saved_state saved;
    TEST_CHECK(declarative_reload_test_setup(&fixture, &saved), true);
    if (!g_event_loop.semaphore) return result;
    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    declarative_reload_test_set_message_ops(&ops);
    uint64_t generation = rule_native_generation();
    struct rule *rules = g_window_manager.rules;

    struct declarative_reload_teardown_lifecycle lifecycle = {
        .fixture = &fixture,
        .saved = &saved,
        .mutex = PTHREAD_MUTEX_INITIALIZER,
        .cond = PTHREAD_COND_INITIALIZER
    };
    __auto_type saved_reconcile_hook = declarative_reload_reconcile_entry_test_hook;
    __auto_type saved_shutdown_hook = event_loop_shutdown_admitted_test_hook;
    declarative_reload_teardown_active = &lifecycle;
    declarative_reload_test_set_reconcile_entry_hook(declarative_reload_teardown_reconcile_hook);
    event_loop_shutdown_admitted_test_hook = declarative_reload_teardown_shutdown_hook;
    declarative_configuration_request_reconcile();

    pthread_mutex_lock(&lifecycle.mutex);
    while (!lifecycle.reconcile_entered) pthread_cond_wait(&lifecycle.cond, &lifecycle.mutex);
    pthread_mutex_unlock(&lifecycle.mutex);
    declarative_reload_test_set_reconcile_entry_hook(NULL);

    pthread_t teardown_thread;
    TEST_CHECK(pthread_create(&teardown_thread, NULL, declarative_reload_teardown_thread, &lifecycle), 0);
    pthread_mutex_lock(&lifecycle.mutex);
    while (!lifecycle.shutdown_admitted) pthread_cond_wait(&lifecycle.cond, &lifecycle.mutex);
    TEST_CHECK(lifecycle.teardown_completed, false);
    pthread_mutex_unlock(&lifecycle.mutex);
    event_loop_shutdown_admitted_test_hook = NULL;

    TEST_CHECK(declarative_reload_message_test_ops, &ops);
    TEST_CHECK(rule_native_generation(), generation);
    TEST_CHECK(g_window_manager.rules, rules);

    pthread_mutex_lock(&lifecycle.mutex);
    lifecycle.release_reconcile = true;
    pthread_cond_broadcast(&lifecycle.cond);
    pthread_mutex_unlock(&lifecycle.mutex);
    pthread_join(teardown_thread, NULL);

    declarative_reload_teardown_active = NULL;
    declarative_reload_reconcile_entry_test_hook = saved_reconcile_hook;
    event_loop_shutdown_admitted_test_hook = saved_shutdown_hook;
    TEST_CHECK(lifecycle.teardown_completed, true);
    TEST_CHECK(declarative_install_test_outstanding_allocations(), 0U);
    pthread_cond_destroy(&lifecycle.cond);
    pthread_mutex_destroy(&lifecycle.mutex);
})

struct declarative_reconcile_retry_capture
{
    uint64_t delays[8];
    size_t count;
    bool accept;
    size_t reports;
    char payload[512];
};

static bool declarative_reconcile_retry_capture_hook(uint64_t delay_ms, void *context)
{
    struct declarative_reconcile_retry_capture *capture = context;
    if (capture->count < sizeof(capture->delays) / sizeof(*capture->delays)) {
        capture->delays[capture->count] = delay_ms;
    }
    ++capture->count;
    return capture->accept;
}

static struct declarative_topology_capture_ops *declarative_uuid_repair_fixture;
static uint64_t declarative_uuid_repair_live_sid;

static enum declarative_topology_result declarative_uuid_repair_capture(
    const struct declarative_topology_bounds_config *bounds, struct declarative_topology *topology)
{
    (void) bounds;
    return declarative_topology_capture_result(declarative_uuid_repair_fixture, topology);
}

static void declarative_uuid_repair_skip_postcommit(void) {}

static bool declarative_uuid_repair_live_target(uint64_t sid, const char *uuid)
{
    return sid == declarative_uuid_repair_live_sid && strcmp(uuid, "planning") == 0;
}

static void declarative_uuid_repair_change_displays(struct declarative_topology_fixture *fixture,
                                                    uint64_t planning_sid, int kind)
{
    uint64_t laptop[] = { 11, 12 };
    for (int i = 0; i < 2; ++i) {
        CFRelease(fixture->displays[i]);
        CFRelease(fixture->topology[i]);
        const void *builtin[] = { CFSTR("display-a") };
        fixture->displays[i] = planning_sid
            ? declarative_topology_test_displays(CFSTR("display-b"), CFSTR("display-a"))
            : CFArrayCreate(NULL, builtin, 1, &kCFTypeArrayCallBacks);
        fixture->topology[i] = planning_sid
            ? declarative_topology_test_topology(CFSTR("display-b"), &planning_sid, 1,
                                                CFSTR("display-a"), laptop, 2)
            : declarative_topology_test_single_topology(CFSTR("display-a"), laptop, 2);
        fixture->active_display_count[i] = planning_sid ? 2 : 1;
    }
    fixture->replacement_uuid_sid = planning_sid;
    fixture->replacement_uuid = "planning";
    fixture->replacement_kind_sid = planning_sid;
    fixture->replacement_kind = kind;
    fixture->observation = 0;
    fixture->query_count = 0;
}

#define DISPLAY_REPAIR_DETACHED_UUID "00000000-0000-0000-0000-000000000001"
#define DISPLAY_REPAIR_SURVIVING_UUID "00000000-0000-0000-0000-000000000002"
#define DISPLAY_REPAIR_NEW_UUID "00000000-0000-0000-0000-000000000003"

static bool declarative_display_repair_detached;

static CFUUIDRef declarative_display_repair_label_uuid(uint32_t did)
{
    if (did == 1) {
        return CFUUIDCreateFromString(NULL, declarative_display_repair_detached ? CFSTR(DISPLAY_REPAIR_NEW_UUID)
                                                                              : CFSTR(DISPLAY_REPAIR_DETACHED_UUID));
    }
    if (did == (declarative_display_repair_detached ? 3U : 2U)) {
        return CFUUIDCreateFromString(NULL, CFSTR(DISPLAY_REPAIR_SURVIVING_UUID));
    }
    return NULL;
}

static uint32_t declarative_display_repair_did(CFStringRef uuid, void *context)
{
    struct declarative_topology_fixture *fixture = context;
    if (CFEqual(uuid, CFSTR(DISPLAY_REPAIR_SURVIVING_UUID))) {
        return fixture->replacement_display_b_did ? fixture->replacement_display_b_did : 2;
    }
    return 1;
}

static int declarative_display_repair_query_sid(uint64_t sid, const uint32_t **wids,
                                                 size_t *count, void *context)
{
    return declarative_reload_test_query_sid_result(sid == 31 ? 11 : sid, wids, count, context);
}

static uint32_t declarative_display_repair_released_feedback;

static CGError declarative_display_repair_order_feedback(int connection, uint32_t id, int order, uint32_t relative)
{
    return kCGErrorSuccess;
}

static CGError declarative_display_repair_release_feedback(int connection, uint32_t id)
{
    declarative_display_repair_released_feedback = id;
    return kCGErrorSuccess;
}

static void declarative_display_repair_set_topology(struct declarative_topology_fixture *fixture, bool detached)
{
    CFStringRef first = detached ? CFSTR(DISPLAY_REPAIR_NEW_UUID) : CFSTR(DISPLAY_REPAIR_DETACHED_UUID);
    CFStringRef second = CFSTR(DISPLAY_REPAIR_SURVIVING_UUID);
    const uint64_t initial[] = { 11, 12 }, after[] = { 12 };
    uint64_t second_sid = detached ? 31 : 21;
    for (size_t i = 0; i < 2; ++i) {
        CFRelease(fixture->displays[i]);
        CFRelease(fixture->topology[i]);
        fixture->displays[i] = declarative_topology_test_displays(first, second);
        fixture->topology[i] = declarative_topology_test_topology(first, detached ? after : initial,
            detached ? array_count(after) : array_count(initial), second, &second_sid, 1);
        fixture->active_displays[i][1] = detached ? 3 : 2;
        fixture->active_sid[i] = detached ? 12 : 11;
    }
    fixture->replacement_display_b_did = detached ? 3 : 0;
    fixture->replacement_uuid_sid = detached ? 31 : 0;
    fixture->replacement_uuid = detached ? "space-11" : NULL;
    fixture->replacement_kind_sid = detached ? 0 : 21;
}

TEST_FUNC(declarative_display_repair_converges_after_detach_reparents_uuid_backed_spaces,
{
    struct declarative_reload_fixture fixture = {
        .initial_json = "{\"version\":2,\"config\":{\"layout\":\"bsp\",\"window_gap\":5},\"displays\":["
                        "{\"match\":{\"uuid\":\"" DISPLAY_REPAIR_SURVIVING_UUID "\"},\"settings\":{\"window_gap\":11}},"
                        "{\"match\":{\"uuid\":\"" DISPLAY_REPAIR_NEW_UUID "\"},\"settings\":{\"window_gap\":22}}]}",
        .path = "/tmp/reparent-display-repair.jsonc"
    };
    struct declarative_reload_saved_state saved;
    bool setup = declarative_reload_test_setup(&fixture, &saved);
    TEST_CHECK(setup, true);
    if (!setup) { declarative_reload_test_teardown(&fixture, &saved); return false; }
    declarative_display_repair_set_topology(&fixture.topology, false);
    fixture.topology_ops.display_id = declarative_display_repair_did;
    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    ops.query_sid_result = declarative_display_repair_query_sid;
    declarative_reload_set_inventory(&fixture, 2);
    TEST_CHECK(declarative_reconcile_run(&ops), true);

    struct view *first = table_find(&g_space_manager.view, &(uint64_t) { 11 });
    struct view *second = table_find(&g_space_manager.view, &(uint64_t) { 12 });
    struct view *stale = table_find(&g_space_manager.view, &(uint64_t) { 21 });
    struct window_node *first_root = first->root;
    struct window_node *second_root = second->root;
    uint32_t stale_wid = 999, kept_wid = fixture.wids[0];
    table_add(&g_window_manager.managed_window, &stale_wid, stale);
    /* The stale tree still references a tile now owned by the surviving Space. */
    stale->root->window_count = 2;
    stale->root->window_list[0] = stale->root->window_order[0] = kept_wid;
    stale->root->window_list[1] = stale->root->window_order[1] = stale_wid;
    stale->root->feedback_window.id = 777;
    struct window_node *kept_node = declarative_reload_find_wid(first_root, kept_wid);
    TEST_CHECK(kept_node != NULL, true);
    table_add(&g_window_manager.insert_feedback, &kept_wid, kept_node);
    TEST_OVERRIDE(declarative_display_repair_released_feedback, 0);
    TEST_OVERRIDE(insert_feedback_order_window, declarative_display_repair_order_feedback);
    TEST_OVERRIDE(insert_feedback_release_window, declarative_display_repair_release_feedback);
    first->runtime_ownership[DECLARATIVE_RUNTIME_SPACE_TOP_PADDING] = (struct declarative_runtime_cell) {
        .present = true, .source = DECLARATIVE_SETTING_RUNTIME_SPACE, .value.integer = 37
    };
    TEST_CHECK(space_manager_set_label_for_space(&g_space_manager, 11, strdup("first-space")), true);
    TEST_CHECK(space_manager_set_label_for_space(&g_space_manager, 12, strdup("second-space")), true);
    TEST_CHECK(space_manager_set_label_for_space(&g_space_manager, 21, strdup("stale-space")), true);
    TEST_OVERRIDE(test_space_platform.copy_display_uuid, declarative_display_repair_label_uuid);
    TEST_OVERRIDE(declarative_display_repair_detached, false);
    TEST_CHECK(display_manager_set_label_for_display(&g_display_manager, 1, strdup("detached-display")), true);
    TEST_CHECK(display_manager_set_label_for_display(&g_display_manager, 2, strdup("surviving-display")), true);
    TEST_CHECK(event_loop_commit_display_change(&g_display_manager, &g_space_manager, 2, 21, 2), true);
    TEST_CHECK(event_loop_commit_display_change(&g_display_manager, &g_space_manager, 1, 11, 1), true);
    g_space_manager.last_space_id = 12;

    declarative_reload_test_set_message_ops(&ops);
    struct declarative_reconcile_retry_capture retry = { .accept = true };
    declarative_reload_test_set_reconcile_retry_hook(declarative_reconcile_retry_capture_hook, &retry);
    TEST_OVERRIDE(declarative_uuid_repair_fixture, &fixture.topology_ops);
    TEST_OVERRIDE(event_loop_topology_capture_test, declarative_uuid_repair_capture);
    TEST_OVERRIDE(event_loop_topology_postcommit_hook, declarative_uuid_repair_skip_postcommit);
    declarative_display_repair_set_topology(&fixture.topology, true);
    declarative_display_repair_detached = true;
    /* Even before repair, the old number must not route to new hardware. */
    TEST_CHECK(display_manager_get_display_for_label(&g_display_manager, "detached-display"), NULL);
    TEST_CHECK(display_manager_get_label_for_display(&g_display_manager, 1), NULL);

    declarative_configuration_request_reconcile();
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
    TEST_CHECK(declarative_reload_test_reconcile_retry_waiting(), true);
    TEST_CHECK(retry.count, 1U);
    TEST_CHECK(g_space_manager.view.count, 2);
    TEST_CHECK(table_find(&g_space_manager.view, &(uint64_t) { 31 }), first);
    TEST_CHECK(table_find(&g_space_manager.view, &(uint64_t) { 12 }), second);
    TEST_CHECK(table_find(&g_space_manager.view, &(uint64_t) { 21 }), NULL);
    TEST_CHECK(first->root, first_root);
    TEST_CHECK(second->root, second_root);
    TEST_CHECK(first->declarative_identity.parent_did, 3U);
    TEST_CHECK(second->declarative_identity.parent_did, 1U);
    TEST_CHECK(table_find(&g_window_manager.managed_window, &kept_wid), first);
    TEST_CHECK(table_find(&g_window_manager.managed_window, &stale_wid), NULL);
    TEST_CHECK(declarative_display_repair_released_feedback, 777U);
    TEST_CHECK(table_find(&g_window_manager.insert_feedback, &kept_wid), kept_node);
    table_remove(&g_window_manager.insert_feedback, &kept_wid);
    struct space_label *first_label = space_manager_get_label_for_space(&g_space_manager, 31);
    TEST_CHECK(first_label && strcmp(first_label->label, "first-space") == 0, true);
    struct space_label *second_label = space_manager_get_label_for_space(&g_space_manager, 12);
    TEST_CHECK(second_label && strcmp(second_label->label, "second-space") == 0, true);
    TEST_CHECK(space_manager_get_label_for_space(&g_space_manager, 21), NULL);
    TEST_CHECK(display_manager_get_label_for_display(&g_display_manager, 1), NULL);
    TEST_CHECK(display_manager_get_label_for_display(&g_display_manager, 2), NULL);
    struct display_label *surviving = display_manager_get_label_for_display(&g_display_manager, 3);
    TEST_CHECK(surviving && strcmp(surviving->label, "surviving-display") == 0, true);
    TEST_CHECK(g_display_manager.current_display_id, 1U);
    TEST_CHECK(g_display_manager.last_display_id, 3U);
    TEST_CHECK(g_space_manager.current_space_id, 12ULL);
    TEST_CHECK(g_space_manager.last_space_id, 12ULL);

    TEST_CHECK(declarative_reload_test_fire_reconcile_retry(), true);
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
    TEST_CHECK(declarative_reload_test_reconcile_reservation(), 0U);
    TEST_CHECK(first->window_gap, 11);
    TEST_CHECK(second->window_gap, 22);
    TEST_CHECK(first->top_padding, 37);
    TEST_CHECK(first->runtime_ownership[DECLARATIVE_RUNTIME_SPACE_TOP_PADDING].source, DECLARATIVE_SETTING_RUNTIME_SPACE);
    TEST_CHECK(table_find(&g_window_manager.managed_window, &fixture.wids[1]), first);

    for (int i = 0; i < buf_len(g_space_manager.labels); ++i) free(g_space_manager.labels[i].label);
    for (int i = 0; i < buf_len(g_display_manager.labels); ++i) free(g_display_manager.labels[i].label);
    buf_free(g_space_manager.labels);
    buf_free(g_display_manager.labels);
    declarative_reload_test_teardown(&fixture, &saved);
    TEST_CHECK(declarative_install_test_outstanding_allocations(), 0U);
});

static CFUUIDRef declarative_display_recent_live_uuid(uint32_t did)
{
    if (declarative_display_repair_detached && did == 2) {
        return CFUUIDCreateFromString(NULL, CFSTR(DISPLAY_REPAIR_NEW_UUID));
    }
    return declarative_display_repair_label_uuid(did);
}

static uint32_t declarative_display_recent_did(CFStringRef uuid, void *context)
{
    return CFEqual(uuid, CFSTR(DISPLAY_REPAIR_NEW_UUID)) ? 2 : declarative_display_repair_did(uuid, context);
}

static uint32_t declarative_display_recent_active(void) { return 2; }

static uint32_t declarative_display_recent_selector(void)
{
    char argument[] = "recent\0";
    char *cursor = argument;
    return parse_display_selector(NULL, &cursor, g_display_manager.current_display_id, false).did;
}

TEST_FUNC(declarative_display_recovery_preserves_legacy_recent_selector_by_uuid,
{
    TEST_SAVE(g_event_loop);
    TEST_SAVE(g_display_manager);
    TEST_SAVE(g_space_manager);
    TEST_SAVE(g_window_manager);
    TEST_OVERRIDE(declarative_installed.generation, 0);
    TEST_OVERRIDE(test_space_platform.copy_display_uuid, declarative_display_recent_live_uuid);
    TEST_OVERRIDE(declarative_display_repair_detached, false);
    TEST_OVERRIDE(event_loop_topology_capture_test, declarative_uuid_repair_capture);
    TEST_OVERRIDE(event_loop_topology_postcommit_hook, declarative_uuid_repair_skip_postcommit);
    struct declarative_topology_fixture fixture;
    declarative_topology_test_fixture_init(&fixture, false);
    declarative_display_repair_set_topology(&fixture, false);
    struct declarative_topology_capture_ops ops = declarative_topology_test_ops(&fixture);
    ops.display_id = declarative_display_recent_did;
    TEST_OVERRIDE(declarative_uuid_repair_fixture, &ops);
    TEST_OVERRIDE(view_test_platform_ops, ((struct view_test_platform_ops) {
        .copy_space_uuid = declarative_topology_test_space_uuid,
        .space_is_user = topology_fixture_view_user,
        .update_windows = topology_fixture_skip_view_update,
        .context = &fixture
    }));
    g_event_loop = (struct event_loop) {0};
    g_display_manager = (struct display_manager) { .current_display_id = 1, .last_display_id = 1 };
    g_space_manager = (struct space_manager) { .layout = VIEW_FLOAT, .current_space_id = 11, .last_space_id = 11 };
    g_window_manager = (struct window_manager) {0};
    table_init(&g_space_manager.view, 23, hash_view, compare_view);
    table_init(&g_window_manager.managed_window, 23, hash_wm, compare_wm);
    struct view *first = space_manager_find_view(&g_space_manager, 11);
    struct view *second = space_manager_find_view(&g_space_manager, 12);
    struct view *third = space_manager_find_view(&g_space_manager, 21);
    TEST_CHECK(first && second && third, true);
    if (third) TEST_CHECK(declarative_space_identity_valid(&third->declarative_identity), false);

    TEST_CHECK(event_loop_commit_display_change(&g_display_manager, &g_space_manager, 2, 21, 2), true);
    /* Replace the physical occupant of DID 2, then focus DID 1 before
     * recovery. The recent selector must follow the replacement. */
    TEST_OVERRIDE(event_loop_test_active_display_id, declarative_display_recent_active);
    display_manager_copy_uuid_string(g_display_manager.current_display_uuid, DISPLAY_REPAIR_DETACHED_UUID);
    EVENT_HANDLER_DISPLAY_CHANGED(NULL, 0);
    TEST_CHECK(strcmp(g_display_manager.current_display_uuid, DISPLAY_REPAIR_SURVIVING_UUID), 0);
    TEST_CHECK(event_loop_commit_display_change(&g_display_manager, &g_space_manager, 1, 11, 1), true);
    TEST_CHECK(declarative_display_recent_selector(), 2U);
    TEST_CHECK(event_loop_recover_topology(&g_event_loop), true);
    TEST_CHECK(g_display_manager.current_display_id, 1U);
    TEST_CHECK(declarative_display_recent_selector(), 2U);

    /* The recent display survives as DID 3; a different active display reuses 2. */
    declarative_display_repair_set_topology(&fixture, true);
    declarative_display_repair_detached = true;
    for (size_t i = 0; i < 2; ++i) {
        fixture.active_displays[i][0] = fixture.active_did[i] = 2;
    }
    TEST_CHECK(event_loop_recover_topology(&g_event_loop), true);
    TEST_CHECK(g_display_manager.current_display_id, 2U);
    TEST_CHECK(declarative_display_recent_selector(), 3U);

    /* Once the recent physical display detaches, use the confirmed active ID. */
    for (size_t i = 0; i < 2; ++i) {
        CFRelease(fixture.displays[i]);
        CFRelease(fixture.topology[i]);
        const void *only[] = { CFSTR(DISPLAY_REPAIR_NEW_UUID) };
        fixture.displays[i] = CFArrayCreate(NULL, only, array_count(only), &kCFTypeArrayCallBacks);
        fixture.topology[i] = declarative_topology_test_single_topology(CFSTR(DISPLAY_REPAIR_NEW_UUID), &(uint64_t) { 12 }, 1);
        fixture.active_display_count[i] = 1;
    }
    TEST_CHECK(event_loop_recover_topology(&g_event_loop), true);
    TEST_CHECK(declarative_display_recent_selector(), 2U);

    table_for (struct view *view, g_space_manager.view, { view_destroy(view); legacy_allocation_free(view); })
    table_free(&g_space_manager.view);
    table_free(&g_window_manager.managed_window);
    declarative_topology_test_fixture_destroy(&fixture);
    TEST_CHECK(declarative_topology_test_outstanding_allocations(), 0U);
});

#undef DISPLAY_REPAIR_DETACHED_UUID
#undef DISPLAY_REPAIR_SURVIVING_UUID
#undef DISPLAY_REPAIR_NEW_UUID

TEST_FUNC(declarative_reconcile_space_uuid_rules_follow_reattached_desktop,
{
    static const char json[] =
        "{\"version\":1,\"spaces\":[{\"match\":{\"uuid\":\"planning\"},"
        "\"settings\":{\"layout\":\"accordion_horizontal\"}}],"
        "\"rules\":[{\"label\":\"planning-rule\",\"match\":{\"app\":{\"pattern\":\"^App$\"}},"
        "\"effects\":{\"display\":{\"index\":1},\"space\":{\"uuid\":\"planning\"},"
        "\"follow\":true,\"manage\":true}}]}";
    struct declarative_reload_fixture fixture = { .json = json, .path = "/tmp/uuid-rule.jsonc" };
    fixture.topology.empty_uuid_sid = 12;
    struct declarative_reload_saved_state saved;
    TEST_CHECK(declarative_reload_test_setup(&fixture, &saved), true);
    if (!g_event_loop.semaphore) return result;
    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    declarative_reload_test_set_message_ops(&ops);
    struct declarative_reconcile_retry_capture retry = { .accept = true };
    declarative_reload_test_set_reconcile_retry_hook(declarative_reconcile_retry_capture_hook, &retry);
    declarative_uuid_repair_fixture = &fixture.topology_ops;
    event_loop_topology_capture_test = declarative_uuid_repair_capture;
    event_loop_topology_postcommit_hook = declarative_uuid_repair_skip_postcommit;
    rule_validate_live_space_uuid = declarative_uuid_repair_live_target;

    uint64_t generation = declarative_installed.generation;
    struct rule *rule = &g_window_manager.rules[0];
    struct rule_effects missing = {0};
    TEST_CHECK(rule_combine_rule_effects(rule, &missing, NULL), RULE_FOLD_WARNING_NEWLY_REQUIRED);
    TEST_CHECK(rule_acknowledge_stale_warning(rule), true);
    TEST_CHECK(missing.sid, 0ULL);
    TEST_CHECK(missing.did, 0U);
    TEST_CHECK(missing.manage, RULE_PROP_ON);
    TEST_CHECK(rule_effects_check_flag(&missing, RULE_FOLLOW_SPACE), false);

    const struct { uint64_t sid; int kind; uint64_t expected; } changes[] = {
        { 31, 0, 31 }, /* Target arrives on newly ordered display. */
        {  0, 0,  0 }, /* Unplug leaves no destination. */
        { 31, 4,  0 }, /* Fullscreen at old SID isn't a Desktop. */
        { 41, 0, 41 }, /* Same UUID returns with a different SID. */
    };
    for (size_t i = 0; i < array_count(changes); ++i) {
        uint64_t sid = changes[i].sid;
        declarative_uuid_repair_change_displays(&fixture.topology, sid, changes[i].kind);
        declarative_uuid_repair_live_sid = sid;
        struct rule_effects before = {0};
        TEST_CHECK(rule_combine_rule_effects(rule, &before, NULL), RULE_FOLD_OK);
        TEST_CHECK(before.sid, 0ULL); /* No moves to a pre-commit or stale destination. */

        declarative_configuration_request_reconcile();
        TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
        TEST_CHECK(declarative_reload_test_reconcile_retry_waiting(), true);
        TEST_CHECK(retry.count, i + 1);
        TEST_CHECK(retry.delays[i], 50ULL);
        struct rule_effects repairing = {0};
        TEST_CHECK(rule_combine_rule_effects(rule, &repairing, NULL), RULE_FOLD_OK);
        TEST_CHECK(repairing.sid, 0ULL); /* Topology repair precedes policy commit. */

        TEST_CHECK(declarative_reload_test_fire_reconcile_retry(), true);
        TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
        TEST_CHECK(declarative_reload_test_reconcile_reservation(), 0U);
        TEST_CHECK(declarative_installed.generation, generation);
        TEST_CHECK(&g_window_manager.rules[0], rule);
        TEST_CHECK(g_space_manager.current_space_id, 11ULL);

        struct rule_effects after = {0};
        bool bound = changes[i].expected != 0;
        TEST_CHECK(rule_combine_rule_effects(rule, &after, NULL), RULE_FOLD_OK);
        TEST_CHECK(after.sid, changes[i].expected);
        TEST_CHECK(after.did, 0U);
        TEST_CHECK(after.manage, RULE_PROP_ON);
        TEST_CHECK(rule_effects_check_flag(&after, RULE_FOLLOW_SPACE), bound);
        if (bound) {
            struct view *view = table_find(&g_space_manager.view, &sid);
            TEST_CHECK(view && view->layout == VIEW_ACCORDION_HORIZONTAL, true);
        }
        char *json_output = NULL;
        size_t length = 0;
        FILE *stream = open_memstream(&json_output, &length);
        TEST_CHECK(stream != NULL, true);
        if (stream) {
            rule_serialize(stream, rule, 0);
            fclose(stream);
            TEST_CHECK(strstr(json_output, bound ? "\"space\":1," : "\"space\":0,") != NULL, true);
        }
        free(json_output);
    }

    rule_validate_live_space_uuid = rule_space_uuid_is_live;
    declarative_uuid_repair_live_sid = 0;
    event_loop_topology_postcommit_hook = NULL;
    event_loop_topology_capture_test = NULL;
    declarative_uuid_repair_fixture = NULL;
    declarative_reload_test_set_reconcile_retry_hook(NULL, NULL);
    declarative_reload_test_teardown(&fixture, &saved);
    TEST_CHECK(declarative_install_test_outstanding_allocations(), 0U);
})

static unsigned declarative_last_desktop_test_fail_live_at;

static bool declarative_last_desktop_test_live_capture(const struct declarative_topology_bounds_config *bounds,
                                                       struct declarative_topology *topology)
{
    if (declarative_last_desktop_test_fail_live_at && --declarative_last_desktop_test_fail_live_at == 0) return false;
    return declarative_uuid_repair_capture(bounds, topology) == DECLARATIVE_TOPOLOGY_OK;
}

static void declarative_last_desktop_test_set_topology(struct declarative_topology_fixture *fixture,
                                                       const uint64_t *a, size_t a_count, bool b_first,
                                                       const uint64_t *b, size_t b_count)
{
    CFStringRef display_a = CFSTR("display-a"), display_b = CFSTR("display-b");
    for (int i = 0; i < 2; ++i) {
        CFRelease(fixture->displays[i]);
        CFRelease(fixture->topology[i]);
        const void *builtin[] = { display_a };
        fixture->displays[i] = b_count
            ? declarative_topology_test_displays(b_first ? display_b : display_a, b_first ? display_a : display_b)
            : CFArrayCreate(NULL, builtin, 1, &kCFTypeArrayCallBacks);
        /* Dictionary order deliberately stays fixed while managed order changes. */
        fixture->topology[i] = b_count
            ? declarative_topology_test_topology(display_a, a, a_count, display_b, b, b_count)
            : declarative_topology_test_single_topology(display_a, a, a_count);
        fixture->active_display_count[i] = b_count ? 2 : 1;
        fixture->active_sid[i] = a[0];
    }
    fixture->observation = 0;
    fixture->query_count = 0;
}

static enum view_type declarative_last_desktop_test_layout(uint64_t sid)
{
    struct view *view = table_find(&g_space_manager.view, &sid);
    return view ? view->layout : VIEW_DEFAULT;
}

TEST_FUNC(declarative_last_desktop_rebinds_policy_and_rules_without_replay,
{
    static const char json[] =
        "{\"version\":2,\"config\":{\"layout\":\"bsp\",\"display_arrangement_order\":\"horizontal\"},"
        "\"spaces\":[{\"match\":{\"slot\":\"last\"},\"settings\":{\"layout\":\"accordion_horizontal\"}}],"
        "\"modes\":[{\"name\":\"work\",\"spaces\":[{\"match\":{\"slot\":\"last\"},"
        "\"settings\":{\"layout\":\"accordion_vertical\"}}]}],"
        "\"rules\":[{\"label\":\"slot\",\"match\":{\"app\":{\"pattern\":\"^App$\"}},"
        "\"effects\":{\"display\":{\"index\":1},\"space\":{\"slot\":\"last\"},\"follow\":true,\"manage\":true}}]}";
    struct declarative_reload_fixture fixture = {
        .json = json, .initial_json = json, .path = "/tmp/last-desktop.jsonc", .settle_startup_topology = true
    };
    fixture.topology.empty_uuid_sid = 12;
    struct declarative_reload_saved_state saved;
    TEST_CHECK(declarative_reload_test_setup(&fixture, &saved), true);
    if (!g_event_loop.semaphore || !declarative_installed.generation) {
        declarative_reload_test_teardown(&fixture, &saved);
        return false;
    }
    TEST_OVERRIDE(rule_capture_live_slot_topology, declarative_last_desktop_test_live_capture);
    TEST_OVERRIDE(declarative_last_desktop_test_fail_live_at, 0);
    TEST_OVERRIDE(declarative_uuid_repair_fixture, &fixture.topology_ops);
    TEST_OVERRIDE(event_loop_topology_capture_test, declarative_uuid_repair_capture);
    TEST_OVERRIDE(event_loop_topology_postcommit_hook, declarative_uuid_repair_skip_postcommit);
    TEST_OVERRIDE(window_manager_rule_window_is_fullscreen, startup_rule_not_fullscreen);
    TEST_OVERRIDE(window_manager_rule_window_space, startup_rule_window_space);
    TEST_OVERRIDE(window_manager_rule_space_is_fullscreen, startup_rule_space_not_fullscreen);
    TEST_OVERRIDE(window_manager_rule_send_window_to_space, startup_rule_move);
    TEST_OVERRIDE(window_manager_rule_focus_space, startup_rule_focus);
    startup_rule_move_count = startup_rule_focus_count = 0;

    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    declarative_reload_test_set_message_ops(&ops);
    struct declarative_reconcile_retry_capture retry = { .accept = true };
    declarative_reload_test_set_reconcile_retry_hook(declarative_reconcile_retry_capture_hook, &retry);
    struct rule *rule = &g_window_manager.rules[0];
    uint64_t generation = rule_native_generation();
    struct rule_effects initial = {0};
    TEST_CHECK(rule_combine_rule_effects(rule, &initial, NULL), RULE_FOLD_OK);
    TEST_CHECK(initial.sid, 12ULL);
    TEST_CHECK(declarative_last_desktop_test_layout(12), VIEW_ACCORDION_HORIZONTAL);
    TEST_CHECK(declarative_last_desktop_test_layout(21), VIEW_DEFAULT);
    TEST_CHECK(declarative_last_desktop_test_layout(22), VIEW_FLOAT);
    /* The old UUID-less SID is still last, but now names a different identity. */
    fixture.topology.empty_uuid_sid = 0;
    window_manager_apply_rule_effects_to_window(&g_space_manager, &g_window_manager, &fixture.windows[0], &initial);
    TEST_CHECK(startup_rule_move_count, 0);
    TEST_CHECK(startup_rule_focus_count, 0);
    fixture.topology.empty_uuid_sid = 12;
    declarative_reload_set_inventory(&fixture, 1);
    TEST_CHECK(declarative_reconcile_run(&ops), true);
    g_window_manager.focused_window_id = fixture.wids[0];
    TEST_CHECK(declarative_apply_runtime_setting(DECLARATIVE_CONFIG_WINDOW_GAP,
                                                 &(struct declarative_value) { .present = true, .integer = 27 }, 11),
               DECLARATIVE_APPLY_OK);

    const uint64_t reordered_a[] = { 12, 11 };
    const uint64_t fullscreen_b[] = { 22 };
    declarative_last_desktop_test_set_topology(&fixture.topology, reordered_a, 2, false, fullscreen_b, 1);
    /* The old UUID-less SID still exists, but is no longer last. Even effects
     * folded before the order changed cannot send or focus it. */
    window_manager_apply_rule_effects_to_window(&g_space_manager, &g_window_manager, &fixture.windows[0], &initial);
    TEST_CHECK(startup_rule_move_count, 0);
    TEST_CHECK(startup_rule_focus_count, 0);
    struct rule_effects stale = {0};
    TEST_CHECK(rule_combine_rule_effects(rule, &stale, NULL), RULE_FOLD_WARNING_NEWLY_REQUIRED);
    TEST_CHECK(rule_acknowledge_stale_warning(rule), true);
    TEST_CHECK(stale.sid, 0ULL);
    TEST_CHECK(stale.did, 0U);
    TEST_CHECK(stale.manage, RULE_PROP_ON);
    TEST_CHECK(rule_effects_check_flag(&stale, RULE_FOLLOW_SPACE), false);

    TEST_CHECK(declarative_reconcile_run(&ops), false);
    TEST_CHECK(declarative_installed.topology_validation_only, true);
    struct rule_effects repairing = {0};
    TEST_CHECK(rule_combine_rule_effects(rule, &repairing, NULL), RULE_FOLD_OK);
    TEST_CHECK(repairing.sid, 0ULL);
    TEST_CHECK(declarative_last_desktop_test_layout(12), VIEW_ACCORDION_HORIZONTAL);
    TEST_CHECK(declarative_last_desktop_test_layout(11), VIEW_BSP);

    /* Recovery and policy reconciliation share the existing bounded retry. */
    declarative_configuration_request_reconcile();
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
    TEST_CHECK(declarative_reload_test_reconcile_retry_waiting(), true);
    TEST_CHECK(retry.delays[0], 50ULL);
    TEST_CHECK(declarative_reload_test_fire_reconcile_retry(), true);
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
    TEST_CHECK(declarative_reload_test_reconcile_reservation(), 0U);
    TEST_CHECK(declarative_installed.topology_validation_only, false);
    TEST_CHECK(declarative_last_desktop_test_layout(12), VIEW_BSP);
    TEST_CHECK(declarative_last_desktop_test_layout(11), VIEW_ACCORDION_HORIZONTAL);
    struct rule_effects reordered = {0};
    TEST_CHECK(rule_combine_rule_effects(rule, &reordered, NULL), RULE_FOLD_OK);
    TEST_CHECK(reordered.sid, 11ULL);
    struct declarative_mode_worker_context activate = { .name = "work", .activate = true };
    TEST_CHECK(declarative_mode_run(&activate), true);
    TEST_CHECK(activate.result, true);
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
    TEST_CHECK(declarative_last_desktop_test_layout(11), VIEW_ACCORDION_VERTICAL);

    const uint64_t attached_b[] = { 31, 21, 23 };
    fixture.topology.replacement_kind_sid = 23;
    fixture.topology.replacement_kind = 2;
    const struct { bool b_first; size_t b_count; uint64_t expected; } changes[] = {
        { false, 3, 31 }, /* Last ordinary Desktop is on the nonfocused display. */
        { true,  3, 11 }, /* Same physical geometry; only managed display order changed. */
        { false, 3, 31 },
        { false, 0, 11 }
    };
    for (size_t i = 0; i < array_count(changes); ++i) {
        declarative_last_desktop_test_set_topology(&fixture.topology, reordered_a, 2,
                                                  changes[i].b_first, attached_b, changes[i].b_count);
        struct rule_effects premature = {0};
        TEST_CHECK(rule_combine_rule_effects(rule, &premature, NULL), RULE_FOLD_OK);
        TEST_CHECK(premature.sid, 0ULL);
        declarative_configuration_request_reconcile();
        TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
        TEST_CHECK(declarative_reload_test_reconcile_retry_waiting(), true);
        TEST_CHECK(declarative_reload_test_fire_reconcile_retry(), true);
        TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
        TEST_CHECK(declarative_reload_test_reconcile_reservation(), 0U);
        struct rule_effects bound = {0};
        TEST_CHECK(rule_combine_rule_effects(rule, &bound, NULL), RULE_FOLD_OK);
        TEST_CHECK(bound.sid, changes[i].expected);
        TEST_CHECK(rule_effects_check_flag(&bound, RULE_FOLLOW_SPACE), true);
        TEST_CHECK(declarative_last_desktop_test_layout(changes[i].expected), VIEW_ACCORDION_VERTICAL);
        TEST_CHECK(declarative_last_desktop_test_layout(11), changes[i].expected == 11 ? VIEW_ACCORDION_VERTICAL : VIEW_BSP);
        uint64_t sid = 11;
        struct view *view = table_find(&g_space_manager.view, &sid);
        TEST_CHECK(view && view->window_gap == 27 && view->runtime_ownership[DECLARATIVE_RUNTIME_SPACE_WINDOW_GAP].present, true);
        TEST_CHECK(window_manager_find_managed_window(&g_window_manager, &fixture.windows[0]), view);
        TEST_CHECK(g_window_manager.focused_window_id, fixture.wids[0]);
        TEST_CHECK(rule_native_generation(), generation);
        TEST_CHECK(&g_window_manager.rules[0], rule);
    }
    TEST_CHECK(startup_rule_move_count, 0);
    TEST_CHECK(startup_rule_focus_count, 0);
    struct rule_effects future = {0};
    TEST_CHECK(rule_combine_rule_effects(rule, &future, NULL), RULE_FOLD_OK);
    window_manager_apply_rule_effects_to_window(&g_space_manager, &g_window_manager, &fixture.windows[0], &future);
    TEST_CHECK(startup_rule_move_count, 1);
    TEST_CHECK(startup_rule_focus_count, 1);
    TEST_CHECK(startup_rule_last_sid, 11ULL);

    declarative_last_desktop_test_fail_live_at = 2; /* The move passes; the follow revalidation does not. */
    window_manager_apply_rule_effects_to_window(&g_space_manager, &g_window_manager, &fixture.windows[0], &future);
    TEST_CHECK(startup_rule_move_count, 2);
    TEST_CHECK(startup_rule_focus_count, 1);
    /* A later use cannot move to the same SID reused for another UUID. */
    fixture.topology.replacement_uuid_sid = 11;
    fixture.topology.replacement_uuid = "reused-11";
    window_manager_apply_rule_effects_to_window(&g_space_manager, &g_window_manager, &fixture.windows[0], &future);
    TEST_CHECK(startup_rule_move_count, 2);
    TEST_CHECK(startup_rule_focus_count, 1);
    fixture.topology.replacement_uuid_sid = 0;
    fixture.topology.replacement_uuid = NULL;

    /* The final post-inventory capture rejects a topology that changed after
     * both earlier observations, without publishing the new context or tree. */
    struct rule_fold_context *before = declarative_installed.fold_context;
    fixture.mutate_topology_at_call = fixture.topology_calls + 3;
    fixture.mutate_uuid_sid = 11;
    fixture.mutate_uuid = "between-inventory-and-commit";
    TEST_CHECK(declarative_reconcile_run(&ops), false);
    TEST_CHECK(declarative_installed.fold_context, before);
    TEST_CHECK(declarative_last_desktop_test_layout(11), VIEW_ACCORDION_VERTICAL);
    fixture.mutate_topology_at_call = 0;
    fixture.topology.replacement_uuid_sid = 0;
    fixture.topology.replacement_uuid = NULL;

    const uint64_t without_desktops[] = { 21, 22 };
    const uint64_t with_desktop[] = { 21, 51, 22 };
    for (int present = 0; present <= 1; ++present) {
        declarative_last_desktop_test_set_topology(&fixture.topology,
            present ? with_desktop : without_desktops, present ? 3 : 2, false, NULL, 0);
        declarative_configuration_request_reconcile();
        TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
        TEST_CHECK(declarative_reload_test_reconcile_retry_waiting(), true);
        TEST_CHECK(declarative_reload_test_fire_reconcile_retry(), true);
        TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
        TEST_CHECK(declarative_reload_test_reconcile_reservation(), 0U);
        struct rule_effects effects = {0};
        TEST_CHECK(rule_combine_rule_effects(rule, &effects, NULL), RULE_FOLD_OK);
        TEST_CHECK(effects.sid, present ? 51ULL : 0ULL);
        TEST_CHECK(effects.did, 0U);
        TEST_CHECK(effects.manage, RULE_PROP_ON);
        TEST_CHECK(rule_effects_check_flag(&effects, RULE_FOLLOW_SPACE), present != 0);
        TEST_CHECK(declarative_last_desktop_test_layout(51), present ? VIEW_ACCORDION_VERTICAL : VIEW_DEFAULT);
        char *output = NULL;
        size_t length = 0;
        FILE *stream = open_memstream(&output, &length);
        TEST_CHECK(stream != NULL, true);
        if (stream) {
            rule_serialize(stream, rule, 0);
            fclose(stream);
            TEST_CHECK(strstr(output, present ? "\"space\":2," : "\"space\":0,") != NULL, true);
        }
        free(output);
    }
    TEST_CHECK(startup_rule_move_count, 2);
    TEST_CHECK(startup_rule_focus_count, 1);
    fixture.mutate_topology_at_call = fixture.topology_calls + 2;
    fixture.mutate_uuid_sid = 51;
    TEST_CHECK(declarative_reload_run(&ops, NULL), false);
    TEST_CHECK(declarative_last_desktop_test_layout(51), VIEW_ACCORDION_VERTICAL);
    TEST_CHECK(rule_native_generation(), generation);
    fixture.mutate_topology_at_call = 0;
    fixture.topology.replacement_uuid_sid = 0;
    fixture.topology.replacement_uuid = NULL;
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    TEST_CHECK(declarative_last_desktop_test_layout(51), VIEW_ACCORDION_HORIZONTAL);
    TEST_CHECK(rule_native_generation(), generation + 1);
    TEST_CHECK(startup_rule_move_count, 2);
    TEST_CHECK(startup_rule_focus_count, 1);

    declarative_reload_test_set_reconcile_retry_hook(NULL, NULL);
    declarative_reload_test_teardown(&fixture, &saved);
    TEST_CHECK(declarative_install_test_outstanding_allocations(), 0U);
    TEST_CHECK(declarative_topology_test_outstanding_allocations(), 0U);
})

static bool declarative_reconcile_retry_report(const char *format, const char *payload, void *context)
{
    (void) format;
    struct declarative_reconcile_retry_capture *capture = context;
    ++capture->reports;
    snprintf(capture->payload, sizeof(capture->payload), "%s", payload ? payload : "");
    return true;
}

TEST_FUNC(declarative_modes_runtime_second_topology_gate_and_recovery,
{
    static const char json[] =
        "{\"version\":2,\"modes\":[{\"name\":\"work\",\"spaces\":[{\"match\":{\"index\":1},"
        "\"settings\":{\"window_gap\":9}}]}],\"rules\":[]}";
    struct declarative_reload_fixture fixture = { .json = json, .path = "/tmp/mode-second-gate.jsonc" };
    struct declarative_reload_saved_state saved;
    TEST_CHECK(declarative_reload_test_setup(&fixture, &saved), true);
    if (!g_event_loop.semaphore) return result;
    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    declarative_reload_test_set_message_ops(&ops);
    struct declarative_reconcile_retry_capture capture = { .accept = true };
    declarative_reload_test_set_reconcile_retry_hook(declarative_reconcile_retry_capture_hook, &capture);

    uint64_t sid = 11;
    struct view *view = table_find(&g_space_manager.view, &sid);
    struct window_node *root = view ? view->root : NULL;
    struct bucket **managed_buckets = g_window_manager.managed_window.buckets;
    int managed_count = g_window_manager.managed_window.count;
    struct declarative_runtime_cell ownership = view
        ? view->runtime_ownership[DECLARATIVE_RUNTIME_SPACE_WINDOW_GAP]
        : (struct declarative_runtime_cell) {0};
    struct rule *rules = g_window_manager.rules;
    uint64_t generation = rule_native_generation();
    size_t query_before = fixture.query_calls;
    fixture.mutate_topology_at_call = fixture.topology_calls + 2;
    fixture.mutate_uuid_sid = 11;
    fixture.mutate_uuid = "mode-between-captures";

    struct declarative_mode_worker_context mode = {
        .name = "work", .activate = true, .query_counter = &fixture.query_calls
    };
    TEST_CHECK(declarative_mode_run(&mode), true);
    TEST_CHECK(mode.result, false);
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
    TEST_CHECK(mode.error.code, DECLARATIVE_MODES_ERROR_RECONCILIATION_REQUIRED);
    TEST_CHECK(strcmp(mode.error.detail.message,
                      "mode topology changed during activation; reconciliation is required before retry"), 0);
    TEST_CHECK(mode.query_calls_after, query_before);
    TEST_CHECK(declarative_installed_selected_mode(), NULL);
    TEST_CHECK(view ? view->root : NULL, root);
    TEST_CHECK(g_window_manager.managed_window.buckets, managed_buckets);
    TEST_CHECK(g_window_manager.managed_window.count, managed_count);
    TEST_CHECK(view ? memcmp(&view->runtime_ownership[DECLARATIVE_RUNTIME_SPACE_WINDOW_GAP],
                             &ownership, sizeof(ownership)) : -1, 0);
    TEST_CHECK(g_window_manager.rules, rules);
    TEST_CHECK(rule_native_generation(), generation);

    TEST_CHECK(declarative_reload_test_reconcile_reservation(), 1U);
    fixture.mutate_topology_at_call = 0;
    fixture.topology.replacement_uuid_sid = 0;
    fixture.topology.replacement_uuid = NULL;
    TEST_CHECK(declarative_reload_test_fire_reconcile_retry(), true);
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
    TEST_CHECK(declarative_reload_test_reconcile_reservation(), 0U);

    mode = (struct declarative_mode_worker_context) { .name = "work", .activate = true };
    TEST_CHECK(declarative_mode_run(&mode), true);
    TEST_CHECK(mode.result, true);
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
    TEST_CHECK(strcmp(declarative_installed_selected_mode(), "work"), 0);
    TEST_CHECK(g_window_manager.rules, rules);
    TEST_CHECK(rule_native_generation(), generation);

    declarative_reload_test_set_reconcile_retry_hook(NULL, NULL);
    declarative_reload_test_teardown(&fixture, &saved);
    TEST_CHECK(declarative_install_test_outstanding_allocations(), 0U);
})

TEST_FUNC(declarative_reconcile_failure_class_diagnostics_are_durable_and_exact,
{
    static const char json[] = "{\"version\":2,\"modes\":[],\"rules\":[]}";
    struct declarative_reload_fixture fixture = { .json = json, .path = "/tmp/reconcile-diagnostics.jsonc" };
    struct declarative_reload_saved_state saved;
    TEST_CHECK(declarative_reload_test_setup(&fixture, &saved), true);
    if (!g_event_loop.semaphore) return result;
    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    struct declarative_reconcile_diagnostic_context check = { .test_ops = &ops };

    fixture.topology.fail_copy_query = fixture.topology.query_count + 1;
    TEST_CHECK(declarative_reconcile_diagnostic_run(&check), true);
    TEST_CHECK(check.outcome, DECLARATIVE_RECONCILE_TRANSIENT_FAILURE);
    TEST_CHECK(strcmp(check.diagnostic, "strict topology capture failed"), 0);
    fixture.topology.fail_copy_query = 0;

    declarative_install_test_fail_allocation_at(1);
    TEST_CHECK(declarative_reconcile_diagnostic_run(&check), true);
    TEST_CHECK(check.outcome, DECLARATIVE_RECONCILE_TRANSIENT_FAILURE);
    TEST_CHECK(strcmp(check.diagnostic, "Space target allocation failed"), 0);
    declarative_install_test_fail_allocation_at(0);

    fixture.query_fail = true;
    TEST_CHECK(declarative_reconcile_diagnostic_run(&check), true);
    TEST_CHECK(check.outcome, DECLARATIVE_RECONCILE_TRANSIENT_FAILURE);
    TEST_CHECK(strcmp(check.diagnostic, "Space reconciliation resource is temporarily unavailable"), 0);
    fixture.query_fail = false;

    uint64_t missing_sid = 21;
    struct view *missing = table_find(&g_space_manager.view, &missing_sid);
    table_remove(&g_space_manager.view, &missing_sid);
    TEST_CHECK(missing != NULL, true);
    TEST_CHECK(declarative_reconcile_diagnostic_run(&check), true);
    TEST_CHECK(check.outcome, DECLARATIVE_RECONCILE_TRANSIENT_FAILURE);
    TEST_CHECK(strcmp(check.diagnostic, "topology settling: captured Space has no installed view"), 0);
    if (missing) table_add(&g_space_manager.view, &missing_sid, missing);

    declarative_reload_test_teardown(&fixture, &saved);
    TEST_CHECK(declarative_install_test_outstanding_allocations(), 0U);
})

TEST_FUNC(declarative_reconcile_second_topology_gate_and_recovery,
{
    static const char json[] =
        "{\"version\":2,\"spaces\":[{\"match\":{\"index\":1},\"settings\":{\"window_gap\":7}}],\"rules\":[]}";
    struct declarative_reload_fixture fixture = { .json = json, .path = "/tmp/reconcile-second-gate.jsonc" };
    struct declarative_reload_saved_state saved;
    TEST_CHECK(declarative_reload_test_setup(&fixture, &saved), true);
    if (!g_event_loop.semaphore) return result;
    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    declarative_reload_test_set_message_ops(&ops);
    struct declarative_reconcile_retry_capture capture = { .accept = true };
    declarative_reload_test_set_reconcile_retry_hook(declarative_reconcile_retry_capture_hook, &capture);

    uint64_t sid = 11;
    struct view *view = table_find(&g_space_manager.view, &sid);
    struct window_node *root = view ? view->root : NULL;
    struct bucket **managed_buckets = g_window_manager.managed_window.buckets;
    int managed_count = g_window_manager.managed_window.count;
    uint64_t installed_fingerprint = declarative_installed.topology.fingerprint;
    struct rule_fold_context *fold_context = declarative_installed.fold_context;
    size_t query_before = fixture.query_calls;
    fixture.mutate_topology_at_call = fixture.topology_calls + 2;
    fixture.mutate_uuid_sid = 11;
    fixture.mutate_uuid = "between-captures";

    declarative_configuration_request_reconcile();
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
    TEST_CHECK(fixture.query_calls, query_before);
    TEST_CHECK(view ? view->root : NULL, root);
    TEST_CHECK(g_window_manager.managed_window.buckets, managed_buckets);
    TEST_CHECK(g_window_manager.managed_window.count, managed_count);
    TEST_CHECK(declarative_installed.topology.fingerprint, installed_fingerprint);
    TEST_CHECK(declarative_installed.fold_context, fold_context);
    TEST_CHECK(declarative_reload_test_reconcile_reservation(), 1U);
    TEST_CHECK(declarative_reload_test_reconcile_retry_waiting(), true);
    TEST_CHECK(capture.count, 1U);
    char diagnostic[160];
    declarative_reload_test_reconcile_diagnostic(diagnostic, sizeof(diagnostic));
    TEST_CHECK(strcmp(diagnostic, "topology changed during reconciliation"), 0);

    fixture.mutate_topology_at_call = 0;
    fixture.topology.replacement_uuid_sid = 0;
    fixture.topology.replacement_uuid = NULL;
    TEST_CHECK(declarative_reload_test_fire_reconcile_retry(), true);
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
    TEST_CHECK(declarative_reload_test_reconcile_reservation(), 0U);
    TEST_CHECK(fixture.query_calls > query_before, true);

    declarative_reload_test_set_reconcile_retry_hook(NULL, NULL);
    declarative_reload_test_teardown(&fixture, &saved);
    TEST_CHECK(declarative_install_test_outstanding_allocations(), 0U);
})

TEST_FUNC(declarative_modes_runtime_allocation_failure_publication_matrix,
{
    static const char json[] =
        "{\"version\":2,\"modes\":[{\"name\":\"work\",\"spaces\":[{\"match\":{\"index\":1},"
        "\"settings\":{\"window_gap\":9}}]}],\"rules\":[]}";
    struct declarative_reload_fixture fixture = { .json = json, .path = "/tmp/mode-allocation.jsonc" };
    struct declarative_reload_saved_state saved;
    TEST_CHECK(declarative_reload_test_setup(&fixture, &saved), true);
    if (!g_event_loop.semaphore) return result;
    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    declarative_reload_test_set_message_ops(&ops);
    uint64_t sid = 11;
    struct view *view = table_find(&g_space_manager.view, &sid);
    struct window_node *root = view ? view->root : NULL;
    struct rule *rules = g_window_manager.rules;
    uint64_t generation = rule_native_generation();

    declarative_install_test_fail_allocation_at(0);
    declarative_space_test_fail_allocation_at(0);
    struct declarative_mode_worker_context baseline = { .name = "work", .activate = true };
    TEST_CHECK(declarative_mode_run(&baseline), true);
    TEST_CHECK(baseline.result, true);
    size_t install_allocations = baseline.install_allocations;
    size_t space_allocations = baseline.space_allocations;
    struct declarative_mode_worker_context deactivate = { .activate = false };
    TEST_CHECK(declarative_mode_run(&deactivate), true);
    TEST_CHECK(deactivate.result, true);
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
    root = view ? view->root : NULL;

    for (size_t ordinal = 1; ordinal <= install_allocations; ++ordinal) {
        declarative_install_test_fail_allocation_at(ordinal);
        declarative_space_test_fail_allocation_at(0);
        struct declarative_mode_worker_context attempt = { .name = "work", .activate = true };
        TEST_CHECK(declarative_mode_run(&attempt), true);
        TEST_CHECK(attempt.result, false);
        TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
        TEST_CHECK(declarative_installed_selected_mode(), NULL);
        TEST_CHECK(view ? view->root : NULL, root);
        TEST_CHECK(g_window_manager.rules, rules);
        TEST_CHECK(rule_native_generation(), generation);
        declarative_install_test_fail_allocation_at(0);
    }
    declarative_install_test_fail_allocation_at(0);
    for (size_t ordinal = 1; ordinal <= space_allocations; ++ordinal) {
        declarative_space_test_fail_allocation_at(ordinal);
        struct declarative_mode_worker_context attempt = { .name = "work", .activate = true };
        TEST_CHECK(declarative_mode_run(&attempt), true);
        TEST_CHECK(attempt.result, false);
        TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
        TEST_CHECK(declarative_installed_selected_mode(), NULL);
        TEST_CHECK(view ? view->root : NULL, root);
        TEST_CHECK(g_window_manager.rules, rules);
        TEST_CHECK(rule_native_generation(), generation);
        declarative_space_test_fail_allocation_at(0);
    }
    declarative_space_test_fail_allocation_at(0);
    declarative_install_test_fail_allocation_at(0);
    declarative_reload_test_teardown(&fixture, &saved);
    TEST_CHECK(declarative_install_test_outstanding_allocations(), 0U);
    TEST_CHECK(declarative_space_test_outstanding_allocations(), 0U);
})

TEST_FUNC(declarative_reconcile_retry_backoff_terminal_and_recovery,
{
    static const char json[] = "{\"version\":2,\"modes\":[{\"name\":\"work\",\"spaces\":[]}],\"rules\":[]}";
    struct declarative_reload_fixture fixture = { .json = json, .path = "/tmp/reconcile-retry.jsonc" };
    struct declarative_reload_saved_state saved;
    TEST_CHECK(declarative_reload_test_setup(&fixture, &saved), true);
    if (!g_event_loop.semaphore) return result;
    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    declarative_reload_test_set_message_ops(&ops);
    struct declarative_reconcile_retry_capture capture = { .accept = true };
    declarative_reload_test_set_reconcile_retry_hook(declarative_reconcile_retry_capture_hook, &capture);
    struct declarative_reporter_test_sinks sinks = {
        .unified_log = declarative_reconcile_retry_report, .context = &capture
    };
    declarative_reporter_test_set_sinks(&sinks);

    fixture.query_fail = true;
    declarative_configuration_request_reconcile();
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
    TEST_CHECK(declarative_reload_test_reconcile_reservation(), 1U);
    TEST_CHECK(declarative_reload_test_reconcile_retry_waiting(), true);
    TEST_CHECK(declarative_reload_test_reconcile_retry_attempt(), 1U);
    TEST_CHECK(capture.count, 1U);
    TEST_CHECK(capture.delays[0], 50ULL);
    char diagnostic[160];
    declarative_reload_test_reconcile_diagnostic(diagnostic, sizeof(diagnostic));
    TEST_CHECK(strcmp(diagnostic, "Space reconciliation resource is temporarily unavailable"), 0);
    /* Off-worker helpers reject without consuming the event-owned reservation. */
    TEST_CHECK(declarative_configuration_reconcile(), false);
    TEST_CHECK(declarative_configuration_reconcile_event(declarative_reload_test_reconcile_token()), false);
    TEST_CHECK(declarative_reload_test_reconcile_reservation(), 1U);
    declarative_configuration_request_reconcile();
    TEST_CHECK(capture.count, 1U);

    fixture.query_fail = false;
    TEST_CHECK(declarative_reload_test_fire_reconcile_retry(), true);
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
    TEST_CHECK(declarative_reload_test_reconcile_reservation(), 0U);
    TEST_CHECK(declarative_reload_test_reconcile_retry_attempt(), 0U);
    TEST_CHECK(declarative_reload_test_reconcile_retry_waiting(), false);

    fixture.query_fail = true;
    capture.count = 0;
    declarative_configuration_request_reconcile();
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
    for (int retry = 0; retry < 7; ++retry) {
        TEST_CHECK(declarative_reload_test_fire_reconcile_retry(), true);
        TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
    }
    TEST_CHECK(capture.count, 7U);
    TEST_CHECK(capture.delays[0], 50ULL);
    TEST_CHECK(capture.delays[1], 100ULL);
    TEST_CHECK(capture.delays[2], 200ULL);
    TEST_CHECK(capture.delays[3], 400ULL);
    TEST_CHECK(capture.delays[4], 800ULL);
    TEST_CHECK(capture.delays[5], 1600ULL);
    TEST_CHECK(capture.delays[6], 3200ULL);
    TEST_CHECK(declarative_reload_test_reconcile_reservation(), 0U);
    TEST_CHECK(capture.reports > 0, true);
    TEST_CHECK(strstr(capture.payload,
                      "reconciliation retry/backoff exhausted: Space reconciliation resource is temporarily unavailable") != NULL, true);

    /* Invalid installed selection is terminal and reported without retry. */
    fixture.query_fail = false;
    capture.count = capture.reports = 0;
    capture.payload[0] = '\0';
    char *selected = declarative_installed.selected_mode;
    declarative_installed.selected_mode = "missing";
    declarative_configuration_request_reconcile();
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
    TEST_CHECK(declarative_reload_test_reconcile_reservation(), 0U);
    TEST_CHECK(capture.count, 0U);
    TEST_CHECK(capture.reports, 1U);
    TEST_CHECK(strstr(capture.payload,
                      "terminal reconciliation failure: explicitly selected mode is not declared") != NULL, true);
    declarative_installed.selected_mode = selected;

    /* Scheduler rejection models shutdown: ownership is released without a late post. */
    fixture.query_fail = true;
    capture.accept = false;
    capture.payload[0] = '\0';
    declarative_configuration_request_reconcile();
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, declarative_reload_barrier, NULL), true);
    TEST_CHECK(declarative_reload_test_reconcile_reservation(), 0U);
    TEST_CHECK(declarative_reload_test_reconcile_retry_waiting(), false);
    TEST_CHECK(strstr(capture.payload,
                      "reconciliation retry/backoff scheduling rejected: Space reconciliation resource is temporarily unavailable") != NULL, true);

    declarative_reporter_test_reset();
    declarative_reload_test_set_reconcile_retry_hook(NULL, NULL);
    declarative_reload_test_teardown(&fixture, &saved);
    TEST_CHECK(declarative_install_test_outstanding_allocations(), 0U);
})

TEST_FUNC(declarative_reload_generation_zero_rediscovers_then_pins_installed_path,
{
    static const char candidate_json[] =
        "{\"version\":1,\"config\":{\"window_gap\":13},\"rules\":[]}";
    struct declarative_reload_fixture fixture = {
        .json = candidate_json, .path = "/tmp/xdg/yabai/yabai.jsonc"
    };
    struct declarative_reload_saved_state saved;
    TEST_CHECK(declarative_reload_test_setup(&fixture, &saved), true);
    if (!g_event_loop.semaphore) return result;

    char old_cwd[PATH_MAX] = {0};
    TEST_CHECK(getcwd(old_cwd, sizeof(old_cwd)) != NULL, true);
    const char *old_xdg_value = getenv("XDG_CONFIG_HOME");
    const char *old_home_value = getenv("HOME");
    char *old_xdg = old_xdg_value ? strdup(old_xdg_value) : NULL;
    char *old_home = old_home_value ? strdup(old_home_value) : NULL;
    setenv("XDG_CONFIG_HOME", "/tmp/xdg", 1);
    setenv("HOME", "/tmp/home-a", 1);

    declarative_install_test_set_generation(0);
    struct declarative_reload_test_ops ops = declarative_reload_test_ops(&fixture);
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    TEST_CHECK(fixture.observed_installed_path_present, false);
    TEST_CHECK(strcmp(fixture.observed_xdg, "/tmp/xdg"), 0);
    TEST_CHECK(strcmp(fixture.observed_home, "/tmp/home-a"), 0);
    TEST_CHECK(declarative_installed.generation, 1ULL);
    TEST_CHECK(strcmp(declarative_installed.path, "/tmp/xdg/yabai/yabai.jsonc"), 0);

    fixture.path = "/tmp/xdg/yabai/yabai.jsonc";
    setenv("XDG_CONFIG_HOME", "/tmp/other-xdg", 1);
    setenv("HOME", "/tmp/home-b", 1);
    chdir("/tmp");
    TEST_CHECK(declarative_reload_run(&ops, NULL), true);
    TEST_CHECK(fixture.observed_installed_path_present, true);
    TEST_CHECK(strcmp(fixture.observed_installed_path, "/tmp/xdg/yabai/yabai.jsonc"), 0);
    TEST_CHECK(declarative_installed.generation, 2ULL);

    if (old_cwd[0]) chdir(old_cwd);
    if (old_xdg) { setenv("XDG_CONFIG_HOME", old_xdg, 1); free(old_xdg); }
    else unsetenv("XDG_CONFIG_HOME");
    if (old_home) { setenv("HOME", old_home, 1); free(old_home); }
    else unsetenv("HOME");
    declarative_reload_test_teardown(&fixture, &saved);
    TEST_CHECK(declarative_install_test_outstanding_allocations(), 0U);
});
