struct fullscreen_slot_test_fixture
{
    struct window_manager wm;
    struct space_manager sm;
    struct view view;
    struct window a, b, c;
    struct area display_area;
    struct window_node *flushed;
    int flushes;
    int fit_reads;
};

enum fullscreen_slot_test_membership
{
    FULLSCREEN_SLOT_TEST_MEMBER,
    FULLSCREEN_SLOT_TEST_MISSING,
    FULLSCREEN_SLOT_TEST_EMPTY,
    FULLSCREEN_SLOT_TEST_MOVED,
    FULLSCREEN_SLOT_TEST_MISSING_ONCE,
};

static uint64_t fullscreen_slot_test_ax_generation;
static bool fullscreen_slot_test_ax_fullscreen;
static int fullscreen_slot_test_ax_fullscreen_reads;
static int fullscreen_slot_test_ax_fullscreen_read_limit;
static bool fullscreen_slot_test_ax_standard;
static bool fullscreen_slot_test_position_unavailable;
static bool fullscreen_slot_test_ordered_in;
static bool fullscreen_slot_test_ordered_known;
static enum fullscreen_slot_test_membership fullscreen_slot_test_membership;
static const uint64_t fullscreen_slot_test_sid = 1;
static const uint64_t fullscreen_slot_test_float_sid = 2;
static const uint64_t fullscreen_slot_test_native_sid = 3;
static uint64_t fullscreen_slot_test_observed_sid;
static bool fullscreen_slot_test_drop_membership_on_exit;
static struct window *fullscreen_slot_test_invalidate_on_exit;
static int fullscreen_slot_test_fit_reads_until_loss;
static bool fullscreen_slot_test_invalidate_during_fit;
static int fullscreen_slot_test_window_space_reads;

static uint64_t fullscreen_slot_test_window_space(uint32_t wid)
{
    ++fullscreen_slot_test_window_space_reads;
    return fullscreen_slot_test_sid;
}

static CGError fullscreen_slot_test_ordered(int cid, uint32_t wid, uint8_t *ordered_in)
{
    if (!fullscreen_slot_test_ordered_known) return kCGErrorFailure;
    *ordered_in = fullscreen_slot_test_ordered_in;
    return kCGErrorSuccess;
}

static AXError fullscreen_slot_test_ax(AXUIElementRef ref, CFArrayRef attributes,
                                        AXCopyMultipleAttributeOptions options, CFArrayRef *values)
{
    CFIndex count = CFArrayGetCount(attributes);
    const void *observed[3];
    if (count > array_count(observed)) return kAXErrorIllegalArgument;
    for (CFIndex i = 0; i < count; ++i) {
        CFTypeRef attribute = CFArrayGetValueAtIndex(attributes, i);
        observed[i] = kCFNull;
        if (CFEqual(attribute, kAXFullscreenAttribute) &&
            ++fullscreen_slot_test_ax_fullscreen_reads <= fullscreen_slot_test_ax_fullscreen_read_limit) {
            observed[i] = fullscreen_slot_test_ax_fullscreen ? kCFBooleanTrue : kCFBooleanFalse;
            if (!fullscreen_slot_test_ax_fullscreen) {
                if (fullscreen_slot_test_drop_membership_on_exit) fullscreen_slot_test_membership = FULLSCREEN_SLOT_TEST_MISSING;
                if (fullscreen_slot_test_invalidate_on_exit) {
                    __atomic_store_n(&fullscreen_slot_test_invalidate_on_exit->id_ptr, NULL, __ATOMIC_RELEASE);
                }
            }
        }
    }
    *values = CFArrayCreate(NULL, observed, count, &kCFTypeArrayCallBacks);
    return kAXErrorSuccess;
}

static CFArrayRef fullscreen_slot_test_window_spaces(int cid, int selector, CFArrayRef windows)
{
    if (fullscreen_slot_test_membership == FULLSCREEN_SLOT_TEST_MISSING) return NULL;
    if (fullscreen_slot_test_membership == FULLSCREEN_SLOT_TEST_EMPTY) {
        return CFArrayCreate(NULL, NULL, 0, &kCFTypeArrayCallBacks);
    }
    return cfarray_of_cfnumbers(&fullscreen_slot_test_observed_sid, sizeof(uint64_t), 1, kCFNumberSInt64Type);
}

static CFArrayRef fullscreen_slot_test_live_membership(int cid, int selector, CFArrayRef windows)
{
    if (fullscreen_slot_test_membership == FULLSCREEN_SLOT_TEST_MISSING_ONCE) {
        fullscreen_slot_test_membership = FULLSCREEN_SLOT_TEST_MEMBER;
        return NULL;
    }
    if (fullscreen_slot_test_membership == FULLSCREEN_SLOT_TEST_MOVED) {
        // The window moved after the resize read its target Space.
        uint64_t other_sid = fullscreen_slot_test_sid + 1;
        return cfarray_of_cfnumbers(&other_sid, sizeof(other_sid), 1, kCFNumberSInt64Type);
    }
    return fullscreen_slot_test_window_spaces(cid, selector, windows);
}

static AXError fullscreen_slot_test_ax_attribute(AXUIElementRef ref, CFStringRef attribute, CFTypeRef *value)
{
    if (CFEqual(attribute, kAXRoleAttribute)) *value = CFRetain(kAXWindowRole);
    else if (CFEqual(attribute, kAXSubroleAttribute)) {
        *value = CFRetain(fullscreen_slot_test_ax_standard ? kAXStandardWindowSubrole : kAXDialogSubrole);
    } else return kAXErrorAttributeUnsupported;
    return kAXErrorSuccess;
}

static AXError fullscreen_slot_test_ax_settable(AXUIElementRef ref, CFStringRef attribute, Boolean *settable)
{
    if (fullscreen_slot_test_position_unavailable && CFEqual(attribute, kAXPositionAttribute)) return kAXErrorCannotComplete;
    *settable = fullscreen_slot_test_ax_standard;
    return kAXErrorSuccess;
}

static CFStringRef fullscreen_slot_test_window_display(int cid, uint32_t wid)
{
    return CFRetain(CFSTR("fullscreen-slot-display"));
}

static uint64_t fullscreen_slot_test_current_space(int cid, CFStringRef uuid)
{
    return fullscreen_slot_test_sid;
}

static int fullscreen_slot_test_space_type(int cid, uint64_t sid)
{
    return sid == fullscreen_slot_test_sid || sid == fullscreen_slot_test_float_sid ? 0 : 4;
}

static CFTypeRef fullscreen_slot_test_query_windows(int cid, CFArrayRef windows, int count)
{
    return NULL;
}

static CFArrayRef fullscreen_slot_test_application_windows(struct application *application)
{
    return NULL;
}

static bool fullscreen_slot_test_order_in_visible(uint64_t sid)
{
    return sid == fullscreen_slot_test_observed_sid;
}

static void fullscreen_slot_test_discard_reconcile(uint64_t sid, uint64_t token, uint64_t delay)
{
    (void) window_reconcile_claim(sid, token);
}

static void fullscreen_slot_test_animate(struct window_capture *captures, int count)
{
}

static bool fullscreen_slot_test_observe(struct window *window, bool *retry)
{
    return true;
}

static void fullscreen_slot_test_unobserve(struct window *window)
{
}

static bool fullscreen_slot_test_scripting_transport(char *bytes, size_t length)
{
    return false;
}

static bool fullscreen_slot_test_visible(uint64_t sid, void *context)
{
    return true;
}

static void fullscreen_slot_test_flush(struct window_node *node, void *context)
{
    struct fullscreen_slot_test_fixture *fixture = context;
    fixture->flushed = node;
    ++fixture->flushes;
}

static void fullscreen_slot_test_update(struct view *view, void *context)
{
    struct fullscreen_slot_test_fixture *fixture = context;
    view->root->area = fixture->display_area;
    view_apply_single_window_width(view);
    window_node_update(view, view->root);
}

