// A window its app orders out without minimizing or hiding it (an Electron app that
// hides its window on close) must leave the bsp tree, or it holds a tile nobody sees.
//
// The ids are made up: the window server reports such a window as ordered out and such
// a space as not visible, so these tests never move, resize or reorder a real window.
#define TEST_ORDERED_SID   0x7ffffff0ULL
#define TEST_ORDERED_WID_A 0x7ffffff1
#define TEST_ORDERED_WID_B 0x7ffffff2
#define TEST_ORDERED_EXTRA_WID_BASE UINT32_C(0x70000000)
#define TEST_ORDERED_OTHER_SID 0x7fffffe0ULL

static uint64_t ordered_in_window_sid;
static bool ordered_in_window_sid_visible;
static bool ordered_in_window_sid_member;
static bool ordered_in_active_sid_member;

static uint64_t ordered_in_test_window_space(uint32_t wid)
{
    (void) wid;
    return ordered_in_window_sid;
}

static bool ordered_in_test_space_visible(uint64_t sid)
{
    return sid == ordered_in_window_sid && ordered_in_window_sid_visible;
}

static bool ordered_in_test_window_on_space(uint64_t sid, struct window *window)
{
    (void) window;
    if (sid == ordered_in_window_sid) return ordered_in_window_sid_member;
    if (sid == TEST_ORDERED_OTHER_SID) return ordered_in_active_sid_member;
    return false;
}

TEST_FUNC(window_ordered_in_prefers_its_own_visible_space,
{
    struct window window = { .id = TEST_ORDERED_WID_A };
    event_loop_test_order_in_window_space = ordered_in_test_window_space;
    event_loop_test_order_in_space_visible = ordered_in_test_space_visible;
    event_loop_test_order_in_window_on_space = ordered_in_test_window_on_space;
    space_manager_test_active_space_id = TEST_ORDERED_OTHER_SID;
    ordered_in_window_sid = TEST_ORDERED_SID;

    ordered_in_window_sid_visible = true;
    ordered_in_window_sid_member = true;
    ordered_in_active_sid_member = true;
    TEST_CHECK(event_loop_window_order_in_space(&window), TEST_ORDERED_SID);

    ordered_in_window_sid_visible = false;
    TEST_CHECK(event_loop_window_order_in_space(&window), TEST_ORDERED_OTHER_SID);

    ordered_in_window_sid_visible = true;
    ordered_in_window_sid_member = false;
    TEST_CHECK(event_loop_window_order_in_space(&window), TEST_ORDERED_OTHER_SID);

    ordered_in_active_sid_member = false;
    TEST_CHECK(event_loop_window_order_in_space(&window), 0ULL);

    event_loop_test_order_in_window_space = NULL;
    event_loop_test_order_in_space_visible = NULL;
    event_loop_test_order_in_window_on_space = NULL;
    space_manager_test_active_space_id = 0;
});

TEST_FUNC(view_padding_sum_widens_before_addition,
{
    TEST_CHECK(view_padding_sum(INT_MAX, INT_MAX), 4294967294.0);
    TEST_CHECK(view_padding_sum(INT_MIN, INT_MIN), -4294967296.0);
});

TEST_FUNC(view_bsp_insertion_and_equalization_use_the_space_split_ratio,
{
    struct view view = { .layout = VIEW_BSP, .split_type = SPLIT_Y, .split_ratio = 0.6f };
    view.root = calloc(1, sizeof(*view.root));
    view.root->area = (struct area) { .w = 1000.0f, .h = 700.0f };
    struct window first = { .id = 101 }, second = { .id = 102 };
    TEST_CHECK(view_add_window_node_with_insertion_point(&view, &first, 0) != NULL, true);
    TEST_CHECK(view_add_window_node_with_insertion_point(&view, &second, 0) != NULL, true);
    TEST_CHECK(view.root->split, SPLIT_Y);
    TEST_CHECK(view.root->ratio, 0.6f);
    view.root->ratio = 0.4f;
    window_node_equalize(view.root, SPLIT_Y, view.split_ratio);
    TEST_CHECK(view.root->ratio, 0.6f);
    free(view.root->left);
    free(view.root->right);
    free(view.root);
});

static CGError test_ordered_query_failure(int connection, uint32_t wid, uint8_t *ordered_in)
{
    (void) connection;
    (void) wid;
    (void) ordered_in;
    return kCGErrorFailure;
}

static CGError test_ordered_query_out(int connection, uint32_t wid, uint8_t *ordered_in)
{
    (void) connection;
    (void) wid;
    *ordered_in = 0;
    return kCGErrorSuccess;
}

static struct window_server_window_record visibility_snapshot_record;
static struct window_server_snapshot visibility_snapshot;
static bool visibility_snapshot_fails;
static bool visibility_expect_order;
static bool visibility_order_valid;
static int visibility_sequence;
static int visibility_ordered_calls;
static int visibility_snapshot_calls;
static int visibility_snapshot_destroys;
static int visibility_space_calls;
static int visibility_on_screen_calls;
static int visibility_parent_calls;
static int visibility_level_calls;
static int visibility_sub_level_calls;
static int visibility_tags_calls;

static CGError visibility_ordered_query(int connection, uint32_t wid, uint8_t *ordered_in)
{
    (void) connection;
    (void) wid;
    ++visibility_ordered_calls;
    visibility_sequence = 1;
    *ordered_in = 0;
    return kCGErrorSuccess;
}

static struct window_server_snapshot *visibility_snapshot_create(int connection, CFArrayRef window_ids,
                                                                  int expected_count)
{
    (void) connection;
    ++visibility_snapshot_calls;
    if (visibility_expect_order) {
        visibility_order_valid = visibility_sequence == 1;
        visibility_sequence = 2;
    }
    if (visibility_snapshot_fails || !window_ids || expected_count != 1) return NULL;
    return &visibility_snapshot;
}

static void visibility_snapshot_destroy(struct window_server_snapshot *snapshot)
{
    if (snapshot) ++visibility_snapshot_destroys;
}

static uint64_t *visibility_space_list(uint32_t wid, int *count, bool *success)
{
    static uint64_t spaces[] = { 42, 84 };
    (void) wid;
    ++visibility_space_calls;
    *count = 2;
    *success = true;
    return spaces;
}

static bool visibility_on_screen(uint32_t wid, bool *known)
{
    (void) wid;
    ++visibility_on_screen_calls;
    *known = true;
    return true;
}

static bool visibility_parent(uint32_t wid, uint32_t *parent_wid)
{
    (void) wid;
    ++visibility_parent_calls;
    *parent_wid = 700;
    return true;
}

static int visibility_level(uint32_t wid)
{
    (void) wid;
    ++visibility_level_calls;
    return 6;
}

static int visibility_sub_level(uint32_t wid)
{
    (void) wid;
    ++visibility_sub_level_calls;
    return 2;
}

static bool visibility_tags(uint32_t wid, uint64_t *tags)
{
    (void) wid;
    ++visibility_tags_calls;
    *tags = UINT64_C(0x55);
    return true;
}

static void visibility_reset_counts(void)
{
    visibility_order_valid = true;
    visibility_sequence = 0;
    visibility_ordered_calls = 0;
    visibility_snapshot_calls = 0;
    visibility_snapshot_destroys = 0;
    visibility_space_calls = 0;
    visibility_on_screen_calls = 0;
    visibility_parent_calls = 0;
    visibility_level_calls = 0;
    visibility_sub_level_calls = 0;
    visibility_tags_calls = 0;
}

static void visibility_test_begin(uint32_t wid)
{
    visibility_snapshot_record = (struct window_server_window_record) {
        .id = wid,
        .parent_id = 0,
        .level = 0,
        .tags = 0,
        .valid_fields = WINDOW_SERVER_WINDOW_FIELD_ID |
                        WINDOW_SERVER_WINDOW_FIELD_PARENT_ID |
                        WINDOW_SERVER_WINDOW_FIELD_LEVEL |
                        WINDOW_SERVER_WINDOW_FIELD_TAGS
    };
    visibility_snapshot = (struct window_server_snapshot) {
        .generation = 1,
        .records = &visibility_snapshot_record,
        .count = 1
    };
    visibility_snapshot_fails = false;
    visibility_expect_order = false;
    visibility_reset_counts();
    event_loop_debug_window_space_list = visibility_space_list;
    event_loop_debug_window_is_on_screen = visibility_on_screen;
    event_loop_debug_window_parent = visibility_parent;
    event_loop_debug_window_level = visibility_level;
    event_loop_debug_window_sub_level = visibility_sub_level;
    event_loop_debug_window_tags = visibility_tags;
    event_loop_debug_snapshot_create = visibility_snapshot_create;
    event_loop_debug_snapshot_destroy = visibility_snapshot_destroy;
    space_manager_test_active_space_id = 99;
    g_verbose = true;
}

static void visibility_test_end(void)
{
    event_loop_debug_window_space_list = window_space_list_with_status;
    event_loop_debug_window_is_on_screen = window_is_on_screen;
    event_loop_debug_window_parent = window_parent_with_status;
    event_loop_debug_window_level = window_level;
    event_loop_debug_window_sub_level = window_sub_level;
    event_loop_debug_window_tags = window_tags_with_status;
    event_loop_debug_snapshot_create = window_server_snapshot_create;
    event_loop_debug_snapshot_destroy = window_server_snapshot_destroy;
    event_loop_window_is_ordered_in = SLSWindowIsOrderedIn;
    space_manager_test_active_space_id = 0;
    g_verbose = false;
}

static char *visibility_capture_line(const char *event_name, uint32_t wid,
                                     bool ordered_known, bool ordered_in)
{
    fflush(stdout);
    int saved_stdout = dup(STDOUT_FILENO);
    FILE *capture = tmpfile();
    if (saved_stdout == -1 || !capture || dup2(fileno(capture), STDOUT_FILENO) == -1) {
        if (saved_stdout != -1) close(saved_stdout);
        if (capture) fclose(capture);
        return NULL;
    }

    event_loop_debug_window_visibility(event_name, wid, ordered_known, ordered_in);
    fflush(stdout);
    dup2(saved_stdout, STDOUT_FILENO);
    close(saved_stdout);
    if (fseek(capture, 0, SEEK_END) != 0) {
        fclose(capture);
        return NULL;
    }
    long length = ftell(capture);
    if (length < 0 || fseek(capture, 0, SEEK_SET) != 0) {
        fclose(capture);
        return NULL;
    }
    char *line = calloc((size_t) length + 1, 1);
    if (line && fread(line, 1, (size_t) length, capture) != (size_t) length) {
        free(line);
        line = NULL;
    }
    fclose(capture);
    return line;
}

static uint32_t test_ordered_layout_inventory[2];
static bool test_ordered_layout_inventory_fails;
static bool test_ordered_layout_user_space(uint64_t sid) { (void) sid; return true; }
static uint32_t *test_ordered_layout_window_list(uint64_t *sids, int sid_count, int cid,
                                                 int *count, bool mode, bool *succeeded)
{
    (void) sids; (void) sid_count; (void) cid; (void) mode;
    *count = test_ordered_layout_inventory_fails ? 0 : 2;
    *succeeded = !test_ordered_layout_inventory_fails;
    return test_ordered_layout_inventory;
}

