// Included by drop_preview.c to exercise the projection and actual drop commits.
#include <inttypes.h>

enum { LAYOUT_PROP_WINDOWS = 8, LAYOUT_PROP_STEPS = 192, LAYOUT_PROP_NODES = 2 * LAYOUT_PROP_WINDOWS };

enum layout_prop_kind {
    LAYOUT_PROP_INSERT, LAYOUT_PROP_REMOVE, LAYOUT_PROP_SWAP, LAYOUT_PROP_STACK,
    LAYOUT_PROP_TOP, LAYOUT_PROP_RIGHT, LAYOUT_PROP_BOTTOM, LAYOUT_PROP_LEFT, LAYOUT_PROP_TRANSFER,
    LAYOUT_PROP_KIND_COUNT,
};

static const struct {
    const char *name;
    enum mouse_drop_action action;
    enum window_node_split split;
    enum window_node_child child;
} layout_prop_kinds[] = {
    [LAYOUT_PROP_INSERT] = { "insert" },
    [LAYOUT_PROP_REMOVE] = { "remove" },
    [LAYOUT_PROP_SWAP] = { "swap", MOUSE_DROP_ACTION_SWAP },
    [LAYOUT_PROP_STACK] = { "stack", MOUSE_DROP_ACTION_STACK },
    [LAYOUT_PROP_TOP] = { "warp-top", MOUSE_DROP_ACTION_WARP_TOP, SPLIT_X, CHILD_FIRST },
    [LAYOUT_PROP_RIGHT] = { "warp-right", MOUSE_DROP_ACTION_WARP_RIGHT, SPLIT_Y, CHILD_SECOND },
    [LAYOUT_PROP_BOTTOM] = { "warp-bottom", MOUSE_DROP_ACTION_WARP_BOTTOM, SPLIT_X, CHILD_SECOND },
    [LAYOUT_PROP_LEFT] = { "warp-left", MOUSE_DROP_ACTION_WARP_LEFT, SPLIT_Y, CHILD_FIRST },
    [LAYOUT_PROP_TRANSFER] = { "transfer", MOUSE_DROP_ACTION_NONE },
};

struct layout_prop_op {
    enum layout_prop_kind kind;
    uint32_t window, target, space;
};

struct layout_prop_entry {
    struct window_node *leaf;
    unsigned space, members; // Space 0 is absent; members is the bitset of IDs in the leaf.
    CGRect frame;
};

struct layout_prop_snapshot {
    struct layout_prop_entry windows[LAYOUT_PROP_WINDOWS + 1]; // IDs start at one.
    struct window_node *nodes[LAYOUT_PROP_NODES];
    unsigned node_count;
};

struct layout_prop_fixture {
    struct view views[3]; // Space zero means absent.
    struct window windows[LAYOUT_PROP_WINDOWS + 1];
    struct window_manager wm;
};

struct layout_prop_failure {
    const char *check;
    unsigned step;
    uint32_t window;
    CGRect expected, actual;
};

struct layout_prop_coverage {
    unsigned local, cross;
    unsigned applied, projected, declined, sibling_swaps, empty_transfers;
};

// A private unsigned 32-bit generator, independent of libc's random state.
static uint32_t layout_prop_random(uint32_t *state)
{
    *state += UINT32_C(0x9e3779b9);
    uint32_t bits = *state;
    bits = (bits ^ (bits >> 16)) * UINT32_C(0x85ebca6b);
    bits = (bits ^ (bits >> 13)) * UINT32_C(0xc2b2ae35);
    return bits ^ (bits >> 16);
}

static void layout_prop_generate(uint32_t seed, struct layout_prop_op *ops)
{
    for (unsigned i = 0; i < LAYOUT_PROP_STEPS; ++i) {
        uint32_t kind = layout_prop_random(&seed) % LAYOUT_PROP_KIND_COUNT;
        // Insert more often than removing so the tape reaches nested layouts.
        if (layout_prop_random(&seed) % 4 == 0) kind = LAYOUT_PROP_INSERT;
        ops[i].kind = (enum layout_prop_kind) kind;
        ops[i].window = 1 + layout_prop_random(&seed) % LAYOUT_PROP_WINDOWS;
        ops[i].target = 1 + layout_prop_random(&seed) % LAYOUT_PROP_WINDOWS;
        ops[i].space = 1 + layout_prop_random(&seed) % 2;
    }
}

