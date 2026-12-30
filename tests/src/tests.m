#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <errno.h>
#include <stdio.h>
#include <unistd.h>
#include <ApplicationServices/ApplicationServices.h>
#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <ColorSync/ColorSyncDevice.h>
#include "../runner.h"

unsigned char __src_osax_payload[1];
unsigned int __src_osax_payload_len;
unsigned char __src_osax_loader[1];
unsigned int __src_osax_loader_len;

static bool g_event_queue_test_fail_allocation;
static void *event_queue_test_allocate(size_t size)
{
    return g_event_queue_test_fail_allocation ? NULL : malloc(size);
}

#define EVENT_QUEUE_ALLOCATE(size) event_queue_test_allocate(size)
static bool g_daemon_response_test_fail_allocate;
static bool g_daemon_response_test_fail_realloc;
static bool g_daemon_response_test_fail_funopen;
static size_t g_daemon_response_test_last_allocation;
static size_t g_daemon_response_test_last_reallocation;
static void *daemon_response_test_allocate(size_t size)
{
    g_daemon_response_test_last_allocation = size;
    return g_daemon_response_test_fail_allocate ? NULL : malloc(size);
}
static void *daemon_response_test_realloc(void *bytes, size_t size)
{
    g_daemon_response_test_last_reallocation = size;
    return g_daemon_response_test_fail_realloc ? NULL : realloc(bytes, size);
}
static FILE *daemon_response_test_funopen(const void *cookie,
                                          int (*writefn)(void *, const char *, int),
                                          fpos_t (*seekfn)(void *, fpos_t, int))
{
    if (g_daemon_response_test_fail_funopen) {
        errno = ENOMEM;
        return NULL;
    }
    return funopen(cookie, NULL, writefn, seekfn, NULL);
}
#define DAEMON_RESPONSE_ALLOCATE(size) daemon_response_test_allocate(size)
#define DAEMON_RESPONSE_REALLOC(bytes, size) daemon_response_test_realloc((bytes), (size))
#define DAEMON_RESPONSE_FUNOPEN(cookie, writefn, seekfn) daemon_response_test_funopen((cookie), (writefn), (seekfn))

static bool g_test_buffer_realloc_fail;
static void *test_buffer_realloc(void *pointer, size_t size)
{
    return g_test_buffer_realloc_fail ? NULL : realloc(pointer, size);
}
#define BUFFER_REALLOC(pointer, size) test_buffer_realloc((pointer), (size))

static bool g_test_cfarray_create_mutable_fail;
static bool g_test_cfdictionary_create_fail;
static int g_test_cfnumber_create_fail_after = -1;
static int g_test_cfnumber_create_calls;

static CFMutableArrayRef test_cfarray_create_mutable(CFAllocatorRef allocator, CFIndex capacity,
                                                     const CFArrayCallBacks *callbacks)
{
    return g_test_cfarray_create_mutable_fail ? NULL : CFArrayCreateMutable(allocator, capacity, callbacks);
}

static CFDictionaryRef test_cfdictionary_create(CFAllocatorRef allocator, const void **keys,
                                                const void **values, CFIndex count,
                                                const CFDictionaryKeyCallBacks *key_callbacks,
                                                const CFDictionaryValueCallBacks *value_callbacks)
{
    return g_test_cfdictionary_create_fail ? NULL :
           CFDictionaryCreate(allocator, keys, values, count, key_callbacks, value_callbacks);
}

static CFNumberRef test_cfnumber_create(CFAllocatorRef allocator, CFNumberType type, const void *value)
{
    if (g_test_cfnumber_create_fail_after >= 0 &&
        g_test_cfnumber_create_calls++ == g_test_cfnumber_create_fail_after) return NULL;
    return CFNumberCreate(allocator, type, value);
}

#define YABAI_CFARRAY_CREATE_MUTABLE test_cfarray_create_mutable
#define YABAI_CFDICTIONARY_CREATE test_cfdictionary_create
#define YABAI_CFNUMBER_CREATE test_cfnumber_create

static const char *g_test_runtime_home_override;
static uid_t g_test_runtime_effective_uid = (uid_t) -1;
static uid_t test_runtime_effective_uid(void)
{
    return g_test_runtime_effective_uid == (uid_t) -1 ? geteuid() : g_test_runtime_effective_uid;
}
#define YABAI_RUNTIME_HOME_OVERRIDE g_test_runtime_home_override
#define YABAI_RUNTIME_GETEUID() test_runtime_effective_uid()

// Keep these platform calls real for legacy fixtures; fully mocked fixtures
// can substitute the native boundary.
extern CF_RETURNS_RETAINED CFArrayRef SLSCopySpacesForWindows(int, int, CFArrayRef);
extern CF_RETURNS_RETAINED CFStringRef SLSCopyManagedDisplayForSpace(int, uint64_t);
extern CF_RETURNS_RETAINED CFStringRef SLSCopyManagedDisplayForWindow(int, uint32_t);
extern uint64_t SLSManagedDisplayGetCurrentSpace(int, CFStringRef);
extern int SLSSpaceGetType(int, uint64_t);
extern CF_RETURNS_RETAINED CFTypeRef SLSWindowQueryWindows(int, CFArrayRef, int);

struct test_space_platform_ops
{
    CFArrayRef (*copy_window_spaces)(int, int, CFArrayRef);
    CFStringRef (*copy_space_display)(int, uint64_t);
    CFStringRef (*copy_window_display)(int, uint32_t);
    uint64_t (*get_current_space)(int, CFStringRef);
    int (*space_type)(int, uint64_t);
    CFTypeRef (*query_windows)(int, CFArrayRef, int);
    CGDirectDisplayID (*get_display_id)(CFUUIDRef);
    CFUUIDRef (*copy_display_uuid)(CGDirectDisplayID);
};

static struct test_space_platform_ops test_space_platform;

CF_RETURNS_RETAINED CFArrayRef test_copy_window_spaces(int cid, int selector, CFArrayRef windows)
{
    return test_space_platform.copy_window_spaces
        ? test_space_platform.copy_window_spaces(cid, selector, windows)
        : SLSCopySpacesForWindows(cid, selector, windows);
}

CF_RETURNS_RETAINED CFStringRef test_copy_space_display(int cid, uint64_t sid)
{
    return test_space_platform.copy_space_display
        ? test_space_platform.copy_space_display(cid, sid) : SLSCopyManagedDisplayForSpace(cid, sid);
}

CF_RETURNS_RETAINED CFStringRef test_copy_window_display(int cid, uint32_t wid)
{
    return test_space_platform.copy_window_display
        ? test_space_platform.copy_window_display(cid, wid) : SLSCopyManagedDisplayForWindow(cid, wid);
}

uint64_t test_get_current_space(int cid, CFStringRef uuid)
{
    return test_space_platform.get_current_space
        ? test_space_platform.get_current_space(cid, uuid) : SLSManagedDisplayGetCurrentSpace(cid, uuid);
}

int test_space_type(int cid, uint64_t sid)
{
    return test_space_platform.space_type ? test_space_platform.space_type(cid, sid) : SLSSpaceGetType(cid, sid);
}

CF_RETURNS_RETAINED CFTypeRef test_query_windows(int cid, CFArrayRef windows, int count)
{
    return test_space_platform.query_windows
        ? test_space_platform.query_windows(cid, windows, count) : SLSWindowQueryWindows(cid, windows, count);
}

CGDirectDisplayID test_get_display_id(CFUUIDRef uuid)
{
    return test_space_platform.get_display_id
        ? test_space_platform.get_display_id(uuid) : CGDisplayGetDisplayIDFromUUID(uuid);
}

CF_RETURNS_RETAINED CFUUIDRef test_copy_display_uuid(CGDirectDisplayID did)
{
    return test_space_platform.copy_display_uuid
        ? test_space_platform.copy_display_uuid(did) : CGDisplayCreateUUIDFromDisplayID(did);
}

static AXError (*test_ax_copy_attribute_value)(AXUIElementRef, CFStringRef, CFTypeRef *) = AXUIElementCopyAttributeValue;
static AXError (*test_ax_is_attribute_settable)(AXUIElementRef, CFStringRef, Boolean *) = AXUIElementIsAttributeSettable;

static AXError test_copy_attribute_value(AXUIElementRef ref, CFStringRef attribute, CFTypeRef *value)
{
    return test_ax_copy_attribute_value(ref, attribute, value);
}

static AXError test_is_attribute_settable(AXUIElementRef ref, CFStringRef attribute, Boolean *settable)
{
    return test_ax_is_attribute_settable(ref, attribute, settable);
}

#define AXUIElementCopyAttributeValue test_copy_attribute_value
#define AXUIElementIsAttributeSettable test_is_attribute_settable
#define SLSCopySpacesForWindows test_copy_window_spaces
#define SLSCopyManagedDisplayForSpace test_copy_space_display
#define SLSCopyManagedDisplayForWindow test_copy_window_display
#define SLSManagedDisplayGetCurrentSpace test_get_current_space
#define SLSSpaceGetType test_space_type
#define SLSWindowQueryWindows test_query_windows
#define CGDisplayGetDisplayIDFromUUID test_get_display_id
#define CGDisplayCreateUUIDFromDisplayID test_copy_display_uuid
#include "../../src/manifest.m"
#undef AXUIElementCopyAttributeValue
#undef AXUIElementIsAttributeSettable
#undef SLSCopySpacesForWindows
#undef SLSCopyManagedDisplayForSpace
#undef SLSCopyManagedDisplayForWindow
#undef SLSManagedDisplayGetCurrentSpace
#undef SLSSpaceGetType
#undef SLSWindowQueryWindows
#undef CGDisplayGetDisplayIDFromUUID
#undef CGDisplayCreateUUIDFromDisplayID
#include "../../src/osax/message_validation.h"
#include "../../src/sa_message.h"
#undef EVENT_QUEUE_ALLOCATE

#define TEST_SIG(name) bool test_##name(void)
typedef TEST_SIG(function);

struct test_entry
{
    const char *name;
    test_function *func;
};

static struct test_entry tests[1024];
static size_t test_count;

static void test_register(const char *name, test_function *func)
{
    if (test_count == array_count(tests)) abort();
    tests[test_count++] = (struct test_entry) { name, func };
}

#define TEST_REGISTER(name) \
    static void __attribute__((constructor)) test_register_##name(void) \
    { test_register(#name, test_##name); }

struct test_restore
{
    struct test_restore *next;
    void *target;
    size_t size;
    unsigned char value[];
};

struct test_restore_stack { struct test_restore *head; };

static bool test_restore_save(struct test_restore_stack *stack, void *target, size_t size)
{
    struct test_restore *restore = malloc(sizeof(*restore) + size);
    if (!restore) return false;
    restore->next = stack->head;
    restore->target = target;
    restore->size = size;
    memcpy(restore->value, target, size);
    stack->head = restore;
    return true;
}

static bool test_restore_now(struct test_restore_stack *stack, void *target, size_t size)
{
    for (struct test_restore **slot = &stack->head; *slot; slot = &(*slot)->next) {
        struct test_restore *restore = *slot;
        if (restore->target != target || restore->size != size) continue;
        *slot = restore->next;
        memcpy(restore->target, restore->value, restore->size);
        free(restore);
        return true;
    }
    return false;
}

static void test_restore_stack_cleanup(struct test_restore_stack *stack)
{
    while (stack->head) {
        struct test_restore *restore = stack->head;
        stack->head = restore->next;
        memcpy(restore->target, restore->value, restore->size);
        free(restore);
    }
}

#define TEST_FUNC(name, ...) \
    static TEST_SIG(name); \
    TEST_REGISTER(name) \
    static TEST_SIG(name) \
    { \
        char *test_name = #name; \
        bool result = true; \
        struct test_restore_stack test_restores \
            __attribute__((cleanup(test_restore_stack_cleanup))) = {0}; \
        {__VA_ARGS__} \
        return result; \
    }
#define TEST_CHECK(r, e) do { \
    __auto_type test_actual = (r); \
    __auto_type test_expected = (e); \
    if (test_actual != (__typeof__(test_actual)) test_expected) { \
        printf("                   \e[1;33m%s\e[m\e[1;31m#%d %s == %s\e[m\n", test_name, __LINE__, #r, #e); \
        result = false; \
    } \
} while (0)

#define TEST_SAVE(target) do { \
    bool test_saved__ = test_restore_save(&test_restores, (void *) &(target), sizeof(target)); \
    TEST_CHECK(test_saved__, true); \
} while (0)

#define TEST_OVERRIDE(target, ...) do { \
    TEST_SAVE(target); \
    (target) = (__VA_ARGS__); \
} while (0)

#define TEST_RESTORE(target) do { \
    bool test_restored__ = test_restore_now(&test_restores, (void *) &(target), sizeof(target)); \
    TEST_CHECK(test_restored__, true); \
} while (0)

static bool test_temp_storage_ensure(uint64_t size);

#include "test_runner.c"
#include "area.c"
#include "display.c"
#include "window.c"
#include "workspace.c"
#include "window_constraints.c"
#include "accessibility_preferences.c"
#include "window_management_bridge.c"
#include "native_tile_diagnostic.c"
#include "../../scripts/display_cadence_diagnostic_core.c"
#include "window_corner_geometry.c"
#include "window_server_snapshot.c"
#include "window_server_tags.c"
#include "window_server_classifier.c"
#include "window_server_hit_test.c"
#include "window_server_tag_corpus.c"
#include "native_tab_event_recorder.c"
#include "space_window_inventory.c"
#include "view.c"
#include "fullscreen_slot.c"
#include "active_window_highlight.c"
#include "accordion.c"
#include "window_manager.c"
#include "process_manager.c"
#include "event_loop.c"
#include "inactive_space_launch.c"
#include "space_gesture.c"
#include "mouse_handler.c"
#include "window_ordered.c"
#include "event_queue.c"
#include "menu_bar_model.c"
TEST_REGISTER(menu_bar_model_defaults_and_zero_counts)
TEST_REGISTER(menu_bar_model_classification_cases)
TEST_REGISTER(menu_bar_model_filter_focus_identity_and_failure_metadata)
TEST_REGISTER(menu_bar_model_refocused_clone_preserves_inventory)
TEST_REGISTER(menu_bar_model_deep_copy_clone_independence_unicode_and_long_labels)
TEST_REGISTER(menu_bar_model_invalid_inputs_and_absent_focus_neutrality)
TEST_REGISTER(menu_bar_model_exact_effective_equality_and_focus_only_changes)
#include "menu_bar_manager.c"
#include "snapshot_reuse.c"
#include "message.c"
#include "layout_template_smart.c"
#include "declarative_config.c"
#include "hotkey_config.c"
#include "hotkey.c"
#include "declarative_modes.c"
#include "declarative_startup.c"
#include "declarative_runtime.c"
#include "declarative_rules.c"
#include "declarative_topology.c"
#include "declarative_install.c"
#include "declarative_reload.c"
#include "declarative_reporter.c"
#include "declarative_startup_completion.c"
#include "declarative_space.c"
#include "declarative_space_phase3a.c"
#include "declarative_space_phase3a_matrix.c"
#include "declarative_space_phase3b.c"
#include "declarative_space_phase3c.c"
#include "ffm.c"
#include "mission_control.c"
#include "message_frame.c"
#include "daemon_io.c"
#include "subscription.c"
#include "daemon_io_additional.c"
#include "daemon_io_lifecycle.c"
#include "daemon_io_concurrency.c"
#include "message_loop_accept.c"
#include "daemon_io_capacity.c"
#include "daemon_io_failures.c"
#include "daemon_identity.c"
#include "sa_message.c"
#include "deferred_convergence.c"
#include "animation_clock.c"
#include "animation_failure.c"
#include "doctor.c"
#include "config_file.c"

static bool test_temp_storage_ensure(uint64_t size)
{
    if (g_temp_storage.memory && g_temp_storage.memory != MAP_FAILED) {
        return g_temp_storage.size >= size;
    }

    memset(&g_temp_storage, 0, sizeof(g_temp_storage));
    if (!ts_init(size)) {
        memset(&g_temp_storage, 0, sizeof(g_temp_storage));
        return false;
    }

    return true;
}

static void test_table_free_and_zero(struct table *table)
{
    if (table->buckets) table_free(table);
    memset(table, 0, sizeof(*table));
}

static bool g_test_window_animations_lock_initialized;

static void test_suite_teardown(void)
{
    if (g_test_window_animations_lock_initialized) {
        pthread_mutex_destroy(&g_window_manager.window_animations_lock);
        g_test_window_animations_lock_initialized = false;
    }

    test_table_free_and_zero(&g_window_manager.window);
    test_table_free_and_zero(&g_window_manager.managed_window);
    test_table_free_and_zero(&g_window_manager.insert_feedback);
    test_table_free_and_zero(&g_space_manager.view);

    if (g_temp_storage.memory && g_temp_storage.memory != MAP_FAILED) {
        munmap(g_temp_storage.memory, g_temp_storage.size + getpagesize());
    }
    memset(&g_temp_storage, 0, sizeof(g_temp_storage));
}

TEST_FUNC(managed_space_topology_parsing_is_type_safe_and_ordered,
{
    int checked_count = -1;
    TEST_CHECK(cfindex_to_int(-1, &checked_count), false);
    TEST_CHECK(cfindex_to_int((CFIndex) INT_MAX + 1, &checked_count), false);
    TEST_CHECK(cfindex_to_int(3, &checked_count), true);
    TEST_CHECK(checked_count, 3);
    TEST_CHECK(managed_space_first(NULL), 0ULL);
    TEST_CHECK(managed_space_last(NULL), 0ULL);
    TEST_CHECK(managed_space_select(NULL, 1), 0ULL);
    TEST_CHECK(managed_space_index(NULL, 1), 0);
    TEST_CHECK(managed_space_next_index(0), 0);
    TEST_CHECK(managed_space_next_index(1), 2);
    TEST_CHECK(managed_space_next_index(INT_MAX - 1), INT_MAX);
    TEST_CHECK(managed_space_next_index(INT_MAX), 0);

    NSArray *empty = @[];
    TEST_CHECK(managed_space_first((CFArrayRef) empty), 0ULL);
    TEST_CHECK(managed_space_last((CFArrayRef) empty), 0ULL);

    NSDictionary *missing_spaces = @{ @"Display Identifier": @"A" };
    NSDictionary *wrong_spaces = @{ @"Display Identifier": @"B", @"Spaces": @"wrong" };
    NSDictionary *malformed_space = @{ @"id64": @"wrong" };
    NSDictionary *valid_space_10 = @{ @"id64": @10 };
    NSDictionary *valid_space_20 = @{ @"id64": @20 };
    NSDictionary *valid_space_30 = @{ @"id64": @30 };
    NSDictionary *first_display = @{ @"Display Identifier": @"C",
                                     @"Spaces": @[ malformed_space, valid_space_10, @"wrong", valid_space_20 ] };
    NSDictionary *second_display = @{ @"Display Identifier": @"D",
                                      @"Spaces": @[ valid_space_30 ] };
    NSArray *topology = @[ @"wrong", missing_spaces, wrong_spaces, first_display, second_display ];

    TEST_CHECK(managed_space_first((CFArrayRef) topology), 10ULL);
    TEST_CHECK(managed_space_last((CFArrayRef) topology), 30ULL);
    TEST_CHECK(managed_space_select((CFArrayRef) topology, 1), 10ULL);
    TEST_CHECK(managed_space_select((CFArrayRef) topology, 2), 20ULL);
    TEST_CHECK(managed_space_select((CFArrayRef) topology, 3), 30ULL);
    TEST_CHECK(managed_space_select((CFArrayRef) topology, 4), 0ULL);
    TEST_CHECK(managed_space_index((CFArrayRef) topology, 20), 2);
    TEST_CHECK(managed_space_previous((CFArrayRef) topology, 20), 10ULL);
    TEST_CHECK(managed_space_next((CFArrayRef) topology, 20), 30ULL);
    TEST_CHECK(managed_space_previous((CFArrayRef) topology, 10), 0ULL);
    TEST_CHECK(managed_space_next((CFArrayRef) topology, 30), 0ULL);
    TEST_CHECK(managed_space_previous((CFArrayRef) topology, 99), 0ULL);
    TEST_CHECK(managed_space_next((CFArrayRef) topology, 99), 0ULL);
});

TEST_FUNC(managed_space_ids_require_positive_signed_64_bit_values,
{
    NSDictionary *minimum = @{ @"id64": @((long long) INT64_MIN) };
    NSDictionary *negative = @{ @"id64": @-1 };
    NSDictionary *zero = @{ @"id64": @0 };
    NSDictionary *one = @{ @"id64": @1 };
    NSDictionary *maximum = @{ @"id64": @((long long) INT64_MAX) };
    NSDictionary *wrong_type = @{ @"id64": @"1" };
    NSDictionary *absent = @{};

    uint64_t sid = 99;
    TEST_CHECK(managed_space_id((CFTypeRef) minimum, &sid), false);
    TEST_CHECK(sid, 0ULL);
    sid = 99;
    TEST_CHECK(managed_space_id((CFTypeRef) negative, &sid), false);
    TEST_CHECK(sid, 0ULL);
    sid = 99;
    TEST_CHECK(managed_space_id((CFTypeRef) zero, &sid), false);
    TEST_CHECK(sid, 0ULL);
    TEST_CHECK(managed_space_id((CFTypeRef) one, &sid), true);
    TEST_CHECK(sid, 1ULL);
    TEST_CHECK(managed_space_id((CFTypeRef) maximum, &sid), true);
    TEST_CHECK(sid, (uint64_t) INT64_MAX);
    sid = 99;
    TEST_CHECK(managed_space_id((CFTypeRef) wrong_type, &sid), false);
    TEST_CHECK(sid, 0ULL);
    sid = 99;
    TEST_CHECK(managed_space_id((CFTypeRef) absent, &sid), false);
    TEST_CHECK(sid, 0ULL);
    TEST_CHECK(managed_space_id((CFTypeRef) one, NULL), false);

    NSArray *mixed = @[ minimum, negative, zero, one, wrong_type, absent, maximum ];
    int count = -1;
    TEST_CHECK(managed_space_count_valid_checked((CFArrayRef) mixed, &count), true);
    TEST_CHECK(count, 2);
    uint64_t list[2] = { 0, 0 };
    TEST_CHECK(managed_space_copy_valid((CFArrayRef) mixed, list), 2);
    TEST_CHECK(list[0], 1ULL);
    TEST_CHECK(list[1], (uint64_t) INT64_MAX);

    NSArray *topology = @[ @{ @"Display Identifier": @"A", @"Spaces": mixed } ];
    TEST_CHECK(managed_space_select((CFArrayRef) topology, 1), 1ULL);
    TEST_CHECK(managed_space_select((CFArrayRef) topology, 2), (uint64_t) INT64_MAX);
    TEST_CHECK(managed_space_select((CFArrayRef) topology, 3), 0ULL);
    TEST_CHECK(managed_space_index((CFArrayRef) topology, 0), 0);
    TEST_CHECK(managed_space_index((CFArrayRef) topology, 1), 1);
    TEST_CHECK(managed_space_index((CFArrayRef) topology, (uint64_t) INT64_MAX), 2);
});

TEST_FUNC(managed_display_space_extraction_skips_malformed_entries,
{
    NSDictionary *missing_spaces = @{ @"Display Identifier": @"missing" };
    NSDictionary *wrong_spaces = @{ @"Display Identifier": @"wrong", @"Spaces": @1 };
    NSDictionary *empty_spaces = @{ @"Display Identifier": @"empty", @"Spaces": @[] };
    NSDictionary *mixed_spaces = @{ @"Display Identifier": @"mixed",
                                     @"Spaces": @[ @{ @"id64": @1 }, @{ @"id64": @"bad" }, @{}, @{ @"id64": @3 } ] };
    NSArray *topology = @[ @1, missing_spaces, wrong_spaces, empty_spaces, mixed_spaces ];

    TEST_CHECK(managed_space_spaces_for_display(NULL, CFSTR("mixed")) == NULL, true);
    TEST_CHECK(managed_space_spaces_for_display((CFArrayRef) topology, NULL) == NULL, true);
    TEST_CHECK(managed_space_spaces_for_display((CFArrayRef) topology, CFSTR("missing")) == NULL, true);
    TEST_CHECK(managed_space_spaces_for_display((CFArrayRef) topology, CFSTR("wrong")) == NULL, true);

    CFArrayRef spaces = managed_space_spaces_for_display((CFArrayRef) topology, CFSTR("empty"));
    TEST_CHECK(spaces != NULL, true);
    TEST_CHECK(managed_space_count_valid(spaces), 0);

    spaces = managed_space_spaces_for_display((CFArrayRef) topology, CFSTR("mixed"));
    TEST_CHECK(spaces != NULL, true);
    TEST_CHECK(managed_space_count_valid(spaces), 2);
    uint64_t list[2] = { 0 };
    TEST_CHECK(managed_space_copy_valid(spaces, list), 2);
    TEST_CHECK(list[0], 1ULL);
    TEST_CHECK(list[1], 3ULL);
});

struct active_display_list_test_fixture
{
    CGError errors[2];
    uint32_t counts[2];
    uint32_t ids[3];
    uint32_t capacities[2];
    int calls;
};

static struct active_display_list_test_fixture active_display_list_test_fixture;

static CGError active_display_list_test_call(uint32_t capacity, CGDirectDisplayID *displays, uint32_t *count)
{
    int call = active_display_list_test_fixture.calls++;
    active_display_list_test_fixture.capacities[call] = capacity;
    uint32_t available = active_display_list_test_fixture.counts[call];
    if (call == 1 && displays) {
        uint32_t copied = available < capacity ? available : capacity;
        *count = copied;
        for (uint32_t i = 0; i < copied; ++i) displays[i] = active_display_list_test_fixture.ids[i];
    } else {
        *count = available;
    }
    return active_display_list_test_fixture.errors[call];
}

static void active_display_list_test_reset(CGError first_error, uint32_t first_count,
                                           CGError second_error, uint32_t second_count)
{
    active_display_list_test_fixture = (struct active_display_list_test_fixture) {
        .errors = { first_error, second_error },
        .counts = { first_count, second_count },
        .ids = { 11, 22, 33 }
    };
}

TEST_FUNC(active_display_enumeration_rejects_errors_and_unstable_samples,
{
    bool temp_storage_ready = test_temp_storage_ensure(KILOBYTES(64));
    TEST_CHECK(temp_storage_ready, true);
    if (!temp_storage_ready) return result;
    ts_reset();
    display_manager_test_set_active_display_list_fn(active_display_list_test_call);

    active_display_list_test_reset(kCGErrorFailure, 2, kCGErrorSuccess, 2);
    TEST_CHECK(display_manager_active_display_count(), 0);
    TEST_CHECK(active_display_list_test_fixture.calls, 1);

    active_display_list_test_reset(kCGErrorSuccess, (uint32_t) INT_MAX + 1U, kCGErrorSuccess, 0);
    TEST_CHECK(display_manager_active_display_count(), 0);

    active_display_list_test_reset(kCGErrorSuccess, 2, kCGErrorSuccess, 2);
    TEST_CHECK(display_manager_active_display_count(), 2);

    int count = 99;
    active_display_list_test_reset(kCGErrorFailure, 2, kCGErrorSuccess, 2);
    TEST_CHECK(display_manager_active_display_list(&count) == NULL, true);
    TEST_CHECK(count, 0);
    TEST_CHECK(active_display_list_test_fixture.calls, 1);

    count = 99;
    active_display_list_test_reset(kCGErrorSuccess, 0, kCGErrorSuccess, 0);
    TEST_CHECK(display_manager_active_display_list(&count) == NULL, true);
    TEST_CHECK(count, 0);
    TEST_CHECK(active_display_list_test_fixture.calls, 1);

    count = 99;
    active_display_list_test_reset(kCGErrorSuccess, (uint32_t) INT_MAX + 1U, kCGErrorSuccess, 0);
    TEST_CHECK(display_manager_active_display_list(&count) == NULL, true);
    TEST_CHECK(count, 0);
    TEST_CHECK(active_display_list_test_fixture.calls, 1);

    count = 99;
    active_display_list_test_reset(kCGErrorSuccess, 2, kCGErrorFailure, 2);
    TEST_CHECK(display_manager_active_display_list(&count) == NULL, true);
    TEST_CHECK(count, 0);
    TEST_CHECK(active_display_list_test_fixture.calls, 2);
    TEST_CHECK(active_display_list_test_fixture.capacities[1], 3U);

    count = 99;
    active_display_list_test_reset(kCGErrorSuccess, 2, kCGErrorSuccess, 3);
    TEST_CHECK(display_manager_active_display_list(&count) == NULL, true);
    TEST_CHECK(count, 0);
    TEST_CHECK(active_display_list_test_fixture.capacities[1], 3U);

    count = 99;
    active_display_list_test_reset(kCGErrorSuccess, 2, kCGErrorSuccess, 1);
    TEST_CHECK(display_manager_active_display_list(&count) == NULL, true);
    TEST_CHECK(count, 0);
    TEST_CHECK(active_display_list_test_fixture.capacities[1], 3U);

    count = 99;
    active_display_list_test_reset(kCGErrorSuccess, 2, kCGErrorSuccess, 2);
    uint32_t *displays = display_manager_active_display_list(&count);
    TEST_CHECK(displays != NULL, true);
    TEST_CHECK(count, 2);
    TEST_CHECK(active_display_list_test_fixture.capacities[1], 3U);
    if (displays) {
        TEST_CHECK(displays[0], 11U);
        TEST_CHECK(displays[1], 22U);
    }

    ts_reset();
    count = 99;
    uint32_t oversized_count = (uint32_t) (g_temp_storage.size / sizeof(uint32_t));
    active_display_list_test_reset(kCGErrorSuccess, oversized_count, kCGErrorSuccess, oversized_count);
    TEST_CHECK(display_manager_active_display_list(&count) == NULL, true);
    TEST_CHECK(count, 0);
    TEST_CHECK(active_display_list_test_fixture.calls, 1);
    TEST_CHECK(g_temp_storage.used, 0ULL);
    TEST_CHECK(ts_alloc_list_checked(uint32_t, 1) != NULL, true);
    TEST_CHECK(g_temp_storage.used, sizeof(uint32_t));

    TEST_CHECK(display_manager_active_display_list(NULL) == NULL, true);
    display_manager_test_set_active_display_list_fn(NULL);
});

