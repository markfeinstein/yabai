static NSString *message_test_smart_template_command(struct template_options options)
{
    FILE *response = tmpfile();
    if (!response) return nil;
    layout_template_command(response, message_test_layout_history_active(), "desk", options);
    long length = ftell(response);
    if (length < 0) { fclose(response); return nil; }
    rewind(response);
    NSMutableData *data = [NSMutableData dataWithLength:(NSUInteger)length];
    bool ok = fread(data.mutableBytes, 1, data.length, response) == data.length;
    fclose(response);
    return ok ? [[[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding] autorelease] : nil;
}

static NSDictionary *message_test_smart_template_preview(bool partial)
{
    NSString *response = message_test_smart_template_command((struct template_options) {
        .match = TEMPLATE_MATCH_SMART, .preview = true, .partial = partial,
    });
    NSData *data = [response dataUsingEncoding:NSUTF8StringEncoding];
    return data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:NULL] : nil;
}

static NSString *message_test_smart_bundle(const struct window *window)
{
    return window->id == 12302 ? @"com.example.browser" : @"com.example.editor";
}

static NSString *message_test_smart_same_bundle(const struct window *window)
{
    return @"com.example.editor";
}

static void message_test_smart_template_cleanup(char (*directory)[sizeof("/tmp/yabai-smart-template.XXXXXX")])
{
    NSString *path = [@(*directory) stringByAppendingPathComponent:@"desk.json"];
    [[NSFileManager defaultManager] removeItemAtPath:path error:NULL];
    rmdir(*directory);
}

#define MESSAGE_TEST_SMART_TEMPLATE_FIXTURE \
    TEST_OVERRIDE(test_space_platform.copy_space_display, message_test_layout_parent); \
    struct message_test_layout fixture __attribute__((cleanup(message_test_layout_destroy))) = {0}; \
    bool initialized = message_test_layout_init(&fixture); \
    TEST_CHECK(initialized, true); \
    if (!initialized) return false; \
    TEST_OVERRIDE(message_space_active, message_test_layout_history_active); \
    TEST_OVERRIDE(template_window_bundle_id, message_test_smart_bundle); \
    TEST_OVERRIDE(layout_history_live_space, message_test_layout_live_space); \
    TEST_OVERRIDE(layout_history_live_window, message_test_layout_live_window); \
    TEST_OVERRIDE(window_manager_test_animate_observer, message_test_layout_animate); \
    TEST_OVERRIDE(window_test_space_for_id, message_test_layout_window_space); \
    TEST_OVERRIDE(g_window_manager.focused_window_id, 0); \
    TEST_OVERRIDE(g_window_manager.last_window_id, 0); \
    char directory[] __attribute__((cleanup(message_test_smart_template_cleanup))) = "/tmp/yabai-smart-template.XXXXXX"; \
    if (!mkdtemp(directory)) return false; \
    TEST_OVERRIDE(layout_template_directory, @(directory));

static bool message_test_smart_template_write(NSDictionary *root, bool titles)
{
    NSString *path = [layout_template_directory stringByAppendingPathComponent:@"desk.json"];
    return template_write(layout_template_directory, path, @{@"version": @1, @"layout": @"bsp", @"titles": @(titles), @"root": root});
}

static NSDictionary *message_test_smart_template_leaf(NSArray *slots, NSArray *order)
{
    return @{@"slots": slots, @"order": order};
}

static NSDictionary *message_test_smart_template_split(double ratio, NSDictionary *left, NSDictionary *right)
{
    return @{@"split": @(SPLIT_Y), @"ratio": @(ratio), @"left": left, @"right": right};
}