static struct area layout_prop_bounds(struct view *view, void *context)
{
    return view->sid == 1 ? (struct area) { -3100, 40, 3000, 2400 }
                          : (struct area) { 75, -200, 2800, 2200 };
}

static bool layout_prop_not_visible(uint64_t sid, void *context) { return false; }
static CFStringRef layout_prop_no_display(int cid, uint64_t sid) { return NULL; }
static CFUUIDRef layout_prop_no_display_uuid(CGDirectDisplayID did) { return NULL; }
static void layout_prop_no_animation(struct window_capture *captures, int count) {}
static bool layout_prop_space_move(uint64_t sid, struct window *window) { return true; }
static bool layout_prop_sa_transport(char *bytes, size_t length) { return true; }

static unsigned layout_prop_bit(uint32_t wid) { return 1U << wid; }

static bool layout_prop_contains(CGRect outer, CGRect inner)
{
    return isfinite(inner.origin.x) && isfinite(inner.origin.y) &&
           isfinite(inner.size.width) && isfinite(inner.size.height) &&
           inner.size.width > 0 && inner.size.height > 0 && CGRectContainsRect(outer, inner);
}

static const char *layout_prop_scan_node(struct view *view, struct window_node *node,
                                        struct window_node *parent, CGRect bounds,
                                        struct layout_prop_snapshot *scan)
{
    if (!node || node->parent != parent) return "broken parent link";
    for (unsigned i = 0; i < scan->node_count; ++i) {
        if (scan->nodes[i] == node) return "cycle or shared node";
    }
    if (scan->node_count == LAYOUT_PROP_NODES) return "too many BSP nodes";
    scan->nodes[scan->node_count++] = node;
    CGRect frame = CGRectMake(node->area.x, node->area.y, node->area.w, node->area.h);
    if (!layout_prop_contains(bounds, frame)) return "nonpositive, nonfinite, or out-of-bounds node frame";
    if (!parent && !CGRectEqualToRect(bounds, frame)) {
        CGFloat cap = view->single_window_max_width;
        CGRect centered = CGRectInset(bounds, (bounds.size.width - cap) / 2, 0);
        if (!cap || !CGRectEqualToRect(centered, frame)) return "root is neither full nor centered at its cap";
    }
    if (node->left || node->right) {
        if (!node->left || !node->right || node->window_count) return "internal node is not a binary split";
        if ((node->split != SPLIT_X && node->split != SPLIT_Y) ||
            !isfinite(node->ratio) || node->ratio <= 0 || node->ratio >= 1) return "invalid split or ratio";
        const char *check = layout_prop_scan_node(view, node->left, node, frame, scan);
        if (!check) check = layout_prop_scan_node(view, node->right, node, frame, scan);
        if (check) return check;

        struct area a = node->left->area, b = node->right->area, p = node->area;
        bool vertical = node->split == SPLIT_Y;
        float gap = vertical ? b.x - (a.x + a.w) : b.y - (a.y + a.h);
        float tail = vertical ? (p.x + p.w) - (b.x + b.w) : (p.y + p.h) - (b.y + b.h);
        float expected_gap = view->window_gap;
        // Integer tile rounding can leave a pixel after either child.
        bool spans = vertical ? a.x == p.x && a.y == p.y && b.y == p.y && a.h == p.h && b.h == p.h
                              : a.y == p.y && a.x == p.x && b.x == p.x && a.w == p.w && b.w == p.w;
        if (!spans || gap < expected_gap || gap > expected_gap + 1 || tail < 0 || tail > 2)
            return "children overlap or do not partition the parent";
        return NULL;
    }

