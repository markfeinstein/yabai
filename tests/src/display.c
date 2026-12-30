@interface display_identity_test_public_screen : NSObject
@property(nonatomic) CGDirectDisplayID modernDisplayID;
@property(nonatomic, assign) NSString *localizedName;
@end

@implementation display_identity_test_public_screen
- (CGDirectDisplayID)CGDirectDisplayID { return self.modernDisplayID; }
@end

@interface display_identity_test_unresolved_screen : NSObject
@end

@implementation display_identity_test_unresolved_screen
@end

TEST_FUNC(display_identity_prefers_public_screen_display_id,
{
    display_identity_test_public_screen *screen = [display_identity_test_public_screen new];
    screen.modernDisplayID = 42;
    TEST_CHECK(workspace_screen_display_id((NSScreen *) screen), 42U);
    [screen release];
});

TEST_FUNC(display_identity_requires_public_screen_display_id,
{
    display_identity_test_unresolved_screen *screen = [display_identity_test_unresolved_screen new];
    TEST_CHECK(workspace_screen_display_id((NSScreen *) screen), kCGNullDirectDisplay);
    [screen release];
});

TEST_FUNC(display_identity_treats_null_and_nonmatching_ids_as_unresolved,
{
    display_identity_test_public_screen *screen = [display_identity_test_public_screen new];
    screen.modernDisplayID = kCGNullDirectDisplay;
    TEST_CHECK(workspace_screen_display_id((NSScreen *) screen), kCGNullDirectDisplay);
    TEST_CHECK(workspace_screen_matches_display((NSScreen *) screen, 0), false);
    TEST_CHECK(workspace_screen_matches_display((NSScreen *) screen, 42), false);

    screen.modernDisplayID = 41;
    TEST_CHECK(workspace_screen_matches_display((NSScreen *) screen, 42), false);
    [screen release];
});

static CFMutableDictionaryRef display_name_test_snapshot(uint32_t did, CFStringRef uuid, CFStringRef name)
{
    CFMutableDictionaryRef snapshot = CFDictionaryCreateMutable(NULL, 0, NULL, &kCFTypeDictionaryValueCallBacks);
    const void *values[] = { uuid, name ? name : CFSTR("") };
    CFArrayRef entry = CFArrayCreate(NULL, values, array_count(values), &kCFTypeArrayCallBacks);
    CFDictionarySetValue(snapshot, (void *)(uintptr_t) did, entry);
    CFRelease(entry);
    return snapshot;
}

static void display_name_test_add(CFMutableDictionaryRef snapshot, uint32_t did, CFStringRef uuid, CFStringRef name)
{
    CFMutableDictionaryRef entry = display_name_test_snapshot(did, uuid, name);
    const void *key = (void *)(uintptr_t) did;
    CFDictionarySetValue(snapshot, key, CFDictionaryGetValue(entry, key));
    CFRelease(entry);
}

TEST_FUNC(display_name_cache_rejects_reused_ids_and_stale_observations,
{
    TEST_OVERRIDE(display_names, NULL);
    TEST_SAVE(display_names_revision);
    TEST_SAVE(display_names_pending);
    uint64_t revision = display_names_revision;
    TEST_CHECK(display_names_replace(display_name_test_snapshot(42, CFSTR("DISPLAY-A"), CFSTR("Panel A")), revision), true);
    CFStringRef name = NULL;
    TEST_CHECK(display_copy_localized_name_if_current(42, CFSTR("display-a"), &name), true);
    TEST_CHECK(name && CFEqual(name, CFSTR("Panel A")), true);
    if (name) CFRelease(name);
    TEST_CHECK(display_copy_localized_name_if_current(42, CFSTR("DISPLAY-B"), &name), false);
    TEST_CHECK(name == NULL, true);
    if (name) CFRelease(name);
    TEST_CHECK(display_copy_localized_name_if_current(43, CFSTR("DISPLAY-A"), &name), false);
    TEST_CHECK(name == NULL, true);
    if (name) CFRelease(name);

    display_names_invalidate();
    TEST_CHECK(display_names_replace(display_name_test_snapshot(42, CFSTR("DISPLAY-A"), CFSTR("Panel A")), revision), false);
    TEST_CHECK(display_copy_localized_name_if_current(42, CFSTR("DISPLAY-A"), &name), false);
    TEST_CHECK(name == NULL, true);
    if (name) CFRelease(name);
    TEST_CHECK(display_names_replace(NULL, revision + 1), false);
    TEST_CHECK(display_copy_localized_name_if_current(42, CFSTR("DISPLAY-A"), &name), false);
    TEST_CHECK(name == NULL, true);
    if (name) CFRelease(name);
    TEST_CHECK(display_names_replace(display_name_test_snapshot(42, CFSTR("DISPLAY-B"), NULL), revision + 1), true);
    TEST_CHECK(display_copy_localized_name_if_current(42, CFSTR("DISPLAY-B"), &name), true);
    TEST_CHECK(name == NULL, true);
    if (name) CFRelease(name);
    if (display_names) CFRelease(display_names);
});