TEST_FUNC(message_workspace_template_smart_requires_marks,
{
    MESSAGE_TEST_SMART_TEMPLATE_FIXTURE;
    strcpy(fixture.windows[0].mark, "editor");
    strcpy(fixture.windows[1].mark, "shell");
    strcpy(fixture.windows[2].mark, "web");
    TEST_CHECK([message_test_smart_template_command((struct template_options) {.save = true}) isEqual:@""], true);
    strcpy(fixture.windows[0].mark, "different");
    NSString *response = message_test_smart_template_command((struct template_options) {
        .match = TEMPLATE_MATCH_SMART, .partial = true, .guarded = true,
    });
    TEST_CHECK([response containsString:@"no changes made"], true);
    TEST_CHECK(fixture.flushes, 0U);
    TEST_CHECK(layout_history_find_journal(fixture.view.sid), NULL);
    NSDictionary *report = message_test_smart_template_preview(true);
    TEST_CHECK([report[@"missing"] isEqual:@[@1]], true);
    TEST_CHECK([report[@"reason"] isEqual:@"missing"], true);
    TEST_CHECK([report[@"applicable"] isEqual:@NO], true);
    TEST_CHECK([report[@"windows"] isEqual:(@[@12301, @12302])], true);
    strcpy(fixture.windows[0].mark, "shell");
    report = message_test_smart_template_preview(true);
    TEST_CHECK([report[@"ambiguous"] isEqual:@[@2]], true);
    TEST_CHECK([report[@"slots"][1][@"candidates"] isEqual:(@[@12300, @12301])], true);
    TEST_CHECK([report[@"slots"][1][@"can_be_missing"] isEqual:@NO], true);
});

TEST_FUNC(template_smart_scrolling_uses_unparked_positions,
{
    struct window_node root = {.area = {.w = 1000, .h = 800}};
    struct view view = {.root = &root, .layout = VIEW_SCROLLING};
    struct layout_history_image image = {.layout = VIEW_SCROLLING, .window_count = 4};
    CGPoint centers[4];
    template_centers(&view, &image, centers);
    TEST_CHECK(centers[1].x < centers[2].x, true);
    TEST_CHECK(centers[2].x < centers[3].x, true);
    view.tracks.limit = 3;
    template_centers(&view, &image, centers);
    TEST_CHECK(centers[2].x == centers[3].x, true);
})

TEST_FUNC(message_workspace_template_smart_global_proximity_and_stack_recency,
{
    MESSAGE_TEST_SMART_TEMPLATE_FIXTURE;
    template_window_bundle_id = message_test_smart_same_bundle;
    fixture.view.root->ratio = 0.25f;
    NSDictionary *editor = @{@"bundle": @"com.example.editor"};
    NSDictionary *left = message_test_smart_template_leaf(@[editor, editor], @[@0, @1]);
    NSDictionary *right = message_test_smart_template_leaf(@[editor], @[@0]);
    TEST_CHECK(message_test_smart_template_write(message_test_smart_template_split(0.8, left, right), false), true);

    /* The first two slots both slightly prefer the right window by distance,
     * but leaving it for the third slot is cheaper overall. Stack ranks settle
     * the assignment of the two windows with the same left-hand center. */
    char nearest[] = "--preview-template\0desk\0--match\0nearest\0";
    char preview[] = "--preview-template\0desk\0--match\0smart\0";
    char apply[] = "--apply-template\0desk\0--match\0smart\0--if-sid\0" "987654\0";
    TEST_CHECK([message_test_template_preview(nearest)[@"windows"] isEqual:(@[@12302, @12300, @12301])], true);
    NSDictionary *report = message_test_template_preview(preview);
    TEST_CHECK([report[@"match"] isEqual:@"smart"], true);
    TEST_CHECK([report[@"applicable"] isEqual:@YES], true);
    TEST_CHECK([report[@"windows"] isEqual:(@[@12301, @12300, @12302])], true);
    TEST_CHECK([report[@"slots"][0][@"candidates"] isEqual:@[@12301]], true);
    TEST_CHECK(fixture.updates, 1U);
    TEST_CHECK(layout_history_find_journal(fixture.view.sid), NULL);

    layout_history_live_space = message_test_layout_unavailable;
    TEST_CHECK(message_test_layout_history_response(apply, "preflight failed"), true);
    TEST_CHECK(layout_history_find_journal(fixture.view.sid), NULL);
    layout_history_live_space = message_test_layout_live_space;
    TEST_CHECK([message_test_template_preview(apply)[@"changed"] isEqual:@YES], true);
    TEST_CHECK([message_test_template_preview(apply)[@"changed"] isEqual:@NO], true);
    TEST_CHECK(fixture.view.root->left->window_list[0], 12301U);
    TEST_CHECK(fixture.view.root->left->window_order[0], 12301U);
    char undo[] = "--undo\0";
    TEST_CHECK(message_test_layout_history_response(undo, NULL), true);
    TEST_CHECK(fixture.view.root->left->window_list[0], 12300U);
});