TEST_FUNC(temporary_storage_checked_allocation_is_fallible_and_atomic,
{
    bool temp_storage_ready = test_temp_storage_ensure(KILOBYTES(64));
    TEST_CHECK(temp_storage_ready, true);
    if (!temp_storage_ready) return result;
    ts_reset();

    TEST_CHECK(ts_alloc_list_checked(uint8_t, 1) != NULL, true);
    uint64_t used = g_temp_storage.used;
    TEST_CHECK(ts_alloc_aligned_checked(3, 1) == NULL, true);
    TEST_CHECK(g_temp_storage.used, used);
    TEST_CHECK(ts_alloc_list_checked(uint64_t, UINT64_MAX) == NULL, true);
    TEST_CHECK(g_temp_storage.used, used);
    TEST_CHECK(ts_alloc_aligned_checked(8, g_temp_storage.size + 1) == NULL, true);
    TEST_CHECK(g_temp_storage.used, used);

    uint64_t *aligned = ts_alloc_list_checked(uint64_t, 1);
    TEST_CHECK(aligned != NULL, true);
    if (aligned) TEST_CHECK((uintptr_t) aligned % __alignof__(uint64_t), 0ULL);
});

TEST_FUNC(stretch_buffers_use_full_capacity_before_growth,
{
    uint32_t *heap_values = NULL;
    buf_push(heap_values, 1);
    buf_push(heap_values, 2);
    int heap_capacity = buf_cap(heap_values);
    buf_push(heap_values, 3);
    TEST_CHECK(buf_cap(heap_values), heap_capacity);
    TEST_CHECK(buf_len(heap_values), 3);
    buf_free(heap_values);

    bool temp_storage_ready = test_temp_storage_ensure(KILOBYTES(64));
    TEST_CHECK(temp_storage_ready, true);
    if (!temp_storage_ready) return result;
    ts_reset();

    uint32_t *temporary_values = NULL;
    ts_buf_push(temporary_values, 1);
    ts_buf_push(temporary_values, 2);
    int temporary_capacity = ts_buf_cap(temporary_values);
    uint64_t temporary_used = g_temp_storage.used;
    ts_buf_push(temporary_values, 3);
    TEST_CHECK(ts_buf_cap(temporary_values), temporary_capacity);
    TEST_CHECK(g_temp_storage.used, temporary_used);
    TEST_CHECK(ts_buf_len(temporary_values), 3);
});

TEST_FUNC(stretch_buffer_growth_failures_preserve_existing_storage,
{
    uint32_t *heap_values = NULL;
    g_test_buffer_realloc_fail = true;
    TEST_CHECK(buf_try_push(heap_values, 1), false);
    TEST_CHECK(heap_values == NULL, true);

    g_test_buffer_realloc_fail = false;
    TEST_CHECK(buf_try_push(heap_values, 11), true);
    uint32_t *original_heap = heap_values;
    int original_heap_length = buf_len(heap_values);
    g_test_buffer_realloc_fail = true;
    TEST_CHECK(buf_try_push(heap_values, 12), false);
    TEST_CHECK(heap_values == original_heap, true);
    TEST_CHECK(buf_len(heap_values), original_heap_length);
    TEST_CHECK(heap_values[0], 11U);
    g_test_buffer_realloc_fail = false;
    buf_free(heap_values);

    char fake_storage[offsetof(struct buf_hdr, buf) + sizeof(uint32_t)] = {0};
    struct buf_hdr *fake_header = (struct buf_hdr *) fake_storage;
    fake_header->len = INT_MAX;
    fake_header->cap = INT_MAX;
    uint32_t *fake_values = (uint32_t *) fake_header->buf;
    TEST_CHECK(buf_try_fit(fake_values, 1), false);
    TEST_CHECK(fake_values == (uint32_t *) fake_header->buf, true);

    bool temp_storage_ready = test_temp_storage_ensure(KILOBYTES(64));
    TEST_CHECK(temp_storage_ready, true);
    if (!temp_storage_ready) return result;
    ts_reset();
    uint32_t *temporary_values = NULL;
    TEST_CHECK(ts_buf_try_push(temporary_values, 21), true);
    uint32_t *original_temporary = temporary_values;
    int original_temporary_length = ts_buf_len(temporary_values);
    TEST_CHECK(ts_alloc_unaligned(1) != NULL, true);
    TEST_CHECK(ts_buf_try_push(temporary_values, 22), false);
    TEST_CHECK(temporary_values == original_temporary, true);
    TEST_CHECK(ts_buf_len(temporary_values), original_temporary_length);
    TEST_CHECK(temporary_values[0], 21U);
})

TEST_FUNC(heap_stretch_buffer_consumers_preserve_ownership_on_allocation_failure,
{
    g_test_buffer_realloc_fail = true;

    struct display_manager display_manager = {0};
    char *display_label = strdup("display");
    TEST_CHECK(display_manager_set_label_for_display(&display_manager, 1, display_label), false);
    TEST_CHECK(display_manager.labels == NULL, true);
    free(display_label);

    struct space_manager space_manager = {0};
    char *space_label = strdup("space");
    TEST_CHECK(space_manager_set_label_for_space(&space_manager, 1, space_label), false);
    TEST_CHECK(space_manager.labels == NULL, true);
    free(space_label);

    struct window_manager window_manager = {0};
    struct window window = {0};
    char *scratchpad_label = strdup("scratchpad");
    TEST_CHECK(window_manager_set_scratchpad_for_window(&window_manager, &window, scratchpad_label), false);
    TEST_CHECK(window_manager.scratchpad_window == NULL, true);
    TEST_CHECK(window.scratchpad == NULL, true);
    free(scratchpad_label);

    struct application application = {0};
    TEST_CHECK(window_manager_request_application_refresh(&window_manager, &application), false);
    TEST_CHECK(window_manager.applications_to_refresh == NULL, true);

    struct rule *saved_rules = g_window_manager.rules;
    g_window_manager.rules = NULL;
    struct rule rule = {.label = strdup("runtime-rule")};
    TEST_CHECK(rule_add(&rule), RULE_ADD_ALLOCATION_FAILED);
    TEST_CHECK(g_window_manager.rules == NULL, true);
    rule_destroy(&rule);
    g_window_manager.rules = saved_rules;

    enum signal_type type = SIGNAL_APPLICATION_LAUNCHED;
    struct signal *saved_signals = g_signal_event[type];
    g_signal_event[type] = NULL;
    struct signal signal = {.command = strdup("true")};
    TEST_CHECK(event_signal_add(type, &signal), false);
    TEST_CHECK(g_signal_event[type] == NULL, true);
    event_signal_destroy(&signal);
    g_signal_event[type] = saved_signals;

    g_test_buffer_realloc_fail = false;
})

TEST_FUNC(temporary_stretch_buffer_growth_charges_only_capacity,
{
    bool temp_storage_ready = test_temp_storage_ensure(KILOBYTES(64));
    TEST_CHECK(temp_storage_ready, true);
    if (!temp_storage_ready) return result;
    ts_reset();

    uint32_t *values = NULL;
    for (uint32_t i = 0; i < 100; ++i) {
        ts_buf_push(values, i);
        uint64_t expected = offsetof(struct ts_buf_hdr, buf) +
                            (uint64_t) ts_buf_cap(values) * sizeof(*values);
        TEST_CHECK(g_temp_storage.used, expected);
        TEST_CHECK(values[i], i);
    }
});

TEST_FUNC(core_foundation_constructors_fail_conservatively,
{
    uint32_t values[] = { 1, 2 };

    g_test_cfarray_create_mutable_fail = true;
    TEST_CHECK(cfarray_of_cfnumbers(values, sizeof(*values), array_count(values), kCFNumberSInt32Type) == NULL, true);
    g_test_cfarray_create_mutable_fail = false;

    g_test_cfnumber_create_calls = 0;
    g_test_cfnumber_create_fail_after = 0;
    TEST_CHECK(cfarray_of_cfnumbers(values, sizeof(*values), array_count(values), kCFNumberSInt32Type) == NULL, true);
    g_test_cfnumber_create_calls = 0;
    TEST_CHECK(sls_window_disable_shadow(1), false);
    g_test_cfnumber_create_fail_after = -1;

    g_test_cfnumber_create_calls = 0;
    g_test_cfnumber_create_fail_after = 1;
    TEST_CHECK(cfarray_of_cfnumbers(values, sizeof(*values), array_count(values), kCFNumberSInt32Type) == NULL, true);
    g_test_cfnumber_create_fail_after = -1;

    g_test_cfdictionary_create_fail = true;
    TEST_CHECK(sls_window_disable_shadow(1), false);
    TEST_CHECK(ax_privilege(), false);
    g_test_cfdictionary_create_fail = false;

    g_test_cfarray_create_mutable_fail = true;
    TEST_CHECK(window_is_sticky(1), false);
    g_test_cfarray_create_mutable_fail = false;

    TEST_CHECK(cfarray_of_cfnumbers(values, 0, 1, kCFNumberSInt32Type) == NULL, true);
    TEST_CHECK(cfarray_of_cfnumbers(NULL, sizeof(*values), 1, kCFNumberSInt32Type) == NULL, true);
    TEST_CHECK(cfarray_of_cfnumbers(values, sizeof(*values), -1, kCFNumberSInt32Type) == NULL, true);

    CFArrayRef empty = cfarray_of_cfnumbers(NULL, sizeof(*values), 0, kCFNumberSInt32Type);
    TEST_CHECK(empty != NULL, true);
    if (empty) {
        TEST_CHECK(CFArrayGetCount(empty), 0L);
        CFRelease(empty);
    }
});

TEST_FUNC(cfstring_copy_replaces_unpaired_surrogates,
{
    bool temp_storage_ready = test_temp_storage_ensure(KILOBYTES(64));
    TEST_CHECK(temp_storage_ready, true);
    if (!temp_storage_ready) return result;
    ts_reset();

    static const struct {
        UniChar characters[6];
        CFIndex length;
        const char *expected;
    } cases[] = {
        { { 'a', 0xd83d, 'b' }, 3, "a\xef\xbf\xbd" "b" },
        { { 0xde00, 'x' }, 2, "\xef\xbf\xbd" "x" },
        { { 'x', 0xd83d }, 2, "x\xef\xbf\xbd" },
        { { 0xd83d, 0xde00, 0x00e9, 0xd83d }, 4, "\xf0\x9f\x98\x80\xc3\xa9\xef\xbf\xbd" },
        { { 0xd83d, 0xd83d, 0xde00 }, 3, "\xef\xbf\xbd\xf0\x9f\x98\x80" },
        { { 0x00e9, 0x4e2d }, 2, "\xc3\xa9\xe4\xb8\xad" },
        { { 0 }, 0, "" },
    };

    for (size_t i = 0; i < array_count(cases); ++i) {
        CFStringRef string = CFStringCreateWithCharacters(NULL, cases[i].characters, cases[i].length);
        TEST_CHECK(string != NULL, true);
        if (!string) continue;

        char *temporary = ts_cfstring_copy(string);
        char *owned = cfstring_copy(string);
        TEST_CHECK(temporary != NULL, true);
        TEST_CHECK(owned != NULL, true);
        if (temporary) {
            TEST_CHECK(strcmp(temporary, cases[i].expected), 0);
            TEST_CHECK(utf8_validate_string(temporary), true);
        }
        if (owned) TEST_CHECK(strcmp(owned, cases[i].expected), 0);

        free(owned);
        CFRelease(string);
    }
});

TEST_FUNC(display_selection_helpers_are_null_and_type_safe,
{
    TEST_CHECK(display_manager_display_id_for_uuid(NULL), 0U);
    CFTypeRef wrong_uuid = kCFBooleanTrue;
    TEST_CHECK(display_manager_display_id_for_uuid((CFStringRef) wrong_uuid), 0U);
    TEST_CHECK(display_id((CFStringRef) wrong_uuid), 0U);
    TEST_CHECK(display_manager_uuid_at_index(NULL, 0) == NULL, true);
    TEST_CHECK(display_manager_copy_valid_display_uuids(NULL, DISPLAY_ARRANGEMENT_ORDER_DEFAULT) == NULL, true);

    NSArray *displays = @[ @1, @"display-a", @{}, @"display-b" ];
    g_test_cfarray_create_mutable_fail = true;
    TEST_CHECK(display_manager_copy_valid_display_uuids((CFArrayRef) displays,
                                                        DISPLAY_ARRANGEMENT_ORDER_DEFAULT) == NULL, true);
    g_test_cfarray_create_mutable_fail = false;
    TEST_CHECK(display_manager_uuid_at_index((CFArrayRef) displays, -1) == NULL, true);
    TEST_CHECK(display_manager_uuid_at_index((CFArrayRef) displays, 0) == NULL, true);
    TEST_CHECK(display_manager_uuid_at_index((CFArrayRef) displays, 4) == NULL, true);

    CFMutableArrayRef filtered = display_manager_copy_valid_display_uuids((CFArrayRef) displays, DISPLAY_ARRANGEMENT_ORDER_DEFAULT);
    TEST_CHECK(filtered != NULL, true);
    if (filtered) {
        TEST_CHECK(CFArrayGetCount(filtered), 2L);
        TEST_CHECK(CFEqual(CFArrayGetValueAtIndex(filtered, 0), CFSTR("display-a")), true);
        TEST_CHECK(CFEqual(CFArrayGetValueAtIndex(filtered, 1), CFSTR("display-b")), true);
        CFRelease(filtered);
    }

    filtered = display_manager_copy_valid_display_uuids((CFArrayRef) displays, DISPLAY_ARRANGEMENT_ORDER_X);
    TEST_CHECK(filtered != NULL, true);
    if (filtered) {
        TEST_CHECK(CFArrayGetCount(filtered), 2L);
        TEST_CHECK(cf_is_type(CFArrayGetValueAtIndex(filtered, 0), CFStringGetTypeID()), true);
        TEST_CHECK(cf_is_type(CFArrayGetValueAtIndex(filtered, 1), CFStringGetTypeID()), true);
        CFRelease(filtered);
    }
});

TEST_FUNC(display_space_empty_allocation_preserves_flattened_adjacency,
{
    bool temp_storage_ready = test_temp_storage_ensure(KILOBYTES(64));
    TEST_CHECK(temp_storage_ready, true);
    if (!temp_storage_ready) return result;
    ts_reset();

    NSArray *populated_a = @[ @{ @"id64": @11 }, @{ @"id64": @22 } ];
    NSArray *empty = @[];
    NSArray *populated_b = @[ @{ @"id64": @33 } ];
    int count_a = -1;
    int count_empty = -1;
    int count_b = -1;
    uint64_t *list_a = display_space_list_from_spaces((CFArrayRef) populated_a, &count_a);
    uint64_t *list_empty = display_space_list_from_spaces((CFArrayRef) empty, &count_empty);
    uint64_t *list_b = display_space_list_from_spaces((CFArrayRef) populated_b, &count_b);

    TEST_CHECK(count_a, 2);
    TEST_CHECK(count_empty, 0);
    TEST_CHECK(count_b, 1);
    TEST_CHECK(list_empty == list_a + count_a, true);
    TEST_CHECK(list_b == list_empty, true);
    TEST_CHECK(list_a[0], 11ULL);
    TEST_CHECK(list_a[1], 22ULL);
    TEST_CHECK(list_a[2], 33ULL);
});

TEST_FUNC(add_and_clamp_to_zero_saturates,
{
    TEST_CHECK(add_and_clamp_to_zero(10, -3), 7);
    TEST_CHECK(add_and_clamp_to_zero(1, -2), 0);
    TEST_CHECK(add_and_clamp_to_zero(INT_MIN, INT_MIN), 0);
    TEST_CHECK(add_and_clamp_to_zero(INT_MAX, -1), INT_MAX - 1);
    TEST_CHECK(add_and_clamp_to_zero(INT_MAX, 1), INT_MAX);
});

static int g_event_loop_test_thread_create_calls;

static int event_loop_test_fail_thread_create(pthread_t *thread, const pthread_attr_t *attr,
                                              void *(*start_routine)(void *), void *context)
{
    (void) thread;
    (void) attr;
    (void) start_routine;
    (void) context;
    ++g_event_loop_test_thread_create_calls;
    return EAGAIN;
}

TEST_FUNC(event_loop_begin_thread_creation_failure_is_atomic,
{
    struct event_loop event_loop;
    memset(&event_loop, 0xa5, sizeof(event_loop));

    g_event_loop_test_thread_create_calls = 0;
    TEST_OVERRIDE(event_loop_thread_create, event_loop_test_fail_thread_create);
    bool began = event_loop_begin(&event_loop);
    TEST_RESTORE(event_loop_thread_create);

    TEST_CHECK(began, false);
    TEST_CHECK(g_event_loop_test_thread_create_calls, 1);
    TEST_CHECK(event_loop.is_running, false);
    TEST_CHECK(event_loop.semaphore == NULL, true);
    TEST_CHECK(event_loop.queue.events == NULL, true);
    TEST_CHECK(event_loop.queue.capacity, 0U);
    TEST_CHECK(event_loop.queue.head, 0U);
    TEST_CHECK(event_loop.queue.count, 0U);
});

TEST_FUNC(window_node_toggle_zoom_parent_switches_siblings,
{
    struct window_node parent = {0};
    struct window_node left = {0};
    struct window_node right = {0};

    parent.left = &left;
    parent.right = &right;
    left.parent = &parent;
    right.parent = &parent;

    struct window_node *flush_node = window_node_toggle_zoom_parent(&left);
    TEST_CHECK(flush_node == &parent, true);
    TEST_CHECK(left.zoom == &parent, true);
    TEST_CHECK(right.zoom == NULL, true);

    flush_node = window_node_toggle_zoom_parent(&right);
    TEST_CHECK(flush_node == &parent, true);
    TEST_CHECK(left.zoom == NULL, true);
    TEST_CHECK(right.zoom == &parent, true);

    flush_node = window_node_toggle_zoom_parent(&right);
    TEST_CHECK(flush_node == &parent, true);
    TEST_CHECK(left.zoom == NULL, true);
    TEST_CHECK(right.zoom == NULL, true);
});

TEST_FUNC(config_file_execution_preserves_literal_path,
{
    char directory[] = "/tmp/yabai-config-test.XXXXXX";
    char *created_directory = mkdtemp(directory);
    TEST_CHECK(created_directory != NULL, true);

    if (created_directory) {
        char config_path[PATH_MAX];
        snprintf(config_path, sizeof(config_path), "%s/config path;literal", created_directory);

        char *old_test_env = getenv("YABAI_CONFIG_TEST_ENV") ? strdup(getenv("YABAI_CONFIG_TEST_ENV")) : NULL;
        TEST_CHECK(setenv("YABAI_CONFIG_TEST_ENV", "inherited-value", 1), 0);

        FILE *config_file = fopen(config_path, "w");
        TEST_CHECK(config_file != NULL, true);
        if (config_file) {
            static const char script[] = "#!/bin/sh\n[ \"$YABAI_CONFIG_TEST_ENV\" = inherited-value ]\n";
            TEST_CHECK(fwrite(script, 1, sizeof(script) - 1, config_file), sizeof(script) - 1);
            TEST_CHECK(fclose(config_file), 0);
        }

        char *argv[4] = { 0 };
        config_file_exec_argv(config_path, true, argv);
        TEST_CHECK(argv[0] == config_path, true);
        TEST_CHECK(argv[1] == NULL, true);

        pid_t pid = -1;
        int status = 0;
        TEST_CHECK(chmod(config_path, 0700), 0);
        TEST_CHECK(file_can_execute(config_path), true);
        TEST_CHECK(config_file_spawn(config_path, true, &pid), 0);
        TEST_CHECK(waitpid(pid, &status, 0), pid);
        TEST_CHECK(WIFEXITED(status), true);
        if (WIFEXITED(status)) TEST_CHECK(WEXITSTATUS(status), 0);

        config_file = fopen(config_path, "w");
        TEST_CHECK(config_file != NULL, true);
        if (config_file) {
            static const char script[] = "[ \"$YABAI_CONFIG_TEST_ENV\" = inherited-value ]\n";
            TEST_CHECK(fwrite(script, 1, sizeof(script) - 1, config_file), sizeof(script) - 1);
            TEST_CHECK(fclose(config_file), 0);
        }

        pid = -1;
        status = 0;
        TEST_CHECK(file_can_execute(config_path), true);
        TEST_CHECK(config_file_spawn(config_path, true, &pid), 0);
        TEST_CHECK(waitpid(pid, &status, 0), pid);
        TEST_CHECK(WIFEXITED(status), true);
        if (WIFEXITED(status)) TEST_CHECK(WEXITSTATUS(status), 0);

        memset(argv, 0, sizeof(argv));
        config_file_exec_argv(config_path, false, argv);
        TEST_CHECK(strcmp(argv[0], "/usr/bin/env"), 0);
        TEST_CHECK(strcmp(argv[1], "sh"), 0);
        TEST_CHECK(argv[2] == config_path, true);
        TEST_CHECK(argv[3] == NULL, true);

        pid = -1;
        status = 0;
        TEST_CHECK(chmod(config_path, 0600), 0);
        TEST_CHECK(file_can_execute(config_path), false);
        TEST_CHECK(config_file_spawn(config_path, false, &pid), 0);
        TEST_CHECK(waitpid(pid, &status, 0), pid);
        TEST_CHECK(WIFEXITED(status), true);
        if (WIFEXITED(status)) TEST_CHECK(WEXITSTATUS(status), 0);

        if (old_test_env) {
            setenv("YABAI_CONFIG_TEST_ENV", old_test_env, 1);
            free(old_test_env);
        } else {
            unsetenv("YABAI_CONFIG_TEST_ENV");
        }
        unlink(config_path);
        rmdir(created_directory);
    }
});

static int g_service_quit_test_exec_call_count;
static int g_service_quit_test_exec_results[3];
static int g_service_quit_test_capture_call_count;
static int g_service_quit_test_capture_result;
static const char *g_service_quit_test_capture_output;
static int g_service_restart_test_exec_call_count;
static int g_service_restart_test_exec_result;
static bool g_service_quit_test_valid;

static int service_quit_test_exec(char *const argv[], bool suppress_output)
{
    int call = g_service_quit_test_exec_call_count++;
    if (call >= 3 || !argv || !argv[0] || strcmp(argv[0], _PATH_LAUNCHCTL) != 0) {
        g_service_quit_test_valid = false;
        return 1;
    }

    const char *expected_command = call == 0 ? "disable" : call == 1 ? "bootout" : "enable";
    const char *expected_target = "gui/501/org.nixos.yabai";
    if (!argv[1] || strcmp(argv[1], expected_command) != 0 ||
        !argv[2] || strcmp(argv[2], expected_target) != 0 || argv[3] || suppress_output) {
        g_service_quit_test_valid = false;
    }

    return g_service_quit_test_exec_results[call];
}

static int service_quit_test_capture(char *const argv[], bool suppress_stderr,
                                     char *output, size_t capacity)
{
    ++g_service_quit_test_capture_call_count;
    const char *expected_target = "gui/501/org.nixos.yabai";
    if (!argv || !argv[0] || strcmp(argv[0], _PATH_LAUNCHCTL) != 0 ||
        !argv[1] || strcmp(argv[1], "print") != 0 ||
        !argv[2] || strcmp(argv[2], expected_target) != 0 || argv[3] ||
        !suppress_stderr || !output || !capacity) {
        g_service_quit_test_valid = false;
        return 1;
    }
    snprintf(output, capacity, "%s", g_service_quit_test_capture_output ?: "");
    return g_service_quit_test_capture_result;
}

static int service_restart_test_exec(char *const argv[], bool suppress_output)
{
    ++g_service_restart_test_exec_call_count;
    if (!argv || !argv[0] || strcmp(argv[0], _PATH_LAUNCHCTL) != 0 ||
        !argv[1] || strcmp(argv[1], "kickstart") != 0 ||
        !argv[2] || strcmp(argv[2], "-k") != 0 ||
        !argv[3] || strcmp(argv[3], "gui/501/org.nixos.yabai") != 0 || argv[4] || suppress_output) {
        g_service_quit_test_valid = false;
        return 1;
    }
    return g_service_restart_test_exec_result;
}

static void service_quit_test_reset(void)
{
    g_service_quit_test_exec_call_count = 0;
    memset(g_service_quit_test_exec_results, 0, sizeof(g_service_quit_test_exec_results));
    g_service_quit_test_capture_call_count = 0;
    g_service_quit_test_capture_result = 0;
    g_service_quit_test_capture_output = "service = {\n\tpid = 777\n}\n";
    g_service_restart_test_exec_call_count = 0;
    g_service_restart_test_exec_result = 0;
    g_service_quit_test_valid = true;
}

TEST_FUNC(notification_uses_yabai_icon_and_omits_empty_subtitle,
{
    @autoreleasepool {
        NSUserNotification *plain = notify_create_notification(NULL, @"Configuration reloaded.");
        TEST_CHECK(plain != nil, true);
        TEST_CHECK([[plain title] isEqualToString:@"yabai"], true);
        TEST_CHECK([plain subtitle] == nil || [[plain subtitle] length] == 0, true);
        TEST_CHECK([[plain informativeText] isEqualToString:@"Configuration reloaded."], true);
        TEST_CHECK(g_notify_img != nil, true);
        TEST_CHECK([g_notify_img isValid], true);
        TEST_CHECK((int) [g_notify_img size].width, 512);
        TEST_CHECK((int) [g_notify_img size].height, 512);
        [plain release];

        NSUserNotification *subtitled = notify_create_notification("service", @"Could not quit.");
        TEST_CHECK([[subtitled subtitle] isEqualToString:@"service"], true);
        [subtitled release];

        NSObject *unsupported = [[NSObject alloc] init];
        TEST_CHECK(notify_set_identity_image((NSUserNotification *) unsupported, g_notify_img), false);
        [unsupported release];
    }
});

TEST_FUNC(menu_bar_manager_resize_rejects_capacity_overflow_before_multiplication,
{
    void *items = NULL;
    size_t capacity = SIZE_MAX / 2 + 1;
    TEST_CHECK(menu_bar_manager_resize(&items, sizeof(uint32_t), &capacity, capacity + 1), false);
    TEST_CHECK(items == NULL, true);
    TEST_CHECK(capacity, SIZE_MAX / 2 + 1);
});

TEST_FUNC(service_quit_verifies_owner_and_restores_failed_bootout,
{
    TEST_CHECK(service_print_output_has_pid("service = {\n\tpid = 777\n}\n", 777), true);
    TEST_CHECK(service_print_output_has_pid("service = {\n\tpid = 778\n}\n", 777), false);
    TEST_CHECK(service_print_output_has_pid("service = {\n\tpid = 777x\n}\n", 777), false);
    TEST_CHECK(service_print_output_has_pid("service = {\n\tsubprocesses = {\n\t\tpid = 777\n\t}\n}\n", 777), false);
    TEST_CHECK(service_print_output_has_pid("service = {\n\tpid-local endpoints = {\n\t}\n\tpid = 777\n}\n", 777), true);

    const char *unmanaged_labels[] = { NULL, "", "0", "application.com.asmvik.yabai.123" };
    for (size_t i = 0; i < array_count(unmanaged_labels); ++i) {
        service_quit_test_reset();
        TEST_CHECK(service_stop_for_quit_with_exec(unmanaged_labels[i], 501, 777,
                                                   service_quit_test_exec, service_quit_test_capture),
                   SERVICE_QUIT_DIRECT);
        TEST_CHECK(g_service_quit_test_capture_call_count, 0);
        TEST_CHECK(g_service_quit_test_exec_call_count, 0);
    }

    service_quit_test_reset();
    g_service_quit_test_capture_result = 1;
    TEST_CHECK(service_stop_for_quit_with_exec("org.nixos.yabai", 501, 777,
                                               service_quit_test_exec, service_quit_test_capture),
               SERVICE_QUIT_DIRECT);
    TEST_CHECK(g_service_quit_test_capture_call_count, 1);
    TEST_CHECK(g_service_quit_test_exec_call_count, 0);
    TEST_CHECK(g_service_quit_test_valid, true);

    service_quit_test_reset();
    g_service_quit_test_capture_output = "service = {\n\tpid = 999\n}\n";
    TEST_CHECK(service_stop_for_quit_with_exec("org.nixos.yabai", 501, 777,
                                               service_quit_test_exec, service_quit_test_capture),
               SERVICE_QUIT_DIRECT);
    TEST_CHECK(g_service_quit_test_capture_call_count, 1);
    TEST_CHECK(g_service_quit_test_exec_call_count, 0);
    TEST_CHECK(g_service_quit_test_valid, true);

    service_quit_test_reset();
    g_service_quit_test_capture_result = SAFE_EXEC_TIMED_OUT;
    TEST_CHECK(service_stop_for_quit_with_exec("org.nixos.yabai", 501, 777,
                                               service_quit_test_exec, service_quit_test_capture),
               SERVICE_QUIT_FAILED);
    TEST_CHECK(g_service_quit_test_exec_call_count, 0);

    char *oversized_description = malloc(SERVICE_PRINT_CAPACITY + 1);
    TEST_CHECK(oversized_description != NULL, true);
    if (oversized_description) {
        memset(oversized_description, 'x', SERVICE_PRINT_CAPACITY);
        oversized_description[SERVICE_PRINT_CAPACITY] = '\0';
        service_quit_test_reset();
        g_service_quit_test_capture_output = oversized_description;
        TEST_CHECK(service_stop_for_quit_with_exec("org.nixos.yabai", 501, 777,
                                                   service_quit_test_exec, service_quit_test_capture),
                   SERVICE_QUIT_FAILED);
        TEST_CHECK(g_service_quit_test_exec_call_count, 0);
        free(oversized_description);
    }

    service_quit_test_reset();
    g_service_quit_test_exec_results[0] = 7;
    TEST_CHECK(service_stop_for_quit_with_exec("org.nixos.yabai", 501, 777,
                                               service_quit_test_exec, service_quit_test_capture),
               SERVICE_QUIT_FAILED);
    TEST_CHECK(g_service_quit_test_exec_call_count, 1);
    TEST_CHECK(g_service_quit_test_valid, true);

    service_quit_test_reset();
    g_service_quit_test_exec_results[1] = 9;
    TEST_CHECK(service_stop_for_quit_with_exec("org.nixos.yabai", 501, 777,
                                               service_quit_test_exec, service_quit_test_capture),
               SERVICE_QUIT_FAILED);
    TEST_CHECK(g_service_quit_test_exec_call_count, 3);
    TEST_CHECK(g_service_quit_test_valid, true);

    service_quit_test_reset();
    TEST_CHECK(service_stop_for_quit_with_exec("org.nixos.yabai", 501, 777,
                                               service_quit_test_exec, service_quit_test_capture),
               SERVICE_QUIT_BOOTOUT_REQUESTED);
    TEST_CHECK(g_service_quit_test_exec_call_count, 2);
    TEST_CHECK(g_service_quit_test_valid, true);

    char oversized_label[MAXLEN + 1];
    memset(oversized_label, 'x', sizeof(oversized_label) - 1);
    oversized_label[sizeof(oversized_label) - 1] = '\0';
    service_quit_test_reset();
    TEST_CHECK(service_stop_for_quit_with_exec(oversized_label, 501, 777,
                                               service_quit_test_exec, service_quit_test_capture),
               SERVICE_QUIT_FAILED);
    TEST_CHECK(g_service_quit_test_capture_call_count, 0);
    TEST_CHECK(g_service_quit_test_exec_call_count, 0);
});