static bool display_label_test_id_reused;

static CFUUIDRef display_label_test_uuid(uint32_t did)
{
    if (did == 41 && display_label_test_id_reused) {
        return CFUUIDCreateFromString(NULL, CFSTR("00000000-0000-0000-0000-000000000044"));
    }
    return did == 41 || did == 43 ? CFUUIDCreateFromString(NULL, CFSTR("00000000-0000-0000-0000-000000000041")) : NULL;
}

TEST_FUNC(display_label_precedes_preference,
{
    TEST_OVERRIDE(test_space_platform.copy_display_uuid, display_label_test_uuid);
    TEST_OVERRIDE(display_label_test_id_reused, false);
    TEST_OVERRIDE(g_display_manager.labels, NULL);
    char *label = strdup("pref:desk");
    if (!display_manager_set_label_for_display(&g_display_manager, 41, label)) { free(label); return false; }
    char wire[] = "pref:desk\0";
    char *ptr = wire;
    TEST_CHECK(parse_display_selector(NULL, &ptr, 0, false).did, 41U);
    display_manager_remove_label_for_display(&g_display_manager, 41);
    buf_free(g_display_manager.labels);
});

TEST_FUNC(display_label_assignment_requires_uuid_and_replaces_same_physical_display,
{
    TEST_OVERRIDE(test_space_platform.copy_display_uuid, display_label_test_uuid);
    TEST_OVERRIDE(display_label_test_id_reused, false);
    TEST_SAVE(g_test_buffer_realloc_fail);
    struct display_manager dm = {0};
    char *first = strdup("first");
    g_test_buffer_realloc_fail = true;
    TEST_CHECK(display_manager_set_label_for_display(&dm, 41, first), false);
    TEST_CHECK(dm.labels == NULL, true);
    g_test_buffer_realloc_fail = false;
    bool bound = display_manager_set_label_for_display(&dm, 41, first);
    TEST_CHECK(bound, true);
    if (!bound) { free(first); return false; }

    char *unidentified = strdup("first");
    bound = display_manager_set_label_for_display(&dm, 42, unidentified);
    TEST_CHECK(bound, false);
    if (!bound) free(unidentified);
    struct display_label *label = display_manager_get_label_for_display(&dm, 41);
    TEST_CHECK(label && strcmp(label->label, "first") == 0, true);

    display_label_test_id_reused = true;
    TEST_CHECK(display_manager_get_display_for_label(&dm, "first"), NULL);
    TEST_CHECK(display_manager_remove_label_for_display(&dm, 41), false);
    TEST_CHECK(buf_len(dm.labels), 1);
    char *unrelated = strdup("reused-id");
    bound = display_manager_set_label_for_display(&dm, 41, unrelated);
    TEST_CHECK(bound, true);
    if (!bound) free(unrelated);
    TEST_CHECK(buf_len(dm.labels), 2);

    char *replacement = strdup("renumbered");
    bound = display_manager_set_label_for_display(&dm, 43, replacement);
    TEST_CHECK(bound, true);
    if (!bound) free(replacement);
    TEST_CHECK(buf_len(dm.labels), 2);
    label = display_manager_get_label_for_display(&dm, 41);
    TEST_CHECK(label && strcmp(label->label, "reused-id") == 0, true);
    label = display_manager_get_label_for_display(&dm, 43);
    TEST_CHECK(label && strcmp(label->label, "renumbered") == 0, true);
    TEST_CHECK(display_manager_remove_label_for_display(&dm, 41), true);
    TEST_CHECK(buf_len(dm.labels), 1);
    for (int i = 0; i < buf_len(dm.labels); ++i) free(dm.labels[i].label);
    buf_free(dm.labels);
});

struct display_visible_frame_fixture
{
    CGRect bounds;
    CGRect appkit_frame;
    CGRect appkit_visible_frame;
    uint32_t main_did;
    bool menu_hidden;
    int notch_height;
    CGRect menu;
    bool dock_hidden;
    uint32_t dock_did;
    int dock_orientation;
    CGRect dock;
};

static CGRect display_visible_frame_test_bounds(uint32_t did, void *context)
{
    (void) did;
    return ((struct display_visible_frame_fixture *) context)->bounds;
}

static CGRect display_visible_frame_test_visible_frame(uint32_t did, CGRect display_bounds, void *context)
{
    (void) did;
    struct display_visible_frame_fixture *fixture = context;
    return workspace_display_visible_frame_from_bounds(display_bounds, fixture->appkit_frame, fixture->appkit_visible_frame);
}

