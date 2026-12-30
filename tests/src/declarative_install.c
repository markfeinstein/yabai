static size_t declarative_install_test_success_allocations;
static size_t declarative_install_test_mutex_init_calls;
static size_t declarative_install_test_mutex_destroy_calls;

static int declarative_install_test_mutex_init_counting(pthread_mutex_t *mutex,
                                                        const pthread_mutexattr_t *attributes)
{
    ++declarative_install_test_mutex_init_calls;
    return pthread_mutex_init(mutex, attributes);
}

static int declarative_install_test_mutex_init_failure(pthread_mutex_t *mutex,
                                                       const pthread_mutexattr_t *attributes)
{
    (void) mutex;
    (void) attributes;
    ++declarative_install_test_mutex_init_calls;
    return EAGAIN;
}

static int declarative_install_test_mutex_init_unexpected(pthread_mutex_t *mutex,
                                                          const pthread_mutexattr_t *attributes)
{
    (void) mutex;
    (void) attributes;
    ++declarative_install_test_mutex_init_calls;
    return EBUSY;
}

static int declarative_install_test_mutex_destroy_counting(pthread_mutex_t *mutex)
{
    ++declarative_install_test_mutex_destroy_calls;
    return pthread_mutex_destroy(mutex);
}

#define DECLARATIVE_INSTALL_TEST_WINDOW_MANAGER_FIELD_LIST(X) \
    X(AXUIElementRef, system_element) \
    X(struct table, application) \
    X(struct table, window) \
    X(struct table, managed_window) \
    X(struct table, window_lost_focused_event) \
    X(struct table, application_lost_front_switched_event) \
    X(struct table, window_animations_table) \
    X(struct table, insert_feedback) \
    X(struct rule *, rules) \
    X(struct application **, applications_to_refresh) \
    X(int, application_refresh_cursor) \
    X(uint32_t, focused_window_id) \
    X(ProcessSerialNumber, focused_window_psn) \
    X(uint32_t, last_window_id) \
    X(bool, enable_mff) \
    X(bool, focus_wrap) \
    X(bool, disable_management) \
    X(bool, disable_window_sublayer_auto) \
    X(enum ffm_mode, configured_ffm_mode) \
    X(ffm_atomic_mode, effective_ffm_mode) \
    X(uint32_t, ffm_menu_suspend_count) \
    X(enum purify_mode, purify_mode) \
    X(enum window_origin_mode, window_origin_mode) \
    X(enum window_focus_fallback, window_focus_fallback) \
    X(bool, enable_window_opacity) \
    X(float, menubar_opacity) \
    X(float, active_window_opacity) \
    X(float, normal_window_opacity) \
    X(float, inactive_window_dim) \
    X(float, inactive_window_opacity) \
    X(float, window_opacity_duration) \
    X(float, window_animation_duration) \
    X(int, window_animation_easing) \
    X(bool, enable_active_window_highlight) \
    X(struct rgba_color, active_window_highlight_color) \
    X(float, active_window_highlight_radius) \
    X(float, active_window_highlight_width) \
    X(struct active_window_highlight, active_window_highlight) \
    X(struct rgba_color, insert_feedback_color) \
    X(float, insert_feedback_radius) \
    X(float, insert_feedback_width) \
    X(struct scratchpad *, scratchpad_window)

struct declarative_install_test_window_manager_state
{
#define DECLARATIVE_INSTALL_TEST_DECLARE(type, name) type name;
    DECLARATIVE_INSTALL_TEST_WINDOW_MANAGER_FIELD_LIST(DECLARATIVE_INSTALL_TEST_DECLARE)
#undef DECLARATIVE_INSTALL_TEST_DECLARE
};

static struct declarative_install_test_window_manager_state
    declarative_install_test_window_manager_capture(const struct window_manager *wm)
{
    struct declarative_install_test_window_manager_state state = {0};
#define DECLARATIVE_INSTALL_TEST_CAPTURE(type, name) state.name = wm->name;
    DECLARATIVE_INSTALL_TEST_WINDOW_MANAGER_FIELD_LIST(DECLARATIVE_INSTALL_TEST_CAPTURE)
#undef DECLARATIVE_INSTALL_TEST_CAPTURE
    return state;
}

static void declarative_install_test_window_manager_clear_nonmutex(struct window_manager *wm)
{
#define DECLARATIVE_INSTALL_TEST_CLEAR(type, name) wm->name = (type) {0};
    DECLARATIVE_INSTALL_TEST_WINDOW_MANAGER_FIELD_LIST(DECLARATIVE_INSTALL_TEST_CLEAR)
#undef DECLARATIVE_INSTALL_TEST_CLEAR
}

static void declarative_install_test_window_manager_restore(
    struct window_manager *wm, const struct declarative_install_test_window_manager_state *state)
{
#define DECLARATIVE_INSTALL_TEST_RESTORE(type, name) wm->name = state->name;
    DECLARATIVE_INSTALL_TEST_WINDOW_MANAGER_FIELD_LIST(DECLARATIVE_INSTALL_TEST_RESTORE)
#undef DECLARATIVE_INSTALL_TEST_RESTORE
}

struct declarative_install_test_context
{
    struct declarative_startup_state *startup;
    const struct declarative_topology_capture_ops *ops;
};

static bool declarative_install_test_bootstrap(void *context)
{
    struct declarative_install_test_context *test = context;
    return declarative_startup_install(test->startup, test->ops);
}

static CFStringRef declarative_install_test_copy_space_uuid(uint64_t sid, void *context)
{
    (void) context;
    char uuid[64];
    snprintf(uuid, sizeof(uuid), "created-space-%llu", (unsigned long long) sid);
    return CFStringCreateWithCString(NULL, uuid, kCFStringEncodingUTF8);
}

static bool declarative_install_test_space_is_user(uint64_t sid, void *context)
{
    (void) sid;
    (void) context;
    return true;
}