struct test_ordered
{
    struct application application;
    struct window a;
    struct window b;
    struct view *view;
};

static void test_ordered_window_init(struct window *window, struct application *application, uint32_t wid)
{
    memset(window, 0, sizeof(struct window));
    window->application = application;
    window->id = wid;
    window->id_ptr = &window->id;
    window->is_root = true;
    window_set_flag(window, WINDOW_MOVABLE);
    window_set_rule_flag(window, WINDOW_RULE_MANAGED);
}

// Two tiled windows on a bsp view of a space that is not visible, as the event loop leaves them.
static bool test_ordered_init(struct test_ordered *t)
{
    event_loop_window_is_ordered_in = test_ordered_query_out;
    static bool tables_initialized;
    if (!tables_initialized) {
        g_connection = SLSMainConnectionID();
        table_init(&g_window_manager.window, 150, hash_wm, compare_wm);
        table_init(&g_window_manager.managed_window, 150, hash_wm, compare_wm);
        table_init(&g_window_manager.insert_feedback, 150, hash_wm, compare_wm);
        table_init(&g_space_manager.view, 23, hash_view, compare_view);
        tables_initialized = true;
    }

    memset(t, 0, sizeof(*t));
    t->application.name = "test";

    // view_create() asks the window server about the space; a made-up space would come back as float.
    uint64_t sid = TEST_ORDERED_SID;
    t->view = calloc(1, sizeof(struct view));
    if (!t->view) return false;
    t->view->root = calloc(1, sizeof(struct window_node));
    if (!t->view->root) {
        free(t->view);
        t->view = NULL;
        return false;
    }
    t->view->sid = sid;
    t->view->layout = VIEW_BSP;
    t->view->split_type = SPLIT_AUTO;
    t->view->root->area = (struct area) { .w = 1000.0f, .h = 700.0f };
    t->view->split_ratio = 0.5f;
    table_remove(&g_space_manager.view, &sid);
    table_add(&g_space_manager.view, &sid, t->view);

    struct window *windows[] = { &t->a, &t->b };
    uint32_t wids[] = { TEST_ORDERED_WID_A, TEST_ORDERED_WID_B };
    memcpy(test_ordered_layout_inventory, wids, sizeof(wids));
    space_manager_test_layout_window_list = test_ordered_layout_window_list;
    space_manager_test_layout_space_is_user = test_ordered_layout_user_space;
    test_ordered_layout_inventory_fails = false;
    for (int i = 0; i < 2; ++i) {
        test_ordered_window_init(windows[i], &t->application, wids[i]);
        window_manager_add_window(&g_window_manager, windows[i]);
        enum managed_window_result managed_result = window_manager_tile_window_on_space(&g_space_manager,
                                                                                         &g_window_manager,
                                                                                         windows[i], sid, 0, true);
        if (managed_result == MANAGED_WINDOW_FAILED) {
            for (int j = 0; j <= i; ++j) {
                window_manager_remove_managed_window(&g_window_manager, windows[j]->id);
                window_manager_remove_window(&g_window_manager, windows[j]->id);
            }
            table_remove(&g_space_manager.view, &sid);
            view_destroy(t->view);
            free(t->view);
            t->view = NULL;
            return false;
        }
    }

    return true;
}

static void test_ordered_free(struct test_ordered *t)
{
    struct window *windows[] = { &t->a, &t->b };
    for (int i = 0; i < 2; ++i) {
        window_manager_remove_managed_window(&g_window_manager, windows[i]->id);
        window_manager_remove_window(&g_window_manager, windows[i]->id);
    }

    table_remove(&g_space_manager.view, &t->view->sid);
    view_destroy(t->view);
    free(t->view);
    t->view = NULL;
    space_manager_test_layout_window_list = NULL;
    space_manager_test_layout_space_is_user = NULL;
}

TEST_FUNC(window_visibility_diagnostics_reuse_snapshot_with_independent_fallbacks,
{
    visibility_test_begin(77);
    char *line = visibility_capture_line("VISIBILITY", 77, true, true);
    TEST_CHECK(line != NULL, true);
    if (line) {
        TEST_CHECK(strcmp(line,
            "VISIBILITY: wid=77 ordered-in=true on-screen=true level=0 sub-level=2 parent=0 "
            "tags=0x0000000000000000 active-space=99 spaces-known=true spaces=[42,84]\n"), 0);
    }
    free(line);
    TEST_CHECK(visibility_snapshot_calls, 1);
    TEST_CHECK(visibility_snapshot_destroys, 1);
    TEST_CHECK(visibility_parent_calls, 0);
    TEST_CHECK(visibility_level_calls, 0);
    TEST_CHECK(visibility_tags_calls, 0);

    visibility_reset_counts();
    visibility_snapshot_record.valid_fields &= ~WINDOW_SERVER_WINDOW_FIELD_PARENT_ID;
    line = visibility_capture_line("VISIBILITY", 77, true, true);
    free(line);
    TEST_CHECK(visibility_parent_calls, 1);
    TEST_CHECK(visibility_level_calls, 0);
    TEST_CHECK(visibility_tags_calls, 0);
    TEST_CHECK(visibility_snapshot_destroys, 1);

    visibility_reset_counts();
    visibility_snapshot_record.valid_fields |= WINDOW_SERVER_WINDOW_FIELD_PARENT_ID;
    visibility_snapshot_record.valid_fields &= ~WINDOW_SERVER_WINDOW_FIELD_LEVEL;
    line = visibility_capture_line("VISIBILITY", 77, true, true);
    free(line);
    TEST_CHECK(visibility_parent_calls, 0);
    TEST_CHECK(visibility_level_calls, 1);
    TEST_CHECK(visibility_tags_calls, 0);
    TEST_CHECK(visibility_snapshot_destroys, 1);

    visibility_reset_counts();
    visibility_snapshot_record.valid_fields |= WINDOW_SERVER_WINDOW_FIELD_LEVEL;
    visibility_snapshot_record.valid_fields &= ~WINDOW_SERVER_WINDOW_FIELD_TAGS;
    line = visibility_capture_line("VISIBILITY", 77, true, true);
    free(line);
    TEST_CHECK(visibility_parent_calls, 0);
    TEST_CHECK(visibility_level_calls, 0);
    TEST_CHECK(visibility_tags_calls, 1);
    TEST_CHECK(visibility_snapshot_destroys, 1);

    visibility_reset_counts();
    visibility_snapshot_record.valid_fields |= WINDOW_SERVER_WINDOW_FIELD_TAGS;
    visibility_snapshot_fails = true;
    line = visibility_capture_line("VISIBILITY", 77, false, false);
    TEST_CHECK(line != NULL, true);
    if (line) {
        TEST_CHECK(strcmp(line,
            "VISIBILITY: wid=77 ordered-in=unknown on-screen=true level=6 sub-level=2 parent=700 "
            "tags=0x0000000000000055 active-space=99 spaces-known=true spaces=[42,84]\n"), 0);
    }
    free(line);
    TEST_CHECK(visibility_parent_calls, 1);
    TEST_CHECK(visibility_level_calls, 1);
    TEST_CHECK(visibility_tags_calls, 1);
    TEST_CHECK(visibility_snapshot_calls, 1);
    TEST_CHECK(visibility_snapshot_destroys, 0);

    visibility_reset_counts();
    g_verbose = false;
    line = visibility_capture_line("VISIBILITY", 77, true, true);
    TEST_CHECK(line != NULL, true);
    if (line) TEST_CHECK(line[0], '\0');
    free(line);
    TEST_CHECK(visibility_snapshot_calls, 0);
    TEST_CHECK(visibility_space_calls, 0);
    TEST_CHECK(visibility_on_screen_calls, 0);
    TEST_CHECK(visibility_parent_calls, 0);
    TEST_CHECK(visibility_level_calls, 0);
    TEST_CHECK(visibility_sub_level_calls, 0);
    TEST_CHECK(visibility_tags_calls, 0);
    visibility_test_end();
});

TEST_FUNC(window_visibility_handlers_query_order_before_snapshot_diagnostics,
{
    struct test_ordered t;
    bool initialized = test_ordered_init(&t);
    TEST_CHECK(initialized, true);
    if (!initialized) return result;

    visibility_test_begin(t.a.id);
    visibility_expect_order = true;
    event_loop_window_is_ordered_in = visibility_ordered_query;

    fflush(stdout);
    int saved_stdout = dup(STDOUT_FILENO);
    FILE *capture = tmpfile();
    TEST_CHECK(saved_stdout != -1, true);
    TEST_CHECK(capture != NULL, true);
    if (saved_stdout != -1 && capture && dup2(fileno(capture), STDOUT_FILENO) != -1) {
        EVENT_HANDLER_SLS_WINDOW_IS_INVISIBLE((void *)(intptr_t) t.a.id, 0);
        fflush(stdout);
        dup2(saved_stdout, STDOUT_FILENO);
    }
    if (saved_stdout != -1) close(saved_stdout);
    if (capture) fclose(capture);

    TEST_CHECK(visibility_ordered_calls, 1);
    TEST_CHECK(visibility_snapshot_calls, 1);
    TEST_CHECK(visibility_snapshot_destroys, 1);
    TEST_CHECK(visibility_order_valid, true);
    TEST_CHECK(visibility_sequence, 2);
    TEST_CHECK(window_check_flag(&t.a, WINDOW_ORDERED_OUT), true);

    visibility_test_end();
    test_ordered_free(&t);
});

