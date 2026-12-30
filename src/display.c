extern struct event_loop g_event_loop;
extern int g_connection;

static CGRect display_bounds_platform_display_bounds(uint32_t did);
static CGRect display_bounds_platform_visible_frame(uint32_t did);

#include <inttypes.h>

/* NSScreen is sampled only on the main thread. Workers retain CF strings from
 * the snapshot, checking both the current display ID and UUID for reuse. */
static pthread_mutex_t display_names_lock = PTHREAD_MUTEX_INITIALIZER;
static CFMutableDictionaryRef display_names;
static uint64_t display_names_revision;
static bool display_names_pending;

bool display_copy_localized_name_if_current(uint32_t did, CFStringRef uuid, CFStringRef *name)
{
    *name = NULL;
    pthread_mutex_lock(&display_names_lock);
    CFArrayRef entry = !display_names_pending && did && uuid && display_names
        ? CFDictionaryGetValue(display_names, (void *)(uintptr_t) did) : NULL;
    bool current = entry && CFStringCompare(CFArrayGetValueAtIndex(entry, 0), uuid,
                                            kCFCompareCaseInsensitive) == kCFCompareEqualTo;
    if (current) {
        CFStringRef sampled_name = CFArrayGetValueAtIndex(entry, 1);
        if (CFStringGetLength(sampled_name)) *name = CFRetain(sampled_name);
    }
    pthread_mutex_unlock(&display_names_lock);
    return current;
}

/* Takes ownership even if a connection change made the snapshot obsolete. */
static bool display_names_replace(CFMutableDictionaryRef names, uint64_t revision)
{
    pthread_mutex_lock(&display_names_lock);
    bool current = names && revision == display_names_revision;
    if (current) {
        CFMutableDictionaryRef retired = display_names;
        display_names = names;
        names = retired;
        display_names_pending = false;
    }
    pthread_mutex_unlock(&display_names_lock);
    if (names) CFRelease(names);
    return current;
}

static bool display_names_revision_is_current(uint64_t revision)
{
    pthread_mutex_lock(&display_names_lock);
    bool current = revision == display_names_revision;
    pthread_mutex_unlock(&display_names_lock);
    return current;
}

static CF_RETURNS_RETAINED CFStringRef display_names_active_uuid(uint32_t did)
{
    return CGDisplayIsActive(did) ? display_uuid(did) : NULL;
}

struct display_previous_name
{
    CFStringRef uuid;
    CFStringRef name;
};

static void display_names_find_uuid(__unused const void *key, const void *value, void *context)
{
    struct display_previous_name *previous = context;
    CFArrayRef entry = value;
    if (CFStringCompare(CFArrayGetValueAtIndex(entry, 0), previous->uuid,
                        kCFCompareCaseInsensitive) == kCFCompareEqualTo) {
        previous->name = CFArrayGetValueAtIndex(entry, 1);
    }
}

/* A screen-parameters notification can be unrelated to the CG reconfiguration.
 * A reused ID must not lend its old name to a different physical display. */
static bool display_names_ambiguous(uint32_t did, CFStringRef uuid, CFStringRef name)
{
    pthread_mutex_lock(&display_names_lock);
    CFArrayRef old = display_names ? CFDictionaryGetValue(display_names, (void *)(uintptr_t) did) : NULL;
    struct display_previous_name previous = { .uuid = uuid };
    if (display_names) CFDictionaryApplyFunction(display_names, display_names_find_uuid, &previous);
    /* Even a return to the original DID can race an intervening AppKit
     * snapshot. Validate known names by UUID, not by the current DID. */
    bool ambiguous = previous.name ? !CFEqual(previous.name, name) : old != NULL;
    pthread_mutex_unlock(&display_names_lock);
    return ambiguous;
}