static void declarative_install_test_update_created_view(struct view *view, void *context)
{
    (void) context;
    view->root->area = (struct area) { .x = 10.0f, .y = 20.0f, .w = 800.0f, .h = 600.0f };
}

static bool declarative_install_test_candidate_value_applied(
    const struct declarative_startup_bundle *bundle, enum declarative_config_id id,
    const struct declarative_value *value)
{
    switch (id) {
    case DECLARATIVE_CONFIG_DEBUG_OUTPUT: return bundle->verbose == value->boolean;
    case DECLARATIVE_CONFIG_MFF: return bundle->window_manager.enable_mff == value->boolean;
    case DECLARATIVE_CONFIG_FOCUS_WRAP: return bundle->window_manager.focus_wrap == value->boolean;
    case DECLARATIVE_CONFIG_MANAGE: return bundle->window_manager.disable_management == !value->boolean;
    case DECLARATIVE_CONFIG_WINDOW_SUBLAYER_AUTO: return bundle->window_manager.disable_window_sublayer_auto == !value->boolean;
    case DECLARATIVE_CONFIG_FFM: return (int) bundle->window_manager.configured_ffm_mode == value->enumeration;
    case DECLARATIVE_CONFIG_DISPLAY_ORDER: return (int) bundle->display_manager.order == value->enumeration;
    case DECLARATIVE_CONFIG_WINDOW_ORIGIN: return (int) bundle->window_manager.window_origin_mode == value->enumeration;
    case DECLARATIVE_CONFIG_WINDOW_FOCUS_FALLBACK: return (int) bundle->window_manager.window_focus_fallback == value->enumeration;
    case DECLARATIVE_CONFIG_WINDOW_PLACEMENT: return (int) bundle->space_manager.window_placement == value->enumeration;
    case DECLARATIVE_CONFIG_WINDOW_INSERT_POINT: return (int) bundle->space_manager.window_insertion_point == value->enumeration;
    case DECLARATIVE_CONFIG_SPLIT_OVERFLOW: return (int) bundle->space_manager.split_overflow == value->enumeration;
    case DECLARATIVE_CONFIG_MINIMUM_TILE_WIDTH: return bundle->space_manager.minimum_tile_width == value->integer;
    case DECLARATIVE_CONFIG_MINIMUM_TILE_HEIGHT: return bundle->space_manager.minimum_tile_height == value->integer;
    case DECLARATIVE_CONFIG_WINDOW_ZOOM_PERSIST: return bundle->space_manager.window_zoom_persist == value->boolean;
    case DECLARATIVE_CONFIG_DIRECT_SPACE_SWITCH: return bundle->space_manager.direct_space_switch == value->boolean;
    case DECLARATIVE_CONFIG_SKIP_SPACE_ANIMATION: return bundle->space_manager.skip_window_focus_animation == value->boolean;
    case DECLARATIVE_CONFIG_OPACITY: return bundle->window_manager.enable_window_opacity == value->boolean;
    case DECLARATIVE_CONFIG_OPACITY_DURATION: return bundle->window_manager.window_opacity_duration == value->real;
    case DECLARATIVE_CONFIG_ANIMATION_DURATION: return bundle->window_manager.window_animation_duration == value->real;
    case DECLARATIVE_CONFIG_ANIMATION_EASING: return bundle->window_manager.window_animation_easing == value->enumeration;
    case DECLARATIVE_CONFIG_SHADOW: return (int) bundle->window_manager.purify_mode == value->enumeration;
    case DECLARATIVE_CONFIG_MENUBAR: return (int) bundle->menu_settings.enabled == value->enumeration;
    case DECLARATIVE_CONFIG_MENUBAR_INTERFACE: return (int) bundle->menu_settings.interface == value->enumeration;
    case DECLARATIVE_CONFIG_MENUBAR_STYLE: return (int) bundle->menu_settings.style == value->enumeration;
    case DECLARATIVE_CONFIG_MENUBAR_SPACE_FILTER: return (int) bundle->menu_settings.space_filter == value->enumeration;
    case DECLARATIVE_CONFIG_INACTIVE_WINDOW_DIM: return bundle->window_manager.inactive_window_dim == value->real;
    case DECLARATIVE_CONFIG_INACTIVE_WINDOW_OPACITY: return bundle->window_manager.inactive_window_opacity == value->real;
    case DECLARATIVE_CONFIG_MENUBAR_OPACITY: return bundle->window_manager.menubar_opacity == value->real;
    case DECLARATIVE_CONFIG_ACTIVE_WINDOW_OPACITY: return bundle->window_manager.active_window_opacity == value->real;
    case DECLARATIVE_CONFIG_NORMAL_WINDOW_OPACITY: return bundle->window_manager.normal_window_opacity == value->real;
    case DECLARATIVE_CONFIG_ACTIVE_WINDOW_HIGHLIGHT: return bundle->window_manager.enable_active_window_highlight == value->boolean;
    case DECLARATIVE_CONFIG_ACTIVE_WINDOW_HIGHLIGHT_COLOR: return bundle->window_manager.active_window_highlight_color.p == value->u32;
    case DECLARATIVE_CONFIG_ACTIVE_WINDOW_HIGHLIGHT_RADIUS: return bundle->window_manager.active_window_highlight_radius == value->real;
    case DECLARATIVE_CONFIG_ACTIVE_WINDOW_HIGHLIGHT_WIDTH: return bundle->window_manager.active_window_highlight_width == value->real;
    case DECLARATIVE_CONFIG_INSERT_FEEDBACK_COLOR: return bundle->window_manager.insert_feedback_color.p == value->u32;
    case DECLARATIVE_CONFIG_INSERT_FEEDBACK_RADIUS: return bundle->window_manager.insert_feedback_radius == value->real;
    case DECLARATIVE_CONFIG_INSERT_FEEDBACK_WIDTH: return bundle->window_manager.insert_feedback_width == value->real;
    case DECLARATIVE_CONFIG_TOP_PADDING: return bundle->space_manager.top_padding == value->integer;
    case DECLARATIVE_CONFIG_BOTTOM_PADDING: return bundle->space_manager.bottom_padding == value->integer;
    case DECLARATIVE_CONFIG_LEFT_PADDING: return bundle->space_manager.left_padding == value->integer;
    case DECLARATIVE_CONFIG_RIGHT_PADDING: return bundle->space_manager.right_padding == value->integer;
    case DECLARATIVE_CONFIG_WINDOW_GAP: return bundle->space_manager.window_gap == value->integer;
    case DECLARATIVE_CONFIG_ACCORDION_PADDING: return bundle->space_manager.accordion_padding == value->integer;
    case DECLARATIVE_CONFIG_TRACK_LIMIT: return bundle->space_manager.tracks.limit == value->integer;
    case DECLARATIVE_CONFIG_TRACK_WEIGHTS:
        return memcmp(bundle->space_manager.tracks.weights.values, value->track_weights->values,
                      sizeof(value->track_weights->values)) == 0;
    case DECLARATIVE_CONFIG_SINGLE_WINDOW_MAX_WIDTH: return bundle->space_manager.single_window_max_width == value->integer;
    case DECLARATIVE_CONFIG_SINGLE_WINDOW_MIN_WIDTH: return bundle->space_manager.single_window_min_width == value->integer;
    case DECLARATIVE_CONFIG_SINGLE_WINDOW_WIDTH_RATIO: return bundle->space_manager.single_window_width_ratio == value->real;
    case DECLARATIVE_CONFIG_LAYOUT: return (int) bundle->space_manager.layout == value->enumeration;
    case DECLARATIVE_CONFIG_SPLIT_RATIO: return bundle->space_manager.split_ratio == value->real;
    case DECLARATIVE_CONFIG_SPLIT_TYPE: return (int) bundle->space_manager.split_type == value->enumeration;
    case DECLARATIVE_CONFIG_AUTO_BALANCE: return bundle->space_manager.auto_balance == value->u32;
    case DECLARATIVE_CONFIG_NATIVE_EDGE_RESIZE: return bundle->mouse_state.native_edge_resize == value->boolean;
    case DECLARATIVE_CONFIG_MOUSE_BSP_LIVE_RESIZE: return bundle->mouse_state.bsp_live_resize == value->boolean;
    case DECLARATIVE_CONFIG_MOUSE_MOD: return bundle->mouse_state.modifier == value->enumeration;
    case DECLARATIVE_CONFIG_MOUSE_ACTION1: return (int) bundle->mouse_state.action1 == value->enumeration;
    case DECLARATIVE_CONFIG_MOUSE_ACTION2: return (int) bundle->mouse_state.action2 == value->enumeration;
    case DECLARATIVE_CONFIG_MOUSE_DROP_ACTION: return (int) bundle->mouse_state.drop_action == value->enumeration;
    case DECLARATIVE_CONFIG_EXTERNAL_BAR:
        return (int) bundle->display_manager.mode == value->external_bar.mode &&
               bundle->display_manager.top_padding == value->external_bar.top_padding &&
               bundle->display_manager.bottom_padding == value->external_bar.bottom_padding;
    default: return false;
    }
}