TEST_FUNC(service_restart_requires_the_owning_launchd_job,
{
    service_quit_test_reset();
    TEST_CHECK(service_restart_for_menu_with_ops(NULL, 501, 777,
                                                 service_quit_test_capture,
                                                 service_restart_test_exec),
               SERVICE_RESTART_UNMANAGED);
    TEST_CHECK(g_service_quit_test_capture_call_count, 0);
    TEST_CHECK(g_service_restart_test_exec_call_count, 0);

    service_quit_test_reset();
    g_service_quit_test_capture_output = "service = {\n\tpid = 999\n}\n";
    TEST_CHECK(service_restart_for_menu_with_ops("org.nixos.yabai", 501, 777,
                                                 service_quit_test_capture,
                                                 service_restart_test_exec),
               SERVICE_RESTART_UNMANAGED);
    TEST_CHECK(g_service_quit_test_capture_call_count, 1);
    TEST_CHECK(g_service_restart_test_exec_call_count, 0);

    service_quit_test_reset();
    g_service_quit_test_capture_result = SAFE_EXEC_TIMED_OUT;
    TEST_CHECK(service_restart_for_menu_with_ops("org.nixos.yabai", 501, 777,
                                                 service_quit_test_capture,
                                                 service_restart_test_exec),
               SERVICE_RESTART_FAILED);
    TEST_CHECK(g_service_restart_test_exec_call_count, 0);

    service_quit_test_reset();
    g_service_restart_test_exec_result = 7;
    TEST_CHECK(service_restart_for_menu_with_ops("org.nixos.yabai", 501, 777,
                                                 service_quit_test_capture,
                                                 service_restart_test_exec),
               SERVICE_RESTART_FAILED);
    TEST_CHECK(g_service_quit_test_capture_call_count, 1);
    TEST_CHECK(g_service_restart_test_exec_call_count, 1);
    TEST_CHECK(g_service_quit_test_valid, true);

    service_quit_test_reset();
    TEST_CHECK(service_restart_for_menu_with_ops("org.nixos.yabai", 501, 777,
                                                 service_quit_test_capture,
                                                 service_restart_test_exec),
               SERVICE_RESTART_REQUESTED);
    TEST_CHECK(g_service_quit_test_capture_call_count, 1);
    TEST_CHECK(g_service_restart_test_exec_call_count, 1);
    TEST_CHECK(g_service_quit_test_valid, true);
});

static char *g_service_relaunch_test_argv[32];
static int g_service_relaunch_test_argc;
static int g_service_relaunch_test_result;

static int service_relaunch_test_spawn(char *const argv[])
{
    g_service_relaunch_test_argc = 0;
    while (argv[g_service_relaunch_test_argc] && g_service_relaunch_test_argc < 31) {
        g_service_relaunch_test_argv[g_service_relaunch_test_argc] = strdup(argv[g_service_relaunch_test_argc]);
        ++g_service_relaunch_test_argc;
    }
    g_service_relaunch_test_argv[g_service_relaunch_test_argc] = NULL;
    return g_service_relaunch_test_result;
}

static void service_relaunch_test_reset(void)
{
    for (int i = 0; i < g_service_relaunch_test_argc; ++i) free(g_service_relaunch_test_argv[i]);
    g_service_relaunch_test_argc = 0;
    g_service_relaunch_test_result = 0;
}

TEST_FUNC(service_relaunch_reopens_unmanaged_instances,
{
    char bundle[PATH_MAX];
    TEST_CHECK(service_bundle_path("/Applications/Yabai.app/Contents/MacOS/yabai", bundle, sizeof(bundle)), true);
    TEST_CHECK(strcmp(bundle, "/Applications/Yabai.app"), 0);
    TEST_CHECK(service_bundle_path("/usr/local/bin/yabai", bundle, sizeof(bundle)), false);

    /* LaunchServices instances reopen the bundle as a new instance. */
    char *argv[] = { "/Applications/Yabai.app/Contents/MacOS/yabai", "-psn_0_1", NULL };
    service_relaunch_test_reset();
    TEST_CHECK(service_relaunch_unmanaged_with_ops("application.com.asmvik.yabai.1.2", 4242,
                                                   "/Applications/Yabai.app/Contents/MacOS/yabai",
                                                   2, argv, service_relaunch_test_spawn), true);
    TEST_CHECK(g_service_relaunch_test_argc, 9);
    TEST_CHECK(strcmp(g_service_relaunch_test_argv[0], "/bin/sh"), 0);
    TEST_CHECK(strcmp(g_service_relaunch_test_argv[4], "4242"), 0);
    TEST_CHECK(strcmp(g_service_relaunch_test_argv[6], "/usr/bin/open"), 0);
    TEST_CHECK(strcmp(g_service_relaunch_test_argv[7], "-n"), 0);
    TEST_CHECK(strcmp(g_service_relaunch_test_argv[8], "/Applications/Yabai.app"), 0);

    /* Command-line instances rerun the executable with their arguments. */
    char *cli_argv[] = { "yabai", "--config-jsonc", "/tmp/a b.jsonc", NULL };
    service_relaunch_test_reset();
    TEST_CHECK(service_relaunch_unmanaged_with_ops(NULL, 4242, "/usr/local/bin/yabai",
                                                   3, cli_argv, service_relaunch_test_spawn), true);
    TEST_CHECK(g_service_relaunch_test_argc, 9);
    TEST_CHECK(strcmp(g_service_relaunch_test_argv[6], "/usr/local/bin/yabai"), 0);
    TEST_CHECK(strcmp(g_service_relaunch_test_argv[7], "--config-jsonc"), 0);
    TEST_CHECK(strcmp(g_service_relaunch_test_argv[8], "/tmp/a b.jsonc"), 0);

    service_relaunch_test_reset();
    g_service_relaunch_test_result = 1;
    TEST_CHECK(service_relaunch_unmanaged_with_ops(NULL, 4242, "/usr/local/bin/yabai",
                                                   1, cli_argv, service_relaunch_test_spawn), false);
    TEST_CHECK(service_relaunch_unmanaged_with_ops(NULL, 4242, "", 1, cli_argv,
                                                   service_relaunch_test_spawn), false);
    service_relaunch_test_reset();

    /* The real helper script waits for the PID, then execs the command. */
    char marker[] = "/tmp/yabai-relaunch-test.XXXXXX";
    int fd = mkstemp(marker);
    TEST_CHECK(fd >= 0, true);
    if (fd >= 0) {
        close(fd);
        unlink(marker);
        char *touch_argv[] = { "touch", marker, NULL };
        TEST_CHECK(service_relaunch_unmanaged_with_ops(NULL, 999999, "/usr/bin/touch",
                                                       2, touch_argv, service_spawn_detached), true);
        bool created = false;
        for (int i = 0; i < 50 && !created; ++i) {
            created = access(marker, F_OK) == 0;
            if (!created) usleep(100000);
        }
        TEST_CHECK(created, true);
        unlink(marker);
    }
});

TEST_FUNC(safe_exec_reports_child_outcomes,
{
    char *success[] = { "/usr/bin/true", NULL };
    char *failure[] = { "/usr/bin/false", NULL };
    char *signaled[] = { "/bin/sh", "-c", "kill -TERM $$", NULL };

    TEST_CHECK(safe_exec(success, false), 0);
    TEST_CHECK(safe_exec(success, true), 0);
    TEST_CHECK(safe_exec(failure, false), 1);
    TEST_CHECK(safe_exec(signaled, false), 1);

    struct sigaction previous_action;
    struct sigaction ignored_action = { .sa_handler = SIG_IGN };
    sigemptyset(&ignored_action.sa_mask);
    TEST_CHECK(sigaction(SIGCHLD, NULL, &previous_action), 0);
    TEST_CHECK(sigaction(SIGCHLD, &ignored_action, NULL), 0);
    TEST_CHECK(safe_exec(success, false), 0);
    TEST_CHECK(safe_exec(success, true), 0);
    TEST_CHECK(safe_exec(failure, false), 1);
    TEST_CHECK(safe_exec(signaled, false), 1);

    struct sigaction no_wait_action = { .sa_handler = SIG_DFL, .sa_flags = SA_NOCLDWAIT };
    sigemptyset(&no_wait_action.sa_mask);
    TEST_CHECK(sigaction(SIGCHLD, &no_wait_action, NULL), 0);
    TEST_CHECK(safe_exec(success, false), 0);
    TEST_CHECK(safe_exec(failure, false), 1);
    TEST_CHECK(sigaction(SIGCHLD, &previous_action, NULL), 0);

    char output[8];
    char *captured[] = { "/bin/sh", "-c", "printf abcdefgh; printf hidden >&2", NULL };
    TEST_CHECK(safe_exec_capture_until(captured, true, output, sizeof(output), 0), 0);
    TEST_CHECK(strcmp(output, "abcdefg"), 0);
});

TEST_FUNC(safe_exec_deadline_bounds_stalled_commands,
{
    char *stalled[] = { "/bin/sleep", "30", NULL };
    char *quick[] = { "/bin/sh", "-c", "exit 3", NULL };
    char *daemonized[] = { "/bin/sh", "-c", "printf ready; /bin/sleep 3 & exit 0", NULL };

    struct sigaction previous_action;
    struct sigaction ignored_action = { .sa_handler = SIG_IGN };
    sigemptyset(&ignored_action.sa_mask);
    TEST_CHECK(sigaction(SIGCHLD, NULL, &previous_action), 0);
    TEST_CHECK(sigaction(SIGCHLD, &ignored_action, NULL), 0);

    uint64_t start = socket_io_monotonic_ns();
    TEST_CHECK(safe_exec_until(stalled, true, 200), SAFE_EXEC_TIMED_OUT);
    uint64_t elapsed_ms = (socket_io_monotonic_ns() - start) / 1000000ULL;
    TEST_CHECK(elapsed_ms < 1000 + SAFE_EXEC_TIMEOUT_GRACE_MS, true);

    TEST_CHECK(safe_exec_until(quick, true, 5000), 3);

    /* A background descendant inherits stdout; capture must still return
     * once the direct command exits instead of waiting for pipe EOF. */
    char output[16];
    start = socket_io_monotonic_ns();
    TEST_CHECK(safe_exec_capture_until(daemonized, true, output, sizeof(output), 5000), 0);
    elapsed_ms = (socket_io_monotonic_ns() - start) / 1000000ULL;
    TEST_CHECK(elapsed_ms < 5000, true);
    TEST_CHECK(strcmp(output, "ready"), 0);

    TEST_CHECK(sigaction(SIGCHLD, &previous_action, NULL), 0);
});

TEST_FUNC(socket_open_sets_cloexec,
{
    int sockfd = -1;
    TEST_CHECK(socket_open(&sockfd), true);
    if (sockfd != -1) {
        int descriptor_flags = fcntl(sockfd, F_GETFD);
        TEST_CHECK(descriptor_flags != -1, true);
        if (descriptor_flags != -1) {
            TEST_CHECK((descriptor_flags & FD_CLOEXEC) != 0, true);
        }
        close(sockfd);
    }
});

TEST_FUNC(socket_cloexec_helper_sets_flag_and_rejects_invalid_fd,
{
    int sockets[2] = { -1, -1 };
    TEST_CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, sockets), 0);
    if (sockets[0] != -1 && sockets[1] != -1) {
        TEST_CHECK(socket_set_cloexec(sockets[0]), true);
        int descriptor_flags = fcntl(sockets[0], F_GETFD);
        TEST_CHECK(descriptor_flags != -1, true);
        if (descriptor_flags != -1) {
            TEST_CHECK((descriptor_flags & FD_CLOEXEC) != 0, true);
        }
        close(sockets[0]);
        close(sockets[1]);
    }
    TEST_CHECK(socket_set_cloexec(-1), false);
});

TEST_FUNC(socket_address_initializer_enforces_unix_path_boundaries,
{
    struct sockaddr_un address;
    memset(&address, 0xff, sizeof(address));

    TEST_CHECK(socket_address_init(NULL, "/tmp/socket"), false);
    TEST_CHECK(socket_address_init(&address, NULL), false);
    TEST_CHECK(socket_address_init(&address, ""), false);

    char exact_fit[sizeof(address.sun_path)];
    memset(exact_fit, 'a', sizeof(exact_fit) - 1);
    exact_fit[sizeof(exact_fit) - 1] = '\0';
    TEST_CHECK(socket_address_init(&address, exact_fit), true);
    TEST_CHECK(address.sun_family, AF_UNIX);
    TEST_CHECK(strcmp(address.sun_path, exact_fit), 0);

    char too_long[sizeof(address.sun_path) + 1];
    memset(too_long, 'b', sizeof(too_long) - 1);
    too_long[sizeof(too_long) - 1] = '\0';
    TEST_CHECK(socket_address_init(&address, too_long), false);
    TEST_CHECK(address.sun_family, 0);
    TEST_CHECK(address.sun_path[0], '\0');

    char rejected_path[sizeof(address.sun_path) + 1];
    memcpy(rejected_path, "/tmp/", 5);
    memset(rejected_path + 5, 'c', sizeof(address.sun_path) - 5);
    rejected_path[sizeof(address.sun_path)] = '\0';
    int rejected_fd = open(rejected_path, O_CREAT | O_WRONLY, 0600);
    TEST_CHECK(rejected_fd != -1, true);
    if (rejected_fd != -1) close(rejected_fd);
    TEST_CHECK(message_loop_begin(rejected_path), false);
    TEST_CHECK(access(rejected_path, F_OK), 0);
    unlink(rejected_path);
});

TEST_FUNC(scripting_addition_socket_identity_requires_strict_nonroot_uid,
{
    char *saved_sudo_uid = getenv("SUDO_UID") ? strdup(getenv("SUDO_UID")) : NULL;
    char saved_socket_path[MAXLEN];
    snprintf(saved_socket_path, sizeof(saved_socket_path), "%s", g_sa_socket_file);

    char socket_path[MAXLEN];
    TEST_CHECK(scripting_addition_socket_path_for_sudo_uid(NULL, socket_path, sizeof(socket_path)), false);
    TEST_CHECK(scripting_addition_socket_path_for_sudo_uid("", socket_path, sizeof(socket_path)), false);
    TEST_CHECK(scripting_addition_socket_path_for_sudo_uid("1junk", socket_path, sizeof(socket_path)), false);
    TEST_CHECK(scripting_addition_socket_path_for_sudo_uid("+1", socket_path, sizeof(socket_path)), false);
    TEST_CHECK(scripting_addition_socket_path_for_sudo_uid("-1", socket_path, sizeof(socket_path)), false);
    TEST_CHECK(scripting_addition_socket_path_for_sudo_uid(" 1", socket_path, sizeof(socket_path)), false);
    TEST_CHECK(scripting_addition_socket_path_for_sudo_uid("1 ", socket_path, sizeof(socket_path)), false);
    TEST_CHECK(scripting_addition_socket_path_for_sudo_uid("184467440737095516160", socket_path, sizeof(socket_path)), false);
    TEST_CHECK(scripting_addition_socket_path_for_sudo_uid("0", socket_path, sizeof(socket_path)), false);

    uid_t current_uid = getuid();
    char fixture[] = "/private/tmp/yabai-controller-test.XXXXXX";
    char *fixture_root = mkdtemp(fixture);
    char fixture_home[PATH_MAX], fixture_library[PATH_MAX], fixture_caches[PATH_MAX];
    if (current_uid && fixture_root) {
        snprintf(fixture_home, sizeof(fixture_home), "%s/home", fixture_root);
        snprintf(fixture_library, sizeof(fixture_library), "%s/Library", fixture_home);
        snprintf(fixture_caches, sizeof(fixture_caches), "%s/Caches", fixture_library);
        TEST_CHECK(mkdir(fixture_home, 0700), 0);
        TEST_CHECK(mkdir(fixture_library, 0700), 0);
        TEST_CHECK(mkdir(fixture_caches, 0700), 0);
        g_test_runtime_home_override = fixture_home;
        char current_uid_string[32];
        struct yabai_runtime_paths expected;
        snprintf(current_uid_string, sizeof(current_uid_string), "%llu", (unsigned long long) current_uid);
        TEST_CHECK(yabai_runtime_derive_for_uid(current_uid, fixture_home, &expected), true);
        TEST_CHECK(scripting_addition_socket_path_for_sudo_uid(current_uid_string, socket_path, sizeof(socket_path)), true);
        TEST_CHECK(strcmp(socket_path, expected.sa_socket), 0);
        char yabai_dir[PATH_MAX];
        snprintf(yabai_dir, sizeof(yabai_dir), "%s/Library/Caches/yabai", fixture_home);
        TEST_CHECK(access(yabai_dir, F_OK), -1);
        TEST_CHECK(scripting_addition_socket_path_for_sudo_uid(current_uid_string, socket_path, 2), false);
        TEST_CHECK(access(yabai_dir, F_OK), -1);
        g_test_runtime_home_override = NULL;
        rmdir(fixture_caches);
        rmdir(fixture_library);
        rmdir(fixture_home);
        rmdir(fixture_root);
    }

    uid_t nonexistent_uid = (uid_t) -1;
    while (nonexistent_uid > 0 && getpwuid(nonexistent_uid)) --nonexistent_uid;
    TEST_CHECK(nonexistent_uid > 0, true);
    if (nonexistent_uid > 0) {
        char nonexistent_uid_string[32];
        snprintf(nonexistent_uid_string, sizeof(nonexistent_uid_string), "%llu", (unsigned long long) nonexistent_uid);
        TEST_CHECK(scripting_addition_socket_path_for_sudo_uid(nonexistent_uid_string, socket_path, sizeof(socket_path)), false);
    }

    unsetenv("SUDO_UID");
    TEST_CHECK(scripting_addition_set_socket_path(), false);
    setenv("SUDO_UID", "", 1);
    TEST_CHECK(scripting_addition_set_socket_path(), false);

    if (saved_sudo_uid) {
        setenv("SUDO_UID", saved_sudo_uid, 1);
        free(saved_sudo_uid);
    } else {
        unsetenv("SUDO_UID");
    }
    snprintf(g_sa_socket_file, sizeof(g_sa_socket_file), "%s", saved_socket_path);
});

static int scripting_addition_test_close_count;

static size_t scripting_addition_test_write_failure(const void *buffer, size_t size, size_t count, FILE *handle)
{
    (void) buffer;
    (void) size;
    (void) count;
    (void) handle;
    return 0;
}

static int scripting_addition_test_close_success(FILE *handle)
{
    ++scripting_addition_test_close_count;
    return fclose(handle);
}

static int scripting_addition_test_close_failure(FILE *handle)
{
    (void) fclose(handle);
    return EOF;
}

TEST_FUNC(scripting_addition_helpers_propagate_failures_and_use_literal_paths,
{
    TEST_CHECK(scripting_addition_prepare_binary("/path/that/does/not/exist"), false);

    char file_template[] = "/tmp/yabai-sa-write-test.XXXXXX";
    int file_descriptor = mkstemp(file_template);
    TEST_CHECK(file_descriptor != -1, true);
    if (file_descriptor != -1) {
        close(file_descriptor);
        TEST_CHECK(scripting_addition_write_file("payload", 7, file_template, "wb"), true);

        __auto_type saved_close_file = scripting_addition_close_file;
        scripting_addition_test_close_count = 0;
        TEST_OVERRIDE(scripting_addition_write_stream, scripting_addition_test_write_failure);
        scripting_addition_close_file = scripting_addition_test_close_success;
        TEST_CHECK(scripting_addition_write_file("payload", 7, file_template, "wb"), false);
        TEST_CHECK(scripting_addition_test_close_count, 1);

        TEST_RESTORE(scripting_addition_write_stream);
        scripting_addition_close_file = scripting_addition_test_close_failure;
        TEST_CHECK(scripting_addition_write_file("payload", 7, file_template, "wb"), false);
        scripting_addition_close_file = saved_close_file;
        unlink(file_template);
    }

    char directory_template[] = "/tmp/yabai-sa-remove-test.XXXXXX";
    char *directory = mkdtemp(directory_template);
    TEST_CHECK(directory != NULL, true);
    if (directory) {
        char literal_path[PATH_MAX];
        char sentinel_path[PATH_MAX];
        snprintf(literal_path, sizeof(literal_path), "%s/remove;literal", directory);
        snprintf(sentinel_path, sizeof(sentinel_path), "%s/sentinel", directory);
        TEST_CHECK(mkdir(literal_path, 0700), 0);
        FILE *sentinel = fopen(sentinel_path, "w");
        TEST_CHECK(sentinel != NULL, true);
        if (sentinel) fclose(sentinel);

        TEST_CHECK(scripting_addition_remove_path(literal_path), true);
        TEST_CHECK(access(literal_path, F_OK), -1);
        TEST_CHECK(access(sentinel_path, F_OK), 0);

        unlink(sentinel_path);
        rmdir(directory);
    }
});

TEST_FUNC(plist_xml_validator_accepts_xml_characters_and_rejects_invalid_text,
{
    const char forbidden_control[] = { 'a', 0x01, 'b', '\0' };
    const char malformed_utf8[] = { (char) 0xc3, 0x28, '\0' };
    const char bmp_fffe[] = { (char) 0xef, (char) 0xbf, (char) 0xbe, '\0' };
    const char bmp_ffff[] = { (char) 0xef, (char) 0xbf, (char) 0xbf, '\0' };
    const char supplementary_scalar[] = { (char) 0xf0, (char) 0x9f, (char) 0x98, (char) 0x80, '\0' };

    TEST_CHECK(plist_xml_string_is_valid("normal UTF-8: h\xc3\xa9llo"), true);
    TEST_CHECK(plist_xml_string_is_valid("&<>\"'"), true);
    TEST_CHECK(plist_xml_string_is_valid("tab\tnewline\ncarriage-return\r"), true);
    TEST_CHECK(plist_xml_string_is_valid(forbidden_control), false);
    TEST_CHECK(plist_xml_string_is_valid(malformed_utf8), false);
    TEST_CHECK(plist_xml_string_is_valid(bmp_fffe), false);
    TEST_CHECK(plist_xml_string_is_valid(bmp_ffff), false);
    TEST_CHECK(plist_xml_string_is_valid(supplementary_scalar), true);
});

TEST_FUNC(service_install_publishes_complete_plist_atomically,
{
    char directory[] = "/tmp/yabai-service-test.XXXXXX";
    char *created_directory = mkdtemp(directory);
    TEST_CHECK(created_directory != NULL, true);

    if (created_directory) {
        char plist_path[PATH_MAX];
        snprintf(plist_path, sizeof(plist_path), "%s/com.asmvik.yabai.plist", created_directory);
        TEST_CHECK(service_install_internal(plist_path), 0);

        struct stat plist_stat = { 0 };
        TEST_CHECK(stat(plist_path, &plist_stat), 0);
        TEST_CHECK(plist_stat.st_mode & 0777, 0644);

        FILE *plist_file = fopen(plist_path, "r");
        TEST_CHECK(plist_file != NULL, true);
        if (plist_file) {
            char contents[8192] = { 0 };
            size_t length = fread(contents, 1, sizeof(contents) - 1, plist_file);
            TEST_CHECK(ferror(plist_file), 0);
            TEST_CHECK(length > 0, true);
            TEST_CHECK(strstr(contents, "<key>Label</key>") != NULL, true);
            TEST_CHECK(strstr(contents, "<string>com.asmvik.yabai</string>") != NULL, true);
            fclose(plist_file);
        }

        DIR *dir = opendir(created_directory);
        TEST_CHECK(dir != NULL, true);
        if (dir) {
            struct dirent *entry;
            int temporary_files = 0;
            while ((entry = readdir(dir))) {
                if (strncmp(entry->d_name, "com.asmvik.yabai.plist.", strlen("com.asmvik.yabai.plist.")) == 0) ++temporary_files;
            }
            TEST_CHECK(temporary_files, 0);
            closedir(dir);
        }

        unlink(plist_path);
        rmdir(created_directory);
    }
});

TEST_FUNC(utf8_validation_and_json_replacement_are_strict,
{
    static const unsigned char ascii[] = { 'a', 's', 'c', 'i', 'i' };
    static const unsigned char valid_2[] = { 0xc2, 0xa2 };
    static const unsigned char valid_3[] = { 0xe2, 0x82, 0xac };
    static const unsigned char valid_4[] = { 0xf0, 0x9f, 0x98, 0x80 };
    static const unsigned char truncated_2[] = { 0xc2 };
    static const unsigned char truncated_3[] = { 0xe2, 0x82 };
    static const unsigned char truncated_4[] = { 0xf0, 0x9f, 0x98 };
    static const unsigned char continuation[] = { 0x80 };
    static const unsigned char overlong_2[] = { 0xc0, 0xaf };
    static const unsigned char overlong_3[] = { 0xe0, 0x80, 0xaf };
    static const unsigned char overlong_4[] = { 0xf0, 0x80, 0x80, 0xaf };
    static const unsigned char surrogate[] = { 0xed, 0xa0, 0x80 };
    static const unsigned char too_large[] = { 0xf4, 0x90, 0x80, 0x80 };
    static const struct {
        const unsigned char *bytes;
        size_t length;
        bool valid;
    } cases[] = {
        { ascii, sizeof(ascii), true },
        { valid_2, sizeof(valid_2), true },
        { valid_3, sizeof(valid_3), true },
        { valid_4, sizeof(valid_4), true },
        { truncated_2, sizeof(truncated_2), false },
        { truncated_3, sizeof(truncated_3), false },
        { truncated_4, sizeof(truncated_4), false },
        { continuation, sizeof(continuation), false },
        { overlong_2, sizeof(overlong_2), false },
        { overlong_3, sizeof(overlong_3), false },
        { overlong_4, sizeof(overlong_4), false },
        { surrogate, sizeof(surrogate), false },
        { too_large, sizeof(too_large), false },
    };

    for (int i = 0; i < array_count(cases); ++i) {
        TEST_CHECK(utf8_validate_bytes(cases[i].bytes, cases[i].length), cases[i].valid);
    }

    bool temp_storage_ready = test_temp_storage_ensure(KILOBYTES(64));
    TEST_CHECK(temp_storage_ready, true);
    if (!temp_storage_ready) return result;

    TEST_SAVE(g_temp_storage.used);
    ts_reset();

    char valid_string[] = { 'x', (char) 0xc2, (char) 0xa2, (char) 0xe2, (char) 0x82,
                            (char) 0xac, (char) 0xf0, (char) 0x9f, (char) 0x98, (char) 0x80, 0 };
    TEST_CHECK(utf8_validate_string(valid_string), true);
    TEST_CHECK(ts_string_escape(valid_string) == NULL, true);

    char malformed[] = { 'a', (char) 0xc0, (char) 0xaf, 'b', 0 };
    TEST_CHECK(utf8_validate_string(malformed), false);
    char *escaped = ts_string_escape(malformed);
    TEST_CHECK(escaped != NULL, true);
    TEST_CHECK(strcmp(escaped, "a\\ufffd\\ufffdb"), 0);

    char json_buffer[128];
    int json_length = snprintf(json_buffer, sizeof(json_buffer), "\"%s\"", escaped);
    TEST_CHECK(json_length > 0 && json_length < (int) sizeof(json_buffer), true);
    NSData *json_data = [NSData dataWithBytes:json_buffer length:(NSUInteger) json_length];
    NSError *json_error = nil;
    NSString *json_string = [NSJSONSerialization JSONObjectWithData:json_data options:NSJSONReadingFragmentsAllowed error:&json_error];
    static const unsigned char expected_bytes[] = { 'a', 0xef, 0xbf, 0xbd, 0xef, 0xbf, 0xbd, 'b' };
    NSString *expected_string = [[NSString alloc] initWithBytes:expected_bytes length:sizeof(expected_bytes) encoding:NSUTF8StringEncoding];
    TEST_CHECK(json_error == nil, true);
    TEST_CHECK(json_string != nil, true);
    TEST_CHECK([json_string isEqualToString:expected_string], true);
    [expected_string release];

});