    if (node->window_count < (parent != NULL) || node->window_count > LAYOUT_PROP_WINDOWS)
        return "leaf has an invalid window count";
    unsigned members = 0, order = 0;
    for (int i = 0; i < node->window_count; ++i) {
        uint32_t wid = node->window_list[i], recent = node->window_order[i];
        if (!wid || wid > LAYOUT_PROP_WINDOWS || !recent || recent > LAYOUT_PROP_WINDOWS)
            return "leaf has an unknown window ID";
        if ((members & layout_prop_bit(wid)) || scan->windows[wid].leaf)
            return "window occurs more than once in the layout";
        members |= layout_prop_bit(wid);
        order |= layout_prop_bit(recent);
    }
    if (members != order) return "stack order is not a permutation of membership";
    for (int i = 0; i < node->window_count; ++i) {
        scan->windows[node->window_list[i]] = (struct layout_prop_entry) {
            .leaf = node, .space = (unsigned) view->sid, .members = members, .frame = frame,
        };
    }
    return NULL;
}

static const char *layout_prop_snapshot(struct layout_prop_fixture *fixture, struct layout_prop_snapshot *scan)
{
    *scan = (struct layout_prop_snapshot) {0};
    for (unsigned space = 1; space <= 2; ++space) {
        struct view *view = &fixture->views[space];
        struct area bounds = layout_prop_bounds(view, NULL);
        const char *check = layout_prop_scan_node(view, view->root, NULL,
                                                 CGRectMake(bounds.x, bounds.y, bounds.w, bounds.h), scan);
        if (check) return check;
    }
    return NULL;
}

static struct layout_prop_failure layout_prop_check_projection(const struct drop_projection *plan,
                                                               const struct layout_prop_snapshot *before,
                                                               const struct layout_prop_snapshot *after,
                                                               uint32_t wid)
{
    struct layout_prop_entry destination = after->windows[wid];
    if (!CGRectEqualToRect(plan->destination, destination.frame)) return (struct layout_prop_failure) {
        .check = "preview destination differs from commit", .window = wid,
        .expected = destination.frame, .actual = plan->destination,
    };
    if (plan->count < 0 || plan->count > DROP_PREVIEW_TILES)
        return (struct layout_prop_failure) { .check = "invalid affected outline count" };
    unsigned outlined = 0;
    for (int i = 0; i < plan->count; ++i) {
        struct drop_outline outline = plan->affected[i];
        if (!outline.id || outline.id > LAYOUT_PROP_WINDOWS)
            return (struct layout_prop_failure) { .check = "outline has an unknown window ID", .window = outline.id };
        struct layout_prop_entry entry = after->windows[outline.id];
        if (!entry.leaf || entry.leaf == destination.leaf || (outlined & entry.members) ||
            CGRectEqualToRect(before->windows[outline.id].frame, entry.frame))
            return (struct layout_prop_failure) { .check = "unexpected or duplicate affected outline", .window = outline.id };
        if (!CGRectEqualToRect(outline.frame, entry.frame)) return (struct layout_prop_failure) {
            .check = "affected outline differs from commit", .window = outline.id,
            .expected = entry.frame, .actual = outline.frame,
        };
        outlined |= entry.members;
    }
    for (uint32_t id = 1; id <= LAYOUT_PROP_WINDOWS; ++id) {
        struct layout_prop_entry entry = after->windows[id];
        if (entry.leaf && entry.leaf != destination.leaf && !(outlined & layout_prop_bit(id)) &&
            !CGRectEqualToRect(before->windows[id].frame, entry.frame)) return (struct layout_prop_failure) {
            .check = "changed tile lacks an affected outline", .window = id, .expected = entry.frame,
        };
    }
    return (struct layout_prop_failure) {0};
}

static struct layout_prop_failure layout_prop_step(struct layout_prop_fixture *fixture,
                                                   const struct layout_prop_op *op,
                                                   struct layout_prop_snapshot *before,
                                                   struct layout_prop_coverage *coverage)
{
    struct layout_prop_entry source = before->windows[op->window], target = before->windows[op->target];
    struct window *drag = &fixture->windows[op->window], *dst_window = &fixture->windows[op->target];
    struct view *src = &fixture->views[source.space], *dst = &fixture->views[target.space];
    bool insert = op->kind == LAYOUT_PROP_INSERT, remove = op->kind == LAYOUT_PROP_REMOVE;
    bool transfer = op->kind == LAYOUT_PROP_TRANSFER, stack = op->kind == LAYOUT_PROP_STACK;
    enum mouse_drop_action action = layout_prop_kinds[op->kind].action;
    enum window_node_split split = layout_prop_kinds[op->kind].split;
    enum window_node_child child = layout_prop_kinds[op->kind].child;
    unsigned moving = layout_prop_bit(op->window);
    bool single = source.members == moving;