TEST_FUNC(declarative_startup_install_candidate_mapping_covers_all_settings,
{
    struct declarative_startup_bundle defaults = {0};
    TEST_CHECK(defaults.window_manager.window_focus_fallback, WINDOW_FOCUS_FALLBACK_OFF);
    for (int id = 0; id < DECLARATIVE_CONFIG_COUNT; ++id) {
        struct declarative_startup_bundle bundle = {0};
        struct declarative_value value = { .present = true };
        struct view_track_weights weights = { .values = { 2, 1 } };
        switch (declarative_config_descriptors[id].kind) {
        case DECLARATIVE_VALUE_BOOL: value.boolean = true; break;
        case DECLARATIVE_VALUE_INT: value.integer = 7; break;
        case DECLARATIVE_VALUE_UINT: value.u32 = 7; break;
        case DECLARATIVE_VALUE_FLOAT: value.real = 0.25f; break;
        case DECLARATIVE_VALUE_ENUM: value.enumeration = 1; break;
        case DECLARATIVE_VALUE_TRACK_WEIGHTS: value.track_weights = &weights; break;
        case DECLARATIVE_VALUE_STRUCTURED:
            value.external_bar = (struct declarative_external_bar) {
                .mode = EXTERNAL_BAR_MAIN, .top_padding = 7, .bottom_padding = 3
            };
            break;
        }
        declarative_install_apply_candidate_value(&bundle, id, &value);
        TEST_CHECK(declarative_install_test_candidate_value_applied(&bundle, id, &value), true);
    }
});

static struct declarative_config_model *declarative_install_test_unavailable_model(void)
{
    static const char json[] =
        "{\"version\":1,\"spaces\":[{\"match\":{\"index\":9},\"settings\":{\"top_padding\":777}}],"
        "\"rules\":["
        "{\"label\":\"future-a\",\"match\":{\"app\":{\"pattern\":\"^FutureA$\"}},"
        "\"effects\":{\"space\":{\"index\":9},\"follow\":true,\"manage\":true}},"
        "{\"label\":\"future-b\",\"match\":{\"app\":{\"pattern\":\"^FutureB$\"}},"
        "\"effects\":{\"space\":{\"index\":10},\"sticky\":true}},"
        "{\"label\":\"future-uuid\",\"match\":{\"app\":{\"pattern\":\"^FutureUuid$\"}},"
        "\"effects\":{\"space\":{\"uuid\":\"missing-space\"},\"follow\":true}}]}";
    struct declarative_config_model *model = NULL;
    struct declarative_error error = {0};
    if (!declarative_config_parse_bytes((const uint8_t *) json, strlen(json),
                                        "/tmp/install-unavailable.jsonc", &model, &error)) return NULL;
    return model;
}

