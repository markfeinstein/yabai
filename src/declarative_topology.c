#include <strings.h>

extern int g_connection;

static _Thread_local bool declarative_topology_allocation_failed;

#ifdef TESTS
static size_t declarative_topology_fail_ordinal;
static size_t declarative_topology_allocation_ordinal;
static size_t declarative_topology_outstanding;

void declarative_topology_test_fail_allocation_at(size_t ordinal)
{
    declarative_topology_fail_ordinal = ordinal;
    declarative_topology_allocation_ordinal = 0;
}
size_t declarative_topology_test_allocation_count(void) { return declarative_topology_allocation_ordinal; }
size_t declarative_topology_test_outstanding_allocations(void) { return declarative_topology_outstanding; }
void declarative_topology_test_reset_allocator(void)
{
    declarative_topology_fail_ordinal = 0;
    declarative_topology_allocation_ordinal = 0;
}
static bool declarative_topology_should_fail(void)
{
    ++declarative_topology_allocation_ordinal;
    return declarative_topology_fail_ordinal && declarative_topology_allocation_ordinal == declarative_topology_fail_ordinal;
}
#else
static bool declarative_topology_should_fail(void) { return false; }
#endif

static void *declarative_topology_calloc(size_t count, size_t size)
{
    if (count && size > SIZE_MAX / count) { declarative_topology_allocation_failed = true; return NULL; }
    if (declarative_topology_should_fail()) { declarative_topology_allocation_failed = true; return NULL; }
    void *value = calloc(count, size);
    if (!value) declarative_topology_allocation_failed = true;
#ifdef TESTS
    if (value) ++declarative_topology_outstanding;
#endif
    return value;
}

static void declarative_topology_free(void *value)
{
    if (!value) return;
#ifdef TESTS
    assert(declarative_topology_outstanding > 0);
    --declarative_topology_outstanding;
#endif
    free(value);
}

static void declarative_topology_disown(void *value)
{
#ifdef TESTS
    if (value) {
        assert(declarative_topology_outstanding > 0);
        --declarative_topology_outstanding;
    }
#else
    (void) value;
#endif
}

static char *declarative_topology_copy_cfstring_allow_empty(CFStringRef value, bool allow_empty)
{
    if (!cf_is_type(value, CFStringGetTypeID()) || (!allow_empty && CFStringGetLength(value) == 0)) return NULL;
    uint8_t bounded[DECLARATIVE_CONFIG_MAX_STRING_BYTES];
    CFIndex characters = CFStringGetLength(value), bytes = 0;
    if (CFStringGetBytes(value, CFRangeMake(0, characters), kCFStringEncodingUTF8, 0, false,
                         bounded, sizeof(bounded), &bytes) != characters ||
        (!allow_empty && !bytes) || memchr(bounded, '\0', (size_t) bytes)) return NULL;
    size_t length = (size_t) bytes;
    char *copy = declarative_topology_calloc(length + 1, 1);
    if (!copy) return NULL;
    memcpy(copy, bounded, length);
    return copy;
}

static char *declarative_topology_copy_cfstring(CFStringRef value)
{
    return declarative_topology_copy_cfstring_allow_empty(value, false);
}

static bool declarative_topology_identity_init(struct declarative_space_identity *identity,
                                               const char *uuid,
                                               const struct declarative_topology_display *display,
                                               uint64_t sid, int kind, int ordinal)
{
    if (!identity || !uuid || !display || !display->uuid || strlen(uuid) >= sizeof(identity->uuid) ||
        strlen(display->uuid) >= sizeof(identity->parent_display_uuid)) return false;
    *identity = (struct declarative_space_identity) {
        .has_uuid = uuid[0] != '\0', .parent_did = display->did,
        .parent_display_ordinal = display->managed_ordinal, .sid = sid,
        .kind = kind, .mission_control_ordinal = ordinal
    };
    memcpy(identity->uuid, uuid, strlen(uuid) + 1);
    memcpy(identity->parent_display_uuid, display->uuid, strlen(display->uuid) + 1);
    identity->fingerprint = declarative_space_identity_fingerprint(identity);
    return declarative_space_identity_valid(identity);
}

static uint64_t declarative_topology_hash_bytes(uint64_t hash, const void *bytes, size_t length)
{
    const unsigned char *cursor = bytes;
    for (size_t i = 0; i < length; ++i) {
        hash ^= cursor[i];
        hash *= 1099511628211ULL;
    }
    return hash;
}

