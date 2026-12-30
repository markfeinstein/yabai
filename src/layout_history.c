#define LAYOUT_HISTORY_DEPTH 16
#define LAYOUT_HISTORY_SPACE_LIMIT 16
#define LAYOUT_HISTORY_SNAPSHOT_LIMIT 32

extern int g_connection;

struct layout_history_entry
{
    struct layout_history_image before, after;
    bool restore_template_order;
};

struct layout_history_journal
{
    uint64_t sid;
    unsigned cursor, count;
    struct layout_history_entry *entries[LAYOUT_HISTORY_DEPTH];
};

struct layout_history_snapshot
{
    char name[LAYOUT_HISTORY_NAME_LIMIT + 1];
    struct layout_history_image *image;
    char parent_uuid[DISPLAY_UUID_STRING_CAPACITY];
    bool pending_retirement, retired;
};

/* Event-loop-owned, including calls through the in-process hotkey path. */
static struct layout_history_journal layout_history_journals[LAYOUT_HISTORY_SPACE_LIMIT];
static unsigned layout_history_next_journal;
static struct layout_history_snapshot layout_history_snapshots[LAYOUT_HISTORY_SNAPSHOT_LIMIT];

static struct layout_history_journal *layout_history_find_journal(uint64_t sid)
{
    if (!sid) return NULL;
    for (unsigned i = 0; i < LAYOUT_HISTORY_SPACE_LIMIT; ++i) {
        if (layout_history_journals[i].sid == sid) return &layout_history_journals[i];
    }
    return NULL;
}

static void layout_history_discard_after(struct layout_history_journal *journal, unsigned cursor)
{
    while (journal->count > cursor) {
        legacy_allocation_free(journal->entries[--journal->count]);
        journal->entries[journal->count] = NULL;
    }
}

static void layout_history_clear_journal(struct layout_history_journal *journal)
{
    layout_history_discard_after(journal, 0);
    journal->cursor = 0;
    journal->sid = 0;
}

static void layout_history_clear_space(uint64_t sid)
{
    struct layout_history_journal *journal = layout_history_find_journal(sid);
    if (journal) layout_history_clear_journal(journal);
}

/* A runtime layout can hide a policy change. Never let undo remove that
 * override and publish a layout that the Space no longer inherits. */
static void layout_history_check_inheritance(uint64_t sid, enum view_type inherited)
{
    struct layout_history_journal *journal = layout_history_find_journal(sid);
    if (!journal) return;
    for (unsigned i = 0; i < journal->count; ++i) {
        const struct layout_history_entry *entry = journal->entries[i];
        if ((!entry->before.explicit_layout && entry->before.layout != inherited) ||
            (!entry->after.explicit_layout && entry->after.layout != inherited)) {
            layout_history_clear_journal(journal);
            return;
        }
    }
}

static struct layout_history_journal *layout_history_new_journal(uint64_t sid)
{
    for (unsigned i = 0; i < LAYOUT_HISTORY_SPACE_LIMIT; ++i) {
        if (!layout_history_journals[i].sid) {
            layout_history_journals[i].sid = sid;
            return &layout_history_journals[i];
        }
    }
    struct layout_history_journal *journal = &layout_history_journals[layout_history_next_journal];
    layout_history_next_journal = (layout_history_next_journal + 1) % LAYOUT_HISTORY_SPACE_LIMIT;
    layout_history_clear_journal(journal);
    journal->sid = sid;
    return journal;
}

static bool layout_history_copy_uuid(CFStringRef uuid, char out[LAYOUT_HISTORY_UUID_CAPACITY])
{
    return cf_is_type(uuid, CFStringGetTypeID()) &&
           CFStringGetCString(uuid, out, LAYOUT_HISTORY_UUID_CAPACITY, kCFStringEncodingUTF8) && out[0];
}