TEST_FUNC(message_workspace_template_smart_bundle_identifier_and_titles,
{
    MESSAGE_TEST_SMART_TEMPLATE_FIXTURE;
    fixture.windows[0].title = CFSTR("Desk [1]");
    fixture.windows[1].title = CFSTR("Project 42");
    fixture.windows[2].title = CFSTR("Desk [1]");
    fixture.windows[1].identifier = fixture.windows[2].identifier = CFSTR("stable-editor");
    NSDictionary *literal = @{@"bundle": @"com.example.editor", @"title": @"Desk [1]"};
    NSDictionary *pattern = @{@"bundle": @"com.example.editor", @"title_pattern": @"^Project [0-9]+$"};
    NSDictionary *browser = message_test_smart_template_leaf(@[@{@"bundle": @"com.example.browser"}], @[@0]);
    NSDictionary *left = message_test_smart_template_leaf(@[pattern, literal], @[@1, @0]);
    TEST_CHECK(message_test_smart_template_write(message_test_smart_template_split(0.31, left, browser), true), true);
    NSDictionary *report = message_test_smart_template_preview(false);
    /* Both title matches override the opposite stack-rank preference. */
    TEST_CHECK([report[@"windows"] isEqual:(@[@12301, @12300, @12302])], true);
    TEST_CHECK([report[@"slots"][0][@"title"] isEqual:@YES], true);
    TEST_CHECK([report[@"slots"][1][@"candidates"] isEqual:@[@12300]], true);

    NSDictionary *identified = @{@"bundle": @"com.example.editor", @"identifier": @"stable-editor", @"title": @"Desk [1]"};
    left = message_test_smart_template_leaf(@[identified, pattern], @[@1, @0]);
    TEST_CHECK(message_test_smart_template_write(message_test_smart_template_split(0.31, left, browser), true), true);
    report = message_test_smart_template_preview(false);
    /* The AX match wins over two title matches; the wrong bundle never qualifies. */
    TEST_CHECK([report[@"windows"] isEqual:(@[@12301, @12300, @12302])], true);
    TEST_CHECK([report[@"slots"][0][@"identifier"] isEqual:@YES], true);
    TEST_CHECK([report[@"slots"][0][@"candidates"] isEqual:@[@12301]], true);
    NSString *json = message_test_smart_template_command((struct template_options) {.match = TEMPLATE_MATCH_SMART, .preview = true});
    for (NSString *secret in @[@"com.example.editor", @"stable-editor", @"Desk [1]", @"Project"]) {
        TEST_CHECK([json containsString:secret], false);
    }
});