static uint64_t declarative_topology_fingerprint(const struct declarative_topology *topology)
{
    uint64_t hash = 1469598103934665603ULL;
    hash = declarative_topology_hash_bytes(hash, &topology->display_count, sizeof(topology->display_count));
    hash = declarative_topology_hash_bytes(hash, &topology->space_count, sizeof(topology->space_count));
    hash = declarative_topology_hash_bytes(hash, &topology->active_did, sizeof(topology->active_did));
    hash = declarative_topology_hash_bytes(hash, &topology->active_sid, sizeof(topology->active_sid));
    for (size_t i = 0; i < topology->display_count; ++i) {
        const struct declarative_topology_display *display = &topology->displays[i];
        hash = declarative_topology_hash_bytes(hash, &display->did, sizeof(display->did));
        hash = declarative_topology_hash_bytes(hash, display->uuid, strlen(display->uuid) + 1);
        hash = declarative_topology_hash_bytes(hash, &display->bounds, sizeof(display->bounds));
        hash = declarative_topology_hash_bytes(hash, &display->managed_ordinal, sizeof(display->managed_ordinal));
        if (display->name) hash = declarative_topology_hash_bytes(hash, display->name, strlen(display->name) + 1);
        hash = declarative_topology_hash_bytes(hash, &display->facts.builtin, sizeof(display->facts.builtin));
        hash = declarative_topology_hash_bytes(hash, &display->facts.main, sizeof(display->facts.main));
        hash = declarative_topology_hash_bytes(hash, &display->facts.logical_size, sizeof(display->facts.logical_size));
    }
    for (size_t i = 0; i < topology->space_count; ++i) {
        const struct declarative_topology_space *space = &topology->spaces[i];
        hash = declarative_topology_hash_bytes(hash, &space->sid, sizeof(space->sid));
        hash = declarative_topology_hash_bytes(hash, space->uuid, strlen(space->uuid) + 1);
        hash = declarative_topology_hash_bytes(hash, &space->identity.fingerprint,
                                               sizeof(space->identity.fingerprint));
        hash = declarative_topology_hash_bytes(hash, &space->kind, sizeof(space->kind));
        hash = declarative_topology_hash_bytes(hash, &space->mission_control_ordinal, sizeof(space->mission_control_ordinal));
        hash = declarative_topology_hash_bytes(hash, &space->parent_display_index, sizeof(space->parent_display_index));
    }
    return hash;
}

void declarative_topology_destroy(struct declarative_topology *topology)
{
    if (!topology) return;
    if (topology->displays) {
        for (size_t i = 0; i < topology->display_count; ++i) {
            declarative_topology_free(topology->displays[i].uuid);
            declarative_topology_free(topology->displays[i].name);
        }
    }
    if (topology->spaces) {
        for (size_t i = 0; i < topology->space_count; ++i) declarative_topology_free(topology->spaces[i].uuid);
    }
    declarative_topology_free(topology->displays);
    declarative_topology_free(topology->spaces);
    memset(topology, 0, sizeof(*topology));
}

static bool declarative_topology_valid_bounds(CGRect bounds)
{
    return isfinite(bounds.origin.x) && isfinite(bounds.origin.y) &&
           isfinite(bounds.size.width) && isfinite(bounds.size.height) &&
           fabs(bounds.origin.x) <= FLT_MAX && fabs(bounds.origin.y) <= FLT_MAX &&
           bounds.size.width > 0.0 && bounds.size.width <= FLT_MAX &&
           bounds.size.height > 0.0 && bounds.size.height <= FLT_MAX;
}

static CFDictionaryRef declarative_topology_find_display(CFArrayRef topology, CFStringRef uuid)
{
    CFDictionaryRef match = NULL;
    for (CFIndex i = 0; i < CFArrayGetCount(topology); ++i) {
        CFTypeRef value = CFArrayGetValueAtIndex(topology, i);
        if (!cf_is_type(value, CFDictionaryGetTypeID())) return NULL;
        CFTypeRef identifier = CFDictionaryGetValue((CFDictionaryRef) value, CFSTR("Display Identifier"));
        CFTypeRef spaces = CFDictionaryGetValue((CFDictionaryRef) value, CFSTR("Spaces"));
        if (!cf_is_type(identifier, CFStringGetTypeID()) || !cf_is_type(spaces, CFArrayGetTypeID()) ||
            CFArrayGetCount((CFArrayRef) spaces) <= 0) return NULL;
        if (CFEqual(identifier, uuid)) {
            if (match) return NULL;
            match = (CFDictionaryRef) value;
        }
    }
    return match;
}