TEST_FUNC(imperative_layout_transaction_exhausts_preparation_faults_without_publication,
{
    struct test_ordered success;
    TEST_CHECK(test_ordered_init(&success), true);
    uint64_t unrelated_sid = TEST_ORDERED_SID - 1;
    struct view *unrelated = calloc(1, sizeof(*unrelated));
    unrelated->sid = unrelated_sid;
    unrelated->layout = VIEW_BSP;
    unrelated->split_ratio = 0.7f;
    unrelated->window_gap = 17;
    unrelated->flags = VIEW_IS_DIRTY | VIEW_WINDOW_GAP;
    unrelated->scaffold_fingerprint = 777;
    unrelated->scaffold_primary[0] = 999;
    unrelated->runtime_ownership[DECLARATIVE_RUNTIME_SPACE_WINDOW_GAP].present = true;
    unrelated->root = calloc(1, sizeof(*unrelated->root));
    struct view unrelated_before = *unrelated;
    table_add(&g_space_manager.view, &unrelated_sid, unrelated);
    declarative_space_test_fail_allocation_at(0);
    TEST_CHECK(space_manager_set_layout_for_view(&g_space_manager, success.view, VIEW_STACK), true);
    TEST_CHECK(declarative_space_test_allocation_count() > 0, true);
    TEST_CHECK(success.view->layout, VIEW_STACK);
    TEST_CHECK(success.view->root->window_count, 2);
    TEST_CHECK(unrelated->root, unrelated_before.root);
    TEST_CHECK(unrelated->layout, unrelated_before.layout);
    TEST_CHECK(unrelated->flags, unrelated_before.flags);
    TEST_CHECK(unrelated->window_gap, unrelated_before.window_gap);
    TEST_CHECK(unrelated->split_ratio, unrelated_before.split_ratio);
    TEST_CHECK(unrelated->scaffold_fingerprint, unrelated_before.scaffold_fingerprint);
    TEST_CHECK(memcmp(unrelated->runtime_ownership, unrelated_before.runtime_ownership,
                      sizeof(unrelated->runtime_ownership)), 0);
    table_remove(&g_space_manager.view, &unrelated_sid);
    view_destroy(unrelated);
    free(unrelated);
    test_ordered_free(&success);
    TEST_CHECK(declarative_space_test_outstanding_allocations(), 0U);
    TEST_CHECK(space_manager_layout_outstanding, 0U);

    for (size_t ordinal = 1; ordinal <= 3; ++ordinal) {
        struct test_ordered t;
        TEST_CHECK(test_ordered_init(&t), true);
        struct window_node *root_before = t.view->root;
        struct bucket **buckets_before = g_window_manager.managed_window.buckets;
        space_manager_layout_fail_ordinal = ordinal;
        TEST_CHECK(space_manager_set_layout_for_view(&g_space_manager, t.view, VIEW_STACK), false);
        TEST_CHECK(t.view->root, root_before);
        TEST_CHECK(t.view->layout, VIEW_BSP);
        TEST_CHECK(g_window_manager.managed_window.buckets, buckets_before);
        TEST_CHECK(window_manager_find_managed_window(&g_window_manager, &t.a), t.view);
        TEST_CHECK(window_manager_find_managed_window(&g_window_manager, &t.b), t.view);
        space_manager_layout_fail_ordinal = 0;
        test_ordered_free(&t);
        TEST_CHECK(space_manager_layout_outstanding, 0U);
    }

    struct test_ordered allocation_probe;
    TEST_CHECK(test_ordered_init(&allocation_probe), true);
    declarative_space_test_fail_allocation_at(0);
    TEST_CHECK(space_manager_set_layout_for_view(&g_space_manager, allocation_probe.view, VIEW_STACK), true);
    size_t allocation_count = declarative_space_test_allocation_count();
    test_ordered_free(&allocation_probe);
    TEST_CHECK(allocation_count > 0, true);
    TEST_CHECK(declarative_space_test_outstanding_allocations(), 0U);

    for (size_t ordinal = 1; ordinal <= allocation_count; ++ordinal) {
        struct test_ordered t;
        TEST_CHECK(test_ordered_init(&t), true);
        struct window_node *root_before = t.view->root;
        struct declarative_space_root_before_image image_before;
        TEST_CHECK(declarative_space_validate_root(t.view, &image_before), true);
        struct bucket **buckets_before = g_window_manager.managed_window.buckets;
        int count_before = g_window_manager.managed_window.count;
        uint64_t flags_before = t.view->flags;
        struct declarative_runtime_cell ownership_before[DECLARATIVE_RUNTIME_SPACE_FIELD_COUNT];
        memcpy(ownership_before, t.view->runtime_ownership, sizeof(ownership_before));
        declarative_space_test_fail_allocation_at(ordinal);
        TEST_CHECK(space_manager_set_layout_for_view(&g_space_manager, t.view, VIEW_STACK), false);
        struct declarative_space_root_before_image image_after;
        TEST_CHECK(declarative_space_validate_root(t.view, &image_after), true);
        TEST_CHECK(t.view->root, root_before);
        TEST_CHECK(image_after.fingerprint, image_before.fingerprint);
        TEST_CHECK(t.view->layout, VIEW_BSP);
        TEST_CHECK(t.view->flags, flags_before);
        TEST_CHECK(memcmp(t.view->runtime_ownership, ownership_before, sizeof(ownership_before)), 0);
        TEST_CHECK(g_window_manager.managed_window.buckets, buckets_before);
        TEST_CHECK(g_window_manager.managed_window.count, count_before);
        TEST_CHECK(window_manager_find_managed_window(&g_window_manager, &t.a), t.view);
        TEST_CHECK(window_manager_find_managed_window(&g_window_manager, &t.b), t.view);
        declarative_space_test_fail_allocation_at(0);
        test_ordered_free(&t);
        TEST_CHECK(declarative_space_test_outstanding_allocations(), 0U);
    }
    declarative_space_test_fail_allocation_at(0);
    space_manager_layout_fail_ordinal = 0;
})

TEST_FUNC(imperative_layout_transaction_synthesizes_identity_for_empty_uuid,
{
    struct test_ordered t;
    bool initialized = test_ordered_init(&t);
    TEST_CHECK(initialized, true);
    if (!initialized) return result;

    t.view->uuid = CFStringCreateCopy(NULL, CFSTR(""));
    TEST_CHECK(t.view->uuid != NULL, true);
    if (!t.view->uuid) {
        test_ordered_free(&t);
        return result;
    }
    TEST_CHECK(CFStringGetLength(t.view->uuid), 0L);

    TEST_CHECK(space_manager_set_layout_for_view(&g_space_manager, t.view, VIEW_STACK), true);
    TEST_CHECK(t.view->layout, VIEW_STACK);
    TEST_CHECK(t.view->root->window_count, 2);
    TEST_CHECK(window_manager_find_managed_window(&g_window_manager, &t.a), t.view);
    TEST_CHECK(window_manager_find_managed_window(&g_window_manager, &t.b), t.view);

    test_ordered_free(&t);
    TEST_CHECK(declarative_space_test_outstanding_allocations(), 0U);
    TEST_CHECK(space_manager_layout_outstanding, 0U);
})

TEST_FUNC(imperative_float_layout_uses_no_external_inventory_and_removes_mappings,
{
    struct test_ordered t;
    TEST_CHECK(test_ordered_init(&t), true);
    test_ordered_layout_inventory_fails = true;
    TEST_CHECK(space_manager_set_layout_for_view(&g_space_manager, t.view, VIEW_FLOAT), true);
    TEST_CHECK(t.view->layout, VIEW_FLOAT);
    TEST_CHECK(t.view->root != NULL, true);
    TEST_CHECK(t.view->root->window_count, 0);
    TEST_CHECK(window_manager_find_managed_window(&g_window_manager, &t.a), NULL);
    TEST_CHECK(window_manager_find_managed_window(&g_window_manager, &t.b), NULL);
    TEST_CHECK(declarative_space_test_outstanding_allocations(), 0U);
    TEST_CHECK(space_manager_layout_outstanding, 0U);
    test_ordered_layout_inventory_fails = false;
    test_ordered_free(&t);
})

TEST_FUNC(imperative_global_layout_commits_detached_roots_and_runtime_ownership,
{
    struct test_ordered t;
    TEST_CHECK(test_ordered_init(&t), true);
    declarative_runtime_reset_operation_ops();
    t.view->scaffold_fingerprint = 91;
    t.view->scaffold_primary[0] = t.a.id;
    struct declarative_value stack = { .present = true, .enumeration = VIEW_STACK };
    TEST_CHECK(declarative_apply_runtime_setting(DECLARATIVE_CONFIG_LAYOUT, &stack, 0), DECLARATIVE_APPLY_OK);
    TEST_CHECK(g_space_manager.layout, VIEW_STACK);
    TEST_CHECK(t.view->layout, VIEW_STACK);
    TEST_CHECK(t.view->root->window_count, 2);
    TEST_CHECK(t.view->scaffold_fingerprint, 0ULL);
    TEST_CHECK(g_declarative_runtime_state.global[DECLARATIVE_CONFIG_LAYOUT].present, true);
    TEST_CHECK(g_declarative_runtime_state.global[DECLARATIVE_CONFIG_LAYOUT].value.integer, VIEW_STACK);

    test_ordered_layout_inventory_fails = true;
    struct declarative_value floating = { .present = true, .enumeration = VIEW_FLOAT };
    TEST_CHECK(declarative_apply_runtime_setting(DECLARATIVE_CONFIG_LAYOUT, &floating, 0), DECLARATIVE_APPLY_OK);
    TEST_CHECK(g_space_manager.layout, VIEW_FLOAT);
    TEST_CHECK(t.view->layout, VIEW_FLOAT);
    TEST_CHECK(window_manager_find_managed_window(&g_window_manager, &t.a), NULL);
    TEST_CHECK(window_manager_find_managed_window(&g_window_manager, &t.b), NULL);
    TEST_CHECK(g_declarative_runtime_state.global[DECLARATIVE_CONFIG_LAYOUT].value.integer, VIEW_FLOAT);
    TEST_CHECK(declarative_space_test_outstanding_allocations(), 0U);
    TEST_CHECK(space_manager_layout_outstanding, 0U);
    test_ordered_layout_inventory_fails = false;
    test_ordered_free(&t);
})

TEST_FUNC(window_inventory_failure_preserves_and_empty_success_clears_membership,
{
    struct test_ordered t;
    bool initialized = test_ordered_init(&t);
    TEST_CHECK(initialized, true);
    if (!initialized) return result;

    TEST_CHECK(window_manager_reconcile_windows_on_space(&g_window_manager, t.view, NULL, 0, false), false);
    TEST_CHECK(view_find_window_node(t.view, t.a.id) != NULL, true);
    TEST_CHECK(view_find_window_node(t.view, t.b.id) != NULL, true);
    TEST_CHECK(window_manager_find_managed_window(&g_window_manager, &t.a) == t.view, true);
    TEST_CHECK(window_manager_find_managed_window(&g_window_manager, &t.b) == t.view, true);

    TEST_CHECK(window_manager_reconcile_windows_on_space(&g_window_manager, t.view, NULL, 0, true), true);
    TEST_CHECK(view_find_window_node(t.view, t.a.id) == NULL, true);
    TEST_CHECK(view_find_window_node(t.view, t.b.id) == NULL, true);
    TEST_CHECK(window_manager_find_managed_window(&g_window_manager, &t.a) == NULL, true);
    TEST_CHECK(window_manager_find_managed_window(&g_window_manager, &t.b) == NULL, true);
    test_ordered_free(&t);
});

#define TEST_ORDERED_DISPLAY_ID UINT32_C(0x7fffffe1)
#define TEST_ORDERED_DISPLAY_UUID CFSTR("4B2AB7F1-6B12-4746-B251-5C03761E0D07")

static struct {
    bool space_visible;
    uint64_t target_space;
    CGError query_status;
    uint8_t ordered_in;
    CGError peer_query_status;
    uint8_t peer_ordered_in;
    bool app_hidden;
    bool ax_minimized;
    bool ax_fullscreen;
    struct window *invalidate_on_query;
    uint64_t token;
    uint64_t scheduled_delay;
    int target_queries;
    int peer_queries;
    int ax_queries;
    int frame_batches;
    int layer_writes;
    uint32_t last_layer_wid;
    int last_layer;
    int membership_requests;
    int unexpected_membership_requests;
} ordered_bsp_test;

