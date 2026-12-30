// Reuse the query serializers, restricted to the same fields as workspace_trace.py.
enum workspace_state_section
{
    WORKSPACE_STATE_WINDOWS,
    WORKSPACE_STATE_SPACES,
    WORKSPACE_STATE_DISPLAYS,
    WORKSPACE_STATE_SECTION_COUNT
};

#define WORKSPACE_STATE_ALL ((1u << WORKSPACE_STATE_SECTION_COUNT) - 1)
#define WORKSPACE_STATE_MAX_BYTES (1024u * 1024u)
_Static_assert(WORKSPACE_STATE_MAX_BYTES <= DAEMON_RESPONSE_MAX_BYTES, "state frame exceeds response limit");

static const struct {
    const char *name;
    bool (*query)(FILE *, uint64_t);
    uint64_t properties;
} workspace_state_sections[WORKSPACE_STATE_SECTION_COUNT] = {
    [WORKSPACE_STATE_WINDOWS] = {
        "windows", window_manager_query_windows_for_displays,
        WINDOW_PROPERTY_ID | WINDOW_PROPERTY_FRAME | WINDOW_PROPERTY_DISPLAY | WINDOW_PROPERTY_SPACE |
        WINDOW_PROPERTY_STACK_INDEX | WINDOW_PROPERTY_HAS_FOCUS | WINDOW_PROPERTY_IS_FULLSCREEN |
        WINDOW_PROPERTY_IS_VISIBLE | WINDOW_PROPERTY_IS_MINIMIZED | WINDOW_PROPERTY_IS_HIDDEN |
        WINDOW_PROPERTY_IS_FLOATING | WINDOW_PROPERTY_IS_STICKY
    },
    [WORKSPACE_STATE_SPACES] = {
        "spaces", space_manager_query_spaces_for_displays,
        SPACE_PROPERTY_ID | SPACE_PROPERTY_INDEX | SPACE_PROPERTY_TYPE | SPACE_PROPERTY_DISPLAY |
        SPACE_PROPERTY_WINDOWS | SPACE_PROPERTY_FIRST_WINDOW | SPACE_PROPERTY_LAST_WINDOW |
        SPACE_PROPERTY_HAS_FOCUS | SPACE_PROPERTY_IS_VISIBLE | SPACE_PROPERTY_IS_FULLSCREEN
    },
    [WORKSPACE_STATE_DISPLAYS] = {
        "displays", display_manager_query_displays,
        DISPLAY_PROPERTY_ID | DISPLAY_PROPERTY_INDEX | DISPLAY_PROPERTY_FRAME |
        DISPLAY_PROPERTY_VISIBLE_FRAME | DISPLAY_PROPERTY_SPACES | DISPLAY_PROPERTY_HAS_FOCUS
    }
};

struct workspace_state_inventory
{
    NSArray *rows;
    NSDictionary *by_id;
};

static unsigned workspace_state_parse_sections(const char *list)
{
    unsigned sections = 0;
    for (;;) {
        const char *comma = strchr(list, ',');
        size_t length = comma ? (size_t) (comma - list) : strlen(list);
        unsigned bit = 0;
        for (unsigned i = 0; i < WORKSPACE_STATE_SECTION_COUNT; ++i) {
            const char *name = workspace_state_sections[i].name;
            if (length == strlen(name) && memcmp(list, name, length) == 0) {
                bit = 1u << i;
                break;
            }
        }
        if (!bit || (sections & bit)) return 0;
        sections |= bit;
        if (!comma) return sections;
        list = comma + 1;
    }
}

#ifdef TESTS
static bool (*workspace_state_test_query)(FILE *, enum workspace_state_section, uint64_t);
#endif

// Query serializers normally skip unavailable rows. During synchronous feed
// capture only, propagate any such omission instead of emitting false removals.
// Keep the marker local to this thread and restore it even for nested queries.
static _Thread_local bool *workspace_capture_complete;

static void workspace_capture_incomplete(void)
{
    if (workspace_capture_complete) *workspace_capture_complete = false;
}