static struct declarative_config_model *declarative_install_test_model(void)
{
    static const char json[] =
        "{\"version\":2,\"config\":{\"layout\":\"bsp\",\"window_gap\":9,\"single_window_max_width\":1800,\"single_window_min_width\":1200,\"single_window_width_ratio\":0.9,\"focus_follows_mouse\":\"autofocus\","
        "\"window_focus_fallback\":\"recent\",\"menubar\":\"on\",\"menubar_interface\":\"panel\",\"menubar_style\":\"expanded\",\"menubar_space_filter\":\"all\"},"
        "\"modes\":[{\"name\":\"startup\",\"spaces\":[]}],\"active_mode\":\"startup\","
        "\"spaces\":[{\"match\":{\"index\":2},\"settings\":{\"layout\":\"accordion_vertical\","
        "\"top_padding\":1,\"bottom_padding\":2,\"left_padding\":3,\"right_padding\":4,"
        "\"window_gap\":5,\"accordion_padding\":27,\"single_window_max_width\":1400,\"single_window_min_width\":1000,\"single_window_width_ratio\":0.75,\"split_type\":\"horizontal\",\"auto_balance\":\"x-axis\"}}],"
        "\"rules\":[{\"label\":\"native-once\",\"one_shot\":true,\"match\":{\"app\":{\"pattern\":\"^App$\"}},"
        "\"effects\":{\"display\":{\"index\":1},\"manage\":true}}]}";
    struct declarative_config_model *model = NULL;
    struct declarative_error error = {0};
    if (!declarative_config_parse_bytes((const uint8_t *) json, strlen(json), "/tmp/install.jsonc", &model, &error)) return NULL;
    return model;
}

TEST_FUNC(declarative_startup_install_retains_unavailable_rules_and_dormant_policy,
{
    struct event_loop saved_event_loop = g_event_loop;
    struct declarative_install_test_window_manager_state saved_window_manager =
        declarative_install_test_window_manager_capture(&g_window_manager);
    struct space_manager saved_space_manager = g_space_manager;
    struct display_manager saved_display_manager = g_display_manager;
    struct mouse_state saved_mouse_state = g_mouse_state;
    struct menu_bar_manager_state saved_menu_manager = g_menu_bar_manager;

    g_event_loop = (struct event_loop) {0};
    declarative_install_test_window_manager_clear_nonmutex(&g_window_manager);
    g_space_manager = (struct space_manager) {0};
    g_display_manager = (struct display_manager) {0};
    g_mouse_state = (struct mouse_state) { .modifier = MOUSE_MOD_FN };
    g_menu_bar_manager = (struct menu_bar_manager_state) { .initialized = true };
    menu_bar_manager_startup_staging_open();
    declarative_install_test_reset();

    struct declarative_topology_fixture fixture;
    /* The two initial observations disagree; subsequent observations settle. */
    declarative_topology_test_fixture_init(&fixture, true);
    struct declarative_topology_capture_ops ops = declarative_topology_test_ops(&fixture);
    struct declarative_startup_state startup = {
        .model = declarative_install_test_unavailable_model(), .present = true
    };
    snprintf(startup.path, sizeof(startup.path), "%s", "/tmp/install-unavailable.jsonc");
    struct declarative_install_test_context context = { .startup = &startup, .ops = &ops };
    TEST_CHECK(startup.model != NULL, true);
    TEST_CHECK(event_loop_begin_bootstrap(&g_event_loop, declarative_install_test_bootstrap, &context), true);

    TEST_CHECK(declarative_installed_generation(), 1ULL);
    TEST_CHECK(declarative_installed_model() != NULL, true);
    TEST_CHECK(declarative_installed_model()->rule_count, 3ULL);
    TEST_CHECK(declarative_installed_model()->rules[0].space_index, 9);
    TEST_CHECK(declarative_installed_model()->rules[1].space_index, 10);
    TEST_CHECK_STRING(declarative_installed_model()->rules[2].space_uuid, "missing-space");
    TEST_CHECK(rule_native_prefix_length(), 3U);
    TEST_CHECK(buf_len(g_window_manager.rules), 3);
    TEST_CHECK(g_window_manager.rules[0].source_rule_index, 0U);
    TEST_CHECK(g_window_manager.rules[1].source_rule_index, 1U);
    TEST_CHECK(strcmp(g_window_manager.rules[0].label, "future-a"), 0);
    TEST_CHECK(strcmp(g_window_manager.rules[1].label, "future-b"), 0);
    TEST_CHECK(g_window_manager.rules[0].target_unavailable, true);
    TEST_CHECK(g_window_manager.rules[1].target_unavailable, true);
    TEST_CHECK(rule_native_label_is_protected("future-a"), true);
    TEST_CHECK(rule_native_label_is_protected("future-b"), true);
    TEST_CHECK(rule_native_label_is_protected("future-uuid"), true);
    TEST_CHECK(g_window_manager.rules[2].space_by_uuid, true);
    struct rule_effects effects = {0};
    TEST_CHECK(rule_combine_rule_effects(&g_window_manager.rules[2], &effects, NULL),
               RULE_FOLD_WARNING_NEWLY_REQUIRED);
    TEST_CHECK(effects.sid, 0ULL);
    TEST_CHECK(rule_effects_check_flag(&effects, RULE_FOLLOW_SPACE), false);
    TEST_CHECK(fixture.observation, 4);
    TEST_CHECK_STRING(g_display_manager.current_display_uuid, "display-a");
    TEST_CHECK_STRING(g_display_manager.last_display_uuid, "display-a");
    uint64_t current_sids[] = { 11, 12, 22 };
    for (size_t i = 0; i < array_count(current_sids); ++i) {
        struct view *view = table_find(&g_space_manager.view, &current_sids[i]);
        TEST_CHECK(view != NULL, true);
        TEST_CHECK(view && view->top_padding != 777, true);
    }

    event_loop_end(&g_event_loop);
    declarative_install_test_reset();
    declarative_startup_destroy(&startup);
    declarative_topology_test_fixture_destroy(&fixture);
    menu_bar_manager_startup_staging_abort();
    g_menu_bar_manager = saved_menu_manager;
    g_mouse_state = saved_mouse_state;
    g_display_manager = saved_display_manager;
    g_space_manager = saved_space_manager;
    declarative_install_test_window_manager_restore(&g_window_manager, &saved_window_manager);
    g_event_loop = saved_event_loop;
    TEST_CHECK(declarative_install_test_outstanding_allocations(), 0U);
});