static struct area fullscreen_slot_test_bsp_root_area(struct view *view, void *context)
{
    struct fullscreen_slot_test_fixture *fixture = context;
    ++fixture->fit_reads;
    if (fullscreen_slot_test_fit_reads_until_loss > 0 && !--fullscreen_slot_test_fit_reads_until_loss) {
        if (fullscreen_slot_test_invalidate_during_fit) {
            __atomic_store_n(&fixture->a.id_ptr, NULL, __ATOMIC_RELEASE);
        } else {
            // Once exact admission observes loss, this event must not fall back even if it could reverify later.
            fullscreen_slot_test_membership = FULLSCREEN_SLOT_TEST_MISSING_ONCE;
        }
    }
    return fixture->display_area;
}

static void fullscreen_slot_test_window(struct window *window, uint32_t wid)
{
    *window = (struct window) { .id = wid, .id_ptr = &window->id, .layer = LAYER_NORMAL,
                                .ax_generation = ++fullscreen_slot_test_ax_generation,
                                .ref = (AXUIElementRef) CFSTR("fullscreen-slot-window") };
}

static void fullscreen_slot_test_init(struct fullscreen_slot_test_fixture *fixture)
{
    fixture->display_area = (struct area) { 0, 0, 1200, 800 };
    fixture->view = (struct view) { .sid = fullscreen_slot_test_sid, .uuid = CFSTR("fullscreen-slot-source"),
                                    .root = legacy_allocation_calloc(1, sizeof(struct window_node)),
                                    .layout = VIEW_BSP, .split_ratio = 0.5f };
    table_init(&fixture->wm.window, 4, hash_wm, compare_wm);
    table_init(&fixture->wm.managed_window, 4, hash_wm, compare_wm);
    table_init(&fixture->sm.view, 4, hash_view, compare_view);
    table_add(&fixture->sm.view, &fixture->view.sid, &fixture->view);
    fullscreen_slot_test_window(&fixture->a, UINT32_C(0x7ffffff1));
    fullscreen_slot_test_window(&fixture->b, UINT32_C(0x7ffffff2));
    fullscreen_slot_test_window(&fixture->c, UINT32_C(0x7ffffff3));
    struct window *windows[] = { &fixture->a, &fixture->b, &fixture->c };
    for (int i = 0; i < array_count(windows); ++i) {
        table_add(&fixture->wm.window, &windows[i]->id, windows[i]);
    }
    struct window_node *root = fixture->view.root;
    root->window_list[0] = root->window_order[0] = fixture->b.id;
    root->window_count = 1;
    view_update(&fixture->view);
    view_clear_flag(&fixture->view, VIEW_IS_DIRTY);
}

static void fullscreen_slot_test_destroy(struct fullscreen_slot_test_fixture *fixture)
{
    window_clear_fullscreen_slot(&fixture->a);
    window_clear_fullscreen_slot(&fixture->b);
    window_clear_fullscreen_slot(&fixture->c);
    view_destroy(&fixture->view);
    table_free(&fixture->sm.view);
    table_free(&fixture->wm.managed_window);
    table_free(&fixture->wm.window);
}

#define FULLSCREEN_SLOT_TEST_SETUP(fixture) do { \
    TEST_OVERRIDE(view_test_platform_ops, (struct view_test_platform_ops) { \
        .update_windows = fullscreen_slot_test_update, .space_is_visible = fullscreen_slot_test_visible, \
        .flush_windows = fullscreen_slot_test_flush, .context = &(fixture), \
        .bsp_root_area = fullscreen_slot_test_bsp_root_area, \
    }); \
    TEST_OVERRIDE(test_space_platform, (struct test_space_platform_ops) { .space_type = fullscreen_slot_test_space_type }); \
    TEST_OVERRIDE(g_space_manager.split_overflow, SPLIT_OVERFLOW_SPLIT); \
    TEST_OVERRIDE(window_ax_snapshot_copy_multiple, fullscreen_slot_test_ax); \
    TEST_OVERRIDE(window_test_is_ordered_in, fullscreen_slot_test_ordered); \
    TEST_OVERRIDE(window_test_membership_copy_spaces, fullscreen_slot_test_live_membership); \
    TEST_OVERRIDE(scripting_addition_transport, fullscreen_slot_test_scripting_transport); \
    TEST_OVERRIDE(fullscreen_slot_test_ax_fullscreen, false); \
    TEST_OVERRIDE(fullscreen_slot_test_ax_fullscreen_reads, 0); \
    TEST_OVERRIDE(fullscreen_slot_test_ax_fullscreen_read_limit, INT_MAX); \
    TEST_OVERRIDE(fullscreen_slot_test_ordered_in, true); \
    TEST_OVERRIDE(fullscreen_slot_test_ordered_known, true); \
    TEST_OVERRIDE(fullscreen_slot_test_membership, FULLSCREEN_SLOT_TEST_MEMBER); \
    TEST_OVERRIDE(fullscreen_slot_test_observed_sid, fullscreen_slot_test_sid); \
    TEST_OVERRIDE(fullscreen_slot_test_drop_membership_on_exit, false); \
    TEST_OVERRIDE(fullscreen_slot_test_invalidate_on_exit, NULL); \
    TEST_OVERRIDE(fullscreen_slot_test_fit_reads_until_loss, 0); \
    TEST_OVERRIDE(fullscreen_slot_test_invalidate_during_fit, false); \
    TEST_OVERRIDE(g_space_manager.window_zoom_persist, true); \
    fullscreen_slot_test_init(&(fixture)); \
} while (0)

#define FULLSCREEN_SLOT_EVENT_SETUP(fixture) do { \
    FULLSCREEN_SLOT_TEST_SETUP(fixture); \
    TEST_OVERRIDE(test_space_platform, (struct test_space_platform_ops) { \
        .copy_window_spaces = fullscreen_slot_test_window_spaces, \
        .copy_window_display = fullscreen_slot_test_window_display, \
        .get_current_space = fullscreen_slot_test_current_space, \
        .space_type = fullscreen_slot_test_space_type, .query_windows = fullscreen_slot_test_query_windows, \
    }); \
    TEST_OVERRIDE(test_ax_copy_attribute_value, fullscreen_slot_test_ax_attribute); \
    TEST_OVERRIDE(test_ax_is_attribute_settable, fullscreen_slot_test_ax_settable); \
    TEST_OVERRIDE(fullscreen_slot_test_ax_standard, true); \
    TEST_OVERRIDE(fullscreen_slot_test_position_unavailable, false); \
    TEST_OVERRIDE(window_test_space_for_id, NULL); \
    TEST_OVERRIDE(event_loop_window_is_ordered_in, fullscreen_slot_test_ordered); \
    TEST_OVERRIDE(event_loop_test_order_in_window_space, NULL); \
    TEST_OVERRIDE(event_loop_test_order_in_space_visible, fullscreen_slot_test_order_in_visible); \
    TEST_OVERRIDE(event_loop_test_order_in_window_on_space, NULL); \
    TEST_OVERRIDE(event_loop_test_window_reconcile_schedule, fullscreen_slot_test_discard_reconcile); \
    TEST_OVERRIDE(window_manager_test_application_window_list, fullscreen_slot_test_application_windows); \
    TEST_OVERRIDE(window_manager_test_animate_observer, fullscreen_slot_test_animate); \
    TEST_OVERRIDE(g_window_manager, (fixture).wm); \
    TEST_OVERRIDE(g_space_manager.view, (fixture).sm.view); \
    TEST_OVERRIDE(g_layer_normal_window_level, 0); \
    TEST_OVERRIDE(g_mouse_state, (struct mouse_state) {0}); \
    TEST_OVERRIDE(g_menu_bar_manager.initialized, false); \
    TEST_OVERRIDE(declarative_installed.has_scaffold, false); \
    TEST_OVERRIDE(g_verbose, false); \
} while (0)