static bool layout_history_window_identity(struct window_manager *wm, const struct view *view,
                                           uint32_t wid, struct layout_history_window *identity)
{
    struct window *window = wid ? window_manager_find_window(wm, wid) : NULL;
    if (!window || window->id != wid || !window->application || window->application->pid <= 0 ||
        window->application->is_hidden || window_manager_find_managed_window(wm, window) != view ||
        window_check_flag(window, WINDOW_MINIMIZE | WINDOW_ORDERED_OUT | WINDOW_FLOAT | WINDOW_FULLSCREEN | WINDOW_STICKY) ||
        __atomic_load_n(&window->id_ptr, __ATOMIC_ACQUIRE) != &window->id) return false;
    *identity = (struct layout_history_window) {
        .wid = wid, .pid = window->application->pid, .ax_generation = window->ax_generation,
        .psn_high = (uint32_t) window->application->psn.highLongOfPSN,
        .psn_low = (uint32_t) window->application->psn.lowLongOfPSN,
    };
    return true;
}

static bool layout_history_window_matches(const struct layout_history_window *a,
                                          const struct layout_history_window *b)
{
    return a->wid == b->wid && a->pid == b->pid && a->ax_generation == b->ax_generation &&
           a->psn_high == b->psn_high && a->psn_low == b->psn_low;
}

static int layout_history_compare_wid(const void *a, const void *b)
{
    uint32_t left = ((const struct layout_history_window *) a)->wid;
    uint32_t right = ((const struct layout_history_window *) b)->wid;
    return (left > right) - (left < right);
}

static bool layout_history_read_node(struct window_manager *wm, const struct view *view,
                                     struct layout_history_image *image, const struct window_node *node,
                                     const struct window_node *parent)
{
    if (!node || node->parent != parent || image->node_count == LAYOUT_HISTORY_NODE_LIMIT ||
        !isfinite(node->ratio) || node->split < SPLIT_NONE || node->split > SPLIT_AUTO ||
        node->child < CHILD_NONE || node->child > CHILD_FIRST || node->window_count < 0 ||
        node->window_count > NODE_MAX_WINDOW_COUNT ||
        image->window_count + node->window_count > LAYOUT_HISTORY_WINDOW_LIMIT) return false;

    struct layout_history_node *saved = &image->nodes[image->node_count++];
    saved->split = node->split;
    saved->child = node->child;
    saved->ratio = node->ratio;
    saved->first_window = image->window_count;
    if (node->left || node->right) {
        if (view->layout != VIEW_BSP || !node->left || !node->right || node->window_count || node->zoom ||
            (node->split != SPLIT_X && node->split != SPLIT_Y) ||
            node->ratio < 0.1f || node->ratio > 0.9f || node->insert_dir) return false;
        saved->left = image->node_count + 1;
        if (!layout_history_read_node(wm, view, image, node->left, node)) return false;
        saved->right = image->node_count + 1;
        return layout_history_read_node(wm, view, image, node->right, node);
    }

    if (!node->window_count) {
        /* Some edits write unused split state even on an empty root. */
        if (parent || node->zoom || node->insert_dir) return false;
        *saved = (struct layout_history_node) {0};
        return true;
    }
    if (node->ratio < 0.1f || node->ratio > 0.9f) saved->ratio = 0.0f; /* uses the view default */
    switch (node->insert_dir) {
    case 0: break;
    case DIR_NORTH: case DIR_EAST: case DIR_SOUTH: case DIR_WEST: case STACK:
        if (view->layout != VIEW_BSP) return false;
        saved->insert_dir = (uint16_t) node->insert_dir;
        break;
    default: return false;
    }
    if (node->zoom) {
        if (view->layout != VIEW_BSP || (node->zoom != parent && node->zoom != view->root)) return false;
        const struct window_node *ancestor = parent;
        saved->zoom_up = 1;
        while (ancestor && ancestor != node->zoom) {
            ancestor = ancestor->parent;
            ++saved->zoom_up;
        }
        if (!ancestor) return false;
    }

    bool matched_order[NODE_MAX_WINDOW_COUNT] = {0};
    saved->window_count = (uint16_t) node->window_count;
    for (int i = 0; i < node->window_count; ++i) {
        unsigned index = image->window_count++;
        uint32_t wid = node->window_list[i];
        if (!layout_history_window_identity(wm, view, wid, &image->inventory[index])) return false;
        image->window_list[index] = wid;
        image->window_order[index] = node->window_order[i];
        int j = 0;
        while (j < node->window_count && node->window_order[j] != wid) ++j;
        if (j == node->window_count || matched_order[j]) return false;
        matched_order[j] = true;
    }
    return true;
}

