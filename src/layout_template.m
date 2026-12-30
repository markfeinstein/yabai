/* Templates persist shape and exact selectors only. Never deserialize history
 * structs, window IDs, ownership, or pointers from disk. */
#define TEMPLATE_MAX_BYTES (256 * 1024)

static NSDictionary *template_slot(struct window *window, bool titles)
{
    if (!window) return nil;
    if (*window->mark) return @{@"mark": @(window->mark)};
    NSString *bundle = [NSRunningApplication runningApplicationWithProcessIdentifier:window->application->pid].bundleIdentifier;
    if (!bundle.length) return nil;
    NSMutableDictionary *slot = [NSMutableDictionary dictionaryWithObject:bundle forKey:@"bundle"];
    if (window->identifier && CFStringGetLength(window->identifier)) slot[@"identifier"] = (NSString *)window->identifier;
    if (titles && window->title && CFStringGetLength(window->title)) slot[@"title"] = (NSString *)window->title;
    return slot;
}

static NSDictionary *template_encode_node(const struct window_node *node, bool titles)
{
    if (node->left) {
        NSDictionary *left = template_encode_node(node->left, titles);
        NSDictionary *right = template_encode_node(node->right, titles);
        if (!left || !right) return nil;
        return @{@"split": @(node->split), @"ratio": @(node->ratio), @"left": left, @"right": right};
    }
    NSMutableArray *slots = [NSMutableArray array], *order = [NSMutableArray array];
    for (int i = 0; i < node->window_count; ++i) {
        NSDictionary *slot = template_slot(window_manager_find_window(&g_window_manager, node->window_list[i]), titles);
        if (!slot) return nil;
        [slots addObject:slot];
        for (int j = 0; j < node->window_count; ++j)
            if (node->window_list[j] == node->window_order[i]) [order addObject:@(j)];
    }
    return @{@"slots": slots, @"order": order};
}

static bool template_number(id value)
{
    return [value isKindOfClass:[NSNumber class]] && CFGetTypeID((CFTypeRef)value) != CFBooleanGetTypeID();
}

static bool template_selector_valid(NSDictionary *slot, bool titles)
{
    if (![slot isKindOfClass:[NSDictionary class]]) return false;
    for (NSString *key in slot) {
        if (![slot[key] isKindOfClass:[NSString class]] || ![slot[key] length]) return false;
    }
    if (slot[@"mark"]) {
        NSString *mark = slot[@"mark"];
        return slot.count == 1 && window_mark_valid(mark.UTF8String) && strlen(mark.UTF8String) == mark.length;
    }
    return slot[@"bundle"] && slot.count == 1U + !!slot[@"identifier"] + (titles && slot[@"title"]);
}

/* Validate the entire document before matching, even if the Space has fewer
 * windows. Until assignment, window_order holds indices into the slot list. */
static bool template_decode_node(NSDictionary *object, bool titles, NSMutableArray *selectors,
                                 struct layout_history_image *image)
{
    if (![object isKindOfClass:[NSDictionary class]] || image->node_count >= LAYOUT_HISTORY_NODE_LIMIT) return false;
    struct layout_history_node *node = &image->nodes[image->node_count++];
    node->first_window = image->window_count;
    if (object[@"split"]) {
        NSNumber *split = object[@"split"], *ratio = object[@"ratio"];
        if (image->layout != VIEW_BSP || object.count != 4 || !template_number(split) || !template_number(ratio) ||
            (split.doubleValue != SPLIT_X && split.doubleValue != SPLIT_Y) ||
            !(ratio.floatValue >= 0.1f && ratio.floatValue <= 0.9f)) return false;
        node->split = (enum window_node_split)split.intValue;
        node->ratio = ratio.floatValue;
        node->left = image->node_count + 1;
        if (!template_decode_node(object[@"left"], titles, selectors, image)) return false;
        node->right = image->node_count + 1;
        return template_decode_node(object[@"right"], titles, selectors, image);
    }
    NSArray *slots = object[@"slots"], *order = object[@"order"];
    if (object.count != 2 || ![slots isKindOfClass:[NSArray class]] || ![order isKindOfClass:[NSArray class]] ||
        !slots.count || slots.count > NODE_MAX_WINDOW_COUNT || slots.count != order.count ||
        image->window_count + slots.count > LAYOUT_HISTORY_WINDOW_LIMIT) return false;
    node->window_count = (uint16_t)slots.count;
    bool seen[NODE_MAX_WINDOW_COUNT] = {0};
    for (NSUInteger i = 0; i < slots.count; ++i) {
        NSDictionary *slot = slots[i];
        if (!template_selector_valid(slot, titles)) return false;
        [selectors addObject:slot];
        NSNumber *position = order[i];
        if (!template_number(position) || position.doubleValue != position.intValue ||
            position.intValue < 0 || position.intValue >= (int)slots.count || seen[position.intValue]) return false;
        seen[position.intValue] = true;
        image->window_order[image->window_count++] = node->first_window + position.unsignedIntValue;
    }
    return true;
}