static CFArrayRef ordered_bsp_window_spaces(int cid, int selector, CFArrayRef windows)
{
    ++ordered_bsp_test.membership_requests;
    uint32_t wid = 0;
    if (selector != 0x7 || CFArrayGetCount(windows) != 1 ||
        !CFNumberGetValue(CFArrayGetValueAtIndex(windows, 0), kCFNumberSInt32Type, &wid) ||
        (wid != TEST_ORDERED_WID_A && wid != TEST_ORDERED_WID_B)) {
        ++ordered_bsp_test.unexpected_membership_requests;
    }
    uint64_t sid = wid == TEST_ORDERED_WID_A ? ordered_bsp_test.target_space : TEST_ORDERED_SID;
    return cfarray_of_cfnumbers(&sid, sizeof(sid), 1, kCFNumberSInt64Type);
}

static CFStringRef ordered_bsp_space_display(int cid, uint64_t sid)
{
    return sid == TEST_ORDERED_SID ? CFRetain(TEST_ORDERED_DISPLAY_UUID) : NULL;
}

static CGDirectDisplayID ordered_bsp_display_id(CFUUIDRef uuid)
{
    return TEST_ORDERED_DISPLAY_ID;
}

static CFUUIDRef ordered_bsp_display_uuid(CGDirectDisplayID did)
{
    return did == TEST_ORDERED_DISPLAY_ID ? CFUUIDCreateFromString(NULL, TEST_ORDERED_DISPLAY_UUID) : NULL;
}

static uint64_t ordered_bsp_current_space(int cid, CFStringRef uuid)
{
    if (!CFEqual(uuid, TEST_ORDERED_DISPLAY_UUID)) return 0;
    return ordered_bsp_test.space_visible ? TEST_ORDERED_SID : TEST_ORDERED_OTHER_SID;
}

static uint32_t ordered_bsp_active_display(void) { return TEST_ORDERED_DISPLAY_ID; }
static CFStringRef ordered_bsp_uuidless_space(uint64_t sid) { return NULL; }

static bool ordered_bsp_inventory_changed(struct space_manager *sm) { return true; }
static struct window *ordered_bsp_find_focus(struct window_manager *wm) { return window_manager_find_window(wm, 42); }

static int ordered_bsp_highlight_refreshes;
static void ordered_bsp_active_highlight(struct window_manager *wm, uint32_t wid, const CGRect *frame)
{
    ++ordered_bsp_highlight_refreshes;
}

TEST_FUNC(mocked_upstream_display_change_and_space_change_both_reconcile_focus,
    TEST_OVERRIDE(test_space_platform, ((struct test_space_platform_ops) {
        .copy_space_display = ordered_bsp_space_display,
        .get_current_space = ordered_bsp_current_space,
        .get_display_id = ordered_bsp_display_id,
        .copy_display_uuid = ordered_bsp_display_uuid
    }));
    TEST_OVERRIDE(ordered_bsp_test.space_visible, true);
    TEST_OVERRIDE(event_loop_test_active_display_id, ordered_bsp_active_display);
    TEST_OVERRIDE(space_manager_test_active_space_id, TEST_ORDERED_SID);
    TEST_OVERRIDE(g_window_manager, (struct window_manager) { .menubar_opacity = 1.0f });
    TEST_OVERRIDE(g_mouse_state, (struct mouse_state) {0});
    TEST_OVERRIDE(event_loop_refresh_space_inventory, ordered_bsp_inventory_changed);
    TEST_OVERRIDE(event_loop_space_focused_window, ordered_bsp_find_focus);
    TEST_OVERRIDE(g_window_notification_rebuild_count, 0);
    TEST_OVERRIDE(hotkey_manager.front_pid, 17);
    TEST_SAVE(hotkey_manager.front_window_title);
    TEST_OVERRIDE(g_mission_control_mode, MISSION_CONTROL_MODE_SHOW);
    TEST_OVERRIDE(g_menu_bar_manager.initialized, false);
    TEST_OVERRIDE(g_display_manager.current_display_id, 1);
    TEST_SAVE(g_display_manager.last_display_id);
    TEST_OVERRIDE(g_space_manager.current_space_id, TEST_ORDERED_OTHER_SID);
    TEST_SAVE(g_space_manager.last_space_id);
    TEST_SAVE(g_space_manager.view);
    TEST_SAVE(g_pending_space_gesture);
    TEST_OVERRIDE(g_signal_event[SIGNAL_SPACE_CHANGED], NULL);
    TEST_OVERRIDE(g_signal_event[SIGNAL_DISPLAY_CHANGED], NULL);
    TEST_OVERRIDE(window_manager_test_active_window_highlight_refresh_observer, ordered_bsp_active_highlight);
    TEST_OVERRIDE(ordered_bsp_highlight_refreshes, 0);
    TEST_OVERRIDE(event_loop_test_copy_space_uuid, ordered_bsp_uuidless_space);
    struct view active = { .sid = TEST_ORDERED_SID, .declarative_identity = {
        .sid = TEST_ORDERED_SID, .parent_did = TEST_ORDERED_DISPLAY_ID, .parent_display_uuid = "verified-display"
    } };
    active.declarative_identity.fingerprint = declarative_space_identity_fingerprint(&active.declarative_identity);
    table_init(&g_space_manager.view, 8, hash_view, compare_view);
    table_add(&g_space_manager.view, &active.sid, &active);
    struct application app = { .pid = 17 };
    struct window found = { .id = 42, .application = &app, .title = CFSTR("Recovered") };
    struct window_manager *wm = &g_window_manager;
    table_init(&wm->window, 4, hash_wm, compare_wm);
    table_init(&wm->managed_window, 4, hash_wm, compare_wm);
    table_init(&wm->window_lost_focused_event, 4, hash_wm, compare_wm);
    table_add(&wm->window, &found.id, &found);
    for (int i = 0; i < 2; ++i) {
        g_pending_space_gesture.sid = TEST_ORDERED_SID;
        TEST_CHECK(window_manager_add_lost_focused_event(wm, found.id), true);
        if (i == 0) EVENT_HANDLER_DISPLAY_CHANGED(NULL, 0);
        else EVENT_HANDLER_SPACE_CHANGED(NULL, 0);
        TEST_CHECK(g_pending_space_gesture.sid, 0ULL);
        TEST_CHECK(g_space_manager.current_space_id, TEST_ORDERED_SID);
        TEST_CHECK(g_window_notification_rebuild_count, i + 1);
        TEST_CHECK(wm->focused_window_id, found.id);
        TEST_CHECK(window_manager_find_lost_focused_event(wm, found.id), false);
        TEST_CHECK(strcmp(hotkey_manager.front_window_title, "Recovered"), 0);
        TEST_CHECK(ordered_bsp_highlight_refreshes, 2 * (i + 1));
        event_loop_clear_window_identity(wm, found.id);
    }
    table_free(&wm->window_lost_focused_event);
    table_free(&wm->managed_window);
    table_free(&wm->window);
    table_free(&g_space_manager.view);
)

static CGError ordered_bsp_query(int cid, uint32_t wid, uint8_t *ordered_in)
{
    if (wid == TEST_ORDERED_WID_B) {
        ++ordered_bsp_test.peer_queries;
        *ordered_in = ordered_bsp_test.peer_ordered_in;
        return ordered_bsp_test.peer_query_status;
    }
    ++ordered_bsp_test.target_queries;
    *ordered_in = ordered_bsp_test.ordered_in;
    if (ordered_bsp_test.invalidate_on_query) ordered_bsp_test.invalidate_on_query->id_ptr = NULL;
    return ordered_bsp_test.query_status;
}

static uint64_t ordered_bsp_schedule_space(uint32_t wid)
{
    return wid == TEST_ORDERED_WID_B ? TEST_ORDERED_SID : 0;
}

static void ordered_bsp_schedule(uint64_t sid, uint64_t token, uint64_t delay)
{
    ordered_bsp_test.token = sid == TEST_ORDERED_SID ? token : 0;
    ordered_bsp_test.scheduled_delay = delay;
}

static bool ordered_bsp_application_hidden(struct application *application)
{
    return ordered_bsp_test.app_hidden;
}

static AXError ordered_bsp_ax_batch(AXUIElementRef ref, CFArrayRef attributes,
                                    AXCopyMultipleAttributeOptions options, CFArrayRef *values)
{
    ++ordered_bsp_test.ax_queries;
    if ((uintptr_t) ref != TEST_ORDERED_WID_A || CFArrayGetCount(attributes) != 2 ||
        !CFEqual(CFArrayGetValueAtIndex(attributes, 0), kAXMinimizedAttribute) ||
        !CFEqual(CFArrayGetValueAtIndex(attributes, 1), kAXFullscreenAttribute)) return kAXErrorFailure;
    const void *states[] = {
        ordered_bsp_test.ax_minimized ? kCFBooleanTrue : kCFBooleanFalse,
        ordered_bsp_test.ax_fullscreen ? kCFBooleanTrue : kCFBooleanFalse
    };
    *values = CFArrayCreate(NULL, states, array_count(states), &kCFTypeArrayCallBacks);
    return *values ? kAXErrorSuccess : kAXErrorFailure;
}

static AXError ordered_bsp_ax_single(AXUIElementRef ref, CFStringRef attribute, CFTypeRef *value)
{
    return kAXErrorFailure;
}

static bool ordered_bsp_transport(char *bytes, size_t length)
{
    return false;
}

static void ordered_bsp_layer_write(uint32_t wid, int layer)
{
    ++ordered_bsp_test.layer_writes;
    ordered_bsp_test.last_layer_wid = wid;
    ordered_bsp_test.last_layer = layer;
}

static void ordered_bsp_update(struct view *view, void *context)
{
    window_node_update(view, view->root);
}

static void ordered_bsp_frames(struct window_capture *captures, int count) { ++ordered_bsp_test.frame_batches; }
static void ordered_bsp_highlight(struct window_manager *wm) {}
static int ordered_bsp_focus_signals;
static void ordered_bsp_focus_signal(struct window *window) { ++ordered_bsp_focus_signals; }
static void ordered_bsp_frame_highlight(struct window_manager *wm, uint32_t wid, const CGRect *frame) {}
static CFArrayRef ordered_bsp_application_windows(struct application *application) { return NULL; }

static bool ordered_bsp_dispatch(bool inventory_includes_target)
{
    if (!ordered_bsp_test.token) return false;
    struct window_server_window_record records[] = {
        { .id = TEST_ORDERED_WID_B, .valid_fields = WINDOW_SERVER_WINDOW_FIELD_BASE },
        { .id = TEST_ORDERED_WID_A, .valid_fields = WINDOW_SERVER_WINDOW_FIELD_BASE }
    };
    int count = inventory_includes_target ? 2 : 1;
    CFArrayRef candidates = space_window_inventory_candidates(records, count);
    if (!candidates) return false;
    space_window_inventory_set_snapshot(records, count);
    space_window_inventory_test.candidate_result = candidates;
    ts_reset();
    window_reconcile_test_dispatch(TEST_ORDERED_SID, ordered_bsp_test.token);
    ordered_bsp_test.token = 0;
    space_window_inventory_test.candidate_result = NULL;
    CFRelease(candidates);
    return true;
}