TEST_FUNC(serialization_string_escaping_is_strict,
{
    bool temp_storage_ready = test_temp_storage_ensure(KILOBYTES(64));
    TEST_CHECK(temp_storage_ready, true);
    if (!temp_storage_ready) return result;

    TEST_SAVE(g_temp_storage.used);
    ts_reset();

    char xml_input[] = "amp& lt< gt> quote\" apos'";
    char *xml_escaped = plist_xml_escape(xml_input);
    TEST_CHECK(xml_escaped != NULL, true);
    TEST_CHECK(strcmp(xml_escaped, "amp&amp; lt&lt; gt&gt; quote&quot; apos&apos;") == 0, true);
    free(xml_escaped);

    char *old_user = getenv("USER") ? strdup(getenv("USER")) : NULL;
    char *old_path = getenv("PATH") ? strdup(getenv("PATH")) : NULL;
    setenv("USER", "user&<>\"'", 1);
    setenv("PATH", "/bin:/tmp/a&b<c>d\"e'f", 1);
    int plist_length = 0;
    char *plist = populate_plist(&plist_length);
    TEST_CHECK(plist != NULL, true);
    TEST_CHECK(plist_length == (int) strlen(plist), true);
    TEST_CHECK(strstr(plist, "<string>/bin:/tmp/a&amp;b&lt;c&gt;d&quot;e&apos;f</string>") != NULL, true);
    TEST_CHECK(strstr(plist, "/tmp/yabai_user&amp;&lt;&gt;&quot;&apos;.out.log") != NULL, true);
    TEST_CHECK(strstr(plist, "/tmp/yabai_user&amp;&lt;&gt;&quot;&apos;.err.log") != NULL, true);

    NSData *plist_data = [NSData dataWithBytes:plist length:(NSUInteger)plist_length];
    NSError *plist_error = nil;
    id plist_object = [NSPropertyListSerialization propertyListWithData:plist_data options:NSPropertyListImmutable format:nil error:&plist_error];
    TEST_CHECK(plist_object != nil, true);
    NSDictionary *plist_dictionary = (NSDictionary *) plist_object;
    TEST_CHECK([[[plist_dictionary objectForKey:@"EnvironmentVariables"] objectForKey:@"PATH"] isEqualToString:@"/bin:/tmp/a&b<c>d\"e'f"], true);
    TEST_CHECK([[plist_dictionary objectForKey:@"StandardOutPath"] isEqualToString:@"/tmp/yabai_user&<>\"'.out.log"], true);
    TEST_CHECK([[plist_dictionary objectForKey:@"StandardErrorPath"] isEqualToString:@"/tmp/yabai_user&<>\"'.err.log"], true);
    TEST_CHECK([[plist_dictionary objectForKey:@"ProgramArguments"] count], (NSUInteger) 1);
    free(plist);
    if (old_user) { setenv("USER", old_user, 1); free(old_user); } else { unsetenv("USER"); }
    if (old_path) { setenv("PATH", old_path, 1); free(old_path); } else { unsetenv("PATH"); }

    ts_reset();
    char json_input[] = "quote\" backslash\\ newline\n tab\t control\x01";
    char *json_escaped = ts_string_escape(json_input);
    TEST_CHECK(strcmp(json_escaped, "quote\\\" backslash\\\\ newline\\n tab\\t control\\u0001") == 0, true);
    char expected_json[256];
    snprintf(expected_json, sizeof(expected_json), "%s", json_escaped);
    NSString *json_original = [NSString stringWithUTF8String:json_input];

    ts_reset();
    struct rule rule = {0};
    rule.label = json_input;
    rule.identifier = json_input;
    rule.effects.scratchpad = json_input;
    FILE *rule_file = tmpfile();
    TEST_CHECK(rule_file != NULL, true);
    rule_serialize(rule_file, &rule, 7);
    rewind(rule_file);
    char rule_buffer[2048] = {0};
    fread(rule_buffer, 1, sizeof(rule_buffer)-1, rule_file);
    fclose(rule_file);
    char expected_rule_label[256];
    char expected_rule_identifier[256];
    char expected_rule_scratchpad[256];
    snprintf(expected_rule_label, sizeof(expected_rule_label), "\"label\":\"%s\"", expected_json);
    snprintf(expected_rule_identifier, sizeof(expected_rule_identifier), "\"identifier\":\"%s\"", expected_json);
    snprintf(expected_rule_scratchpad, sizeof(expected_rule_scratchpad), "\"scratchpad\":\"%s\"", expected_json);
    TEST_CHECK(strstr(rule_buffer, expected_rule_label) != NULL, true);
    TEST_CHECK(strstr(rule_buffer, expected_rule_identifier) != NULL, true);
    TEST_CHECK(strstr(rule_buffer, expected_rule_scratchpad) != NULL, true);
    NSData *rule_data = [NSData dataWithBytes:rule_buffer length:strlen(rule_buffer)];
    NSError *rule_error = nil;
    NSDictionary *rule_json = [NSJSONSerialization JSONObjectWithData:rule_data options:0 error:&rule_error];
    TEST_CHECK(rule_json != nil, true);
    TEST_CHECK([[rule_json objectForKey:@"label"] isEqualToString:json_original], true);
    TEST_CHECK([[rule_json objectForKey:@"identifier"] isEqualToString:json_original], true);
    TEST_CHECK([[rule_json objectForKey:@"scratchpad"] isEqualToString:json_original], true);

    struct signal signal = {0};
    signal.label = json_input;
    signal.command = json_input;
    FILE *signal_file = tmpfile();
    TEST_CHECK(signal_file != NULL, true);
    event_signal_serialize(signal_file, &signal, SIGNAL_APPLICATION_LAUNCHED, 3);
    rewind(signal_file);
    char signal_buffer[2048] = {0};
    fread(signal_buffer, 1, sizeof(signal_buffer)-1, signal_file);
    fclose(signal_file);
    char expected_signal_label[256];
    char expected_signal_action[256];
    snprintf(expected_signal_label, sizeof(expected_signal_label), "\"label\":\"%s\"", expected_json);
    snprintf(expected_signal_action, sizeof(expected_signal_action), "\"action\":\"%s\"", expected_json);
    TEST_CHECK(strstr(signal_buffer, expected_signal_label) != NULL, true);
    TEST_CHECK(strstr(signal_buffer, expected_signal_action) != NULL, true);
    NSData *signal_data = [NSData dataWithBytes:signal_buffer length:strlen(signal_buffer)];
    NSError *signal_error = nil;
    NSDictionary *signal_json = [NSJSONSerialization JSONObjectWithData:signal_data options:0 error:&signal_error];
    TEST_CHECK(signal_json != nil, true);
    TEST_CHECK([[signal_json objectForKey:@"label"] isEqualToString:json_original], true);
    TEST_CHECK([[signal_json objectForKey:@"action"] isEqualToString:json_original], true);

    ts_reset();
    struct window applicationless_window = { .id = 0, .scratchpad = json_input };
    FILE *window_file = tmpfile();
    TEST_CHECK(window_file != NULL, true);
    if (window_file) {
        uint64_t window_flags = WINDOW_PROPERTY_PID |
                                WINDOW_PROPERTY_APP |
                                WINDOW_PROPERTY_SCRATCHPAD |
                                WINDOW_PROPERTY_IS_HIDDEN;
        window_serialize(window_file, &applicationless_window, window_flags);
        rewind(window_file);
        char window_buffer[2048] = {0};
        fread(window_buffer, 1, sizeof(window_buffer)-1, window_file);
        fclose(window_file);

        NSData *window_data = [NSData dataWithBytes:window_buffer length:strlen(window_buffer)];
        NSError *window_error = nil;
        NSDictionary *window_json = [NSJSONSerialization JSONObjectWithData:window_data options:0 error:&window_error];
        TEST_CHECK(window_json != nil, true);
        TEST_CHECK([[window_json objectForKey:@"pid"] intValue], 0);
        TEST_CHECK([[window_json objectForKey:@"app"] isEqualToString:@"<unknown>"], true);
        TEST_CHECK([[window_json objectForKey:@"scratchpad"] isEqualToString:json_original], true);
        TEST_CHECK([[window_json objectForKey:@"is-hidden"] boolValue], false);
    }
    TEST_CHECK(window_serialize_is_hidden(&applicationless_window), false);

    const UInt8 role_bytes[] = { 'r', 'o', 'l', 'e', '"', '\\', '\n', '\t', 0x01 };
    const UInt8 subrole_bytes[] = { 's', 'u', 'b', 'r', 'o', 'l', 'e', '"', '\\', '\n', '\t', 0x02 };
    const UInt8 identifier_bytes[] = { 'i', 'd', 'e', 'n', 't', 'i', 'f', 'i', 'e', 'r', '"', '\\', '\n', '\t', 0x03 };
    struct window role_window = {0};
    role_window.role = CFStringCreateWithBytes(NULL, role_bytes, sizeof(role_bytes), kCFStringEncodingUTF8, false);
    role_window.subrole = CFStringCreateWithBytes(NULL, subrole_bytes, sizeof(subrole_bytes), kCFStringEncodingUTF8, false);
    role_window.identifier = CFStringCreateWithBytes(NULL, identifier_bytes, sizeof(identifier_bytes), kCFStringEncodingUTF8, false);
    TEST_CHECK(role_window.role != NULL, true);
    TEST_CHECK(role_window.subrole != NULL, true);
    TEST_CHECK(role_window.identifier != NULL, true);

    if (role_window.role && role_window.subrole && role_window.identifier) {
        ts_reset();
        FILE *role_file = tmpfile();
        TEST_CHECK(role_file != NULL, true);
        if (role_file) {
            window_serialize(role_file, &role_window, WINDOW_PROPERTY_ROLE | WINDOW_PROPERTY_SUBROLE | WINDOW_PROPERTY_IDENTIFIER);
            rewind(role_file);
            char role_buffer[2048] = {0};
            fread(role_buffer, 1, sizeof(role_buffer) - 1, role_file);
            fclose(role_file);

            NSData *role_data = [NSData dataWithBytes:role_buffer length:strlen(role_buffer)];
            NSError *role_error = nil;
            NSDictionary *role_json = [NSJSONSerialization JSONObjectWithData:role_data options:0 error:&role_error];
            TEST_CHECK(role_json != nil, true);
            TEST_CHECK([[role_json objectForKey:@"role"] isEqualToString:(NSString *) role_window.role], true);
            TEST_CHECK([[role_json objectForKey:@"subrole"] isEqualToString:(NSString *) role_window.subrole], true);
            TEST_CHECK([[role_json objectForKey:@"identifier"] isEqualToString:(NSString *) role_window.identifier], true);
        }
    }

    if (role_window.role) CFRelease(role_window.role);
    if (role_window.subrole) CFRelease(role_window.subrole);
    if (role_window.identifier) CFRelease(role_window.identifier);

    struct space_label *saved_space_labels = g_space_manager.labels;
    g_space_manager.labels = NULL;
    struct view labeled_view = { .sid = 0x7fffffe0ULL };
    space_manager_set_label_for_space(&g_space_manager, labeled_view.sid, strdup(json_input));
    ts_reset();
    FILE *view_file = tmpfile();
    TEST_CHECK(view_file != NULL, true);
    if (view_file) {
        view_serialize(view_file, &labeled_view, SPACE_PROPERTY_LABEL);
        rewind(view_file);
        char view_buffer[2048] = {0};
        fread(view_buffer, 1, sizeof(view_buffer)-1, view_file);
        fclose(view_file);

        NSData *view_data = [NSData dataWithBytes:view_buffer length:strlen(view_buffer)];
        NSError *view_error = nil;
        NSDictionary *view_json = [NSJSONSerialization JSONObjectWithData:view_data options:0 error:&view_error];
        TEST_CHECK(view_json != nil, true);
        TEST_CHECK([[view_json objectForKey:@"label"] isEqualToString:json_original], true);
    }
    space_manager_remove_label_for_space(&g_space_manager, labeled_view.sid);
    buf_free(g_space_manager.labels);
    g_space_manager.labels = saved_space_labels;

});

TEST_FUNC(scratch_string_helpers_bound_unbounded_input_instead_of_exiting,
{
    //
    // ts_string_copy, ts_cfstring_copy, and ts_string_escape bump-allocate from a
    // fixed-size scratch arena shared by every event; an unbounded window title,
    // application name, or escaped string previously exceeded it and exit()ed the
    // whole daemon. Confirm each helper instead truncates to
    // TS_UNBOUNDED_STRING_MAX_BYTES and returns a result without terminating.
    //
    bool temp_storage_ready = test_temp_storage_ensure(KILOBYTES(64));
    TEST_CHECK(temp_storage_ready, true);
    if (!temp_storage_ready) return result;

    size_t oversized_length = (size_t) TS_UNBOUNDED_STRING_MAX_BYTES * 2;
    char *oversized = malloc(oversized_length + 1);
    TEST_CHECK(oversized != NULL, true);
    if (!oversized) return result;
    memset(oversized, 'a', oversized_length);
    oversized[oversized_length] = '\0';

    TEST_SAVE(g_temp_storage.used);
    ts_reset();
    char *copied = ts_string_copy(oversized);
    TEST_CHECK(copied != NULL, true);
    TEST_CHECK(strlen(copied), (size_t) TS_UNBOUNDED_STRING_MAX_BYTES);

    ts_reset();
    oversized[0] = '"';
    char *escaped = ts_string_escape(oversized);
    TEST_CHECK(escaped != NULL, true);
    TEST_CHECK(strlen(escaped) <= (size_t) TS_UNBOUNDED_STRING_MAX_BYTES + 6, true);
    TEST_CHECK(strncmp(escaped, "\\\"", 2) == 0, true);
    free(oversized);

    ts_reset();
    CFMutableStringRef oversized_cfstring = CFStringCreateMutable(NULL, 0);
    TEST_CHECK(oversized_cfstring != NULL, true);
    if (oversized_cfstring) {
        for (size_t i = 0; i < oversized_length; ++i) {
            CFStringAppendCString(oversized_cfstring, "a", kCFStringEncodingUTF8);
        }
        //
        // ts_cfstring_copy caps the UTF-16 length to TS_UNBOUNDED_STRING_MAX_BYTES / 3
        // (integer division) so the worst-case 3-byte-per-unit UTF-8 encoding stays
        // within the bound; for this all-ASCII input the UTF-8 length equals that
        // capped UTF-16 length exactly.
        //
        char *cfcopied = ts_cfstring_copy(oversized_cfstring);
        TEST_CHECK(cfcopied != NULL, true);
        TEST_CHECK(strlen(cfcopied), (size_t) TS_UNBOUNDED_STRING_MAX_BYTES / 3);
        CFRelease(oversized_cfstring);
    }

    ts_reset();
});

TEST_FUNC(window_and_space_serializers_round_trip_safe_escaped_and_absent_strings,
{
    bool temp_storage_ready = test_temp_storage_ensure(KILOBYTES(64));
    TEST_CHECK(temp_storage_ready, true);
    if (!temp_storage_ready) return result;

    TEST_SAVE(g_temp_storage.used);
    char *forms[] = {
        "ordinary-safe-value",
        "quote\" backslash\\ newline\n tab\t control\x01",
        NULL
    };

    for (int i = 0; i < array_count(forms); ++i) {
        char *value = forms[i];
        NSString *expected = value ? [NSString stringWithUTF8String:value] : @"";
        struct window window = { .scratchpad = value };
        if (value) {
            window.role = CFStringCreateWithCString(NULL, value, kCFStringEncodingUTF8);
            window.subrole = CFStringCreateWithCString(NULL, value, kCFStringEncodingUTF8);
            window.identifier = CFStringCreateWithCString(NULL, value, kCFStringEncodingUTF8);
        }

        ts_reset();
        FILE *file = tmpfile();
        TEST_CHECK(file != NULL, true);
        if (file) {
            window_serialize(file, &window, WINDOW_PROPERTY_SCRATCHPAD | WINDOW_PROPERTY_ROLE | WINDOW_PROPERTY_SUBROLE | WINDOW_PROPERTY_IDENTIFIER);
            rewind(file);
            char buffer[2048] = {0};
            fread(buffer, 1, sizeof(buffer) - 1, file);
            fclose(file);

            NSData *data = [NSData dataWithBytes:buffer length:strlen(buffer)];
            NSError *error = nil;
            NSDictionary *json = [NSJSONSerialization JSONObjectWithData:data options:0 error:&error];
            TEST_CHECK(error == nil, true);
            TEST_CHECK(json != nil, true);
            TEST_CHECK([[json objectForKey:@"scratchpad"] isEqualToString:expected], true);
            TEST_CHECK([[json objectForKey:@"role"] isEqualToString:expected], true);
            TEST_CHECK([[json objectForKey:@"subrole"] isEqualToString:expected], true);
            TEST_CHECK([[json objectForKey:@"identifier"] isEqualToString:expected], true);
        }

        if (window.role) CFRelease(window.role);
        if (window.subrole) CFRelease(window.subrole);
        if (window.identifier) CFRelease(window.identifier);
    }

    struct space_label *saved_space_labels = g_space_manager.labels;
    g_space_manager.labels = NULL;
    struct view view = { .sid = 0x7fffffdfULL };

    for (int i = 0; i < array_count(forms); ++i) {
        char *value = forms[i];
        NSString *expected = value ? [NSString stringWithUTF8String:value] : @"";
        if (value) space_manager_set_label_for_space(&g_space_manager, view.sid, strdup(value));

        ts_reset();
        FILE *file = tmpfile();
        TEST_CHECK(file != NULL, true);
        if (file) {
            view_serialize(file, &view, SPACE_PROPERTY_LABEL);
            rewind(file);
            char buffer[2048] = {0};
            fread(buffer, 1, sizeof(buffer) - 1, file);
            fclose(file);

            NSData *data = [NSData dataWithBytes:buffer length:strlen(buffer)];
            NSError *error = nil;
            NSDictionary *json = [NSJSONSerialization JSONObjectWithData:data options:0 error:&error];
            TEST_CHECK(error == nil, true);
            TEST_CHECK(json != nil, true);
            TEST_CHECK([[json objectForKey:@"label"] isEqualToString:expected], true);
        }

        space_manager_remove_label_for_space(&g_space_manager, view.sid);
    }

    buf_free(g_space_manager.labels);
    g_space_manager.labels = saved_space_labels;
});

TEST_FUNC(window_identifiers_round_trip_space_references_and_selectors,
    struct space_window_inventory_test_fixture fixture;
    space_window_inventory_test_begin(&fixture);
    struct window windows[] = {{.id = INT_MAX}, {.id = UINT32_C(2147483648)}, {.id = UINT32_MAX}};
    struct window_server_window_record records[3] = {0};
    for (int i = 0; i < array_count(windows); ++i) {
        table_add(&g_window_manager.window, &windows[i].id, &windows[i]);
        records[i].id = windows[i].id;
        records[i].valid_fields = WINDOW_SERVER_WINDOW_FIELD_BASE;
        char decimal[32] = {0};
        snprintf(decimal, sizeof(decimal), "%" PRIu32, windows[i].id);
        char *cursor = decimal;
        struct selector selected = parse_window_selector(NULL, &cursor, NULL, false);
        TEST_CHECK(selected.window, &windows[i]);
    }
    uint32_t wid = 0;
    TEST_CHECK(parse_window_id(message_test_token("0"), &wid), false);
    TEST_CHECK(parse_window_id(message_test_token("-1"), &wid), false);
    TEST_CHECK(parse_window_id(message_test_token("4294967296"), &wid), false);
    space_window_inventory_set_snapshot(records, 3);
    CFArrayRef candidates = space_window_inventory_candidates(records, 3);
    space_window_inventory_test.candidate_result = candidates;
    struct window_node root = { .window_count = 1, .window_list = {UINT32_MAX}, .window_order = {UINT32_MAX} };
    struct view view = { .sid = 33, .root = &root };
    char *json = NULL;
    size_t length = 0;
    FILE *stream = open_memstream(&json, &length);
    TEST_CHECK(stream != NULL, true);
    if (stream) {
        view_serialize(stream, &view, SPACE_PROPERTY_WINDOWS | SPACE_PROPERTY_FIRST_WINDOW | SPACE_PROPERTY_LAST_WINDOW);
        TEST_CHECK(fclose(stream), 0);
        TEST_CHECK(strstr(json, "\"windows\":[2147483647, 2147483648, 4294967295]") != NULL, true);
        TEST_CHECK(strstr(json, "\"first-window\":4294967295") != NULL, true);
        TEST_CHECK(strstr(json, "\"last-window\":4294967295") != NULL, true);
        free(json);
    }
    CFRelease(candidates);
    space_window_inventory_test_end(&fixture);
)

TEST_FUNC(identifier_serializers_preserve_full_unsigned_domains,
{
    char *output = NULL;
    size_t output_length = 0;
    FILE *stream = open_memstream(&output, &output_length);
    TEST_CHECK(stream != NULL, true);
    if (stream) {
        struct window window = { .id = UINT32_MAX };
        window_serialize(stream, &window, WINDOW_PROPERTY_ID);
        TEST_CHECK(fclose(stream), 0);
        TEST_CHECK(strstr(output, "\"id\":4294967295") != NULL, true);
        free(output);
    }

    output = NULL;
    output_length = 0;
    stream = open_memstream(&output, &output_length);
    TEST_CHECK(stream != NULL, true);
    if (stream) {
        display_serialize(stream, UINT32_MAX, DISPLAY_PROPERTY_ID);
        TEST_CHECK(fclose(stream), 0);
        TEST_CHECK(strstr(output, "\"id\":4294967295") != NULL, true);
        free(output);
    }

    output = NULL;
    output_length = 0;
    stream = open_memstream(&output, &output_length);
    TEST_CHECK(stream != NULL, true);
    if (stream) {
        struct view view = { .sid = UINT64_MAX };
        view_serialize(stream, &view, SPACE_PROPERTY_ID);
        TEST_CHECK(fclose(stream), 0);
        TEST_CHECK(strstr(output, "\"id\":18446744073709551615") != NULL, true);
        free(output);
    }
})

TEST_FUNC(view_stack_window_node_rejects_full_node_without_mutation,
{
    struct window_node node = {0};
    struct window window = {0};

    for (int i = 0; i < NODE_MAX_WINDOW_COUNT; ++i) {
        node.window_list[i] = 100 + i;
        node.window_order[i] = 200 + i;
    }

    node.window_count = NODE_MAX_WINDOW_COUNT;
    window.id = 999;

    TEST_CHECK(view_stack_window_node(&node, &window), false);
    TEST_CHECK(node.window_count, NODE_MAX_WINDOW_COUNT);
    TEST_CHECK(node.window_list[0], 100);
    TEST_CHECK(node.window_order[0], 200);
});

TEST_FUNC(view_find_window_list_expands_for_full_stack_node,
{
    bool temp_storage_ready = test_temp_storage_ensure(KILOBYTES(64));
    TEST_CHECK(temp_storage_ready, true);
    if (!temp_storage_ready) return result;

    TEST_SAVE(g_temp_storage.used);
    ts_reset();

    struct view view = {0};
    struct window_node root = {0};
    view.root = &root;

    for (int i = 0; i < NODE_MAX_WINDOW_COUNT; ++i) {
        root.window_list[i] = 300 + i;
    }

    root.window_count = NODE_MAX_WINDOW_COUNT;

    int window_count = 0;
    uint32_t *window_list = view_find_window_list(&view, &window_count);

    TEST_CHECK(window_count, NODE_MAX_WINDOW_COUNT);
    TEST_CHECK(window_list[0], 300);
    TEST_CHECK(window_list[NODE_MAX_WINDOW_COUNT - 1], 300 + NODE_MAX_WINDOW_COUNT - 1);

});

TEST_FUNC(mouse_click_state_ordinary_drag_does_not_poison_consumed_click,
{
    struct mouse_state mouse_state = {0};
    struct mouse_click_state *left_click = mouse_click_state_for_event(&mouse_state, kCGEventLeftMouseDown);

    mouse_click_state_mouse_down(left_click, false);
    TEST_CHECK(left_click->drag_detected, false);
    mouse_click_state_mouse_dragged(left_click);
    struct mouse_click_state_up_result ordinary_mouse_up = mouse_click_state_mouse_up(left_click);

    TEST_CHECK(ordinary_mouse_up.consume, false);
    TEST_CHECK(ordinary_mouse_up.repost, false);
    TEST_CHECK(left_click->drag_detected, false);

    mouse_click_state_mouse_down(left_click, true);
    struct mouse_click_state_up_result consumed_mouse_up = mouse_click_state_mouse_up(left_click);

    TEST_CHECK(consumed_mouse_up.consume, true);
    TEST_CHECK(consumed_mouse_up.repost, true);

    mouse_click_state_clear(left_click);
    TEST_CHECK(left_click->down_event == NULL, true);
    TEST_CHECK(left_click->consume, false);
    TEST_CHECK(left_click->drag_detected, false);
});

TEST_FUNC(mouse_click_state_tracks_chorded_buttons_independently,
{
    struct mouse_state mouse_state = {0};
    int left_event_token;
    int right_event_token;
    struct mouse_click_state *left_click = mouse_click_state_for_event(&mouse_state, kCGEventLeftMouseDown);
    struct mouse_click_state *right_click = mouse_click_state_for_event(&mouse_state, kCGEventRightMouseDown);

    mouse_click_state_mouse_down(left_click, true);
    left_click->down_event = (CGEventRef) &left_event_token;
    mouse_click_state_mouse_down(right_click, true);
    right_click->down_event = (CGEventRef) &right_event_token;

    struct mouse_click_state_up_result right_up = mouse_click_state_mouse_up(mouse_click_state_for_event(&mouse_state, kCGEventRightMouseUp));
    TEST_CHECK(right_up.consume, true);
    TEST_CHECK(right_up.repost, true);
    mouse_click_state_clear(right_click);
    TEST_CHECK(right_click->down_event == NULL, true);
    TEST_CHECK(left_click->consume, true);
    TEST_CHECK(left_click->down_event == (CGEventRef) &left_event_token, true);

    struct mouse_click_state_up_result left_up = mouse_click_state_mouse_up(mouse_click_state_for_event(&mouse_state, kCGEventLeftMouseUp));
    TEST_CHECK(left_up.consume, true);
    TEST_CHECK(left_up.repost, true);
    mouse_click_state_clear(left_click);

    mouse_click_state_mouse_down(right_click, true);
    right_click->down_event = (CGEventRef) &right_event_token;
    mouse_click_state_mouse_down(left_click, true);
    left_click->down_event = (CGEventRef) &left_event_token;

    left_up = mouse_click_state_mouse_up(mouse_click_state_for_event(&mouse_state, kCGEventLeftMouseUp));
    TEST_CHECK(left_up.consume, true);
    TEST_CHECK(left_up.repost, true);
    mouse_click_state_clear(left_click);
    TEST_CHECK(left_click->down_event == NULL, true);
    TEST_CHECK(right_click->consume, true);
    TEST_CHECK(right_click->down_event == (CGEventRef) &right_event_token, true);

    right_up = mouse_click_state_mouse_up(mouse_click_state_for_event(&mouse_state, kCGEventRightMouseUp));
    TEST_CHECK(right_up.consume, true);
    TEST_CHECK(right_up.repost, true);
    mouse_click_state_clear(right_click);
});

TEST_FUNC(mouse_action_classifies_buttons_and_modifiers,
{
    CGEventFlags alt = kCGEventFlagMaskAlternate;
    CGEventFlags shift = kCGEventFlagMaskShift;

    TEST_CHECK(mouse_action_for_event(kCGEventLeftMouseDown, alt, MOUSE_MOD_ALT, MOUSE_MODE_MOVE, MOUSE_MODE_RESIZE), MOUSE_MODE_MOVE);
    TEST_CHECK(mouse_action_for_event(kCGEventRightMouseDown, alt, MOUSE_MOD_ALT, MOUSE_MODE_MOVE, MOUSE_MODE_RESIZE), MOUSE_MODE_RESIZE);
    TEST_CHECK(mouse_action_for_event(kCGEventLeftMouseDown, shift, MOUSE_MOD_ALT, MOUSE_MODE_MOVE, MOUSE_MODE_RESIZE), MOUSE_MODE_NONE);
    TEST_CHECK(mouse_action_for_event(kCGEventRightMouseDown, alt | shift, MOUSE_MOD_ALT, MOUSE_MODE_MOVE, MOUSE_MODE_RESIZE), MOUSE_MODE_NONE);
    TEST_CHECK(mouse_action_for_event(kCGEventMouseMoved, alt, MOUSE_MOD_ALT, MOUSE_MODE_MOVE, MOUSE_MODE_RESIZE), MOUSE_MODE_NONE);
});

TEST_FUNC(mouse_queued_action_is_immutable_across_configuration_changes,
{
    struct mouse_state mouse_state = {0};
    mouse_state_set_modifier(&mouse_state, MOUSE_MOD_ALT);
    mouse_state_set_action1(&mouse_state, MOUSE_MODE_MOVE);
    mouse_state_set_action2(&mouse_state, MOUSE_MODE_RESIZE);

    enum mouse_mode queued_action = mouse_action_for_event(kCGEventLeftMouseDown,
                                                           kCGEventFlagMaskAlternate,
                                                           mouse_state.modifier,
                                                           mouse_state.action1,
                                                           mouse_state.action2);

    mouse_state_set_modifier(&mouse_state, MOUSE_MOD_SHIFT);
    mouse_state_set_action1(&mouse_state, MOUSE_MODE_RESIZE);
    mouse_state_set_action2(&mouse_state, MOUSE_MODE_MOVE);

    TEST_CHECK(queued_action, MOUSE_MODE_MOVE);
    TEST_CHECK(mouse_action_for_event(kCGEventLeftMouseDown,
                                      kCGEventFlagMaskAlternate,
                                      mouse_state.modifier,
                                      mouse_state.action1,
                                      mouse_state.action2), MOUSE_MODE_NONE);
    TEST_CHECK(mouse_action_for_event(kCGEventLeftMouseDown,
                                      kCGEventFlagMaskShift,
                                      mouse_state.modifier,
                                      mouse_state.action1,
                                      mouse_state.action2), MOUSE_MODE_RESIZE);
});