static enum declarative_topology_result declarative_topology_parse_observation(
    const struct declarative_topology_capture_ops *ops, struct declarative_topology *out)
{
    uint32_t *active_displays = NULL;
    size_t active_display_count = 0;
    bool active_ok = ops->copy_active_displays(&active_displays, &active_display_count, ops->context);
    bool active_pair_ok = ops->active_pair(&out->active_did, &out->active_sid, ops->context);
    CFTypeRef managed_value = ops->copy_managed_displays(ops->context);
    CFTypeRef topology_value = ops->copy_managed_display_spaces(ops->context);
    enum declarative_topology_result result = DECLARATIVE_TOPOLOGY_INVALID;
    if (!active_ok || !active_pair_ok || !out->active_did || !out->active_sid ||
        !active_displays || !active_display_count ||
        !cf_is_type(managed_value, CFArrayGetTypeID()) || !cf_is_type(topology_value, CFArrayGetTypeID())) goto out;

    CFArrayRef managed = managed_value;
    CFArrayRef topology = topology_value;
    CFIndex display_count_cf = CFArrayGetCount(managed);
    if (display_count_cf <= 0 || display_count_cf > DECLARATIVE_CONFIG_MAX_SPACES ||
        CFArrayGetCount(topology) != display_count_cf || active_display_count != (size_t) display_count_cf) goto out;
    out->display_count = (size_t) display_count_cf;
    out->displays = declarative_topology_calloc(out->display_count, sizeof(*out->displays));
    if (!out->displays) goto out;

    size_t total_spaces = 0;
    for (CFIndex i = 0; i < display_count_cf; ++i) {
        CFTypeRef managed_uuid = CFArrayGetValueAtIndex(managed, i);
        if (!cf_is_type(managed_uuid, CFStringGetTypeID())) goto out;
        CFDictionaryRef display_dict = declarative_topology_find_display(topology, managed_uuid);
        if (!display_dict) goto out;
        CFArrayRef spaces_value = CFDictionaryGetValue(display_dict, CFSTR("Spaces"));
        if ((uint64_t) CFArrayGetCount(spaces_value) > DECLARATIVE_CONFIG_MAX_SPACES - total_spaces) goto out;
        total_spaces += (size_t) CFArrayGetCount(spaces_value);

        struct declarative_topology_display *display = &out->displays[i];
        display->uuid = declarative_topology_copy_cfstring(managed_uuid);
        display->did = ops->display_id(managed_uuid, ops->context);
        display->bounds = ops->display_bounds(display->did, ops->context);
        display->managed_ordinal = (int) i;
        if (!display->uuid || !display->did || !declarative_topology_valid_bounds(display->bounds)) goto out;
        if (ops->display_facts) {
            display->facts = ops->display_facts(display->did, ops->context);
            CGSize *size = &display->facts.logical_size;
            if (!isfinite(size->width) || size->width <= 0) size->width = 0;
            if (!isfinite(size->height) || size->height <= 0) size->height = 0;
        }
        if (ops->copy_display_name_if_current) {
            CFStringRef name = NULL;
            if (!ops->copy_display_name_if_current(display->did, managed_uuid, &name, ops->context) &&
                !ops->allow_unsampled_display_names) {
                result = DECLARATIVE_TOPOLOGY_SETTLING;
                goto out;
            }
            display->name = declarative_topology_copy_cfstring(name);
            if (name) CFRelease(name);
            if (declarative_topology_allocation_failed) goto out;
        }
        for (CFIndex j = 0; j < i; ++j) {
            if (out->displays[j].did == display->did || strcmp(out->displays[j].uuid, display->uuid) == 0) goto out;
        }
    }
    for (size_t i = 0; i < active_display_count; ++i) {
        if (!active_displays[i]) goto out;
        bool found = false;
        for (size_t j = 0; j < i; ++j) if (active_displays[j] == active_displays[i]) goto out;
        for (size_t j = 0; j < out->display_count; ++j) {
            if (out->displays[j].did == active_displays[i]) {
                found = true;
                break;
            }
        }
        if (!found) goto out;
    }
    if (!total_spaces) goto out;
    out->space_count = total_spaces;
    out->spaces = declarative_topology_calloc(total_spaces, sizeof(*out->spaces));
    if (!out->spaces) goto out;

    size_t ordinal = 0;
    for (CFIndex i = 0; i < display_count_cf; ++i) {
        CFStringRef managed_uuid = CFArrayGetValueAtIndex(managed, i);
        CFDictionaryRef display_dict = declarative_topology_find_display(topology, managed_uuid);
        if (!display_dict) goto out;
        CFArrayRef spaces = CFDictionaryGetValue(display_dict, CFSTR("Spaces"));
        for (CFIndex j = 0; j < CFArrayGetCount(spaces); ++j) {
            CFTypeRef space_value = CFArrayGetValueAtIndex(spaces, j);
            uint64_t sid = 0;
            if (!managed_space_id(space_value, &sid) || !sid) goto out;
            CFStringRef uuid = ops->copy_space_uuid(sid, ops->context);
            int kind = -1;
            bool kind_ok = ops->space_kind(sid, &kind, ops->context);
            struct declarative_topology_space *space = &out->spaces[ordinal];
            space->sid = sid;
            space->uuid = declarative_topology_copy_cfstring_allow_empty(uuid, true);
            if (uuid) CFRelease(uuid);
            space->kind = kind;
            space->mission_control_ordinal = (int) ordinal;
            space->parent_display_index = (size_t) i;
            if (!kind_ok || kind < 0 || !space->uuid ||
                !declarative_topology_identity_init(&space->identity, space->uuid, &out->displays[i],
                                                    sid, kind, (int) ordinal)) goto out;
            for (size_t k = 0; k < ordinal; ++k) {
                bool duplicate_uuid = space->uuid[0] && out->spaces[k].uuid[0] &&
                                      strcmp(out->spaces[k].uuid, space->uuid) == 0;
                bool same_identity = declarative_space_identity_equal(&out->spaces[k].identity, &space->identity);
                bool collision = out->spaces[k].identity.fingerprint == space->identity.fingerprint && !same_identity;
                if (out->spaces[k].sid == sid || duplicate_uuid || same_identity || collision) goto out;
            }
            ++ordinal;
        }
    }
    bool active_display_found = false;
    size_t active_display_index = 0;
    for (size_t i = 0; i < out->display_count; ++i) {
        if (out->displays[i].did == out->active_did) {
            active_display_found = true;
            active_display_index = i;
            break;
        }
    }
    bool active_space_found = false;
    for (size_t i = 0; i < out->space_count; ++i) {
        if (out->spaces[i].sid == out->active_sid) {
            active_space_found = out->spaces[i].parent_display_index == active_display_index;
            break;
        }
    }
    if (!active_display_found || !active_space_found) goto out;
    out->fingerprint = declarative_topology_fingerprint(out);
    result = DECLARATIVE_TOPOLOGY_OK;
out:
    if (active_displays) ops->free_active_displays(active_displays, ops->context);
    if (managed_value) CFRelease(managed_value);
    if (topology_value) CFRelease(topology_value);
    if (declarative_topology_allocation_failed) result = DECLARATIVE_TOPOLOGY_RESOURCE;
    if (result != DECLARATIVE_TOPOLOGY_OK) declarative_topology_destroy(out);
    return result;
}

