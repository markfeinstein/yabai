// Included by view.c. Project only on the event loop, into bounded scratch
// storage. No feedback handles, insertion markers or live child links escape.
struct drop_tree {
    struct window_node nodes[2 * DROP_PREVIEW_TILES + 2];
    int used;
};

static struct window_node *drop_copy_node(struct drop_tree *tree, struct window_node *node,
                                           struct window_node *parent)
{
    if (!node || node->zoom || tree->used >= 2 * DROP_PREVIEW_TILES) return NULL;
    struct window_node *copy = &tree->nodes[tree->used++];
    *copy = *node;
    copy->parent = parent;
    copy->insert_dir = 0; // window_node_update must never draw during simulation.
    copy->feedback_window = (struct feedback_window) {0};
    if (node->left || node->right) {
        copy->left = drop_copy_node(tree, node->left, copy);
        copy->right = drop_copy_node(tree, node->right, copy);
        if (!copy->left || !copy->right) return NULL;
    }
    return copy;
}

static CGRect drop_rect(struct window_node *node)
{
    return CGRectMake(node->area.x, node->area.y, node->area.w, node->area.h);
}

static void drop_reflow(struct view *copy)
{
    if (copy->auto_balance) window_node_balance(copy->root, copy->auto_balance);
    view_apply_single_window_width(copy);
    window_node_update(copy, copy->root);
}

static void drop_remove(struct view *copy, struct window_node *leaf)
{
    struct window_node *parent = leaf->parent;
    if (!parent) {
        leaf->window_count = 0;
        return;
    }
    struct window_node *peer = parent->left == leaf ? parent->right : parent->left;
    // As in view_remove_window_node, a promoted leaf inherits the parent's ratio.
    struct area area = parent->area;
    float ratio = parent->ratio;
    struct window_node *grandparent = parent->parent;
    *parent = *peer;
    parent->parent = grandparent;
    parent->area = area;
    if (parent->left) {
        parent->left->parent = parent->right->parent = parent;
    } else {
        parent->ratio = ratio;
    }
    drop_reflow(copy);
}

static void drop_changes(struct view *before, struct view *after, uint32_t dragged,
                         struct drop_projection *out)
{
    for (struct window_node *leaf = window_node_find_first_leaf(after->root); leaf;
         leaf = window_node_find_next_leaf(leaf)) {
        if (!leaf->window_count) continue;
        CGRect frame = drop_rect(leaf);
        if (window_node_contains_window(leaf, dragged)) {
            out->destination = frame;
            continue;
        }
        uint32_t id = leaf->window_list[0];
        struct window_node *original = view_find_window_node(before, id);
        if (original && !CGRectEqualToRect(drop_rect(original), frame) && out->count < DROP_PREVIEW_TILES) {
            out->affected[out->count++] = (struct drop_outline) { id, frame };
        }
    }
}

static bool drop_project(struct view *src, struct view *dst, struct window *drag, uint32_t target,
                         enum mouse_drop_action action, struct drop_projection *out)
{
    *out = (struct drop_projection) { .action = action };
    if (!src || !dst || !drag || !src->root || !dst->root ||
        src->layout != VIEW_BSP || dst->layout != VIEW_BSP) return false;
    struct window_node *a = view_find_window_node(src, drag->id);
    struct window_node *b = target ? view_find_window_node(dst, target) : NULL;
    if (!a || a->zoom || (target && (!b || a == b || b->zoom))) return false;
    if (!target && src == dst) return false;

    bool warp = action >= MOUSE_DROP_ACTION_WARP_TOP && action <= MOUSE_DROP_ACTION_WARP_LEFT;
    enum window_node_split split = action == MOUSE_DROP_ACTION_WARP_TOP ||
                                   action == MOUSE_DROP_ACTION_WARP_BOTTOM ? SPLIT_X : SPLIT_Y;
    if (warp && b && a->parent && a->parent == b->parent && a->window_count == 1 && a->parent->split == split)
        out->action = MOUSE_DROP_ACTION_SWAP;
    if (out->action == MOUSE_DROP_ACTION_SWAP && b) {
        out->destination = drop_rect(b);
        out->affected[out->count++] = (struct drop_outline) { target, drop_rect(a) };
        return true;
    }
    if (a->window_count != 1 || (target && action == MOUSE_DROP_ACTION_NONE)) return false;
    if (!target && (dst->root->window_count || dst->root->left)) {
        b = dst->insertion_point ? view_find_window_node(dst, dst->insertion_point) : view_default_insertion_leaf(dst);
        if (!b || !b->window_count) return false;
        target = b->window_list[0];
    }
    bool stack = action == MOUSE_DROP_ACTION_STACK || (b && b->insert_dir == STACK);
    if (stack && (!b || b->window_count >= NODE_MAX_WINDOW_COUNT)) return false;

    static struct drop_tree tree;
    tree.used = 0;
    struct view source = *src, destination = *dst;
    source.root = drop_copy_node(&tree, src->root, NULL);
    if (!source.root) return false;
    struct view *result = &source;
    if (src != dst) {
        destination.root = drop_copy_node(&tree, dst->root, NULL);
        if (!destination.root) return false;
        result = &destination;
    }
    struct window_node *remove = view_find_window_node(&source, drag->id);
    if (!remove) return false;
    // Removal refreshes the full view even without balancing. A previous
    // stack or swap may have left a multi-window tree in the centered frame.
    struct area source_bounds = src->root->area;
    if (remove->parent && view_single_window_width_enabled(src)) {
        source_bounds = view_bsp_root_area(src);
        if (!view_bsp_fit_has_area(source_bounds)) return false;
        source.root->area = source_bounds;
    }
    drop_remove(&source, remove);
    struct window_node *leaf = target ? view_find_window_node(result, target) : result->root;
    if (!leaf) return false;
    // Inserting into a centered single tile (including --insert stack)
    // restores the full root. A direct center-stack uses view_stack_window_node
    // instead, without the insertion path's single-window reconciliation.
    if (target && action != MOUSE_DROP_ACTION_STACK && view_single_window_width_is_active(result)) {
        if (src == dst) result->root->area = source_bounds;
        else {
            struct area full = view_bsp_root_area(dst);
            if (!view_bsp_fit_has_area(full)) return false;
            result->root->area = full;
        }
    }
    if (!target || stack) {
        leaf->window_list[leaf->window_count++] = drag->id;
        if (stack) out->action = MOUSE_DROP_ACTION_STACK;
    } else {
        if (warp) {
            leaf->split = split;
            leaf->child = action == MOUSE_DROP_ACTION_WARP_TOP || action == MOUSE_DROP_ACTION_WARP_LEFT
                          ? CHILD_FIRST : CHILD_SECOND;
        }
        struct window_node *children = &tree.nodes[tree.used];
        memset(children, 0, 2 * sizeof(*children));
        if (!window_node_split_prepared(result, leaf, drag, children, children + 1)) return false;
        // A swap can leave an entire stack inside a capped singleton's frame.
        // The balanced insertion path runs view_update after choosing the split,
        // restoring full bounds even though the stack was not a singleton.
        if (result->auto_balance && view_single_window_width_enabled(result) &&
            leaf == result->root && b && b->window_count > 1) {
            struct area full = view_bsp_root_area(dst);
            if (!view_bsp_fit_has_area(full)) return false;
            result->root->area = full;
        }
    }
    drop_reflow(result);
    if (src != dst) drop_changes(src, &source, drag->id, out);
    drop_changes(dst, result, drag->id, out);
    return !CGRectIsEmpty(out->destination);
}