static bool display_names_sample(uint64_t revision, bool *complete,
                                 NSArray *screens, int expected,
                                 CFStringRef (*copy_active_uuid)(uint32_t))
{
    *complete = false;
    if (![NSThread isMainThread] || !display_names_revision_is_current(revision)) return false;
    CFMutableDictionaryRef names = CFDictionaryCreateMutable(NULL, 0, NULL, &kCFTypeDictionaryValueCallBacks);
    if (!names) return false;
    for (NSScreen *screen in screens) {
        uint32_t did = workspace_screen_display_id(screen);
        if (!did) continue;
        CFStringRef uuid = copy_active_uuid(did);
        if (!uuid) continue;
        NSString *name = [screen localizedName];
        if (display_names_ambiguous(did, uuid, name.length ? (CFStringRef) name : CFSTR(""))) {
            CFRelease(uuid);
            CFRelease(names);
            return false;
        }
        /* An empty value marks an observed display with no localized name. */
        CFStringRef copy = name.length ? CFStringCreateCopy(NULL, (CFStringRef) name) : CFRetain(CFSTR(""));
        const void *values[] = { uuid, copy };
        CFArrayRef entry = copy ? CFArrayCreate(NULL, values, array_count(values), &kCFTypeArrayCallBacks) : NULL;
        if (copy) CFRelease(copy);
        CFRelease(uuid);
        if (!entry) {
            CFRelease(names);
            return false;
        }
        CFDictionarySetValue(names, (void *)(uintptr_t) did, entry);
        CFRelease(entry);
    }
    *complete = expected > 0 && CFDictionaryGetCount(names) == expected;
    if (!*complete) {
        // A partial publication could erase the previous DID-to-UUID binding.
        CFRelease(names);
        return false;
    }
    return display_names_replace(names, revision);
}

static bool display_names_refresh(uint64_t revision, bool *complete)
{
    *complete = false;
    if (![NSThread isMainThread]) return false;
    return display_names_sample(revision, complete, [NSScreen screens], display_manager_active_display_count(),
                                display_names_active_uuid);
}

static uint64_t display_names_invalidate(void)
{
    pthread_mutex_lock(&display_names_lock);
    uint64_t revision = ++display_names_revision;
    display_names_pending = true;
    pthread_mutex_unlock(&display_names_lock);
    return revision;
}

void display_names_initialize(void)
{
    /* Seed names on the main thread before the bootstrap worker can need them. */
    bool complete;
    display_names_refresh(display_names_invalidate(), &complete);
}

static void display_names_refresh_and_reconcile(uint64_t revision, unsigned retry)
{
    bool complete;
    bool published = display_names_refresh(revision, &complete);
    if (!display_names_revision_is_current(revision)) return;
    /* Reconfiguration also invalidates numeric label bindings, even if the
     * name refresh failed or the running configuration does not use names. */
    if (published || !retry) declarative_configuration_request_display_reconcile();
    if (!complete && retry < 3) {
        /* AppKit can lag CG. Retry a bounded number of times per reconfiguration. */
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, INT64_C(50) * NSEC_PER_MSEC << retry),
                       dispatch_get_main_queue(), ^{ display_names_refresh_and_reconcile(revision, retry + 1); });
    }
}

static void display_names_schedule_refresh(void)
{
    uint64_t revision = display_names_invalidate();
    dispatch_async(dispatch_get_main_queue(), ^{ display_names_refresh_and_reconcile(revision, 0); });
}