static bool declarative_topology_validate_owned(const struct declarative_topology *topology)
{
    if (!topology || !topology->displays || !topology->spaces || !topology->display_count || !topology->space_count ||
        !topology->active_did || !topology->active_sid ||
        topology->display_count > DECLARATIVE_CONFIG_MAX_SPACES || topology->space_count > DECLARATIVE_CONFIG_MAX_SPACES) return false;
    bool has_space[topology->display_count];
    memset(has_space, 0, sizeof(has_space));
    for (size_t i = 0; i < topology->display_count; ++i) {
        const struct declarative_topology_display *display = &topology->displays[i];
        if (!display->did || !display->uuid || !display->uuid[0] || display->managed_ordinal != (int) i ||
            !declarative_topology_valid_bounds(display->bounds)) return false;
        for (size_t j = 0; j < i; ++j) {
            if (topology->displays[j].did == display->did || strcmp(topology->displays[j].uuid, display->uuid) == 0) return false;
        }
    }
    for (size_t i = 0; i < topology->space_count; ++i) {
        const struct declarative_topology_space *space = &topology->spaces[i];
        if (!space->sid || !space->uuid || space->kind < 0 ||
            space->mission_control_ordinal != (int) i || space->parent_display_index >= topology->display_count ||
            !declarative_space_identity_valid(&space->identity)) return false;
        const struct declarative_topology_display *parent = &topology->displays[space->parent_display_index];
        if (space->identity.has_uuid != (space->uuid[0] != '\0') ||
            strcmp(space->identity.uuid, space->uuid) != 0 || space->identity.sid != space->sid ||
            space->identity.kind != space->kind || space->identity.mission_control_ordinal != space->mission_control_ordinal ||
            space->identity.parent_did != parent->did ||
            space->identity.parent_display_ordinal != parent->managed_ordinal ||
            strcmp(space->identity.parent_display_uuid, parent->uuid) != 0) return false;
        has_space[space->parent_display_index] = true;
        for (size_t j = 0; j < i; ++j) {
            bool duplicate_uuid = space->uuid[0] && topology->spaces[j].uuid[0] &&
                                  strcmp(topology->spaces[j].uuid, space->uuid) == 0;
            bool same_identity = declarative_space_identity_equal(&topology->spaces[j].identity, &space->identity);
            bool collision = topology->spaces[j].identity.fingerprint == space->identity.fingerprint && !same_identity;
            if (topology->spaces[j].sid == space->sid || duplicate_uuid || same_identity || collision) return false;
        }
    }
    for (size_t i = 0; i < topology->display_count; ++i) if (!has_space[i]) return false;
    size_t active_display_index = SIZE_MAX;
    for (size_t i = 0; i < topology->display_count; ++i) {
        if (topology->displays[i].did == topology->active_did) active_display_index = i;
    }
    bool active_space_matches = false;
    for (size_t i = 0; i < topology->space_count; ++i) {
        if (topology->spaces[i].sid == topology->active_sid) {
            active_space_matches = topology->spaces[i].parent_display_index == active_display_index;
        }
    }
    return active_space_matches && topology->fingerprint == declarative_topology_fingerprint(topology);
}

uint32_t declarative_topology_display_id_for_uuid(const struct declarative_topology *topology, const char *uuid)
{
    if (!uuid || !uuid[0]) return 0;
    uint32_t did = 0;
    for (size_t i = 0; i < topology->display_count; ++i) {
        if (strcasecmp(topology->displays[i].uuid, uuid) != 0) continue;
        if (did) return 0;
        did = topology->displays[i].did;
    }
    return did;
}

const char *declarative_topology_display_uuid_for_id(const struct declarative_topology *topology, uint32_t did)
{
    for (size_t i = 0; i < topology->display_count; ++i) {
        if (topology->displays[i].did == did) return topology->displays[i].uuid;
    }
    return NULL;
}

/* Captured topology is in global Mission Control order, not geometry order. */
const struct declarative_space_identity *declarative_topology_last_desktop(const struct declarative_topology *topology)
{
    for (size_t i = topology->space_count; i > 0; --i) {
        if (topology->spaces[i - 1].kind == 0) return &topology->spaces[i - 1].identity;
    }
    return NULL;
}

bool declarative_topology_equal(const struct declarative_topology *a,
                                const struct declarative_topology *b)
{
    if (!declarative_topology_validate_owned(a) || !declarative_topology_validate_owned(b) ||
        a->fingerprint != b->fingerprint || a->display_count != b->display_count ||
        a->space_count != b->space_count || a->active_did != b->active_did ||
        a->active_sid != b->active_sid) return false;
    for (size_t i = 0; i < a->display_count; ++i) {
        const struct declarative_topology_display *x = &a->displays[i], *y = &b->displays[i];
        if (x->did != y->did || x->managed_ordinal != y->managed_ordinal || strcmp(x->uuid, y->uuid) != 0 ||
            memcmp(&x->bounds, &y->bounds, sizeof(x->bounds)) != 0 ||
            !!x->name != !!y->name || (x->name && strcmp(x->name, y->name)) ||
            x->facts.builtin != y->facts.builtin || x->facts.main != y->facts.main ||
            !CGSizeEqualToSize(x->facts.logical_size, y->facts.logical_size)) return false;
    }
    for (size_t i = 0; i < a->space_count; ++i) {
        const struct declarative_topology_space *x = &a->spaces[i], *y = &b->spaces[i];
        if (x->sid != y->sid || x->kind != y->kind || x->mission_control_ordinal != y->mission_control_ordinal ||
            x->parent_display_index != y->parent_display_index || strcmp(x->uuid, y->uuid) != 0 ||
            !declarative_space_identity_equal(&x->identity, &y->identity)) return false;
    }
    return true;
}