static bool layout_history_capture(struct window_manager *wm, struct view *view,
                                   struct layout_history_image *image)
{
    if (!view || !view->sid || !view_layout_is_valid(view->layout) ||
        view->layout == VIEW_FLOAT || !layout_history_copy_uuid(view->uuid, image->uuid)) return false;

    image->layout = view->layout;
    image->strip = view->strip;
    image->explicit_layout = view_check_flag(view, VIEW_LAYOUT) != 0;
    image->single_window_zoom = view_check_flag(view, VIEW_SINGLE_WINDOW_ZOOM) != 0;
    image->layout_ownership = view->runtime_ownership[DECLARATIVE_RUNTIME_SPACE_LAYOUT];
    image->insertion_point = view->insertion_point;
    image->scaffold_fingerprint = view->scaffold_fingerprint;
    memcpy(image->scaffold_primary, view->scaffold_primary, sizeof(image->scaffold_primary));
    if (!layout_history_read_node(wm, view, image, view->root, NULL)) return false;
    if (image->single_window_zoom && (image->layout != VIEW_BSP || image->node_count != 1 ||
                                      image->window_count != 1)) return false;
    qsort(image->inventory, image->window_count, sizeof(*image->inventory), layout_history_compare_wid);
    bool insertion_found = !image->insertion_point;
    for (unsigned i = 0; i < image->window_count; ++i) {
        if (i && image->inventory[i - 1].wid == image->inventory[i].wid) return false;
        if (image->inventory[i].wid == image->insertion_point) insertion_found = true;
    }
    if (!insertion_found) return false;
    image->sid = view->sid;
    return true;
}

static void layout_history_begin(struct window_manager *wm, struct view *view,
                                 struct layout_history_image *before)
{
    *before = (struct layout_history_image) {0};
    if (wm == &g_window_manager) (void) layout_history_capture(wm, view, before);
}

static bool layout_history_same_inventory(const struct layout_history_image *a,
                                          const struct layout_history_image *b)
{
    if (a->window_count != b->window_count) return false;
    for (unsigned i = 0; i < a->window_count; ++i) {
        if (!layout_history_window_matches(&a->inventory[i], &b->inventory[i])) return false;
    }
    return true;
}

static bool layout_history_same_scaffold(const struct layout_history_image *a,
                                         const struct layout_history_image *b)
{
    return a->scaffold_fingerprint == b->scaffold_fingerprint &&
           memcmp(a->scaffold_primary, b->scaffold_primary, sizeof(a->scaffold_primary)) == 0;
}

static bool layout_history_same_layout_owner(const struct layout_history_image *a,
                                             const struct layout_history_image *b)
{
    const struct declarative_runtime_cell *left = &a->layout_ownership, *right = &b->layout_ownership;
    return a->explicit_layout == b->explicit_layout && left->present == right->present &&
           (!left->present || (left->source == right->source && left->value.integer == right->value.integer));
}

static bool layout_history_same_state(const struct layout_history_image *a,
                                      const struct layout_history_image *b, bool include_window_order)
{
    if (a->sid != b->sid || strcmp(a->uuid, b->uuid) || !layout_history_same_inventory(a, b) ||
        !layout_history_same_scaffold(a, b) || a->layout != b->layout ||
        memcmp(&a->strip, &b->strip, sizeof(a->strip)) || !layout_history_same_layout_owner(a, b) ||
        a->single_window_zoom != b->single_window_zoom || a->insertion_point != b->insertion_point ||
        a->node_count != b->node_count) return false;
    for (unsigned i = 0; i < a->node_count; ++i) {
        const struct layout_history_node *left = &a->nodes[i], *right = &b->nodes[i];
        if (left->ratio != right->ratio || left->split != right->split || left->child != right->child ||
            left->left != right->left || left->right != right->right || left->zoom_up != right->zoom_up ||
            left->window_count != right->window_count || left->insert_dir != right->insert_dir) return false;
    }
    size_t length = a->window_count * sizeof(uint32_t);
    return memcmp(a->window_list, b->window_list, length) == 0 &&
           (!include_window_order || memcmp(a->window_order, b->window_order, length) == 0);
}

static const struct layout_history_image *layout_history_expected(const struct layout_history_journal *journal)
{
    return journal->cursor ? &journal->entries[journal->cursor - 1]->after : &journal->entries[0]->before;
}

