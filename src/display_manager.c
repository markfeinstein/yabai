extern struct display_manager g_display_manager;
extern struct window_manager g_window_manager;
extern int g_connection;

bool display_manager_query_displays(FILE *rsp, uint64_t flags)
{
    TIME_FUNCTION;

    int count;
    uint32_t *display_list = display_manager_active_display_list(&count);
    if (!display_list) return false;

    fprintf(rsp, "[");
    for (int i = 0; i < count; ++i) {
        if (i) fprintf(rsp, ",");
        display_serialize(rsp, display_list[i], flags);
    }
    fprintf(rsp, "]\n");

    return true;
}

bool display_manager_read_uuid_string(uint32_t did, char value[DISPLAY_UUID_STRING_CAPACITY])
{
    value[0] = '\0';
    CFStringRef uuid = did ? display_uuid(did) : NULL;
    if (!uuid) return false;
    bool copied = CFStringGetCString(uuid, value, DISPLAY_UUID_STRING_CAPACITY, kCFStringEncodingUTF8);
    CFRelease(uuid);
    if (!copied) value[0] = '\0';
    return value[0] != '\0';
}

static void display_manager_copy_uuid_string(char dest[DISPLAY_UUID_STRING_CAPACITY], const char *source)
{
    if (!source || strlcpy(dest, source, DISPLAY_UUID_STRING_CAPACITY) >= DISPLAY_UUID_STRING_CAPACITY) dest[0] = '\0';
}

void display_manager_set_focus_state(struct display_manager *dm, uint32_t current_did, const char *current_uuid,
                                     uint32_t last_did, const char *last_uuid)
{
    dm->current_display_id = current_did;
    dm->last_display_id = last_did;
    display_manager_copy_uuid_string(dm->current_display_uuid, current_uuid);
    display_manager_copy_uuid_string(dm->last_display_uuid, last_uuid);
}

static bool display_manager_label_is_current(const struct display_label *label)
{
    char uuid[DISPLAY_UUID_STRING_CAPACITY];
    return display_manager_read_uuid_string(label->did, uuid) && string_equals(label->uuid, uuid);
}

bool display_manager_labels_need_remap(const struct display_manager *dm, uint32_t removed_did)
{
    for (int i = 0; i < buf_len(dm->labels); ++i) {
        const struct display_label *label = &dm->labels[i];
        if (label->did == removed_did || !display_manager_label_is_current(label)) return true;
    }
    return false;
}

struct display_label *display_manager_get_label_for_display(struct display_manager *dm, uint32_t did)
{
    for (int i = 0; i < buf_len(dm->labels); ++i) {
        struct display_label *display_label = &dm->labels[i];
        if (display_label->did == did && display_manager_label_is_current(display_label)) {
            return display_label;
        }
    }

    return NULL;
}

struct display_label *display_manager_get_display_for_label(struct display_manager *dm, char *label)
{
    for (int i = 0; i < buf_len(dm->labels); ++i) {
        struct display_label *display_label = &dm->labels[i];
        if (string_equals(label, display_label->label) && display_manager_label_is_current(display_label)) {
            return display_label;
        }
    }

    return NULL;
}

bool display_manager_remove_label_for_display(struct display_manager *dm, uint32_t did)
{
    for (int i = 0; i < buf_len(dm->labels); ++i) {
        struct display_label *display_label = &dm->labels[i];
        if (display_label->did == did && display_manager_label_is_current(display_label)) {
            free(display_label->label);
            buf_del(dm->labels, i);
            return true;
        }
    }

    return false;
}

static bool display_manager_labels_overlap(const struct display_label *a, const struct display_label *b)
{
    return string_equals(a->label, b->label) || string_equals(a->uuid, b->uuid);
}