enum template_result { TEMPLATE_READY, TEMPLATE_MISSING, TEMPLATE_AMBIGUOUS, TEMPLATE_EXTRA, TEMPLATE_CAPACITY };

struct template_matches
{
    NSMutableArray *slots, *missing, *ambiguous, *extra;
    enum template_result result;
};

/* Compare logical positions, not possibly stale AX frames or zoomed bounds. */
static void template_bsp_centers(const struct layout_history_image *image, unsigned index, CGRect bounds, CGPoint *centers)
{
    const struct layout_history_node *node = &image->nodes[index];
    if (node->left) {
        CGRect left, right;
        bool columns = node->split == SPLIT_Y;
        CGFloat axis = columns ? bounds.size.width : bounds.size.height;
        CGRectDivide(bounds, &left, &right, axis * node->ratio, columns ? CGRectMinXEdge : CGRectMinYEdge);
        template_bsp_centers(image, node->left - 1, left, centers);
        template_bsp_centers(image, node->right - 1, right, centers);
    } else {
        for (unsigned i = 0; i < node->window_count; ++i)
            centers[node->first_window + i] = CGPointMake(CGRectGetMidX(bounds), CGRectGetMidY(bounds));
    }
}

static void template_centers(const struct view *view, const struct layout_history_image *image, CGPoint *centers)
{
    if (!view_layout_has_window_areas(image->layout)) {
        template_bsp_centers(image, 0, CGRectMake(0, 0, 1, 1), centers);
        return;
    }
    /* Reuse per-window geometry on a detached root. The saved template does
     * not own track weights, track limits or accordion padding. */
    struct window_node root = {.area = view->root->area, .window_count = image->window_count};
    struct view projection = *view;
    projection.root = &root;
    root.area.x = root.area.y = 0;
    if (!(root.area.w > 0 && isfinite(root.area.w))) root.area.w = 1;
    if (!(root.area.h > 0 && isfinite(root.area.h))) root.area.h = 1;
    if (view_layout_is_tracks(image->layout)) view_update_tracks(&projection);
    else view_update_accordion(&projection);
    for (unsigned i = 0; i < image->window_count; ++i) {
        struct area area = root.window_area[i];
        centers[i] = CGPointMake((area.x + 0.5 * area.w) / root.area.w, (area.y + 0.5 * area.h) / root.area.h);
    }
}

/* kept[i] is the number of assigned slots before i. A split only survives
 * when both child ranges are nonempty. Rebuild in history's preorder. */
static void template_prune_node(const struct layout_history_image *source, unsigned index, unsigned end,
                                const uint16_t *kept, struct layout_history_image *target)
{
    const struct layout_history_node *node = &source->nodes[index];
    unsigned first = node->first_window;
    unsigned middle = node->left ? source->nodes[node->right - 1].first_window : end;
    if (node->left && kept[first] == kept[middle]) {
        template_prune_node(source, node->right - 1, end, kept, target);
        return;
    }
    if (node->left && kept[middle] == kept[end]) {
        template_prune_node(source, node->left - 1, middle, kept, target);
        return;
    }
    struct layout_history_node *out = &target->nodes[target->node_count++];
    *out = *node;
    out->first_window = kept[first];
    if (node->left) {
        out->left = target->node_count + 1;
        template_prune_node(source, node->left - 1, middle, kept, target);
        out->right = target->node_count + 1;
        template_prune_node(source, node->right - 1, end, kept, target);
    } else {
        out->window_count = kept[end] - kept[first];
    }
}