static bool ordered_bsp_reconcile(bool inventory_includes_target)
{
    window_reconcile_schedule(window_manager_find_window(&g_window_manager, TEST_ORDERED_WID_B));
    return ordered_bsp_dispatch(inventory_includes_target);
}

// Check both directions of ownership; the tree count also rejects duplicate restoration.
#define TEST_ORDERED_BSP_STATE(flagged, tiled) do { \
    int bsp_count = 0; \
    view_find_window_list(&view, &bsp_count); \
    TEST_CHECK(bsp_count, (tiled) ? 2 : 1); \
    TEST_CHECK(g_window_manager.managed_window.count, (tiled) ? 2 : 1); \
    TEST_CHECK(window_check_flag(&target, WINDOW_ORDERED_OUT), (flagged)); \
    TEST_CHECK(view_find_window_node(&view, target.id) != NULL, (tiled)); \
    TEST_CHECK(window_manager_find_managed_window(&g_window_manager, &target), (tiled) ? &view : NULL); \
    TEST_CHECK(view_find_window_node(&view, peer.id) != NULL, true); \
    TEST_CHECK(window_manager_find_managed_window(&g_window_manager, &peer), &view); \
} while (0)

TEST_FUNC(mocked_upstream_window_reconcile_bsp_missed_order_out,
{
    TEST_OVERRIDE(test_space_platform, ((struct test_space_platform_ops) {
        .copy_window_spaces = ordered_bsp_window_spaces,
        .copy_space_display = ordered_bsp_space_display,
        .get_current_space = ordered_bsp_current_space,
        .get_display_id = ordered_bsp_display_id,
        .copy_display_uuid = ordered_bsp_display_uuid
    }));
    TEST_OVERRIDE(view_test_platform_ops, ((struct view_test_platform_ops) { .update_windows = ordered_bsp_update }));
    TEST_OVERRIDE(window_manager_test_animate_observer, ordered_bsp_frames);
    TEST_OVERRIDE(window_manager_test_active_window_highlight_refresh_observer, ordered_bsp_frame_highlight);
    TEST_OVERRIDE(scripting_addition_transport, ordered_bsp_transport);
    TEST_OVERRIDE(window_manager_test_layer_observer, ordered_bsp_layer_write);
    TEST_OVERRIDE(g_window_manager.focused_window_id, 0);
    TEST_OVERRIDE(g_window_manager.last_window_id, 0);
    TEST_SAVE(g_window_manager.focused_window_psn);
    TEST_OVERRIDE(g_window_manager.enable_window_opacity, false);
    TEST_OVERRIDE(g_window_manager.disable_window_sublayer_auto, false);
    TEST_OVERRIDE(g_space_manager.window_placement, CHILD_SECOND);
    TEST_OVERRIDE(g_mouse_state, ((struct mouse_state) {0}));
    TEST_OVERRIDE(g_mission_control_mode, MISSION_CONTROL_MODE_INACTIVE);
    TEST_OVERRIDE(g_menu_bar_manager.initialized, false);
    TEST_OVERRIDE(declarative_installed.has_scaffold, false);
    TEST_OVERRIDE(g_verbose, false);
    TEST_OVERRIDE(window_manager_test_application_window_list, ordered_bsp_application_windows);
    TEST_OVERRIDE(window_test_space_for_id, NULL);
    TEST_OVERRIDE(window_test_membership_copy_spaces, ordered_bsp_window_spaces);
    TEST_OVERRIDE(event_loop_window_is_ordered_in, ordered_bsp_query);
    TEST_OVERRIDE(event_loop_test_window_reconcile_ordered_query, ordered_bsp_query);
    TEST_OVERRIDE(event_loop_test_window_reconcile_space, ordered_bsp_schedule_space);
    TEST_OVERRIDE(event_loop_test_window_reconcile_schedule, ordered_bsp_schedule);
    TEST_OVERRIDE(event_loop_test_window_reconcile_application_hidden, ordered_bsp_application_hidden);
    TEST_OVERRIDE(window_ax_snapshot_copy_multiple, ordered_bsp_ax_batch);
    TEST_OVERRIDE(window_ax_snapshot_copy_single, ordered_bsp_ax_single);
    TEST_OVERRIDE(event_loop_test_window_reconcile_visible, NULL);
    TEST_OVERRIDE(event_loop_test_window_reconcile_user, test_ordered_layout_user_space);
    TEST_OVERRIDE(event_loop_test_window_reconcile_window_on_space, NULL);
    TEST_OVERRIDE(event_loop_test_window_reconcile_validate, NULL);
    TEST_OVERRIDE(event_loop_test_window_reconcile_restore_window, NULL);
    TEST_OVERRIDE(event_loop_test_window_reconcile_refresh_highlight, ordered_bsp_highlight);
    TEST_SAVE(g_space_manager.view);
    TEST_SAVE(g_window_manager.managed_window);
    if (!result) return result;
    memset(&ordered_bsp_test, 0, sizeof(ordered_bsp_test));
    ordered_bsp_test.space_visible = true;
    ordered_bsp_test.target_space = TEST_ORDERED_SID;
    ordered_bsp_test.peer_ordered_in = 1;

    struct view view = { .sid = TEST_ORDERED_SID, .layout = VIEW_BSP, .split_type = SPLIT_X, .split_ratio = 0.5f };
    view_set_flag(&view, VIEW_IS_VALID);
    view.root = calloc(1, sizeof(*view.root));
    TEST_CHECK(view.root != NULL, true);
    if (!view.root) return result;
    view.root->area = (struct area) { .w = 1000.0f, .h = 700.0f };
    struct space_window_inventory_test_fixture inventory;
    space_window_inventory_test_begin(&inventory);
    table_init(&g_space_manager.view, 8, hash_view, compare_view);
    table_init(&g_window_manager.managed_window, 8, hash_wm, compare_wm);
    table_add(&g_space_manager.view, &view.sid, &view);

    struct application application = { .name = "test" };
    struct window target, peer;
    test_ordered_window_init(&target, &application, TEST_ORDERED_WID_A);
    test_ordered_window_init(&peer, &application, TEST_ORDERED_WID_B);
    target.ref = (AXUIElementRef) (uintptr_t) target.id;
    TEST_CHECK(window_manager_add_window(&g_window_manager, &target), true);
    TEST_CHECK(window_manager_add_window(&g_window_manager, &peer), true);
    TEST_CHECK(window_manager_tile_window_on_space(&g_space_manager, &g_window_manager, &target, view.sid, 0, false), MANAGED_WINDOW_SUCCESS);
    TEST_CHECK(window_manager_tile_window_on_space(&g_space_manager, &g_window_manager, &peer, view.sid, 0, false), MANAGED_WINDOW_SUCCESS);
    ordered_bsp_test.layer_writes = 0;
    void *event_wid = (void *)(uintptr_t) target.id;
    TEST_ORDERED_BSP_STATE(false, true);

    // Call-count benchmark for the visibility scan alone (not inventory validation).
    uint32_t visible_ids[] = { target.id, peer.id };
    ordered_bsp_test.ordered_in = 1;
    ordered_bsp_test.membership_requests = 0;
    bool focused_out = false;
    for (int i = 0; i < 100; ++i) {
        TEST_CHECK(window_reconcile_order_out_windows(&view, visible_ids, 2, &focused_out), false);
    }
    TEST_CHECK(ordered_bsp_test.target_queries, 100);
    TEST_CHECK(ordered_bsp_test.peer_queries, 100);
    TEST_CHECK(ordered_bsp_test.membership_requests, 0);
    TEST_CHECK(ordered_bsp_test.ax_queries, 0);
    ordered_bsp_test.target_queries = ordered_bsp_test.peer_queries = 0;

    // A spurious 816 (e.g. a Space switch) must not untile a confirmed order-in.
    ordered_bsp_test.ordered_in = 1;
    EVENT_HANDLER_SLS_WINDOW_IS_INVISIBLE(event_wid, 0);
    TEST_CHECK(ordered_bsp_test.target_queries, 1);
    TEST_ORDERED_BSP_STATE(false, true);

    // Neither an 816 nor inventory absence overrides an unknown native order sample.
    ordered_bsp_test.query_status = kCGErrorFailure;
    uint16_t flags_before = target.flags;
    for (uint8_t byte = 0; byte <= 1; ++byte) {
        ordered_bsp_test.ordered_in = byte;
        ordered_bsp_test.target_queries = 0;
        EVENT_HANDLER_SLS_WINDOW_IS_INVISIBLE(event_wid, 0);
        TEST_CHECK(ordered_bsp_reconcile(false), true);
        TEST_CHECK(ordered_bsp_test.target_queries, 2);
        TEST_ORDERED_BSP_STATE(false, true);
        TEST_CHECK(target.flags, flags_before);
    }
    TEST_CHECK(ordered_bsp_test.ax_queries, 0);
    TEST_CHECK(ordered_bsp_test.layer_writes, 0);

    // Reconstruct the original topology by restoring after each inventory case.
    // Case 0 reaches the deferred handler via real managed peer focus scheduling.
    // Case 1 still untiles even with the target in inventory and an unknown peer.
    for (int includes_target = 0; includes_target <= 1; ++includes_target) {
        TEST_CHECK(window_manager_should_manage_window(&target), true);
        TEST_ORDERED_BSP_STATE(false, true);
        ordered_bsp_test.ordered_in = 0;
        ordered_bsp_test.query_status = kCGErrorSuccess;
        ordered_bsp_test.peer_query_status = includes_target ? kCGErrorFailure : kCGErrorSuccess;
        ordered_bsp_test.peer_ordered_in = includes_target ? 0 : 1;
        ordered_bsp_test.target_queries = 0;
        ordered_bsp_test.peer_queries = 0;
        ordered_bsp_test.layer_writes = 0;
        ordered_bsp_test.frame_batches = 0;
        int snapshots = space_window_inventory_test.snapshot_calls;
        if (!includes_target) {
            window_did_receive_focus(&g_window_manager, &g_mouse_state, &peer);
            TEST_CHECK(ordered_bsp_test.scheduled_delay, (uint64_t) WINDOW_RECONCILE_DELAY_MS);
            TEST_CHECK(ordered_bsp_dispatch(false), true);
        } else {
            TEST_CHECK(ordered_bsp_reconcile(true), true);
        }
        TEST_CHECK(space_window_inventory_test.snapshot_expected_count, 1 + includes_target);
        TEST_CHECK(space_window_inventory_test.snapshot_calls, snapshots + 1);
        TEST_CHECK(space_window_inventory_test.candidate_space_count, 1L);
        TEST_CHECK(space_window_inventory_test.candidate_spaces[0], TEST_ORDERED_SID);
        TEST_CHECK(ordered_bsp_test.target_queries, 1);
        TEST_CHECK(ordered_bsp_test.peer_queries, 1);
        TEST_CHECK(ordered_bsp_test.layer_writes, 1);
        TEST_CHECK(ordered_bsp_test.last_layer_wid, target.id);
        TEST_CHECK(ordered_bsp_test.last_layer, LAYER_NORMAL);
        TEST_CHECK(ordered_bsp_test.frame_batches, 1);
        TEST_ORDERED_BSP_STATE(true, false);
        TEST_CHECK(window_manager_should_manage_window(&target), false);

        // Restore once, without an 815. The same pass must not resample the new tile.
        ordered_bsp_test.ordered_in = 1;
        ordered_bsp_test.peer_ordered_in = 1;
        ordered_bsp_test.target_queries = 0;
        TEST_CHECK(ordered_bsp_reconcile(true), true);
        TEST_CHECK(ordered_bsp_test.target_queries, 1);
        TEST_CHECK(ordered_bsp_test.layer_writes, 2);
        TEST_CHECK(ordered_bsp_test.last_layer_wid, target.id);
        TEST_CHECK(ordered_bsp_test.last_layer, LAYER_BELOW);
        TEST_ORDERED_BSP_STATE(false, true);
        TEST_CHECK(ordered_bsp_reconcile(true), true);
        TEST_CHECK(ordered_bsp_test.layer_writes, 2);
        TEST_ORDERED_BSP_STATE(false, true);
    }

    // Inactive Space is a gate for the new branch as well as restoration/inventory.
    ordered_bsp_test.ordered_in = 0;
    ordered_bsp_test.space_visible = false;
    ordered_bsp_test.target_queries = 0;
    ordered_bsp_test.peer_queries = 0;
    int snapshots = space_window_inventory_test.snapshot_calls;
    TEST_CHECK(ordered_bsp_reconcile(true), true);
    TEST_CHECK(ordered_bsp_test.target_queries, 0);
    TEST_CHECK(ordered_bsp_test.peer_queries, 0);
    TEST_CHECK(space_window_inventory_test.snapshot_calls, snapshots);
    TEST_ORDERED_BSP_STATE(false, true);
    ordered_bsp_test.space_visible = true;

    // A view's cached membership is not proof of current Space membership.
    ordered_bsp_test.target_space = TEST_ORDERED_OTHER_SID;
    int ax_before = ordered_bsp_test.ax_queries;
    TEST_CHECK(ordered_bsp_reconcile(true), true);
    TEST_CHECK(ordered_bsp_test.target_queries, 1);
    TEST_CHECK(ordered_bsp_test.ax_queries, ax_before);
    ordered_bsp_test.target_queries = 0;
    TEST_ORDERED_BSP_STATE(false, true);
    ordered_bsp_test.target_space = TEST_ORDERED_SID;

    ordered_bsp_test.layer_writes = 0;
    g_mouse_state.native_move = (struct native_move_state) { .window_id = target.id, .dragging = true };
    TEST_CHECK(ordered_bsp_reconcile(true), true);
    TEST_CHECK(ordered_bsp_test.target_queries, 0);
    TEST_ORDERED_BSP_STATE(false, true);
    g_mouse_state.native_move = (struct native_move_state) {0};

    // Live transitions may precede their normal events; none is a missed 816.
    ordered_bsp_test.app_hidden = true;
    TEST_CHECK(ordered_bsp_reconcile(true), true);
    TEST_ORDERED_BSP_STATE(false, true);
    ordered_bsp_test.app_hidden = false;
    ordered_bsp_test.ax_minimized = true;
    TEST_CHECK(ordered_bsp_reconcile(true), true);
    TEST_ORDERED_BSP_STATE(false, true);
    ordered_bsp_test.ax_minimized = false;
    ordered_bsp_test.ax_fullscreen = true;
    TEST_CHECK(ordered_bsp_reconcile(true), true);
    TEST_ORDERED_BSP_STATE(false, true);
    ordered_bsp_test.ax_fullscreen = false;
    ordered_bsp_test.invalidate_on_query = &target;
    TEST_CHECK(ordered_bsp_reconcile(true), true);
    TEST_ORDERED_BSP_STATE(false, true);
    ordered_bsp_test.invalidate_on_query = NULL;
    target.id_ptr = &target.id;
    TEST_CHECK(ordered_bsp_test.layer_writes, 0);

    // An unavailable inventory must not suppress the confirmed state or its flush.
    space_window_inventory_test.snapshot_available = false;
    ordered_bsp_test.frame_batches = 0;
    TEST_CHECK(ordered_bsp_reconcile(false), true);
    TEST_ORDERED_BSP_STATE(true, false);
    TEST_CHECK(ordered_bsp_test.frame_batches, 1);
    space_window_inventory_test.snapshot_available = true;
    ordered_bsp_test.ordered_in = 1;
    TEST_CHECK(ordered_bsp_reconcile(true), true);
    TEST_ORDERED_BSP_STATE(false, true);

    // A tab orders out, its sibling is now AX-focused, but no WINDOW_FOCUSED arrives.
    TEST_OVERRIDE(window_manager_test_focused_window, &peer);
    TEST_OVERRIDE(event_loop_window_focus_push_signal, ordered_bsp_focus_signal);
    TEST_OVERRIDE(ordered_bsp_focus_signals, 0);
    g_window_manager.focused_window_id = target.id;
    ordered_bsp_test.peer_query_status = kCGErrorSuccess;
    ordered_bsp_test.token = 0;
    ordered_bsp_test.ordered_in = 0;
    EVENT_HANDLER_SLS_WINDOW_IS_INVISIBLE(event_wid, 0);
    TEST_CHECK(ordered_bsp_dispatch(false), true);
    TEST_CHECK(g_window_manager.focused_window_id, peer.id);
    TEST_CHECK(g_window_manager.last_window_id, target.id);
    TEST_CHECK(ordered_bsp_focus_signals, 1);
    TEST_ORDERED_BSP_STATE(true, false);
    // Unknown visibility or an unrelated front application must not manufacture focus.
    g_window_manager.focused_window_id = target.id;
    ordered_bsp_test.peer_query_status = kCGErrorFailure;
    TEST_CHECK(ordered_bsp_reconcile(false), true);
    TEST_CHECK(g_window_manager.focused_window_id, target.id);
    ordered_bsp_test.peer_query_status = kCGErrorSuccess;
    struct application other = { .name = "other" };
    peer.application = &other;
    TEST_CHECK(ordered_bsp_reconcile(false), true);
    TEST_CHECK(g_window_manager.focused_window_id, target.id);
    peer.application = &application;
    g_window_manager.focused_window_id = peer.id;
    ordered_bsp_test.ordered_in = 1;
    TEST_CHECK(ordered_bsp_reconcile(true), true);
    TEST_CHECK(ordered_bsp_focus_signals, 1);
    TEST_ORDERED_BSP_STATE(false, true);

    // Creating a tab can remove its predecessor from the view before 816 arrives.
    TEST_OVERRIDE(g_space_manager.current_space_id, TEST_ORDERED_SID);
    g_window_manager.focused_window_id = target.id;
    ordered_bsp_test.ordered_in = 0;
    window_manager_window_did_order_out(&g_window_manager, &target, true);
    window_clear_flag(&target, WINDOW_ORDERED_OUT);
    ordered_bsp_test.token = 0;
    EVENT_HANDLER_SLS_WINDOW_IS_INVISIBLE(event_wid, 0);
    TEST_CHECK(ordered_bsp_dispatch(false), true);
    TEST_CHECK(g_window_manager.focused_window_id, peer.id);
    TEST_CHECK(ordered_bsp_focus_signals, 2);
    ordered_bsp_test.ordered_in = 1;
    TEST_CHECK(ordered_bsp_reconcile(true), true);
    TEST_ORDERED_BSP_STATE(false, true);

    // Closing the selected tab clears its identity before the sibling returns.
    TEST_OVERRIDE(g_process_manager.front_pid, 82);
    application.pid = 82;
    g_window_manager.focused_window_id = 0;
    TEST_CHECK(ordered_bsp_reconcile(true), true);
    TEST_CHECK(g_window_manager.focused_window_id, peer.id);
    TEST_CHECK(ordered_bsp_focus_signals, 3);

    // The delivered 816 transition is unchanged, and unknown 815s cannot undo it.
    ordered_bsp_test.ordered_in = 0;
    ordered_bsp_test.layer_writes = 0;
    EVENT_HANDLER_SLS_WINDOW_IS_INVISIBLE(event_wid, 0);
    TEST_ORDERED_BSP_STATE(true, false);
    TEST_CHECK(ordered_bsp_test.layer_writes, 1);
    ordered_bsp_test.query_status = kCGErrorFailure;
    flags_before = target.flags;
    for (uint8_t byte = 0; byte <= 1; ++byte) {
        ordered_bsp_test.ordered_in = byte;
        ordered_bsp_test.target_queries = 0;
        EVENT_HANDLER_SLS_WINDOW_IS_VISIBLE(event_wid, 0);
        TEST_CHECK(ordered_bsp_reconcile(true), true);
        TEST_CHECK(ordered_bsp_test.target_queries, 2);
        TEST_ORDERED_BSP_STATE(true, false);
        TEST_CHECK(target.flags, flags_before);
    }
    TEST_CHECK(ordered_bsp_test.layer_writes, 1);
    TEST_CHECK(ordered_bsp_test.unexpected_membership_requests, 0);

    view_destroy(&view);
    table_free(&g_window_manager.managed_window);
    table_free(&g_space_manager.view);
    space_window_inventory_test_end(&inventory);
});