TEST_FUNC(declarative_startup_space_policy_count_mismatch_releases_snapshot,
{
    declarative_topology_test_reset_allocator();
    struct declarative_topology_fixture fixture;
    declarative_topology_test_fixture_init(&fixture, false);
    struct declarative_topology_capture_ops ops = declarative_topology_test_ops(&fixture);
    struct declarative_startup_state startup = { .present = true };
    TEST_CHECK(declarative_topology_capture(&ops, &startup.topology), true);
    TEST_CHECK(startup.topology.space_count, 3U);

    size_t outstanding = declarative_topology_test_outstanding_allocations();
    startup.detached_views.count = startup.topology.space_count - 1;
    struct declarative_space_composition composition = {0};
    TEST_CHECK(declarative_install_apply_space_policy(&startup, &composition), false);
    TEST_CHECK(declarative_topology_test_outstanding_allocations(), outstanding);

    startup.detached_views.count = 0;
    declarative_topology_destroy(&startup.topology);
    declarative_topology_test_fixture_destroy(&fixture);
    TEST_CHECK(declarative_topology_test_outstanding_allocations(), 0U);
});

TEST_FUNC(declarative_startup_install_publishes_owned_generation_atomically,
{
    struct event_loop saved_event_loop = g_event_loop;
    struct declarative_install_test_window_manager_state saved_window_manager =
        declarative_install_test_window_manager_capture(&g_window_manager);
    struct space_manager saved_space_manager = g_space_manager;
    struct display_manager saved_display_manager = g_display_manager;
    struct mouse_state saved_mouse_state = g_mouse_state;
    bool saved_verbose = g_verbose;
    struct menu_bar_manager_state saved_menu_manager = g_menu_bar_manager;

    g_event_loop = (struct event_loop) {0};
    declarative_install_test_window_manager_clear_nonmutex(&g_window_manager);
    g_space_manager = (struct space_manager) {0};
    g_display_manager = (struct display_manager) {0};
    g_mouse_state = (struct mouse_state) { .modifier = MOUSE_MOD_FN, .action1 = MOUSE_MODE_MOVE, .action2 = MOUSE_MODE_RESIZE, .drop_action = MOUSE_MODE_SWAP };
    g_menu_bar_manager = (struct menu_bar_manager_state) { .initialized = true };
    g_menu_bar_manager.settings = (struct menu_bar_settings) {
        .enabled = MENU_BAR_DISABLED, .style = MENU_BAR_STYLE_COMPACT,
        .space_filter = MENU_BAR_SPACE_FILTER_OCCUPIED
    };
    menu_bar_manager_startup_staging_open();
    declarative_install_test_reset();

    struct declarative_topology_fixture fixture;
    declarative_topology_test_fixture_init(&fixture, false);
    struct declarative_topology_capture_ops ops = declarative_topology_test_ops(&fixture);
    struct declarative_startup_state startup = {
        .model = declarative_install_test_model(), .present = true
    };
    snprintf(startup.path, sizeof(startup.path), "%s", "/tmp/install.jsonc");
    TEST_CHECK(startup.model != NULL, true);
    if (startup.model) {
        startup.model->config[DECLARATIVE_CONFIG_MINIMUM_TILE_WIDTH] = (struct declarative_value) { .present = true, .integer = 620 };
        startup.model->config[DECLARATIVE_CONFIG_MINIMUM_TILE_HEIGHT] = (struct declarative_value) { .present = true, .integer = 440 };
        startup.model->config[DECLARATIVE_CONFIG_SPLIT_OVERFLOW] = (struct declarative_value) { .present = true, .enumeration = SPLIT_OVERFLOW_STACK };
    }
    struct declarative_install_test_context context = { .startup = &startup, .ops = &ops };
    declarative_install_test_mutex_init_calls = 0;
    declarative_install_test_mutex_destroy_calls = 0;
    TEST_OVERRIDE(declarative_install_mutex_init, declarative_install_test_mutex_init_counting);
    TEST_OVERRIDE(declarative_install_mutex_destroy, declarative_install_test_mutex_destroy_counting);
    TEST_CHECK(event_loop_begin_bootstrap(&g_event_loop, declarative_install_test_bootstrap, &context), true);

    declarative_install_test_success_allocations = declarative_install_test_allocation_count();
    TEST_CHECK(declarative_install_test_success_allocations > 0, true);
    TEST_CHECK(declarative_installed_generation(), 1ULL);
    TEST_CHECK(declarative_installed_model() != NULL, true);
    TEST_CHECK(strcmp(declarative_installed_path(), "/tmp/install.jsonc"), 0);
    TEST_CHECK(strcmp(declarative_installed_selected_mode(), "startup"), 0);
    TEST_CHECK(startup.model == NULL, true);
    TEST_CHECK(startup.detached_views.count, 0U);
    TEST_CHECK(g_space_manager.view.count, 3);
    TEST_CHECK(g_space_manager.did_begin, true);
    TEST_CHECK(g_space_manager.layout, VIEW_BSP);
    TEST_CHECK(g_space_manager.window_gap, 9);
    TEST_CHECK(g_space_manager.accordion_padding, 30);
    TEST_CHECK(g_space_manager.single_window_max_width, 1800);
    TEST_CHECK(g_space_manager.single_window_min_width, 1200);
    TEST_CHECK(g_space_manager.single_window_width_ratio, 0.9f);
    TEST_CHECK(g_space_manager.minimum_tile_width, 620);
    TEST_CHECK(g_space_manager.minimum_tile_height, 440);
    TEST_CHECK(g_space_manager.split_overflow, SPLIT_OVERFLOW_STACK);
    uint64_t policy_sid = 12;
    struct view *policy_view = table_find(&g_space_manager.view, &policy_sid);
    TEST_CHECK(policy_view != NULL, true);
    TEST_CHECK(policy_view->layout, VIEW_ACCORDION_VERTICAL);
    TEST_CHECK(policy_view->accordion_padding, 27);
    TEST_CHECK(policy_view->single_window_max_width, 1400);
    TEST_CHECK(policy_view->single_window_min_width, 1000);
    TEST_CHECK(policy_view->single_window_width_ratio, 0.75f);
    TEST_CHECK(policy_view->top_padding, 1);
    TEST_CHECK(policy_view->bottom_padding, 2);
    TEST_CHECK(policy_view->left_padding, 3);
    TEST_CHECK(policy_view->right_padding, 4);
    TEST_CHECK(policy_view->window_gap, 5);
    TEST_CHECK(policy_view->policy_source[DECLARATIVE_RUNTIME_SPACE_WINDOW_GAP], DECLARATIVE_SETTING_NATIVE_SPACE);
    TEST_CHECK(policy_view->policy_index[DECLARATIVE_RUNTIME_SPACE_WINDOW_GAP], 1U);
    TEST_CHECK(policy_view->split_type, SPLIT_X);
    TEST_CHECK(policy_view->auto_balance, SPLIT_X);
    TEST_CHECK(g_window_manager.configured_ffm_mode, FFM_AUTOFOCUS);
    TEST_CHECK(g_window_manager.window_focus_fallback, WINDOW_FOCUS_FALLBACK_RECENT);
    TEST_CHECK(g_menu_bar_manager.settings.enabled, MENU_BAR_ENABLED);
    TEST_CHECK(g_menu_bar_manager.settings.interface, MENU_BAR_INTERFACE_PANEL);
    TEST_CHECK(g_menu_bar_manager.settings.style, MENU_BAR_STYLE_EXPANDED);
    TEST_CHECK(g_menu_bar_manager.settings.space_filter, MENU_BAR_SPACE_FILTER_ALL);
    TEST_CHECK(g_menu_bar_manager.refresh_pending, false);
    TEST_CHECK(g_menu_bar_manager.dirty_reasons, 0U);
    pthread_mutex_lock(&g_event_loop.queue.lock);
    uint32_t queued_after_publication = g_event_loop.queue.count;
    pthread_mutex_unlock(&g_event_loop.queue.lock);
    TEST_CHECK(queued_after_publication, 0U);
    TEST_CHECK(buf_len(g_window_manager.rules), 1);
    TEST_CHECK(rule_native_prefix_length(), 1U);
    TEST_CHECK(rule_native_label_is_protected("native-once"), true);

    struct rule_effects effects = {0};
    TEST_CHECK(rule_combine_rule_effects(&g_window_manager.rules[0], &effects, NULL), RULE_FOLD_OK);
    TEST_CHECK(effects.did, 1U);
    TEST_CHECK(effects.manage, RULE_PROP_ON);
    rule_set_flag(&g_window_manager.rules[0], RULE_ONE_SHOT_REMOVE);
    rule_cleanup_one_shots();
    TEST_CHECK(buf_len(g_window_manager.rules), 0);
    TEST_CHECK(rule_native_prefix_length(), 0U);
    TEST_CHECK(rule_native_label_is_protected("native-once"), true);
    struct rule collision = { .label = strdup("native-once") };
    TEST_CHECK(rule_add(&collision), RULE_ADD_PROTECTED_COLLISION);
    free(collision.label);
    TEST_CHECK(rule_remove_by_label("native-once"), RULE_REMOVE_PROTECTED_DENIED);
    TEST_CHECK(declarative_install_test_mutex_init_calls, 1U);
    TEST_CHECK(pthread_mutex_lock(&g_window_manager.window_animations_lock), 0);
    TEST_CHECK(pthread_mutex_unlock(&g_window_manager.window_animations_lock), 0);

    uint64_t removed_sid = 11;
    struct view *removed = table_find(&g_space_manager.view, &removed_sid);
    TEST_CHECK(removed != NULL, true);
    table_remove(&g_space_manager.view, &removed_sid);
    view_destroy(removed);
    legacy_allocation_free(removed);
    TEST_CHECK(table_find(&g_space_manager.view, &removed_sid) == NULL, true);
    struct view_test_platform_ops view_ops = {
        .update_windows = declarative_install_test_update_created_view,
        .copy_space_uuid = declarative_install_test_copy_space_uuid,
        .space_is_user = declarative_install_test_space_is_user
    };
    view_test_set_platform_ops(&view_ops);
    uint64_t created_sid = 99;
    struct view *created = space_manager_find_view(&g_space_manager, created_sid);
    view_test_set_platform_ops(NULL);
    TEST_CHECK(created != NULL, true);
    TEST_CHECK(created->sid, created_sid);
    TEST_CHECK(created->layout, VIEW_BSP);
    TEST_CHECK(created->window_gap, 9);
    TEST_CHECK(view_check_flag(created, VIEW_IS_VALID) != 0, true);
    TEST_CHECK(table_find(&g_space_manager.view, &created_sid), created);

    event_loop_end(&g_event_loop);
    declarative_install_test_reset();
    TEST_CHECK(declarative_install_test_mutex_destroy_calls, 1U);
    TEST_RESTORE(declarative_install_mutex_init);
    TEST_RESTORE(declarative_install_mutex_destroy);
    declarative_startup_destroy(&startup);
    declarative_topology_test_fixture_destroy(&fixture);
    menu_bar_manager_startup_staging_abort();
    g_menu_bar_manager = saved_menu_manager;
    g_verbose = saved_verbose;
    g_mouse_state = saved_mouse_state;
    g_display_manager = saved_display_manager;
    g_space_manager = saved_space_manager;
    declarative_install_test_window_manager_restore(&g_window_manager, &saved_window_manager);
    g_event_loop = saved_event_loop;
    TEST_CHECK(declarative_install_test_outstanding_allocations(), 0U);
});