static void layout_history_push(struct layout_history_journal *journal, struct layout_history_entry *entry)
{
    layout_history_discard_after(journal, journal->cursor);
    if (journal->count == LAYOUT_HISTORY_DEPTH) {
        legacy_allocation_free(journal->entries[0]);
        memmove(journal->entries, journal->entries + 1, (LAYOUT_HISTORY_DEPTH - 1) * sizeof(*journal->entries));
        --journal->count;
    }
    journal->entries[journal->count++] = entry;
    journal->cursor = journal->count;
}

static void layout_history_append(struct layout_history_entry *entry)
{
    uint64_t sid = entry->before.sid;
    struct layout_history_journal *journal = layout_history_find_journal(sid);
    /* Focusing a stacked window changes MRU order, but is not a layout edit. */
    if (journal && !layout_history_same_state(layout_history_expected(journal), &entry->before, false)) {
        layout_history_clear_journal(journal);
        journal->sid = sid;
    }
    if (!journal) journal = layout_history_new_journal(sid);
    layout_history_push(journal, entry);
}

static void layout_history_record(struct window_manager *wm, struct view *view,
                                  const struct layout_history_image *before)
{
    if (wm != &g_window_manager || !view) return;
    struct layout_history_image after = {0};
    if (!before->sid || !layout_history_capture(wm, view, &after) ||
        before->sid != after.sid || strcmp(before->uuid, after.uuid) ||
        !layout_history_same_inventory(before, &after) || !layout_history_same_scaffold(before, &after)) {
        layout_history_clear_space(view->sid);
        return;
    }
    if (layout_history_same_state(before, &after, true)) return;

    struct layout_history_entry *entry = legacy_allocation_calloc(1, sizeof(*entry));
    if (!entry) {
        /* The edit already succeeded. Do not allow history to cross this gap. */
        layout_history_clear_space(view->sid);
        return;
    }
    entry->before = *before;
    entry->after = after;
    layout_history_append(entry);
}

static bool layout_history_mentions_window(const struct layout_history_image *image, uint32_t wid)
{
    for (unsigned i = 0; i < image->window_count; ++i) {
        if (image->inventory[i].wid == wid) return true;
    }
    return false;
}

static void layout_history_window_retired(uint32_t wid)
{
    for (unsigned i = 0; i < LAYOUT_HISTORY_SPACE_LIMIT; ++i) {
        struct layout_history_journal *journal = &layout_history_journals[i];
        if (journal->count && layout_history_mentions_window(layout_history_expected(journal), wid)) {
            layout_history_clear_journal(journal);
        }
    }
    for (unsigned i = 0; i < LAYOUT_HISTORY_SNAPSHOT_LIMIT; ++i) {
        struct layout_history_snapshot *snapshot = &layout_history_snapshots[i];
        if (snapshot->image && layout_history_mentions_window(snapshot->image, wid)) snapshot->retired = true;
    }
}

static void layout_history_space_retired(uint64_t sid, CFStringRef known_uuid)
{
    layout_history_clear_space(sid);
    char uuid[LAYOUT_HISTORY_UUID_CAPACITY];
    if (!layout_history_copy_uuid(known_uuid, uuid)) return;
    for (unsigned i = 0; i < LAYOUT_HISTORY_SNAPSHOT_LIMIT; ++i) {
        struct layout_history_snapshot *snapshot = &layout_history_snapshots[i];
        if (snapshot->image && !strcmp(snapshot->image->uuid, uuid)) snapshot->retired = true;
    }
}

/* SLS can report destruction of the old SID before it reports a replacement
 * SID for the same Desktop. Keep candidates until a topology commit. */
static bool layout_history_defer_retirement(struct view *view)
{
    char uuid[LAYOUT_HISTORY_UUID_CAPACITY];
    if (!layout_history_copy_uuid(view->uuid, uuid)) return false;
    bool found = false;
    for (unsigned i = 0; i < LAYOUT_HISTORY_SNAPSHOT_LIMIT; ++i) {
        struct layout_history_snapshot *snapshot = &layout_history_snapshots[i];
        if (!snapshot->image || snapshot->retired || strcmp(snapshot->image->uuid, uuid)) continue;
        if (view->declarative_identity.parent_display_uuid[0]) {
            display_manager_copy_uuid_string(snapshot->parent_uuid, view->declarative_identity.parent_display_uuid);
        }
        snapshot->pending_retirement = true;
        found = true;
    }
    return found;
}