#undef TEST_ORDERED_BSP_STATE

TEST_FUNC(window_ordered_query_failure_preserves_state,
{
    struct test_ordered t;
    bool initialized = test_ordered_init(&t);
    TEST_CHECK(initialized, true);
    if (!initialized) return result;

    __auto_type saved_query = event_loop_window_is_ordered_in;
    event_loop_window_is_ordered_in = test_ordered_query_failure;
    EVENT_HANDLER_SLS_WINDOW_IS_INVISIBLE((void *)(intptr_t) t.a.id, 0);
    TEST_CHECK(window_check_flag(&t.a, WINDOW_ORDERED_OUT), false);
    TEST_CHECK(view_find_window_node(t.view, t.a.id) != NULL, true);
    TEST_CHECK(window_manager_find_managed_window(&g_window_manager, &t.a) == t.view, true);

    event_loop_window_is_ordered_in = test_ordered_query_out;
    EVENT_HANDLER_SLS_WINDOW_IS_INVISIBLE((void *)(intptr_t) t.a.id, 0);
    TEST_CHECK(window_check_flag(&t.a, WINDOW_ORDERED_OUT), true);
    TEST_CHECK(view_find_window_node(t.view, t.a.id) == NULL, true);

    event_loop_window_is_ordered_in = test_ordered_query_failure;
    EVENT_HANDLER_SLS_WINDOW_IS_VISIBLE((void *)(intptr_t) t.a.id, 0);
    TEST_CHECK(window_check_flag(&t.a, WINDOW_ORDERED_OUT), true);
    TEST_CHECK(view_find_window_node(t.view, t.a.id) == NULL, true);

    event_loop_window_is_ordered_in = saved_query;
    test_ordered_free(&t);
});