TEST_FUNC(message_workspace_template_smart_equal_optima_and_focus_recency,
{
    MESSAGE_TEST_SMART_TEMPLATE_FIXTURE;
    template_window_bundle_id = message_test_smart_same_bundle;
    fixture.view.root->split = SPLIT_X;
    fixture.view.root->ratio = 0.5f;
    strcpy(fixture.windows[0].mark, "keep");
    NSDictionary *editor = @{@"bundle": @"com.example.editor"};
    NSDictionary *left = message_test_smart_template_leaf(@[@{@"mark": @"keep"}, editor], @[@1, @0]);
    NSDictionary *right = message_test_smart_template_leaf(@[editor], @[@0]);
    TEST_CHECK(message_test_smart_template_write(message_test_smart_template_split(0.5, left, right), false), true);
    NSDictionary *report = message_test_smart_template_preview(true);
    TEST_CHECK([report[@"reason"] isEqual:@"ambiguous"], true);
    TEST_CHECK([report[@"applicable"] isEqual:@NO], true);
    TEST_CHECK([report[@"windows"] isEqual:@[@12300]], true);
    TEST_CHECK([report[@"ambiguous"] isEqual:(@[@2, @3])], true);
    TEST_CHECK([report[@"extra"] isEqual:(@[@12301, @12302])], true);
    TEST_CHECK([report[@"slots"][1][@"candidates"] isEqual:(@[@12301, @12302])], true);
    TEST_CHECK([report[@"slots"][1][@"window"] isEqual:[NSNull null]], true);
    TEST_CHECK([report[@"slots"][1][@"can_be_missing"] isEqual:@NO], true);
    NSString *response = message_test_smart_template_command((struct template_options) {
        .match = TEMPLATE_MATCH_SMART, .partial = true,
    });
    TEST_CHECK([response containsString:@"no changes made"], true);
    TEST_CHECK(fixture.flushes, 0U);
    TEST_CHECK(layout_history_find_journal(fixture.view.sid), NULL);

    /* The slots can tie over which one is left missing, not just over IDs. */
    template_window_bundle_id = message_test_smart_bundle;
    report = message_test_smart_template_preview(true);
    TEST_CHECK([report[@"ambiguous"] isEqual:(@[@2, @3])], true);
    TEST_CHECK([report[@"missing"] isEqual:@[]], true);
    TEST_CHECK([report[@"slots"][1][@"candidates"] isEqual:@[@12301]], true);
    TEST_CHECK([report[@"slots"][2][@"can_be_missing"] isEqual:@YES], true);

    /* For a single ordinary slot with the same proximity and stack ranks,
     * focus recency chooses which window to keep and which becomes extra. */
    template_window_bundle_id = message_test_smart_same_bundle;
    TEST_CHECK(message_test_smart_template_write(message_test_smart_template_split(0.5, left,
        message_test_smart_template_leaf(@[@{@"bundle": @"com.example.absent"}], @[@0])), false), true);
    g_window_manager.last_window_id = 12301;
    report = message_test_smart_template_preview(true);
    TEST_CHECK([report[@"slots"][1][@"window"] isEqual:@12301], true);
    g_window_manager.focused_window_id = 12302;
    report = message_test_smart_template_preview(true);
    TEST_CHECK([report[@"slots"][1][@"window"] isEqual:@12302], true);
    TEST_CHECK([report[@"extra"] isEqual:@[@12301]], true);
});

TEST_FUNC(message_workspace_template_smart_partial_prefers_positive_identity,
{
    MESSAGE_TEST_SMART_TEMPLATE_FIXTURE;
    fixture.view.root->split = SPLIT_X;
    fixture.view.root->ratio = 0.5f;
    strcpy(fixture.windows[0].mark, "keep");
    fixture.windows[1].identifier = CFSTR("editor-work");
    fixture.windows[1].title = CFSTR("Project 42");
    NSDictionary *editor = @{@"bundle": @"com.example.editor"};
    NSDictionary *left = message_test_smart_template_leaf(@[@{@"mark": @"keep"}, editor], @[@1, @0]);
    NSDictionary *right = message_test_smart_template_leaf(@[@{@"bundle": @"com.example.editor", @"identifier": @"editor-work"}], @[@0]);
    TEST_CHECK(message_test_smart_template_write(message_test_smart_template_split(0.5, left, right), false), true);
    NSDictionary *report = message_test_smart_template_preview(true);
    TEST_CHECK([report[@"missing"] isEqual:@[@2]], true);
    TEST_CHECK([report[@"slots"][2][@"window"] isEqual:@12301], true);

    NSDictionary *literal = @{@"bundle": @"com.example.editor", @"title": @"Project 42"};
    left = message_test_smart_template_leaf(@[@{@"mark": @"keep"}, literal], @[@1, @0]);
    right = message_test_smart_template_leaf(@[editor], @[@0]);
    TEST_CHECK(message_test_smart_template_write(message_test_smart_template_split(0.5, left, right), true), true);
    report = message_test_smart_template_preview(true);
    TEST_CHECK([report[@"missing"] isEqual:@[@3]], true);
    TEST_CHECK([report[@"slots"][1][@"window"] isEqual:@12301], true);
});