enum declarative_topology_result declarative_topology_capture_result(
    const struct declarative_topology_capture_ops *ops, struct declarative_topology *out)
{
    if (!out) return DECLARATIVE_TOPOLOGY_INVALID;
    memset(out, 0, sizeof(*out));
    if (!ops || !ops->copy_active_displays || !ops->free_active_displays || !ops->active_pair ||
        !ops->copy_managed_displays || !ops->copy_managed_display_spaces || !ops->display_id ||
        !ops->display_bounds || !ops->copy_space_uuid || !ops->space_kind) return DECLARATIVE_TOPOLOGY_INVALID;
    declarative_topology_allocation_failed = false;
    struct declarative_topology end = {0};
    enum declarative_topology_result result = declarative_topology_parse_observation(ops, out);
    if (result != DECLARATIVE_TOPOLOGY_OK) return result;
    result = declarative_topology_parse_observation(ops, &end);
    if (result != DECLARATIVE_TOPOLOGY_OK) {
        declarative_topology_destroy(out);
        return result;
    }
    if (!declarative_topology_equal(out, &end)) {
        declarative_topology_destroy(out);
        declarative_topology_destroy(&end);
        return DECLARATIVE_TOPOLOGY_SETTLING;
    }
    declarative_topology_destroy(&end);
    return DECLARATIVE_TOPOLOGY_OK;
}

bool declarative_topology_capture(const struct declarative_topology_capture_ops *ops,
                                  struct declarative_topology *out)
{
    return declarative_topology_capture_result(ops, out) == DECLARATIVE_TOPOLOGY_OK;
}

#ifdef TESTS
static CGError (*declarative_topology_active_display_list)(uint32_t, CGDirectDisplayID *, uint32_t *) = CGGetActiveDisplayList;
static CGError (*declarative_topology_online_display_list)(uint32_t, CGDirectDisplayID *, uint32_t *) = CGGetOnlineDisplayList;
static boolean_t (*declarative_topology_display_asleep)(CGDirectDisplayID) = CGDisplayIsAsleep;
static uint32_t (*declarative_topology_active_display_id)(void) = display_manager_active_display_id;
static uint64_t (*declarative_topology_display_space_id)(uint32_t) = display_space_id;
#else
#define declarative_topology_active_display_list CGGetActiveDisplayList
#define declarative_topology_online_display_list CGGetOnlineDisplayList
#define declarative_topology_display_asleep CGDisplayIsAsleep
#define declarative_topology_active_display_id display_manager_active_display_id
#define declarative_topology_display_space_id display_space_id
#endif

static bool declarative_topology_system_active_displays(uint32_t **display_ids, size_t *count, void *context)
{
    const struct declarative_topology_bounds_config *config = context;
    if (!display_ids || !count) return false;
    *display_ids = NULL;
    *count = 0;
    uint32_t display_count = 0;
    CGError (*list)(uint32_t, CGDirectDisplayID *, uint32_t *) = declarative_topology_active_display_list;
    if (list(0, NULL, &display_count) != kCGErrorSuccess) return false;

    // When every screen sleeps, Quartz can report no active displays while
    // WindowServer still owns the same Spaces. Only bootstrap may use this
    // fallback; the normal managed-display and identity checks still apply.
    bool sleeping = display_count == 0;
    if (sleeping) {
        if (!config || !config->allow_sleeping_displays) return false;
        list = declarative_topology_online_display_list;
        if (list(0, NULL, &display_count) != kCGErrorSuccess || !display_count) return false;
    }
    if (display_count > DECLARATIVE_CONFIG_MAX_SPACES) return false;
    uint32_t *ids = declarative_topology_calloc(display_count, sizeof(*ids));
    if (!ids) return false;
    uint32_t observed_count = display_count;
    if (list(display_count, ids, &observed_count) != kCGErrorSuccess || observed_count != display_count) {
        declarative_topology_free(ids);
        return false;
    }
    if (sleeping) {
        for (uint32_t i = 0; i < observed_count; ++i) {
            if (!ids[i] || !declarative_topology_display_asleep(ids[i])) {
                declarative_topology_free(ids);
                return false;
            }
        }
    }
    *display_ids = ids;
    *count = observed_count;
    return true;
}

static void declarative_topology_system_free_active_displays(uint32_t *display_ids, void *context)
{
    (void) context;
    declarative_topology_free(display_ids);
}

static bool declarative_topology_system_active_pair(uint32_t *did, uint64_t *sid, void *context)
{
    (void) context;
    if (!did || !sid) return false;
    *did = declarative_topology_active_display_id();
    *sid = *did ? declarative_topology_display_space_id(*did) : 0;
    return *did != 0 && *sid != 0;
}

static CF_RETURNS_RETAINED CFTypeRef declarative_topology_system_displays(void *context) { (void) context; return SLSCopyManagedDisplays(g_connection); }
static CF_RETURNS_RETAINED CFTypeRef declarative_topology_system_spaces(void *context) { (void) context; return SLSCopyManagedDisplaySpaces(g_connection); }
static uint32_t declarative_topology_system_display_id(CFStringRef uuid, void *context) { (void) context; return display_id(uuid); }
static CGRect declarative_topology_system_bounds(uint32_t did, void *context)
{
    const struct declarative_topology_bounds_config *config = context;
    return display_bounds_constrained_with_external_bar(did, config->external_bar_mode,
                                                        config->external_bar_top_padding,
                                                        config->external_bar_bottom_padding);
}
static struct declarative_display_facts declarative_topology_system_display_facts(uint32_t did, void *context)
{
    (void) context;
    if (!CGDisplayIsActive(did)) return (struct declarative_display_facts) {0};
    CGDirectDisplayID main = CGMainDisplayID();
    struct declarative_display_facts facts = {
        .builtin = CGDisplayIsBuiltin(did) ? DECLARATIVE_DISPLAY_YES : DECLARATIVE_DISPLAY_NO,
        .main = !main || !CGDisplayIsActive(main) ? DECLARATIVE_DISPLAY_UNKNOWN
              : main == did ? DECLARATIVE_DISPLAY_YES : DECLARATIVE_DISPLAY_NO,
        .logical_size = CGDisplayBounds(did).size
    };
    return CGDisplayIsActive(did) ? facts : (struct declarative_display_facts) {0};
}