TEST_FUNC(window_ordered_out_leaves_the_tree,
{
    struct test_ordered t;
    bool initialized = test_ordered_init(&t);
    TEST_CHECK(initialized, true);
    if (!initialized) return result;
    TEST_CHECK(view_find_window_node(t.view, t.a.id) != NULL, true);
    TEST_CHECK(view_find_window_node(t.view, t.b.id) != NULL, true);

    EVENT_HANDLER_SLS_WINDOW_IS_INVISIBLE((void *)(intptr_t) t.a.id, 0);

    TEST_CHECK(view_find_window_node(t.view, t.a.id) == NULL, true);
    TEST_CHECK(window_manager_find_managed_window(&g_window_manager, &t.a) == NULL, true);
    TEST_CHECK(view_find_window_node(t.view, t.b.id) != NULL, true);
    test_ordered_free(&t);
});

// Space changes and rule re-evaluation re-tile every window that should be managed,
// so an ordered-out window must stop qualifying, as a minimized one does.
TEST_FUNC(window_ordered_out_stays_unmanaged,
{
    struct test_ordered t;
    bool initialized = test_ordered_init(&t);
    TEST_CHECK(initialized, true);
    if (!initialized) return result;
    TEST_CHECK(window_manager_should_manage_window(&t.a), true);

    EVENT_HANDLER_SLS_WINDOW_IS_INVISIBLE((void *)(intptr_t) t.a.id, 0);

    TEST_CHECK(window_manager_should_manage_window(&t.a), false);
    TEST_CHECK(window_manager_should_manage_window(&t.b), true);
    test_ordered_free(&t);
});

TEST_FUNC(window_ordered_in_is_tiled_again,
{
    struct test_ordered t;
    bool initialized = test_ordered_init(&t);
    TEST_CHECK(initialized, true);
    if (!initialized) return result;
    EVENT_HANDLER_SLS_WINDOW_IS_INVISIBLE((void *)(intptr_t) t.a.id, 0);
    TEST_CHECK(view_find_window_node(t.view, t.a.id) == NULL, true);

    // Ordered in on an inactive space: eligible again, tiled when its space becomes active.
    window_manager_window_did_order_in(&g_window_manager, &t.a, 0);
    TEST_CHECK(window_check_flag(&t.a, WINDOW_ORDERED_OUT), false);
    TEST_CHECK(view_find_window_node(t.view, t.a.id) == NULL, true);

    window_manager_window_did_order_in(&g_window_manager, &t.a, TEST_ORDERED_SID);
    TEST_CHECK(view_find_window_node(t.view, t.a.id) != NULL, true);
    TEST_CHECK(window_manager_find_managed_window(&g_window_manager, &t.a) == t.view, true);
    TEST_CHECK(view_find_window_node(t.view, t.b.id) != NULL, true);
    test_ordered_free(&t);
});

// The window server sends 808 when a window's z-order changes (e.g. its app comes to the front),
// not when it is ordered out: on macOS 27 hiding a window sends no 808 at all.
TEST_FUNC(window_reordered_stays_tiled,
{
    struct test_ordered t;
    bool initialized = test_ordered_init(&t);
    TEST_CHECK(initialized, true);
    if (!initialized) return result;

    EVENT_HANDLER_SLS_WINDOW_ORDERED((void *)(intptr_t) t.a.id, 0);

    TEST_CHECK(view_find_window_node(t.view, t.a.id) != NULL, true);
    TEST_CHECK(window_check_flag(&t.a, WINDOW_ORDERED_OUT), false);
    test_ordered_free(&t);
});

// The events are queued: a visible event for a window that is ordered out again by now changes nothing.
TEST_FUNC(window_visible_event_while_still_ordered_out,
{
    struct test_ordered t;
    bool initialized = test_ordered_init(&t);
    TEST_CHECK(initialized, true);
    if (!initialized) return result;
    EVENT_HANDLER_SLS_WINDOW_IS_INVISIBLE((void *)(intptr_t) t.a.id, 0);

    EVENT_HANDLER_SLS_WINDOW_IS_VISIBLE((void *)(intptr_t) t.a.id, 0);

    TEST_CHECK(window_check_flag(&t.a, WINDOW_ORDERED_OUT), true);
    TEST_CHECK(view_find_window_node(t.view, t.a.id) == NULL, true);
    test_ordered_free(&t);
});

// A floated window stays floating when it comes back.
TEST_FUNC(window_ordered_in_keeps_float,
{
    struct test_ordered t;
    bool initialized = test_ordered_init(&t);
    TEST_CHECK(initialized, true);
    if (!initialized) return result;
    EVENT_HANDLER_SLS_WINDOW_IS_INVISIBLE((void *)(intptr_t) t.a.id, 0);
    window_set_flag(&t.a, WINDOW_FLOAT);

    window_manager_window_did_order_in(&g_window_manager, &t.a, TEST_ORDERED_SID);
    TEST_CHECK(view_find_window_node(t.view, t.a.id) == NULL, true);
    test_ordered_free(&t);
});

TEST_FUNC(macos_version_classifies_named_and_future_releases,
{
    long saved_macos_version = workspace_macos_major_version();

    workspace_set_macos_version(27);
    TEST_CHECK(workspace_macos_major_version(), 27L);
    TEST_CHECK(workspace_is_macos_golden_gate(), true);
    TEST_CHECK(workspace_is_macos_tahoe(), false);
    TEST_CHECK(workspace_is_macos_future(), false);

    workspace_set_macos_version(26);
    TEST_CHECK(workspace_is_macos_tahoe(), true);
    TEST_CHECK(workspace_is_macos_golden_gate(), false);
    TEST_CHECK(workspace_is_macos_future(), false);

    workspace_set_macos_version(28);
    TEST_CHECK(workspace_macos_major_version(), 28L);
    TEST_CHECK(workspace_is_macos_future(), true);
    TEST_CHECK(workspace_is_macos_golden_gate(), false);
    TEST_CHECK(workspace_is_macos_tahoe(), false);

    workspace_set_macos_version(saved_macos_version);
});

static int ordered_in_membership_copy_calls;
static CFArrayRef ordered_in_membership_copy(int cid, int selector, CFArrayRef windows)
{
    (void) cid;
    (void) selector;
    (void) windows;
    ++ordered_in_membership_copy_calls;
    uint64_t spaces[] = { TEST_ORDERED_SID, TEST_ORDERED_OTHER_SID };
    return cfarray_of_cfnumbers(spaces, sizeof(spaces[0]), ordered_in_active_sid_member ? 2 : 1,
                                kCFNumberSInt64Type);
}

TEST_FUNC(window_ordered_in_space_uses_one_membership_query,
{
    struct window window = { .id = TEST_ORDERED_WID_A };
    TEST_OVERRIDE(window_test_membership_copy_spaces, ordered_in_membership_copy);
    event_loop_test_order_in_space_visible = ordered_in_test_space_visible;
    space_manager_test_active_space_id = TEST_ORDERED_OTHER_SID;
    ordered_in_window_sid = TEST_ORDERED_SID;

    // Own Space visible: answered from the first membership entry.
    ordered_in_membership_copy_calls = 0;
    ordered_in_window_sid_visible = true;
    ordered_in_active_sid_member = true;
    TEST_CHECK(event_loop_window_order_in_space(&window), TEST_ORDERED_SID);
    TEST_CHECK(ordered_in_membership_copy_calls, 1);

    // Own Space hidden: falls back to the active Space from the same membership.
    ordered_in_window_sid_visible = false;
    TEST_CHECK(event_loop_window_order_in_space(&window), TEST_ORDERED_OTHER_SID);
    TEST_CHECK(ordered_in_membership_copy_calls, 2);

    // Not on the active Space either.
    ordered_in_active_sid_member = false;
    TEST_CHECK(event_loop_window_order_in_space(&window), 0ULL);

    // Membership helper semantics.
    uint64_t spaces[] = { 5, 9 };
    CFArrayRef list = cfarray_of_cfnumbers(spaces, sizeof(spaces[0]), 2, kCFNumberSInt64Type);
    TEST_CHECK(window_space_membership_contains(list, 9), true);
    TEST_CHECK(window_space_membership_contains(list, 6), false);
    TEST_CHECK(window_space_membership_contains(list, 0), false);
    TEST_CHECK(window_space_membership_contains(NULL, 5), false);
    TEST_CHECK(window_space_membership_contains((CFArrayRef) CFSTR("bad"), 5), false);
    CFRelease(list);
    TEST_CHECK(window_is_on_space(TEST_ORDERED_WID_A, TEST_ORDERED_SID), true);
    TEST_CHECK(window_is_on_space(TEST_ORDERED_WID_A, 0), false);

    TEST_RESTORE(window_test_membership_copy_spaces);
    event_loop_test_order_in_space_visible = NULL;
    space_manager_test_active_space_id = 0;
});

// This correspondence is supplied by the synthetic action script, not
// inferred from order events or recorder observations.
struct native_tab_replay_handoff { uint32_t outgoing; uint32_t incoming; };

static uint32_t native_tab_replay_project(uint32_t wid, struct native_tab_replay_handoff handoff)
{
    return wid == handoff.outgoing ? handoff.incoming : wid;
}

static bool native_tab_replay_nodes_match(const struct window_node *before,
                                          const struct window_node *after,
                                          struct native_tab_replay_handoff handoff)
{
    if (!before || !after) return before == after;
    if (before->split != after->split || before->ratio != after->ratio ||
        before->child != after->child || before->insert_dir != after->insert_dir ||
        before->window_count != after->window_count ||
        !!before->zoom != !!after->zoom ||
        (before->zoom == before->parent) != (after->zoom == after->parent) ||
        before->has_window_areas != after->has_window_areas ||
        memcmp(&before->area, &after->area, sizeof(before->area))) return false;

    for (int i = 0; i < before->window_count; ++i) {
        if (native_tab_replay_project(before->window_list[i], handoff) != after->window_list[i] ||
            native_tab_replay_project(before->window_order[i], handoff) != after->window_order[i] ||
            (before->has_window_areas &&
             memcmp(&before->window_area[i], &after->window_area[i], sizeof(before->window_area[i])))) return false;
    }
    return native_tab_replay_nodes_match(before->left, after->left, handoff) &&
           native_tab_replay_nodes_match(before->right, after->right, handoff);
}

static bool native_tab_replay_same_tile(struct view *before, uint32_t outgoing,
                                        struct view *after, uint32_t incoming)
{
    struct declarative_space_root_before_image before_root, after_root;
    if (!outgoing || !incoming || before->sid != after->sid ||
        !declarative_space_validate_root(before, &before_root) ||
        !declarative_space_validate_root(after, &after_root) ||
        !view_find_window_node(before, outgoing) || !view_find_window_node(after, incoming) ||
        (outgoing != incoming && view_find_window_node(before, incoming))) return false;

    struct native_tab_replay_handoff handoff = { outgoing, incoming };
    struct declarative_space_view_before_image before_view;
    declarative_space_capture_view_before(before, &before_view);
    // A flush between observations can change bookkeeping without moving a tile.
    const uint64_t transient = VIEW_IS_DIRTY | VIEW_IS_VALID;
    before_view.flags = (before_view.flags & ~transient) | (after->flags & transient);
    before_view.insertion_point = native_tab_replay_project(before_view.insertion_point, handoff);
    for (size_t i = 0; i < array_count(before_view.scaffold_primary); ++i) {
        before_view.scaffold_primary[i] = native_tab_replay_project(before_view.scaffold_primary[i], handoff);
    }
    return declarative_space_view_before_matches(after, &before_view) &&
           native_tab_replay_nodes_match(before->root, after->root, handoff);
}