bool display_manager_set_label_for_display(struct display_manager *dm, uint32_t did, char *label)
{
    /* A numeric display ID can be reused after detach. Do not bind an
     * imperative label if its physical display cannot be identified. */
    struct display_label replacement = { .did = did, .label = label };
    if (!display_manager_read_uuid_string(did, replacement.uuid)) return false;

    bool replaces_existing = false;
    for (int i = 0; i < buf_len(dm->labels); ++i) {
        if (display_manager_labels_overlap(&dm->labels[i], &replacement)) {
            replaces_existing = true;
            break;
        }
    }
    if (!replaces_existing && !buf_try_fit(dm->labels, 1)) return false;

    for (int i = buf_len(dm->labels) - 1; i >= 0; --i) {
        if (display_manager_labels_overlap(&dm->labels[i], &replacement)) {
            free(dm->labels[i].label);
            buf_del(dm->labels, i);
        }
    }
    return buf_try_push(dm->labels, replacement);
}

uint32_t display_manager_main_display_id(void)
{
    return CGMainDisplayID();
}

CFStringRef display_manager_active_display_uuid(void)
{
    return SLSCopyActiveMenuBarDisplayIdentifier(g_connection);
}

static uint32_t display_manager_display_id_for_uuid(CFStringRef uuid)
{
    return uuid && cf_is_type(uuid, CFStringGetTypeID()) ? display_id(uuid) : 0;
}

uint32_t display_manager_active_display_id(void)
{
    CFStringRef uuid = display_manager_active_display_uuid();
    if (!uuid) return 0;
    uint32_t result = display_manager_display_id_for_uuid(uuid);
    CFRelease(uuid);
    return result;
}

CFStringRef display_manager_dock_display_uuid(void)
{
    CGRect dock = display_manager_dock_rect();
    return SLSCopyBestManagedDisplayForRect(g_connection, dock);
}

uint32_t display_manager_dock_display_id(void)
{
    CFStringRef uuid = display_manager_dock_display_uuid();
    if (!uuid) return 0;

    uint32_t result = display_id(uuid);
    CFRelease(uuid);

    return result;
}

CFStringRef display_manager_point_display_uuid(CGPoint point)
{
    return SLSCopyBestManagedDisplayForPoint(g_connection, point);
}

uint32_t display_manager_point_display_id(CGPoint point)
{
    CFStringRef uuid = display_manager_point_display_uuid(point);
    if (!uuid) return 0;

    uint32_t result = display_id(uuid);
    CFRelease(uuid);

    return result;
}

static CFComparisonResult display_manager_coordinate_comparator(CFTypeRef a, CFTypeRef b, void *context)
{
    enum display_arrangement_order axis = (enum display_arrangement_order)(uintptr_t) context;

    uint32_t a_did = display_id(a);
    uint32_t b_did = display_id(b);

    CGPoint a_center = display_center(a_did);
    CGPoint b_center = display_center(b_did);

    float a_coord = axis == DISPLAY_ARRANGEMENT_ORDER_Y ? a_center.y : a_center.x;
    float b_coord = axis == DISPLAY_ARRANGEMENT_ORDER_Y ? b_center.y : b_center.x;

    if (a_coord < b_coord) return kCFCompareLessThan;
    if (a_coord > b_coord) return kCFCompareGreaterThan;

    a_coord = axis == DISPLAY_ARRANGEMENT_ORDER_Y ? a_center.x : a_center.y;
    b_coord = axis == DISPLAY_ARRANGEMENT_ORDER_Y ? b_center.x : b_center.y;

    if (a_coord < b_coord) return kCFCompareLessThan;
    if (a_coord > b_coord) return kCFCompareGreaterThan;

    return kCFCompareEqualTo;
}