static void display_names_observe(void)
{
    [[NSNotificationCenter defaultCenter] addObserverForName:NSApplicationDidChangeScreenParametersNotification
                                                     object:nil queue:nil
                                                 usingBlock:^(__unused NSNotification *notification) {
        display_names_schedule_refresh();
    }];
    display_names_schedule_refresh();
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-parameter"
static DISPLAY_EVENT_HANDLER(display_handler)
{
    if (flags & kCGDisplayBeginConfigurationFlag) {
        display_names_invalidate();
        return;
    }
    // Any post-change callback can complete a pending configuration, even
    // if only the main display or geometry changed.
    display_names_schedule_refresh();
    if (flags & kCGDisplayAddFlag) {
        event_loop_post(&g_event_loop, DISPLAY_ADDED, (void *)(intptr_t) did, 0);
    } else if (flags & kCGDisplayRemoveFlag) {
        event_loop_post(&g_event_loop, DISPLAY_REMOVED, (void *)(intptr_t) did, 0);
    } else if (flags & kCGDisplayMovedFlag) {
        event_loop_post(&g_event_loop, DISPLAY_MOVED, (void *)(intptr_t) did, 0);
    } else if (flags & (kCGDisplayDesktopShapeChangedFlag | kCGDisplaySetModeFlag)) {
        event_loop_post(&g_event_loop, DISPLAY_RESIZED, (void *)(intptr_t) did, 0);
    } else if (flags & kCGDisplaySetMainFlag) {
        declarative_configuration_request_display_reconcile();
    }
}
#pragma clang diagnostic pop

void display_serialize(FILE *rsp, uint32_t did, uint64_t flags)
{
    TIME_FUNCTION;

    if (flags == 0x0) flags |= ~flags;

    bool did_output = false;
    fprintf(rsp, "{\n");

    if (flags & DISPLAY_PROPERTY_ID) {
        fprintf(rsp, "\t\"id\":%" PRIu32, did);
        did_output = true;
    }

    if (flags & DISPLAY_PROPERTY_UUID) {
        if (did_output) fprintf(rsp, ",\n");

        char *uuid = NULL;
        CFStringRef uuid_ref = display_uuid(did);
        if (uuid_ref) {
            uuid = ts_cfstring_copy(uuid_ref);
            CFRelease(uuid_ref);
        }

        fprintf(rsp, "\t\"uuid\":\"%s\"", uuid ? uuid : "<unknown>");
        did_output = true;
    }

    if (flags & DISPLAY_PROPERTY_INDEX) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"index\":%d", display_manager_display_id_arrangement(did));
        did_output = true;
    }

    if (flags & DISPLAY_PROPERTY_LABEL) {
        if (did_output) fprintf(rsp, ",\n");

        struct display_label *display_label = display_manager_get_label_for_display(&g_display_manager, did);
        char *label = display_label ? display_label->label : NULL;
        char *escaped_label = label ? ts_string_escape(label) : NULL;
        fprintf(rsp, "\t\"label\":\"%s\"", escaped_label ? escaped_label : label ? label : "");
        did_output = true;
    }

    if (flags & DISPLAY_PROPERTY_FRAME) {
        if (did_output) fprintf(rsp, ",\n");

        CGRect frame = display_bounds_platform_display_bounds(did);
        fprintf(rsp, "\t\"frame\":{\n\t\t\"x\":%.4f,\n\t\t\"y\":%.4f,\n\t\t\"w\":%.4f,\n\t\t\"h\":%.4f\n\t}", frame.origin.x, frame.origin.y, frame.size.width, frame.size.height);
        did_output = true;
    }

    if (flags & DISPLAY_PROPERTY_VISIBLE_FRAME) {
        if (did_output) fprintf(rsp, ",\n");

        CGRect frame = display_bounds_platform_visible_frame(did);
        fprintf(rsp, "\t\"visible-frame\":{\n\t\t\"x\":%.4f,\n\t\t\"y\":%.4f,\n\t\t\"w\":%.4f,\n\t\t\"h\":%.4f\n\t}", frame.origin.x, frame.origin.y, frame.size.width, frame.size.height);
        did_output = true;
    }

    if (flags & DISPLAY_PROPERTY_SPACES) {
        if (did_output) fprintf(rsp, ",\n");

        int count;
        uint64_t *space_list = display_space_list(did, &count);
        if (!space_list || count <= 0) workspace_capture_incomplete();

        fprintf(rsp, "\t\"spaces\":[");
        if (space_list && count > 0) {
            int first_mci = space_manager_mission_control_index(space_list[0]);
            if (first_mci <= 0) workspace_capture_incomplete();
            for (int i = 0; i < count; ++i) {
                if (i < count - 1) {
                    fprintf(rsp, "%d, ", first_mci + i);
                } else {
                    fprintf(rsp, "%d", first_mci + i);
                }
            }
        }
        fprintf(rsp, "]");
        did_output = true;
    }

    if (flags & DISPLAY_PROPERTY_HAS_FOCUS) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"has-focus\":%s", json_bool(did == g_display_manager.current_display_id));
    }

    fprintf(rsp, "\n}");
}

inline CF_RETURNS_RETAINED CFStringRef display_uuid(uint32_t did)
{
    CFUUIDRef uuid_ref = CGDisplayCreateUUIDFromDisplayID(did);
    if (!uuid_ref) return NULL;

    CFStringRef uuid_str = CFUUIDCreateString(NULL, uuid_ref);
    CFRelease(uuid_ref);

    return uuid_str;
}

inline uint32_t display_id(CFStringRef uuid)
{
    if (!cf_is_type(uuid, CFStringGetTypeID())) return 0;
    CFUUIDRef uuid_ref = CFUUIDCreateFromString(NULL, uuid);
    if (!uuid_ref) return 0;

    uint32_t did = CGDisplayGetDisplayIDFromUUID(uuid_ref);
    CFRelease(uuid_ref);

    return did;
}