static bool fullscreen_slot_test_prepare_entry(struct fullscreen_slot_test_fixture *fixture, struct application *application)
{
    struct view *view = &fixture->view;
    struct window *window = &fixture->a;
    window->application = application;
    window->is_root = true;
    window->frame = CGRectMake(0, 0, 1000, 700);
    window->role = CFRetain(kAXWindowRole);
    window->subrole = CFRetain(kAXStandardWindowSubrole);
    window_set_flag(window, WINDOW_MOVABLE);
    if (!window_node_split(view, view->root, &fixture->c)) return false;
    struct window_node *stack = view_find_window_node(view, fixture->b.id);
    if (!stack || !view_stack_window_node(stack, window) ||
        !table_try_add(&g_window_manager.managed_window, &window->id, view)) return false;
    fullscreen_slot_test_ax_fullscreen = true;
    return true;
}

static bool fullscreen_slot_test_enter(struct fullscreen_slot_test_fixture *fixture, struct application *application)
{
    if (!fullscreen_slot_test_prepare_entry(fixture, application)) return false;
    struct window *window = &fixture->a;
    fullscreen_slot_test_ax_standard = false;
    EVENT_HANDLER_WINDOW_RESIZED((void *)(uintptr_t) window->id, 0);
    return window->fullscreen_slot && !window_manager_find_managed_window(&g_window_manager, window);
}

static void fullscreen_slot_test_event_destroy(struct fullscreen_slot_test_fixture *fixture)
{
    if (fixture->a.role) CFRelease(fixture->a.role);
    if (fixture->a.subrole) CFRelease(fixture->a.subrole);
    fixture->wm = g_window_manager;
    fixture->sm.view = g_space_manager.view;
    fullscreen_slot_test_destroy(fixture);
}

TEST_FUNC(mocked_upstream_fullscreen_slot_restores_original_split_and_geometry,
{
    struct fullscreen_slot_test_fixture fixture = {0};
    FULLSCREEN_SLOT_TEST_SETUP(fixture);
    struct view *view = &fixture.view;
    struct window_node *root = view->root;
    root->split = SPLIT_Y;
    root->ratio = 0.3f;
    root->child = CHILD_FIRST;
    TEST_CHECK(window_node_split(view, root, &fixture.a), true);
    struct window_node *right = root->right;
    right->split = SPLIT_X;
    right->ratio = 0.65f;
    right->child = CHILD_SECOND;
    TEST_CHECK(window_node_split(view, right, &fixture.c), true);
    right->left->zoom = right;
    right->right->zoom = root;
    view->auto_balance = SPLIT_X | SPLIT_Y;
    struct area a_before = view_find_window_node(view, fixture.a.id)->area;
    struct area b_before = view_find_window_node(view, fixture.b.id)->area;
    struct area c_before = view_find_window_node(view, fixture.c.id)->area;

    window_set_flag(&fixture.a, WINDOW_FULLSCREEN);
    view_remove_window_node_for_fullscreen(&fixture.wm, view, &fixture.a);
    TEST_CHECK(fixture.a.fullscreen_slot != NULL, true);
    TEST_CHECK(view_find_window_node(view, fixture.a.id) == NULL, true);
    fullscreen_slot_test_ax_fullscreen = true;
    TEST_CHECK(window_manager_tile_window_on_space(&fixture.sm, &fixture.wm, &fixture.a, view->sid, fixture.c.id, true),
               MANAGED_WINDOW_UNMANAGED);
    TEST_CHECK(fixture.flushes, 0);
    TEST_CHECK(fixture.a.fullscreen_slot != NULL, true);

    // AX can report exit before the window returns to its original Space or updates its cached flag.
    fullscreen_slot_test_ax_fullscreen = false;
    struct view native_view = { .sid = fullscreen_slot_test_native_sid, .layout = VIEW_FLOAT };
    TEST_CHECK(table_try_add(&fixture.sm.view, &native_view.sid, &native_view), true);
    TEST_CHECK(window_manager_tile_window_on_space(&fixture.sm, &fixture.wm, &fixture.a, native_view.sid, 0, true),
               MANAGED_WINDOW_UNMANAGED);
    TEST_CHECK(fixture.a.fullscreen_slot != NULL, true);
    TEST_CHECK(fixture.flushes, 0);

    fullscreen_slot_test_ordered_in = false;
    TEST_CHECK(window_manager_tile_window_on_space(&fixture.sm, &fixture.wm, &fixture.a, view->sid, fixture.c.id, true),
               MANAGED_WINDOW_UNMANAGED);
    TEST_CHECK(window_check_flag(&fixture.a, WINDOW_ORDERED_OUT), true);
    TEST_CHECK(fixture.a.fullscreen_slot != NULL, true);
    TEST_CHECK(fixture.flushes, 0);

    fullscreen_slot_test_ordered_in = true;
    window_clear_flag(&fixture.a, WINDOW_ORDERED_OUT);
    TEST_CHECK(window_manager_tile_window_on_space(&fixture.sm, &fixture.wm, &fixture.a, view->sid, fixture.c.id, true),
               MANAGED_WINDOW_SUCCESS);
    TEST_CHECK(window_manager_find_managed_window(&fixture.wm, &fixture.a) == view, true);
    TEST_CHECK(root->split, SPLIT_Y);
    TEST_CHECK(root->ratio, 0.3f);
    struct window_node *a = view_find_window_node(view, fixture.a.id);
    struct window_node *b = view_find_window_node(view, fixture.b.id);
    struct window_node *c = view_find_window_node(view, fixture.c.id);
    TEST_CHECK(a && memcmp(&a->area, &a_before, sizeof(a_before)) == 0, true);
    TEST_CHECK(b && memcmp(&b->area, &b_before, sizeof(b_before)) == 0, true);
    TEST_CHECK(c && memcmp(&c->area, &c_before, sizeof(c_before)) == 0, true);
    TEST_CHECK(b && b->parent != root && b->zoom == b->parent, true);
    TEST_CHECK(c && c->zoom == root, true);
    TEST_CHECK(fixture.flushes, 1);
    TEST_CHECK(fixture.flushed == root, true);
    TEST_CHECK(fixture.a.fullscreen_slot == NULL, true);
    fullscreen_slot_test_destroy(&fixture);
})

TEST_FUNC(mocked_upstream_fullscreen_slot_restores_original_stack_index,
{
    struct fullscreen_slot_test_fixture fixture = {0};
    FULLSCREEN_SLOT_TEST_SETUP(fixture);
    struct view *view = &fixture.view;
    struct window unrelated;
    fullscreen_slot_test_window(&unrelated, UINT32_C(0x7ffffff4));
    TEST_CHECK(table_try_add(&fixture.wm.window, &unrelated.id, &unrelated), true);
    TEST_CHECK(window_node_split(view, view->root, &unrelated), true);
    struct window_node *stack = view_find_window_node(view, fixture.b.id);
    TEST_CHECK(view_stack_window_node(stack, &fixture.a), true);
    TEST_CHECK(view_stack_window_node(stack, &fixture.c), true);
    view_remove_window_node_for_fullscreen(&fixture.wm, view, &fixture.a);
    TEST_CHECK(stack->window_count, 2);
    TEST_CHECK(window_node_make_window_order_head(stack, fixture.b.id), true);
    TEST_CHECK(window_manager_tile_window_on_space(&fixture.sm, &fixture.wm, &fixture.a, view->sid, 0, true),
               MANAGED_WINDOW_SUCCESS);
    TEST_CHECK(stack->window_count, 3);
    TEST_CHECK(stack->window_list[0], fixture.b.id);
    TEST_CHECK(stack->window_list[1], fixture.a.id);
    TEST_CHECK(stack->window_list[2], fixture.c.id);
    TEST_CHECK(fixture.a.fullscreen_slot == NULL, true);
    TEST_CHECK(fixture.flushes, 1);
    TEST_CHECK(fixture.flushed == stack, true);
    TEST_CHECK(view_is_dirty(view), false);
    fullscreen_slot_test_destroy(&fixture);
})