static bool template_partial(struct layout_history_image *target, NSArray *extra)
{
    struct layout_history_image compact = *target;
    compact.node_count = compact.window_count = 0;
    uint16_t kept[LAYOUT_HISTORY_WINDOW_LIMIT + 1] = {0};
    unsigned order = 0;
    for (unsigned i = 0; i < target->window_count; ++i) {
        if (target->window_list[i]) compact.window_list[compact.window_count++] = target->window_list[i];
        if (target->window_order[i]) compact.window_order[order++] = target->window_order[i];
        kept[i + 1] = compact.window_count;
    }
    if (!compact.window_count || compact.window_count + extra.count > LAYOUT_HISTORY_WINDOW_LIMIT) return false;
    template_prune_node(target, 0, target->window_count, kept, &compact);
    struct layout_history_node *last = &compact.nodes[compact.node_count - 1];
    if (last->window_count + extra.count > NODE_MAX_WINDOW_COUNT) return false;
    for (NSNumber *wid in extra) {
        compact.window_list[compact.window_count++] = wid.unsignedIntValue;
        compact.window_order[order++] = wid.unsignedIntValue;
        ++last->window_count;
    }
    *target = compact;
    return true;
}

static void template_assign(NSArray *selectors, struct template_options options, const struct view *view,
                            const struct layout_history_image *current, struct layout_history_image *target,
                            struct template_matches *matches)
{
    NSMutableArray *identities = [NSMutableArray array];
    NSCountedSet *counts = nil;
    CGPoint from[LAYOUT_HISTORY_WINDOW_LIMIT], to[LAYOUT_HISTORY_WINDOW_LIMIT];
    const uint32_t *ids = options.match == TEMPLATE_MATCH_RECENT ? current->window_order : current->window_list;
    if (options.match == TEMPLATE_MATCH_STRICT) {
        counts = [[[NSCountedSet alloc] initWithArray:selectors] autorelease];
        for (unsigned i = 0; i < current->window_count; ++i) {
            struct window *window = window_manager_find_window(&g_window_manager, ids[i]);
            [identities addObject:template_slot(window, options.titles) ?: @{}];
        }
    } else if (options.match == TEMPLATE_MATCH_NEAREST) {
        template_centers(view, current, from);
        template_centers(view, target, to);
    }
    bool used[LAYOUT_HISTORY_WINDOW_LIMIT] = {0};
    for (unsigned i = 0; i < target->window_count; ++i) {
        NSDictionary *selector = selectors[i];
        NSMutableArray *candidates = [NSMutableArray array];
        unsigned chosen = 0;
        double best = INFINITY;
        for (unsigned j = 0; j < current->window_count; ++j) {
            if (used[j]) continue;
            double score = 0;
            if (options.match == TEMPLATE_MATCH_STRICT) {
                if (![identities[j] isEqual:selector]) continue;
            } else if (options.match == TEMPLATE_MATCH_RECENT) {
                score = ids[j] == g_window_manager.focused_window_id ? 0 : ids[j] == g_window_manager.last_window_id ? 1 : 2;
            } else {
                double dx = from[j].x - to[i].x, dy = from[j].y - to[i].y;
                score = dx * dx + dy * dy;
            }
            [candidates addObject:@(ids[j])];
            if (candidates.count == 1 || score < best) { best = score; chosen = j; }
        }
        NSString *status;
        if (!candidates.count) {
            status = @"missing";
            [matches->missing addObject:@(i + 1)];
        } else if (options.match == TEMPLATE_MATCH_STRICT && (candidates.count > 1 || [counts countForObject:selector] > 1)) {
            status = @"ambiguous";
            [matches->ambiguous addObject:@(i + 1)];
        } else {
            status = @"matched";
            used[chosen] = true;
            target->window_list[i] = ids[chosen];
        }
        [matches->slots addObject:@{@"slot": @(i + 1), @"status": status, @"candidates": candidates,
            @"selector": selector[@"mark"] ? @"mark" : @"bundle", @"identifier": @((bool)selector[@"identifier"]),
            @"title": @((bool)selector[@"title"]), @"window": target->window_list[i] ? @(target->window_list[i]) : [NSNull null]}];
    }
    for (unsigned i = 0; i < current->window_count; ++i)
        if (!used[i]) [matches->extra addObject:@(ids[i])];
    for (unsigned i = 0; i < target->window_count; ++i)
        target->window_order[i] = target->window_list[target->window_order[i]];
    if (matches->ambiguous.count) matches->result = TEMPLATE_AMBIGUOUS;
    else if (matches->missing.count == target->window_count) matches->result = TEMPLATE_MISSING;
    else if (!matches->missing.count && !matches->extra.count) matches->result = TEMPLATE_READY;
    else if (options.partial) matches->result = template_partial(target, matches->extra) ? TEMPLATE_READY : TEMPLATE_CAPACITY;
    else matches->result = matches->missing.count ? TEMPLATE_MISSING : TEMPLATE_EXTRA;
}