    // A tape records concrete operands. Deleting a command during shrinking
    // can invalidate a later command; that command then remains a no-op.
    if (insert) {
        if (source.leaf) return (struct layout_prop_failure) {0};
        dst = &fixture->views[op->space];
    } else if (!source.leaf || (transfer && source.space == op->space) ||
               (!remove && !transfer && (!target.leaf || source.leaf == target.leaf)) ||
               (stack && !single)) {
        return (struct layout_prop_failure) {0};
    }
    if (transfer) dst = &fixture->views[op->space];
    bool sibling_swap = split && single && source.leaf->parent &&
                        source.leaf->parent == target.leaf->parent && source.leaf->parent->split == split;
    bool swap = action == MOUSE_DROP_ACTION_SWAP || sibling_swap;
    bool empty_transfer = transfer && !dst->root->window_count && !dst->root->left;

    struct drop_projection plan;
    bool projected = false;
    if (!insert && !remove) {
        // Take object representations, not struct assignments, for the read-only check.
        unsigned char views[sizeof fixture->views];
        unsigned char nodes[LAYOUT_PROP_NODES][sizeof(struct window_node)];
        memcpy(views, fixture->views, sizeof views);
        for (unsigned i = 0; i < before->node_count; ++i) memcpy(nodes[i], before->nodes[i], sizeof nodes[i]);
        projected = drop_project(src, dst, drag, transfer ? 0 : dst_window->id, action, &plan);
        if (memcmp(views, fixture->views, sizeof views))
            return (struct layout_prop_failure) { .check = "projection mutated a view" };
        for (unsigned i = 0; i < before->node_count; ++i) {
            if (memcmp(nodes[i], before->nodes[i], sizeof nodes[i]))
                return (struct layout_prop_failure) { .check = "projection mutated a node" };
        }
        if (projected != (swap || single))
            return (struct layout_prop_failure) { .check = "projection accepted unsupported drop or rejected supported drop" };
        if (projected && plan.action != (swap ? MOUSE_DROP_ACTION_SWAP : action))
            return (struct layout_prop_failure) { .check = "projected action differs from committed action" };
    }

    if (insert) {
        uint32_t anchor = (target.space == op->space) ? dst_window->id : 0;
        if (!view_add_window_node_with_insertion_point(dst, drag, anchor) ||
            !table_try_add(&fixture->wm.managed_window, &drag->id, dst))
            return (struct layout_prop_failure) { .check = "insert failed" };
    } else if (remove) {
        view_remove_window_node(src, drag);
        table_remove(&fixture->wm.managed_window, &drag->id);
    } else if (transfer) {
        mouse_drop_no_target(&g_space_manager, &fixture->wm, src, dst, drag, source.leaf);
    } else if (stack) {
        mouse_drop_action_stack(&fixture->wm, src, drag, dst, dst_window);
    } else if (split) {
        mouse_drop_action_warp(&fixture->wm, src, source.leaf, drag, dst, target.leaf, dst_window, split, child);
    } else if (!mouse_drop_action_swap(&fixture->wm, src, source.leaf, drag, dst, target.leaf, dst_window)) {
        return (struct layout_prop_failure) { .check = "swap failed" };
    }