TEST_FUNC(mocked_upstream_fullscreen_slot_stack_restore_flushes_pending_or_changed_geometry,
{
    for (int changed = 0; changed <= 1; ++changed) {
        struct fullscreen_slot_test_fixture fixture = {0};
        FULLSCREEN_SLOT_TEST_SETUP(fixture);
        struct view *view = &fixture.view;
        TEST_CHECK(window_node_split(view, view->root, &fixture.c), true);
        TEST_CHECK(view_stack_window_node(view_find_window_node(view, fixture.b.id), &fixture.a), true);
        view_remove_window_node_for_fullscreen(&fixture.wm, view, &fixture.a);
        struct window_node *unrelated = view_find_window_node(view, fixture.c.id);
        struct area before = unrelated->area;
        if (changed) fixture.display_area.w += 200;
        else view_set_flag(view, VIEW_IS_DIRTY);

        TEST_CHECK(window_manager_tile_window_on_space(&fixture.sm, &fixture.wm, &fixture.a, view->sid, 0, true),
                   MANAGED_WINDOW_SUCCESS);
        TEST_CHECK(view_find_window_node(view, fixture.a.id) == view_find_window_node(view, fixture.b.id), true);
        TEST_CHECK((memcmp(&before, &unrelated->area, sizeof(before)) != 0), changed != 0);
        TEST_CHECK(fixture.flushes, 1);
        TEST_CHECK(fixture.flushed == view->root, true);
        TEST_CHECK(view_is_dirty(view), false);
        fullscreen_slot_test_destroy(&fixture);
    }
})

TEST_FUNC(mocked_upstream_fullscreen_slot_order_in_before_exit_resize,
{
    enum { MANAGED, ALREADY_MANAGED, INELIGIBLE, FLOATING_WINDOW, FLOATING_SPACE };
    for (int mode = MANAGED; mode <= FLOATING_SPACE; ++mode) {
        struct fullscreen_slot_test_fixture fixture = {0};
        struct application application = { .name = "fullscreen-slot" };
        FULLSCREEN_SLOT_EVENT_SETUP(fixture);
        TEST_CHECK(fullscreen_slot_test_enter(&fixture, &application), true);
        struct window *window = &fixture.a;
        void *event_wid = (void *)(uintptr_t) window->id;
        TEST_CHECK(window_check_flag(window, WINDOW_FULLSCREEN), true);
        TEST_CHECK(window_can_move(window), false);
        TEST_CHECK(window_is_standard(window), false);

        fullscreen_slot_test_ordered_in = false;
        EVENT_HANDLER_SLS_WINDOW_IS_INVISIBLE(event_wid, 0);
        TEST_CHECK(window_check_flag(window, WINDOW_ORDERED_OUT), true);
        fullscreen_slot_test_ordered_in = true;
        fullscreen_slot_test_ax_fullscreen = false;
        fullscreen_slot_test_ax_standard = mode != INELIGIBLE;
        if (mode == FLOATING_WINDOW) window_set_flag(window, WINDOW_FLOAT);
        if (mode == FLOATING_SPACE) fixture.view.layout = VIEW_FLOAT;
        if (mode == MANAGED || mode == ALREADY_MANAGED) {
            // Ordered-in observes the only valid exit sample and refreshes eligibility.
            fullscreen_slot_test_ax_fullscreen_read_limit = fullscreen_slot_test_ax_fullscreen_reads + 1;
        }
        if (mode == MANAGED) (void) layout_history_new_journal(fixture.view.sid);
        if (mode == ALREADY_MANAGED) {
            struct window_node *stack = view_find_window_node(&fixture.view, fixture.b.id);
            TEST_CHECK(view_stack_window_node(stack, window), true);
            TEST_CHECK(table_try_add(&g_window_manager.managed_window, &window->id, &fixture.view), true);
        }
        bool managed = mode == MANAGED || mode == ALREADY_MANAGED;
        EVENT_HANDLER_SLS_WINDOW_IS_VISIBLE(event_wid, 0);
        TEST_CHECK(window_check_flag(window, WINDOW_ORDERED_OUT), false);
        TEST_CHECK(window_check_flag(window, WINDOW_FULLSCREEN), mode == INELIGIBLE);
        TEST_CHECK(window->fullscreen_slot != NULL, mode == INELIGIBLE);
        TEST_CHECK(window_manager_find_managed_window(&g_window_manager, window), managed ? &fixture.view : NULL);

        EVENT_HANDLER_WINDOW_RESIZED(event_wid, 0);
        TEST_CHECK(window_check_flag(window, WINDOW_FULLSCREEN), false);
        TEST_CHECK(window_can_move(window), mode != INELIGIBLE);
        TEST_CHECK(window_is_standard(window), mode != INELIGIBLE);
        struct window_node *restored = view_find_window_node(&fixture.view, window->id);
        TEST_CHECK(restored != NULL, managed);
        if (restored) {
            TEST_CHECK(restored, view_find_window_node(&fixture.view, fixture.b.id));
            TEST_CHECK(restored->window_count, 2);
        }
        TEST_CHECK(window_manager_find_managed_window(&g_window_manager, window), managed ? &fixture.view : NULL);
        if (mode == MANAGED) {
            TEST_CHECK(layout_history_find_journal(fixture.view.sid), NULL);
            layout_history_clear_space(fixture.view.sid);
        }
        TEST_CHECK(window->fullscreen_slot == NULL, true);
        fullscreen_slot_test_event_destroy(&fixture);
    }
})

TEST_FUNC(mocked_fullscreen_slot_order_in_deferral_retries_on_resize,
{
    enum { AX_UNAVAILABLE, ALLOCATION_FAILURE, CAPTURED_BEFORE_RESIZE, INVENTORY_BEFORE_RESIZE };
    for (int mode = AX_UNAVAILABLE; mode <= INVENTORY_BEFORE_RESIZE; ++mode) {
        struct fullscreen_slot_test_fixture fixture = {0};
        struct application application = { .name = "fullscreen-slot" };
        FULLSCREEN_SLOT_EVENT_SETUP(fixture);
        bool cached_fullscreen = mode != CAPTURED_BEFORE_RESIZE;
        TEST_CHECK(cached_fullscreen ? fullscreen_slot_test_enter(&fixture, &application)
                                     : fullscreen_slot_test_prepare_entry(&fixture, &application), true);
        struct window *window = &fixture.a;
        void *event_wid = (void *)(uintptr_t) window->id;
        fullscreen_slot_test_ordered_in = false;
        EVENT_HANDLER_SLS_WINDOW_IS_INVISIBLE(event_wid, 0);
        struct fullscreen_slot *saved = window->fullscreen_slot;
        TEST_CHECK(saved != NULL, true);
        TEST_CHECK(window_check_flag(window, WINDOW_FULLSCREEN), cached_fullscreen);

        fullscreen_slot_test_ordered_in = true;
        fullscreen_slot_test_ax_fullscreen = false;
        fullscreen_slot_test_ax_standard = true;
        fullscreen_slot_test_position_unavailable = mode == AX_UNAVAILABLE;
        int reads_before = fullscreen_slot_test_ax_fullscreen_reads;
        fullscreen_slot_test_ax_fullscreen_read_limit = reads_before + 1;
        if (mode != AX_UNAVAILABLE) table_test_fail_allocation_after(0);
        EVENT_HANDLER_SLS_WINDOW_IS_VISIBLE(event_wid, 0);
        table_test_fail_allocation_after(-1);
        TEST_CHECK(fullscreen_slot_test_ax_fullscreen_reads, reads_before + 1);
        TEST_CHECK(window_check_flag(window, WINDOW_FULLSCREEN), cached_fullscreen);
        TEST_CHECK(window->fullscreen_slot, saved);
        TEST_CHECK(window->fullscreen_slot_exit_confirmed, true);
        TEST_CHECK(window_manager_find_managed_window(&g_window_manager, window), NULL);
        TEST_CHECK(view_find_window_node(&fixture.view, window->id), NULL);
        if (mode == AX_UNAVAILABLE) TEST_CHECK(window_can_move(window), false);

        fullscreen_slot_test_position_unavailable = false;
        struct window_node *stack = view_find_window_node(&fixture.view, fixture.b.id);
        if (mode == INVENTORY_BEFORE_RESIZE) {
            // Space reconciliation can win the retry without another resize or AX fullscreen sample.
            uint32_t inventory[] = { fixture.a.id, fixture.b.id, fixture.c.id };
            TEST_CHECK(window_manager_reconcile_windows_on_space(&g_window_manager, &fixture.view, inventory, 3, true), true);
            TEST_CHECK(fullscreen_slot_test_ax_fullscreen_reads, reads_before + 1);
        } else {
            // Resize can refresh eligibility and retry even though its AX fullscreen sample fails.
            EVENT_HANDLER_WINDOW_RESIZED(event_wid, 0);
            TEST_CHECK(fullscreen_slot_test_ax_fullscreen_reads, reads_before + 2);
        }
        TEST_CHECK(window_check_flag(window, WINDOW_FULLSCREEN), false);
        TEST_CHECK(window_can_move(window), true);
        TEST_CHECK(window->fullscreen_slot, NULL);
        TEST_CHECK(window_manager_find_managed_window(&g_window_manager, window), &fixture.view);
        TEST_CHECK(view_find_window_node(&fixture.view, window->id), stack);
        TEST_CHECK(stack->window_count, 2);
        TEST_CHECK(stack->window_list[1], window->id);
        EVENT_HANDLER_WINDOW_RESIZED(event_wid, 0);
        TEST_CHECK(view_find_window_node(&fixture.view, window->id), stack);
        TEST_CHECK(stack->window_count, 2);
        fullscreen_slot_test_event_destroy(&fixture);
    }
})