static bool declarative_topology_system_display_name(uint32_t did, CFStringRef uuid, CFStringRef *name, void *context)
{
    (void) context;
    return display_copy_localized_name_if_current(did, uuid, name);
}

static CF_RETURNS_RETAINED CFStringRef declarative_topology_system_space_uuid(uint64_t sid, void *context) { (void) context; return SLSSpaceCopyName(g_connection, sid); }
static bool declarative_topology_system_space_kind(uint64_t sid, int *kind, void *context)
{
    (void) context;
    if (!kind) return false;
    int value = SLSSpaceGetType(g_connection, sid);
    if (value < 0) return false;
    *kind = value;
    return true;
}

enum declarative_topology_result declarative_topology_capture_system_result(
    const struct declarative_topology_bounds_config *bounds_config, struct declarative_topology *out)
{
    if (!bounds_config || bounds_config->external_bar_mode < EXTERNAL_BAR_OFF ||
        bounds_config->external_bar_mode > EXTERNAL_BAR_ALL) return DECLARATIVE_TOPOLOGY_INVALID;
    struct declarative_topology_capture_ops ops = {
        .copy_active_displays = declarative_topology_system_active_displays,
        .free_active_displays = declarative_topology_system_free_active_displays,
        .active_pair = declarative_topology_system_active_pair,
        .copy_managed_displays = declarative_topology_system_displays,
        .copy_managed_display_spaces = declarative_topology_system_spaces,
        .display_id = declarative_topology_system_display_id,
        .display_bounds = declarative_topology_system_bounds,
        .copy_space_uuid = declarative_topology_system_space_uuid,
        .space_kind = declarative_topology_system_space_kind,
        .context = (void *) bounds_config,
        .display_facts = bounds_config->capture_display_facts ? declarative_topology_system_display_facts : NULL,
        .copy_display_name_if_current = bounds_config->capture_display_names ? declarative_topology_system_display_name : NULL,
        .allow_unsampled_display_names = bounds_config->allow_unsampled_display_names
    };
    return declarative_topology_capture_result(&ops, out);
}

bool declarative_topology_capture_system(const struct declarative_topology_bounds_config *bounds_config,
                                         struct declarative_topology *out)
{
    return declarative_topology_capture_system_result(bounds_config, out) == DECLARATIVE_TOPOLOGY_OK;
}

bool declarative_topology_rule_snapshot(const struct declarative_topology *topology,
                                        struct declarative_rule_topology_snapshot *snapshot,
                                        struct declarative_rule_display_entry **owned_displays,
                                        struct declarative_rule_space_entry **owned_spaces)
{
    if (!snapshot || !owned_displays || !owned_spaces) return false;
    memset(snapshot, 0, sizeof(*snapshot));
    *owned_displays = NULL;
    *owned_spaces = NULL;
    if (!declarative_topology_validate_owned(topology)) return false;
    *owned_displays = declarative_topology_calloc(topology->display_count, sizeof(**owned_displays));
    *owned_spaces = declarative_topology_calloc(topology->space_count, sizeof(**owned_spaces));
    if (!*owned_displays || !*owned_spaces) goto fail;
    for (size_t i = 0; i < topology->display_count; ++i) {
        const struct declarative_topology_display *source = &topology->displays[i];
        (*owned_displays)[i] = (struct declarative_rule_display_entry) {
            .did = source->did, .uuid = source->uuid,
            .center = CGPointMake(CGRectGetMidX(source->bounds), CGRectGetMidY(source->bounds)),
            .managed_ordinal = source->managed_ordinal
        };
    }
    for (size_t i = 0; i < topology->space_count; ++i) {
        const struct declarative_topology_space *source = &topology->spaces[i];
        const struct declarative_topology_display *parent = &topology->displays[source->parent_display_index];
        (*owned_spaces)[i] = (struct declarative_rule_space_entry) {
            .sid = source->sid, .uuid = source->uuid, .kind = source->kind,
            .mission_control_ordinal = source->mission_control_ordinal,
            .parent_did = parent->did, .parent_display_uuid = parent->uuid,
            .parent_display_ordinal = parent->managed_ordinal, .identity = source->identity
        };
    }
    *snapshot = (struct declarative_rule_topology_snapshot) {
        .displays = *owned_displays, .display_count = topology->display_count,
        .spaces = *owned_spaces, .space_count = topology->space_count
    };
    if (!declarative_rule_topology_validate(snapshot)) goto fail;
    return true;
fail:
    memset(snapshot, 0, sizeof(*snapshot));
    declarative_topology_free(*owned_displays);
    declarative_topology_free(*owned_spaces);
    *owned_displays = NULL;
    *owned_spaces = NULL;
    return false;
}

void declarative_topology_rule_snapshot_destroy(struct declarative_rule_display_entry *displays,
                                                struct declarative_rule_space_entry *spaces)
{
    declarative_topology_free(displays);
    declarative_topology_free(spaces);
}

void declarative_topology_space_snapshot_destroy(struct declarative_space_topology_entry *entries)
{
    declarative_topology_free(entries);
}