static void layout_history_confirm_retirements(const struct declarative_topology *topology)
{
    for (unsigned i = 0; i < LAYOUT_HISTORY_SNAPSHOT_LIMIT; ++i) {
        struct layout_history_snapshot *snapshot = &layout_history_snapshots[i];
        if (!snapshot->pending_retirement) continue;
        snapshot->pending_retirement = false;
        if (!declarative_topology_display_id_for_uuid(topology, snapshot->parent_uuid)) continue;
        bool survived = false;
        for (size_t j = 0; j < topology->space_count; ++j) {
            if (!strcmp(topology->spaces[j].uuid, snapshot->image->uuid)) {
                survived = true;
                break;
            }
        }
        if (!survived) snapshot->retired = true;
    }
}

static enum layout_history_result layout_history_verify_space(uint64_t sid, const char *uuid)
{
    if (mission_control_is_active() || g_mouse_state.current_action != MOUSE_MODE_NONE ||
        g_mouse_state.bsp_live_resize_active || g_mouse_state.native_move.dragging ||
        g_mouse_state.native_resize.claimed) return LAYOUT_HISTORY_UNAVAILABLE;
    uint32_t did = space_display_id(sid);
    if (!did || !CGDisplayIsActive(did) || !space_is_user(sid)) return LAYOUT_HISTORY_UNAVAILABLE;
    CGRect bounds = display_bounds_constrained(did, false);
    if (CGRectIsEmpty(bounds) || !isfinite(bounds.origin.x) || !isfinite(bounds.origin.y) ||
        !isfinite(bounds.size.width) || !isfinite(bounds.size.height)) return LAYOUT_HISTORY_UNAVAILABLE;
    CFStringRef live_uuid = SLSSpaceCopyName(g_connection, sid);
    char actual[LAYOUT_HISTORY_UUID_CAPACITY];
    bool known = layout_history_copy_uuid(live_uuid, actual);
    if (live_uuid) CFRelease(live_uuid);
    if (!known) return LAYOUT_HISTORY_UNAVAILABLE;
    return strcmp(actual, uuid) ? LAYOUT_HISTORY_STALE : LAYOUT_HISTORY_OK;
}

static enum layout_history_result layout_history_verify_window(uint64_t sid, const struct layout_history_window *identity)
{
    struct window *window = window_manager_find_window(&g_window_manager, identity->wid);
    if (!window || !window->ref) return LAYOUT_HISTORY_UNAVAILABLE;
    uint32_t wid = 0;
    AXError error = window_manager_ax_window_id_with_status(window->ref, &wid);
    if (error == kAXErrorInvalidUIElement) return LAYOUT_HISTORY_STALE;
    if (error != kAXErrorSuccess || !wid) return LAYOUT_HISTORY_UNAVAILABLE;
    if (wid != identity->wid) return LAYOUT_HISTORY_STALE;

    CFArrayRef membership = window_copy_space_membership(identity->wid);
    if (!membership) return LAYOUT_HISTORY_UNAVAILABLE;
    bool belongs = CFArrayGetCount(membership) == 1 && window_space_membership_contains(membership, sid);
    CFRelease(membership);
    if (!belongs) return LAYOUT_HISTORY_STALE;
    int connection = 0;
    pid_t pid = 0;
    if (SLSGetWindowOwner(g_connection, identity->wid, &connection) != kCGErrorSuccess || !connection ||
        SLSConnectionGetPID(connection, &pid) != kCGErrorSuccess) return LAYOUT_HISTORY_UNAVAILABLE;
    return pid == identity->pid ? LAYOUT_HISTORY_OK : LAYOUT_HISTORY_STALE;
}

#ifdef TESTS
static enum layout_history_result (*layout_history_live_space)(uint64_t, const char *) = layout_history_verify_space;
static enum layout_history_result (*layout_history_live_window)(uint64_t, const struct layout_history_window *) = layout_history_verify_window;
#else
#define layout_history_live_space layout_history_verify_space
#define layout_history_live_window layout_history_verify_window
#endif