TEST_FUNC(declarative_startup_install_failure_preserves_live_managers,
{
    struct event_loop saved_event_loop = g_event_loop;
    struct declarative_install_test_window_manager_state saved_window_manager =
        declarative_install_test_window_manager_capture(&g_window_manager);
    struct space_manager saved_space_manager = g_space_manager;
    struct display_manager saved_display_manager = g_display_manager;
    struct mouse_state saved_mouse_state = g_mouse_state;
    struct menu_bar_manager_state saved_menu_manager = g_menu_bar_manager;
    __auto_type saved_mutex_init = declarative_install_mutex_init;
    __auto_type saved_mutex_destroy = declarative_install_mutex_destroy;

    TEST_CHECK(declarative_install_test_success_allocations > 0, true);

    g_event_loop = (struct event_loop) {0};
    declarative_install_test_window_manager_clear_nonmutex(&g_window_manager);
    g_window_manager.configured_ffm_mode = FFM_AUTORAISE;
    g_space_manager = (struct space_manager) { .layout = VIEW_STACK, .window_gap = 77 };
    g_display_manager = (struct display_manager) { .order = DISPLAY_ARRANGEMENT_ORDER_Y };
    g_mouse_state = (struct mouse_state) { .modifier = MOUSE_MOD_ALT };
    g_menu_bar_manager = (struct menu_bar_manager_state) { .initialized = true };
    g_menu_bar_manager.settings = (struct menu_bar_settings) {
        .enabled = MENU_BAR_DISABLED,
        .style = MENU_BAR_STYLE_COMPACT,
        .space_filter = MENU_BAR_SPACE_FILTER_OCCUPIED
    };
    menu_bar_manager_startup_staging_open();
    declarative_install_test_reset();

    struct declarative_topology_fixture closed_fixture;
    declarative_topology_test_fixture_init(&closed_fixture, false);
    struct declarative_topology_capture_ops closed_ops = declarative_topology_test_ops(&closed_fixture);
    struct declarative_startup_state closed_startup = { .model = declarative_install_test_model(), .present = true };
    snprintf(closed_startup.path, sizeof(closed_startup.path), "%s", "/tmp/install.jsonc");
    struct declarative_install_test_context closed_context = { .startup = &closed_startup, .ops = &closed_ops };
    menu_bar_manager_startup_staging_abort();
    declarative_install_test_mutex_init_calls = 0;
    declarative_install_mutex_init = declarative_install_test_mutex_init_unexpected;
    TEST_CHECK(event_loop_begin_bootstrap(&g_event_loop, declarative_install_test_bootstrap, &closed_context), false);
    TEST_CHECK(declarative_install_test_mutex_init_calls, 0U);
    TEST_CHECK(declarative_installed_generation(), 0ULL);
    TEST_CHECK(g_window_manager.configured_ffm_mode, FFM_AUTORAISE);
    TEST_CHECK(g_space_manager.layout, VIEW_STACK);
    TEST_CHECK(g_space_manager.window_gap, 77);
    TEST_CHECK(g_display_manager.order, DISPLAY_ARRANGEMENT_ORDER_Y);
    TEST_CHECK(g_mouse_state.modifier, MOUSE_MOD_ALT);
    TEST_CHECK(g_menu_bar_manager.settings.enabled, MENU_BAR_DISABLED);
    TEST_CHECK(g_menu_bar_manager.settings.interface, MENU_BAR_INTERFACE_MENU);
    TEST_CHECK(g_menu_bar_manager.settings.style, MENU_BAR_STYLE_COMPACT);
    TEST_CHECK(g_menu_bar_manager.settings.space_filter, MENU_BAR_SPACE_FILTER_OCCUPIED);
    declarative_startup_destroy(&closed_startup);
    declarative_topology_test_fixture_destroy(&closed_fixture);

    menu_bar_manager_startup_staging_open();
    TEST_CHECK(pthread_mutex_init(&g_window_manager.window_animations_lock, NULL), 0);
    struct declarative_topology_fixture mutex_fixture;
    declarative_topology_test_fixture_init(&mutex_fixture, false);
    struct declarative_topology_capture_ops mutex_ops = declarative_topology_test_ops(&mutex_fixture);
    struct declarative_startup_state mutex_startup = { .model = declarative_install_test_model(), .present = true };
    snprintf(mutex_startup.path, sizeof(mutex_startup.path), "%s", "/tmp/install.jsonc");
    struct declarative_install_test_context mutex_context = { .startup = &mutex_startup, .ops = &mutex_ops };
    declarative_install_test_mutex_init_calls = 0;
    declarative_install_mutex_init = declarative_install_test_mutex_init_failure;
    TEST_CHECK(event_loop_begin_bootstrap(&g_event_loop, declarative_install_test_bootstrap, &mutex_context), false);
    TEST_CHECK(declarative_install_test_mutex_init_calls, 1U);
    TEST_CHECK(declarative_installed_generation(), 0ULL);
    TEST_CHECK(g_window_manager.configured_ffm_mode, FFM_AUTORAISE);
    TEST_CHECK(g_space_manager.layout, VIEW_STACK);
    TEST_CHECK(g_space_manager.window_gap, 77);
    TEST_CHECK(g_display_manager.order, DISPLAY_ARRANGEMENT_ORDER_Y);
    TEST_CHECK(g_mouse_state.modifier, MOUSE_MOD_ALT);
    TEST_CHECK(pthread_mutex_lock(&g_window_manager.window_animations_lock), 0);
    TEST_CHECK(pthread_mutex_unlock(&g_window_manager.window_animations_lock), 0);
    TEST_CHECK(pthread_mutex_destroy(&g_window_manager.window_animations_lock), 0);
    declarative_install_test_reset();
    declarative_startup_destroy(&mutex_startup);
    declarative_topology_test_fixture_destroy(&mutex_fixture);
    menu_bar_manager_startup_staging_abort();

    for (size_t ordinal = 1; ordinal <= declarative_install_test_success_allocations; ++ordinal) {
        g_event_loop = (struct event_loop) {0};
        declarative_install_test_window_manager_clear_nonmutex(&g_window_manager);
        g_window_manager.configured_ffm_mode = FFM_AUTORAISE;
        g_space_manager = (struct space_manager) { .layout = VIEW_STACK, .window_gap = 77 };
        g_display_manager = (struct display_manager) { .order = DISPLAY_ARRANGEMENT_ORDER_Y };
        g_mouse_state = (struct mouse_state) { .modifier = MOUSE_MOD_ALT };
        g_menu_bar_manager = (struct menu_bar_manager_state) { .initialized = true };
        menu_bar_manager_startup_staging_open();
        declarative_install_test_reset();
        TEST_CHECK(pthread_mutex_init(&g_window_manager.window_animations_lock, NULL), 0);

        struct declarative_topology_fixture fixture;
        declarative_topology_test_fixture_init(&fixture, false);
        struct declarative_topology_capture_ops ops = declarative_topology_test_ops(&fixture);
        struct declarative_startup_state startup = { .model = declarative_install_test_model(), .present = true };
        snprintf(startup.path, sizeof(startup.path), "%s", "/tmp/install.jsonc");
        declarative_install_test_fail_allocation_at(ordinal);
        declarative_install_test_mutex_init_calls = 0;
        declarative_install_mutex_init = declarative_install_test_mutex_init_unexpected;
        struct declarative_install_test_context context = { .startup = &startup, .ops = &ops };
        TEST_CHECK(event_loop_begin_bootstrap(&g_event_loop, declarative_install_test_bootstrap, &context), false);
        TEST_CHECK(declarative_install_test_mutex_init_calls, 0U);
        TEST_CHECK(declarative_installed_generation(), 0ULL);
        TEST_CHECK(g_window_manager.configured_ffm_mode, FFM_AUTORAISE);
        TEST_CHECK(g_space_manager.layout, VIEW_STACK);
        TEST_CHECK(g_space_manager.window_gap, 77);
        TEST_CHECK(g_display_manager.order, DISPLAY_ARRANGEMENT_ORDER_Y);
        TEST_CHECK(g_mouse_state.modifier, MOUSE_MOD_ALT);
        TEST_CHECK(pthread_mutex_lock(&g_window_manager.window_animations_lock), 0);
        TEST_CHECK(pthread_mutex_unlock(&g_window_manager.window_animations_lock), 0);
        TEST_CHECK(pthread_mutex_destroy(&g_window_manager.window_animations_lock), 0);

        declarative_install_test_reset();
        declarative_startup_destroy(&startup);
        declarative_topology_test_fixture_destroy(&fixture);
        menu_bar_manager_startup_staging_abort();
        TEST_CHECK(declarative_install_test_outstanding_allocations(), 0U);
    }
    declarative_install_mutex_init = saved_mutex_init;
    declarative_install_mutex_destroy = saved_mutex_destroy;
    g_menu_bar_manager = saved_menu_manager;
    g_mouse_state = saved_mouse_state;
    g_display_manager = saved_display_manager;
    g_space_manager = saved_space_manager;
    declarative_install_test_window_manager_restore(&g_window_manager, &saved_window_manager);
    g_event_loop = saved_event_loop;
    TEST_CHECK(declarative_install_test_outstanding_allocations(), 0U);
});