static CFMutableArrayRef display_manager_copy_valid_display_uuids(CFTypeRef value, enum display_arrangement_order order)
{
    if (!cf_is_type(value, CFArrayGetTypeID())) return NULL;

    CFArrayRef displays = (CFArrayRef) value;
    CFMutableArrayRef result = YABAI_CFARRAY_CREATE_MUTABLE(NULL, CFArrayGetCount(displays),
                                                            &kCFTypeArrayCallBacks);
    if (!result) return NULL;

    for (CFIndex i = 0; i < CFArrayGetCount(displays); ++i) {
        CFTypeRef uuid = CFArrayGetValueAtIndex(displays, i);
        if (cf_is_type(uuid, CFStringGetTypeID())) CFArrayAppendValue(result, uuid);
    }

    if (order != DISPLAY_ARRANGEMENT_ORDER_DEFAULT && CFArrayGetCount(result)) {
        CFArraySortValues(result, CFRangeMake(0, CFArrayGetCount(result)), &display_manager_coordinate_comparator, (void *)(uintptr_t) order);
    }
    return result;
}

CFArrayRef display_manager_copy_ordered_display_uuids(void)
{
    CFTypeRef native_displays = SLSCopyManagedDisplays(g_connection);
    CFArrayRef displays = display_manager_copy_valid_display_uuids(native_displays, g_display_manager.order);
    if (native_displays) CFRelease(native_displays);
    return displays;
}

int display_manager_display_uuid_arrangement(CFArrayRef displays, CFStringRef uuid)
{
    if (!cf_is_type(displays, CFArrayGetTypeID()) || !cf_is_type(uuid, CFStringGetTypeID())) return 0;

    for (CFIndex i = 0; i < CFArrayGetCount(displays); ++i) {
        if (CFEqual(CFArrayGetValueAtIndex(displays, i), uuid)) {
            return i < INT_MAX ? (int) i + 1 : 0;
        }
    }
    return 0;
}

int display_manager_display_id_arrangement(uint32_t did)
{
    CFStringRef uuid = display_uuid(did);
    if (!uuid) return 0;

    CFArrayRef displays = display_manager_copy_ordered_display_uuids();
    int result = display_manager_display_uuid_arrangement(displays, uuid);
    if (displays) CFRelease(displays);
    CFRelease(uuid);
    return result;
}

static CF_RETURNS_RETAINED CFStringRef display_manager_uuid_at_index(CFArrayRef displays, int index)
{
    if (!cf_is_type(displays, CFArrayGetTypeID()) || index < 0 || index >= CFArrayGetCount(displays)) return NULL;
    CFTypeRef uuid = CFArrayGetValueAtIndex(displays, index);
    return cf_is_type(uuid, CFStringGetTypeID()) ? CFRetain(uuid) : NULL;
}

CF_RETURNS_RETAINED CFStringRef display_manager_arrangement_display_uuid(int arrangement)
{
    if (arrangement < 1) return NULL;
    CFTypeRef native_displays = SLSCopyManagedDisplays(g_connection);
    CFMutableArrayRef displays = display_manager_copy_valid_display_uuids(native_displays, g_display_manager.order);
    if (native_displays) CFRelease(native_displays);
    if (!displays) return NULL;

    CFStringRef result = display_manager_uuid_at_index(displays, arrangement - 1);
    CFRelease(displays);
    return result;
}

uint32_t display_manager_arrangement_display_id(int arrangement)
{
    CFStringRef uuid = display_manager_arrangement_display_uuid(arrangement);
    if (!uuid) return 0;

    uint32_t result = display_id(uuid);
    CFRelease(uuid);

    return result;
}

uint32_t display_manager_cursor_display_id(void)
{
    CGPoint cursor;
    SLSGetCurrentCursorLocation(g_connection, &cursor);
    return display_manager_point_display_id(cursor);
}

uint32_t display_manager_prev_display_id(uint32_t did)
{
    int arrangement = display_manager_display_id_arrangement(did);
    if (arrangement <= 1) return 0;

    return display_manager_arrangement_display_id(arrangement - 1);
}

uint32_t display_manager_next_display_id(uint32_t did)
{
    int arrangement = display_manager_display_id_arrangement(did);
    if (arrangement >= display_manager_active_display_count()) return 0;

    return display_manager_arrangement_display_id(arrangement + 1);
}

uint32_t display_manager_first_display_id(void)
{
    return display_manager_arrangement_display_id(1);
}