TEST_FUNC(mouse_unclassified_action_does_not_begin_gesture,
{
    struct mouse_state mouse_state = {
        .current_action = MOUSE_MODE_NONE,
        .active_button = MOUSE_BUTTON_NONE,
        .down_location = { 11.0f, 12.0f },
        .window_frame = { { 13.0f, 14.0f }, { 15.0f, 16.0f } },
        .direction = HANDLE_TOP
    };
    struct window window = { .frame = { { 20.0f, 30.0f }, { 400.0f, 300.0f } } };
    CGPoint point = { 40.0f, 50.0f };
    enum mouse_mode action = mouse_action_for_event(kCGEventLeftMouseDown, 0, MOUSE_MOD_ALT, MOUSE_MODE_MOVE, MOUSE_MODE_RESIZE);

    TEST_CHECK(action, MOUSE_MODE_NONE);
    TEST_CHECK(mouse_drag_begin(&mouse_state, action, kCGMouseButtonLeft, &window, point), false);
    TEST_CHECK(mouse_state.window == NULL, true);
    TEST_CHECK(mouse_state.current_action, MOUSE_MODE_NONE);
    TEST_CHECK(mouse_state.active_button, MOUSE_BUTTON_NONE);
    TEST_CHECK(mouse_state.down_location.x, 11.0f);
    TEST_CHECK(mouse_state.down_location.y, 12.0f);
    TEST_CHECK(mouse_state.window_frame.origin.x, 13.0f);
    TEST_CHECK(mouse_state.window_frame.origin.y, 14.0f);
    TEST_CHECK(mouse_state.window_frame.size.width, 15.0f);
    TEST_CHECK(mouse_state.window_frame.size.height, 16.0f);
    TEST_CHECK(mouse_state.direction, HANDLE_TOP);
});

TEST_FUNC(mouse_resize_latches_live_bsp_policy_for_the_gesture,
{
    struct mouse_state mouse_state = {
        .bsp_live_resize = true,
        .current_action = MOUSE_MODE_NONE,
        .active_button = MOUSE_BUTTON_NONE
    };
    struct window window = { .frame = { { 20.0f, 30.0f }, { 400.0f, 300.0f } } };
    TEST_CHECK(mouse_drag_begin(&mouse_state, MOUSE_MODE_RESIZE, kCGMouseButtonRight,
                                &window, CGPointMake(350.0f, 250.0f)), true);
    TEST_CHECK(mouse_state.bsp_live_resize_active, true);
    TEST_CHECK(mouse_state.bsp_live_resize_applied, false);
    mouse_state.bsp_live_resize = false;
    TEST_CHECK(mouse_state.bsp_live_resize_active, true);
    TEST_CHECK(mouse_drag_reset_if_owner(&mouse_state, kCGMouseButtonRight), true);
    TEST_CHECK(mouse_state.bsp_live_resize_active, false);
    TEST_CHECK(mouse_state.bsp_live_resize_applied, false);
});

static int g_mouse_drag_move_call_count;
static struct window *g_mouse_drag_move_window;
static int g_mouse_drag_resize_call_count;
static CGRect g_mouse_drag_resize_frames[16];
static uint64_t g_mouse_drag_resize_time;
static int g_mouse_drop_adjust_call_count;
static struct mouse_window_info g_mouse_drop_adjust_info;
static int g_mouse_bsp_live_resize_call_count;
static int g_mouse_bsp_live_resize_direction;
static float g_mouse_bsp_live_resize_dx;
static float g_mouse_bsp_live_resize_dy;
static enum window_op_error g_mouse_bsp_live_resize_result;
static struct window_node *g_mouse_bsp_live_resize_node;
static bool g_native_resize_space_visible;
static int g_native_resize_schedule_count;
static uint32_t g_native_resize_scheduled_generation;
static uint64_t g_native_resize_scheduled_delay;
static bool g_native_resize_live_frame_result;
static bool g_native_resize_live_frame_override;
static CGRect g_native_resize_live_frame;
static int g_native_resize_restore_count;
static int g_native_resize_highlight_hide_count;
static int g_native_resize_highlight_refresh_count;

static bool test_native_resize_space_visible(uint64_t sid)
{
    (void) sid;
    return g_native_resize_space_visible;
}

static void test_native_resize_restore(uint32_t window_id)
{
    (void) window_id;
    ++g_native_resize_restore_count;
}

static void test_native_resize_hide_highlight(struct window_manager *wm)
{
    (void) wm;
    ++g_native_resize_highlight_hide_count;
}

static void test_native_resize_refresh_highlight(struct window_manager *wm,
                                                 uint32_t target_wid,
                                                 const CGRect *target_frame)
{
    (void) wm;
    (void) target_wid;
    (void) target_frame;
    ++g_native_resize_highlight_refresh_count;
}

static bool test_native_resize_live_frame(struct window *window, CGRect *frame)
{
    (void) window;
    if (!g_native_resize_live_frame_result) return false;
    *frame = g_native_resize_live_frame_override ? g_native_resize_live_frame
                                                  : g_mouse_state.native_resize.latest_frame;
    return true;
}

static void test_native_resize_schedule(uint32_t generation, uint64_t delay)
{
    ++g_native_resize_schedule_count;
    g_native_resize_scheduled_generation = generation;
    g_native_resize_scheduled_delay = delay;
}

static void test_mouse_drag_move_window(struct window *window, float x, float y)
{
    (void) x;
    (void) y;
    ++g_mouse_drag_move_call_count;
    g_mouse_drag_move_window = window;
}

static void test_mouse_drag_resize_window(struct window *window, CGRect frame)
{
    (void) window;
    g_mouse_drag_resize_frames[g_mouse_drag_resize_call_count++] = frame;
}

static uint64_t test_mouse_drag_time(void)
{
    return g_mouse_drag_resize_time;
}

static enum window_op_error test_mouse_bsp_live_resize(struct window_manager *wm, struct window *window,
                                                       int direction, float dx, float dy, bool animate)
{
    (void) wm;
    (void) window;
    (void) animate;
    ++g_mouse_bsp_live_resize_call_count;
    g_mouse_bsp_live_resize_direction = direction;
    g_mouse_bsp_live_resize_dx = dx;
    g_mouse_bsp_live_resize_dy = dy;
    if (g_mouse_bsp_live_resize_result == WINDOW_OP_ERROR_SUCCESS && g_mouse_bsp_live_resize_node) {
        if (direction & HANDLE_LEFT) {
            g_mouse_bsp_live_resize_node->area.x += dx;
            g_mouse_bsp_live_resize_node->area.w -= dx;
        } else if (direction & HANDLE_RIGHT) {
            g_mouse_bsp_live_resize_node->area.w += dx;
        }
        if (direction & HANDLE_TOP) {
            g_mouse_bsp_live_resize_node->area.y += dy;
            g_mouse_bsp_live_resize_node->area.h -= dy;
        } else if (direction & HANDLE_BOTTOM) {
            g_mouse_bsp_live_resize_node->area.h += dy;
        }
    }
    return g_mouse_bsp_live_resize_result;
}

static void test_mouse_drop_adjust(struct window_manager *wm, struct view *view, struct window *window, struct mouse_window_info *info)
{
    (void) wm;
    (void) view;
    (void) window;
    ++g_mouse_drop_adjust_call_count;
    g_mouse_drop_adjust_info = *info;
}

struct native_resize_test_fixture
{
    struct mouse_state mouse_state;
    struct table windows;
    struct table managed;
    uint32_t focused_window_id;
    enum mission_control_mode mission_control_mode;
    bool (*visible_hook)(uint64_t);
    void (*schedule_hook)(uint32_t, uint64_t);
    void (*restore_hook)(uint32_t);
    bool (*live_frame_hook)(struct window *, CGRect *);
    void (*highlight_refresh_hook)(struct window_manager *, uint32_t, const CGRect *);
    void (*highlight_hide_hook)(struct window_manager *);
    void (*drop_hook)(struct window_manager *, struct view *, struct window *, struct mouse_window_info *);
    struct window window;
    struct window_node node;
    struct view view;
};

static void native_resize_test_begin(struct native_resize_test_fixture *fixture, uint32_t wid)
{
    memset(fixture, 0, sizeof(*fixture));
    fixture->mouse_state = g_mouse_state;
    fixture->windows = g_window_manager.window;
    fixture->managed = g_window_manager.managed_window;
    fixture->focused_window_id = g_window_manager.focused_window_id;
    fixture->mission_control_mode = g_mission_control_mode;
    fixture->visible_hook = event_loop_test_native_resize_space_visible;
    fixture->schedule_hook = event_loop_test_native_resize_schedule;
    fixture->restore_hook = event_loop_test_native_resize_restore;
    fixture->live_frame_hook = event_loop_test_native_resize_live_frame;
    fixture->highlight_refresh_hook = window_manager_test_active_window_highlight_refresh_observer;
    fixture->highlight_hide_hook = window_manager_test_active_window_highlight_hide_observer;
    fixture->drop_hook = event_loop_test_mouse_drop_try_adjust_bsp_grid;

    table_init(&g_window_manager.window, 1, hash_wm, compare_wm);
    table_init(&g_window_manager.managed_window, 1, hash_wm, compare_wm);
    fixture->node = (struct window_node) {
        .area = { .x = 20.0f, .y = 30.0f, .w = 400.0f, .h = 300.0f },
        .window_count = 1, .window_list = { wid }, .window_order = { wid }
    };
    fixture->view = (struct view) { .sid = 1, .layout = VIEW_BSP, .root = &fixture->node };
    fixture->window = (struct window) {
        .id = wid, .frame = { { 20.0f, 30.0f }, { 400.0f, 300.0f } }, .flags = WINDOW_RESIZABLE
    };
    fixture->window.ref = AXUIElementCreateApplication(getpid());
    fixture->window.id_ptr = &fixture->window.id;
    table_add(&g_window_manager.window, &fixture->window.id, &fixture->window);
    table_add(&g_window_manager.managed_window, &fixture->window.id, &fixture->view);
    g_window_manager.focused_window_id = wid;
    g_mission_control_mode = MISSION_CONTROL_MODE_INACTIVE;
    g_mouse_state = (struct mouse_state) { .native_edge_resize = true, .active_button = MOUSE_BUTTON_NONE };
    g_native_resize_space_visible = true;
    g_native_resize_schedule_count = 0;
    g_native_resize_live_frame_result = true;
    g_native_resize_live_frame_override = false;
    g_native_resize_live_frame = CGRectZero;
    g_native_resize_restore_count = 0;
    g_native_resize_highlight_hide_count = 0;
    g_native_resize_highlight_refresh_count = 0;
    g_mouse_drop_adjust_call_count = 0;
    event_loop_test_native_resize_space_visible = test_native_resize_space_visible;
    event_loop_test_native_resize_schedule = test_native_resize_schedule;
    event_loop_test_native_resize_restore = test_native_resize_restore;
    event_loop_test_native_resize_live_frame = test_native_resize_live_frame;
    window_manager_test_active_window_highlight_refresh_observer = test_native_resize_refresh_highlight;
    window_manager_test_active_window_highlight_hide_observer = test_native_resize_hide_highlight;
    event_loop_test_mouse_drop_try_adjust_bsp_grid = test_mouse_drop_adjust;
}

static void native_resize_test_end(struct native_resize_test_fixture *fixture)
{
    event_loop_test_native_resize_space_visible = fixture->visible_hook;
    event_loop_test_native_resize_schedule = fixture->schedule_hook;
    event_loop_test_native_resize_restore = fixture->restore_hook;
    event_loop_test_native_resize_live_frame = fixture->live_frame_hook;
    window_manager_test_active_window_highlight_refresh_observer = fixture->highlight_refresh_hook;
    window_manager_test_active_window_highlight_hide_observer = fixture->highlight_hide_hook;
    event_loop_test_mouse_drop_try_adjust_bsp_grid = fixture->drop_hook;
    g_mouse_state = fixture->mouse_state;
    if (fixture->window.ref) CFRelease(fixture->window.ref);
    table_free(&g_window_manager.window);
    table_free(&g_window_manager.managed_window);
    g_window_manager.window = fixture->windows;
    g_window_manager.managed_window = fixture->managed;
    g_window_manager.focused_window_id = fixture->focused_window_id;
    g_mission_control_mode = fixture->mission_control_mode;
}

static void native_resize_test_mouse_down(CGPoint point)
{
    CGEventRef event = CGEventCreateMouseEvent(NULL, kCGEventLeftMouseDown, point, kCGMouseButtonLeft);
    if (event) EVENT_HANDLER_MOUSE_DOWN(event, MOUSE_MODE_NONE);
}

static void native_resize_test_mouse_up(CGPoint point)
{
    CGEventRef event = CGEventCreateMouseEvent(NULL, kCGEventLeftMouseUp, point, kCGMouseButtonLeft);
    if (event) EVENT_HANDLER_MOUSE_UP(event, 0);
}

TEST_FUNC(native_edge_resize_suppresses_highlight_until_completion,
{
    struct native_resize_test_fixture fixture;
    native_resize_test_begin(&fixture, 1210);

    native_resize_test_mouse_down(CGPointMake(420.0f, 150.0f));
    TEST_CHECK(g_mouse_state.native_resize.highlight_suppressed, false);
    TEST_CHECK(g_native_resize_highlight_hide_count, 0);
    TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                     CGRectMake(20.0f, 30.0f, 410.0f, 300.0f), true), true);
    TEST_CHECK(g_mouse_state.native_resize.highlight_suppressed, true);
    TEST_CHECK(g_native_resize_highlight_hide_count, 1);
    TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                     CGRectMake(20.0f, 30.0f, 415.0f, 300.0f), true), true);
    TEST_CHECK(g_native_resize_highlight_hide_count, 1);
    native_resize_test_mouse_up(CGPointMake(435.0f, 150.0f));
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE(
        (void *) (uintptr_t) g_native_resize_scheduled_generation, 0);
    TEST_CHECK(g_mouse_state.native_resize.window_id, 0U);
    TEST_CHECK(g_mouse_state.native_resize.highlight_suppressed, false);
    TEST_CHECK(g_native_resize_highlight_refresh_count, 1);

    native_resize_test_mouse_down(CGPointMake(420.0f, 150.0f));
    TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                     CGRectMake(20.0f, 30.0f, 410.0f, 300.0f), true), true);
    TEST_CHECK(g_native_resize_highlight_hide_count, 2);
    native_resize_abort(&g_mouse_state, true);
    TEST_CHECK(g_mouse_state.native_resize.window_id, 0U);
    TEST_CHECK(g_mouse_state.native_resize.highlight_suppressed, false);
    TEST_CHECK(g_native_resize_highlight_refresh_count, 2);

    native_resize_test_mouse_down(CGPointMake(420.0f, 150.0f));
    TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                     CGRectMake(15.0f, 30.0f, 405.0f, 300.0f), true), false);
    TEST_CHECK(g_mouse_state.native_resize.window_id, 0U);
    TEST_CHECK(g_native_resize_highlight_hide_count, 2);
    TEST_CHECK(g_native_resize_highlight_refresh_count, 2);

    native_resize_test_mouse_down(CGPointMake(420.0f, 150.0f));
    native_resize_test_mouse_up(CGPointMake(420.0f, 150.0f));
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE(
        (void *) (uintptr_t) g_native_resize_scheduled_generation, 0);
    TEST_CHECK(g_mouse_state.native_resize.window_id, 0U);
    TEST_CHECK(g_native_resize_highlight_hide_count, 2);
    TEST_CHECK(g_native_resize_highlight_refresh_count, 2);

    native_resize_test_end(&fixture);
});

TEST_FUNC(native_edge_resize_accepts_mouse_up_before_and_between_geometry_events,
{
    struct native_resize_test_fixture fixture;
    native_resize_test_begin(&fixture, 990);

    native_resize_test_mouse_down(CGPointMake(420.0f, 150.0f));
    TEST_CHECK(g_mouse_state.native_resize.window_id, 990U);
    TEST_CHECK(g_mouse_state.native_resize.edges, HANDLE_RIGHT);
    native_resize_test_mouse_up(CGPointMake(440.0f, 150.0f));
    TEST_CHECK(g_mouse_state.native_resize.released, true);
    uint32_t release_generation = g_native_resize_scheduled_generation;
    TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                     CGRectMake(20.0f, 30.0f, 420.0f, 300.0f), true), true);
    uint32_t geometry_generation = g_native_resize_scheduled_generation;
    TEST_CHECK(geometry_generation != release_generation, true);
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE((void *) (uintptr_t) release_generation, 0);
    TEST_CHECK(g_mouse_state.native_resize.window_id, 990U);
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE((void *) (uintptr_t) geometry_generation, 0);
    TEST_CHECK(g_mouse_drop_adjust_call_count, 1);
    TEST_CHECK(g_mouse_drop_adjust_info.dw, 20.0f);
    TEST_CHECK(g_mouse_state.native_resize.window_id, 0U);

    native_resize_test_mouse_down(CGPointMake(20.0f, 30.0f));
    TEST_CHECK(g_mouse_state.native_resize.edges, HANDLE_LEFT | HANDLE_TOP);
    TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                     CGRectMake(15.0f, 25.0f, 400.0f, 300.0f), false), true);
    native_resize_test_mouse_up(CGPointMake(15.0f, 25.0f));
    TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                     CGRectMake(15.0f, 25.0f, 405.0f, 305.0f), true), true);
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE((void *) (uintptr_t) g_native_resize_scheduled_generation, 0);
    TEST_CHECK(g_mouse_drop_adjust_call_count, 2);
    TEST_CHECK(g_mouse_drop_adjust_info.dx, -5.0f);
    TEST_CHECK(g_mouse_drop_adjust_info.dy, -5.0f);
    TEST_CHECK(g_mouse_drop_adjust_info.dw, 5.0f);
    TEST_CHECK(g_mouse_drop_adjust_info.dh, 5.0f);

    native_resize_test_end(&fixture);
});

TEST_FUNC(native_edge_resize_live_setting_remains_release_only,
{
    struct native_resize_test_fixture fixture;
    native_resize_test_begin(&fixture, 1206);
    g_mouse_state.bsp_live_resize = true;

    native_resize_test_mouse_down(CGPointMake(420.0f, 150.0f));
    CGEventRef drag = CGEventCreateMouseEvent(NULL, kCGEventLeftMouseDragged,
                                              CGPointMake(450.0f, 150.0f), kCGMouseButtonLeft);
    TEST_CHECK(drag != NULL, true);
    if (drag) EVENT_HANDLER_MOUSE_DRAGGED(drag, 0);
    TEST_CHECK(fixture.node.area.w, 400.0f);
    TEST_CHECK(g_mouse_drop_adjust_call_count, 0);

    native_resize_test_mouse_up(CGPointMake(450.0f, 150.0f));
    TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                     CGRectMake(20.0f, 30.0f, 430.0f, 300.0f), true), true);
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE((void *) (uintptr_t) g_native_resize_scheduled_generation, 0);
    TEST_CHECK(g_mouse_drop_adjust_call_count, 1);
    TEST_CHECK(g_mouse_drop_adjust_info.dw, 30.0f);
    TEST_CHECK(g_mouse_state.native_resize.window_id, 0U);

    native_resize_test_end(&fixture);
});

TEST_FUNC(native_edge_resize_adapts_post_release_quiescence_to_geometry_state,
{
    struct native_resize_test_fixture fixture;
    native_resize_test_begin(&fixture, 996);

    native_resize_test_mouse_down(CGPointMake(420.0f, 150.0f));
    TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                     CGRectMake(20.0f, 30.0f, 410.0f, 300.0f), true), true);
    uint32_t pre_release_timeout = g_native_resize_scheduled_generation;
    TEST_CHECK(g_native_resize_scheduled_delay, (uint64_t) NATIVE_RESIZE_TIMEOUT_MS);
    native_resize_test_mouse_up(CGPointMake(430.0f, 150.0f));
    uint32_t settled_release = g_native_resize_scheduled_generation;
    TEST_CHECK(g_native_resize_scheduled_delay, (uint64_t) NATIVE_RESIZE_SETTLED_QUIESCENCE_MS);
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE((void *) (uintptr_t) pre_release_timeout, 0);
    TEST_CHECK(g_mouse_state.native_resize.window_id, 996U);
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE((void *) (uintptr_t) settled_release, 0);
    TEST_CHECK(g_mouse_drop_adjust_call_count, 1);

    native_resize_test_mouse_down(CGPointMake(420.0f, 150.0f));
    native_resize_test_mouse_up(CGPointMake(420.0f, 150.0f));
    uint32_t no_geometry_grace = g_native_resize_scheduled_generation;
    TEST_CHECK(g_native_resize_scheduled_delay, (uint64_t) NATIVE_RESIZE_TRAILING_GRACE_MS);
    TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                     CGRectMake(20.0f, 30.0f, 410.0f, 300.0f), true), true);
    uint32_t first_settled = g_native_resize_scheduled_generation;
    TEST_CHECK(g_native_resize_scheduled_delay, (uint64_t) NATIVE_RESIZE_SETTLED_QUIESCENCE_MS);
    TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                     CGRectMake(20.0f, 30.0f, 415.0f, 300.0f), true), true);
    uint32_t second_settled = g_native_resize_scheduled_generation;
    TEST_CHECK(g_native_resize_scheduled_delay, (uint64_t) NATIVE_RESIZE_SETTLED_QUIESCENCE_MS);
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE((void *) (uintptr_t) no_geometry_grace, 0);
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE((void *) (uintptr_t) first_settled, 0);
    TEST_CHECK(g_mouse_state.native_resize.window_id, 996U);
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE((void *) (uintptr_t) second_settled, 0);
    TEST_CHECK(g_mouse_drop_adjust_call_count, 2);
    TEST_CHECK(g_mouse_drop_adjust_info.dw, 15.0f);

    native_resize_test_mouse_down(CGPointMake(20.0f, 150.0f));
    TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                     CGRectMake(20.0f, 30.0f, 410.0f, 300.0f), true), true);
    TEST_CHECK(g_mouse_state.native_resize.provisional, true);
    native_resize_test_mouse_up(CGPointMake(10.0f, 150.0f));
    uint32_t provisional_grace = g_native_resize_scheduled_generation;
    TEST_CHECK(g_native_resize_scheduled_delay, (uint64_t) NATIVE_RESIZE_TRAILING_GRACE_MS);
    TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                     CGRectMake(10.0f, 30.0f, 410.0f, 300.0f), false), true);
    uint32_t complementary_settled = g_native_resize_scheduled_generation;
    TEST_CHECK(g_native_resize_scheduled_delay, (uint64_t) NATIVE_RESIZE_SETTLED_QUIESCENCE_MS);
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE((void *) (uintptr_t) provisional_grace, 0);
    TEST_CHECK(g_mouse_state.native_resize.window_id, 996U);
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE((void *) (uintptr_t) complementary_settled, 0);
    TEST_CHECK(g_mouse_drop_adjust_call_count, 3);
    TEST_CHECK(g_mouse_drop_adjust_info.dx, -10.0f);
    TEST_CHECK(g_mouse_drop_adjust_info.dw, 10.0f);

    native_resize_test_mouse_down(CGPointMake(20.0f, 150.0f));
    TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                     CGRectMake(15.0f, 30.0f, 405.0f, 300.0f), true), true);
    native_resize_test_mouse_up(CGPointMake(15.0f, 150.0f));
    uint32_t stale_settled = g_native_resize_scheduled_generation;
    TEST_CHECK(g_native_resize_scheduled_delay, (uint64_t) NATIVE_RESIZE_SETTLED_QUIESCENCE_MS);
    TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                     CGRectMake(15.0f, 30.0f, 410.0f, 300.0f), true), true);
    uint32_t later_provisional = g_native_resize_scheduled_generation;
    TEST_CHECK(g_mouse_state.native_resize.provisional, true);
    TEST_CHECK(g_native_resize_scheduled_delay, (uint64_t) NATIVE_RESIZE_TRAILING_GRACE_MS);
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE((void *) (uintptr_t) stale_settled, 0);
    TEST_CHECK(g_mouse_state.native_resize.window_id, 996U);
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE((void *) (uintptr_t) later_provisional, 0);
    TEST_CHECK(g_mouse_drop_adjust_call_count, 3);
    TEST_CHECK(g_mouse_state.native_resize.window_id, 0U);

    native_resize_test_end(&fixture);
});

TEST_FUNC(native_edge_resize_finalizer_reconciles_newer_live_ax_geometry,
{
    struct native_resize_test_fixture fixture;
    native_resize_test_begin(&fixture, 997);
    g_native_resize_live_frame_override = true;

    native_resize_test_mouse_down(CGPointMake(420.0f, 150.0f));
    TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                     CGRectMake(20.0f, 30.0f, 410.0f, 300.0f), true), true);
    native_resize_test_mouse_up(CGPointMake(430.0f, 150.0f));
    uint32_t ready_settled = g_native_resize_scheduled_generation;
    g_native_resize_live_frame = CGRectMake(20.0f, 30.0f, 420.0f, 300.0f);
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE((void *) (uintptr_t) ready_settled, 0);
    uint32_t newer_settled = g_native_resize_scheduled_generation;
    TEST_CHECK(newer_settled != ready_settled, true);
    TEST_CHECK(g_native_resize_scheduled_delay, (uint64_t) NATIVE_RESIZE_SETTLED_QUIESCENCE_MS);
    TEST_CHECK(g_mouse_state.native_resize.window_id, 997U);
    TEST_CHECK(g_mouse_state.native_resize.latest_frame.size.width, 420.0f);
    TEST_CHECK(g_mouse_drop_adjust_call_count, 0);
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE((void *) (uintptr_t) ready_settled, 0);
    TEST_CHECK(g_mouse_state.native_resize.window_id, 997U);
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE((void *) (uintptr_t) newer_settled, 0);
    TEST_CHECK(g_mouse_drop_adjust_call_count, 1);
    TEST_CHECK(g_mouse_drop_adjust_info.dw, 20.0f);

    native_resize_test_mouse_down(CGPointMake(20.0f, 150.0f));
    TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                     CGRectMake(15.0f, 30.0f, 405.0f, 300.0f), true), true);
    native_resize_test_mouse_up(CGPointMake(15.0f, 150.0f));
    uint32_t ready_before_partial = g_native_resize_scheduled_generation;
    g_native_resize_live_frame = CGRectMake(15.0f, 30.0f, 410.0f, 300.0f);
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE((void *) (uintptr_t) ready_before_partial, 0);
    uint32_t provisional_generation = g_native_resize_scheduled_generation;
    TEST_CHECK(g_mouse_state.native_resize.provisional, true);
    TEST_CHECK(g_native_resize_scheduled_delay, (uint64_t) NATIVE_RESIZE_TRAILING_GRACE_MS);
    TEST_CHECK(g_mouse_drop_adjust_call_count, 1);
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE((void *) (uintptr_t) ready_before_partial, 0);
    TEST_CHECK(g_mouse_state.native_resize.window_id, 997U);

    g_native_resize_live_frame = CGRectMake(10.0f, 30.0f, 410.0f, 300.0f);
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE((void *) (uintptr_t) provisional_generation, 0);
    uint32_t reconciled_generation = g_native_resize_scheduled_generation;
    TEST_CHECK(g_mouse_state.native_resize.provisional, false);
    TEST_CHECK(g_native_resize_scheduled_delay, (uint64_t) NATIVE_RESIZE_SETTLED_QUIESCENCE_MS);
    TEST_CHECK(g_mouse_drop_adjust_call_count, 1);
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE((void *) (uintptr_t) provisional_generation, 0);
    TEST_CHECK(g_mouse_state.native_resize.window_id, 997U);
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE((void *) (uintptr_t) reconciled_generation, 0);
    TEST_CHECK(g_mouse_drop_adjust_call_count, 2);
    TEST_CHECK(g_mouse_drop_adjust_info.dx, -10.0f);
    TEST_CHECK(g_mouse_drop_adjust_info.dw, 10.0f);

    native_resize_test_mouse_down(CGPointMake(420.0f, 150.0f));
    TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                     CGRectMake(20.0f, 30.0f, 410.0f, 300.0f), true), true);
    native_resize_test_mouse_up(CGPointMake(430.0f, 150.0f));
    g_native_resize_live_frame_result = false;
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE(
        (void *) (uintptr_t) g_native_resize_scheduled_generation, 0);
    TEST_CHECK(g_native_resize_restore_count, 1);
    TEST_CHECK(g_mouse_drop_adjust_call_count, 2);
    TEST_CHECK(g_mouse_state.native_resize.window_id, 0U);

    g_native_resize_live_frame_result = true;
    native_resize_test_mouse_down(CGPointMake(420.0f, 150.0f));
    TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                     CGRectMake(20.0f, 30.0f, 410.0f, 300.0f), true), true);
    native_resize_test_mouse_up(CGPointMake(430.0f, 150.0f));
    g_native_resize_live_frame = CGRectMake(15.0f, 30.0f, 405.0f, 300.0f);
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE(
        (void *) (uintptr_t) g_native_resize_scheduled_generation, 0);
    TEST_CHECK(g_native_resize_restore_count, 2);
    TEST_CHECK(g_mouse_drop_adjust_call_count, 2);
    TEST_CHECK(g_mouse_state.native_resize.window_id, 0U);

    native_resize_test_end(&fixture);
});