enum declarative_topology_result declarative_topology_space_snapshot_result(
    const struct declarative_topology *topology,
    struct declarative_space_topology_entry **entries, size_t *count)
{
    if (!entries || !count) return DECLARATIVE_TOPOLOGY_INVALID;
    *entries = NULL;
    *count = 0;
    if (!declarative_topology_validate_owned(topology)) return DECLARATIVE_TOPOLOGY_INVALID;
    declarative_topology_allocation_failed = false;
    *entries = declarative_topology_calloc(topology->space_count, sizeof(**entries));
    if (!*entries) return DECLARATIVE_TOPOLOGY_RESOURCE;
    for (size_t i = 0; i < topology->space_count; ++i) {
        (*entries)[i] = (struct declarative_space_topology_entry) {
            .sid = topology->spaces[i].sid, .index = topology->spaces[i].mission_control_ordinal + 1,
            .uuid = topology->spaces[i].uuid, .is_user_space = topology->spaces[i].kind == 0,
            .identity = topology->spaces[i].identity,
            .display = &topology->displays[topology->spaces[i].parent_display_index]
        };
    }
    *count = topology->space_count;
    return DECLARATIVE_TOPOLOGY_OK;
}

bool declarative_topology_space_snapshot(const struct declarative_topology *topology,
                                         struct declarative_space_topology_entry **entries,
                                         size_t *count)
{
    return declarative_topology_space_snapshot_result(topology, entries, count) == DECLARATIVE_TOPOLOGY_OK;
}

static TABLE_HASH_FUNC(declarative_detached_view_hash)
{
    return *(uint64_t *) key;
}

static TABLE_COMPARE_FUNC(declarative_detached_view_compare)
{
    return *(uint64_t *) key_a == *(uint64_t *) key_b;
}

static bool declarative_detached_view_table_insert(struct table *table, uint64_t sid, struct view *view)
{
    size_t index = declarative_detached_view_hash(&sid) % (size_t) table->capacity;
    struct bucket **cursor = &table->buckets[index];
    while (*cursor) {
        if (declarative_detached_view_compare((*cursor)->key, &sid)) return false;
        cursor = &(*cursor)->next;
    }
    struct bucket *bucket = declarative_topology_calloc(1, sizeof(*bucket));
    uint64_t *key = declarative_topology_calloc(1, sizeof(*key));
    if (!bucket || !key) {
        declarative_topology_free(bucket);
        declarative_topology_free(key);
        return false;
    }
    *key = sid;
    bucket->key = key;
    bucket->value = view;
    *cursor = bucket;
    ++table->count;
    return true;
}

static void declarative_detached_view_hash_destroy(struct table *table)
{
    if (!table || !table->buckets) return;
    for (int i = 0; i < table->capacity; ++i) {
        struct bucket *bucket = table->buckets[i];
        while (bucket) {
            struct bucket *next = bucket->next;
            declarative_topology_free(bucket->key);
            declarative_topology_free(bucket);
            bucket = next;
        }
    }
    declarative_topology_free(table->buckets);
    memset(table, 0, sizeof(*table));
}

static struct view *declarative_detached_view_create(const struct declarative_topology_space *space,
                                                     const struct declarative_topology_display *display,
                                                     const struct declarative_space_defaults *defaults)
{
    if (!space || !space->sid || !space->uuid || !display || !display->did || !display->uuid ||
        !declarative_topology_valid_bounds(display->bounds)) return NULL;
    struct view *view = declarative_topology_calloc(1, sizeof(*view));
    struct window_node *root = declarative_topology_calloc(1, sizeof(*root));
    if (!view || !root) {
        declarative_topology_free(view);
        declarative_topology_free(root);
        return NULL;
    }
    view->uuid = CFStringCreateWithCString(NULL, space->uuid, kCFStringEncodingUTF8);
    if (!view->uuid) {
        declarative_topology_free(root);
        declarative_topology_free(view);
        return NULL;
    }
    view->sid = space->sid;
    view->declarative_identity = space->identity;
    view->root = root;
    view_set_flag(view, VIEW_ENABLE_PADDING);
    view_set_flag(view, VIEW_ENABLE_GAP);
    if (space->kind == 0) {
        view->layout = defaults->layout;
        view->top_padding = defaults->top_padding;
        view->bottom_padding = defaults->bottom_padding;
        view->left_padding = defaults->left_padding;
        view->right_padding = defaults->right_padding;
        view->window_gap = defaults->window_gap;
        view->accordion_padding = defaults->accordion_padding;
        view->single_window_max_width = defaults->single_window_max_width;
        view->single_window_min_width = defaults->single_window_min_width;
        view->single_window_width_ratio = defaults->single_window_width_ratio;
        view->split_ratio = defaults->split_ratio;
        view->auto_balance = defaults->auto_balance;
        view->split_type = defaults->split_type;
        CGRect bounds = display->bounds;
        root->area = (struct area) {
            .x = (float) bounds.origin.x,
            .y = (float) bounds.origin.y,
            .w = (float) bounds.size.width,
            .h = (float) bounds.size.height
        };
        root->area.x += (float) view->left_padding;
        root->area.w -= view_padding_sum(view->left_padding, view->right_padding);
        root->area.y += (float) view->top_padding;
        root->area.h -= view_padding_sum(view->top_padding, view->bottom_padding);
        if (view_layout_is_tracks(view->layout)) {
            root->area = view_layout_area(view, bounds);
        } else if (view_layout_is_accordion(view->layout)) {
            float min_x = (float) bounds.origin.x, max_x = (float) CGRectGetMaxX(bounds);
            float min_y = (float) bounds.origin.y, max_y = (float) CGRectGetMaxY(bounds);
            float x = fminf(max_x, fmaxf(min_x, root->area.x));
            float y = fminf(max_y, fmaxf(min_y, root->area.y));
            float right = fminf(max_x, fmaxf(min_x, root->area.x + root->area.w));
            float bottom = fminf(max_y, fmaxf(min_y, root->area.y + root->area.h));
            root->area = (struct area) { x, y, fmaxf(0.0f, right - x), fmaxf(0.0f, bottom - y) };
        }
        if (!isfinite(root->area.x) || !isfinite(root->area.y) ||
            !isfinite(root->area.w) || !isfinite(root->area.h)) {
            CFRelease(view->uuid);
            declarative_topology_free(root);
            declarative_topology_free(view);
            return NULL;
        }
        view_set_flag(view, VIEW_IS_VALID);
        view_set_flag(view, VIEW_IS_DIRTY);
    } else {
        view->layout = VIEW_FLOAT;
    }
    return view;
}