uint32_t display_manager_last_display_id(void)
{
    int arrangement = display_manager_active_display_count();
    return display_manager_arrangement_display_id(arrangement);
}

uint32_t display_manager_find_closest_display_in_direction(uint32_t source_did, int direction)
{
    int display_count;
    uint32_t *display_list = display_manager_active_display_list(&display_count);
    if (!display_list) return 0;

    uint32_t best_did = 0;
    int best_distance = INT_MAX;

    struct area source_area = area_from_cgrect(CGDisplayBounds(source_did));
    CGPoint source_area_max = area_max_point(source_area);

    for (int i = 0; i < display_count; ++i) {
        uint32_t did = display_list[i];
        if (did == source_did) continue;

        struct area target_area = area_from_cgrect(CGDisplayBounds(did));
        CGPoint target_area_max = area_max_point(target_area);

        if (area_is_in_direction(&source_area, source_area_max, &target_area, target_area_max, direction)) {
            int distance = area_distance_in_direction(&source_area, source_area_max, &target_area, target_area_max, direction);
            if (distance < best_distance) {
                best_did = did;
                best_distance = distance;
            }
        }
    }

    return best_did;
}

bool display_manager_menu_bar_hidden(void)
{
    int status = 0;
    SLSGetMenuBarAutohideEnabled(g_connection, &status);
    return status;
}

CGRect display_manager_menu_bar_rect(uint32_t did)
{
    CGRect bounds = {0};

    //
    // NOTE(asmvik): SLSGetRevealedMenuBarBounds is broken on Apple Silicon,
    // but we expected it to return the full display bounds along with the menubar
    // height. Combine this information ourselves using two separate functions..
    //

    uint32_t height = 0;
    SLSGetDisplayMenubarHeight(did, &height);

    bounds = CGDisplayBounds(did);
    bounds.size.height = height;

    //
    // NOTE(asmvik): Height needs to be offset by 1 because that is the actual
    // position on the screen that windows can be positioned at..
    //

    bounds.size.height += 1;
    return bounds;
}

bool display_manager_dock_hidden(void)
{
    return CoreDockGetAutoHideEnabled();
}

int display_manager_dock_orientation(void)
{
    int pinning = 0;
    int orientation = 0;
    CoreDockGetOrientationAndPinning(&orientation, &pinning);
    return orientation;
}

CGRect display_manager_dock_rect(void)
{
    int reason = 0;
    CGRect bounds = {0};
    SLSGetDockRectWithReason(g_connection, &bounds, &reason);
    return bounds;
}

#ifdef TESTS
static display_manager_active_display_list_fn display_manager_active_display_list_call = CGGetActiveDisplayList;

void display_manager_test_set_active_display_list_fn(display_manager_active_display_list_fn fn)
{
    display_manager_active_display_list_call = fn ? fn : CGGetActiveDisplayList;
}
#else
#define display_manager_active_display_list_call CGGetActiveDisplayList
#endif

int display_manager_active_display_count(void)
{
    uint32_t count = 0;
    if (display_manager_active_display_list_call(0, NULL, &count) != kCGErrorSuccess || count > INT_MAX) return 0;
    return (int) count;
}

uint32_t *display_manager_active_display_list(int *count)
{
    if (count) *count = 0;
    if (!count) return NULL;

    uint32_t capacity = 0;
    if (display_manager_active_display_list_call(0, NULL, &capacity) != kCGErrorSuccess ||
        capacity == 0 || capacity > INT_MAX) {
        return NULL;
    }

    uint32_t expected_count = capacity;
    uint32_t fill_capacity = expected_count + 1;
    uint32_t *result = ts_alloc_list_checked(uint32_t, fill_capacity);
    if (!result) return NULL;

    uint32_t observed_count = 0;
    if (display_manager_active_display_list_call(fill_capacity, result, &observed_count) != kCGErrorSuccess ||
        observed_count != expected_count) {
        return NULL;
    }

    *count = (int) observed_count;
    return result;
}