TEST_FUNC(native_edge_resize_strict_live_ax_frame_validation_restores_failures,
{
    struct native_resize_test_fixture fixture;
    native_resize_test_begin(&fixture, 998);
    event_loop_test_native_resize_live_frame = NULL;
    CGRect target = CGRectMake(20.0f, 30.0f, 410.0f, 300.0f);

    enum window_ax_snapshot_test_mode failures[] = {
        WINDOW_AX_SNAPSHOT_TEST_NONFINITE,
        WINDOW_AX_SNAPSHOT_TEST_NONPOSITIVE
    };
    for (size_t i = 0; i < array_count(failures); ++i) {
        window_ax_snapshot_test_begin(failures[i]);
        window_ax_snapshot_test_frame_value = target;
        native_resize_test_mouse_down(CGPointMake(420.0f, 150.0f));
        TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node, target, true), true);
        native_resize_test_mouse_up(CGPointMake(430.0f, 150.0f));
        int restore_before = g_native_resize_restore_count;
        int adjust_before = g_mouse_drop_adjust_call_count;
        EVENT_HANDLER_NATIVE_RESIZE_FINALIZE(
            (void *) (uintptr_t) g_native_resize_scheduled_generation, 0);
        TEST_CHECK(g_native_resize_restore_count, restore_before + 1);
        TEST_CHECK(g_mouse_drop_adjust_call_count, adjust_before);
        TEST_CHECK(g_mouse_state.native_resize.window_id, 0U);
        window_ax_snapshot_test_end();
    }

    window_ax_snapshot_test_begin(WINDOW_AX_SNAPSHOT_TEST_MIXED);
    window_ax_snapshot_test_frame_value = target;
    window_ax_snapshot_test_fallback_frame_value = target;
    window_ax_snapshot_test_size_fallback_failure = true;
    native_resize_test_mouse_down(CGPointMake(420.0f, 150.0f));
    TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node, target, true), true);
    native_resize_test_mouse_up(CGPointMake(430.0f, 150.0f));
    int restore_before = g_native_resize_restore_count;
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE(
        (void *) (uintptr_t) g_native_resize_scheduled_generation, 0);
    TEST_CHECK(g_native_resize_restore_count, restore_before + 1);
    TEST_CHECK(g_mouse_state.native_resize.window_id, 0U);
    window_ax_snapshot_test_end();

    window_ax_snapshot_test_begin(WINDOW_AX_SNAPSHOT_TEST_BATCH_FAILURE);
    window_ax_snapshot_test_fallback_frame_value = target;
    native_resize_test_mouse_down(CGPointMake(420.0f, 150.0f));
    TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node, target, true), true);
    native_resize_test_mouse_up(CGPointMake(430.0f, 150.0f));
    restore_before = g_native_resize_restore_count;
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE(
        (void *) (uintptr_t) g_native_resize_scheduled_generation, 0);
    TEST_CHECK(g_native_resize_restore_count, restore_before);
    TEST_CHECK(g_mouse_drop_adjust_call_count, 1);
    TEST_CHECK(g_mouse_drop_adjust_info.dw, 10.0f);
    TEST_CHECK(g_mouse_state.native_resize.window_id, 0U);
    TEST_CHECK(window_ax_snapshot_test_multiple_calls, 1);
    TEST_CHECK(window_ax_snapshot_test_single_calls, 2);
    window_ax_snapshot_test_end();

    native_resize_test_end(&fixture);
});

TEST_FUNC(native_edge_resize_partial_snapshots_settle_only_after_matching_components,
{
    struct native_resize_test_fixture fixture;
    native_resize_test_begin(&fixture, 994);

    native_resize_test_mouse_down(CGPointMake(20.0f, 150.0f));
    TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                     CGRectMake(20.0f, 30.0f, 410.0f, 300.0f), true), true);
    uint32_t left_partial = g_native_resize_scheduled_generation;
    TEST_CHECK(g_mouse_state.native_resize.provisional, true);
    TEST_CHECK(g_mouse_state.native_resize.saw_resize, false);
    TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                     CGRectMake(10.0f, 30.0f, 410.0f, 300.0f), false), true);
    TEST_CHECK(g_mouse_state.native_resize.provisional, false);
    TEST_CHECK(g_mouse_state.native_resize.saw_resize, true);
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE((void *) (uintptr_t) left_partial, 0);
    TEST_CHECK(g_mouse_state.native_resize.window_id, 994U);
    native_resize_test_mouse_up(CGPointMake(10.0f, 150.0f));
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE(
        (void *) (uintptr_t) g_native_resize_scheduled_generation, 0);
    TEST_CHECK(g_mouse_drop_adjust_call_count, 1);
    TEST_CHECK(g_mouse_drop_adjust_info.dx, -10.0f);
    TEST_CHECK(g_mouse_drop_adjust_info.dw, 10.0f);

    native_resize_test_mouse_down(CGPointMake(200.0f, 30.0f));
    TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                     CGRectMake(20.0f, 30.0f, 400.0f, 310.0f), true), true);
    native_resize_test_mouse_up(CGPointMake(200.0f, 20.0f));
    TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                     CGRectMake(20.0f, 20.0f, 400.0f, 310.0f), false), true);
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE(
        (void *) (uintptr_t) g_native_resize_scheduled_generation, 0);
    TEST_CHECK(g_mouse_drop_adjust_call_count, 2);
    TEST_CHECK(g_mouse_drop_adjust_info.dy, -10.0f);
    TEST_CHECK(g_mouse_drop_adjust_info.dh, 10.0f);

    native_resize_test_mouse_down(CGPointMake(20.0f, 30.0f));
    TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                     CGRectMake(20.0f, 30.0f, 410.0f, 310.0f), true), true);
    TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                     CGRectMake(10.0f, 20.0f, 410.0f, 310.0f), false), true);
    native_resize_test_mouse_up(CGPointMake(10.0f, 20.0f));
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE(
        (void *) (uintptr_t) g_native_resize_scheduled_generation, 0);
    TEST_CHECK(g_mouse_drop_adjust_call_count, 3);
    TEST_CHECK(g_mouse_drop_adjust_info.dx, -10.0f);
    TEST_CHECK(g_mouse_drop_adjust_info.dy, -10.0f);
    TEST_CHECK(g_mouse_drop_adjust_info.dw, 10.0f);
    TEST_CHECK(g_mouse_drop_adjust_info.dh, 10.0f);

    native_resize_test_mouse_down(CGPointMake(20.0f, 150.0f));
    TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                     CGRectMake(20.0f, 30.0f, 410.0f, 300.0f), true), true);
    native_resize_test_mouse_up(CGPointMake(10.0f, 150.0f));
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE(
        (void *) (uintptr_t) g_native_resize_scheduled_generation, 0);
    TEST_CHECK(g_mouse_state.native_resize.window_id, 0U);
    TEST_CHECK(g_mouse_drop_adjust_call_count, 3);

    native_resize_test_end(&fixture);
});

TEST_FUNC(native_edge_resize_later_partial_components_never_commit_stale_settled_frame,
{
    struct native_resize_test_fixture fixture;
    native_resize_test_begin(&fixture, 995);

    for (int ordering = 0; ordering < 4; ++ordering) {
        native_resize_test_mouse_down(CGPointMake(20.0f, 150.0f));
        TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                         CGRectMake(15.0f, 30.0f, 405.0f, 300.0f), true), true);
        if (ordering == 0 || ordering == 2) {
            TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                             CGRectMake(15.0f, 30.0f, 410.0f, 300.0f), true), true);
        }
        if (ordering == 1 || ordering == 3) {
            TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                             CGRectMake(10.0f, 30.0f, 405.0f, 300.0f), false), true);
        }
        if (ordering == 2) {
            TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                             CGRectMake(10.0f, 30.0f, 410.0f, 300.0f), false), true);
        }
        if (ordering == 3) {
            TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                             CGRectMake(15.0f, 30.0f, 410.0f, 300.0f), true), true);
        }
        native_resize_test_mouse_up(CGPointMake(10.0f, 150.0f));
        EVENT_HANDLER_NATIVE_RESIZE_FINALIZE(
            (void *) (uintptr_t) g_native_resize_scheduled_generation, 0);
        int expected = ordering >= 2 ? ordering - 1 : 0;
        TEST_CHECK(g_mouse_drop_adjust_call_count, expected);
    }
    native_resize_test_end(&fixture);
});

TEST_FUNC(native_edge_resize_rejects_center_unrelated_and_expired_geometry,
{
    struct native_resize_test_fixture fixture;
    native_resize_test_begin(&fixture, 991);

    native_resize_test_mouse_down(CGPointMake(200.0f, 200.0f));
    TEST_CHECK(g_mouse_state.native_resize.window_id, 0U);
    TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                     CGRectMake(20.0f, 30.0f, 420.0f, 300.0f), true), false);

    native_resize_test_mouse_down(CGPointMake(420.0f, 150.0f));
    TEST_CHECK(g_mouse_state.native_resize.window_id, 991U);
    TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                     CGRectMake(15.0f, 30.0f, 405.0f, 300.0f), true), false);
    TEST_CHECK(g_mouse_state.native_resize.window_id, 0U);

    native_resize_test_mouse_down(CGPointMake(420.0f, 150.0f));
    fixture.node.area.w = 390.0f;
    TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                     CGRectMake(20.0f, 30.0f, 410.0f, 300.0f), true), false);
    TEST_CHECK(g_mouse_state.native_resize.window_id, 0U);
    fixture.node.area.w = 400.0f;

    native_resize_test_mouse_down(CGPointMake(420.0f, 150.0f));
    native_resize_test_mouse_up(CGPointMake(420.0f, 150.0f));
    uint32_t expired = g_native_resize_scheduled_generation;
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE((void *) (uintptr_t) expired, 0);
    TEST_CHECK(g_mouse_state.native_resize.window_id, 0U);
    TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                     CGRectMake(20.0f, 30.0f, 420.0f, 300.0f), true), false);

    fixture.node.window_count = 2;
    fixture.node.window_list[1] = 992;
    native_resize_test_mouse_down(CGPointMake(420.0f, 150.0f));
    TEST_CHECK(g_mouse_state.native_resize.window_id, 0U);

    native_resize_test_end(&fixture);
});

TEST_FUNC(native_edge_resize_all_edges_and_corners_preserve_directional_geometry,
{
    struct native_resize_test_fixture fixture;
    native_resize_test_begin(&fixture, 993);
    fixture.view.auto_balance = SPLIT_X | SPLIT_Y;
    fixture.view.scaffold_fingerprint = 77;
    struct {
        CGPoint down;
        CGRect frame;
        uint8_t edges;
        float dx, dy, dw, dh;
    } cases[] = {
        { { 20.0f, 150.0f },  { { 10.0f, 30.0f }, { 410.0f, 300.0f } }, HANDLE_LEFT, -10.0f, 0.0f, 10.0f, 0.0f },
        { { 420.0f, 150.0f }, { { 20.0f, 30.0f }, { 410.0f, 300.0f } }, HANDLE_RIGHT, 0.0f, 0.0f, 10.0f, 0.0f },
        { { 200.0f, 30.0f },  { { 20.0f, 20.0f }, { 400.0f, 310.0f } }, HANDLE_TOP, 0.0f, -10.0f, 0.0f, 10.0f },
        { { 200.0f, 330.0f }, { { 20.0f, 30.0f }, { 400.0f, 310.0f } }, HANDLE_BOTTOM, 0.0f, 0.0f, 0.0f, 10.0f },
        { { 420.0f, 30.0f },  { { 20.0f, 20.0f }, { 410.0f, 310.0f } }, HANDLE_RIGHT | HANDLE_TOP, 0.0f, -10.0f, 10.0f, 10.0f },
        { { 20.0f, 330.0f },  { { 10.0f, 30.0f }, { 410.0f, 310.0f } }, HANDLE_LEFT | HANDLE_BOTTOM, -10.0f, 0.0f, 10.0f, 10.0f }
    };
    for (size_t i = 0; i < array_count(cases); ++i) {
        native_resize_test_mouse_down(cases[i].down);
        TEST_CHECK(g_mouse_state.native_resize.edges, cases[i].edges);
        TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                         cases[i].frame, true), true);
        native_resize_test_mouse_up(cases[i].down);
        EVENT_HANDLER_NATIVE_RESIZE_FINALIZE(
            (void *) (uintptr_t) g_native_resize_scheduled_generation, 0);
        TEST_CHECK(g_mouse_drop_adjust_call_count, (int) i + 1);
        TEST_CHECK(g_mouse_drop_adjust_info.dx, cases[i].dx);
        TEST_CHECK(g_mouse_drop_adjust_info.dy, cases[i].dy);
        TEST_CHECK(g_mouse_drop_adjust_info.dw, cases[i].dw);
        TEST_CHECK(g_mouse_drop_adjust_info.dh, cases[i].dh);
    }
    native_resize_test_end(&fixture);
});

TEST_FUNC(native_edge_resize_reschedules_inactivity_and_invalidates_on_config_change,
{
    struct native_resize_test_fixture fixture;
    native_resize_test_begin(&fixture, 992);
    native_resize_test_mouse_down(CGPointMake(420.0f, 150.0f));
    TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                     CGRectMake(20.0f, 30.0f, 410.0f, 300.0f), true), true);
    uint32_t first_geometry = g_native_resize_scheduled_generation;
    TEST_CHECK(native_resize_observe(&fixture.window, &fixture.view, &fixture.node,
                                     CGRectMake(20.0f, 30.0f, 415.0f, 300.0f), true), true);
    uint32_t second_geometry = g_native_resize_scheduled_generation;
    TEST_CHECK(second_geometry != first_geometry, true);
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE((void *) (uintptr_t) first_geometry, 0);
    TEST_CHECK(g_mouse_state.native_resize.window_id, 992U);

    table_remove(&g_window_manager.managed_window, &fixture.window.id);
    TEST_CHECK(declarative_apply_runtime_setting(DECLARATIVE_CONFIG_NATIVE_EDGE_RESIZE,
        &(struct declarative_value) { .present = true, .boolean = false }, 0), DECLARATIVE_APPLY_OK);
    TEST_CHECK(g_mouse_state.native_resize.window_id, 0U);
    uint32_t cancelled_generation = g_mouse_state.native_resize.generation;
    TEST_CHECK(declarative_apply_runtime_setting(DECLARATIVE_CONFIG_NATIVE_EDGE_RESIZE,
        &(struct declarative_value) { .present = true, .boolean = true }, 0), DECLARATIVE_APPLY_OK);
    EVENT_HANDLER_NATIVE_RESIZE_FINALIZE((void *) (uintptr_t) second_geometry, 0);
    TEST_CHECK(g_mouse_state.native_resize.window_id, 0U);
    TEST_CHECK(g_mouse_state.native_resize.generation != cancelled_generation, true);

    native_resize_test_end(&fixture);
});

TEST_FUNC(native_edge_resize_plain_mouse_events_pass_through_unchanged,
{
    struct event_loop saved_event_loop = g_event_loop;
    struct mouse_state mouse_state = {
        .modifier = MOUSE_MOD_ALT,
        .action1 = MOUSE_MODE_MOVE,
        .action2 = MOUSE_MODE_RESIZE,
        .native_edge_resize = true,
        .active_button = MOUSE_BUTTON_NONE
    };
    struct mouse_handler_context handler_context = { .mouse_state = &mouse_state, .handle = NULL };
    CGEventRef down = CGEventCreateMouseEvent(NULL, kCGEventLeftMouseDown,
                                              CGPointMake(10.0f, 20.0f), kCGMouseButtonLeft);
    CGEventRef up = CGEventCreateMouseEvent(NULL, kCGEventLeftMouseUp,
                                            CGPointMake(10.0f, 20.0f), kCGMouseButtonLeft);
    TEST_CHECK(down != NULL, true);
    TEST_CHECK(up != NULL, true);
    if (!down || !up) {
        if (down) CFRelease(down);
        if (up) CFRelease(up);
        return result;
    }

    g_event_loop = (struct event_loop) {0};
    TEST_CHECK(event_queue_init(&g_event_loop.queue, 4), true);
    pthread_mutex_init(&g_event_loop.producer_lock, NULL);
    pthread_cond_init(&g_event_loop.producer_cond, NULL);
    g_event_loop.producer_sync_initialized = true;
    __atomic_store_n(&g_event_loop.producer_admission, EVENT_LOOP_ADMISSION_OPEN, __ATOMIC_RELEASE);
    g_event_loop.queue.wake_pending = true;

    TEST_CHECK(mouse_handler(NULL, kCGEventLeftMouseDown, down, &handler_context) == down, true);
    TEST_CHECK(mouse_state.left_click.consume, false);
    TEST_CHECK(mouse_handler(NULL, kCGEventLeftMouseUp, up, &handler_context) == up, true);
    TEST_CHECK(mouse_state.left_click.consume, false);
    TEST_CHECK(g_event_loop.queue.count, 2U);
    struct event posted = {0};
    TEST_CHECK(event_queue_pop(&g_event_loop.queue, &posted), true);
    TEST_CHECK(posted.type, MOUSE_DOWN);
    event_loop_release_event_context(posted.type, posted.context);
    TEST_CHECK(event_queue_pop(&g_event_loop.queue, &posted), true);
    TEST_CHECK(posted.type, MOUSE_UP);
    event_loop_release_event_context(posted.type, posted.context);

    event_loop_close_producer_admission(&g_event_loop);
    pthread_cond_destroy(&g_event_loop.producer_cond);
    pthread_mutex_destroy(&g_event_loop.producer_lock);
    event_queue_destroy(&g_event_loop.queue);
    g_event_loop = saved_event_loop;
    CFRelease(down);
    CFRelease(up);
});

TEST_FUNC(mouse_resize_hybrid_policy_uses_latest_absolute_fractional_geometry,
{
    struct mouse_state saved_mouse_state = g_mouse_state;
    struct table saved_managed_window = g_window_manager.managed_window;
    enum mission_control_mode saved_mission_control_mode = g_mission_control_mode;
    __auto_type saved_resize_callback = event_loop_test_mouse_drag_resize_window;
    __auto_type saved_time_callback = event_loop_test_mouse_drag_time;
    int saved_resize_call_count = g_mouse_drag_resize_call_count;
    struct table unmanaged_window;
    table_init(&unmanaged_window, 1, hash_wm, compare_wm);

    AXUIElementRef window_ref = AXUIElementCreateApplication(getpid());
    struct window grabbed_window = {
        .ref = window_ref,
        .id = 988,
        .frame = { { 20.0f, 30.0f }, { 400.0f, 300.0f } },
        .flags = WINDOW_FLOAT
    };
    grabbed_window.id_ptr = &grabbed_window.id;

    g_window_manager.managed_window = unmanaged_window;
    memset(&g_mouse_state, 0, sizeof(g_mouse_state));
    g_mouse_state.window = &grabbed_window;
    g_mouse_state.window_frame = grabbed_window.frame;
    g_mouse_state.resize_requested_frame = grabbed_window.frame;
    g_mouse_state.down_location = CGPointMake(100.0f, 100.0f);
    g_mouse_state.resize_requested_location = g_mouse_state.down_location;
    g_mouse_state.direction = HANDLE_RIGHT | HANDLE_BOTTOM;
    g_mouse_state.current_action = MOUSE_MODE_RESIZE;
    g_mouse_state.active_button = kCGMouseButtonRight;
    g_mission_control_mode = MISSION_CONTROL_MODE_INACTIVE;
    g_mouse_drag_resize_call_count = 0;
    g_mouse_drag_resize_time = read_os_freq();
    g_mouse_state.resize_requested_time = g_mouse_drag_resize_time;
    event_loop_test_mouse_drag_resize_window = test_mouse_drag_resize_window;
    event_loop_test_mouse_drag_time = test_mouse_drag_time;

    g_mouse_drag_resize_time += read_os_freq() / 50;
    CGEventRef diagonal_dead_zone = CGEventCreateMouseEvent(NULL, kCGEventRightMouseDragged,
                                                            CGPointMake(101.0f, 101.0f), kCGMouseButtonRight);
    TEST_CHECK(diagonal_dead_zone != NULL, true);
    if (diagonal_dead_zone) EVENT_HANDLER_MOUSE_DRAGGED(diagonal_dead_zone, 0);
    TEST_CHECK(g_mouse_drag_resize_call_count, 0);

    CGEventRef fractional_diagonal = CGEventCreateMouseEvent(NULL, kCGEventRightMouseDragged,
                                                             CGPointMake(101.5f, 101.5f), kCGMouseButtonRight);
    TEST_CHECK(fractional_diagonal != NULL, true);
    if (fractional_diagonal) EVENT_HANDLER_MOUSE_DRAGGED(fractional_diagonal, 0);
    TEST_CHECK(g_mouse_drag_resize_call_count, 1);
    TEST_CHECK(g_mouse_drag_resize_frames[0].size.width, 401.5f);
    TEST_CHECK(g_mouse_drag_resize_frames[0].size.height, 301.5f);

    g_mouse_drag_resize_time += read_os_freq() / 1000;
    CGEventRef rate_limited_jump = CGEventCreateMouseEvent(NULL, kCGEventRightMouseDragged,
                                                           CGPointMake(120.0f, 130.0f), kCGMouseButtonRight);
    TEST_CHECK(rate_limited_jump != NULL, true);
    if (rate_limited_jump) EVENT_HANDLER_MOUSE_DRAGGED(rate_limited_jump, 0);
    TEST_CHECK(g_mouse_drag_resize_call_count, 1);

    g_mouse_drag_resize_time += read_os_freq() / 50;
    CGEventRef accepted_latest_jump = CGEventCreateMouseEvent(NULL, kCGEventRightMouseDragged,
                                                              CGPointMake(120.0f, 130.0f), kCGMouseButtonRight);
    TEST_CHECK(accepted_latest_jump != NULL, true);
    if (accepted_latest_jump) EVENT_HANDLER_MOUSE_DRAGGED(accepted_latest_jump, 0);
    TEST_CHECK(g_mouse_drag_resize_call_count, 2);
    TEST_CHECK(g_mouse_drag_resize_frames[1].size.width, 420.0f);
    TEST_CHECK(g_mouse_drag_resize_frames[1].size.height, 330.0f);

    g_mouse_drag_resize_time += read_os_freq() / 50;
    CGEventRef second_accepted = CGEventCreateMouseEvent(NULL, kCGEventRightMouseDragged,
                                                         CGPointMake(122.0f, 132.0f), kCGMouseButtonRight);
    TEST_CHECK(second_accepted != NULL, true);
    if (second_accepted) EVENT_HANDLER_MOUSE_DRAGGED(second_accepted, 0);
    TEST_CHECK(g_mouse_drag_resize_call_count, 3);
    TEST_CHECK(g_mouse_drag_resize_frames[2].size.width, 422.0f);
    TEST_CHECK(grabbed_window.frame.size.width, 400.0f);
    TEST_CHECK(grabbed_window.frame.size.height, 300.0f);

    CGEventRef mouse_up = CGEventCreateMouseEvent(NULL, kCGEventRightMouseUp,
                                                  CGPointMake(122.5f, 132.25f), kCGMouseButtonRight);
    TEST_CHECK(mouse_up != NULL, true);
    if (mouse_up) EVENT_HANDLER_MOUSE_UP(mouse_up, 0);
    TEST_CHECK(g_mouse_drag_resize_call_count, 4);
    TEST_CHECK(g_mouse_drag_resize_frames[3].size.width, 422.5f);
    TEST_CHECK(g_mouse_drag_resize_frames[3].size.height, 332.25f);
    TEST_CHECK(grabbed_window.frame.size.width, 400.0f);
    TEST_CHECK(g_mouse_state.window == NULL, true);
    TEST_CHECK(g_mouse_state.active_button, MOUSE_BUTTON_NONE);

    event_loop_test_mouse_drag_resize_window = saved_resize_callback;
    event_loop_test_mouse_drag_time = saved_time_callback;
    g_mouse_drag_resize_call_count = saved_resize_call_count;
    g_mouse_state = saved_mouse_state;
    table_free(&g_window_manager.managed_window);
    g_window_manager.managed_window = saved_managed_window;
    g_mission_control_mode = saved_mission_control_mode;
    if (window_ref) CFRelease(window_ref);
});

TEST_FUNC(mouse_resize_managed_release_uses_synchronous_intended_geometry,
{
    struct mouse_state saved_mouse_state = g_mouse_state;
    struct table saved_managed_window = g_window_manager.managed_window;
    enum mission_control_mode saved_mission_control_mode = g_mission_control_mode;
    __auto_type saved_resize_callback = event_loop_test_mouse_drag_resize_window;
    __auto_type saved_time_callback = event_loop_test_mouse_drag_time;
    __auto_type saved_drop_callback = event_loop_test_mouse_drop_try_adjust_bsp_grid;
    int saved_resize_call_count = g_mouse_drag_resize_call_count;
    int saved_drop_call_count = g_mouse_drop_adjust_call_count;
    struct mouse_window_info saved_drop_info = g_mouse_drop_adjust_info;
    struct table managed_window;
    struct view managed_view = { .layout = VIEW_BSP };
    table_init(&managed_window, 1, hash_wm, compare_wm);

    AXUIElementRef window_ref = AXUIElementCreateApplication(getpid());
    struct window grabbed_window = {
        .ref = window_ref,
        .id = 989,
        .frame = { { 20.0f, 30.0f }, { 400.0f, 300.0f } }
    };
    grabbed_window.id_ptr = &grabbed_window.id;
    table_add(&managed_window, &grabbed_window.id, &managed_view);

    g_window_manager.managed_window = managed_window;
    memset(&g_mouse_state, 0, sizeof(g_mouse_state));
    g_mouse_state.window = &grabbed_window;
    g_mouse_state.window_frame = grabbed_window.frame;
    g_mouse_state.resize_requested_frame = grabbed_window.frame;
    g_mouse_state.down_location = CGPointMake(100.0f, 100.0f);
    g_mouse_state.resize_requested_location = g_mouse_state.down_location;
    g_mouse_state.direction = HANDLE_RIGHT | HANDLE_TOP;
    g_mouse_state.current_action = MOUSE_MODE_RESIZE;
    g_mouse_state.active_button = kCGMouseButtonRight;
    g_mission_control_mode = MISSION_CONTROL_MODE_INACTIVE;
    g_mouse_drag_resize_call_count = 0;
    g_mouse_drop_adjust_call_count = 0;
    g_mouse_drag_resize_time = read_os_freq();
    g_mouse_state.resize_requested_time = g_mouse_drag_resize_time;
    event_loop_test_mouse_drag_resize_window = test_mouse_drag_resize_window;
    event_loop_test_mouse_drag_time = test_mouse_drag_time;
    event_loop_test_mouse_drop_try_adjust_bsp_grid = test_mouse_drop_adjust;

    CGEventRef mouse_up = CGEventCreateMouseEvent(NULL, kCGEventRightMouseUp,
                                                  CGPointMake(105.5f, 97.25f), kCGMouseButtonRight);
    TEST_CHECK(mouse_up != NULL, true);
    if (mouse_up) EVENT_HANDLER_MOUSE_UP(mouse_up, 0);
    TEST_CHECK(g_mouse_drag_resize_call_count, 1);
    TEST_CHECK(g_mouse_drag_resize_frames[0].origin.y, 27.25f);
    TEST_CHECK(g_mouse_drag_resize_frames[0].size.width, 405.5f);
    TEST_CHECK(g_mouse_drag_resize_frames[0].size.height, 302.75f);
    TEST_CHECK(grabbed_window.frame.origin.y, 30.0f);
    TEST_CHECK(grabbed_window.frame.size.width, 400.0f);
    TEST_CHECK(g_mouse_drop_adjust_call_count, 1);
    TEST_CHECK(g_mouse_drop_adjust_info.dx, 0.0f);
    TEST_CHECK(g_mouse_drop_adjust_info.dy, -2.75f);
    TEST_CHECK(g_mouse_drop_adjust_info.dw, 5.5f);
    TEST_CHECK(g_mouse_drop_adjust_info.dh, 2.75f);
    TEST_CHECK(g_mouse_state.window == NULL, true);
    TEST_CHECK(g_mouse_state.active_button, MOUSE_BUTTON_NONE);

    event_loop_test_mouse_drag_resize_window = saved_resize_callback;
    event_loop_test_mouse_drag_time = saved_time_callback;
    event_loop_test_mouse_drop_try_adjust_bsp_grid = saved_drop_callback;
    g_mouse_drag_resize_call_count = saved_resize_call_count;
    g_mouse_drop_adjust_call_count = saved_drop_call_count;
    g_mouse_drop_adjust_info = saved_drop_info;
    g_mouse_state = saved_mouse_state;
    table_free(&g_window_manager.managed_window);
    g_window_manager.managed_window = saved_managed_window;
    g_mission_control_mode = saved_mission_control_mode;
    if (window_ref) CFRelease(window_ref);
});