TEST_FUNC(mocked_fullscreen_slot_order_in_uses_normal_insertion_when_ax_exit_is_unknown,
{
    enum { UNKNOWN_WINDOWED, UNKNOWN_CACHED_NATIVE, OBSERVED_NATIVE };
    for (int mode = UNKNOWN_WINDOWED; mode <= OBSERVED_NATIVE; ++mode) {
        struct fullscreen_slot_test_fixture fixture = {0};
        struct application application = { .name = "fullscreen-slot" };
        FULLSCREEN_SLOT_EVENT_SETUP(fixture);
        // The order-out notification saves the original stack before resize can update the flag.
        TEST_CHECK(fullscreen_slot_test_prepare_entry(&fixture, &application), true);
        struct window *window = &fixture.a;
        void *event_wid = (void *)(uintptr_t) window->id;
        fullscreen_slot_test_ordered_in = false;
        EVENT_HANDLER_SLS_WINDOW_IS_INVISIBLE(event_wid, 0);
        TEST_CHECK(window->fullscreen_slot != NULL, true);
        TEST_CHECK(window_check_flag(window, WINDOW_FULLSCREEN), false);

        if (mode == UNKNOWN_CACHED_NATIVE) window_set_flag(window, WINDOW_FULLSCREEN);
        int reads_before = fullscreen_slot_test_ax_fullscreen_reads;
        if (mode != OBSERVED_NATIVE) fullscreen_slot_test_ax_fullscreen_read_limit = reads_before;
        fixture.view.insertion_point = fixture.c.id;
        fullscreen_slot_test_ordered_in = true;
        EVENT_HANDLER_SLS_WINDOW_IS_VISIBLE(event_wid, 0);
        TEST_CHECK(fullscreen_slot_test_ax_fullscreen_reads, reads_before + 1);
        TEST_CHECK(window->fullscreen_slot_exit_confirmed, false);
        struct window_node *a = view_find_window_node(&fixture.view, window->id);
        struct window_node *b = view_find_window_node(&fixture.view, fixture.b.id);
        struct window_node *c = view_find_window_node(&fixture.view, fixture.c.id);
        if (mode == UNKNOWN_WINDOWED) {
            TEST_CHECK(a && b && c && a != b && a->parent == c->parent, true);
            TEST_CHECK(window_manager_find_managed_window(&g_window_manager, window), &fixture.view);
            TEST_CHECK(window->fullscreen_slot, NULL);
        } else {
            TEST_CHECK(a, NULL);
            TEST_CHECK(window_manager_find_managed_window(&g_window_manager, window), NULL);
            TEST_CHECK(window->fullscreen_slot != NULL, true);
        }
        fullscreen_slot_test_event_destroy(&fixture);
    }
})

TEST_FUNC(mocked_fullscreen_slot_admission_rechecks_destination_after_fit,
{
    enum { ORDER_IN_MEMBERSHIP_LOST, ORDER_IN_IDENTITY_LOST, RESIZE_IDENTITY_LOST };
    enum { EXACT_FITS, EXACT_TOO_SMALL, ORDINARY_FIT };
    for (int mode = ORDER_IN_MEMBERSHIP_LOST; mode <= RESIZE_IDENTITY_LOST; ++mode) {
        for (int phase = EXACT_FITS; phase <= ORDINARY_FIT; ++phase) {
            struct fullscreen_slot_test_fixture fixture = {0};
            struct application application = { .name = "fullscreen-slot" };
            FULLSCREEN_SLOT_EVENT_SETUP(fixture);
            fixture.view.split_type = SPLIT_Y;
            TEST_CHECK(fullscreen_slot_test_enter(&fixture, &application), true);
            struct window *window = &fixture.a;
            void *event_wid = (void *)(uintptr_t) window->id;
            if (mode != RESIZE_IDENTITY_LOST) {
                fullscreen_slot_test_ordered_in = false;
                EVENT_HANDLER_SLS_WINDOW_IS_INVISIBLE(event_wid, 0);
                fullscreen_slot_test_ordered_in = true;
            }
            // Too-small exact geometry returns before the exact Space check.
            TEST_OVERRIDE(g_space_manager.split_overflow, SPLIT_OVERFLOW_STACK);
            TEST_OVERRIDE(g_space_manager.minimum_tile_width, phase == EXACT_FITS ? 0 : 1000);
            TEST_OVERRIDE(g_space_manager.minimum_tile_height, 0);
            int fit_reads = phase == ORDINARY_FIT ? 2 : 1;
            int fit_reads_before = fixture.fit_reads;
            fullscreen_slot_test_fit_reads_until_loss = fit_reads;
            fullscreen_slot_test_invalidate_during_fit = mode != ORDER_IN_MEMBERSHIP_LOST;
            struct fullscreen_slot *saved = window->fullscreen_slot;
            struct view view_before = fixture.view;
            struct window_node root_before = *fixture.view.root;
            struct window_node *stack = view_find_window_node(&fixture.view, fixture.b.id);
            struct window_node stack_before = *stack;
            int flushes = fixture.flushes;

            fullscreen_slot_test_ax_fullscreen = false;
            fullscreen_slot_test_ax_standard = true;
            if (mode == RESIZE_IDENTITY_LOST) EVENT_HANDLER_WINDOW_RESIZED(event_wid, 0);
            else EVENT_HANDLER_SLS_WINDOW_IS_VISIBLE(event_wid, 0);
            TEST_CHECK(fixture.fit_reads - fit_reads_before, fit_reads);
            TEST_CHECK(fullscreen_slot_test_fit_reads_until_loss, 0);
            TEST_CHECK(window->fullscreen_slot, saved);
            TEST_CHECK(window->fullscreen_slot_exit_confirmed, true);
            TEST_CHECK(window_manager_find_managed_window(&g_window_manager, window), NULL);
            TEST_CHECK(view_find_window_node(&fixture.view, window->id), NULL);
            TEST_CHECK(memcmp(&fixture.view, &view_before, sizeof(view_before)), 0);
            TEST_CHECK(memcmp(fixture.view.root, &root_before, sizeof(root_before)), 0);
            TEST_CHECK(memcmp(stack, &stack_before, sizeof(stack_before)), 0);
            TEST_CHECK(fixture.flushes, flushes);
            if (mode == ORDER_IN_MEMBERSHIP_LOST) {
                TEST_CHECK(fullscreen_slot_test_membership, FULLSCREEN_SLOT_TEST_MEMBER);
                // The next resize is a separate admission attempt, even without another valid AX observation.
                fullscreen_slot_test_ax_fullscreen_read_limit = fullscreen_slot_test_ax_fullscreen_reads;
                g_space_manager.minimum_tile_width = 0;
                EVENT_HANDLER_WINDOW_RESIZED(event_wid, 0);
                TEST_CHECK(view_find_window_node(&fixture.view, window->id), stack);
                TEST_CHECK(window->fullscreen_slot, NULL);
            }
            fullscreen_slot_test_event_destroy(&fixture);
        }
    }
})