static void layout_history_release_tree(struct window_node *node)
{
    if (!node) return;
    layout_history_release_tree(node->left);
    layout_history_release_tree(node->right);
    insert_feedback_destroy(node);
    legacy_allocation_free(node);
}

static enum layout_history_result layout_history_verify_live(struct view *view,
                                                             const struct layout_history_image *image)
{
    /* Capture checked each tree member's owner. The count excludes extra
     * managed mappings that are not represented in the tree. */
    unsigned managed_count = 0;
    table_for (struct view *owner, g_window_manager.managed_window, {
        if (owner == view) ++managed_count;
    })
    if (managed_count != image->window_count) return LAYOUT_HISTORY_STALE;
    enum layout_history_result status = layout_history_live_space(view->sid, image->uuid);
    if (status != LAYOUT_HISTORY_OK) return status;
    for (unsigned i = 0; i < image->window_count; ++i) {
        status = layout_history_live_window(view->sid, &image->inventory[i]);
        if (status != LAYOUT_HISTORY_OK) return status;
    }
    return LAYOUT_HISTORY_OK;
}

static enum layout_history_result layout_history_apply(struct view *view,
                                                       const struct layout_history_image *current,
                                                       const struct layout_history_image *target,
                                                       const uint32_t *order)
{
    /* Even an empty Space is captured with a root node. */
    const unsigned node_count = target->node_count;
    if (!node_count || node_count > LAYOUT_HISTORY_NODE_LIMIT ||
        current->sid != target->sid || strcmp(current->uuid, target->uuid) ||
        !layout_history_same_inventory(current, target) || !layout_history_same_scaffold(current, target)) {
        return LAYOUT_HISTORY_STALE;
    }
    enum layout_history_result status = layout_history_verify_live(view, current);
    if (status != LAYOUT_HISTORY_OK) return status;

    /* Reserve the whole frame buffer up front: the ordinary flush grows a
     * temporary stretch buffer and treats exhaustion as fatal. */
    bool visible = view_space_is_visible(view->sid);
    struct window_capture *captures = NULL;
    if (visible && !ts_buf_try_fit(captures, target->window_count)) return LAYOUT_HISTORY_RESOURCE;

    struct window_node *nodes[LAYOUT_HISTORY_NODE_LIMIT];
    unsigned allocated = 0;
    while (allocated < node_count) {
        struct window_node *node = legacy_allocation_calloc(1, sizeof(*node));
        if (!node) { status = LAYOUT_HISTORY_RESOURCE; goto fail; }
        nodes[allocated++] = node;
    }
    for (unsigned i = 0; i < node_count; ++i) {
        const struct layout_history_node *saved = &target->nodes[i];
        struct window_node *node = nodes[i];
        node->ratio = saved->ratio;
        node->split = saved->split;
        node->child = saved->child;
        node->insert_dir = saved->insert_dir;
        node->window_count = saved->window_count;
        size_t length = saved->window_count * sizeof(uint32_t);
        memcpy(node->window_list, target->window_list + saved->first_window, length);
        memcpy(node->window_order, order + saved->first_window, length);
        if (saved->left) {
            node->left = nodes[saved->left - 1];
            node->right = nodes[saved->right - 1];
            node->left->parent = node;
            node->right->parent = node;
        }
        if (saved->zoom_up) {
            struct window_node *ancestor = node;
            for (unsigned j = 0; j < saved->zoom_up; ++j) {
                ancestor = ancestor->parent;
                if (!ancestor) { status = LAYOUT_HISTORY_STALE; goto fail; }
            }
            node->zoom = ancestor;
        }
    }
    /* The AX destruction callback can invalidate a tracked window during preflight. */
    for (unsigned i = 0; i < current->window_count; ++i) {
        struct layout_history_window identity;
        if (!layout_history_window_identity(&g_window_manager, view, current->inventory[i].wid, &identity) ||
            !layout_history_window_matches(&identity, &current->inventory[i])) {
            status = LAYOUT_HISTORY_STALE;
            goto fail;
        }
    }

    /* Commit the entire logical layout without a fallible allocation or a
     * membership change. The normal update/flush realizes it on this display. */
    struct window_node *retired = view->root;
    view->root = nodes[0];
    view->layout = target->layout;
    view->strip = target->strip;
    view->insertion_point = target->insertion_point;
    view->runtime_ownership[DECLARATIVE_RUNTIME_SPACE_LAYOUT] = target->layout_ownership;
    view_clear_flag(view, VIEW_LAYOUT | VIEW_SINGLE_WINDOW_ZOOM);
    if (target->explicit_layout) view_set_flag(view, VIEW_LAYOUT);
    if (target->single_window_zoom) view_set_flag(view, VIEW_SINGLE_WINDOW_ZOOM);
    layout_history_release_tree(retired);
    view_update(view);
    /* Bounds can disappear after preflight. Keep the committed logical tree
     * dirty rather than applying uninitialized frames. */
    if (visible && !view_is_invalid(view)) {
        window_node_capture_windows(view->root, &captures);
        view_clear_flag(view, VIEW_IS_DIRTY);
        if (ts_buf_len(captures)) {
            struct view *previous = layout_history_applying_frames;
            layout_history_applying_frames = view;
            window_manager_animate_window_list(captures, ts_buf_len(captures));
            layout_history_applying_frames = previous;
        }
    }
    return LAYOUT_HISTORY_OK;

fail:
    while (allocated) legacy_allocation_free(nodes[--allocated]);
    return status;
}