#define NATIVE_TAB_REPLAY_A UINT32_C(0x7fffff21)
#define NATIVE_TAB_REPLAY_B UINT32_C(0x7fffff22)
#define NATIVE_TAB_REPLAY_STACK_PEER UINT32_C(0x7fffff23)
#define NATIVE_TAB_REPLAY_SPLIT_PEER UINT32_C(0x7fffff24)

struct native_tab_replay_view
{
    struct view view;
    struct window_node root;
    struct window_node group;
    struct window_node peer;
};

static void native_tab_replay_view_init(struct native_tab_replay_view *state, uint32_t representative)
{
    *state = (struct native_tab_replay_view) {
        .view = {
            .sid = TEST_ORDERED_SID, .layout = VIEW_BSP, .root = &state->root,
            .split_ratio = 0.5f, .insertion_point = representative,
            .scaffold_fingerprint = 17,
            .scaffold_primary = { representative, NATIVE_TAB_REPLAY_SPLIT_PEER }
        },
        .root = {
            .left = &state->group, .right = &state->peer, .split = SPLIT_X,
            .ratio = 0.68f, .area = { .w = 1000, .h = 700 }
        },
        .group = {
            .parent = &state->root, .zoom = &state->root, .window_count = 2,
            .window_list = { representative, NATIVE_TAB_REPLAY_STACK_PEER },
            .window_order = { NATIVE_TAB_REPLAY_STACK_PEER, representative },
            .area = { .w = 680, .h = 700 }
        },
        .peer = {
            .parent = &state->root, .window_count = 1,
            .window_list = { NATIVE_TAB_REPLAY_SPLIT_PEER },
            .window_order = { NATIVE_TAB_REPLAY_SPLIT_PEER },
            .area = { .x = 680, .w = 320, .h = 700 }
        }
    };
}

TEST_FUNC(native_tab_replay_ignores_flush_state_but_preserves_layout_flags,
{
    struct native_tab_replay_view a, b;
    native_tab_replay_view_init(&a, NATIVE_TAB_REPLAY_A);
    native_tab_replay_view_init(&b, NATIVE_TAB_REPLAY_B);
    view_set_flag(&a.view, VIEW_IS_DIRTY);
    view_set_flag(&b.view, VIEW_IS_VALID);
    TEST_CHECK(native_tab_replay_same_tile(&a.view, NATIVE_TAB_REPLAY_A, &b.view, NATIVE_TAB_REPLAY_B), true);
    view_set_flag(&b.view, VIEW_ENABLE_GAP);
    TEST_CHECK(native_tab_replay_same_tile(&a.view, NATIVE_TAB_REPLAY_A, &b.view, NATIVE_TAB_REPLAY_B), false);
})

TEST_FUNC(native_tab_replay_open_switch_and_close_preserve_logical_tile,
{
    struct native_tab_replay_view a, b;
    native_tab_replay_view_init(&a, NATIVE_TAB_REPLAY_A);
    native_tab_replay_view_init(&b, NATIVE_TAB_REPLAY_B);

    // Open B, switch to A and back, close B, then leave the representative unchanged.
    uint32_t active[] = { NATIVE_TAB_REPLAY_A, NATIVE_TAB_REPLAY_B, NATIVE_TAB_REPLAY_A,
                          NATIVE_TAB_REPLAY_B, NATIVE_TAB_REPLAY_A, NATIVE_TAB_REPLAY_A };
    struct native_tab_replay_view *states[] = { &a, &b, &a, &b, &a, &a };
    for (size_t i = 1; i < array_count(active); ++i) {
        TEST_CHECK(native_tab_replay_same_tile(&states[i-1]->view, active[i-1], &states[i]->view, active[i]), true);
    }

    b.root.ratio = 0.5f;
    TEST_CHECK(native_tab_replay_same_tile(&a.view, NATIVE_TAB_REPLAY_A, &b.view, NATIVE_TAB_REPLAY_B), false);
    b.root.ratio = a.root.ratio;
    b.group.zoom = NULL;
    TEST_CHECK(native_tab_replay_same_tile(&a.view, NATIVE_TAB_REPLAY_A, &b.view, NATIVE_TAB_REPLAY_B), false);
    b.group.zoom = &b.root;
    b.group.window_order[0] = NATIVE_TAB_REPLAY_B;
    b.group.window_order[1] = NATIVE_TAB_REPLAY_STACK_PEER;
    TEST_CHECK(native_tab_replay_same_tile(&a.view, NATIVE_TAB_REPLAY_A, &b.view, NATIVE_TAB_REPLAY_B), false);
    b.group.window_order[0] = NATIVE_TAB_REPLAY_STACK_PEER;
    b.group.window_order[1] = NATIVE_TAB_REPLAY_B;
    b.view.scaffold_primary[0] = NATIVE_TAB_REPLAY_A; // A stale physical reference.
    TEST_CHECK(native_tab_replay_same_tile(&a.view, NATIVE_TAB_REPLAY_A, &b.view, NATIVE_TAB_REPLAY_B), false);
    b.view.scaffold_primary[0] = NATIVE_TAB_REPLAY_B;

    // A window already in the tree cannot be substituted for this group.
    TEST_CHECK(native_tab_replay_same_tile(&a.view, NATIVE_TAB_REPLAY_A, &a.view, NATIVE_TAB_REPLAY_SPLIT_PEER), false);
    // Nor can an unrelated peer disappear alongside the representative.
    b.peer.window_list[0] = b.peer.window_order[0] = NATIVE_TAB_REPLAY_A;
    TEST_CHECK(native_tab_replay_same_tile(&a.view, NATIVE_TAB_REPLAY_A, &b.view, NATIVE_TAB_REPLAY_B), false);
});

TEST_FUNC(mocked_upstream_native_tab_replay_order_changes_do_not_imply_identity,
{
    TEST_OVERRIDE(view_test_platform_ops, ((struct view_test_platform_ops) { .update_windows = ordered_bsp_update }));
    TEST_OVERRIDE(scripting_addition_transport, ordered_bsp_transport);
    TEST_OVERRIDE(g_space_manager.window_placement, CHILD_SECOND);
    TEST_OVERRIDE(g_space_manager.window_zoom_persist, false);
    struct window_manager wm = {0};
    struct space_manager sm = {0};
    struct window_node root = { .area = { .w = 1000, .h = 700 } };
    struct view view = { .sid = TEST_ORDERED_SID, .root = &root, .layout = VIEW_BSP,
                         .split_type = SPLIT_X, .split_ratio = 0.68f };
    struct application same_app = {0};
    struct window a, b, peer;
    test_ordered_window_init(&a, &same_app, NATIVE_TAB_REPLAY_A);
    test_ordered_window_init(&b, &same_app, NATIVE_TAB_REPLAY_B);
    test_ordered_window_init(&peer, &same_app, NATIVE_TAB_REPLAY_SPLIT_PEER);
    a.frame = b.frame = CGRectMake(0, 0, 800, 600);
    a.title = b.title = CFSTR("synthetic twin");
    a.layer = b.layer = peer.layer = LAYER_NORMAL;
    table_init(&sm.view, 4, hash_view, compare_view);
    table_init(&wm.window, 4, hash_wm, compare_wm);
    table_init(&wm.managed_window, 4, hash_wm, compare_wm);
    table_add(&sm.view, &view.sid, &view);
    TEST_CHECK(window_manager_add_window(&wm, &a), true);
    TEST_CHECK(window_manager_add_window(&wm, &b), true);
    TEST_CHECK(window_manager_add_window(&wm, &peer), true);

    TEST_CHECK(window_manager_tile_window_on_space(&sm, &wm, &a, view.sid, 0, false), MANAGED_WINDOW_SUCCESS);
    TEST_CHECK(view_find_window_node(&view, a.id), &root);
    TEST_CHECK(view_find_window_node(&view, b.id), NULL);
    TEST_CHECK(wm.managed_window.count, 1);

    // Detach exposes a second physical window; opening an unrelated lookalike
    // has the same independent-window effect. This replay accepts no alias.
    TEST_CHECK(window_manager_tile_window_on_space(&sm, &wm, &b, view.sid, 0, false), MANAGED_WINDOW_SUCCESS);
    TEST_CHECK(wm.managed_window.count, 2);
    TEST_CHECK(view_find_window_node(&view, a.id), root.left);
    TEST_CHECK(view_find_window_node(&view, b.id), root.right);
    TEST_CHECK(root.split, SPLIT_X);
    TEST_CHECK(root.ratio, 0.68f);

    // Merge removes the detached member's tile, not the surviving member.
    window_manager_window_did_order_out(&wm, &b, false);
    TEST_CHECK(wm.managed_window.count, 1);
    TEST_CHECK(view_find_window_node(&view, a.id), &root);
    TEST_CHECK(view_find_window_node(&view, b.id), NULL);
    TEST_CHECK(window_manager_find_managed_window(&wm, &a), &view);
    TEST_CHECK(window_manager_find_managed_window(&wm, &b), NULL);
    TEST_CHECK(window_manager_find_window(&wm, a.id), &a);
    TEST_CHECK(window_manager_find_window(&wm, b.id), &b);
    TEST_CHECK(window_check_flag(&a, WINDOW_ORDERED_OUT), false);
    TEST_CHECK(window_check_flag(&b, WINDOW_ORDERED_OUT), true);

    // The current uncorrelated order-out/insert path can put the next visible
    // member on the wrong side and drop the previous leaf's zoom.
    TEST_CHECK(window_manager_tile_window_on_space(&sm, &wm, &peer, view.sid, 0, false), MANAGED_WINDOW_SUCCESS);
    TEST_CHECK(view_find_window_node(&view, a.id), root.left);
    if (root.left) root.left->zoom = &root;
    window_manager_window_did_order_out(&wm, &a, false);
    window_clear_flag(&b, WINDOW_ORDERED_OUT); // Synthetic confirmed order-in, unchanged physical ID.
    TEST_CHECK(window_manager_tile_window_on_space(&sm, &wm, &b, view.sid, 0, false), MANAGED_WINDOW_SUCCESS);
    TEST_CHECK(wm.managed_window.count, 2);
    TEST_CHECK(view_find_window_node(&view, peer.id), root.left);
    TEST_CHECK(view_find_window_node(&view, b.id), root.right);
    TEST_CHECK(root.right && root.right->zoom == NULL, true);
    TEST_CHECK(window_manager_find_window(&wm, a.id), &a);
    TEST_CHECK(window_manager_find_window(&wm, b.id), &b);

    window_manager_window_did_order_out(&wm, &b, false);
    window_manager_window_did_order_out(&wm, &peer, false);
    table_free(&wm.managed_window);
    table_free(&wm.window);
    table_free(&sm.view);
});