static AXUIElementRef display_manager_find_element_at_point(CGPoint point)
{
    AXUIElementRef element_ref = NULL;
    AXUIElementCopyElementAtPosition(g_window_manager.system_element, point.x, point.y, &element_ref);
    if (!element_ref) return NULL;

    CFTypeRef role = NULL;
    AXUIElementCopyAttributeValue(element_ref, kAXRoleAttribute, &role);
    if (!role) {
        CFRelease(element_ref);
        return NULL;
    }

    if (CFEqual(role, kAXWindowRole)) {
        CFRelease(role);
        return element_ref;
    }

    CFTypeRef window_ref = NULL;
    AXUIElementCopyAttributeValue(element_ref, kAXWindowAttribute, &window_ref);
    CFRelease(element_ref);
    CFRelease(role);
    return window_ref;
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
uint32_t display_manager_focus_display_with_window_at_point(CGPoint point)
{
    int element_connection = 0;
    ProcessSerialNumber element_psn = {0};

    AXUIElementRef element_ref = display_manager_find_element_at_point(point);
    if (!element_ref) goto out;

    uint32_t element_id = ax_window_id(element_ref);
    if (!element_id) goto err_ref;

    if (SLSGetWindowOwner(g_connection, element_id, &element_connection) != kCGErrorSuccess ||
        SLSGetConnectionPSN(element_connection, &element_psn) != kCGErrorSuccess) goto err_ref;
    window_manager_focus_window_with_raise(&element_psn, element_id, element_ref);
    CFRelease(element_ref);
    return element_id;

err_ref:
    CFRelease(element_ref);
out:
    return 0;
}
#pragma clang diagnostic pop

void display_manager_set_active_display_id(uint32_t did)
{
    CFStringRef uuid = display_uuid(did);
    if (!uuid) return;
    SLSSetActiveMenuBarDisplayIdentifier(g_connection, uuid, uuid);
    CFRelease(uuid);
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
void display_manager_focus_display(uint32_t did, uint64_t sid)
{
    struct window *window = window_manager_find_window_on_space_by_rank_filtering_window(&g_window_manager, sid, 1, 0);
    if (window) {
        window_manager_focus_window_with_raise(&window->application->psn, window->id, window->ref);
        window_manager_center_mouse(&g_window_manager, window);
        display_manager_set_active_display_id(did);
    } else {
        CGPoint point = display_center(did);
        CGWarpMouseCursorPosition(point);
        display_manager_set_active_display_id(did);

        if (space_manager_active_space() != display_space_id(did)) {
            CGPostMouseEvent(point, false, 1, true);
            CGPostMouseEvent(point, false, 1, false);
        }
    }
}
#pragma clang diagnostic pop

enum space_op_error display_manager_focus_space(uint32_t did, uint64_t sid)
{
    bool is_in_mc = mission_control_is_active();
    if (is_in_mc) return SPACE_OP_ERROR_IN_MISSION_CONTROL;

    uint32_t space_did = space_display_id(sid);
    if (space_did != did) return SPACE_OP_ERROR_SAME_DISPLAY;

    return scripting_addition_focus_space(sid) ? SPACE_OP_ERROR_SUCCESS : SPACE_OP_ERROR_SCRIPTING_ADDITION;
}

bool display_manager_observe(void)
{
    if (CGDisplayRegisterReconfigurationCallback(display_handler, NULL) != kCGErrorSuccess) return false;
    display_names_observe();
    return true;
}

bool display_manager_begin(struct display_manager *dm)
{
    uint32_t did = display_manager_active_display_id();
    char uuid[DISPLAY_UUID_STRING_CAPACITY];
    display_manager_read_uuid_string(did, uuid);
    display_manager_set_focus_state(dm, did, uuid, did, uuid);
    dm->order = DISPLAY_ARRANGEMENT_ORDER_DEFAULT;
    dm->mode = EXTERNAL_BAR_OFF;
    dm->top_padding = 0;
    dm->bottom_padding = 0;
    return display_manager_observe();
}