    struct layout_prop_snapshot after;
    const char *check = layout_prop_snapshot(fixture, &after);
    if (check) return (struct layout_prop_failure) { .check = check };
    // Model ownership and stack groups from the pre-operation snapshot,
    // independently of node addresses, post-operation searches, and ratios.
    unsigned moved_group = moving | (stack ? target.members : 0);
    int owned = 0;
    for (uint32_t id = 1; id <= LAYOUT_PROP_WINDOWS; ++id) {
        unsigned space = before->windows[id].space, members = before->windows[id].members;
        if (swap) {
            if (members == source.members) space = target.space;
            else if (members == target.members) space = source.space;
        } else if (remove && id == op->window) {
            space = members = 0;
        } else if (moved_group & layout_prop_bit(id)) {
            space = (unsigned) dst->sid;
            members = moved_group;
        } else {
            members &= ~moving;
            if (!members) space = 0;
        }
        struct view *owner = window_manager_find_managed_window(&fixture->wm, &fixture->windows[id]);
        if (after.windows[id].space != space || owner != (space ? &fixture->views[space] : NULL))
            return (struct layout_prop_failure) { .check = "window ownership differs from model", .window = id };
        if (after.windows[id].members != members)
            return (struct layout_prop_failure) { .check = "stack membership differs from model", .window = id };
        owned += space != 0;
    }
    if (fixture->wm.managed_window.count != owned)
        return (struct layout_prop_failure) { .check = "managed map has extra or missing entries" };
    if (split && !swap) {
        struct window_node *added = after.windows[op->window].leaf;
        struct window_node *anchor = after.windows[op->target].leaf;
        struct window_node *parent = added->parent;
        if (!parent || parent != anchor->parent || parent->split != split ||
            (child == CHILD_FIRST ? parent->left : parent->right) != added)
            return (struct layout_prop_failure) { .check = "warp committed on the wrong side or axis" };
    }
    if (projected) {
        struct layout_prop_failure failure = layout_prop_check_projection(&plan, before, &after, op->window);
        if (failure.check) return failure;
    }
    *before = after;
    if (coverage) {
        ++coverage->applied;
        coverage->projected += projected;
        coverage->declined += !insert && !remove && !projected;
        coverage->sibling_swaps += sibling_swap;
        coverage->empty_transfers += empty_transfer;
        if (projected || insert || remove) {
            unsigned *kinds = !insert && !remove && src != dst ? &coverage->cross : &coverage->local;
            *kinds |= 1U << op->kind;
        }
    }
    return (struct layout_prop_failure) {0};
}

// Do not recursively revisit shared nodes if a topology assertion failed.
static void layout_prop_collect(struct window_node *node, struct layout_prop_snapshot *found)
{
    if (!node || found->node_count == LAYOUT_PROP_NODES) return;
    for (unsigned i = 0; i < found->node_count; ++i) {
        if (found->nodes[i] == node) return;
    }
    found->nodes[found->node_count++] = node;
    layout_prop_collect(node->left, found);
    layout_prop_collect(node->right, found);
}

static struct layout_prop_failure layout_prop_run(uint32_t seed, const struct layout_prop_op *ops,
                                                  const bool *keep, struct layout_prop_coverage *coverage)
{
    struct layout_prop_fixture fixture = { .wm.purify_mode = PURIFY_DISABLED };
    table_init(&fixture.wm.window, 16, hash_wm, compare_wm);
    table_init(&fixture.wm.managed_window, 16, hash_wm, compare_wm);
    for (uint32_t wid = 1; wid <= LAYOUT_PROP_WINDOWS; ++wid) {
        fixture.windows[wid] = (struct window) { .id = wid, .layer = LAYER_NORMAL };
        table_add(&fixture.wm.window, &fixture.windows[wid].id, &fixture.windows[wid]);
    }
    // Animation capture consults the global inventory even when the commit
    // uses a fixture-owned manager; expose the same (read-only) window table.
    struct table saved_inventory = g_window_manager.window;
    g_window_manager.window = fixture.wm.window;
    struct layout_prop_failure failure = {0};
    for (unsigned space = 1; space <= 2; ++space) {
        struct view *view = &fixture.views[space];
        *view = (struct view) {
            .sid = space, .layout = VIEW_BSP, .split_type = SPLIT_AUTO,
            .flags = VIEW_ENABLE_GAP, .window_gap = (seed & 4) ? 4 : 0,
            .single_window_max_width = (seed & 16) ? 640 : 0,
            .split_ratio = (seed & 8) ? 0.45f : 0.55f, .auto_balance = (seed + space) % 4,
            .root = legacy_allocation_calloc(1, sizeof(*view->root)),
        };
        if (!view->root) {
            failure.check = "could not allocate root";
            goto done;
        }
        view_update(view);
    }
    struct layout_prop_snapshot snapshot;
    failure.check = layout_prop_snapshot(&fixture, &snapshot);
    for (unsigned i = 0; i < LAYOUT_PROP_STEPS && !failure.check; ++i) {
        if (!keep[i]) continue;
        uint64_t arena_used = g_temp_storage.used;
        failure = layout_prop_step(&fixture, &ops[i], &snapshot, coverage);
        g_temp_storage.used = arena_used; // Drop commits capture into event-loop scratch storage.
        if (failure.check) failure.step = i + 1;
    }

done:;
    struct layout_prop_snapshot found = {0};
    layout_prop_collect(fixture.views[1].root, &found);
    layout_prop_collect(fixture.views[2].root, &found);
    for (unsigned i = 0; i < found.node_count; ++i) legacy_allocation_free(found.nodes[i]);
    g_window_manager.window = saved_inventory;
    table_free(&fixture.wm.managed_window);
    table_free(&fixture.wm.window);
    return failure;
}