TEST_FUNC(mocked_upstream_fullscreen_slot_order_in_completes_exit_after_unavailable_resize,
{
    enum { USER_SPACE, NATIVE_SPACE, MISSING_MEMBERSHIP, EMPTY_MEMBERSHIP, LOST_MEMBERSHIP, INVALIDATED };
    for (int mode = USER_SPACE; mode <= INVALIDATED; ++mode) {
        struct fullscreen_slot_test_fixture fixture = {0};
        struct application application = { .name = "fullscreen-slot" };
        FULLSCREEN_SLOT_EVENT_SETUP(fixture);
        TEST_CHECK(fullscreen_slot_test_enter(&fixture, &application), true);
        struct window *window = &fixture.a;
        void *event_wid = (void *)(uintptr_t) window->id;

        fullscreen_slot_test_ordered_in = false;
        EVENT_HANDLER_SLS_WINDOW_IS_INVISIBLE(event_wid, 0);
        fullscreen_slot_test_ax_fullscreen = false;
        fullscreen_slot_test_ax_standard = true;
        fullscreen_slot_test_ax_fullscreen_read_limit = fullscreen_slot_test_ax_fullscreen_reads;
        EVENT_HANDLER_WINDOW_RESIZED(event_wid, 0);
        TEST_CHECK(window_check_flag(window, WINDOW_FULLSCREEN), true);
        TEST_CHECK(window_check_flag(window, WINDOW_ORDERED_OUT), true);
        TEST_CHECK(window_can_move(window), false);
        TEST_CHECK(window_is_standard(window), false);
        TEST_CHECK(window->fullscreen_slot != NULL, true);
        TEST_CHECK(view_find_window_node(&fixture.view, window->id) == NULL, true);

        if (mode == NATIVE_SPACE) fullscreen_slot_test_observed_sid = fullscreen_slot_test_native_sid;
        if (mode == MISSING_MEMBERSHIP) fullscreen_slot_test_membership = FULLSCREEN_SLOT_TEST_MISSING;
        if (mode == EMPTY_MEMBERSHIP) fullscreen_slot_test_membership = FULLSCREEN_SLOT_TEST_EMPTY;
        fullscreen_slot_test_drop_membership_on_exit = mode == LOST_MEMBERSHIP;
        fullscreen_slot_test_invalidate_on_exit = mode == INVALIDATED ? window : NULL;
        fullscreen_slot_test_ordered_in = true;
        int reads_before = fullscreen_slot_test_ax_fullscreen_reads;
        fullscreen_slot_test_ax_fullscreen_read_limit = reads_before + 1;
        window_test_space_for_id = fullscreen_slot_test_window_space;
        fullscreen_slot_test_window_space_reads = 0;
        EVENT_HANDLER_SLS_WINDOW_IS_VISIBLE(event_wid, 0);

        bool restored = mode == USER_SPACE;
        TEST_CHECK(fullscreen_slot_test_window_space_reads, 0);
        if (restored || mode == LOST_MEMBERSHIP || mode == INVALIDATED) {
            TEST_CHECK(fullscreen_slot_test_ax_fullscreen_reads, reads_before + 1);
        }
        TEST_CHECK(window_check_flag(window, WINDOW_ORDERED_OUT), false);
        TEST_CHECK(window_check_flag(window, WINDOW_FULLSCREEN), !restored);
        TEST_CHECK(window_can_move(window), restored);
        TEST_CHECK(window_is_standard(window), restored);
        TEST_CHECK(window->fullscreen_slot == NULL, restored);
        TEST_CHECK(window_manager_find_managed_window(&g_window_manager, window) == (restored ? &fixture.view : NULL), true);
        struct window_node *stack = view_find_window_node(&fixture.view, fixture.b.id);
        TEST_CHECK(stack != NULL, true);
        TEST_CHECK(stack->window_count, restored ? 2 : 1);
        if (restored) {
            TEST_CHECK(view_find_window_node(&fixture.view, window->id) == stack, true);
            TEST_CHECK(stack->window_list[1], window->id);
            EVENT_HANDLER_WINDOW_RESIZED(event_wid, 0);
            TEST_CHECK(view_find_window_node(&fixture.view, window->id) == stack, true);
            TEST_CHECK(stack->window_count, 2);
        } else {
            TEST_CHECK(view_find_window_node(&fixture.view, window->id) == NULL, true);
        }
        fullscreen_slot_test_event_destroy(&fixture);
    }
})

TEST_FUNC(mocked_upstream_fullscreen_slot_exit_resize_before_order_in_on_float_space,
{
    for (int native = 0; native <= 1; ++native) {
        struct fullscreen_slot_test_fixture fixture = {0};
        struct application application = { .name = "fullscreen-slot" };
        FULLSCREEN_SLOT_EVENT_SETUP(fixture);
        TEST_CHECK(fullscreen_slot_test_enter(&fixture, &application), true);
        struct window *window = &fixture.a;
        void *event_wid = (void *)(uintptr_t) window->id;
        struct view destination = { .sid = native ? fullscreen_slot_test_native_sid : fullscreen_slot_test_float_sid,
                                    .layout = VIEW_FLOAT };
        TEST_CHECK(table_try_add(&g_space_manager.view, &destination.sid, &destination), true);

        fullscreen_slot_test_ordered_in = false;
        EVENT_HANDLER_SLS_WINDOW_IS_INVISIBLE(event_wid, 0);
        TEST_CHECK(window_check_flag(window, WINDOW_ORDERED_OUT), true);
        fullscreen_slot_test_ax_fullscreen = false;
        fullscreen_slot_test_ax_standard = true;
        fullscreen_slot_test_ax_fullscreen_read_limit = fullscreen_slot_test_ax_fullscreen_reads + 1;
        EVENT_HANDLER_WINDOW_RESIZED(event_wid, 0);
        TEST_CHECK(window_check_flag(window, WINDOW_FULLSCREEN), false);
        TEST_CHECK(window->fullscreen_slot != NULL, true);

        fullscreen_slot_test_observed_sid = destination.sid;
        fullscreen_slot_test_ordered_in = true;
        EVENT_HANDLER_SLS_WINDOW_IS_VISIBLE(event_wid, 0);
        TEST_CHECK(window_check_flag(window, WINDOW_ORDERED_OUT), false);
        TEST_CHECK(window_manager_find_managed_window(&g_window_manager, window) == NULL, true);
        TEST_CHECK(window->fullscreen_slot != NULL, native != 0);

        if (!native) {
            fullscreen_slot_test_observed_sid = fixture.view.sid;
            fixture.view.insertion_point = fixture.c.id;
            TEST_CHECK(window_manager_tile_window_on_space(&g_space_manager, &g_window_manager, window,
                                                           fixture.view.sid, 0, false), MANAGED_WINDOW_SUCCESS);
            struct window_node *a = view_find_window_node(&fixture.view, window->id);
            struct window_node *b = view_find_window_node(&fixture.view, fixture.b.id);
            struct window_node *c = view_find_window_node(&fixture.view, fixture.c.id);
            TEST_CHECK(a && b && c && a != b && a->parent == c->parent, true);
        }
        table_remove(&g_space_manager.view, &destination.sid);
        fullscreen_slot_test_event_destroy(&fixture);
    }
})