static struct workspace_state_inventory workspace_state_capture_section(enum workspace_state_section section)
{
    struct daemon_response_buffer buffer;
    if (!daemon_response_buffer_open(&buffer)) return (struct workspace_state_inventory) {0};
    uint64_t properties = workspace_state_sections[section].properties;
    bool complete = true;
    bool *previous = workspace_capture_complete;
    workspace_capture_complete = &complete;
#ifdef TESTS
    bool queried = workspace_state_test_query ? workspace_state_test_query(buffer.stream, section, properties)
                                             : workspace_state_sections[section].query(buffer.stream, properties);
#else
    bool queried = workspace_state_sections[section].query(buffer.stream, properties);
#endif
    workspace_capture_complete = previous;
    id value = nil;
    // The query buffer has its own (larger) bound. Apply the wire limit only
    // after conversion to a compact snapshot or delta.
    if (queried && complete && daemon_response_buffer_finalize(&buffer)) {
        NSData *data = [NSData dataWithBytesNoCopy:buffer.bytes length:buffer.length freeWhenDone:YES];
        buffer.bytes = NULL;
        value = [NSJSONSerialization JSONObjectWithData:data options:0 error:NULL];
    }
    daemon_response_buffer_destroy(&buffer);
    if (![value isKindOfClass:[NSArray class]]) return (struct workspace_state_inventory) {0};

    NSMutableDictionary *by_id = [NSMutableDictionary dictionaryWithCapacity:[value count]];
    NSNumber *max_id = section == WORKSPACE_STATE_SPACES ? @(UINT64_MAX) : @(UINT32_MAX);
    for (id row in value) {
        NSNumber *number = [row isKindOfClass:[NSDictionary class]] ? row[@"id"] : nil;
        if (![number isKindOfClass:[NSNumber class]] || CFGetTypeID((CFTypeRef) number) == CFBooleanGetTypeID() ||
            !strchr("cCsSiIlLqQ", [number objCType][0]) || [number compare:@0] != NSOrderedDescending ||
            [number compare:max_id] == NSOrderedDescending || by_id[number]) {
            return (struct workspace_state_inventory) {0};
        }
        by_id[number] = row;
    }
    return (struct workspace_state_inventory) { .rows = value, .by_id = by_id };
}

static unsigned workspace_state_capture(unsigned sections, struct workspace_state_inventory *inventory)
{
    unsigned available = 0;
    for (unsigned i = 0; i < WORKSPACE_STATE_SECTION_COUNT; ++i) {
        if (!(sections & (1u << i))) continue;
        inventory[i] = workspace_state_capture_section(i);
        if (inventory[i].by_id) available |= 1u << i;
    }
    return available;
}

static NSDictionary *workspace_state_snapshot(unsigned sections, const struct workspace_state_inventory *inventory)
{
    NSMutableDictionary *state = [NSMutableDictionary dictionary];
    for (unsigned i = 0; i < WORKSPACE_STATE_SECTION_COUNT; ++i) {
        if (sections & (1u << i)) state[@(workspace_state_sections[i].name)] = inventory[i].rows;
    }
    return @{@"event": @"snapshot", @"revision": @0, @"state": state};
}

static NSDictionary *workspace_state_delta(unsigned sections, NSDictionary * const *previous,
                                           const struct workspace_state_inventory *inventory, uint64_t revision)
{
    NSMutableDictionary *changes = [NSMutableDictionary dictionary];
    for (unsigned i = 0; i < WORKSPACE_STATE_SECTION_COUNT; ++i) {
        if (!(sections & (1u << i))) continue;
        NSDictionary *old = previous[i];
        NSDictionary *current = inventory[i].by_id;
        if ([old isEqualToDictionary:current]) continue;

        NSMutableArray *removed = [NSMutableArray array];
        for (NSNumber *number in old) {
            if (!current[number]) [removed addObject:number];
        }
        [removed sortUsingSelector:@selector(compare:)];

        NSMutableArray *upserted = [NSMutableArray array];
        for (NSDictionary *row in inventory[i].rows) {
            if (![old[row[@"id"]] isEqualToDictionary:row]) [upserted addObject:row];
        }
        changes[@(workspace_state_sections[i].name)] = @{@"remove": removed, @"upsert": upserted};
    }
    return [changes count] ? @{@"event": @"delta", @"revision": @(revision), @"changes": changes} : nil;
}