struct declarative_mode_snapshot_test_context {
    struct declarative_mode_snapshot snapshot;
    bool created;
    bool rejected_populated;
};

static bool declarative_mode_snapshot_test_worker(void *opaque)
{
    struct declarative_mode_snapshot_test_context *context = opaque;
    context->created = declarative_mode_snapshot_create(&context->snapshot);
    struct declarative_mode_snapshot populated = { .names = (char **) (uintptr_t) 1 };
    context->rejected_populated = !declarative_mode_snapshot_create(&populated) &&
                                  populated.names == (char **) (uintptr_t) 1;
    return true;
}

TEST_FUNC(declarative_mode_snapshot_is_worker_only_fresh_owned_and_destroyable,
{
    declarative_install_test_reset();
    const char json[] = "{\"version\":2,\"modes\":[{\"name\":\"work\",\"spaces\":[]},{\"name\":\"模式\",\"spaces\":[]}],\"active_mode\":\"work\"}";
    struct declarative_error error = {0};
    TEST_CHECK(declarative_config_parse_bytes((const uint8_t *) json, strlen(json), "snapshot", &declarative_installed.model, &error), true);
    declarative_installed.selected_mode = declarative_install_strdup("work");
    struct declarative_mode_snapshot off_worker = {0};
    TEST_CHECK(declarative_mode_snapshot_create(&off_worker), false);

    TEST_OVERRIDE(g_event_loop, (struct event_loop) {0});
    struct declarative_mode_snapshot_test_context context = {0};
    TEST_CHECK(event_loop_begin_bootstrap(&g_event_loop, declarative_mode_snapshot_test_worker, &context), true);
    event_loop_end(&g_event_loop);
    TEST_CHECK(context.created, true);
    TEST_CHECK(context.rejected_populated, true);
    TEST_CHECK(context.snapshot.count, 2UL);
    TEST_CHECK(strcmp(context.snapshot.names[0], "work"), 0);
    TEST_CHECK(strcmp(context.snapshot.names[1], "模式"), 0);
    TEST_CHECK(strcmp(context.snapshot.active_name, "work"), 0);
    declarative_installed.model->modes[0].name[0] = 'X';
    declarative_installed.selected_mode[0] = 'X';
    TEST_CHECK(strcmp(context.snapshot.names[0], "work"), 0);
    TEST_CHECK(strcmp(context.snapshot.active_name, "work"), 0);
    declarative_mode_snapshot_destroy(&context.snapshot);
    TEST_CHECK(context.snapshot.names == NULL, true);
    TEST_CHECK(context.snapshot.count, 0UL);
    TEST_CHECK(context.snapshot.active_name == NULL, true);
    TEST_RESTORE(g_event_loop);
    declarative_install_test_reset();
});