static void template_preview(FILE *rsp, struct template_matches matches, const struct layout_history_image *target,
                             struct template_options options)
{
    NSString *modes[] = {@"strict", @"recent", @"nearest"};
    id reasons[] = {[NSNull null], @"missing", @"ambiguous", @"extra", @"capacity"};
    bool applicable = matches.result == TEMPLATE_READY;
    NSMutableArray *windows = [NSMutableArray array];
    for (unsigned i = 0; i < target->window_count; ++i)
        if (target->window_list[i]) [windows addObject:@(target->window_list[i])];
    NSDictionary *report = @{@"layout": @(view_type_str[target->layout]), @"match": modes[options.match], @"partial": @(options.partial),
        @"applicable": @(applicable), @"reason": reasons[matches.result], @"windows": windows,
        @"slots": matches.slots, @"missing": matches.missing,
        @"ambiguous": matches.ambiguous, @"extra": matches.extra};
    NSData *data = [NSJSONSerialization dataWithJSONObject:report options:0 error:NULL];
    fwrite(data.bytes, 1, data.length, rsp);
    fputc('\n', rsp);
}

static bool template_write(NSString *directory, NSString *path, NSDictionary *object)
{
    NSData *data = [NSJSONSerialization dataWithJSONObject:object options:0 error:NULL];
    if (!data.length || data.length > TEMPLATE_MAX_BYTES ||
        ![[NSFileManager defaultManager] createDirectoryAtPath:directory withIntermediateDirectories:YES
            attributes:@{NSFilePosixPermissions: @0700} error:NULL]) return false;
    char tmp[PATH_MAX];
    if (![[directory stringByAppendingPathComponent:@".template.XXXXXX"] getFileSystemRepresentation:tmp maxLength:sizeof(tmp)]) return false;
    int fd = mkstemp(tmp);
    if (fd < 0) return false;
    bool ok = write(fd, data.bytes, data.length) == (ssize_t)data.length;
    if (close(fd) || !ok || rename(tmp, path.fileSystemRepresentation)) {
        unlink(tmp);
        return false;
    }
    return true;
}

static NSDictionary *template_read(NSString *path)
{
    int fd = open(path.fileSystemRepresentation, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return nil;
    struct stat st;
    NSMutableData *data = nil;
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 0 && st.st_size <= TEMPLATE_MAX_BYTES) {
        data = [NSMutableData dataWithLength:(NSUInteger)st.st_size];
        if (read(fd, data.mutableBytes, data.length) != st.st_size) data = nil;
    }
    close(fd);
    id value = data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:NULL] : nil;
    return [value isKindOfClass:[NSDictionary class]] ? value : nil;
}

