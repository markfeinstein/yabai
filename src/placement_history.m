// Event-loop owned. A generation changes both on registration and AX element
// replacement. Never retain windows, rule pointers, titles or AX attributes.
struct placement_entry
{
    uint64_t generation;
    uint64_t time_ns;
    uint64_t sid;
    uint32_t wid;
    uint32_t did;
    const char *event;
    int layout;
    int rule_index;
    char label[96];
    bool label_omitted;
};

#define PLACEMENT_CAPACITY 2048
static struct placement_entry placement_entries[PLACEMENT_CAPACITY];
static uint64_t placement_next;

static struct placement_entry *placement_record(struct window *window, const char *event, uint64_t sid, int layout)
{
    if (!window || !window->ax_generation) return NULL;
    struct placement_entry *entry = &placement_entries[placement_next++ % PLACEMENT_CAPACITY];
    *entry = (struct placement_entry) {
        .generation = window->ax_generation, .wid = window->id,
        .time_ns = socket_io_monotonic_ns(), .event = event,
        .sid = sid, .layout = layout, .rule_index = -1,
    };
    return entry;
}

static void placement_rule(struct window *window, const char *pass, const struct rule *rule, int index)
{
    struct placement_entry *entry = placement_record(window, pass, 0, 0);
    if (!entry) return;
    entry->rule_index = index;
    if (rule->label) {
        size_t length = strnlen(rule->label, sizeof(entry->label));
        if (length < sizeof(entry->label)) memcpy(entry->label, rule->label, length + 1);
        else entry->label_omitted = true;
    }
}

static void placement_explain(FILE *rsp, struct window *window)
{
    @autoreleasepool {
        NSMutableArray *history = [NSMutableArray array];
        uint64_t start = placement_next > PLACEMENT_CAPACITY ? placement_next - PLACEMENT_CAPACITY : 0;
        uint64_t now = socket_io_monotonic_ns();
        for (uint64_t i = start; i < placement_next; ++i) {
            const struct placement_entry *entry = &placement_entries[i % PLACEMENT_CAPACITY];
            if (entry->wid != window->id || entry->generation != window->ax_generation) continue;
            NSMutableDictionary *item = [@{
                @"event": @(entry->event), @"age_ms": @(now >= entry->time_ns ? (now - entry->time_ns) / 1000000 : 0)
            } mutableCopy];
            if (entry->sid) item[@"space"] = @(entry->sid);
            if (entry->did) item[@"display"] = @(entry->did);
            if (view_layout_is_valid(entry->layout)) item[@"layout"] = @(view_type_str[entry->layout]);
            if (entry->rule_index >= 0) item[@"index"] = @(entry->rule_index);
            NSString *label = [NSString stringWithUTF8String:entry->label];
            if (label.length) item[@"label"] = label;
            if (!label || entry->label_omitted) item[@"label_omitted"] = @YES;
            [history addObject:item];
            [item release];
        }
        struct view *view = window_manager_find_managed_window(&g_window_manager, window);
        NSDictionary *report = @{
            @"window": @(window->id), @"managed": @(view != NULL), @"eligible": @(window_manager_is_window_eligible(window)),
            @"managed_space": view ? @(view->sid) : [NSNull null], @"history": history
        };
        NSData *json = [NSJSONSerialization dataWithJSONObject:report options:NSJSONWritingSortedKeys error:NULL];
        if (!json) {
            fprintf(rsp, "%ccould not serialize placement history.\n", DAEMON_MESSAGE_FAILURE_MARKER);
            return;
        }
        fwrite(json.bytes, 1, json.length, rsp);
        fputc('\n', rsp);
    }
}