static void layout_prop_minimize(uint32_t seed, const struct layout_prop_op *ops, bool *keep,
                                struct layout_prop_failure failure)
{
    // Preserve the original failing operation and assertion. One deletion can
    // enable another, so repeat until no single operation can be removed.
    bool changed;
    do {
        changed = false;
        for (unsigned i = 0; i + 1 < failure.step; ++i) {
            if (!keep[i]) continue;
            keep[i] = false;
            struct layout_prop_failure trial = layout_prop_run(seed, ops, keep, NULL);
            if (trial.check && trial.step == failure.step && trial.window == failure.window &&
                strcmp(trial.check, failure.check) == 0) changed = true;
            else keep[i] = true;
        }
    } while (changed);
}

static bool layout_prop_parse_steps(const char *text, bool *keep)
{
    unsigned previous = 0;
    for (;;) {
        if (*text < '1' || *text > '9') return false;
        char *end;
        unsigned long step = strtoul(text, &end, 10);
        if (step <= previous || step > LAYOUT_PROP_STEPS) return false;
        keep[step - 1] = true;
        previous = (unsigned) step;
        if (!*end) return true;
        if (*end != ',') return false;
        text = end + 1;
    }
}

static void layout_prop_report(uint32_t seed, const struct layout_prop_op *ops, bool *keep,
                              struct layout_prop_failure failure)
{
    printf("layout properties: seed=%" PRIu32 " step=%u: %s (window=%" PRIu32 ")\n",
           seed, failure.step, failure.check, failure.window);
    if (!CGRectIsEmpty(failure.expected) || !CGRectIsEmpty(failure.actual)) {
        CGRect e = failure.expected, a = failure.actual;
        printf("  expected (%g, %g, %g, %g), got (%g, %g, %g, %g)\n",
               e.origin.x, e.origin.y, e.size.width, e.size.height,
               a.origin.x, a.origin.y, a.size.width, a.size.height);
    }
    if (!failure.step) return;
    for (unsigned i = failure.step; i < LAYOUT_PROP_STEPS; ++i) keep[i] = false;
    layout_prop_minimize(seed, ops, keep, failure);
    printf("  minimized replay: env YABAI_LAYOUT_SEED=%" PRIu32 " YABAI_LAYOUT_STEPS=", seed);
    const char *separator = "";
    for (unsigned i = 0; i < failure.step; ++i) {
        if (!keep[i]) continue;
        printf("%s%u", separator, i + 1);
        separator = ",";
    }
    puts(" ./tests/bin/ordinary/tests --filter layout_properties_");
    for (unsigned i = 0; i < failure.step; ++i) {
        if (!keep[i]) continue;
        const struct layout_prop_op *op = &ops[i];
        printf("  %3u: %s window=%" PRIu32, i + 1, layout_prop_kinds[op->kind].name, op->window);
        if (op->kind == LAYOUT_PROP_INSERT || op->kind == LAYOUT_PROP_TRANSFER) printf(" space=%" PRIu32, op->space);
        if (op->kind != LAYOUT_PROP_TRANSFER && op->kind != LAYOUT_PROP_REMOVE) printf(" target=%" PRIu32, op->target);
        putchar('\n');
    }
}