static enum layout_history_result layout_history_step(uint64_t sid, bool redo)
{
    struct layout_history_journal *journal = layout_history_find_journal(sid);
    if (!journal || (redo ? journal->cursor == journal->count : !journal->cursor)) return LAYOUT_HISTORY_EMPTY;
    struct view *view = space_manager_lookup_view(&g_space_manager, sid);
    if (!view) return LAYOUT_HISTORY_UNAVAILABLE;
    struct layout_history_image current = {0};
    if (!layout_history_capture(&g_window_manager, view, &current) ||
        !layout_history_same_state(layout_history_expected(journal), &current, false)) {
        layout_history_clear_journal(journal);
        return LAYOUT_HISTORY_STALE;
    }
    const struct layout_history_entry *entry = journal->entries[redo ? journal->cursor : journal->cursor - 1];
    const struct layout_history_image *target = redo ? &entry->after : &entry->before;
    /* Undo a track edit, not the focus changes made since it was recorded.
     * Track layouts always use one flat root. Named restores remain explicit. */
    bool keep_focus = !entry->restore_template_order && view_layout_is_tracks(current.layout) &&
                      view_layout_is_tracks(target->layout);
    enum layout_history_result result = layout_history_apply(view, &current, target,
        keep_focus ? current.window_order : target->window_order);
    if (result == LAYOUT_HISTORY_OK) {
        if (redo) ++journal->cursor;
        else --journal->cursor;
    } else if (result == LAYOUT_HISTORY_STALE) {
        layout_history_clear_journal(journal);
    }
    return result;
}

static bool layout_history_name_is_valid(const char *name, size_t length)
{
    if (!name || !length || length > LAYOUT_HISTORY_NAME_LIMIT) return false;
    for (size_t i = 0; i < length; ++i) {
        unsigned char c = (unsigned char) name[i];
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) continue;
        if (!i || (c != '-' && c != '_' && c != '.')) return false;
    }
    return true;
}

static struct layout_history_snapshot *layout_history_find_snapshot(const char *uuid, const char *name)
{
    for (unsigned i = 0; i < LAYOUT_HISTORY_SNAPSHOT_LIMIT; ++i) {
        struct layout_history_snapshot *snapshot = &layout_history_snapshots[i];
        if (snapshot->image && !strcmp(snapshot->image->uuid, uuid) && !strcmp(snapshot->name, name)) return snapshot;
    }
    return NULL;
}

static struct layout_history_snapshot *layout_history_snapshot_slot(void)
{
    struct layout_history_snapshot *retired = NULL;
    for (unsigned i = 0; i < LAYOUT_HISTORY_SNAPSHOT_LIMIT; ++i) {
        struct layout_history_snapshot *snapshot = &layout_history_snapshots[i];
        if (!snapshot->image) return snapshot;
        if (!retired && snapshot->retired) retired = snapshot;
    }
    return retired;
}