static bool declarative_adopt_live_node_forest(struct window_node *node)
{
    if (!node) return true;
    if (!declarative_adopt_live_node_forest(node->left) ||
        !declarative_adopt_live_node_forest(node->right)) return false;
    return legacy_allocation_adopt(node);
}

static void declarative_unadopt_live_node_forest(struct window_node *node)
{
    if (!node) return;
    declarative_unadopt_live_node_forest(node->left);
    declarative_unadopt_live_node_forest(node->right);
    legacy_allocation_unadopt(node);
}

static void declarative_disown_live_node_forest(struct window_node *node)
{
    if (!node) return;
    declarative_disown_live_node_forest(node->left);
    declarative_disown_live_node_forest(node->right);
    declarative_topology_disown(node);
}

bool declarative_detached_view_table_adopt(struct declarative_detached_view_table *table,
                                           struct table *live_table)
{
    if (!table || !live_table) return false;
    for (size_t i = 0; i < table->count; ++i) {
        struct view *view = table->views[i];
        if (!declarative_adopt_live_node_forest(view ? view->root : NULL) ||
            !legacy_allocation_adopt(view)) {
            for (size_t j = 0; j < table->count; ++j) {
                declarative_unadopt_live_node_forest(table->views[j] ? table->views[j]->root : NULL);
                legacy_allocation_unadopt(table->views[j]);
            }
            return false;
        }
    }

    *live_table = table->view_table;
    for (int i = 0; i < live_table->capacity; ++i) {
        for (struct bucket *bucket = live_table->buckets[i]; bucket; bucket = bucket->next) {
            declarative_topology_disown(bucket->key);
            declarative_topology_disown(bucket);
        }
    }
    declarative_topology_disown(live_table->buckets);
    for (size_t i = 0; i < table->count; ++i) {
        struct view *view = table->views[i];
        declarative_disown_live_node_forest(view ? view->root : NULL);
        declarative_topology_disown(view);
    }
    declarative_topology_free(table->views);
    declarative_topology_free(table->sids);
    memset(table, 0, sizeof(*table));
    return true;
}

void declarative_detached_view_table_destroy(struct declarative_detached_view_table *table)
{
    if (!table) return;
    for (size_t i = 0; i < table->count; ++i) {
        struct view *view = table->views[i];
        if (!view) continue;
        if (view->uuid) CFRelease(view->uuid);
        declarative_topology_free(view->root);
        declarative_topology_free(view);
    }
    declarative_detached_view_hash_destroy(&table->view_table);
    declarative_topology_free(table->views);
    declarative_topology_free(table->sids);
    memset(table, 0, sizeof(*table));
}

bool declarative_detached_view_table_prepare(const struct declarative_topology *topology,
                                             const struct declarative_space_defaults *defaults,
                                             struct declarative_detached_view_table *out)
{
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    if (!declarative_topology_validate_owned(topology) || !defaults ||
        !view_layout_is_valid(defaults->layout) ||
        defaults->accordion_padding < 0 || defaults->single_window_max_width < 0 ||
        defaults->single_window_min_width < 0 ||
        !(defaults->single_window_width_ratio > 0.0f && defaults->single_window_width_ratio <= 1.0f) ||
        !isfinite(defaults->single_window_width_ratio) ||
        defaults->split_type < SPLIT_Y || defaults->split_type > SPLIT_AUTO) return false;
    if (topology->space_count > (size_t) (INT_MAX - 1) / 2) return false;
    out->view_table = (struct table) {
        .capacity = (int) (topology->space_count * 2 + 1),
        .max_load = 0.75f,
        .hash = declarative_detached_view_hash,
        .cmp = declarative_detached_view_compare
    };
    out->view_table.buckets = declarative_topology_calloc((size_t) out->view_table.capacity,
                                                          sizeof(*out->view_table.buckets));
    out->views = declarative_topology_calloc(topology->space_count, sizeof(*out->views));
    out->sids = declarative_topology_calloc(topology->space_count, sizeof(*out->sids));
    if (!out->view_table.buckets || !out->views || !out->sids) goto fail;
    out->count = topology->space_count;
    for (size_t i = 0; i < topology->space_count; ++i) {
        const struct declarative_topology_space *space = &topology->spaces[i];
        const struct declarative_topology_display *display = &topology->displays[space->parent_display_index];
        out->sids[i] = space->sid;
        out->views[i] = declarative_detached_view_create(space, display, defaults);
        if (!out->views[i] || !declarative_detached_view_table_insert(&out->view_table, out->sids[i], out->views[i])) goto fail;
    }
    return true;
fail:
    declarative_detached_view_table_destroy(out);
    return false;
}