static uint32_t display_visible_frame_test_main(void *context) { return ((struct display_visible_frame_fixture *) context)->main_did; }
static bool display_visible_frame_test_menu_hidden(void *context) { return ((struct display_visible_frame_fixture *) context)->menu_hidden; }
static int display_visible_frame_test_notch(uint32_t did, void *context) { (void) did; return ((struct display_visible_frame_fixture *) context)->notch_height; }
static CGRect display_visible_frame_test_menu(uint32_t did, void *context) { (void) did; return ((struct display_visible_frame_fixture *) context)->menu; }
static bool display_visible_frame_test_dock_hidden(void *context) { return ((struct display_visible_frame_fixture *) context)->dock_hidden; }
static uint32_t display_visible_frame_test_dock_display(void *context) { return ((struct display_visible_frame_fixture *) context)->dock_did; }
static int display_visible_frame_test_dock_orientation(void *context) { return ((struct display_visible_frame_fixture *) context)->dock_orientation; }
static CGRect display_visible_frame_test_dock(void *context) { return ((struct display_visible_frame_fixture *) context)->dock; }

static void display_visible_frame_test_install(struct display_visible_frame_fixture *fixture)
{
    display_bounds_test_ops = (struct display_bounds_platform_ops) {
        .display_bounds = display_visible_frame_test_bounds,
        .visible_frame = display_visible_frame_test_visible_frame,
        .main_display_id = display_visible_frame_test_main,
        .menu_bar_hidden = display_visible_frame_test_menu_hidden,
        .notch_height = display_visible_frame_test_notch,
        .menu_bar_rect = display_visible_frame_test_menu,
        .dock_hidden = display_visible_frame_test_dock_hidden,
        .dock_display_id = display_visible_frame_test_dock_display,
        .dock_orientation = display_visible_frame_test_dock_orientation,
        .dock_rect = display_visible_frame_test_dock,
        .context = fixture
    };
}

static struct display_visible_frame_fixture display_visible_frame_test_fixture(void)
{
    return (struct display_visible_frame_fixture) {
        .bounds = CGRectMake(100, 200, 1000, 800),
        .appkit_frame = CGRectMake(0, 0, 1000, 800),
        .appkit_visible_frame = CGRectMake(80, 0, 920, 775),
        .main_did = 7,
        .menu = CGRectMake(100, 200, 1000, 25),
        .dock_did = 7,
        .dock_orientation = DOCK_ORIENTATION_LEFT,
        .dock = CGRectMake(100, 200, 80, 60)
    };
}

TEST_FUNC(display_visible_frame_property_selection_and_serialization_are_explicit,
{
    TEST_SAVE(g_display_manager);
    struct display_visible_frame_fixture fixture = display_visible_frame_test_fixture();
    fixture.bounds = CGRectMake(0, 0, 2056, 1329);
    fixture.appkit_frame = CGRectMake(0, 0, 2056, 1329);
    fixture.appkit_visible_frame = CGRectMake(0, 0, 2056, 1290);
    display_visible_frame_test_install(&fixture);
    g_display_manager.mode = EXTERNAL_BAR_ALL;
    g_display_manager.top_padding = 40;
    g_display_manager.bottom_padding = 10;

    CGRect secondary = workspace_display_visible_frame_from_bounds(CGRectMake(2056, -100, 1920, 1080),
                                                                    CGRectMake(-1920, 200, 1920, 1080),
                                                                    CGRectMake(-1920, 200, 1870, 1050));
    TEST_CHECK(CGRectEqualToRect(secondary, CGRectMake(2056, -70, 1870, 1050)), true);

    char properties_text[] = "frame,visible-frame";
    FILE *parse_response = tmpfile();
    TEST_CHECK(parse_response != NULL, true);
    if (parse_response) {
        struct properties properties = parse_properties(parse_response,
                                                        (struct token) { .text = properties_text, .length = (int) strlen(properties_text) },
                                                        display_property_val, display_property_str,
                                                        array_count(display_property_str));
        TEST_CHECK(properties.did_parse, true);
        TEST_CHECK(properties.did_error, false);
        TEST_CHECK(properties.flags, DISPLAY_PROPERTY_FRAME | DISPLAY_PROPERTY_VISIBLE_FRAME);
        fclose(parse_response);
    }

    char invalid_properties[][32] = { "frame,", ",frame", "frame,,visible-frame" };
    for (size_t i = 0; i < array_count(invalid_properties); ++i) {
        parse_response = tmpfile();
        TEST_CHECK(parse_response != NULL, true);
        if (!parse_response) continue;
        struct properties properties = parse_properties(parse_response,
                                                        (struct token) { .text = invalid_properties[i],
                                                                         .length = (int) strlen(invalid_properties[i]) },
                                                        display_property_val, display_property_str,
                                                        array_count(display_property_str));
        TEST_CHECK(properties.did_parse, true);
        TEST_CHECK(properties.did_error, true);
        fclose(parse_response);
    }

    char *output = NULL;
    size_t output_length = 0;
    FILE *stream = open_memstream(&output, &output_length);
    TEST_CHECK(stream != NULL, true);
    if (stream) {
        display_serialize(stream, 7, DISPLAY_PROPERTY_FRAME);
        fclose(stream);
        TEST_CHECK(strcmp(output,
                          "{\n\t\"frame\":{\n\t\t\"x\":0.0000,\n\t\t\"y\":0.0000,\n\t\t\"w\":2056.0000,\n\t\t\"h\":1329.0000\n\t}\n}"), 0);
        TEST_CHECK(strstr(output, "visible-frame") == NULL, true);
        free(output);
    }

    output = NULL;
    output_length = 0;
    stream = open_memstream(&output, &output_length);
    TEST_CHECK(stream != NULL, true);
    if (stream) {
        display_serialize(stream, 7, DISPLAY_PROPERTY_VISIBLE_FRAME);
        fclose(stream);
        TEST_CHECK(strcmp(output,
                          "{\n\t\"visible-frame\":{\n\t\t\"x\":0.0000,\n\t\t\"y\":39.0000,\n\t\t\"w\":2056.0000,\n\t\t\"h\":1290.0000\n\t}\n}"), 0);
        TEST_CHECK(strstr(output, "\t\"frame\":") == NULL, true);
        free(output);
    }

    display_bounds_test_ops = (struct display_bounds_platform_ops) {0};
});