TEST_FUNC(mocked_upstream_fullscreen_slot_exit_resize_reuses_valid_ax_observation,
{
    for (int available = 0; available <= 1; ++available) {
        struct fullscreen_slot_test_fixture fixture = {0};
        struct application application = { .name = "fullscreen-slot" };
        FULLSCREEN_SLOT_EVENT_SETUP(fixture);
        TEST_CHECK(fullscreen_slot_test_enter(&fixture, &application), true);
        struct window *window = &fixture.a;
        struct view destination = { .sid = fullscreen_slot_test_float_sid, .layout = VIEW_FLOAT };
        TEST_CHECK(table_try_add(&g_space_manager.view, &destination.sid, &destination), true);
        fullscreen_slot_test_observed_sid = destination.sid;
        fullscreen_slot_test_ax_fullscreen = false;
        fullscreen_slot_test_ax_standard = true;

        // An unavailable sample is not an exit. A valid exit needs no second read.
        fullscreen_slot_test_ax_fullscreen_reads = 0;
        fullscreen_slot_test_ax_fullscreen_read_limit = available;
        EVENT_HANDLER_WINDOW_RESIZED((void *)(uintptr_t) window->id, 0);
        TEST_CHECK(fullscreen_slot_test_ax_fullscreen_reads, 1);
        TEST_CHECK(window_check_flag(window, WINDOW_FULLSCREEN), available == 0);
        TEST_CHECK(window->fullscreen_slot != NULL, available == 0);
        TEST_CHECK(window_manager_find_managed_window(&g_window_manager, window) == NULL, true);

        table_remove(&g_space_manager.view, &destination.sid);
        fullscreen_slot_test_event_destroy(&fixture);
    }
})

TEST_FUNC(mocked_upstream_fullscreen_slot_exit_resize_requires_live_space_membership,
{
    for (enum fullscreen_slot_test_membership membership = FULLSCREEN_SLOT_TEST_MISSING;
         membership <= FULLSCREEN_SLOT_TEST_MOVED; ++membership) {
        struct fullscreen_slot_test_fixture fixture = {0};
        struct application application = { .name = "fullscreen-slot" };
        FULLSCREEN_SLOT_EVENT_SETUP(fixture);
        TEST_CHECK(fullscreen_slot_test_enter(&fixture, &application), true);
        struct window *window = &fixture.a;
        fixture.view.insertion_point = fixture.c.id;
        fullscreen_slot_test_ax_fullscreen = false;
        fullscreen_slot_test_ax_standard = true;
        fullscreen_slot_test_membership = membership;
        TEST_CHECK(window_space(window->id), fixture.view.sid);
        TEST_CHECK(window_is_on_space(window->id, fixture.view.sid), false);
        EVENT_HANDLER_WINDOW_RESIZED((void *)(uintptr_t) window->id, 0);

        struct window_node *a = view_find_window_node(&fixture.view, window->id);
        struct window_node *b = view_find_window_node(&fixture.view, fixture.b.id);
        struct window_node *c = view_find_window_node(&fixture.view, fixture.c.id);
        TEST_CHECK(a && b && c && a != b && a->parent == c->parent, true);
        TEST_CHECK(window_manager_find_managed_window(&g_window_manager, window) == &fixture.view, true);
        TEST_CHECK(window->fullscreen_slot == NULL, true);
        fullscreen_slot_test_event_destroy(&fixture);
    }
})

TEST_FUNC(mocked_upstream_fullscreen_slot_uses_normal_insertion_after_neighbor_id_reuse,
{
    struct fullscreen_slot_test_fixture fixture = {0};
    FULLSCREEN_SLOT_TEST_SETUP(fixture);
    struct view *view = &fixture.view;
    struct window_node *root = view->root;
    root->split = SPLIT_Y;
    root->ratio = 0.4f;
    root->child = CHILD_FIRST;
    TEST_CHECK(window_node_split(view, root, &fixture.c), true);
    struct window_node *right = root->right;
    right->split = SPLIT_X;
    right->ratio = 0.7f;
    right->child = CHILD_FIRST;
    TEST_CHECK(window_node_split(view, right, &fixture.a), true);
    view_remove_window_node_for_fullscreen(&fixture.wm, view, &fixture.a);
    TEST_CHECK(fixture.a.fullscreen_slot != NULL, true);
    struct area right_before = view_find_window_node(view, fixture.b.id)->area;

    // The replacement looks identical to WindowServer, but is not the same window lifetime.
    struct window replacement;
    fullscreen_slot_test_window(&replacement, fixture.b.id);
    TEST_CHECK(table_replace(&fixture.wm.window, &replacement.id, &replacement), true);
    TEST_CHECK(window_manager_tile_window_on_space(&fixture.sm, &fixture.wm, &fixture.a, view->sid, fixture.c.id, false),
               MANAGED_WINDOW_SUCCESS);
    struct window_node *a = view_find_window_node(view, fixture.a.id);
    struct window_node *b = view_find_window_node(view, fixture.b.id);
    struct window_node *c = view_find_window_node(view, fixture.c.id);
    TEST_CHECK(a && c && a->parent == c->parent, true);
    TEST_CHECK(b && memcmp(&b->area, &right_before, sizeof(right_before)) == 0, true);
    TEST_CHECK(fixture.a.fullscreen_slot == NULL, true);
    fullscreen_slot_test_destroy(&fixture);
})

TEST_FUNC(mocked_upstream_fullscreen_slot_rejects_new_view_with_same_space_identity,
{
    struct fullscreen_slot_test_fixture fixture = {0};
    FULLSCREEN_SLOT_TEST_SETUP(fixture);
    struct view *view = &fixture.view;
    TEST_CHECK(window_node_split(view, view->root, &fixture.a), true);
    view_remove_window_node_for_fullscreen(&fixture.wm, view, &fixture.a);
    TEST_CHECK(fixture.a.fullscreen_slot != NULL, true);
    struct view replacement = *view;
    replacement.fullscreen_slot_identity = 0;
    bool space_unverified;
    TEST_CHECK(view_restore_fullscreen_slot(&fixture.sm, &fixture.wm, view, &fixture.a, &space_unverified), NULL);
    TEST_CHECK(window_manager_fullscreen_slot_transition(&fixture.a), FULLSCREEN_SLOT_TRANSITION_EXITED);
    TEST_CHECK(view_restore_fullscreen_slot(&fixture.sm, &fixture.wm, &replacement, &fixture.a, &space_unverified), NULL);
    TEST_CHECK(view_restore_fullscreen_slot(&fixture.sm, &fixture.wm, view, &fixture.a, &space_unverified), view->root);
    fullscreen_slot_test_destroy(&fixture);
})

TEST_FUNC(mocked_upstream_fullscreen_slot_inventory_saves_only_confirmed_fullscreen_entries,
{
    struct fullscreen_slot_test_fixture fixture = {0};
    FULLSCREEN_SLOT_TEST_SETUP(fixture);
    struct view *view = &fixture.view;
    uint32_t remaining[] = { fixture.b.id };
    struct view *mutated[1];
    int mutated_count = 0;

    TEST_CHECK(window_node_split(view, view->root, &fixture.a), true);
    TEST_CHECK(table_try_add(&fixture.wm.managed_window, &fixture.a.id, view), true);
    window_manager_validate_windows_on_space(&fixture.wm, view, remaining, 1, mutated, &mutated_count, 1);
    TEST_CHECK(view_find_window_node(view, fixture.a.id) == NULL, true);
    TEST_CHECK(fixture.a.fullscreen_slot == NULL, true);

    TEST_CHECK(window_node_split(view, view->root, &fixture.a), true);
    TEST_CHECK(table_try_add(&fixture.wm.managed_window, &fixture.a.id, view), true);
    // AX has confirmed native fullscreen, but resize has not updated our cache.
    fullscreen_slot_test_ax_fullscreen = true;
    window_manager_validate_windows_on_space(&fixture.wm, view, remaining, 1, mutated, &mutated_count, 1);
    TEST_CHECK(view_find_window_node(view, fixture.a.id) == NULL, true);
    TEST_CHECK(fixture.a.fullscreen_slot != NULL, true);
    TEST_CHECK(window_manager_find_managed_window(&fixture.wm, &fixture.a) == NULL, true);
    fullscreen_slot_test_destroy(&fixture);
})