static CGRect display_bounds_apply_constraints(CGRect frame, uint32_t did, uint32_t main_did,
                                                int external_bar_mode,
                                                int external_top_padding, int external_bottom_padding,
                                                bool menu_bar_hidden, int notch_height, CGRect menu,
                                                bool dock_hidden, bool dock_display, int dock_orientation,
                                                CGRect dock)
{
    int effective_ext_top_padding = 0;
    bool external_bar_applies = (external_bar_mode == EXTERNAL_BAR_MAIN && did == main_did) ||
                                external_bar_mode == EXTERNAL_BAR_ALL;
    if (external_bar_applies) {
        effective_ext_top_padding = external_top_padding;
        frame.origin.y += effective_ext_top_padding;
        frame.size.height -= effective_ext_top_padding;
        frame.size.height -= external_bottom_padding;
    }

    if (menu_bar_hidden) {
        if (notch_height > effective_ext_top_padding) {
            CGFloat notch_adjustment = (CGFloat) notch_height - (CGFloat) effective_ext_top_padding;
            frame.origin.y += notch_adjustment;
            frame.size.height -= notch_adjustment;
        }
    } else {
        frame.origin.y += menu.size.height;
        frame.size.height -= menu.size.height;
    }

    if (!dock_hidden && dock_display) {
        switch (dock_orientation) {
        case DOCK_ORIENTATION_LEFT: {
            frame.origin.x += dock.size.width;
            frame.size.width -= dock.size.width;
        } break;
        case DOCK_ORIENTATION_RIGHT: {
            frame.size.width -= dock.size.width;
        } break;
        case DOCK_ORIENTATION_BOTTOM: {
            frame.size.height -= dock.size.height;
        } break;
        }
    }
    return frame;
}

#ifdef TESTS
struct display_bounds_platform_ops
{
    CGRect (*display_bounds)(uint32_t did, void *context);
    CGRect (*visible_frame)(uint32_t did, CGRect display_bounds, void *context);
    uint32_t (*main_display_id)(void *context);
    bool (*menu_bar_hidden)(void *context);
    int (*notch_height)(uint32_t did, void *context);
    CGRect (*menu_bar_rect)(uint32_t did, void *context);
    bool (*dock_hidden)(void *context);
    uint32_t (*dock_display_id)(void *context);
    int (*dock_orientation)(void *context);
    CGRect (*dock_rect)(void *context);
    void *context;
};
static struct display_bounds_platform_ops display_bounds_test_ops;
#endif

static CGRect display_bounds_platform_display_bounds(uint32_t did)
{
#ifdef TESTS
    if (display_bounds_test_ops.display_bounds) return display_bounds_test_ops.display_bounds(did, display_bounds_test_ops.context);
#endif
    return CGDisplayBounds(did);
}

static CGRect display_bounds_platform_visible_frame(uint32_t did)
{
    CGRect display_bounds = display_bounds_platform_display_bounds(did);
#ifdef TESTS
    if (display_bounds_test_ops.visible_frame) return display_bounds_test_ops.visible_frame(did, display_bounds, display_bounds_test_ops.context);
#endif
    return workspace_display_visible_frame(did, display_bounds);
}

static uint32_t display_bounds_platform_main_display_id(void)
{
#ifdef TESTS
    if (display_bounds_test_ops.main_display_id) return display_bounds_test_ops.main_display_id(display_bounds_test_ops.context);
#endif
    return display_manager_main_display_id();
}

static bool display_bounds_platform_menu_bar_hidden(void)
{
#ifdef TESTS
    if (display_bounds_test_ops.menu_bar_hidden) return display_bounds_test_ops.menu_bar_hidden(display_bounds_test_ops.context);
#endif
    return display_manager_menu_bar_hidden();
}

static int display_bounds_platform_notch_height(uint32_t did)
{
#ifdef TESTS
    if (display_bounds_test_ops.notch_height) return display_bounds_test_ops.notch_height(did, display_bounds_test_ops.context);
#endif
    return workspace_display_notch_height(did);
}

static CGRect display_bounds_platform_menu_bar_rect(uint32_t did)
{
#ifdef TESTS
    if (display_bounds_test_ops.menu_bar_rect) return display_bounds_test_ops.menu_bar_rect(did, display_bounds_test_ops.context);
#endif
    return display_manager_menu_bar_rect(did);
}

static bool display_bounds_platform_dock_hidden(void)
{
#ifdef TESTS
    if (display_bounds_test_ops.dock_hidden) return display_bounds_test_ops.dock_hidden(display_bounds_test_ops.context);
#endif
    return display_manager_dock_hidden();
}