TEST_FUNC(display_internal_constrained_bounds_retain_menu_bar_placement_adjustment,
{
    TEST_SAVE(g_display_manager);
    struct display_visible_frame_fixture fixture = display_visible_frame_test_fixture();
    fixture.bounds = CGRectMake(0, 0, 2056, 1329);
    fixture.menu = CGRectMake(0, 0, 2056, 40);
    fixture.dock_hidden = true;
    display_visible_frame_test_install(&fixture);
    g_display_manager.mode = EXTERNAL_BAR_ALL;
    g_display_manager.top_padding = 30;
    g_display_manager.bottom_padding = 10;

    CGRect frame = display_bounds_constrained(7, true);
    TEST_CHECK(CGRectEqualToRect(frame, CGRectMake(0, 40, 2056, 1289)), true);

    display_bounds_test_ops = (struct display_bounds_platform_ops) {0};
});

TEST_FUNC(display_internal_constrained_bounds_cover_system_ui_and_external_bar,
{
    TEST_SAVE(g_display_manager);
    struct display_visible_frame_fixture fixture = display_visible_frame_test_fixture();
    display_visible_frame_test_install(&fixture);
    g_display_manager.mode = EXTERNAL_BAR_ALL;
    g_display_manager.top_padding = 40;
    g_display_manager.bottom_padding = 10;

    CGRect frame = display_bounds_constrained(7, true);
    TEST_CHECK(CGRectEqualToRect(frame, CGRectMake(180, 225, 920, 775)), true);

    fixture.dock_orientation = DOCK_ORIENTATION_RIGHT;
    frame = display_bounds_constrained(7, true);
    TEST_CHECK(CGRectEqualToRect(frame, CGRectMake(100, 225, 920, 775)), true);

    fixture.dock_orientation = DOCK_ORIENTATION_BOTTOM;
    frame = display_bounds_constrained(7, true);
    TEST_CHECK(CGRectEqualToRect(frame, CGRectMake(100, 225, 1000, 715)), true);

    fixture.dock_hidden = true;
    frame = display_bounds_constrained(7, true);
    TEST_CHECK(CGRectEqualToRect(frame, CGRectMake(100, 225, 1000, 775)), true);

    fixture.menu_hidden = true;
    fixture.notch_height = 30;
    frame = display_bounds_constrained(7, true);
    TEST_CHECK(CGRectEqualToRect(frame, CGRectMake(100, 230, 1000, 770)), true);

    fixture.dock_hidden = false;
    fixture.dock_did = 8;
    frame = display_bounds_constrained(7, true);
    TEST_CHECK(CGRectEqualToRect(frame, CGRectMake(100, 230, 1000, 770)), true);

    fixture.menu_hidden = false;
    fixture.dock_hidden = true;
    fixture.dock_did = 7;
    CGRect visible_frame = display_bounds_constrained(7, true);
    CGRect external_bar_frame = display_bounds_constrained(7, false);
    TEST_CHECK(CGRectEqualToRect(visible_frame, CGRectMake(100, 225, 1000, 775)), true);
    TEST_CHECK(CGRectEqualToRect(external_bar_frame, CGRectMake(100, 265, 1000, 725)), true);

    display_bounds_test_ops = (struct display_bounds_platform_ops) {0};
});