TEST_FUNC(mocked_fullscreen_slot_does_not_restore_without_confirmed_ax_exit_and_order_in,
{
    for (int unknown_ax = 0; unknown_ax <= 1; ++unknown_ax) {
        struct fullscreen_slot_test_fixture fixture = {0};
        FULLSCREEN_SLOT_TEST_SETUP(fixture);
        struct view *view = &fixture.view;
        TEST_CHECK(window_node_split(view, view->root, &fixture.c), true);
        TEST_CHECK(view_stack_window_node(view_find_window_node(view, fixture.b.id), &fixture.a), true);
        view_remove_window_node_for_fullscreen(&fixture.wm, view, &fixture.a);
        TEST_CHECK(fixture.a.fullscreen_slot != NULL, true);
        if (unknown_ax) {
            fullscreen_slot_test_ax_fullscreen_read_limit = 0;
            fullscreen_slot_test_ordered_in = false;
            TEST_CHECK(window_manager_tile_window_on_space(&fixture.sm, &fixture.wm, &fixture.a, view->sid, fixture.c.id, true),
                       MANAGED_WINDOW_UNMANAGED);
            TEST_CHECK(fixture.a.fullscreen_slot != NULL, true);
            TEST_CHECK(window_check_flag(&fixture.a, WINDOW_ORDERED_OUT), true);
            TEST_CHECK(fixture.flushes, 0);
            fullscreen_slot_test_ordered_in = true;
            window_clear_flag(&fixture.a, WINDOW_ORDERED_OUT);
        } else {
            fullscreen_slot_test_ordered_known = false;
        }
        TEST_CHECK(window_manager_tile_window_on_space(&fixture.sm, &fixture.wm, &fixture.a, view->sid, fixture.c.id, false),
                   MANAGED_WINDOW_SUCCESS);
        struct window_node *a = view_find_window_node(view, fixture.a.id);
        struct window_node *b = view_find_window_node(view, fixture.b.id);
        struct window_node *c = view_find_window_node(view, fixture.c.id);
        TEST_CHECK(a && b && c && a != b && a->parent == c->parent, true);
        TEST_CHECK(fixture.a.fullscreen_slot == NULL, true);
        fullscreen_slot_test_destroy(&fixture);
    }
})

TEST_FUNC(mocked_fullscreen_slot_is_retired_when_returning_ax_identity_changes,
{
    struct fullscreen_slot_test_fixture fixture = {0};
    struct application application = { .name = "fullscreen-slot" };
    FULLSCREEN_SLOT_EVENT_SETUP(fixture);
    TEST_OVERRIDE(window_manager_test_window_observe, fullscreen_slot_test_observe);
    TEST_OVERRIDE(window_manager_test_window_unobserve, fullscreen_slot_test_unobserve);
    TEST_OVERRIDE(window_manager_ax_generation, fixture.c.ax_generation);
    TEST_CHECK(fullscreen_slot_test_enter(&fixture, &application), true);
    struct window *window = &fixture.a;
    uint64_t generation = window->ax_generation;
    fullscreen_slot_test_ax_fullscreen = false;
    TEST_CHECK(window_manager_fullscreen_slot_transition(window), FULLSCREEN_SLOT_TRANSITION_EXITED);

    TEST_CHECK(window_manager_replace_window_ref(&g_window_manager, window, CFRetain(window->ref)), false);
    TEST_CHECK(window->ax_generation, generation);
    TEST_CHECK(window->fullscreen_slot != NULL && window->fullscreen_slot_exit_confirmed, true);

    AXUIElementRef replacement = (AXUIElementRef) CFRetain(CFSTR("fullscreen-slot-reused-window-id"));
    TEST_CHECK(window_manager_replace_window_ref(&g_window_manager, window, replacement), true);
    TEST_CHECK(window->ax_generation, fixture.c.ax_generation + 1);
    TEST_CHECK(window->fullscreen_slot == NULL && !window->fullscreen_slot_exit_confirmed, true);
    fullscreen_slot_test_event_destroy(&fixture);
})

TEST_FUNC(mocked_fullscreen_slot_respects_bsp_fit_and_defers_flush_until_geometry_is_ready,
{
    enum { FITS, TOO_SMALL, DEFERRED };
    for (int mode = FITS; mode <= DEFERRED; ++mode) {
        struct fullscreen_slot_test_fixture fixture = {0};
        FULLSCREEN_SLOT_TEST_SETUP(fixture);
        struct area available = fixture.display_area;
        struct view *view = &fixture.view;
        struct window_node *root = view->root;
        root->split = SPLIT_Y;
        root->ratio = 0.25f;
        root->child = CHILD_FIRST;
        TEST_CHECK(window_node_split(view, root, &fixture.a), true);

        // Use the real view update and flush gates, with only display bounds mocked.
        view_test_platform_ops.update_windows = NULL;
        fixture.sm.split_overflow = g_space_manager.split_overflow = SPLIT_OVERFLOW_STACK;
        fixture.sm.minimum_tile_width = mode == FITS ? 250 : 800;
        fixture.sm.minimum_tile_height = mode == FITS ? 200 : 500;
        view_remove_window_node_for_fullscreen(&fixture.wm, view, &fixture.a);
        TEST_CHECK(fixture.a.fullscreen_slot != NULL, true);
        if (mode == DEFERRED) fixture.display_area = (struct area) {0};

        TEST_CHECK(window_manager_tile_window_on_space(&fixture.sm, &fixture.wm, &fixture.a, view->sid, 0, true),
                   MANAGED_WINDOW_SUCCESS);
        TEST_CHECK(fixture.a.fullscreen_slot == NULL, true);
        TEST_CHECK(window_manager_find_managed_window(&fixture.wm, &fixture.a) == view, true);
        TEST_CHECK(window_node_is_leaf(root), mode != FITS);
        if (mode == FITS) {
            TEST_CHECK(root->left && root->left->window_list[0] == fixture.a.id, true);
            TEST_CHECK(root->ratio, 0.25f);
        } else {
            TEST_CHECK(root->window_count, 2);
            TEST_CHECK(root->window_list[0], fixture.b.id);
            TEST_CHECK(root->window_list[1], fixture.a.id);
        }
        if (mode == DEFERRED) {
            TEST_CHECK(fixture.flushes, 0);
            TEST_CHECK(view_is_invalid(view) && view_is_dirty(view), true);
            TEST_CHECK(view_check_flag(view, VIEW_BSP_GEOMETRY_PENDING) != 0, true);
            g_space_manager.split_overflow = SPLIT_OVERFLOW_SPLIT;
            view_flush(view);
            TEST_CHECK(fixture.flushes, 0);
            fixture.display_area = available;
            view_flush(view);
            TEST_CHECK(memcmp(&root->area, &available, sizeof(available)) == 0, true);
        }
        TEST_CHECK(fixture.flushes, 1);
        TEST_CHECK(fixture.flushed == root, true);
        TEST_CHECK(view_is_invalid(view) || view_is_dirty(view) || view_check_flag(view, VIEW_BSP_GEOMETRY_PENDING), false);
        fullscreen_slot_test_destroy(&fixture);
    }
})

#undef FULLSCREEN_SLOT_EVENT_SETUP
#undef FULLSCREEN_SLOT_TEST_SETUP