static enum layout_history_result layout_history_take_snapshot(uint64_t sid, const char *name)
{
    struct view *view = space_manager_lookup_view(&g_space_manager, sid);
    struct layout_history_image current = {0};
    if (!layout_history_capture(&g_window_manager, view, &current)) return LAYOUT_HISTORY_UNAVAILABLE;
    enum layout_history_result status = layout_history_verify_live(view, &current);
    if (status != LAYOUT_HISTORY_OK) return status;
    struct layout_history_snapshot *slot = layout_history_find_snapshot(current.uuid, name);
    if (!slot) slot = layout_history_snapshot_slot();
    if (!slot) return LAYOUT_HISTORY_LIMIT;
    struct layout_history_image *image = legacy_allocation_calloc(1, sizeof(*image));
    if (!image) return LAYOUT_HISTORY_RESOURCE;
    *image = current;
    legacy_allocation_free(slot->image);
    slot->image = image;
    slot->retired = slot->pending_retirement = false;
    display_manager_copy_uuid_string(slot->parent_uuid, view->declarative_identity.parent_display_uuid);
    /* Legacy views need not have gone through declarative publication. */
    if (!slot->parent_uuid[0]) {
        CFStringRef parent = SLSCopyManagedDisplayForSpace(g_connection, sid);
        if (parent) {
            if (!CFStringGetCString(parent, slot->parent_uuid, sizeof(slot->parent_uuid), kCFStringEncodingUTF8))
                slot->parent_uuid[0] = '\0';
            CFRelease(parent);
        }
    }
    memcpy(slot->name, name, strlen(name) + 1);
    return LAYOUT_HISTORY_OK;
}

static enum layout_history_result layout_history_restore_snapshot(uint64_t sid, const char *name)
{
    struct view *view = space_manager_lookup_view(&g_space_manager, sid);
    struct layout_history_image current = {0};
    if (!layout_history_capture(&g_window_manager, view, &current)) return LAYOUT_HISTORY_UNAVAILABLE;
    struct layout_history_snapshot *snapshot = layout_history_find_snapshot(current.uuid, name);
    if (!snapshot) return LAYOUT_HISTORY_EMPTY;
    if (snapshot->retired || !layout_history_same_inventory(&current, snapshot->image)) return LAYOUT_HISTORY_STALE;
    if (current.layout != snapshot->image->layout || !layout_history_same_scaffold(&current, snapshot->image)) {
        return LAYOUT_HISTORY_INCOMPATIBLE;
    }

    /* Recovery matches the Space UUID, not the display, ordinal, or numeric
     * SID. It restores the arrangement without changing current layout policy. */
    struct layout_history_image target = *snapshot->image;
    target.sid = current.sid;
    target.explicit_layout = current.explicit_layout;
    target.layout_ownership = current.layout_ownership;
    struct layout_history_entry *entry = NULL;
    if (!layout_history_same_state(&current, &target, true)) {
        entry = legacy_allocation_calloc(1, sizeof(*entry));
        if (!entry) return LAYOUT_HISTORY_RESOURCE;
        entry->before = current;
        entry->after = target;
    }
    enum layout_history_result result = layout_history_apply(view, &current, &target, target.window_order);
    if (entry) {
        if (result == LAYOUT_HISTORY_OK) layout_history_append(entry);
        else legacy_allocation_free(entry);
    }
    return result;
}

static enum declarative_apply_result layout_history_set_space_layout(uint64_t sid, enum view_type layout)
{
    struct view *view = space_manager_lookup_view(&g_space_manager, sid);
    struct layout_history_image before;
    layout_history_begin(&g_window_manager, view, &before);
    enum declarative_apply_result result = declarative_apply_runtime_layout_for_space(sid, layout);
    if (result == DECLARATIVE_APPLY_OK) layout_history_record(&g_window_manager, view, &before);
    return result;
}

static enum window_op_error layout_history_resize_window(struct window *window, int direction, float dx, float dy)
{
    struct view *view = window_manager_find_managed_window(&g_window_manager, window);
    struct layout_history_image before;
    layout_history_begin(&g_window_manager, view, &before);
    enum window_op_error result = window_manager_resize_window_relative(&g_window_manager, window, direction, dx, dy, true);
    if (result == WINDOW_OP_ERROR_SUCCESS) layout_history_record(&g_window_manager, view, &before);
    return result;
}