TEST_FUNC(message_workspace_template_smart_partial_prunes_and_appends_extras,
{
    MESSAGE_TEST_SMART_TEMPLATE_FIXTURE;
    strcpy(fixture.windows[1].mark, "keep");
    NSDictionary *missing = message_test_smart_template_leaf(@[@{@"bundle": @"com.example.absent"}], @[@0]);
    NSDictionary *keep = message_test_smart_template_leaf(@[@{@"mark": @"keep"}], @[@0]);
    TEST_CHECK(message_test_smart_template_write(message_test_smart_template_split(0.5, missing, keep), false), true);
    NSDictionary *report = message_test_smart_template_preview(false);
    TEST_CHECK([report[@"applicable"] isEqual:@NO], true);
    TEST_CHECK([report[@"reason"] isEqual:@"missing"], true);
    report = message_test_smart_template_preview(true);
    TEST_CHECK([report[@"applicable"] isEqual:@YES], true);
    TEST_CHECK([report[@"windows"] isEqual:(@[@12301, @12300, @12302])], true);
    TEST_CHECK([report[@"missing"] isEqual:@[@1]], true);
    TEST_CHECK([report[@"extra"] isEqual:(@[@12300, @12302])], true);
    char apply[] = "--apply-template\0desk\0--match\0smart\0--partial\0--if-sid\0" "987654\0";
    TEST_CHECK([message_test_template_preview(apply)[@"changed"] isEqual:@YES], true);
    TEST_CHECK(fixture.view.root->left, NULL);
    TEST_CHECK(fixture.view.root->window_count, 3);
    TEST_CHECK(fixture.view.root->window_order[0], 12301U);
    TEST_CHECK(fixture.view.root->window_order[1], 12300U);
    TEST_CHECK(fixture.view.root->window_order[2], 12302U);
});

TEST_FUNC(message_workspace_template_smart_validates_title_patterns,
{
    MESSAGE_TEST_SMART_TEMPLATE_FIXTURE;
    char preview[] = "--preview-template\0desk\0--match\0smart\0";
    char strict[] = "--preview-template\0desk\0";
    NSDictionary *valid = @{@"bundle": @"com.example.editor", @"title_pattern": @"^Project"};
    NSDictionary *root = message_test_smart_template_leaf(@[valid], @[@0]);
    TEST_CHECK(message_test_smart_template_write(root, false), true);
    TEST_CHECK(message_test_layout_history_response(preview, "invalid template"), true);
    TEST_CHECK(message_test_smart_template_write(root, true), true);
    TEST_CHECK(message_test_layout_history_response(strict, "invalid template"), true);
    NSDictionary *mixed = @{@"bundle": @"com.example.editor", @"title_pattern": @"^Project", @"title": @"Project"};
    TEST_CHECK(message_test_smart_template_write(message_test_smart_template_leaf(@[mixed], @[@0]), true), true);
    TEST_CHECK(message_test_layout_history_response(preview, "invalid template"), true);

    /* Reject invalid patterns even when no window could satisfy the bundle. */
    const unichar nul_chars[] = { 'a', 0, 'b' };
    NSString *embedded_nul = [NSString stringWithCharacters:nul_chars length:3];
    NSString *long_pattern = [@"" stringByPaddingToLength:257 withString:@"x" startingAtIndex:0];
    struct window_node empty = {0};
    struct window_node *saved_root = fixture.view.root;
    fixture.view.root = &empty;
    for (NSString *pattern in @[@"[", @"(a{128}){128}", @"(a)\\1", embedded_nul, long_pattern]) {
        NSDictionary *selector = @{@"bundle": @"com.example.absent", @"title_pattern": pattern};
        TEST_CHECK(message_test_smart_template_write(message_test_smart_template_leaf(@[selector], @[@0]), true), true);
        TEST_CHECK(message_test_layout_history_response(preview, "title pattern; no changes made"), true);
    }
    TEST_CHECK(message_test_smart_template_write(root, true), true);
    NSDictionary *report = message_test_smart_template_preview(true);
    TEST_CHECK([report[@"missing"] isEqual:@[@1]], true);
    TEST_CHECK([report[@"slots"][0][@"can_be_missing"] isEqual:@YES], true);
    TEST_CHECK([report[@"applicable"] isEqual:@NO], true);
    fixture.view.root = saved_root;
    TEST_CHECK(fixture.flushes, 0U);
    TEST_CHECK(layout_history_find_journal(fixture.view.sid), NULL);
});