TEST_FUNC(mouse_bsp_live_resize_reflows_incrementally_and_skips_release_adjustment,
{
    struct mouse_state saved_mouse_state = g_mouse_state;
    TEST_SAVE(g_window_manager.managed_window);
    TEST_SAVE(g_mission_control_mode);
    __auto_type saved_live_callback = event_loop_test_mouse_bsp_live_resize;
    __auto_type saved_resize_callback = event_loop_test_mouse_drag_resize_window;
    __auto_type saved_time_callback = event_loop_test_mouse_drag_time;
    __auto_type saved_drop_callback = event_loop_test_mouse_drop_try_adjust_bsp_grid;
    int saved_resize_call_count = g_mouse_drag_resize_call_count;
    int saved_drop_call_count = g_mouse_drop_adjust_call_count;
    struct table managed_window;
    table_init(&managed_window, 1, hash_wm, compare_wm);

    struct window grabbed_window = {
        .id = 1201,
        .frame = { { 20.0f, 30.0f }, { 400.0f, 300.0f } }
    };
    grabbed_window.id_ptr = &grabbed_window.id;
    struct window_node node = {
        .window_list = { grabbed_window.id }, .window_order = { grabbed_window.id },
        .window_count = 1, .area = { 20.0f, 30.0f, 400.0f, 300.0f }
    };
    struct view view = { .sid = 44, .layout = VIEW_BSP, .root = &node };
    table_add(&managed_window, &grabbed_window.id, &view);

    g_window_manager.managed_window = managed_window;
    memset(&g_mouse_state, 0, sizeof(g_mouse_state));
    g_mouse_state.window = &grabbed_window;
    g_mouse_state.window_frame = grabbed_window.frame;
    g_mouse_state.resize_requested_frame = grabbed_window.frame;
    g_mouse_state.down_location = CGPointMake(100.0f, 100.0f);
    g_mouse_state.drag_location = g_mouse_state.down_location;
    g_mouse_state.resize_requested_location = g_mouse_state.down_location;
    g_mouse_state.direction = HANDLE_RIGHT | HANDLE_BOTTOM;
    g_mouse_state.current_action = MOUSE_MODE_RESIZE;
    g_mouse_state.active_button = kCGMouseButtonRight;
    g_mouse_state.bsp_live_resize = true;
    g_mouse_state.bsp_live_resize_active = true;
    g_mission_control_mode = MISSION_CONTROL_MODE_INACTIVE;
    g_mouse_drag_resize_call_count = 0;
    g_mouse_drop_adjust_call_count = 0;
    g_mouse_bsp_live_resize_call_count = 0;
    g_mouse_bsp_live_resize_result = WINDOW_OP_ERROR_SUCCESS;
    g_mouse_bsp_live_resize_node = &node;
    g_mouse_drag_resize_time = read_os_freq();
    g_mouse_state.resize_requested_time = g_mouse_drag_resize_time;
    event_loop_test_mouse_bsp_live_resize = test_mouse_bsp_live_resize;
    event_loop_test_mouse_drag_resize_window = test_mouse_drag_resize_window;
    event_loop_test_mouse_drag_time = test_mouse_drag_time;
    event_loop_test_mouse_drop_try_adjust_bsp_grid = test_mouse_drop_adjust;

    g_mouse_drag_resize_time += read_os_freq() / 25;
    CGEventRef first_drag = CGEventCreateMouseEvent(NULL, kCGEventRightMouseDragged,
                                                    CGPointMake(110.0f, 108.0f), kCGMouseButtonRight);
    TEST_CHECK(first_drag != NULL, true);
    if (first_drag) EVENT_HANDLER_MOUSE_DRAGGED(first_drag, 0);
    TEST_CHECK(g_mouse_bsp_live_resize_call_count, 1);
    TEST_CHECK(g_mouse_bsp_live_resize_direction, HANDLE_RIGHT | HANDLE_BOTTOM);
    TEST_CHECK(g_mouse_bsp_live_resize_dx, 10.0f);
    TEST_CHECK(g_mouse_bsp_live_resize_dy, 8.0f);
    TEST_CHECK(g_mouse_drag_resize_call_count, 0);
    TEST_CHECK(g_mouse_state.bsp_live_resize_applied, true);
    TEST_CHECK(g_mouse_state.resize_requested_location.x, 110.0f);
    TEST_CHECK(g_mouse_state.resize_requested_frame.size.width, 410.0f);
    TEST_CHECK(g_mouse_state.resize_requested_frame.size.height, 308.0f);

    g_mouse_drag_resize_time += read_os_freq() / 1000;
    CGEventRef rate_limited = CGEventCreateMouseEvent(NULL, kCGEventRightMouseDragged,
                                                      CGPointMake(120.0f, 118.0f), kCGMouseButtonRight);
    TEST_CHECK(rate_limited != NULL, true);
    if (rate_limited) EVENT_HANDLER_MOUSE_DRAGGED(rate_limited, 0);
    TEST_CHECK(g_mouse_bsp_live_resize_call_count, 1);
    TEST_CHECK(g_mouse_drag_resize_call_count, 0);

    g_mouse_drag_resize_time += read_os_freq() / 1000;
    CGEventRef mouse_up = CGEventCreateMouseEvent(NULL, kCGEventRightMouseUp,
                                                  CGPointMake(112.0f, 109.0f), kCGMouseButtonRight);
    TEST_CHECK(mouse_up != NULL, true);
    if (mouse_up) EVENT_HANDLER_MOUSE_UP(mouse_up, 0);
    TEST_CHECK(g_mouse_bsp_live_resize_call_count, 2);
    TEST_CHECK(g_mouse_bsp_live_resize_dx, 2.0f);
    TEST_CHECK(g_mouse_bsp_live_resize_dy, 1.0f);
    TEST_CHECK(g_mouse_drag_resize_call_count, 0);
    TEST_CHECK(g_mouse_drop_adjust_call_count, 0);
    TEST_CHECK(node.area.w, 412.0f);
    TEST_CHECK(node.area.h, 309.0f);
    TEST_CHECK(g_mouse_state.window == NULL, true);
    TEST_CHECK(g_mouse_state.bsp_live_resize_active, false);
    TEST_CHECK(g_mouse_state.bsp_live_resize_applied, false);

    event_loop_test_mouse_bsp_live_resize = saved_live_callback;
    event_loop_test_mouse_drag_resize_window = saved_resize_callback;
    event_loop_test_mouse_drag_time = saved_time_callback;
    event_loop_test_mouse_drop_try_adjust_bsp_grid = saved_drop_callback;
    g_mouse_drag_resize_call_count = saved_resize_call_count;
    g_mouse_drop_adjust_call_count = saved_drop_call_count;
    g_mouse_bsp_live_resize_node = NULL;
    g_mouse_state = saved_mouse_state;
    table_free(&g_window_manager.managed_window);
});

TEST_FUNC(mouse_bsp_live_resize_ignores_fenceless_steps_without_stretching,
{
    struct mouse_state saved_mouse_state = g_mouse_state;
    TEST_SAVE(g_window_manager.managed_window);
    TEST_SAVE(g_mission_control_mode);
    __auto_type saved_live_callback = event_loop_test_mouse_bsp_live_resize;
    __auto_type saved_resize_callback = event_loop_test_mouse_drag_resize_window;
    __auto_type saved_time_callback = event_loop_test_mouse_drag_time;
    __auto_type saved_drop_callback = event_loop_test_mouse_drop_try_adjust_bsp_grid;
    int saved_resize_call_count = g_mouse_drag_resize_call_count;
    int saved_drop_call_count = g_mouse_drop_adjust_call_count;
    struct table managed_window;
    table_init(&managed_window, 1, hash_wm, compare_wm);

    struct window grabbed_window = {
        .id = 1202,
        .frame = { { 20.0f, 30.0f }, { 400.0f, 300.0f } }
    };
    grabbed_window.id_ptr = &grabbed_window.id;
    struct window_node node = {
        .window_list = { grabbed_window.id }, .window_order = { grabbed_window.id },
        .window_count = 1, .area = { 20.0f, 30.0f, 400.0f, 300.0f }
    };
    struct view view = { .sid = 45, .layout = VIEW_BSP, .root = &node };
    table_add(&managed_window, &grabbed_window.id, &view);

    g_window_manager.managed_window = managed_window;
    memset(&g_mouse_state, 0, sizeof(g_mouse_state));
    g_mouse_state.window = &grabbed_window;
    g_mouse_state.window_frame = grabbed_window.frame;
    g_mouse_state.resize_requested_frame = grabbed_window.frame;
    g_mouse_state.down_location = CGPointMake(100.0f, 100.0f);
    g_mouse_state.drag_location = g_mouse_state.down_location;
    g_mouse_state.resize_requested_location = g_mouse_state.down_location;
    g_mouse_state.direction = HANDLE_RIGHT | HANDLE_BOTTOM;
    g_mouse_state.current_action = MOUSE_MODE_RESIZE;
    g_mouse_state.active_button = kCGMouseButtonRight;
    g_mouse_state.bsp_live_resize = true;
    g_mouse_state.bsp_live_resize_active = true;
    g_mission_control_mode = MISSION_CONTROL_MODE_INACTIVE;
    g_mouse_drag_resize_call_count = 0;
    g_mouse_drop_adjust_call_count = 0;
    g_mouse_bsp_live_resize_call_count = 0;
    g_mouse_bsp_live_resize_result = WINDOW_OP_ERROR_INVALID_DST_NODE;
    g_mouse_bsp_live_resize_node = &node;
    g_mouse_drag_resize_time = read_os_freq();
    g_mouse_state.resize_requested_time = g_mouse_drag_resize_time;
    event_loop_test_mouse_bsp_live_resize = test_mouse_bsp_live_resize;
    event_loop_test_mouse_drag_resize_window = test_mouse_drag_resize_window;
    event_loop_test_mouse_drag_time = test_mouse_drag_time;
    event_loop_test_mouse_drop_try_adjust_bsp_grid = test_mouse_drop_adjust;

    g_mouse_drag_resize_time += read_os_freq() / 25;
    CGEventRef drag = CGEventCreateMouseEvent(NULL, kCGEventRightMouseDragged,
                                              CGPointMake(130.0f, 140.0f), kCGMouseButtonRight);
    TEST_CHECK(drag != NULL, true);
    if (drag) EVENT_HANDLER_MOUSE_DRAGGED(drag, 0);
    TEST_CHECK(g_mouse_bsp_live_resize_call_count, 1);
    TEST_CHECK(g_mouse_drag_resize_call_count, 0);
    TEST_CHECK(g_mouse_state.bsp_live_resize_applied, false);
    TEST_CHECK(node.area.w, 400.0f);
    TEST_CHECK(node.area.h, 300.0f);

    CGEventRef mouse_up = CGEventCreateMouseEvent(NULL, kCGEventRightMouseUp,
                                                  CGPointMake(130.0f, 140.0f), kCGMouseButtonRight);
    TEST_CHECK(mouse_up != NULL, true);
    if (mouse_up) EVENT_HANDLER_MOUSE_UP(mouse_up, 0);
    TEST_CHECK(g_mouse_bsp_live_resize_call_count, 2);
    TEST_CHECK(g_mouse_drag_resize_call_count, 0);
    TEST_CHECK(g_mouse_drop_adjust_call_count, 0);
    TEST_CHECK(node.area.w, 400.0f);
    TEST_CHECK(node.area.h, 300.0f);

    event_loop_test_mouse_bsp_live_resize = saved_live_callback;
    event_loop_test_mouse_drag_resize_window = saved_resize_callback;
    event_loop_test_mouse_drag_time = saved_time_callback;
    event_loop_test_mouse_drop_try_adjust_bsp_grid = saved_drop_callback;
    g_mouse_drag_resize_call_count = saved_resize_call_count;
    g_mouse_drop_adjust_call_count = saved_drop_call_count;
    g_mouse_bsp_live_resize_node = NULL;
    g_mouse_state = saved_mouse_state;
    table_free(&g_window_manager.managed_window);
});

TEST_FUNC(mouse_dragged_unmanaged_window_preserves_owner_gesture,
{
    struct mouse_state saved_mouse_state = g_mouse_state;
    struct table saved_managed_window = g_window_manager.managed_window;
    enum mission_control_mode saved_mission_control_mode = g_mission_control_mode;
    __auto_type saved_move_callback = event_loop_test_mouse_drag_move_window;
    int saved_move_call_count = g_mouse_drag_move_call_count;
    struct window *saved_move_window = g_mouse_drag_move_window;
    struct table unmanaged_window;
    table_init(&unmanaged_window, 1, hash_wm, compare_wm);

    AXUIElementRef window_ref = AXUIElementCreateApplication(getpid());
    struct window grabbed_window = {
        .ref = window_ref,
        .id = 987,
        .frame = { { 20.0f, 30.0f }, { 400.0f, 300.0f } },
        .flags = WINDOW_FLOAT
    };
    grabbed_window.id_ptr = &grabbed_window.id;

    g_window_manager.managed_window = unmanaged_window;
    memset(&g_mouse_state, 0, sizeof(g_mouse_state));
    g_mouse_state.window = &grabbed_window;
    g_mouse_state.window_frame = grabbed_window.frame;
    g_mouse_state.down_location = CGPointMake(40.0f, 50.0f);
    g_mouse_state.current_action = MOUSE_MODE_MOVE;
    g_mouse_state.active_button = kCGMouseButtonLeft;
    g_mission_control_mode = MISSION_CONTROL_MODE_INACTIVE;
    g_mouse_drag_move_call_count = 0;
    g_mouse_drag_move_window = NULL;
    event_loop_test_mouse_drag_move_window = test_mouse_drag_move_window;

    CGEventRef first_drag = CGEventCreateMouseEvent(NULL, kCGEventLeftMouseDragged,
                                                    CGPointMake(45.0f, 55.0f), kCGMouseButtonLeft);
    TEST_CHECK(first_drag != NULL, true);
    if (first_drag) EVENT_HANDLER_MOUSE_DRAGGED(first_drag, 0);

    TEST_CHECK(g_mouse_drag_move_call_count, 1);
    TEST_CHECK(g_mouse_drag_move_window == &grabbed_window, true);
    TEST_CHECK(g_mouse_state.window == &grabbed_window, true);
    TEST_CHECK(g_mouse_state.current_action, MOUSE_MODE_MOVE);
    TEST_CHECK(g_mouse_state.active_button, kCGMouseButtonLeft);
    TEST_CHECK(g_mouse_state.drag_location.x, 45.0f);
    TEST_CHECK(g_mouse_state.drag_location.y, 55.0f);

    CGEventRef second_drag = CGEventCreateMouseEvent(NULL, kCGEventLeftMouseDragged,
                                                     CGPointMake(50.0f, 60.0f), kCGMouseButtonLeft);
    TEST_CHECK(second_drag != NULL, true);
    if (second_drag) EVENT_HANDLER_MOUSE_DRAGGED(second_drag, 0);

    TEST_CHECK(g_mouse_drag_move_call_count, 2);
    TEST_CHECK(g_mouse_drag_move_window == &grabbed_window, true);
    TEST_CHECK(g_mouse_state.window == &grabbed_window, true);
    TEST_CHECK(g_mouse_state.current_action, MOUSE_MODE_MOVE);
    TEST_CHECK(g_mouse_state.active_button, kCGMouseButtonLeft);
    TEST_CHECK(g_mouse_state.drag_location.x, 50.0f);
    TEST_CHECK(g_mouse_state.drag_location.y, 60.0f);

    CGEventRef mouse_up = CGEventCreateMouseEvent(NULL, kCGEventLeftMouseUp,
                                                  CGPointMake(50.0f, 60.0f), kCGMouseButtonLeft);
    TEST_CHECK(mouse_up != NULL, true);
    if (mouse_up) EVENT_HANDLER_MOUSE_UP(mouse_up, 0);

    TEST_CHECK(g_mouse_state.window == NULL, true);
    TEST_CHECK(g_mouse_state.current_action, MOUSE_MODE_NONE);
    TEST_CHECK(g_mouse_state.active_button, MOUSE_BUTTON_NONE);

    event_loop_test_mouse_drag_move_window = saved_move_callback;
    g_mouse_drag_move_call_count = saved_move_call_count;
    g_mouse_drag_move_window = saved_move_window;
    g_mouse_state = saved_mouse_state;
    table_free(&g_window_manager.managed_window);
    g_window_manager.managed_window = saved_managed_window;
    g_mission_control_mode = saved_mission_control_mode;
    if (window_ref) CFRelease(window_ref);
});

static uint32_t mouse_drop_test_display_for_point(CGPoint point)
{
    return point.x < 1000 ? 1 : 2;
}

static uint64_t mouse_drop_test_space_for_display(uint32_t did)
{
    return did == 2 ? 202 : 101;
}

static int32_t mouse_drop_test_no_window(int cid, int filter, int flags, int options,
                                          CGPoint *point, CGPoint *location, uint32_t *wid, int *owner)
{
    return kCGErrorFailure;
}

static bool mouse_drop_test_defer_frame_flush(uint64_t sid, void *context)
{
    return false;
}

#include "drop_preview.c"

static int32_t native_preview_hit(int cid, int filter, int flags, int options,
                                  CGPoint *point, CGPoint *location, uint32_t *wid, int *owner)
{
    *wid = 43;
    *owner = cid + 1;
    return kCGErrorSuccess;
}

static bool native_preview_show(struct window_node *node, void *context)
{
    return true;
}

TEST_FUNC(mouse_native_drag_previews_only_after_window_moves,
{
    struct native_resize_test_fixture f;
    native_resize_test_begin(&f, 42);
    TEST_OVERRIDE(g_window_manager.enable_active_window_highlight, false);
    TEST_OVERRIDE(view_test_platform_ops.feedback_show_observer, native_preview_show);
    TEST_OVERRIDE(event_loop_test_drag_point_display_id, mouse_drop_test_display_for_point);
    TEST_OVERRIDE(event_loop_test_drag_display_space_id, mouse_drop_test_space_for_display);
    TEST_OVERRIDE(window_server_hit_test_legacy_impl, native_preview_hit);
    TEST_SAVE(g_space_manager.view);
    table_init(&g_space_manager.view, 4, hash_view, compare_view);
    struct window target = { .id = 43, .frame = CGRectMake(420, 30, 400, 300) };
    struct window_node peer = { .window_count = 1, .window_list = {43}, .window_order = {43} };
    peer.area = (struct area) {420, 30, 400, 300};
    struct window_node root = { .left = &f.node, .right = &peer, .split = SPLIT_Y,
                                .area = {20, 30, 800, 300}, .ratio = 0.6f };
    f.view.auto_balance = SPLIT_X | SPLIT_Y;
    f.view.window_gap = 6;
    view_set_flag(&f.view, VIEW_ENABLE_GAP);
    f.node.parent = peer.parent = &root;
    f.view.root = &root;
    f.view.sid = 101;
    table_add(&g_window_manager.window, &target.id, &target);
    table_add(&g_space_manager.view, &f.view.sid, &f.view);
    native_resize_test_mouse_down(CGPointMake(80, 50));
    CGPoint center = CGPointMake(620, 180);
    EVENT_HANDLER_MOUSE_DRAGGED(CGEventCreateMouseEvent(NULL, kCGEventLeftMouseDragged, center, 0), 0);
    TEST_CHECK(g_mouse_state.feedback_node == NULL, true);
    f.window.frame.origin.x += 540;
    window_event_refresh_overlays(&f.window);
    TEST_CHECK(drop_overlay.active, true);
    TEST_CHECK(drop_overlay.current.action, MOUSE_DROP_ACTION_SWAP);
    TEST_CHECK(CGRectEqualToRect(drop_overlay.current.destination, target.frame), true);
    CGPoint edge = CGPointMake(430, 180);
    EVENT_HANDLER_MOUSE_DRAGGED(CGEventCreateMouseEvent(NULL, kCGEventLeftMouseDragged, edge, 0), 0);
    TEST_CHECK(g_mouse_state.preview_action, MOUSE_DROP_ACTION_WARP_LEFT);
    TEST_CHECK(drop_overlay.current.action, MOUSE_DROP_ACTION_SWAP);
    TEST_CHECK(CGRectEqualToRect(drop_overlay.current.destination, target.frame), true);

    CGPoint top = CGPointMake(620, 40), bottom = CGPointMake(620, 320);
    EVENT_HANDLER_MOUSE_DRAGGED(CGEventCreateMouseEvent(NULL, kCGEventLeftMouseDragged, top, 0), 0);
    TEST_CHECK(CGRectEqualToRect(drop_overlay.current.destination, CGRectMake(20, 30, 800, 147)), true);
    uint32_t tick = drop_overlay.generation;
    EVENT_HANDLER_MOUSE_DRAGGED(CGEventCreateMouseEvent(NULL, kCGEventLeftMouseDragged, bottom, 0), 0);
    TEST_CHECK(CGRectEqualToRect(drop_overlay.current.destination, CGRectMake(20, 183, 800, 147)), true);
    f.view.auto_balance = SPLIT_NONE;
    EVENT_HANDLER_MOUSE_DRAGGED(CGEventCreateMouseEvent(NULL, kCGEventLeftMouseDragged, bottom, 0), 0);
    TEST_CHECK(CGRectEqualToRect(drop_overlay.current.destination, CGRectMake(20, 212, 800, 117)), true);
    root.split = SPLIT_X;
    f.view.auto_balance = SPLIT_Y;
    CGPoint east = CGPointMake(810, 180);
    EVENT_HANDLER_MOUSE_DRAGGED(CGEventCreateMouseEvent(NULL, kCGEventLeftMouseDragged, east, 0), 0);
    TEST_CHECK(CGRectEqualToRect(drop_overlay.current.destination, CGRectMake(423, 30, 397, 300)), true);
    event_loop_abort_native_resize(true);
    drop_overlay_tick(tick);
    TEST_CHECK(drop_overlay.active, false);
    TEST_CHECK(g_mouse_state.preview_target, 0U);
    TEST_CHECK(g_mouse_state.feedback_node == NULL, true);
    TEST_CHECK(peer.insert_dir, 0);
    TEST_CHECK(g_mouse_state.native_move.window_id, 0U);

    peer.insert_dir = DIR_EAST;
    native_move_candidate_begin(&g_mouse_state, &f.window, kCGMouseButtonLeft);
    g_mouse_state.native_move.tile_drop = true;
    f.window.frame.origin.x += 10;
    EVENT_HANDLER_MOUSE_DRAGGED(CGEventCreateMouseEvent(NULL, kCGEventLeftMouseDragged, center, 0), 0);
    TEST_CHECK(peer.insert_dir, DIR_EAST);
    native_move_end(&g_mouse_state, kCGMouseButtonLeft);
    TEST_CHECK(peer.insert_dir, DIR_EAST);
    TEST_CHECK(g_mouse_state.feedback_node == NULL, true);
    table_free(&g_space_manager.view);
    TEST_RESTORE(g_space_manager.view);
    TEST_RESTORE(window_server_hit_test_legacy_impl);
    TEST_RESTORE(event_loop_test_drag_display_space_id);
    TEST_RESTORE(event_loop_test_drag_point_display_id);
    TEST_RESTORE(view_test_platform_ops.feedback_show_observer);
    TEST_RESTORE(g_window_manager.enable_active_window_highlight);
    native_resize_test_end(&f);
})

TEST_FUNC(mouse_native_drag_survives_position_only_resize_notification,
{
    TEST_SAVE(g_mouse_state);
    g_mouse_state = (struct mouse_state) {0};
    struct window window = { .id = 42, .frame = CGRectMake(0, 0, 400, 300) };
    native_move_candidate_begin(&g_mouse_state, &window, kCGMouseButtonLeft);
    g_mouse_state.native_move.tile_drop = true;
    window.frame.origin.x += 50;
    native_move_on_resize(&window, false);
    TEST_CHECK(g_mouse_state.native_move.window_id, window.id);
    window.frame.size.width += 50;
    native_move_on_resize(&window, false);
    TEST_CHECK(g_mouse_state.native_move.window_id, 0U);
    TEST_RESTORE(g_mouse_state);
})

TEST_FUNC(mouse_native_drag_requires_window_motion_before_drop,
{
    struct native_resize_test_fixture f;
    native_resize_test_begin(&f, 42);
    TEST_OVERRIDE(g_window_manager.enable_active_window_highlight, false);
    TEST_OVERRIDE(g_window_manager.purify_mode, PURIFY_DISABLED);
    TEST_OVERRIDE(view_test_platform_ops.space_is_visible, mouse_drop_test_defer_frame_flush);
    TEST_OVERRIDE(event_loop_test_drag_point_display_id, mouse_drop_test_display_for_point);
    TEST_OVERRIDE(event_loop_test_drag_display_space_id, mouse_drop_test_space_for_display);
    TEST_OVERRIDE(window_server_hit_test_legacy_impl, mouse_drop_test_no_window);
    TEST_SAVE(g_space_manager.view);
    table_init(&g_space_manager.view, 4, hash_view, compare_view);
    struct window_node root = { .area = {1000, 0, 600, 400} };
    struct view dst = { .sid = 202, .layout = VIEW_BSP, .root = &root };
    f.view.sid = 101;
    table_add(&g_space_manager.view, &f.view.sid, &f.view);
    table_add(&g_space_manager.view, &dst.sid, &dst);
    g_native_resize_live_frame_override = true;
    CGPoint release = CGPointMake(1100, 50);
    for (int gesture = 0; gesture < 3; ++gesture) {
        native_resize_test_mouse_down(CGPointMake(80, 50));
        CGEventRef drag = CGEventCreateMouseEvent(NULL, kCGEventLeftMouseDragged, release, kCGMouseButtonLeft);
        TEST_CHECK(drag != NULL, true);
        if (drag) EVENT_HANDLER_MOUSE_DRAGGED(drag, kCGMouseButtonLeft);
        // Mouse-up can precede the AX move notification. A content drag leaves the frame unchanged.
        g_native_resize_live_frame = f.window.frame;
        if (gesture != 0) g_native_resize_live_frame.origin.x += 1020;
        if (gesture == 1) g_native_resize_live_frame.size.width += 50;
        native_resize_test_mouse_up(release);
        TEST_CHECK(window_manager_find_managed_window(&g_window_manager, &f.window), (gesture == 2 ? &dst : &f.view));
        TEST_CHECK(g_mouse_state.current_action, MOUSE_MODE_NONE);
    }
    table_free(&g_space_manager.view);
    TEST_RESTORE(g_space_manager.view);
    TEST_RESTORE(window_server_hit_test_legacy_impl);
    TEST_RESTORE(event_loop_test_drag_display_space_id);
    TEST_RESTORE(event_loop_test_drag_point_display_id);
    TEST_RESTORE(view_test_platform_ops.space_is_visible);
    TEST_RESTORE(g_window_manager.purify_mode);
    TEST_RESTORE(g_window_manager.enable_active_window_highlight);
    native_resize_test_end(&f);
})

TEST_FUNC(mouse_drag_cross_display_drop_does_not_wait_for_ax_frame,
{
    TEST_SAVE(g_mouse_state);
    TEST_OVERRIDE(g_mission_control_mode, MISSION_CONTROL_MODE_INACTIVE);
    TEST_OVERRIDE(g_window_manager.purify_mode, PURIFY_DISABLED);
    TEST_OVERRIDE(view_test_platform_ops.space_is_visible, mouse_drop_test_defer_frame_flush);
    TEST_OVERRIDE(event_loop_test_drag_point_display_id, mouse_drop_test_display_for_point);
    TEST_OVERRIDE(event_loop_test_drag_display_space_id, mouse_drop_test_space_for_display);
    TEST_OVERRIDE(event_loop_test_mouse_drag_move_window, test_mouse_drag_move_window);
    TEST_SAVE(g_mouse_drag_move_call_count);
    TEST_SAVE(g_mouse_drag_move_window);
    TEST_OVERRIDE(window_server_hit_test_legacy_impl, mouse_drop_test_no_window);
    TEST_SAVE(g_window_manager.managed_window);
    TEST_SAVE(g_space_manager.view);
    table_init(&g_window_manager.managed_window, 4, hash_wm, compare_wm);
    table_init(&g_space_manager.view, 4, hash_view, compare_view);

    struct window window = { .id = 42, .frame = CGRectMake(10, 20, 400, 300) };
    window.id_ptr = &window.id;
    struct window_node src_root = {
        .window_list = {42}, .window_order = {42}, .window_count = 1,
        .area = {10, 20, 400, 300}
    };
    struct window_node dst_root = { .area = {1000, 0, 600, 400} };
    struct view src = { .sid = 101, .layout = VIEW_BSP, .root = &src_root };
    struct view dst = { .sid = 202, .layout = VIEW_BSP, .root = &dst_root };
    table_add(&g_window_manager.managed_window, &window.id, &src);
    table_add(&g_space_manager.view, &src.sid, &src);
    table_add(&g_space_manager.view, &dst.sid, &dst);
    g_mouse_state = (struct mouse_state) {0};

    CGPoint down = CGPointMake(40, 50);
    CGPoint release = CGPointMake(1100, 50);
    mouse_drag_begin(&g_mouse_state, MOUSE_MODE_MOVE, kCGMouseButtonLeft, &window, down);
    mouse_drag_end(kCGMouseButtonLeft, release);
    TEST_CHECK(window_manager_find_managed_window(&g_window_manager, &window), &src);

    mouse_drag_begin(&g_mouse_state, MOUSE_MODE_MOVE, kCGMouseButtonLeft, &window, down);
    // Keep the simulated move local: the stub leaves WINDOW_MOVED pending.
    g_mouse_state.drag_clamp_valid = true;
    g_mouse_state.drag_clamp_display_frame = CGRectMake(0, 0, 2000, 600);
    CGEventRef drag = CGEventCreateMouseEvent(NULL, kCGEventLeftMouseDragged, release, kCGMouseButtonLeft);
    TEST_CHECK(drag != NULL, true);
    if (drag) EVENT_HANDLER_MOUSE_DRAGGED(drag, kCGMouseButtonLeft);
    mouse_drag_end(kCGMouseButtonLeft, release);
    TEST_CHECK(window_manager_find_managed_window(&g_window_manager, &window), &dst);
    TEST_CHECK(view_find_window_node(&src, window.id), NULL);
    TEST_CHECK(view_find_window_node(&dst, window.id), &dst_root);

    table_free(&g_space_manager.view);
    table_free(&g_window_manager.managed_window);
    TEST_RESTORE(g_space_manager.view);
    TEST_RESTORE(g_window_manager.managed_window);
    TEST_RESTORE(window_server_hit_test_legacy_impl);
    TEST_RESTORE(event_loop_test_drag_display_space_id);
    TEST_RESTORE(event_loop_test_drag_point_display_id);
    TEST_RESTORE(view_test_platform_ops.space_is_visible);
    TEST_RESTORE(g_window_manager.purify_mode);
    TEST_RESTORE(g_mission_control_mode);
    TEST_RESTORE(g_mouse_state);
});