static uint32_t display_bounds_platform_dock_display_id(void)
{
#ifdef TESTS
    if (display_bounds_test_ops.dock_display_id) return display_bounds_test_ops.dock_display_id(display_bounds_test_ops.context);
#endif
    return display_manager_dock_display_id();
}

static int display_bounds_platform_dock_orientation(void)
{
#ifdef TESTS
    if (display_bounds_test_ops.dock_orientation) return display_bounds_test_ops.dock_orientation(display_bounds_test_ops.context);
#endif
    return display_manager_dock_orientation();
}

static CGRect display_bounds_platform_dock_rect(void)
{
#ifdef TESTS
    if (display_bounds_test_ops.dock_rect) return display_bounds_test_ops.dock_rect(display_bounds_test_ops.context);
#endif
    return display_manager_dock_rect();
}

CGRect display_bounds_constrained_with_external_bar(uint32_t did, int mode, int top_padding, int bottom_padding)
{
    uint32_t main_did = mode == EXTERNAL_BAR_MAIN ? display_bounds_platform_main_display_id() : 0;
    bool menu_bar_hidden = display_bounds_platform_menu_bar_hidden();
    bool dock_hidden = display_bounds_platform_dock_hidden();
    bool dock_display = !dock_hidden && did == display_bounds_platform_dock_display_id();
    return display_bounds_apply_constraints(display_bounds_platform_display_bounds(did), did, main_did, mode,
                                            top_padding, bottom_padding,
                                            menu_bar_hidden,
                                            menu_bar_hidden ? display_bounds_platform_notch_height(did) : 0,
                                            menu_bar_hidden ? CGRectZero : display_bounds_platform_menu_bar_rect(did),
                                            dock_hidden, dock_display,
                                            dock_display ? display_bounds_platform_dock_orientation() : 0,
                                            dock_display ? display_bounds_platform_dock_rect() : CGRectZero);
}

CGRect display_bounds_constrained(uint32_t did, bool ignore_external_bar)
{
    return display_bounds_constrained_with_external_bar(did,
                                                        ignore_external_bar ? EXTERNAL_BAR_OFF : g_display_manager.mode,
                                                        g_display_manager.top_padding,
                                                        g_display_manager.bottom_padding);
}

CGPoint display_center(uint32_t did)
{
    CGRect bounds = CGDisplayBounds(did);
    return (CGPoint) { bounds.origin.x + bounds.size.width/2, bounds.origin.y + bounds.size.height/2 };
}

inline uint64_t display_space_id(uint32_t did)
{
    CFStringRef uuid = display_uuid(did);
    if (!uuid) return 0;

    uint64_t sid = SLSManagedDisplayGetCurrentSpace(g_connection, uuid);
    CFRelease(uuid);

    return sid;
}

static uint64_t *display_space_list_from_spaces(CFArrayRef spaces, int *count)
{
    if (count) *count = 0;
    if (!count || !cf_is_type(spaces, CFArrayGetTypeID())) return NULL;

    int valid_count = 0;
    if (!managed_space_count_valid_checked(spaces, &valid_count)) return NULL;
    if (!valid_count || valid_count != CFArrayGetCount(spaces)) workspace_capture_incomplete();
    uint64_t *result = ts_alloc_list(uint64_t, valid_count);
    if (result) *count = managed_space_copy_valid(spaces, result);
    return result;
}

uint64_t *display_space_list_with_topology(uint32_t did, CFArrayRef topology, int *count)
{
    if (count) *count = 0;
    if (!count || !topology) return NULL;

    CFStringRef uuid = display_uuid(did);
    if (!uuid) return NULL;

    CFArrayRef spaces = managed_space_spaces_for_display(topology, uuid);
    uint64_t *result = display_space_list_from_spaces(spaces, count);
    CFRelease(uuid);
    return result;
}

uint64_t *display_space_list(uint32_t did, int *count)
{
    if (count) *count = 0;
    if (!count) return NULL;

    CFStringRef uuid = display_uuid(did);
    if (!uuid) return NULL;

    uint64_t *result = NULL;
    CFArrayRef topology = SLSCopyManagedDisplaySpaces(g_connection);
    if (topology) {
        CFArrayRef spaces = managed_space_spaces_for_display(topology, uuid);
        result = display_space_list_from_spaces(spaces, count);
        CFRelease(topology);
    }
    CFRelease(uuid);
    return result;
}