static void layout_template_command(FILE *rsp, uint64_t sid, const char *name, struct template_options options)
{
    NSString *directory = [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Application Support/yabai/templates"];
#ifdef TESTS
    if (!layout_template_directory) { daemon_fail(rsp, "no test directory.\n"); return; }
    directory = layout_template_directory;
#endif
    NSString *path = [directory stringByAppendingPathComponent:[@(name) stringByAppendingString:@".json"]];
    struct view *view = space_manager_lookup_view(&g_space_manager, sid);
    struct layout_history_image current = {0};
    if (!layout_history_capture(&g_window_manager, view, &current) || current.scaffold_fingerprint ||
        (!options.preview && !current.window_count)) {
        daemon_fail(rsp, "template requires a nonempty tiled Space without a scaffold.\n");
        return;
    }
    NSDictionary *document;
    if (options.save) {
        NSDictionary *root = template_encode_node(view->root, options.titles);
        if (!root) { daemon_fail(rsp, "missing bundle identity; mark the window first.\n"); return; }
        document = @{@"version": @1, @"layout": @(view_type_str[view->layout]), @"titles": @(options.titles), @"root": root};
    } else {
        document = template_read(path);
        if (!template_number(document[@"version"]) || ![document[@"version"] isEqual:@1] ||
            ![document[@"layout"] isEqual:@(view_type_str[view->layout])] ||
            ![document[@"titles"] isKindOfClass:[NSNumber class]] ||
            (![document[@"titles"] isEqual:@YES] && ![document[@"titles"] isEqual:@NO])) {
            daemon_fail(rsp, "missing, invalid or incompatible template.\n");
            return;
        }
        options.titles = [document[@"titles"] boolValue];
    }
    NSMutableArray *selectors = [NSMutableArray array];
    struct layout_history_image target = {.sid=sid, .layout=current.layout,
        .explicit_layout=current.explicit_layout, .layout_ownership=current.layout_ownership};
    memcpy(target.uuid, current.uuid, sizeof(target.uuid));
    memcpy(target.inventory, current.inventory, sizeof(target.inventory));
    if (!template_decode_node(document[@"root"], options.titles, selectors, &target)) {
        daemon_fail(rsp, "invalid template; no changes made.\n");
        return;
    }
    struct template_matches matches = {.slots = [NSMutableArray array], .missing = [NSMutableArray array],
        .ambiguous = [NSMutableArray array], .extra = [NSMutableArray array]};
    template_assign(selectors, options, view, &current, &target, &matches);
    if (options.preview) {
        template_preview(rsp, matches, &target, options);
    } else if (matches.result == TEMPLATE_CAPACITY) {
        daemon_fail(rsp, "extra windows exceed the final leaf's capacity; no changes made.\n");
    } else if (matches.result != TEMPLATE_READY) {
        daemon_fail(rsp, "unmatched/ambiguous slots or extra windows; no changes made.\n");
    } else if (options.save) {
        if (!template_write(directory, path, document)) daemon_fail(rsp, "could not save layout template.\n");
    } else {
        if (layout_history_same_state(&current, &target, true)) {
            if (layout_history_verify_live(view, &current) != LAYOUT_HISTORY_OK)
                daemon_fail(rsp, "layout template preflight failed.\n");
            else if (options.guarded) fputs("{\"changed\":false}\n", rsp);
            return;
        }
        struct layout_history_entry *entry = legacy_allocation_calloc(1, sizeof(*entry));
        if (!entry) { daemon_fail(rsp, "could not reserve history.\n"); return; }
        entry->restore_template_order = true;
        entry->before = current;
        entry->after = target;
        if (layout_history_apply(view, &current, &target, target.window_order) != LAYOUT_HISTORY_OK) {
            legacy_allocation_free(entry);
            daemon_fail(rsp, "layout template preflight failed.\n");
            return;
        }
        layout_history_append(entry);
        if (options.guarded) fputs("{\"changed\":true}\n", rsp);
        menu_bar_manager_mark_dirty(MENU_BAR_DIRTY_SPACE | MENU_BAR_DIRTY_WINDOW);
    }
}