TEST_FUNC(layout_properties_randomized_bsp_sequences,
{
    const char *seed_text = getenv("YABAI_LAYOUT_SEED"), *steps_text = getenv("YABAI_LAYOUT_STEPS");
    static const uint32_t seeds[] = {
        0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 16, 17, 18, 19, 23, 87,
        UINT32_C(2654435761), UINT32_MAX,
    };
    bool keep[LAYOUT_PROP_STEPS] = {0};
    uint32_t replay_seed = 0;
    if (seed_text) {
        char *end;
        errno = 0;
        unsigned long parsed = strtoul(seed_text, &end, 10);
        if (*seed_text < '0' || *seed_text > '9' || *end || errno == ERANGE || parsed > UINT32_MAX) {
            puts("YABAI_LAYOUT_SEED must be an unsigned 32-bit decimal integer");
            return false;
        }
        replay_seed = (uint32_t) parsed;
    }
    if (steps_text && (!seed_text || !layout_prop_parse_steps(steps_text, keep))) {
        puts("YABAI_LAYOUT_STEPS requires YABAI_LAYOUT_SEED and increasing comma-separated steps (1–192)");
        return false;
    }
    if (!steps_text) {
        for (unsigned i = 0; i < LAYOUT_PROP_STEPS; ++i) keep[i] = true;
    }

    TEST_OVERRIDE(view_test_platform_ops, ((struct view_test_platform_ops) {
        .bsp_root_area = layout_prop_bounds, .space_is_visible = layout_prop_not_visible,
    }));
    TEST_OVERRIDE(test_space_platform.copy_space_display, layout_prop_no_display);
    TEST_OVERRIDE(test_space_platform.copy_display_uuid, layout_prop_no_display_uuid);
    TEST_OVERRIDE(g_space_manager.split_overflow, SPLIT_OVERFLOW_STACK); // Use only the mocked bounds source.
    TEST_OVERRIDE(g_space_manager.window_insertion_point, INSERT_FIRST);
    TEST_OVERRIDE(g_space_manager.window_placement, CHILD_SECOND);
    TEST_OVERRIDE(g_space_manager.window_zoom_persist, false);
    TEST_OVERRIDE(drop_overlay.active, false);
    TEST_OVERRIDE(g_mouse_state.feedback_node, NULL);
    TEST_OVERRIDE(window_manager_test_animate_observer, layout_prop_no_animation);
    TEST_OVERRIDE(space_manager_test_move_window_to_space, layout_prop_space_move);
    TEST_OVERRIDE(scripting_addition_transport, layout_prop_sa_transport);

    struct layout_prop_coverage coverage = {0};
    for (unsigned i = 0; i < (seed_text ? 1 : array_count(seeds)); ++i) {
        uint32_t seed = seed_text ? replay_seed : seeds[i];
        struct layout_prop_op ops[LAYOUT_PROP_STEPS];
        layout_prop_generate(seed, ops);
        struct layout_prop_failure failure = layout_prop_run(seed, ops, keep, &coverage);
        if (failure.check) {
            layout_prop_report(seed, ops, keep, failure);
            return false;
        }
    }
    if (!seed_text) {
        unsigned all = (1U << LAYOUT_PROP_KIND_COUNT) - 1;
        unsigned transfers = 1U << LAYOUT_PROP_TRANSFER;
        unsigned presence_changes = (1U << LAYOUT_PROP_INSERT) | (1U << LAYOUT_PROP_REMOVE);
        TEST_CHECK(coverage.local, all & ~transfers);
        TEST_CHECK(coverage.cross, all & ~presence_changes);
        TEST_CHECK(coverage.sibling_swaps > 0 && coverage.empty_transfers > 0 && coverage.declined > 0, true);
    }
    printf("layout properties: %u applied, %u projected, %u unsupported previews declined\n",
           coverage.applied, coverage.projected, coverage.declined);
})