TEST_FUNC(mouse_drag_owner_button_controls_events_and_reset,
{
    struct window grabbed_window = {0};
    struct mouse_state mouse_state = {
        .window = &grabbed_window,
        .current_action = MOUSE_MODE_MOVE,
        .active_button = kCGMouseButtonLeft
    };

    TEST_CHECK(mouse_drag_event_is_owner(&mouse_state, kCGMouseButtonRight), false);
    TEST_CHECK(mouse_drag_reset_if_owner(&mouse_state, kCGMouseButtonRight), false);
    TEST_CHECK(mouse_state.window == &grabbed_window, true);
    TEST_CHECK(mouse_state.current_action, MOUSE_MODE_MOVE);
    TEST_CHECK(mouse_state.active_button, kCGMouseButtonLeft);
    TEST_CHECK(mouse_drag_event_is_owner(&mouse_state, kCGMouseButtonLeft), true);
    TEST_CHECK(mouse_drag_reset_if_owner(&mouse_state, kCGMouseButtonLeft), true);
    TEST_CHECK(mouse_state.window == NULL, true);
    TEST_CHECK(mouse_state.current_action, MOUSE_MODE_NONE);
    TEST_CHECK(mouse_state.active_button, MOUSE_BUTTON_NONE);

    mouse_state.window = &grabbed_window;
    mouse_state.current_action = MOUSE_MODE_RESIZE;
    mouse_state.active_button = kCGMouseButtonRight;

    TEST_CHECK(mouse_drag_event_is_owner(&mouse_state, kCGMouseButtonLeft), false);
    TEST_CHECK(mouse_drag_reset_if_owner(&mouse_state, kCGMouseButtonLeft), false);
    TEST_CHECK(mouse_state.window == &grabbed_window, true);
    TEST_CHECK(mouse_state.current_action, MOUSE_MODE_RESIZE);
    TEST_CHECK(mouse_state.active_button, kCGMouseButtonRight);
    TEST_CHECK(mouse_drag_event_is_owner(&mouse_state, kCGMouseButtonRight), true);
    TEST_CHECK(mouse_drag_reset_if_owner(&mouse_state, kCGMouseButtonRight), true);
    TEST_CHECK(mouse_state.window == NULL, true);
    TEST_CHECK(mouse_state.current_action, MOUSE_MODE_NONE);
    TEST_CHECK(mouse_state.active_button, MOUSE_BUTTON_NONE);
});

TEST_FUNC(mouse_drag_lost_release_is_owned_and_resets_safely,
{
    TEST_SAVE(g_mouse_state);
    TEST_SAVE(g_window_manager.managed_window);
    TEST_SAVE(g_mission_control_mode);
    struct table managed_window;
    table_init(&managed_window, 1, hash_wm, compare_wm);

    struct window window = { .id = 991, .frame = { { 20.0f, 30.0f }, { 400.0f, 300.0f } } };
    window.id_ptr = &window.id;
    g_window_manager.managed_window = managed_window;
    g_mission_control_mode = MISSION_CONTROL_MODE_INACTIVE;
    g_mouse_state = (struct mouse_state) {
        .window = &window,
        .window_frame = window.frame,
        .current_action = MOUSE_MODE_MOVE,
        .active_button = kCGMouseButtonLeft,
        .down_location = { 40.0f, 50.0f },
        .drag_location = { 75.0f, 85.0f }
    };

    TEST_CHECK(mouse_drag_has_lost_release(&g_mouse_state, kCGMouseButtonLeft), true);
    TEST_CHECK(mouse_drag_has_lost_release(&g_mouse_state, kCGMouseButtonRight), false);
    mouse_drag_end(kCGMouseButtonRight, g_mouse_state.drag_location);
    TEST_CHECK(g_mouse_state.window == &window, true);
    mouse_drag_end(kCGMouseButtonLeft, g_mouse_state.drag_location);
    TEST_CHECK(g_mouse_state.window == NULL, true);
    TEST_CHECK(g_mouse_state.current_action, MOUSE_MODE_NONE);
    TEST_CHECK(g_mouse_state.active_button, MOUSE_BUTTON_NONE);
    TEST_CHECK(CGPointEqualToPoint(g_mouse_state.drag_location, CGPointZero), true);

    g_mouse_state = (struct mouse_state) {
        .window = &window,
        .window_frame = window.frame,
        .current_action = MOUSE_MODE_MOVE,
        .active_button = kCGMouseButtonLeft,
        .down_location = { 40.0f, 50.0f },
        .drag_location = { 75.0f, 85.0f }
    };
    CGEventRef other_down = CGEventCreateMouseEvent(NULL, kCGEventRightMouseDown,
                                                    CGPointMake(80.0f, 90.0f), kCGMouseButtonRight);
    TEST_CHECK(other_down != NULL, true);
    if (other_down) EVENT_HANDLER_MOUSE_DOWN(other_down, MOUSE_MODE_NONE);
    TEST_CHECK(g_mouse_state.window == &window, true);

    CGEventRef owner_down = CGEventCreateMouseEvent(NULL, kCGEventLeftMouseDown,
                                                    CGPointMake(80.0f, 90.0f), kCGMouseButtonLeft);
    TEST_CHECK(owner_down != NULL, true);
    if (owner_down) EVENT_HANDLER_MOUSE_DOWN(owner_down, MOUSE_MODE_NONE);
    TEST_CHECK(g_mouse_state.window == NULL, true);
    TEST_CHECK(g_mouse_state.current_action, MOUSE_MODE_NONE);
    TEST_CHECK(g_mouse_state.active_button, MOUSE_BUTTON_NONE);

    table_free(&g_window_manager.managed_window);
});

TEST_FUNC(mouse_drag_reset_clears_feedback_window_action_and_button_state,
{
    struct window_node feedback_node = {0};
    struct window grabbed_window = {0};
    struct window_node *saved_feedback_node = g_mouse_state.feedback_node;
    struct window *saved_window = g_mouse_state.window;
    TEST_SAVE(g_mouse_state.current_action);
    TEST_SAVE(g_mouse_state.active_button);

    g_mouse_state.feedback_node = &feedback_node;
    g_mouse_state.feedback_direction = DIR_EAST;
    g_mouse_state.window = &grabbed_window;
    g_mouse_state.current_action = MOUSE_MODE_MOVE;
    g_mouse_state.active_button = kCGMouseButtonLeft;
    mouse_drag_reset(&g_mouse_state);

    TEST_CHECK(feedback_node.insert_dir, 0);
    TEST_CHECK(g_mouse_state.feedback_node == NULL, true);
    TEST_CHECK(g_mouse_state.window == NULL, true);
    TEST_CHECK(g_mouse_state.current_action, MOUSE_MODE_NONE);
    TEST_CHECK(g_mouse_state.active_button, MOUSE_BUTTON_NONE);

    g_mouse_state.feedback_node = saved_feedback_node;
    g_mouse_state.window = saved_window;
});

TEST_FUNC(mouse_drag_feedback_rejects_source_node_and_normalizes_stack_layout,
{
    struct window_node source = {0};
    struct window_node target = {0};
    struct view bsp = { .layout = VIEW_BSP };
    struct view stack = { .layout = VIEW_STACK };

    TEST_CHECK(mouse_drag_feedback_target_is_valid(&source, &target), true);
    TEST_CHECK(mouse_drag_feedback_target_is_valid(&source, &source), false);
    TEST_CHECK(mouse_drag_feedback_target_is_valid(&source, NULL), false);
    TEST_CHECK(mouse_drag_feedback_target_is_valid(NULL, &target), false);
    TEST_CHECK(mouse_drag_feedback_direction(&bsp, DIR_EAST), DIR_EAST);
    TEST_CHECK(mouse_drag_feedback_direction(&stack, DIR_EAST), STACK);
    TEST_CHECK(mouse_drag_feedback_direction(&stack, 0), 0);

    struct mouse_state state = { .feedback_node = &source, .feedback_direction = DIR_EAST };
    mouse_drag_clear_feedback(&state);
    TEST_CHECK(source.insert_dir, 0);
    TEST_CHECK(state.feedback_node == NULL, true);
});

TEST_FUNC(insert_feedback_destroy_clears_mouse_reference,
{
    struct window_node node = {0};
    struct window_node *saved_feedback_node = g_mouse_state.feedback_node;
    g_mouse_state.feedback_node = &node;

    insert_feedback_destroy(&node);

    TEST_CHECK(g_mouse_state.feedback_node == NULL, true);
    g_mouse_state.feedback_node = saved_feedback_node;
});

TEST_FUNC(insert_feedback_invalid_direction_and_no_action_cleanup,
{
    struct window_node node = {0};
    struct window_node *saved_feedback_node = g_mouse_state.feedback_node;

    g_mouse_state.feedback_node = &node;
    node.insert_dir = 0;
    insert_feedback_show(&node);
    TEST_CHECK(node.feedback_window.id, 0U);
    TEST_CHECK(g_mouse_state.feedback_node == NULL, true);

    g_mouse_state.feedback_node = &node;
    node.insert_dir = UINT8_MAX;
    insert_feedback_show(&node);
    TEST_CHECK(node.feedback_window.id, 0U);
    TEST_CHECK(g_mouse_state.feedback_node == NULL, true);

    g_mouse_state.feedback_node = saved_feedback_node;
});

TEST_FUNC(insert_feedback_rekeys_on_stack_order_mutations,
{
    long saved_macos_version = workspace_macos_major_version();

    workspace_set_macos_version(26);
    table_init(&g_window_manager.insert_feedback, 20, hash_wm, compare_wm);

    struct window_node remove_node = {0};
    remove_node.window_list[0] = 11;
    remove_node.window_list[1] = 12;
    remove_node.window_order[0] = 11;
    remove_node.window_order[1] = 12;
    remove_node.window_count = 2;
    remove_node.feedback_window.id = 1;
    table_add(&g_window_manager.insert_feedback, &remove_node.window_order[0], &remove_node);

    struct view remove_view = { .root = &remove_node };
    struct window removed_window = { .id = 11 };
    view_remove_window_node(&remove_view, &removed_window);

    uint32_t old_remove_key = 11;
    uint32_t new_remove_key = 12;
    TEST_CHECK(table_find(&g_window_manager.insert_feedback, &old_remove_key) == NULL, true);
    TEST_CHECK(table_find(&g_window_manager.insert_feedback, &new_remove_key) == &remove_node, true);

    struct window_node a_node = {0};
    struct window_node b_node = {0};
    a_node.window_list[0] = 21;
    a_node.window_order[0] = 21;
    a_node.window_count = 1;
    a_node.feedback_window.id = 2;
    b_node.window_list[0] = 31;
    b_node.window_order[0] = 31;
    b_node.window_count = 1;
    b_node.feedback_window.id = 3;
    table_add(&g_window_manager.insert_feedback, &a_node.window_order[0], &a_node);
    table_add(&g_window_manager.insert_feedback, &b_node.window_order[0], &b_node);

    window_node_swap_window_list(&a_node, &b_node);

    uint32_t a_new_key = 31;
    uint32_t b_new_key = 21;
    TEST_CHECK(table_find(&g_window_manager.insert_feedback, &a_new_key) == &a_node, true);
    TEST_CHECK(table_find(&g_window_manager.insert_feedback, &b_new_key) == &b_node, true);

    struct window_node reorder_node = {0};
    reorder_node.window_list[0] = 41;
    reorder_node.window_list[1] = 42;
    reorder_node.window_order[0] = 41;
    reorder_node.window_order[1] = 42;
    reorder_node.window_count = 2;
    reorder_node.feedback_window.id = 4;
    table_add(&g_window_manager.insert_feedback, &reorder_node.window_order[0], &reorder_node);

    TEST_CHECK(window_node_make_window_order_head(&reorder_node, 42), true);

    uint32_t old_reorder_key = 41;
    uint32_t new_reorder_key = 42;
    TEST_CHECK(table_find(&g_window_manager.insert_feedback, &old_reorder_key) == NULL, true);
    TEST_CHECK(table_find(&g_window_manager.insert_feedback, &new_reorder_key) == &reorder_node, true);

    table_remove(&g_window_manager.insert_feedback, &new_remove_key);
    table_remove(&g_window_manager.insert_feedback, &a_new_key);
    table_remove(&g_window_manager.insert_feedback, &b_new_key);
    table_remove(&g_window_manager.insert_feedback, &new_reorder_key);
    table_free(&g_window_manager.insert_feedback);
    memset(&g_window_manager.insert_feedback, 0, sizeof(g_window_manager.insert_feedback));

    workspace_set_macos_version(saved_macos_version);
});

TEST_FUNC(insert_feedback_rekeys_collapsed_child_before_free,
{
    long saved_macos_version = workspace_macos_major_version();

    workspace_set_macos_version(26);
    table_init(&g_window_manager.insert_feedback, 20, hash_wm, compare_wm);

    struct window_node parent = {0};
    struct window_node child = {0};
    parent.window_list[0] = 52;
    parent.window_order[0] = 52;
    parent.window_count = 1;
    child.window_list[0] = 52;
    child.window_order[0] = 52;
    child.window_count = 1;
    child.feedback_window.id = 5;
    table_add(&g_window_manager.insert_feedback, &child.window_order[0], &child);

    struct window_node *saved_feedback_node = g_mouse_state.feedback_node;
    g_mouse_state.feedback_node = &child;
    insert_feedback_adopt(&parent, &child);

    uint32_t survivor_key = 52;
    TEST_CHECK(table_find(&g_window_manager.insert_feedback, &survivor_key) == &parent, true);
    TEST_CHECK(child.feedback_window.id, 0);
    TEST_CHECK(g_mouse_state.feedback_node == &parent, true);
    table_remove(&g_window_manager.insert_feedback, &survivor_key);
    memset(&parent.feedback_window, 0, sizeof(parent.feedback_window));

    struct window_node no_window_parent = {0};
    struct window_node no_window_child = {0};
    g_mouse_state.feedback_node = &no_window_child;
    insert_feedback_adopt(&no_window_parent, &no_window_child);
    TEST_CHECK(g_mouse_state.feedback_node == &no_window_parent, true);

    g_mouse_state.feedback_node = saved_feedback_node;
    table_free(&g_window_manager.insert_feedback);
    memset(&g_window_manager.insert_feedback, 0, sizeof(g_window_manager.insert_feedback));

    workspace_set_macos_version(saved_macos_version);
});

TEST_FUNC(view_remove_window_node_sibling_collapse_requires_destination_reresolve,
{
    struct view view = {0};
    struct window_node *parent = malloc(sizeof(struct window_node));
    struct window_node *left = malloc(sizeof(struct window_node));
    struct window_node *right = malloc(sizeof(struct window_node));
    memset(parent, 0, sizeof(struct window_node));
    memset(left, 0, sizeof(struct window_node));
    memset(right, 0, sizeof(struct window_node));

    view.root = parent;
    parent->left = left;
    parent->right = right;
    left->parent = parent;
    right->parent = parent;

    left->window_list[0] = 61;
    left->window_order[0] = 61;
    left->window_count = 1;

    right->window_list[0] = 62;
    right->window_order[0] = 62;
    right->window_count = 1;

    struct window src_window = { .id = 61 };
    struct window_node *cached_dst_node = right;
    struct window_node *saved_feedback_node = g_mouse_state.feedback_node;
    g_mouse_state.feedback_node = left;

    view_remove_window_node(&view, &src_window);

    struct window_node *resolved_dst_node = view_find_window_node(&view, 62);
    TEST_CHECK(resolved_dst_node == NULL, false);
    TEST_CHECK(resolved_dst_node == cached_dst_node, false);
    TEST_CHECK(resolved_dst_node == view.root, true);
    TEST_CHECK(g_mouse_state.feedback_node == NULL, true);
    g_mouse_state.feedback_node = saved_feedback_node;

    free(parent);
});

TEST_FUNC(mouse_drop_action_restore_insertion_point_prefers_sibling_for_singleton_source,
{
    struct window_node parent = {0};
    struct window_node src_node = {0};
    struct window_node dst_node = {0};

    parent.left = &src_node;
    parent.right = &dst_node;
    src_node.parent = &parent;
    dst_node.parent = &parent;

    src_node.window_list[0] = 71;
    src_node.window_order[0] = 71;
    src_node.window_count = 1;

    dst_node.window_list[0] = 72;
    dst_node.window_order[0] = 72;
    dst_node.window_count = 1;

    struct window src_window = { .id = 71 };
    TEST_CHECK(mouse_drop_action_restore_insertion_point(&src_node, &src_window), 72);
});

TEST_FUNC(mouse_drop_action_warp_capture_includes_added_root_after_source_collapse,
{
    struct window_node removed = {0};
    struct window_node added = {0};
    struct window_node parent = {0};
    struct window_node grandparent = {0};

    added.parent = &parent;
    parent.parent = &grandparent;

    TEST_CHECK(mouse_drop_action_warp_should_capture_add(NULL, &added), true);
    TEST_CHECK(mouse_drop_action_warp_should_capture_add(&removed, &added), true);
    TEST_CHECK(mouse_drop_action_warp_should_capture_add(&added, &added), false);
    TEST_CHECK(mouse_drop_action_warp_should_capture_add(&parent, &added), false);
    TEST_CHECK(mouse_drop_action_warp_should_capture_add(&grandparent, &added), false);
});

TEST_FUNC(mouse_drop_action_warp_capacity_preflight_rejects_full_stack_destinations,
{
    struct view dst_view = {0};
    struct window_node dst_root = {0};
    struct window dst_window = { .id = 81 };

    dst_view.layout = VIEW_STACK;
    dst_view.root = &dst_root;

    for (int i = 0; i < NODE_MAX_WINDOW_COUNT; ++i) {
        dst_root.window_list[i] = 81 + i;
        dst_root.window_order[i] = 81 + i;
    }

    dst_root.window_count = NODE_MAX_WINDOW_COUNT;
    TEST_CHECK(mouse_drop_action_warp_capacity_available(&dst_view, &dst_window), false);

    dst_root.window_count = NODE_MAX_WINDOW_COUNT - 1;
    TEST_CHECK(mouse_drop_action_warp_capacity_available(&dst_view, &dst_window), true);
});

TEST_FUNC(mouse_drop_action_warp_capacity_preflight_rejects_full_stack_insert_nodes,
{
    struct view dst_view = {0};
    struct window_node dst_root = {0};
    struct window dst_window = { .id = 91 };

    dst_view.layout = VIEW_BSP;
    dst_view.root = &dst_root;

    for (int i = 0; i < NODE_MAX_WINDOW_COUNT; ++i) {
        dst_root.window_list[i] = 91 + i;
        dst_root.window_order[i] = 91 + i;
    }

    dst_root.window_count = NODE_MAX_WINDOW_COUNT;
    dst_root.insert_dir = STACK;
    TEST_CHECK(mouse_drop_action_warp_capacity_available(&dst_view, &dst_window), false);

    dst_root.insert_dir = DIR_EAST;
    TEST_CHECK(mouse_drop_action_warp_capacity_available(&dst_view, &dst_window), true);
});

TEST_FUNC(mouse_drop_action_rollback_failstop_exits,
{
    int status = 0;
    pid_t pid = fork();

    TEST_CHECK(pid != -1, true);
    if (pid == -1) return result;

    if (pid == 0) {
        mouse_drop_action_fail_rollback("test");
        _exit(EXIT_SUCCESS);
    }

    TEST_CHECK(waitpid(pid, &status, 0), pid);
    TEST_CHECK(WIFEXITED(status), true);
    if (WIFEXITED(status)) {
        TEST_CHECK(WEXITSTATUS(status) == EXIT_FAILURE, true);
    }
});

TEST_FUNC(display_cadence_core_stats_are_deterministic,
{
    const struct display_cadence_sample samples[] = {
        { 10.0, 20.0 }, { 11.0, 21.0 }, { 13.0, 24.0 },
        { 16.0, 28.0 }, { 20.0, 33.0 }
    };
    struct display_cadence_delta_stats stats = {0};
    TEST_CHECK(display_cadence_target_timestamps_are_monotonic(samples, 5), true);
    TEST_CHECK(display_cadence_delta_stats(samples, 5, true, &stats), true);
    TEST_CHECK(stats.count, 4U);
    TEST_CHECK(stats.p50, 2.0);
    TEST_CHECK(stats.p95, 4.0);
    TEST_CHECK(stats.min, 1.0);
    TEST_CHECK(stats.max, 4.0);
    TEST_CHECK(display_cadence_delta_stats(samples, 5, false, &stats), true);
    TEST_CHECK(stats.p50, 3.0);
    TEST_CHECK(stats.p95, 5.0);
});

TEST_FUNC(display_cadence_core_monotonicity_rejects_regressions_and_nonfinite,
{
    const struct display_cadence_sample regression[] = { { 1.0, 1.0 }, { 0.5, 2.0 } };
    const struct display_cadence_sample duplicate[] = { { 1.0, 1.0 }, { 1.0, 2.0 } };
    const struct display_cadence_sample zero_wall_delta[] = { { 1.0, 2.0 }, { 2.0, 2.0 } };
    const struct display_cadence_sample nan_value[] = { { NAN, 1.0 } };
    struct display_cadence_delta_stats stats = {0};
    TEST_CHECK(display_cadence_target_timestamps_are_monotonic(regression, 2), false);
    TEST_CHECK(display_cadence_target_timestamps_are_monotonic(duplicate, 2), false);
    TEST_CHECK(display_cadence_delta_stats(zero_wall_delta, 2, false, &stats), false);
    TEST_CHECK(display_cadence_target_timestamps_are_monotonic(nan_value, 1), false);
    TEST_CHECK(display_cadence_target_timestamps_are_monotonic(NULL, 0), true);
});

TEST_FUNC(display_cadence_stress_json_is_bounded_and_redacted,
{
    struct display_cadence_stress_lane lane = {
        .facts = { .nominal_refresh_available = true, .nominal_refresh_hz = 120.0,
                   .backing_scale_available = true, .backing_scale = 2.0 },
        .cycles_seen = 4, .cycles_with_callback = 4,
        .callback_count = 24, .callbacks_after_invalidate = 0
    };
    struct display_cadence_stress_metadata metadata = {
        .source_revision = "stress-commit", .fixture_revision = "stress-fixture-v1",
        .os_version = "27.0.1", .os_build = "26A434", .architecture = "arm64",
        .cycles_requested = 4, .cycles_completed = 4, .reinventory_interval = 2,
        .reinventory_count = 1, .screen_count = 1, .links_created = 4,
        .cycles_with_all_lanes_callback = 4, .callbacks_before_invalidate = 24,
        .active_cycle_seconds = 0.08, .invalidation_wait_seconds = 0.025,
        .main_thread_load_ms = 5.0, .lane_completion_skew_max_seconds = 0.001,
        .production_backend_unchanged = true
    };
    char output[4096] = {0};
    FILE *stream = fmemopen(output, sizeof(output), "w");
    TEST_CHECK(stream != NULL, true);
    if (stream) {
        TEST_CHECK(display_cadence_stress_write_json(stream, &metadata, &lane), true);
        TEST_CHECK(strstr(output, "yabai.display-cadence-stress/v1") != NULL, true);
        TEST_CHECK(strstr(output, "callbacks_after_invalidate\":0") != NULL, true);
        TEST_CHECK(strstr(output, "production_backend_unchanged\":true") != NULL, true);
        TEST_CHECK(strstr(output, "display-id") == NULL, true);
        TEST_CHECK(strstr(output, "NSScreenNumber") == NULL, true);
        TEST_CHECK(strstr(output, "Sensitive Display Name") == NULL, true);
        TEST_CHECK(fclose(stream), 0);
    }
    metadata.cycles_requested = DISPLAY_CADENCE_DIAGNOSTIC_MAX_STRESS_CYCLES + 1;
    stream = fmemopen(output, sizeof(output), "w");
    TEST_CHECK(stream != NULL, true);
    if (stream) {
        TEST_CHECK(display_cadence_stress_write_json(stream, &metadata, &lane), false);
        TEST_CHECK(fclose(stream), 0);
    }
});

TEST_FUNC(display_cadence_core_json_is_redacted_and_machine_readable,
{
    const struct display_cadence_sample samples[] = { { 1.0, 2.0 }, { 1.01, 2.02 } };
    const struct display_cadence_screen screen = {
        .nominal_refresh_available = true, .nominal_refresh_hz = 120.0,
        .current_mode_refresh_available = true, .current_mode_refresh_hz = 119.88,
        .backing_scale_available = true, .backing_scale = 2.0,
        .series = { samples, 2, 2 }
    };
    const struct display_cadence_metadata metadata = {
        .source_revision = "f699bc5f", .fixture_revision = "cadence-fixture-v1",
        .os_version = "27.0.1", .os_build = "26A434", .architecture = "arm64",
        .requested_duration_seconds = 1.0, .requested_max_samples = 100,
        .screen_count = 1, .links_created = 1, .callbacks_before_invalidate = 2,
        .callbacks_after_invalidate = 0, .invalidation_wait_seconds = 0.25,
        .invalidation_wait_bounded = true, .production_backend_unchanged = true
    };
    char output[4096] = {0};
    FILE *stream = fmemopen(output, sizeof(output), "w");
    TEST_CHECK(stream != NULL, true);
    if (stream) {
        TEST_CHECK(display_cadence_diagnostic_write_json(stream, &metadata, &screen), true);
        TEST_CHECK(strstr(output, "display-cadence-diagnostic") != NULL, true);
        TEST_CHECK(strstr(output, "strict-v1") != NULL, true);
        TEST_CHECK(strstr(output, "production_backend_unchanged\":true") != NULL, true);
        TEST_CHECK(strstr(output, "display-id") == NULL, true);
        TEST_CHECK(strstr(output, "NSScreenNumber") == NULL, true);
        TEST_CHECK(strstr(output, "absolute-origin") == NULL, true);
        TEST_CHECK(strstr(output, "Sensitive Display Name") == NULL, true);
        TEST_CHECK(fclose(stream), 0);
    }
});

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--benchmark-window-ax-frame") == 0) {
        return window_ax_frame_benchmark_run() ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (argc == 2 && strcmp(argv[1], "--benchmark-window-server-snapshot") == 0) {
        return window_server_snapshot_benchmark_run() ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (argc == 2 && strcmp(argv[1], "--benchmark-space-window-inventory") == 0) {
        return space_window_inventory_benchmark_run() ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (argc == 2 && strcmp(argv[1], "--benchmark-window-query-snapshot") == 0) {
        return window_query_snapshot_benchmark_run() ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (argc == 2 && strcmp(argv[1], "--benchmark-snapshot-reuse") == 0) {
        return snapshot_reuse_benchmark_run() ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (argc == 2 && strcmp(argv[1], "--benchmark-animation-clock") == 0) {
        return animation_clock_benchmark_run() ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (argc == 2 && strcmp(argv[1], "--benchmark-window-server-tag-corpus") == 0) {
        return window_server_tag_corpus_benchmark_run() ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (argc == 2 && strcmp(argv[1], "--benchmark-window-server-classifier") == 0) {
        bool classifier = window_server_classifier_benchmark_run();
        bool comparison = window_server_classifier_comparison_benchmark_run();
        return classifier && comparison ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (argc == 2 && strcmp(argv[1], "--benchmark-window-constraints") == 0) {
        return window_constraints_benchmark_run() ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (argc == 2 && strcmp(argv[1], "--benchmark-window-server-hit-test") == 0) {
        return window_server_hit_test_benchmark_run() ? EXIT_SUCCESS : EXIT_FAILURE;
    }

    struct test_runner_options options;
    const char *argument_error;
    enum test_runner_parse_result parsed = test_runner_parse(argc, argv, &options, &argument_error);
    if (parsed != TEST_RUNNER_PARSE_OK) {
        FILE *stream = parsed == TEST_RUNNER_PARSE_HELP ? stdout : stderr;
        if (argument_error) fprintf(stream, "%s\n", argument_error);
        fprintf(stream, "usage: %s [--list] [--filter SUBSTRING]\n"
                        "       %s --help | --benchmark-<name>\n", argv[0], argv[0]);
        return parsed == TEST_RUNNER_PARSE_HELP ? EXIT_SUCCESS : 2;
    }
    int total = 0;
    bool all_mocked_upstream = true;
    for (size_t i = 0; i < test_count; ++i) {
        if (!test_runner_matches(&options, tests[i].name)) continue;
        ++total;
        if (strncmp(tests[i].name, "mocked_upstream_", sizeof("mocked_upstream_") - 1) != 0) {
            all_mocked_upstream = false;
        }
    }
    if (!total) {
        fprintf(stderr, "no tests match filter '%s'\n", options.filter ? options.filter : "");
        return EXIT_FAILURE;
    }
    if (options.list) {
        for (size_t i = 0; i < test_count; ++i) {
            if (test_runner_matches(&options, tests[i].name)) puts(tests[i].name);
        }
        return EXIT_SUCCESS;
    }

    // Only suites composed entirely of fully mocked upstream fixtures skip the
    // private client initialization legacy tests need for their real getters.
    if (!all_mocked_upstream) (void) SLSMainConnectionID();
    // Legacy tests share this arena; selecting a subset must not depend on an
    // earlier test allocating it incidentally. Listing/help never allocate it.
    if (!test_temp_storage_ensure(KILOBYTES(64))) {
        fprintf(stderr, "failed to initialize shared test temporary storage\n");
        return EXIT_FAILURE;
    }
    if (pthread_mutex_init(&g_window_manager.window_animations_lock, NULL) != 0) {
        test_suite_teardown();
        fprintf(stderr, "failed to initialize animation test mutex\n");
        return EXIT_FAILURE;
    }
    g_test_window_animations_lock_initialized = true;

    int succeeded = 0;
    int failed = 0;
    printf("\e[1;34m -- Running %d tests\e[m\n\n", total);

    uint64_t cpu_freq  = read_cpu_freq();
    uint64_t begin_tsc = read_cpu_timer();

    for (size_t i = 0; i < test_count; ++i) {
        if (!test_runner_matches(&options, tests[i].name)) continue;
        uint64_t tsc = read_cpu_timer();
        bool result;
        @autoreleasepool {
            result = tests[i].func();
        }
        double ms_elapsed = 1000.0 * (double)(read_cpu_timer() - tsc) / (double)cpu_freq;

        printf("(%0.4fms) %s \e[1;33m%s\e[m\n", ms_elapsed, result ? "\e[1;32msuccess\e[m" : " \e[1;31mfailed\e[m", tests[i].name);
        if (result) ++succeeded; else ++failed;
    }

    test_suite_teardown();

    double ms_elapsed = 1000.0 * (double)(read_cpu_timer() - begin_tsc) / (double)cpu_freq;
    printf("\n\e[1;34m -- Completed (%0.4fms)\e[m\n", ms_elapsed);
    printf("\t%d \e[1;32msucceeded\e[m\n", succeeded);
    printf("\t%d \e[1;31mfailed\e[m\n", failed);
    printf("\t%d \e[1;33mtotal\e[m\n", total);

    return total == succeeded ? EXIT_SUCCESS : EXIT_FAILURE;
}