#undef MESSAGE_TEST_SMART_TEMPLATE_FIXTURE

static void template_smart_test_enumerate(const struct template_smart_graph *graph, int row, unsigned used,
                                          int64_t cost, int *assignment, int64_t *best, unsigned *choices)
{
    if (cost > *best) return;
    if (row == graph->slots) {
        if (cost < *best) {
            *best = cost;
            memset(choices, 0, (size_t)graph->slots * sizeof(*choices));
        }
        for (int i = 0; i < graph->slots; ++i) choices[i] |= 1U << assignment[i];
        return;
    }
    for (int j = 0; j < graph->windows; ++j) {
        int64_t edge = graph->costs[row][j];
        if ((used & (1U << j)) || edge == TEMPLATE_SMART_FORBIDDEN) continue;
        assignment[row] = j;
        template_smart_test_enumerate(graph, row + 1, used | (1U << j), cost + edge, assignment, best, choices);
    }
    assignment[row] = graph->windows;
    template_smart_test_enumerate(graph, row + 1, used, cost + graph->missing_cost, assignment, best, choices);
}

TEST_FUNC(template_smart_solver_matches_exhaustive_optima,
{
    struct template_smart_graph *graph = calloc(1, sizeof(*graph));
    if (!graph) return false;
    uint32_t generator = 1;
    for (int sample = 0; sample < 240; ++sample) {
        memset(graph, 0, sizeof(*graph));
        graph->slots = sample % 4 + 1;
        graph->windows = (sample / 4) % 5;
        graph->missing_cost = 30;
        for (int i = 0; i < graph->slots; ++i) {
            for (int j = 0; j < graph->windows; ++j) {
                generator = generator * 1664525U + 1013904223U;
                int cost = (int)(generator >> 28);
                graph->costs[i][j] = cost < 8 ? cost : TEMPLATE_SMART_FORBIDDEN;
            }
        }
        int assignment[4];
        unsigned choices[4];
        int64_t best = INT64_MAX;
        template_smart_test_enumerate(graph, 0, 0, 0, assignment, &best, choices);
        template_smart_solve(graph);
        template_smart_optimal_edges(graph);
        int64_t total = 0;
        for (int i = 0; i < graph->slots; ++i) {
            total += template_smart_cost(graph, i + 1, graph->row_column[i + 1]);
            for (int j = 0; j <= graph->windows; ++j) {
                int column = j == graph->windows ? j + i + 1 : j + 1;
                TEST_CHECK(template_smart_is_optimal(graph, i + 1, column), !!(choices[i] & (1U << j)));
            }
        }
        TEST_CHECK(total, best);
    }
    free(graph);
});

TEST_FUNC(template_smart_solver_handles_full_window_limit,
{
    struct template_smart_graph *graph = calloc(1, sizeof(*graph));
    if (!graph) return false;
    graph->slots = graph->windows = LAYOUT_HISTORY_WINDOW_LIMIT;
    graph->missing_cost = 1;
    template_smart_solve(graph);
    template_smart_optimal_edges(graph);
    for (int i = 1; i <= graph->slots; ++i) {
        TEST_CHECK(template_smart_is_optimal(graph, i, graph->windows + i), false);
        for (int j = 1; j <= graph->windows; ++j) TEST_CHECK(template_smart_is_optimal(graph, i, j), true);
    }
    free(graph);
});
