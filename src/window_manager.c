extern uint8_t *g_event_bytes;
extern struct event_loop g_event_loop;
extern void *g_workspace_context;
extern struct process_manager g_process_manager;
extern struct mouse_state g_mouse_state;

#ifdef TESTS
static struct window *window_manager_test_rule_window;
#endif

static AXError window_manager_set_attribute_value(AXUIElementRef element, CFStringRef attribute, CFTypeRef value);

static TABLE_HASH_FUNC(hash_wm)
{
    return *(uint32_t *) key;
}

static TABLE_COMPARE_FUNC(compare_wm)
{
    return *(uint32_t *) key_a == *(uint32_t *) key_b;
}

static bool window_manager_eligible_with_rule(struct window *window, bool managed)
{
    return window->is_root && (managed || window_is_real(window));
}

bool window_manager_is_window_eligible(struct window *window)
{
    return window_manager_eligible_with_rule(window, window_check_rule_flag(window, WINDOW_RULE_MANAGED));
}

void window_manager_query_window_rules(FILE *rsp)
{
    TIME_FUNCTION;

    fprintf(rsp, "[");
    for (int i = 0; i < buf_len(g_window_manager.rules); ++i) {
        struct rule *rule = &g_window_manager.rules[i];
        rule_serialize(rsp, rule, i);
        if (i < buf_len(g_window_manager.rules) - 1) fprintf(rsp, ",");
    }
    fprintf(rsp, "]\n");
}

#ifdef TESTS
static uint32_t *(*window_manager_query_window_list)(uint64_t *, int, int, int *, bool, bool *,
                                                      struct window_server_snapshot **) =
    space_window_list_for_connection_with_snapshot;
static void (*window_manager_query_snapshot_destroy)(struct window_server_snapshot *) =
    window_server_snapshot_destroy;
static CFArrayRef (*window_manager_query_managed_display_spaces)(int) = SLSCopyManagedDisplaySpaces;
static CFArrayRef (*window_manager_query_ordered_display_uuids)(void) = display_manager_copy_ordered_display_uuids;
static uint64_t *(*window_manager_query_display_space_list)(uint32_t, CFArrayRef, int *) =
    display_space_list_with_topology;
#else
#define window_manager_query_window_list space_window_list_for_connection_with_snapshot
#define window_manager_query_snapshot_destroy window_server_snapshot_destroy
#define window_manager_query_managed_display_spaces SLSCopyManagedDisplaySpaces
#define window_manager_query_ordered_display_uuids display_manager_copy_ordered_display_uuids
#define window_manager_query_display_space_list display_space_list_with_topology
#endif

static bool window_manager_query_serializes_space(uint64_t flags)
{
    return !flags || (flags & WINDOW_PROPERTY_SPACE);
}

static bool window_manager_query_serializes_display(uint64_t flags)
{
    return !flags || (flags & WINDOW_PROPERTY_DISPLAY);
}

static bool window_manager_query_needs_topology(uint64_t flags)
{
    return window_manager_query_serializes_space(flags) || window_manager_query_serializes_display(flags) ||
           (flags & WINDOW_PROPERTY_IS_VISIBLE);
}

static bool window_manager_query_windows_for_spaces_with_topology(FILE *rsp,
                                                                  uint64_t *space_list,
                                                                  int space_count,
                                                                  uint64_t flags,
                                                                  CFArrayRef topology,
                                                                  bool has_topology_snapshot,
                                                                  CFArrayRef ordered_display_uuids,
                                                                  bool has_ordered_display_uuids_snapshot)
{
    int window_count = 0;
    bool inventory_succeeded = false;
    struct window_server_snapshot *window_server_snapshot = NULL;
    uint32_t *window_list = window_manager_query_window_list(space_list, space_count, 0, &window_count,
                                                             true, &inventory_succeeded,
                                                             &window_server_snapshot);
    if (!inventory_succeeded) {
        if (window_server_snapshot) window_manager_query_snapshot_destroy(window_server_snapshot);
        return false;
    }

    bool owns_topology = false;
    if (!has_topology_snapshot && window_manager_query_needs_topology(flags)) {
        topology = window_manager_query_managed_display_spaces(g_connection);
        has_topology_snapshot = true;
        owns_topology = topology != NULL;
    }

    bool owns_ordered_display_uuids = false;
    if (!has_ordered_display_uuids_snapshot && window_manager_query_serializes_display(flags)) {
        ordered_display_uuids = window_manager_query_ordered_display_uuids();
        has_ordered_display_uuids_snapshot = true;
        owns_ordered_display_uuids = ordered_display_uuids != NULL;
    }

    struct window_serialization_context context = {
        .managed_display_spaces = topology,
        .ordered_display_uuids = ordered_display_uuids,
        .window_server_record = NULL,
        .has_managed_display_spaces_snapshot = has_topology_snapshot,
        .has_ordered_display_uuids_snapshot = has_ordered_display_uuids_snapshot
    };

    fprintf(rsp, "[");
    for (int i = 0; i < window_count; ++i) {
        context.window_server_record = window_server_snapshot_find(window_server_snapshot, window_list[i]);
        struct window *window = window_manager_find_window(&g_window_manager, window_list[i]);
        if (window) {
            window_serialize_with_context(rsp, window, flags, &context);
        } else {
            window_nonax_serialize_with_context(rsp, window_list[i], flags, &context);
        }
        if (i < window_count - 1) fprintf(rsp, ",");
    }
    fprintf(rsp, "]\n");
    if (window_server_snapshot) window_manager_query_snapshot_destroy(window_server_snapshot);
    if (owns_ordered_display_uuids) CFRelease(ordered_display_uuids);
    if (owns_topology) CFRelease(topology);
    return true;
}

bool window_manager_query_windows_for_spaces(FILE *rsp, uint64_t *space_list, int space_count, uint64_t flags)
{
    TIME_FUNCTION;
    return window_manager_query_windows_for_spaces_with_topology(rsp, space_list, space_count,
                                                                  flags, NULL, false, NULL, false);
}

bool window_manager_query_windows_for_display(FILE *rsp, uint32_t did, uint64_t flags)
{
    TIME_FUNCTION;

    CFArrayRef topology = window_manager_query_managed_display_spaces(g_connection);
    if (!topology) return false;

    int space_count = 0;
    uint64_t *space_list = window_manager_query_display_space_list(did, topology, &space_count);
    bool result = space_list && window_manager_query_windows_for_spaces_with_topology(
                                      rsp, space_list, space_count, flags,
                                      topology, true, NULL, false);
    CFRelease(topology);
    return result;
}

bool window_manager_query_windows_for_displays(FILE *rsp, uint64_t flags)
{
    TIME_FUNCTION;

    int display_count = 0;
    uint32_t *display_list = display_manager_active_display_list(&display_count);
    if (!display_list) return false;

    CFArrayRef topology = window_manager_query_managed_display_spaces(g_connection);
    if (!topology) return false;

    int space_count = 0;
    uint64_t *space_list = NULL;

    for (int i = 0; i < display_count; ++i) {
        int count;
        uint64_t *list = window_manager_query_display_space_list(display_list[i], topology, &count);
        if (!list) {
            CFRelease(topology);
            return false;
        }

        //
        // NOTE(asmvik): display_space_list_with_topology(..) uses a linear allocator,
        // and so we only need to track the beginning of the first list along
        // with the total number of spaces that have been allocated.
        //

        if (!space_list) space_list = list;
        space_count += count;
    }

    bool result = window_manager_query_windows_for_spaces_with_topology(
        rsp, space_list, space_count, flags, topology, true, NULL, false);
    CFRelease(topology);
    return result;
}

// The matcher normally stops at the first mismatch. Diagnostics collect
// every failing predicate, using exactly the same exclusion semantics.
static uint16_t window_manager_rule_mismatches(struct rule *rule, struct window *window,
                                                char *title, char *role, char *subrole,
                                                char *identifier, bool collect_all)
{
    uint16_t failed = 0;
    int reject = rule_check_flag(rule, RULE_APP_EXCLUDE) ? REGEX_MATCH_YES : REGEX_MATCH_NO;
    if (regex_match(rule_check_flag(rule, RULE_APP_VALID), &rule->app_regex, window->application->name) == reject) {
        if (!collect_all) return RULE_APP_VALID;
        failed |= RULE_APP_VALID;
    }
    reject = rule_check_flag(rule, RULE_TITLE_EXCLUDE) ? REGEX_MATCH_YES : REGEX_MATCH_NO;
    if (regex_match(rule_check_flag(rule, RULE_TITLE_VALID), &rule->title_regex, title) == reject) {
        if (!collect_all) return RULE_TITLE_VALID;
        failed |= RULE_TITLE_VALID;
    }
    reject = rule_check_flag(rule, RULE_ROLE_EXCLUDE) ? REGEX_MATCH_YES : REGEX_MATCH_NO;
    if (regex_match(rule_check_flag(rule, RULE_ROLE_VALID), &rule->role_regex, role) == reject) {
        if (!collect_all) return RULE_ROLE_VALID;
        failed |= RULE_ROLE_VALID;
    }
    reject = rule_check_flag(rule, RULE_SUBROLE_EXCLUDE) ? REGEX_MATCH_YES : REGEX_MATCH_NO;
    if (regex_match(rule_check_flag(rule, RULE_SUBROLE_VALID), &rule->subrole_regex, subrole) == reject) {
        if (!collect_all) return RULE_SUBROLE_VALID;
        failed |= RULE_SUBROLE_VALID;
    }
    if (rule_check_flag(rule, RULE_IDENTIFIER_VALID)) {
        reject = rule_check_flag(rule, RULE_IDENTIFIER_EXCLUDE) ? REGEX_MATCH_YES : REGEX_MATCH_NO;
        if (regex_match(true, &rule->identifier_regex, identifier ? identifier : window_identifier_ts(window)) == reject)
            failed |= RULE_IDENTIFIER_VALID;
    }
    return failed;
}

bool window_manager_rule_matches_window(struct rule *rule, struct window *window, char *window_title, char *window_role, char *window_subrole)
{
    return window_manager_rule_mismatches(rule, window, window_title, window_role, window_subrole, NULL, false) == 0;
}

static const char *window_manager_rule_role_mismatch(struct rule *rule, char *role, char *subrole)
{
    if (!rule_check_flag(rule, RULE_ROLE_VALID) && !string_equals(role, "AXWindow")) return "implicit-role";
    if (!rule_check_flag(rule, RULE_SUBROLE_VALID) && !string_equals(subrole, "AXStandardWindow")) return "implicit-subrole";
    return NULL;
}

void window_manager_apply_manage_rule_effects_to_window(struct space_manager *sm, struct window_manager *wm, struct window *window, struct rule_effects *effects)
{
    if (effects->manage != RULE_PROP_UD)
        placement_record(window, effects->manage == RULE_PROP_ON ? "manage_on" : "manage_off", 0, 0);
    if (effects->manage == RULE_PROP_ON) {
        window_clear_flag(window, WINDOW_FLOAT_MANAGE_DEFAULT);
        window_clear_flag(window, WINDOW_MANAGED_EXPLICIT);
        window_set_rule_flag(window, WINDOW_RULE_MANAGED);
#ifdef TESTS
        if (window == window_manager_test_rule_window) return;
#endif
        window_manager_make_window_floating(sm, wm, window, false, true);
    } else if (effects->manage == RULE_PROP_OFF) {
        window_clear_flag(window, WINDOW_FLOAT_MANAGE_DEFAULT);
        window_clear_flag(window, WINDOW_MANAGED_EXPLICIT);
        window_clear_rule_flag(window, WINDOW_RULE_MANAGED);
        window_manager_make_window_floating(sm, wm, window, true, true);
    }
}

#ifdef TESTS
static char *(*window_manager_rule_scratchpad_copy)(char *) = string_copy;
static bool (*window_manager_rule_window_is_fullscreen)(struct window *) = window_is_fullscreen;
static uint64_t (*window_manager_rule_window_space)(uint32_t) = window_space;
static bool (*window_manager_rule_space_is_fullscreen)(uint64_t) = space_is_fullscreen;
static bool (*window_manager_rule_send_window_to_space)(struct space_manager *, struct window_manager *, struct window *, uint64_t, bool) = window_manager_send_window_to_space;
static enum space_op_error (*window_manager_rule_focus_space)(uint64_t) = space_manager_focus_space;
#else
#define window_manager_rule_scratchpad_copy string_copy
#define window_manager_rule_window_is_fullscreen window_is_fullscreen
#define window_manager_rule_window_space window_space
#define window_manager_rule_space_is_fullscreen space_is_fullscreen
#define window_manager_rule_send_window_to_space window_manager_send_window_to_space
#define window_manager_rule_focus_space space_manager_focus_space
#endif

static uint64_t window_manager_apply_rule_effects_to_window_with_context(struct space_manager *sm, struct window_manager *wm, struct window *window, struct rule_effects *effects, bool suppress_rule_follow)
{
    char *scratchpad = NULL;
    if (effects->scratchpad) {
        scratchpad = window_manager_rule_scratchpad_copy(effects->scratchpad);
        if (!scratchpad) return 0;
    }

    uint64_t applied_rule_sid = 0;
    if (effects->sid || effects->did) {
        struct placement_entry *target = placement_record(window, "rule_target", effects->sid, 0);
        if (target) target->did = effects->did;
        if (!window_manager_rule_window_is_fullscreen(window) &&
            !window_manager_rule_space_is_fullscreen(window_manager_rule_window_space(window->id))) {
            uint64_t sid = effects->sid ? effects->sid : display_space_id(effects->did);
            if (!effects->space_by_last || rule_last_desktop_target_is_live(sid)) {
                bool moved = window_manager_rule_send_window_to_space(sm, wm, window, sid, true);
                if (moved) applied_rule_sid = sid;
                placement_record(window, moved ? "move_accepted" : "move_failed", sid, 0);
                bool follow = (!suppress_rule_follow && rule_effects_check_flag(effects, RULE_FOLLOW_SPACE)) ||
                              effects->fullscreen == RULE_PROP_ON;
                if (follow && (!effects->space_by_last || (moved && rule_last_desktop_target_is_live(sid)))) {
                    window_manager_rule_focus_space(sid);
                }
            } else placement_record(window, "stale_target", sid, 0);
        } else placement_record(window, "fullscreen_skip", effects->sid, 0);
    }

    if (effects->sticky == RULE_PROP_ON) {
        window_manager_make_window_sticky(sm, wm, window, true);
    } else if (effects->sticky == RULE_PROP_OFF) {
        window_manager_make_window_sticky(sm, wm, window, false);
    }

    if (effects->mff == RULE_PROP_ON) {
        window_set_rule_flag(window, WINDOW_RULE_MFF);
        window_set_rule_flag(window, WINDOW_RULE_MFF_VALUE);
    } else if (effects->mff == RULE_PROP_OFF) {
        window_set_rule_flag(window, WINDOW_RULE_MFF);
        window_clear_rule_flag(window, WINDOW_RULE_MFF_VALUE);
    }

    if (rule_effects_check_flag(effects, RULE_LAYER)) {
        window_manager_set_window_layer(window, effects->layer);
    }

    if (rule_effects_check_flag(effects, RULE_OPACITY) && in_range_ii(effects->opacity, 0.0f, 1.0f)) {
        window->opacity = effects->opacity;
        window_manager_set_opacity(wm, window, effects->opacity);
    }

    if (effects->fullscreen == RULE_PROP_ON) {
        AXUIElementSetAttributeValue(window->ref, kAXFullscreenAttribute, kCFBooleanTrue);
        window_set_rule_flag(window, WINDOW_RULE_FULLSCREEN);
    }

    if (scratchpad && !window_manager_set_scratchpad_for_window(wm, window, scratchpad)) {
        free(scratchpad);
    }

    if (effects->grid[0] != 0 && effects->grid[1] != 0) {
        window_manager_apply_grid(sm, wm, window, effects->grid[0], effects->grid[1], effects->grid[2], effects->grid[3], effects->grid[4], effects->grid[5]);
    }

    return applied_rule_sid;
}

void window_manager_apply_rule_effects_to_window(struct space_manager *sm, struct window_manager *wm, struct window *window, struct rule_effects *effects)
{
    window_manager_apply_rule_effects_to_window_with_context(sm, wm, window, effects, false);
}

static bool window_manager_rule_is_available(struct rule *rule, struct application *application,
                                             bool one_shot_rules, pid_t one_shot_owner_pid,
                                             uint32_t window_id)
{
    if (!rule_check_flag(rule, RULE_ONE_SHOT)) return true;
    if (rule_one_shot_reassignment_is_pending()) return false;
    if (!one_shot_rules || rule->one_shot_owner_pid != one_shot_owner_pid ||
        (rule->one_shot_window_id && rule->one_shot_window_id != window_id)) return false;
    if (!rule->one_shot_owner_pid) return one_shot_owner_pid == 0;
    return application && rule->one_shot_owner_pid == application->pid &&
           rule->one_shot_owner_psn_high == (uint32_t) application->psn.highLongOfPSN &&
           rule->one_shot_owner_psn_low == (uint32_t) application->psn.lowLongOfPSN;
}

void window_manager_apply_manage_rules_to_window(struct space_manager *sm, struct window_manager *wm, struct window *window, char *window_title, char *window_role, char *window_subrole, bool one_shot_rules, pid_t one_shot_owner_pid)
{
    bool match = false;
    struct rule_effects effects = {0};

    for (int i = 0; i < buf_len(wm->rules); ++i) {
        if (window_manager_rule_is_available(&wm->rules[i], window->application,
                                             one_shot_rules, one_shot_owner_pid, window->id)) {
            if (window_manager_rule_matches_window(&wm->rules[i], window, window_title, window_role, window_subrole)) {
                if (wm->rules[i].effects.manage == RULE_PROP_ON &&
                    window_manager_rule_role_mismatch(&wm->rules[i], window_role, window_subrole)) continue;

                enum rule_fold_result fold = rule_combine_rule_effects(&wm->rules[i], &effects, NULL);
                if (fold == RULE_FOLD_RESOURCE) continue;
                match = true;
                placement_rule(window, "manage_match", &wm->rules[i], i);
                rule_report_fold_warning(&wm->rules[i], fold);

                if (rule_check_flag(&wm->rules[i], RULE_ONE_SHOT)) {
                    rule_set_flag(&wm->rules[i], RULE_ONE_SHOT_REMOVE);
                    wm->rules[i].one_shot_window_id = window->id;
                }
            }
        }
    }

    if (match) window_manager_apply_manage_rule_effects_to_window(sm, wm, window, &effects);
    free(effects.scratchpad);
}

static uint64_t window_manager_apply_rules_to_window_with_context(struct space_manager *sm, struct window_manager *wm, struct window *window, char *window_title, char *window_role, char *window_subrole, bool one_shot_rules, pid_t one_shot_owner_pid, bool suppress_rule_follow)
{
    bool match = false;
    struct rule_effects effects = {0};

    for (int i = 0; i < buf_len(wm->rules); ++i) {
        if (window_manager_rule_is_available(&wm->rules[i], window->application,
                                             one_shot_rules, one_shot_owner_pid, window->id)) {
            if (window_manager_rule_matches_window(&wm->rules[i], window, window_title, window_role, window_subrole)) {
                if (!window_check_rule_flag(window, WINDOW_RULE_MANAGED) &&
                    window_manager_rule_role_mismatch(&wm->rules[i], window_role, window_subrole)) continue;

                enum rule_fold_result fold = rule_combine_rule_effects(&wm->rules[i], &effects, NULL);
                if (fold == RULE_FOLD_RESOURCE) continue;
                match = true;
                placement_rule(window, "effects_match", &wm->rules[i], i);
                rule_report_fold_warning(&wm->rules[i], fold);

                if (rule_check_flag(&wm->rules[i], RULE_ONE_SHOT)) {
                    rule_set_flag(&wm->rules[i], RULE_ONE_SHOT_REMOVE);
                    wm->rules[i].one_shot_window_id = window->id;
                }
            }
        }
    }

    uint64_t applied_rule_sid = match ? window_manager_apply_rule_effects_to_window_with_context(sm, wm, window, &effects, suppress_rule_follow) : 0;
    free(effects.scratchpad);
    return applied_rule_sid;
}

void window_manager_apply_rules_to_window(struct space_manager *sm, struct window_manager *wm, struct window *window, char *window_title, char *window_role, char *window_subrole, bool one_shot_rules, pid_t one_shot_owner_pid)
{
    window_manager_apply_rules_to_window_with_context(sm, wm, window, window_title, window_role, window_subrole,
                                                      one_shot_rules, one_shot_owner_pid, false);
}

#ifdef TESTS
static void (*window_manager_test_effective_ffm_load_observer)(enum ffm_mode);
#endif

enum ffm_mode window_manager_effective_ffm_mode(const struct window_manager *wm)
{
    enum ffm_mode mode = focus_follows_mouse_effective_mode(wm ? &wm->ffm_state : NULL);
#ifdef TESTS
    if (window_manager_test_effective_ffm_load_observer) window_manager_test_effective_ffm_load_observer(mode);
#endif
    return mode;
}

void window_manager_recompute_effective_ffm_mode(struct window_manager *wm)
{
    focus_follows_mouse_recompute(wm ? &wm->ffm_state : NULL);
}

bool window_manager_set_focus_follows_mouse(struct window_manager *wm, enum ffm_mode mode)
{
    return focus_follows_mouse_set_mode(wm ? &wm->ffm_state : NULL, mode);
}

void window_manager_ffm_menu_opened(struct window_manager *wm)
{
    focus_follows_mouse_anonymous_menu_opened(wm ? &wm->ffm_state : NULL);
}

void window_manager_ffm_menu_closed(struct window_manager *wm)
{
    focus_follows_mouse_anonymous_menu_closed(wm ? &wm->ffm_state : NULL);
}

void window_manager_ffm_application_menu_opened(struct window_manager *wm, struct application *application)
{
    focus_follows_mouse_application_menu_opened(wm ? &wm->ffm_state : NULL,
                                                 application ? &application->ffm_menu_suspend_count : NULL);
}

void window_manager_ffm_application_menu_closed(struct window_manager *wm, struct application *application)
{
    focus_follows_mouse_application_menu_closed(wm ? &wm->ffm_state : NULL,
                                                 application ? &application->ffm_menu_suspend_count : NULL);
}

void window_manager_ffm_application_terminated(struct window_manager *wm, struct application *application)
{
    focus_follows_mouse_application_terminated(wm ? &wm->ffm_state : NULL,
                                                application ? &application->ffm_menu_suspend_count : NULL);
}

void window_manager_set_window_opacity_enabled(struct window_manager *wm, bool enabled)
{
    wm->enable_window_opacity = enabled;
    table_for (struct window *window, wm->window, {
        if (window_manager_is_window_eligible(window)) {
            window_manager_set_opacity(wm, window, enabled ? window->opacity : 1.0f);
        }
    })
}

void window_manager_center_mouse(struct window_manager *wm, struct window *window)
{
    if (window_check_rule_flag(window, WINDOW_RULE_MFF)) {
        if (!window_check_rule_flag(window, WINDOW_RULE_MFF_VALUE)) {
            return;
        }
    } else {
        if (!wm->enable_mff) {
            return;
        }
    }

    CGPoint cursor;
    SLSGetCurrentCursorLocation(g_connection, &cursor);
    if (CGRectContainsPoint(window->frame, cursor)) return;

    uint32_t did = window_display_id(window->id);
    if (!did) return;

    CGPoint center = {
        window->frame.origin.x + window->frame.size.width / 2,
        window->frame.origin.y + window->frame.size.height / 2
    };

    CGRect bounds = CGDisplayBounds(did);
    if (!CGRectContainsPoint(bounds, center)) return;

    CGWarpMouseCursorPosition(center);
}

static void window_manager_apply_manage_default_to_new_window(struct window_manager *wm, struct window *window)
{
    if (!wm->disable_management || window_check_flag(window, WINDOW_FLOAT)) return;
    window_set_flag(window, WINDOW_FLOAT);
    window_set_flag(window, WINDOW_FLOAT_MANAGE_DEFAULT);
}

bool window_manager_should_manage_window(struct window *window)
{
    if (!window->is_root)                              return false;
    if (window_check_flag(window, WINDOW_FLOAT))       return false;
    if (window_is_sticky(window->id))                  return false;
    if (window_check_flag(window, WINDOW_MINIMIZE))    return false;
    if (window_check_flag(window, WINDOW_ORDERED_OUT)) return false;
    if (window->application->is_hidden)                return false;

    // Invisible helper windows can otherwise reserve an empty BSP slot. Keep
    // explicit manage=on rules authoritative for applications that intentionally
    // publish their usable frame later.
    if ((window->frame.size.width <= 0.0f || window->frame.size.height <= 0.0f) &&
        !window_check_rule_flag(window, WINDOW_RULE_MANAGED)) return false;

    bool rule_managed = window_check_rule_flag(window, WINDOW_RULE_MANAGED);
    if (g_window_manager.disable_management && !rule_managed &&
        !window_check_flag(window, WINDOW_MANAGED_EXPLICIT)) return false;

    return (window_is_standard(window) && window_level_is_standard(window) && window_can_move(window)) || rule_managed;
}

struct view *window_manager_find_managed_window(struct window_manager *wm, struct window *window)
{
    return table_find(&wm->managed_window, &window->id);
}

void window_manager_remove_managed_window(struct window_manager *wm, uint32_t wid)
{
    struct view *owner = table_find(&wm->managed_window, &wid);
    if (owner && wm == &g_window_manager) {
        layout_history_clear_space(owner->sid);
        struct window *window = window_manager_find_window(wm, wid);
        placement_record(window, "untiled", owner->sid, owner->layout);
        event_loop_cancel_managed_window_correction(window);
    }
    table_remove(&wm->managed_window, &wid);
    if (owner && wm == &g_window_manager && declarative_installed_has_scaffold()) {
        declarative_configuration_request_reconcile();
    }
}

bool window_manager_add_managed_window(struct window_manager *wm, struct window *window, struct view *view)
{
    if (!window || !view || view->layout == VIEW_FLOAT) return false;
    if (!view_find_window_node(view, window->id)) return false;

    struct view *old_view = table_find(&wm->managed_window, &window->id);
    if (!old_view || !table_replace(&wm->managed_window, &window->id, view)) return false;
    placement_record(window, "reassigned", view->sid, view->layout);
    window_manager_purify_window(wm, window);
    if (old_view != view && wm == &g_window_manager) {
        layout_history_clear_space(old_view->sid);
        layout_history_clear_space(view->sid);
        if (declarative_installed_has_scaffold()) declarative_configuration_request_reconcile();
    }
    return true;
}

static bool window_manager_transfer_managed_window_internal(struct window_manager *wm, struct window *window,
                                                             struct view *src_view, struct view *dst_view,
                                                             uint32_t insertion_point, bool reconcile)
{
    if (!wm || !window || !src_view || !dst_view || src_view == dst_view) return false;
    if (src_view->layout == VIEW_FLOAT || dst_view->layout == VIEW_FLOAT) return false;
    if (window_manager_find_managed_window(wm, window) != src_view) return false;
    if (!view_find_window_node(src_view, window->id) || view_find_window_node(dst_view, window->id)) return false;

    /* Reserve every destination resource before changing the source tree. */
    struct view_insertion_plan plan;
    bool prepared = reconcile
                  ? view_prepare_automatic_window_node_insertion(dst_view, window, insertion_point, &g_space_manager, &plan)
                  : view_prepare_window_node_insertion(dst_view, window, insertion_point, &plan);
    if (!prepared) return false;

    view_remove_window_node(src_view, window);
    struct window_node *dst_node = reconcile
                                 ? view_commit_automatic_window_node_insertion(dst_view, window, &plan)
                                 : view_commit_window_node_insertion(dst_view, window, insertion_point, &plan);
    view_abort_window_node_insertion(&plan);
    if (!dst_node) {
        /* Preparation and the checks above make this an invariant, not a recoverable allocation path. */
        abort();
    }

    if (!window_manager_add_managed_window(wm, window, dst_view)) {
        abort();
    }
    window_manager_adjust_layer(window, LAYER_BELOW);

    if (!reconcile) {
        if (view_layout_has_window_areas(src_view->layout)) view_update(src_view);
        if (view_space_is_visible(src_view->sid)) view_flush(src_view);
        else view_set_flag(src_view, VIEW_IS_DIRTY);
        space_manager_flush_tiled_window(dst_view, window);
    }
    return true;
}

bool window_manager_transfer_managed_window(struct window_manager *wm, struct window *window,
                                            struct view *src_view, struct view *dst_view,
                                            uint32_t insertion_point)
{
    return window_manager_transfer_managed_window_internal(wm, window, src_view, dst_view,
                                                           insertion_point, false);
}

static bool window_manager_read_fullscreen_for_slot(struct window *window, bool *fullscreen)
{
    if (!window->ref) return false;
    struct window_ax_snapshot snapshot = {0};
    (void) window_ax_snapshot_read(window->ref, WINDOW_AX_FULLSCREEN, &snapshot);
    bool valid = snapshot.valid & WINDOW_AX_FULLSCREEN;
    *fullscreen = snapshot.fullscreen;
    window_ax_snapshot_destroy(&snapshot);
    return valid;
}

enum fullscreen_slot_transition
{
    FULLSCREEN_SLOT_TRANSITION_UNKNOWN,
    FULLSCREEN_SLOT_TRANSITION_NATIVE,
    FULLSCREEN_SLOT_TRANSITION_EXITED,
};

static enum fullscreen_slot_transition window_manager_fullscreen_slot_transition(struct window *window)
{
    if (!window->fullscreen_slot) return FULLSCREEN_SLOT_TRANSITION_UNKNOWN;
    if (window->fullscreen_slot_exit_confirmed) return FULLSCREEN_SLOT_TRANSITION_EXITED;
    bool fullscreen;
    if (window_manager_read_fullscreen_for_slot(window, &fullscreen)) {
        window->fullscreen_slot_exit_confirmed = !fullscreen;
        return fullscreen ? FULLSCREEN_SLOT_TRANSITION_NATIVE : FULLSCREEN_SLOT_TRANSITION_EXITED;
    }
    return window_check_flag(window, WINDOW_FULLSCREEN) ? FULLSCREEN_SLOT_TRANSITION_NATIVE : FULLSCREEN_SLOT_TRANSITION_UNKNOWN;
}

bool window_manager_window_has_ax_identity(struct window_manager *wm, struct window *window)
{
    return window->ref && window_manager_find_window(wm, window->id) == window &&
           __atomic_load_n(&window->id_ptr, __ATOMIC_ACQUIRE) == &window->id;
}

static void window_manager_finish_fullscreen_exit(struct window *window)
{
    window_clear_flag(window, WINDOW_FULLSCREEN);
    window_clear_fullscreen_slot(window);
    menu_bar_manager_mark_dirty(MENU_BAR_DIRTY_WINDOW | MENU_BAR_DIRTY_SPACE);
}

static bool window_manager_slot_admission_is_current(struct window_manager *wm, struct window *window,
                                                       uint64_t sid, bool require_verified_space)
{
    return (!require_verified_space || (space_is_user(sid) && window_is_on_space(window->id, sid))) &&
           window_manager_window_has_ax_identity(wm, window);
}

static enum managed_window_result window_manager_admit_window_to_view(struct space_manager *sm, struct window_manager *wm,
                                                                       struct window *window, struct view *view,
                                                                       uint32_t insertion_point, bool flush,
                                                                       enum fullscreen_slot_transition transition,
                                                                       bool require_verified_space)
{
    if (transition == FULLSCREEN_SLOT_TRANSITION_NATIVE) return MANAGED_WINDOW_UNMANAGED;
    // Inventory can win the retry after a deferred order-in. Successful admission
    // must then finish that pending exit even though this is not the order-in path.
    bool finish_exit = transition == FULLSCREEN_SLOT_TRANSITION_EXITED &&
                       (require_verified_space || window->fullscreen_slot_exit_pending);
    uint64_t sid = view->sid;
    bool restore_slot = false;
    if (window->fullscreen_slot) {
        bool ordered_known;
        bool ordered_in = window_is_ordered_in(window->id, &ordered_known);
        if (!ordered_in && ordered_known) {
            // Leave the slot for ordered-in notification or reconciliation.
            window_set_flag(window, WINDOW_ORDERED_OUT);
            return MANAGED_WINDOW_UNMANAGED;
        }
        restore_slot = ordered_in && transition == FULLSCREEN_SLOT_TRANSITION_EXITED;
    }
    if (!table_try_add(&wm->managed_window, &window->id, view)) return MANAGED_WINDOW_FAILED;

    bool space_unverified = false;
    struct window_node *flush_node = restore_slot ? view_restore_fullscreen_slot(sm, wm, view, window, &space_unverified) : NULL;
    if (flush_node) {
        window_manager_adjust_layer(window, LAYER_BELOW);
    } else if (window->fullscreen_slot) {
        // A failed exact fit can return before checking membership; an observed loss cannot be retried in this event.
        if (require_verified_space && space_unverified) goto failed;
        if (!window_manager_slot_admission_is_current(wm, window, sid, require_verified_space && restore_slot)) goto failed;
        struct view_insertion_plan plan;
        if (!view_prepare_automatic_window_node_insertion(view, window, insertion_point, sm, &plan)) goto failed;
        // Preparation can sample fit geometry. Validate again before the first view edit.
        struct window_node *node = NULL;
        if (window_manager_slot_admission_is_current(wm, window, sid, require_verified_space)) {
            node = view_commit_automatic_window_node_insertion(view, window, &plan);
        }
        view_abort_window_node_insertion(&plan);
        if (!node) goto failed;
        window_manager_adjust_layer(window, LAYER_BELOW);
    } else if (!space_manager_tile_window_on_space_with_insertion_point(sm, window, sid, insertion_point)) {
        goto failed;
    }
    if (!view_find_window_node(view, window->id) || !table_replace(&wm->managed_window, &window->id, view)) goto failed;
    placement_record(window, flush_node ? "fullscreen_slot_restored" : "tiled", sid, view->layout);

    if (finish_exit) {
        window_manager_finish_fullscreen_exit(window);
    } else {
        window_clear_fullscreen_slot(window);
    }
    window_manager_purify_window(wm, window);
    if (wm == &g_window_manager) {
        layout_history_clear_space(sid);
        if (declarative_installed_has_scaffold()) declarative_configuration_request_reconcile();
    }
    if (flush) {
        if (flush_node) view_flush_node(view, flush_node);
        else space_manager_flush_tiled_window(view, window);
    }
    return MANAGED_WINDOW_SUCCESS;

failed:
    placement_record(window, "admission_failed", sid, view->layout);
    table_remove(&wm->managed_window, &window->id);
    return MANAGED_WINDOW_FAILED;
}

enum managed_window_result window_manager_tile_window_on_space(struct space_manager *sm, struct window_manager *wm,
                                                                struct window *window, uint64_t sid, uint32_t insertion_point,
                                                                bool flush)
{
    struct view *view = space_manager_find_view(sm, sid);
    if (!view) return MANAGED_WINDOW_FAILED;
    if (view->layout == VIEW_FLOAT) {
        // AX can report exit while WindowServer still places the window on its native Space.
        if (window->fullscreen_slot && space_is_user(sid) &&
            window_manager_fullscreen_slot_transition(window) == FULLSCREEN_SLOT_TRANSITION_EXITED &&
            window_is_on_space(window->id, sid) && window_manager_window_has_ax_identity(wm, window)) {
            window_clear_fullscreen_slot(window);
        }
        return MANAGED_WINDOW_UNMANAGED;
    }
    if (window_manager_find_managed_window(wm, window)) return MANAGED_WINDOW_FAILED;
    if (window->fullscreen_slot && window_check_flag(window, WINDOW_ORDERED_OUT)) return MANAGED_WINDOW_UNMANAGED;

    enum fullscreen_slot_transition transition = window_manager_fullscreen_slot_transition(window);
    return window_manager_admit_window_to_view(sm, wm, window, view, insertion_point, flush, transition, false);
}

struct fullscreen_eligibility
{
    bool movable, resizable;
    CFStringRef role, subrole;
};

static struct fullscreen_eligibility window_manager_read_fullscreen_eligibility(struct window *window)
{
    return (struct fullscreen_eligibility) {
        .movable = window_ax_can_move(window), .resizable = window_ax_can_resize(window),
        .role = window_ax_role(window), .subrole = window_ax_subrole(window),
    };
}

static void window_manager_set_fullscreen_eligibility(struct window *window, struct fullscreen_eligibility eligibility)
{
    if (eligibility.movable) window_set_flag(window, WINDOW_MOVABLE);
    else window_clear_flag(window, WINDOW_MOVABLE);
    if (eligibility.resizable) window_set_flag(window, WINDOW_RESIZABLE);
    else window_clear_flag(window, WINDOW_RESIZABLE);
    if (window->role) CFRelease(window->role);
    window->role = eligibility.role;
    if (window->subrole) CFRelease(window->subrole);
    window->subrole = eligibility.subrole;
}

void window_manager_refresh_fullscreen_eligibility(struct window *window)
{
    window_manager_set_fullscreen_eligibility(window, window_manager_read_fullscreen_eligibility(window));
}

enum managed_window_result window_manager_complete_fullscreen_exit(struct window_manager *wm, struct window *window)
{
    if (!window_manager_window_has_ax_identity(wm, window)) return MANAGED_WINDOW_FAILED;
    if (window_manager_should_manage_window(window) && !window_manager_find_managed_window(wm, window)) {
        // Resize keeps ordinary admission to window_space's fallback when exact recovery cannot verify a Space.
        uint64_t sid = window_space(window->id);
        if (!window_manager_window_has_ax_identity(wm, window)) return MANAGED_WINDOW_FAILED;
        return window_manager_tile_window_on_space(&g_space_manager, wm, window, sid, 0, true);
    }
    if (!window_check_flag(window, WINDOW_ORDERED_OUT)) window_clear_fullscreen_slot(window);
    return MANAGED_WINDOW_UNMANAGED;
}

static bool window_manager_should_save_fullscreen_slot(struct view *view, struct window *window)
{
    if (view->layout != VIEW_BSP || !view->uuid ||
        window_check_flag(window, WINDOW_MINIMIZE | WINDOW_FLOAT) ||
        (window->application && window->application->is_hidden)) return false;
    // Visibility or inventory events can precede the AX resize notification.
    bool fullscreen;
    return window_manager_read_fullscreen_for_slot(window, &fullscreen) && fullscreen;
}

void window_manager_window_did_order_out(struct window_manager *wm, struct window *window, bool flush)
{
    window_set_flag(window, WINDOW_ORDERED_OUT);

    struct view *view = window_manager_find_managed_window(wm, window);
    if (view) {
        if (!flush && (view->layout == VIEW_BSP || view_layout_is_tracks(view->layout))) {
            window_manager_adjust_layer(window, LAYER_NORMAL);
            view_remove_window_node(view, window);
            view_set_flag(view, VIEW_IS_DIRTY);
        } else if (window_manager_should_save_fullscreen_slot(view, window)) {
            space_manager_untile_fullscreen_window(wm, view, window);
        } else {
            space_manager_untile_window(view, window);
        }
        window_manager_remove_managed_window(wm, window->id);
        window_manager_purify_window(wm, window);
    }
}

static uint32_t window_manager_order_in_insertion_point(struct window_manager *wm, struct window *window)
{
    struct window *last_window = window_manager_find_window(wm, wm->last_window_id);
    return last_window && last_window->application->pid != window->application->pid ? last_window->id : 0;
}

static void window_manager_order_in_fullscreen_slot(struct window_manager *wm, struct window *window, uint64_t sid)
{
    if (!space_is_user(sid) || !window->application || !window_manager_window_has_ax_identity(wm, window)) return;

    bool refresh = window_check_flag(window, WINDOW_FULLSCREEN) || !window->fullscreen_slot_exit_confirmed;
    enum fullscreen_slot_transition transition = window_manager_fullscreen_slot_transition(window);
    if (transition == FULLSCREEN_SLOT_TRANSITION_NATIVE) return;
    bool exited = transition == FULLSCREEN_SLOT_TRANSITION_EXITED;
    struct fullscreen_eligibility eligibility = {0};
    CGRect frame = window->frame;
    if (exited) {
        // Order-out can save the slot before resize ever sets WINDOW_FULLSCREEN.
        window->fullscreen_slot_exit_pending = true;
        if (refresh) {
            eligibility = window_manager_read_fullscreen_eligibility(window);
            frame = window_ax_frame(window);
        }
    }

    // Unlike resize, ordered-in must not wait for a Space transition or infer a destination.
    if (!window_manager_slot_admission_is_current(wm, window, sid, true)) {
        if (eligibility.role) CFRelease(eligibility.role);
        if (eligibility.subrole) CFRelease(eligibility.subrole);
        return;
    }
    if (exited && refresh) {
        window_constraints_invalidate(&window->constraints);
        window_manager_set_fullscreen_eligibility(window, eligibility);
        window->frame = frame;
    }

    bool managed = window_manager_find_managed_window(wm, window) != NULL;
    if (managed || window_check_flag(window, WINDOW_FLOAT)) {
        if (exited) window_manager_finish_fullscreen_exit(window);
        return;
    }
    struct view *view = space_manager_find_view(&g_space_manager, sid);
    if (!view) return;
    if (view->layout == VIEW_FLOAT) {
        if (exited && window_manager_slot_admission_is_current(wm, window, sid, true)) {
            window_manager_finish_fullscreen_exit(window);
        }
        return;
    }
    // False AX eligibility is not a terminal disposition. Keep the slot and cached fullscreen
    // state if admission is deferred or fails, so resize can refresh and retry.
    if (!window_manager_should_manage_window(window)) return;
    uint32_t insertion_point = window_manager_order_in_insertion_point(wm, window);
    (void) window_manager_admit_window_to_view(&g_space_manager, wm, window, view, insertion_point, true, transition, true);
}

// sid is a visible Space containing the window, or zero if none could be verified.
void window_manager_window_did_order_in(struct window_manager *wm, struct window *window, uint64_t sid)
{
    window_clear_flag(window, WINDOW_ORDERED_OUT);
    if (!sid) return;

    if (window->fullscreen_slot) {
        window_manager_order_in_fullscreen_slot(wm, window, sid);
    } else if (window_manager_should_manage_window(window) && !window_manager_find_managed_window(wm, window)) {
        uint32_t insertion_point = window_manager_order_in_insertion_point(wm, window);
        (void) window_manager_tile_window_on_space(&g_space_manager, wm, window, sid, insertion_point, true);
    }
}

enum window_op_error window_manager_adjust_window_ratio(struct window_manager *wm, struct window *window, int type, float ratio)
{
    TIME_FUNCTION;

    struct view *view = window_manager_find_managed_window(wm, window);
    if (!view) return WINDOW_OP_ERROR_INVALID_SRC_VIEW;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node || !node->parent) return WINDOW_OP_ERROR_INVALID_SRC_NODE;

    struct layout_history_image before;
    layout_history_begin(wm, view, &before);
    switch (type) {
    case TYPE_REL: {
        node->parent->ratio = clampf_range(node->parent->ratio + ratio, 0.1f, 0.9f);
    } break;
    case TYPE_ABS: {
        node->parent->ratio = clampf_range(ratio, 0.1f, 0.9f);
    } break;
    }

    window_node_update(view, node->parent);

    if (view_space_is_visible(view->sid)) {
        window_node_flush(node->parent);
    } else {
        view_set_flag(view, VIEW_IS_DIRTY);
    }
    layout_history_record(wm, view, &before);

    return WINDOW_OP_ERROR_SUCCESS;
}

enum window_op_error window_manager_move_window_relative(struct window_manager *wm, struct window *window, int type, float dx, float dy)
{
    TIME_FUNCTION;

    if (!wm || !window) return WINDOW_OP_ERROR_INVALID_SRC_VIEW;
    struct view *view = window_manager_find_managed_window(wm, window);
    if (view) return WINDOW_OP_ERROR_INVALID_SRC_VIEW;

    if (type == TYPE_REL) {
        dx += window->frame.origin.x;
        dy += window->frame.origin.y;
    }

    window_manager_animate_window((struct window_capture) { .window = window, .x = dx, .y = dy, .w = window->frame.size.width, .h = window->frame.size.height });
    return WINDOW_OP_ERROR_SUCCESS;
}

void window_manager_resize_window_relative_internal(struct window *window, CGRect frame, int direction, float dx, float dy, bool animate)
{
    TIME_FUNCTION;

    int x_mod = (direction & HANDLE_LEFT) ? -1 : (direction & HANDLE_RIGHT)  ? 1 : 0;
    int y_mod = (direction & HANDLE_TOP)  ? -1 : (direction & HANDLE_BOTTOM) ? 1 : 0;

    float fw = max(1, frame.size.width  + dx * x_mod);
    float fh = max(1, frame.size.height + dy * y_mod);
    float fx = (direction & HANDLE_LEFT) ? frame.origin.x + frame.size.width  - fw : frame.origin.x;
    float fy = (direction & HANDLE_TOP)  ? frame.origin.y + frame.size.height - fh : frame.origin.y;

    if (animate) {
        window_manager_animate_window((struct window_capture) { .window = window, .x = fx, .y = fy, .w = fw, .h = fh });
    } else {
        AX_ENHANCED_UI_WORKAROUND(window->application->ref, {
            window_manager_move_window(window, fx, fy);
            window_manager_resize_window(window, fw, fh);
        });
    }
}

enum window_op_error window_manager_resize_window_relative(struct window_manager *wm, struct window *window, int direction, float dx, float dy, bool animate)
{
    TIME_FUNCTION;

    struct view *view = window_manager_find_managed_window(wm, window);
    if (view) {
        if (direction == HANDLE_ABS) return WINDOW_OP_ERROR_INVALID_OPERATION;

        struct window_node *node = view_find_window_node(view, window->id);
        if (!node) return WINDOW_OP_ERROR_INVALID_SRC_NODE;

        struct window_node *x_fence = NULL;
        struct window_node *y_fence = NULL;

        if (direction & HANDLE_TOP)    x_fence = window_node_fence(node, DIR_NORTH);
        if (direction & HANDLE_BOTTOM) x_fence = window_node_fence(node, DIR_SOUTH);
        if (direction & HANDLE_LEFT)   y_fence = window_node_fence(node, DIR_WEST);
        if (direction & HANDLE_RIGHT)  y_fence = window_node_fence(node, DIR_EAST);
        if (!x_fence && !y_fence)      return WINDOW_OP_ERROR_INVALID_DST_NODE;

        if (y_fence) {
            float sr = y_fence->ratio + (float) dx / (float) y_fence->area.w;
            y_fence->ratio = clampf_range(sr, 0.1f, 0.9f);
        }

        if (x_fence) {
            float sr = x_fence->ratio + (float) dy / (float) x_fence->area.h;
            x_fence->ratio = clampf_range(sr, 0.1f, 0.9f);
        }

        view_update(view);
        if (animate) view_flush(view); else view_flush_direct(view);
    } else {
        if (direction == HANDLE_ABS) {
            if (animate) {
                window_manager_animate_window((struct window_capture) { .window = window, .x = window->frame.origin.x, .y = window->frame.origin.y, .w = dx, .h = dy });
            } else {
                AX_ENHANCED_UI_WORKAROUND(window->application->ref, { window_manager_resize_window(window, dx, dy); });
            }
        } else {
            window_manager_resize_window_relative_internal(window, window_ax_frame(window), direction, dx, dy, animate);
        }
    }

    return WINDOW_OP_ERROR_SUCCESS;
}

static AXError window_manager_move_window_internal(struct window *window, float x, float y)
{
    if (!window) return kAXErrorCannotComplete;
    CGPoint position = CGPointMake(x, y);
    CFTypeRef position_ref = AXValueCreate(kAXValueTypeCGPoint, (void *) &position);
    if (!position_ref) return kAXErrorFailure;

    AXError result = window_manager_set_attribute_value(window->ref, kAXPositionAttribute, position_ref);
    CFRelease(position_ref);
    return result;
}

void window_manager_move_window(struct window *window, float x, float y)
{
    if (window_manager_move_window_internal(window, x, y) == kAXErrorInvalidUIElement &&
        window_manager_refresh_window_ref(&g_window_manager, window)) {
        (void) window_manager_move_window_internal(window, x, y);
    }
}

static AXError window_manager_resize_window_internal(struct window *window, float width, float height)
{
    if (!window) return kAXErrorCannotComplete;
    CGSize size = CGSizeMake(width, height);
    CFTypeRef size_ref = AXValueCreate(kAXValueTypeCGSize, (void *) &size);
    if (!size_ref) return kAXErrorFailure;

    AXError result = window_manager_set_attribute_value(window->ref, kAXSizeAttribute, size_ref);
    CFRelease(size_ref);
    return result;
}

void window_manager_resize_window(struct window *window, float width, float height)
{
    if (window_manager_resize_window_internal(window, width, height) == kAXErrorInvalidUIElement &&
        window_manager_refresh_window_ref(&g_window_manager, window)) {
        (void) window_manager_resize_window_internal(window, width, height);
    }
}

// Writes size, position, then size again; returns whether any write saw a stale reference.
// Callers own the enhanced-UI workaround.
static bool window_manager_write_window_frame(struct window *window, float x, float y, float width, float height)
{
    //
    // NOTE(asmvik): Attempting to check the window frame cache to prevent unnecessary movement and resize calls to the AX API
    // is not reliable because it is possible to perform operations that should be applied, at a higher rate than the AX API events
    // are received, causing our cache to become out of date and incorrectly guard against some changes that **should** be applied.
    // This causes the window layout to **not** be modified the way we expect.
    //
    // A possible solution is to use the faster CG window notifications, as they are **a lot** more responsive, and can be used to
    // track changes to the window frame in real-time without delay.
    //

    bool stale_ref = false;
    CGPoint position = CGPointMake(x, y);
    CFTypeRef position_ref = AXValueCreate(kAXValueTypeCGPoint, (void *) &position);

    CGSize size = CGSizeMake(width, height);
    CFTypeRef size_ref = AXValueCreate(kAXValueTypeCGSize, (void *) &size);

    // NOTE(asmvik): Due to macOS constraints (visible screen-area), we might need to resize the window *before* moving it.
    if (size_ref) {
        if (window_manager_set_attribute_value(window->ref, kAXSizeAttribute, size_ref) == kAXErrorInvalidUIElement) stale_ref = true;
    }

    if (position_ref) {
        if (window_manager_set_attribute_value(window->ref, kAXPositionAttribute, position_ref) == kAXErrorInvalidUIElement) stale_ref = true;
        CFRelease(position_ref);
    }

    // NOTE(asmvik): Due to macOS constraints (visible screen-area), we might need to resize the window *after* moving it.
    if (size_ref) {
        if (window_manager_set_attribute_value(window->ref, kAXSizeAttribute, size_ref) == kAXErrorInvalidUIElement) stale_ref = true;
        CFRelease(size_ref);
    }

    return stale_ref;
}

static void window_manager_write_window_frame_with_refresh(struct window *window, float x, float y, float width, float height)
{
    if (!window_manager_write_window_frame(window, x, y, width, height)) return;
    if (layout_history_applying_frames) {
        /* The restore reserved one frame buffer and verified this element,
         * not a replacement. Leave retry to ordinary inventory recovery. */
        view_set_flag(layout_history_applying_frames, VIEW_IS_DIRTY);
        return;
    }
    if (window_manager_refresh_window_ref(&g_window_manager, window)) {
        (void) window_manager_write_window_frame(window, x, y, width, height);
    }
}

#ifdef TESTS
static bool (*window_manager_test_enhanced_ui_enabled)(AXUIElementRef);
static void (*window_manager_test_set_enhanced_ui)(AXUIElementRef, bool);
#endif

static bool window_manager_enhanced_ui_enabled(AXUIElementRef application_ref)
{
#ifdef TESTS
    if (window_manager_test_enhanced_ui_enabled) return window_manager_test_enhanced_ui_enabled(application_ref);
#endif
    return ax_enhanced_userinterface(application_ref);
}

static void window_manager_set_enhanced_ui(AXUIElementRef application_ref, bool enabled)
{
#ifdef TESTS
    if (window_manager_test_set_enhanced_ui) {
        window_manager_test_set_enhanced_ui(application_ref, enabled);
        return;
    }
#endif
    AXUIElementSetAttributeValue(application_ref, kAXEnhancedUserInterface, enabled ? kCFBooleanTrue : kCFBooleanFalse);
}

void window_manager_set_window_frame(struct window *window, float x, float y, float width, float height)
{
    struct window_capture capture = { .window = window, .x = x, .y = y, .w = width, .h = height };
    window_manager_set_window_frames(&capture, 1);
}

// Applies frames grouped by application so each application's enhanced-UI
// state is read and toggled once per batch instead of once per window. Writes
// for one application keep their list order; applications are processed in
// order of first appearance.
void window_manager_set_window_frames(struct window_capture *window_list, int window_count)
{
    if (!window_list || window_count <= 0) return;

    for (int i = 0; i < window_count; ++i) {
        struct window *window = window_list[i].window;
        if (!window) continue;

        bool seen = false;
        for (int j = 0; j < i; ++j) {
            if (window_list[j].window && window_list[j].window->application == window->application) {
                seen = true;
                break;
            }
        }
        if (seen) continue;

        AXUIElementRef application_ref = window->application->ref;
        bool eui = window_manager_enhanced_ui_enabled(application_ref);
        if (eui) window_manager_set_enhanced_ui(application_ref, false);

        for (int j = i; j < window_count; ++j) {
            struct window_capture *capture = &window_list[j];
            if (!capture->window || capture->window->application != window->application) continue;
            window_manager_write_window_frame_with_refresh(capture->window, capture->x, capture->y,
                                                           capture->w, capture->h);
        }

        if (eui) window_manager_set_enhanced_ui(application_ref, true);
    }
}

void window_manager_set_purify_mode(struct window_manager *wm, enum purify_mode mode)
{
    wm->purify_mode = mode;
    table_for (struct window *window, wm->window, {
        if (window_manager_is_window_eligible(window)) {
            window_manager_purify_window(wm, window);
        }
    })
}

bool window_manager_inactive_opacity_enabled(struct window_manager *wm)
{
    return wm->inactive_window_opacity > 0.0f && wm->inactive_window_opacity < 1.0f;
}

bool window_manager_set_opacity(struct window_manager *wm, struct window *window, float opacity)
{
    if (opacity == 0.0f) {
        if (wm->enable_window_opacity) {
            opacity = window->id == wm->focused_window_id ? wm->active_window_opacity : wm->normal_window_opacity;
        } else {
            opacity = 1.0f;
        }
    }

    float factor = window_manager_inactive_opacity_enabled(wm) ? window->dim_opacity_factor : 0.0f;
    float alpha = factor ? opacity * factor : opacity;
    if (!scripting_addition_set_opacity(window->id, alpha, wm->window_opacity_duration)) return false;
    // A legacy opacity request can queue a fade. Only an immediate confirmed
    // write in the dimming pass may clear the restore obligation.
    window->opacity_target = opacity;
    return true;
}

void window_manager_set_window_opacity(struct window_manager *wm, struct window *window, float opacity)
{
    if (!wm->enable_window_opacity)                 return;
    if (!window_manager_is_window_eligible(window)) return;
    if (window->opacity != 0.0f)                    return;

    window_manager_set_opacity(wm, window, opacity);
}

void window_manager_set_menubar_opacity(struct window_manager *wm, float opacity)
{
    wm->menubar_opacity = opacity;
    SLSSetMenuBarInsetAndAlpha(g_connection, 0, 1, opacity);
}

void window_manager_set_active_window_opacity(struct window_manager *wm, float opacity)
{
    wm->active_window_opacity = opacity;
    struct window *window = window_manager_focused_window(wm);
    if (window) window_manager_set_window_opacity(wm, window, wm->active_window_opacity);
}

void window_manager_set_normal_window_opacity(struct window_manager *wm, float opacity)
{
    wm->normal_window_opacity = opacity;
    table_for (struct window *window, wm->window, {
        if (window->id == wm->focused_window_id) continue;
        if (window_manager_is_window_eligible(window)) {
            window_manager_set_window_opacity(wm, window, wm->normal_window_opacity);
        }
    })
}

#ifdef TESTS
static void (*window_manager_test_active_window_highlight_refresh_observer)(struct window_manager *, uint32_t, const CGRect *);
static void (*window_manager_test_active_window_highlight_hide_observer)(struct window_manager *);
#endif

static void window_manager_active_window_highlight_clear_pending_frame(struct active_window_highlight *highlight)
{
    highlight->pending_target_wid = 0;
    highlight->pending_target_frame_valid = false;
}

static CGRect window_manager_active_window_highlight_resolve_frame(struct active_window_highlight *highlight,
                                                                    uint32_t target_wid,
                                                                    CGRect observed_frame)
{
    if (!highlight->pending_target_frame_valid) return observed_frame;
    if (highlight->pending_target_wid != target_wid) {
        window_manager_active_window_highlight_clear_pending_frame(highlight);
        return observed_frame;
    }
    if (CGRectEqualToRect(highlight->pending_target_frame, observed_frame)) {
        window_manager_active_window_highlight_clear_pending_frame(highlight);
        return observed_frame;
    }
    return highlight->pending_target_frame;
}

#ifdef TESTS
static bool (*window_manager_test_highlight_space_is_visible)(uint64_t);
#endif

static bool window_manager_highlight_space_is_visible(uint64_t sid)
{
#ifdef TESTS
    if (window_manager_test_highlight_space_is_visible) return window_manager_test_highlight_space_is_visible(sid);
#endif
    return space_is_visible(sid);
}

static bool window_manager_window_is_animating(struct window_manager *wm, uint32_t window_id)
{
    pthread_mutex_lock(&wm->window_animations_lock);
    bool animating = table_find(&wm->window_animations_table, &window_id) != NULL;
    pthread_mutex_unlock(&wm->window_animations_lock);
    return animating;
}

#ifdef TESTS
static bool (*window_manager_test_show_dim)(struct window *, uint64_t, uint32_t);
static uint32_t (*window_manager_dim_main_window)(struct application *) = application_main_window;
static CGError (*window_manager_dim_window_is_ordered_in)(int, uint32_t, uint8_t *) = SLSWindowIsOrderedIn;
#else
#define window_manager_dim_main_window application_main_window
#define window_manager_dim_window_is_ordered_in SLSWindowIsOrderedIn
#endif

static bool window_manager_show_dim(struct window *window, uint64_t sid, uint32_t color, float radius)
{
#ifdef TESTS
    if (window_manager_test_show_dim) return window_manager_test_show_dim(window, sid, color);
#endif
    CGRect frame;
    if (SLSGetWindowBounds(g_connection, window->id, &frame) != kCGErrorSuccess) return false;

    frame = window_manager_active_window_highlight_resolve_frame(&window->dim, window->id, frame);
    return window_overlay_show(&window->dim, window->id, frame, window_level(window->id),
                               window_sub_level(window->id), sid, false, color, 0.0f, radius);
}

static bool window_manager_dim_is_active_tile(struct window_manager *wm, struct window *window)
{
    // Activation of an untracked window can leave the previous focused ID cached.
    if (!wm->focused_window_id || window->application->pid != g_process_manager.front_pid) return false;
    if (window->id == wm->focused_window_id) return true;

    struct window *focus = window_manager_find_window(wm, wm->focused_window_id);
    if (!focus || focus->application != window->application || window_manager_find_managed_window(wm, focus)) return false;

    // Sheets and palettes can take keyboard focus without becoming AXMainWindow.
    // Root palettes have no window parent. Resolve their document once per focus.
    bool sheet = focus->role && CFEqual(focus->role, kAXSheetRole);
    bool dialog = focus->subrole && (CFEqual(focus->subrole, kAXSystemDialogSubrole) ||
                                     CFEqual(focus->subrole, kAXDialogSubrole));
    if (!sheet && !dialog) return false;
    if (!focus->dim_main_window_id) {
        focus->dim_main_window_id = window_manager_dim_main_window(focus->application);
    }
    return window->id == focus->dim_main_window_id;
}

bool window_manager_window_dimming_enabled(struct window_manager *wm)
{
    return wm->inactive_window_dim > 0.0f || window_manager_inactive_opacity_enabled(wm);
}

enum { WINDOW_DIM_OPACITY_BUDGET_MS = 30, WINDOW_DIM_OPACITY_BACKOFF_MS = 250 };

struct window_dim_opacity_pass
{
    uint64_t deadline;
    bool rejected;
};

bool window_manager_dim_opacity_retry_due(struct window_manager *wm)
{
    return wm->dim_opacity_retry_after && wm->dim_opacity_retry_after <= socket_io_monotonic_ns();
}

bool window_manager_dim_opacity_has_restore_state(struct window_manager *wm)
{
    table_for (struct window *window, wm->window, {
        if (window->dim_opacity_factor || window->dim_opacity_uncertain) return true;
    })
    return false;
}

static void window_manager_set_dim_opacity(struct window_manager *wm, struct window *window, float factor,
                                           struct window_dim_opacity_pass *pass)
{
    if (!pass || wm->dim_opacity_retry_after ||
        (window->dim_opacity_factor == factor && !window->dim_opacity_uncertain)) return;

    // Share one short I/O deadline across every tile in this pass. Large sweeps
    // yield back to the event loop; transport failures back off until later activity.
    if (!pass->deadline) pass->deadline = socket_io_deadline_after_ms(WINDOW_DIM_OPACITY_BUDGET_MS);
    if (socket_io_monotonic_ns() >= pass->deadline) {
        wm->dim_opacity_retry_after = pass->rejected ? socket_io_deadline_after_ms(WINDOW_DIM_OPACITY_BACKOFF_MS) :
                                                     WINDOW_DIM_OPACITY_CONTINUE;
        return;
    }

    // Use yabai's base opacity, not an alpha that may already be dimmed or fading.
    float base = window->opacity_target ? window->opacity_target : 1.0f;
    float alpha = factor ? base * factor : base;
    switch (scripting_addition_set_opacity_now_until(window->id, alpha, pass->deadline)) {
    case SA_OPACITY_ACKNOWLEDGED:
        window->dim_opacity_factor = factor;
        window->dim_opacity_uncertain = false;
        return;
    case SA_OPACITY_REJECTED:
        // A window-level error must not keep other windows from being restored.
        pass->rejected = true;
        return;
    case SA_OPACITY_UNCONFIRMED:
        window->dim_opacity_uncertain = true;
        break;
    case SA_OPACITY_FAILED:
        break;
    }
    wm->dim_opacity_retry_after = socket_io_deadline_after_ms(WINDOW_DIM_OPACITY_BACKOFF_MS);
}

static void window_manager_finish_dim_opacity_pass(struct window_manager *wm, struct window_dim_opacity_pass *pass)
{
    if (pass->rejected && !wm->dim_opacity_retry_after) {
        wm->dim_opacity_retry_after = socket_io_deadline_after_ms(WINDOW_DIM_OPACITY_BACKOFF_MS);
    }
}

bool window_manager_restore_dim_opacity(struct window_manager *wm)
{
    // A repeated explicit disable is allowed to retry without the automatic backoff.
    wm->dim_opacity_retry_after = 0;
    struct window_dim_opacity_pass pass = {0};
    table_for (struct window *window, wm->window, {
        window_manager_set_dim_opacity(wm, window, 0.0f, &pass);
    })
    window_manager_finish_dim_opacity_pass(wm, &pass);
    return !wm->dim_opacity_retry_after;
}

static void window_manager_refresh_window_effects(struct window_manager *wm, struct window *window,
                                                  CFArrayRef topology, struct window_dim_opacity_pass *pass)
{
    struct view *view = window_manager_find_managed_window(wm, window);
    if (!view || view->layout == VIEW_FLOAT || !window_manager_window_dimming_enabled(wm)) {
        window_manager_set_dim_opacity(wm, window, 0.0f, pass);
        active_window_highlight_destroy(&window->dim);
        return;
    }

    if (mission_control_is_active() || !window->application || window->application->is_hidden ||
        (window->flags & (WINDOW_FLOAT | WINDOW_MINIMIZE | WINDOW_FULLSCREEN | WINDOW_ORDERED_OUT)) ||
        window_manager_dim_is_active_tile(wm, window) || window_manager_window_is_animating(wm, window->id)) {
        window_manager_set_dim_opacity(wm, window, 0.0f, pass);
        window_manager_active_window_highlight_clear_pending_frame(&window->dim);
        active_window_highlight_hide(&window->dim);
        return;
    }

    bool visible = false;
    if (!managed_space_is_visible(topology, view->sid, &visible)) {
        visible = window_manager_highlight_space_is_visible(view->sid);
    }
    // The managed view may lag a Space transfer. Never cover an unrelated window.
    if (!visible || !window_is_on_space(window->id, view->sid)) {
        window_manager_set_dim_opacity(wm, window, 0.0f, pass);
        active_window_highlight_destroy(&window->dim);
        return;
    }

    uint8_t ordered = 0;
    if (window_manager_dim_window_is_ordered_in(g_connection, window->id, &ordered) != kCGErrorSuccess || !ordered) {
        window_manager_set_dim_opacity(wm, window, 0.0f, pass);
        active_window_highlight_hide(&window->dim);
        return;
    }

    float factor = window_manager_inactive_opacity_enabled(wm) ? wm->inactive_window_opacity : 0.0f;
    window_manager_set_dim_opacity(wm, window, factor, pass);
    uint32_t color = (uint32_t) lroundf(wm->inactive_window_dim * 255.0f) << 24;
    if (!color || !window_manager_show_dim(window, view->sid, color, wm->active_window_highlight_radius)) {
        active_window_highlight_hide(&window->dim);
    }
}

void window_manager_refresh_window_dim(struct window_manager *wm, struct window *window, CFArrayRef topology)
{
    // High-frequency frame updates only move the overlay. Opacity is coalesced.
    if (wm->inactive_window_dim) window_manager_refresh_window_effects(wm, window, topology, NULL);
}

void window_manager_refresh_window_dims(struct window_manager *wm)
{
    if (!wm->window.count || window_manager_dim_opacity_retry_due(wm)) wm->dim_opacity_retry_after = 0;
    if (!wm->window.count) return;
    struct window_dim_opacity_pass pass = {0};
    CFArrayRef topology = window_manager_window_dimming_enabled(wm) ? SLSCopyManagedDisplaySpaces(g_connection) : NULL;
    table_for (struct window *window, wm->window, {
        window_manager_refresh_window_effects(wm, window, topology, &pass);
    })
    window_manager_finish_dim_opacity_pass(wm, &pass);
    if (topology) CFRelease(topology);
}

void window_manager_hide_active_window_highlight(struct window_manager *wm)
{
    window_manager_active_window_highlight_clear_pending_frame(&wm->active_window_highlight);
#ifdef TESTS
    if (window_manager_test_active_window_highlight_hide_observer) {
        window_manager_test_active_window_highlight_hide_observer(wm);
        return;
    }
#endif
    active_window_highlight_hide(&wm->active_window_highlight);
}

void window_manager_reorder_active_window_highlight(struct window_manager *wm)
{
    active_window_highlight_invalidate_order(&wm->active_window_highlight);
    window_manager_refresh_active_window_highlight(wm);
}

static void window_manager_refresh_active_window_highlight_internal(struct window_manager *wm,
                                                                     uint32_t target_wid,
                                                                     const CGRect *target_frame)
{
#ifdef TESTS
    if (window_manager_test_active_window_highlight_refresh_observer) {
        window_manager_test_active_window_highlight_refresh_observer(wm, target_wid, target_frame);
        return;
    }
#endif
    if (g_mouse_state.native_resize.highlight_suppressed &&
        g_mouse_state.native_resize.window_id == wm->focused_window_id) {
        window_manager_hide_active_window_highlight(wm);
        return;
    }

    struct active_window_highlight *highlight = &wm->active_window_highlight;
    // AX frame writes can complete before WindowServer publishes matching bounds.
    if (target_frame && target_wid == wm->focused_window_id) {
        window_overlay_set_pending_frame(highlight, target_wid, *target_frame);
    } else if (highlight->pending_target_frame_valid &&
               highlight->pending_target_wid != wm->focused_window_id) {
        window_manager_active_window_highlight_clear_pending_frame(highlight);
    }

    if (!wm->enable_active_window_highlight || !wm->focused_window_id || mission_control_is_active()) {
        window_manager_hide_active_window_highlight(wm);
        return;
    }

    struct window *window = window_manager_find_window(wm, wm->focused_window_id);
    if (!window || !window->application || window->application->is_hidden ||
        !window_manager_is_window_eligible(window) ||
        window_check_flag(window, WINDOW_MINIMIZE) ||
        window_check_flag(window, WINDOW_FULLSCREEN) ||
        window_check_flag(window, WINDOW_ORDERED_OUT) ||
        window_manager_window_is_animating(wm, window->id)) {
        window_manager_hide_active_window_highlight(wm);
        return;
    }

    // Known frame writes for the existing target do not need another round trip for
    // WindowServer bounds, tags, level, or Space metadata. Keep the pending frame so
    // a later ordinary refresh still rejects stale published bounds.
    if (target_frame && target_wid == window->id &&
        active_window_highlight_can_fast_update(highlight, window->id) &&
        (highlight->sticky || (highlight->sid && highlight->space_visible_cached) ||
         (highlight->sid && window_manager_highlight_space_is_visible(highlight->sid)))) {
        if (!window_overlay_show(highlight, window->id, *target_frame,
                                 highlight->level, highlight->sub_level,
                                 highlight->sid, highlight->sticky,
                                 wm->active_window_highlight_color.p,
                                 wm->active_window_highlight_width,
                                 wm->active_window_highlight_radius)) {
            window_manager_hide_active_window_highlight(wm);
        }
        return;
    }

    uint8_t ordered_in = 0;
    CGRect observed_frame;
    uint64_t tags = 0;
    if (SLSWindowIsOrderedIn(g_connection, window->id, &ordered_in) != kCGErrorSuccess || !ordered_in ||
        SLSGetWindowBounds(g_connection, window->id, &observed_frame) != kCGErrorSuccess ||
        !window_tags_with_status(window->id, &tags)) {
        window_manager_hide_active_window_highlight(wm);
        return;
    }

    CGRect frame = window_manager_active_window_highlight_resolve_frame(highlight, window->id, observed_frame);
    bool sticky = (tags & WINDOW_SERVER_TAG_ON_ALL_WORKSPACES) != 0;
    uint64_t sid = window_space(window->id);
    bool space_visible = sticky || (sid && window_manager_highlight_space_is_visible(sid));
    highlight->space_visible_cached = false;
    if (!space_visible ||
        !window_overlay_show(highlight, window->id, frame,
                             window_level(window->id), window_sub_level(window->id),
                             sid, sticky, wm->active_window_highlight_color.p,
                             wm->active_window_highlight_width,
                             wm->active_window_highlight_radius)) {
        window_manager_hide_active_window_highlight(wm);
        return;
    }
    highlight->space_visible_cached = !sticky;
}

void window_manager_invalidate_active_window_highlight_frame(struct window_manager *wm)
{
    window_manager_active_window_highlight_clear_pending_frame(&wm->active_window_highlight);
}

void window_manager_invalidate_active_window_highlight_space(struct window_manager *wm)
{
    wm->active_window_highlight.space_visible_cached = false;
}

void window_manager_refresh_active_window_highlight(struct window_manager *wm)
{
    window_manager_refresh_active_window_highlight_internal(wm, 0, NULL);
}

void window_manager_refresh_active_window_highlight_for_frame(struct window_manager *wm,
                                                               uint32_t window_id,
                                                               CGRect frame)
{
    window_manager_refresh_active_window_highlight_internal(wm, window_id, &frame);
}

void window_manager_set_active_window_highlight_enabled(struct window_manager *wm, bool enabled)
{
    wm->enable_active_window_highlight = enabled;
    window_manager_refresh_active_window_highlight(wm);
    event_loop_active_window_highlight_target_did_change();
}

#ifdef TESTS
static void (*window_manager_test_layer_observer)(uint32_t wid, int layer);
#endif

static int window_manager_resolve_automatic_layer(const struct window_manager *wm, int layer)
{
    return wm->disable_window_sublayer_auto && layer == LAYER_BELOW ? LAYER_NORMAL : layer;
}

void window_manager_adjust_layer(struct window *window, int layer)
{
    if (window->layer != LAYER_AUTO) return;
    layer = window_manager_resolve_automatic_layer(&g_window_manager, layer);

#ifdef TESTS
    if (window_manager_test_layer_observer) window_manager_test_layer_observer(window->id, layer);
#endif
    scripting_addition_set_layer(window->id, layer);
}

bool window_manager_set_window_layer(struct window *window, int layer)
{
    int parent_layer = layer;
    int child_layer = layer;

    if (layer == LAYER_AUTO) {
        int automatic_layer = window_manager_find_managed_window(&g_window_manager, window) ? LAYER_BELOW : LAYER_NORMAL;
        parent_layer = window_manager_resolve_automatic_layer(&g_window_manager, automatic_layer);
        child_layer = LAYER_NORMAL;
    }

    window->layer = layer;
    bool result = scripting_addition_set_layer(window->id, parent_layer);
    if (!result) return false;

    CFArrayRef window_list = SLSCopyAssociatedWindows(g_connection, window->id);
    if (!window_list) return result;

    int window_count = (int) CFArrayGetCount(window_list);
    if (!window_count) {
        CFRelease(window_list);
        return result;
    }

    CFTypeRef query = SLSWindowQueryWindows(g_connection, window_list, window_count);
    if (!query) {
        CFRelease(window_list);
        return result;
    }

    CFTypeRef iterator = SLSWindowQueryResultCopyWindows(query);
    if (!iterator) {
        CFRelease(query);
        CFRelease(window_list);
        return result;
    }

    int relation_count = 0;
    uint32_t parent_list[window_count];
    uint32_t child_list[window_count];

    while (relation_count < window_count && SLSWindowIteratorAdvance(iterator)) {
        parent_list[relation_count] = SLSWindowIteratorGetParentID(iterator);
        child_list[relation_count] = SLSWindowIteratorGetWindowID(iterator);
        ++relation_count;
    }

    int check_count = 1;
    uint32_t check_list[window_count + 1];
    check_list[0] = window->id;

    for (int i = 0; i < check_count; ++i) {
        for (int j = 0; j < relation_count; ++j) {
            if (parent_list[j] != check_list[i]) continue;
            scripting_addition_set_layer(child_list[j], child_layer);
            if (check_count <= window_count) check_list[check_count++] = child_list[j];
        }
    }

    CFRelease(iterator);
    CFRelease(query);
    CFRelease(window_list);

    return result;
}

#ifdef TESTS
static bool (*window_manager_sublayer_set_window_layer)(struct window *, int) = window_manager_set_window_layer;
#else
#define window_manager_sublayer_set_window_layer window_manager_set_window_layer
#endif

void window_manager_set_window_sublayer_auto_enabled(struct window_manager *wm, bool enabled)
{
    wm->disable_window_sublayer_auto = !enabled;
    table_for (struct window *window, wm->window, {
        if (window->layer == LAYER_AUTO) {
            (void) window_manager_sublayer_set_window_layer(window, LAYER_AUTO);
        }
    })
}

void window_manager_purify_window(struct window_manager *wm, struct window *window)
{
    int value;

    if (wm->purify_mode == PURIFY_DISABLED) {
        value = 1;
    } else if (wm->purify_mode == PURIFY_MANAGED) {
        value = window_manager_find_managed_window(wm, window) ? 0 : 1;
    } else /*if (wm->purify_mode == PURIFY_ALWAYS) */ {
        value = 0;
    }

    if (scripting_addition_set_shadow(window->id, value)) {
        if (value) {
            window_set_flag(window, WINDOW_SHADOW);
        } else {
            window_clear_flag(window, WINDOW_SHADOW);
        }
    }
}

int window_manager_find_rank_of_window_in_list(uint32_t wid, uint32_t *window_list, int window_count)
{
    for (int i = 0, rank = 0; i < window_count; ++i) {
        if (window_list[i] == wid) {
            return rank;
        } else {
            ++rank;
        }
    }

    return INT_MAX;
}

struct window *window_manager_find_window_on_space_by_rank_filtering_window(struct window_manager *wm, uint64_t sid, int rank, uint32_t filter_wid)
{
    int count;
    uint32_t *window_list = space_window_list(sid, &count, false);
    if (!window_list) return NULL;

    struct window *result = NULL;
    for (int i = 0, j = 0; i < count; ++i) {
        if (window_list[i] == filter_wid) continue;

        struct window *window = window_manager_find_window(wm, window_list[i]);
        if (!window) continue;

        if (++j == rank) {
            result = window;
            break;
        }
    }

    return result;
}

static bool window_manager_legacy_hit_test(CGPoint point, uint32_t filter_wid, int flags,
                                           uint32_t *window_id, int *window_cid)
{
    struct window_server_hit_test_result result;
    window_server_hit_test_legacy(&(struct window_server_hit_test_request) {
        .connection = g_connection,
        .filter_window_id = filter_wid,
        .flags = flags,
        .reserved = 0,
        .screen_point = point
    }, &result);
    if (!result.invoked || result.status != kCGErrorSuccess) return false;
    *window_id = result.window_id;
    *window_cid = result.window_connection;
    return true;
}

static bool window_manager_resolve_hit_test_window(CGPoint point, uint32_t filter_wid, int flags,
                                                   uint32_t *window_id, int *window_cid)
{
    if (!window_manager_legacy_hit_test(point, filter_wid, flags, window_id, window_cid)) return false;

    for (int attempts = 0; attempts < 16; ++attempts) {
        if (g_connection != *window_cid) return true;
        uint32_t skipped_window_id = *window_id;
        if (!skipped_window_id ||
            !window_manager_legacy_hit_test(point, skipped_window_id, -1, window_id, window_cid) ||
            *window_id == skipped_window_id) {
            return false;
        }
    }

    return false;
}

struct window *window_manager_find_window_at_point_filtering_window(struct window_manager *wm, CGPoint point, uint32_t filter_wid)
{
    uint32_t window_id = 0;
    int window_cid = 0;
    if (!window_manager_resolve_hit_test_window(point, filter_wid, -1, &window_id, &window_cid)) return NULL;
    return window_manager_find_window(wm, window_id);
}

struct window *window_manager_find_window_at_point(struct window_manager *wm, CGPoint point)
{
    uint32_t window_id = 0;
    int window_cid = 0;
    if (!window_manager_resolve_hit_test_window(point, 0, 1, &window_id, &window_cid)) return NULL;
    return window_manager_find_window(wm, window_id);
}

struct window *window_manager_find_window_below_cursor(struct window_manager *wm)
{
    CGPoint cursor;
    SLSGetCurrentCursorLocation(g_connection, &cursor);
    return window_manager_find_window_at_point(wm, cursor);
}

struct window *window_manager_find_closest_managed_window_in_direction(struct window_manager *wm, struct window *window, int direction)
{
    struct view *view = window_manager_find_managed_window(wm, window);
    if (!view) return NULL;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node) return NULL;
    if (view_layout_is_tracks(view->layout)) {
        bool columns = view->layout != VIEW_ROWS;
        int offset = direction == (columns ? DIR_WEST : DIR_NORTH) ? -1 :
                     direction == (columns ? DIR_EAST : DIR_SOUTH) ? 1 : 0;
        int track = view_track_index(view, window->id);
        if (!offset || track < 0) return NULL;
        return window_manager_find_window(wm, view_track_top_window(view, track + offset));
    }

    struct window_node *closest = view_find_window_node_in_direction(view, node, direction);
    if (!closest) return NULL;

    return window_manager_find_window(wm, closest->window_order[0]);
}

struct window *window_manager_find_prev_managed_window(struct space_manager *sm, struct window_manager *wm, struct window *window)
{
    struct view *view = space_manager_find_view(sm, space_manager_active_space());
    if (!view) return NULL;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node) return NULL;
    if (view_layout_is_tracks(view->layout)) {
        return window_manager_find_window(wm, view_track_top_window(view, view_track_index(view, window->id) - 1));
    }

    struct window_node *prev = window_node_find_prev_leaf(node);
    if (!prev) return NULL;

    return window_manager_find_window(wm, prev->window_order[0]);
}

struct window *window_manager_find_next_managed_window(struct space_manager *sm, struct window_manager *wm, struct window *window)
{
    struct view *view = space_manager_find_view(sm, space_manager_active_space());
    if (!view) return NULL;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node) return NULL;
    if (view_layout_is_tracks(view->layout)) {
        return window_manager_find_window(wm, view_track_top_window(view, view_track_index(view, window->id) + 1));
    }

    struct window_node *next = window_node_find_next_leaf(node);
    if (!next) return NULL;

    return window_manager_find_window(wm, next->window_order[0]);
}

struct window *window_manager_find_first_managed_window(struct space_manager *sm, struct window_manager *wm)
{
    struct view *view = space_manager_find_view(sm, space_manager_active_space());
    if (!view) return NULL;
    if (view_layout_is_tracks(view->layout)) return window_manager_find_window(wm, view_track_top_window(view, 0));

    struct window_node *first = window_node_find_first_leaf(view->root);
    if (!first) return NULL;

    return window_manager_find_window(wm, first->window_order[0]);
}

struct window *window_manager_find_last_managed_window(struct space_manager *sm, struct window_manager *wm)
{
    struct view *view = space_manager_find_view(sm, space_manager_active_space());
    if (!view) return NULL;
    if (view_layout_is_tracks(view->layout)) {
        return window_manager_find_window(wm, view_track_top_window(view, view_track_count(view) - 1));
    }

    struct window_node *last = window_node_find_last_leaf(view->root);
    if (!last) return NULL;

    return window_manager_find_window(wm, last->window_order[0]);
}

bool window_manager_window_is_focus_fallback_eligible(struct window *window)
{
    if (!window || !window->application || !window->id) return false;
    if (!__sync_bool_compare_and_swap(&window->id_ptr, &window->id, &window->id)) return false;
    if (!window_manager_is_window_eligible(window)) return false;
    if (window_check_flag(window, WINDOW_MINIMIZE) || window_check_flag(window, WINDOW_ORDERED_OUT)) return false;
    return !window->application->is_hidden;
}

struct window *window_manager_find_recent_managed_window(struct window_manager *wm)
{
    struct window *window = window_manager_find_window(wm, wm->last_window_id);
    if (!window_manager_window_is_focus_fallback_eligible(window) || !window->ref) return NULL;
    return window_manager_find_managed_window(wm, window) ? window : NULL;
}

static int window_manager_first_stack_index(const struct view *view, struct window_node *node, uint32_t wid)
{
    if (!view_layout_is_tracks(view->layout)) return 0;
    int start = view_track_stack_start(view, window_node_index_of_window(node, wid));
    return start >= 0 ? start : node->window_count;
}

struct window *window_manager_find_prev_window_in_stack(struct space_manager *sm, struct window_manager *wm, struct window *window)
{
    struct view *view = space_manager_find_view(sm, space_manager_active_space());
    if (!view) return NULL;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node) return NULL;

    int start = window_manager_first_stack_index(view, node, window->id);
    for (int i = start + 1; i < node->window_count; ++i) {
        if (node->window_list[i] == window->id) {
            return window_manager_find_window(wm, node->window_list[i-1]);
        }
    }

    return NULL;
}

struct window *window_manager_find_next_window_in_stack(struct space_manager *sm, struct window_manager *wm, struct window *window)
{
    struct view *view = space_manager_find_view(sm, space_manager_active_space());
    if (!view) return NULL;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node) return NULL;

    int start = window_manager_first_stack_index(view, node, window->id);
    for (int i = start; i < node->window_count - 1; ++i) {
        if (node->window_list[i] == window->id) {
            return window_manager_find_window(wm, node->window_list[i+1]);
        }
    }

    return NULL;
}

struct window *window_manager_find_first_window_in_stack(struct space_manager *sm, struct window_manager *wm, struct window *window)
{
    struct view *view = space_manager_find_view(sm, space_manager_active_space());
    if (!view) return NULL;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node) return NULL;

    int start = window_manager_first_stack_index(view, node, window->id);
    return node->window_count - start > 1 ? window_manager_find_window(wm, node->window_list[start]) : NULL;
}

struct window *window_manager_find_last_window_in_stack(struct space_manager *sm, struct window_manager *wm, struct window *window)
{
    struct view *view = space_manager_find_view(sm, space_manager_active_space());
    if (!view) return NULL;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node) return NULL;

    int start = window_manager_first_stack_index(view, node, window->id);
    return node->window_count - start > 1 ? window_manager_find_window(wm, node->window_list[node->window_count-1]) : NULL;
}

struct window *window_manager_find_recent_window_in_stack(struct space_manager *sm, struct window_manager *wm, struct window *window)
{
    struct view *view = space_manager_find_view(sm, space_manager_active_space());
    if (!view) return NULL;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node) return NULL;

    if (!view_layout_is_tracks(view->layout)) {
        return node->window_count > 1 ? window_manager_find_window(wm, node->window_order[1]) : NULL;
    }
    int start = window_manager_first_stack_index(view, node, window->id);
    if (node->window_count - start <= 1) return NULL;
    int matched = 0;
    for (int i = 0; i < node->window_count; ++i) {
        uint32_t wid = node->window_order[i];
        if (view_track_index(view, wid) == start && ++matched == 2) return window_manager_find_window(wm, wid);
    }
    return NULL;
}

struct window *window_manager_find_window_in_stack(struct space_manager *sm, struct window_manager *wm, struct window *window, int index)
{
    struct view *view = space_manager_find_view(sm, space_manager_active_space());
    if (!view) return NULL;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node) return NULL;

    int start = window_manager_first_stack_index(view, node, window->id);
    int count = node->window_count - start;
    return count > 1 && in_range_ii(index, 1, count) ? window_manager_find_window(wm, node->window_list[start+index-1]) : NULL;
}

static uint32_t window_manager_track_extreme_size(const struct view *view, bool largest)
{
    if (!view->root->has_window_areas) return 0;
    int count = view_track_count(view);
    int best_track = -1;
    double best_size = 0.0;
    for (int i = 0; i < count; ++i) {
        struct area area = view->root->window_area[i];
        double size = (double) area.w * area.h;
        if (best_track < 0 || (largest ? size > best_size : size <= best_size)) {
            best_track = i;
            best_size = size;
        }
    }
    return view_track_top_window(view, best_track);
}

struct window *window_manager_find_largest_managed_window(struct space_manager *sm, struct window_manager *wm)
{
    struct view *view = space_manager_find_view(sm, space_manager_active_space());
    if (!view) return NULL;
    if (view_layout_is_tracks(view->layout)) {
        return window_manager_find_window(wm, window_manager_track_extreme_size(view, true));
    }

    uint32_t best_id = 0;
    double best_area = 0.0;
    bool found = false;

    for (struct window_node *node = window_node_find_first_leaf(view->root); node != NULL; node = window_node_find_next_leaf(node)) {
        double width = node->area.w > 0.0f ? node->area.w : 0.0;
        double height = node->area.h > 0.0f ? node->area.h : 0.0;
        double area = width * height;
        if (!found || area > best_area) {
            best_id   = node->window_order[0];
            best_area = area;
            found = true;
        }
    }

    return best_id ? window_manager_find_window(wm, best_id) : NULL;
}

struct window *window_manager_find_smallest_managed_window(struct space_manager *sm, struct window_manager *wm)
{
    struct view *view = space_manager_find_view(sm, space_manager_active_space());
    if (!view) return NULL;
    if (view_layout_is_tracks(view->layout)) {
        return window_manager_find_window(wm, window_manager_track_extreme_size(view, false));
    }

    uint32_t best_id = 0;
    double best_area = 0.0;
    bool found = false;

    for (struct window_node *node = window_node_find_first_leaf(view->root); node != NULL; node = window_node_find_next_leaf(node)) {
        double width = node->area.w > 0.0f ? node->area.w : 0.0;
        double height = node->area.h > 0.0f ? node->area.h : 0.0;
        double area = width * height;
        if (!found || area <= best_area) {
            best_id   = node->window_order[0];
            best_area = area;
            found = true;
        }
    }

    return best_id ? window_manager_find_window(wm, best_id) : NULL;
}

struct window *window_manager_find_sibling_for_managed_window(struct window_manager *wm, struct window *window)
{
    struct view *view = window_manager_find_managed_window(wm, window);
    if (!view) return NULL;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node || !node->parent) return NULL;

    struct window_node *sibling_node = window_node_is_left_child(node) ? node->parent->right : node->parent->left;
    if (!window_node_is_leaf(sibling_node)) return NULL;

    return window_manager_find_window(wm, sibling_node->window_order[0]);
}

struct window *window_manager_find_first_nephew_for_managed_window(struct window_manager *wm, struct window *window)
{
    struct view *view = window_manager_find_managed_window(wm, window);
    if (!view) return NULL;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node || !node->parent) return NULL;

    struct window_node *sibling_node = window_node_is_left_child(node) ? node->parent->right : node->parent->left;
    if (window_node_is_leaf(sibling_node) || !window_node_is_leaf(sibling_node->left)) return NULL;

    return window_manager_find_window(wm, sibling_node->left->window_order[0]);
}

struct window *window_manager_find_second_nephew_for_managed_window(struct window_manager *wm, struct window *window)
{
    struct view *view = window_manager_find_managed_window(wm, window);
    if (!view) return NULL;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node || !node->parent) return NULL;

    struct window_node *sibling_node = window_node_is_left_child(node) ? node->parent->right : node->parent->left;
    if (window_node_is_leaf(sibling_node) || !window_node_is_leaf(sibling_node->right)) return NULL;

    return window_manager_find_window(wm, sibling_node->right->window_order[0]);
}

struct window *window_manager_find_uncle_for_managed_window(struct window_manager *wm, struct window *window)
{
    struct view *view = window_manager_find_managed_window(wm, window);
    if (!view) return NULL;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node || !node->parent) return NULL;

    struct window_node *grandparent = node->parent->parent;
    if (!grandparent) return NULL;

    struct window_node *uncle_node = window_node_is_left_child(node->parent) ? grandparent->right : grandparent->left;
    if (!window_node_is_leaf(uncle_node)) return NULL;

    return window_manager_find_window(wm, uncle_node->window_order[0]);
}

struct window *window_manager_find_first_cousin_for_managed_window(struct window_manager *wm, struct window *window)
{
    struct view *view = window_manager_find_managed_window(wm, window);
    if (!view) return NULL;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node || !node->parent) return NULL;

    struct window_node *grandparent = node->parent->parent;
    if (!grandparent) return NULL;

    struct window_node *uncle_node = window_node_is_left_child(node->parent) ? grandparent->right : grandparent->left;
    if (window_node_is_leaf(uncle_node) || !window_node_is_leaf(uncle_node->left)) return NULL;

    return window_manager_find_window(wm, uncle_node->left->window_order[0]);
}

struct window *window_manager_find_second_cousin_for_managed_window(struct window_manager *wm, struct window *window)
{
    struct view *view = window_manager_find_managed_window(wm, window);
    if (!view) return NULL;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node || !node->parent) return NULL;

    struct window_node *grandparent = node->parent->parent;
    if (!grandparent) return NULL;

    struct window_node *uncle_node = window_node_is_left_child(node->parent) ? grandparent->right : grandparent->left;
    if (window_node_is_leaf(uncle_node) || !window_node_is_leaf(uncle_node->right)) return NULL;

    return window_manager_find_window(wm, uncle_node->right->window_order[0]);
}

static void window_manager_make_key_window(ProcessSerialNumber *window_psn, uint32_t window_id)
{
    //
    // :SynthesizedEvent
    //
    // NOTE(asmvik): These events will be picked up by an event-tap
    // registered at the "Annotated Session" location; specifying that an
    // event-tap is placed at the point where session events have been
    // annotated to flow to an application.
    //

    memset(g_event_bytes, 0, 0xf8);
    g_event_bytes[0x04] = 0xf8;
    g_event_bytes[0x3a] = 0x10;
    memcpy(g_event_bytes + 0x3c, &window_id, sizeof(uint32_t));
    memcpy(g_event_bytes + 0x14, "\x80\x84\x2e\xc1", 4);
    memcpy(g_event_bytes + 0x1c, "\x80\x84\x2e\xc1", 4);
    memcpy(g_event_bytes + 0x24, "\x80\x84\x2e\xc1", 4);
    memcpy(g_event_bytes + 0x2c, "\x80\x84\x2e\xc1", 4);

    g_event_bytes[0x08] = 0x01;
    SLPSPostEventRecordTo(window_psn, g_event_bytes);

    g_event_bytes[0x08] = 0x02;
    SLPSPostEventRecordTo(window_psn, g_event_bytes);
}

void window_manager_focus_window_without_raise(ProcessSerialNumber *window_psn, uint32_t window_id)
{
    TIME_FUNCTION;

    if (psn_equals(window_psn, &g_window_manager.focused_window_psn)) {
        memset(g_event_bytes, 0, 0xf8);
        g_event_bytes[0x04] = 0xf8;
        g_event_bytes[0x08] = 0x0d;

        g_event_bytes[0x8a] = 0x02;
        memcpy(g_event_bytes + 0x3c, &g_window_manager.focused_window_id, sizeof(uint32_t));
        SLPSPostEventRecordTo(&g_window_manager.focused_window_psn, g_event_bytes);

        //
        // @hack
        // Artificially delay the activation by 40ms. This is necessary
        // because some applications appear to be confused if both of
        // the events appear instantaneously.
        //

        usleep(40000);

        g_event_bytes[0x8a] = 0x01;
        memcpy(g_event_bytes + 0x3c, &window_id, sizeof(uint32_t));
        SLPSPostEventRecordTo(window_psn, g_event_bytes);
    }

    _SLPSSetFrontProcessWithOptions(window_psn, window_id, kCPSUserGenerated);
    window_manager_make_key_window(window_psn, window_id);
}

void window_manager_focus_window_with_raise(ProcessSerialNumber *window_psn, uint32_t window_id, AXUIElementRef window_ref)
{
    TIME_FUNCTION;

#if 1
    _SLPSSetFrontProcessWithOptions(window_psn, window_id, kCPSUserGenerated);
    window_manager_make_key_window(window_psn, window_id);
    AXUIElementPerformAction(window_ref, kAXRaiseAction);
#else
    scripting_addition_focus_window(window_id);
#endif
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
struct application *window_manager_focused_application(struct window_manager *wm)
{
    TIME_FUNCTION;

    ProcessSerialNumber psn = {0};
    _SLPSGetFrontProcess(&psn);

    pid_t pid;
    GetProcessPID(&psn, &pid);

    return window_manager_find_application(wm, pid);
}

#ifdef TESTS
static struct window *window_manager_test_focused_window;
#endif

struct window *window_manager_focused_window(struct window_manager *wm)
{
    TIME_FUNCTION;
#ifdef TESTS
    if (window_manager_test_focused_window) return window_manager_test_focused_window;
#endif

    struct application *application = window_manager_focused_application(wm);
    if (!application) return NULL;

    uint32_t window_id = application_focused_window(application);
    return window_manager_find_window(wm, window_id);
}
#pragma clang diagnostic pop

uint64_t window_manager_find_lost_front_switched_event(struct window_manager *wm, ProcessSerialNumber *psn)
{
    return (uint64_t)(uintptr_t) table_find(&wm->application_lost_front_switched_event, psn);
}

void window_manager_remove_lost_front_switched_event(struct window_manager *wm, ProcessSerialNumber *psn)
{
    table_remove(&wm->application_lost_front_switched_event, psn);
}

bool window_manager_add_lost_front_switched_event(struct window_manager *wm, ProcessSerialNumber *psn, uint64_t generation)
{
    table_remove(&wm->application_lost_front_switched_event, psn);
    return table_try_add(&wm->application_lost_front_switched_event, psn, (void *)(uintptr_t) generation);
}

bool window_manager_find_lost_focused_event(struct window_manager *wm, uint32_t window_id)
{
    return table_find(&wm->window_lost_focused_event, &window_id) != NULL;
}

void window_manager_remove_lost_focused_event(struct window_manager *wm, uint32_t window_id)
{
    table_remove(&wm->window_lost_focused_event, &window_id);
}

bool window_manager_add_lost_focused_event(struct window_manager *wm, uint32_t window_id)
{
    return table_try_add(&wm->window_lost_focused_event, &window_id, (void *)(intptr_t) 1);
}

struct window *window_manager_find_window(struct window_manager *wm, uint32_t window_id)
{
    return table_find(&wm->window, &window_id);
}

void window_manager_remove_window(struct window_manager *wm, uint32_t window_id)
{
    if (wm == &g_window_manager) layout_history_window_retired(window_id);
    table_remove(&wm->window, &window_id);
}

/* Event-loop owned. Distinguish both replacement elements and new tracked
 * windows even when the application reuses a numeric window ID. */
static uint64_t window_manager_ax_generation;

bool window_manager_add_window(struct window_manager *wm, struct window *window)
{
    if (!window || !table_try_add(&wm->window, &window->id, window)) return false;
    if (wm == &g_window_manager) {
        window->ax_generation = ++window_manager_ax_generation;
        placement_record(window, "tracked", 0, 0);
    }
    return true;
}

struct application *window_manager_find_application(struct window_manager *wm, pid_t pid)
{
    return table_find(&wm->application, &pid);
}

void window_manager_remove_application(struct window_manager *wm, pid_t pid)
{
    table_remove(&wm->application, &pid);
}

bool window_manager_add_application(struct window_manager *wm, struct application *application)
{
    return application && table_try_add(&wm->application, &application->pid, application);
}

struct window **window_manager_find_application_windows(struct window_manager *wm, struct application *application, int *window_count)
{
    *window_count = 0;
    struct window **window_list = ts_alloc_list(struct window *, wm->window.count);

    table_for (struct window *window, wm->window, {
        if (window->application == application) {
            window_list[(*window_count)++] = window;
        }
    })

    return window_list;
}

#ifdef TESTS
static CFTypeRef (*window_manager_test_retry_retain)(CFTypeRef);
static void (*window_manager_test_retry_release)(CFTypeRef);
static void *(*window_manager_test_retry_allocate)(size_t) = malloc;
static bool (*window_manager_test_retry_post)(struct window_created_retry *);
static unsigned window_manager_test_retry_destroy_count;
static CFArrayRef (*window_manager_test_application_window_list)(struct application *);
static uint32_t (*window_manager_test_ax_window_id)(AXUIElementRef);
static AXError (*window_manager_test_ax_window_id_status)(AXUIElementRef, uint32_t *);
static bool (*window_manager_test_window_observe)(struct window *, bool *);
static void (*window_manager_test_window_unobserve)(struct window *);
static AXError (*window_manager_test_set_attribute_value)(AXUIElementRef, CFStringRef, CFTypeRef);
#endif

AXError window_manager_ax_window_id_with_status(AXUIElementRef window_ref, uint32_t *window_id)
{
    if (!window_id) return kAXErrorIllegalArgument;
    *window_id = 0;
#ifdef TESTS
    if (window_manager_test_ax_window_id_status) {
        return window_manager_test_ax_window_id_status(window_ref, window_id);
    }
    if (window_manager_test_ax_window_id) {
        *window_id = window_manager_test_ax_window_id(window_ref);
        return *window_id ? kAXErrorSuccess : kAXErrorFailure;
    }
#endif
    return _AXUIElementGetWindow(window_ref, window_id);
}

uint32_t window_manager_ax_window_id(AXUIElementRef window_ref)
{
    uint32_t window_id = 0;
    (void) window_manager_ax_window_id_with_status(window_ref, &window_id);
    return window_id;
}

static AXError window_manager_set_attribute_value(AXUIElementRef element, CFStringRef attribute, CFTypeRef value)
{
#ifdef TESTS
    if (window_manager_test_set_attribute_value) return window_manager_test_set_attribute_value(element, attribute, value);
#endif
    return AXUIElementSetAttributeValue(element, attribute, value);
}

CF_RETURNS_RETAINED AXUIElementRef window_manager_copy_application_window_ref(struct application *application, uint32_t window_id)
{
    if (!application || !window_id) return NULL;
#ifdef TESTS
    CFArrayRef window_list = window_manager_test_application_window_list
                           ? window_manager_test_application_window_list(application)
                           : application_window_list(application);
#else
    CFArrayRef window_list = application_window_list(application);
#endif
    if (!window_list) return NULL;

    AXUIElementRef result = NULL;
    CFIndex count = CFArrayGetCount(window_list);
    for (CFIndex i = 0; i < count; ++i) {
        AXUIElementRef candidate = (AXUIElementRef) CFArrayGetValueAtIndex(window_list, i);
        if (window_manager_ax_window_id(candidate) == window_id) {
            result = (AXUIElementRef) CFRetain(candidate);
            break;
        }
    }
    CFRelease(window_list);
    return result;
}

bool window_manager_replace_window_ref(struct window_manager *wm, struct window *window,
                                       AXUIElementRef CF_CONSUMED window_ref)
{
    if (!wm || !window || !window_ref) {
        if (window_ref) CFRelease(window_ref);
        return false;
    }
    if (window->ref == window_ref || (window->ref && CFEqual(window->ref, window_ref))) {
        CFRelease(window_ref);
        return false;
    }

    debug("%s: %s %d\n", __FUNCTION__, window->application ? window->application->name : "<unknown>", window->id);
#ifdef TESTS
    if (window_manager_test_window_unobserve) window_manager_test_window_unobserve(window); else window_unobserve(window);
#else
    window_unobserve(window);
#endif
    /* A distinct element can reuse the same WID within one application. */
    window_clear_fullscreen_slot(window);
    if (wm == &g_window_manager) {
        layout_history_window_retired(window->id);
        window->ax_generation = ++window_manager_ax_generation;
        placement_record(window, "element_replaced", 0, 0);
    }
    if (window->ref) CFRelease(window->ref);
    window->ref = window_ref;
    window_constraints_invalidate(&window->constraints);

    bool retry = false;
#ifdef TESTS
    bool observed = window_manager_test_window_observe
                  ? window_manager_test_window_observe(window, &retry)
                  : window_observe(window, &retry);
#else
    bool observed = window_observe(window, &retry);
#endif
    if (!observed) {
        debug("%s: could not observe every notification for %s %d (retry=%d)\n",
              __FUNCTION__, window->application ? window->application->name : "<unknown>", window->id, retry);
    }
    if (window->application && window->application->adopt_attempted_window_id == window->id) {
        window->application->adopt_attempted_window_id = 0;
    }

    struct view *view = window_manager_find_managed_window(wm, window);
    if (view) space_manager_flush_tiled_window(view, window);
    return true;
}

void window_manager_invalidate_window_constraints(struct window_manager *wm)
{
    if (!wm) return;
    table_for (struct window *window, wm->window, {
        if (window) window_constraints_invalidate(&window->constraints);
    });
}

bool window_manager_refresh_window_ref(struct window_manager *wm, struct window *window)
{
    if (!wm || !window || !window->application) return false;
    AXUIElementRef fresh_ref = window_manager_copy_application_window_ref(window->application, window->id);
    return fresh_ref ? window_manager_replace_window_ref(wm, window, fresh_ref) : false;
}

struct window_created_retry *window_manager_create_window_created_retry(
    AXUIElementRef window_ref, struct application *application,
    uint64_t origin_sid, bool origin_fixed, uint8_t identity_attempt,
    bool one_shot_rules, pid_t one_shot_owner_pid, bool suppress_rule_follow)
{
#ifdef TESTS
    struct window_created_retry *retry = window_manager_test_retry_allocate(sizeof(*retry));
#else
    struct window_created_retry *retry = malloc(sizeof(*retry));
#endif
    if (!retry) return NULL;
#ifdef TESTS
    AXUIElementRef retained_ref = window_manager_test_retry_retain ? (AXUIElementRef) window_manager_test_retry_retain(window_ref) : CFRetain(window_ref);
#else
    AXUIElementRef retained_ref = CFRetain(window_ref);
#endif
    *retry = (struct window_created_retry) {
        .window_ref = retained_ref,
        .application_psn = application->psn,
        .application_pid = application->pid,
        .origin_sid = origin_sid,
        .identity_attempt = identity_attempt,
        .origin_fixed = origin_fixed,
        .one_shot_rules = one_shot_rules,
        .one_shot_owner_pid = one_shot_owner_pid,
        .suppress_rule_follow = suppress_rule_follow
    };
    return retry;
}

void window_manager_release_window_created_ref(AXUIElementRef window_ref)
{
    if (!window_ref) return;
#ifdef TESTS
    if (window_manager_test_retry_release) window_manager_test_retry_release(window_ref);
    else CFRelease(window_ref);
#else
    // Callers pass the conditionally retained reference returned by the
    // create-and-add retry contract; suppress the analyzer's +0 assumption.
    [[clang::suppress]] {
        CFRelease(window_ref);
    }
#endif
}

void window_manager_destroy_window_created_retry(struct window_created_retry *retry)
{
    if (!retry) return;
#ifdef TESTS
    ++window_manager_test_retry_destroy_count;
#endif
    if (retry->window_ref) {
#ifdef TESTS
        if (window_manager_test_retry_release) window_manager_test_retry_release(retry->window_ref); else CFRelease(retry->window_ref);
#else
        CFRelease(retry->window_ref);
#endif
    }
    free(retry);
}

bool window_manager_schedule_window_created_retry(
    AXUIElementRef window_ref, struct application *application,
    uint64_t origin_sid, bool origin_fixed, uint8_t identity_attempt, uint64_t delay_ms,
    bool one_shot_rules, pid_t one_shot_owner_pid, bool suppress_rule_follow)
{
    struct window_created_retry *retry = window_manager_create_window_created_retry(
        window_ref, application, origin_sid, origin_fixed, identity_attempt,
        one_shot_rules, one_shot_owner_pid, suppress_rule_follow);
    if (!retry) return false;
#ifdef TESTS
    if (window_manager_test_retry_post) {
        bool accepted = window_manager_test_retry_post(retry);
        if (!accepted) window_manager_destroy_window_created_retry(retry);
        return accepted;
    }
#endif
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, delay_ms * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        /* event_loop_try_post consumes the event context on every outcome. */
        (void) event_loop_try_post(&g_event_loop, WINDOW_CREATED_RETRY, retry, 0);
    });
    return true;
}

struct application *window_manager_resolve_window_created_retry(struct window_manager *wm, struct window_created_retry *retry)
{
    struct application *application = window_manager_find_application(wm, retry->application_pid);
    if (!application || !psn_equals(&application->psn, &retry->application_psn)) return NULL;
    return application;
}

pid_t window_manager_window_created_retry_owner(struct application *application, struct window_created_retry *retry)
{
    return application->launch_refresh && retry->one_shot_owner_pid == application->pid &&
           psn_equals(&retry->application_psn, &application->psn)
         ? retry->one_shot_owner_pid : 0;
}

bool window_manager_window_created_retry_uses_one_shots(struct application *application, struct window_created_retry *retry)
{
    return retry->one_shot_owner_pid ? window_manager_window_created_retry_owner(application, retry) != 0 : retry->one_shot_rules;
}

static struct window *window_manager_create_and_add_window_with_server_record(
    struct space_manager *sm, struct window_manager *wm, struct application *application,
    AXUIElementRef window_ref, uint32_t window_id,
    const struct window_server_window_record *server_record,
    bool one_shot_rules, pid_t one_shot_owner_pid, bool suppress_rule_follow, bool *retry)
{
    if (retry) *retry = false;
    if (one_shot_rules && !rule_retry_pending_one_shots()) {
        if (retry) {
            *retry = true;
        } else {
#ifdef TESTS
            if (window_manager_test_retry_release) window_manager_test_retry_release(window_ref); else CFRelease(window_ref);
#else
            CFRelease(window_ref);
#endif
        }
        return NULL;
    }
#ifdef TESTS
    bool test_rule_window = window_manager_test_rule_window != NULL;
    struct window *window = test_rule_window ? window_manager_test_rule_window
                                             : window_create_with_server_record(application, window_ref,
                                                                                window_id, server_record);
    if (!window) return NULL;
    if (test_rule_window) {
        window->application = application;
        window->ref = window_ref;
        window->id = window_id;
        window->id_ptr = &window->id;
        window->is_root = true;
    }
    char *window_title = test_rule_window ? "Retry" : window_title_ts(window);
    char *window_role = test_rule_window ? "AXWindow" : window_role_ts(window);
    char *window_subrole = test_rule_window ? "AXStandardWindow" : window_subrole_ts(window);
#else
    struct window *window = window_create_with_server_record(application, window_ref,
                                                             window_id, server_record);
    if (!window) return NULL;
    char *window_title = window_title_ts(window);
    char *window_role = window_role_ts(window);
    char *window_subrole = window_subrole_ts(window);
#endif
    // Keep document names and URLs out of diagnostics; rules still use the title below.
    debug("%s:%d %s (%s:%s:%d)\n", __FUNCTION__, window->id, window->application->name, window_role, window_subrole, window->is_root);

#ifdef TESTS
    if (!test_rule_window && window_is_unknown(window)) {
#else
    if (window_is_unknown(window)) {
#endif
        debug("%s: ignoring AXUnknown window %s %d\n", __FUNCTION__, window->application->name, window->id);
        window_manager_remove_lost_focused_event(wm, window->id);
        window_destroy(window);
        return NULL;
    }

    //
    // NOTE(asmvik): Attempt to track **all** windows.
    //

#ifdef TESTS
    bool observed = test_rule_window
                  ? (window_manager_test_window_observe
                     ? window_manager_test_window_observe(window, retry) : true)
                  : window_observe(window, retry);
    if (!observed) {
#else
    if (!window_observe(window, retry)) {
#endif
        debug("%s: could not observe %s %d\n", __FUNCTION__, window->application->name, window->id);
        window_manager_remove_lost_focused_event(wm, window->id);
#ifdef TESTS
        if (window_manager_test_window_unobserve) window_manager_test_window_unobserve(window);
        else window_unobserve(window);
#else
        window_unobserve(window);
#endif
        if (retry && *retry) {
#ifdef TESTS
            if (window_manager_test_retry_retain) window_manager_test_retry_retain(window_ref); else CFRetain(window_ref);
#else
            CFRetain(window_ref);
#endif
        }
        window_destroy(window);
        return NULL;
    }

    if (!window_manager_add_window(wm, window)) {
        window_manager_remove_lost_focused_event(wm, window->id);
#ifdef TESTS
        if (window_manager_test_window_unobserve) window_manager_test_window_unobserve(window);
        else window_unobserve(window);
#else
        window_unobserve(window);
#endif
        window_destroy(window);
        return NULL;
    }

#ifdef TESTS
    if (!test_rule_window && window_manager_find_lost_focused_event(wm, window->id)) {
#else
    if (window_manager_find_lost_focused_event(wm, window->id)) {
#endif
        event_loop_post(&g_event_loop, WINDOW_FOCUSED, (void *)(intptr_t) window->id, 0);
        window_manager_remove_lost_focused_event(wm, window->id);
    }

    //
    // NOTE(asmvik): However, only **root windows** are eligible for management.
    //

    if (window->is_root) {

        //
        // NOTE(asmvik): A lot of windows misreport their accessibility role, so we allow the user
        // to specify rules to make sure that we do in fact manage these windows properly.
        //
        // This part of the rule must be applied at this stage (prior to other rule properties), and if
        // no such rule matches this window, it will be ignored if it does not have a role of kAXWindowRole.
        //

        window_manager_apply_manage_rules_to_window(sm, wm, window, window_title, window_role, window_subrole, one_shot_rules, one_shot_owner_pid);

#ifdef TESTS
        if (test_rule_window) {
            window->is_eligible = true;
            window->initial_rule_space_id = window_manager_apply_rules_to_window_with_context(
                sm, wm, window, window_title, window_role, window_subrole,
                one_shot_rules, one_shot_owner_pid, suppress_rule_follow);
            goto out;
        }
#endif
        if (window_manager_is_window_eligible(window)) {
            window->is_eligible = true;
            window->initial_rule_space_id = window_manager_apply_rules_to_window_with_context(
                sm, wm, window, window_title, window_role, window_subrole,
                one_shot_rules, one_shot_owner_pid, suppress_rule_follow);
            window_manager_purify_window(wm, window);
            window_manager_set_window_opacity(wm, window, wm->normal_window_opacity);

            if (application->is_hidden)                              goto out;
            if (window_check_flag(window, WINDOW_MINIMIZE))          goto out;
            if (window_check_flag(window, WINDOW_FULLSCREEN))        goto out;
            if (window_check_rule_flag(window, WINDOW_RULE_MANAGED)) goto out;

            if (window_check_rule_flag(window, WINDOW_RULE_FULLSCREEN)) {
                window_clear_rule_flag(window, WINDOW_RULE_FULLSCREEN);
                goto out;
            }

            if (window_is_sticky(window->id) ||
                !window_can_move(window) ||
                !window_is_standard(window) ||
                !window_level_is_standard(window) ||
                (!window_can_resize(window) && window_is_undersized(window))) {
                window_set_flag(window, WINDOW_FLOAT);
            } else {
                window_manager_apply_manage_default_to_new_window(wm, window);
            }
        } else {
            debug("%s ignoring incorrectly marked window %s %d\n", __FUNCTION__, window->application->name, window->id);
            window_set_flag(window, WINDOW_FLOAT);

            //
            // NOTE(asmvik): Print window information when debug_output is enabled.
            // Useful for identifying and creating rules if this window should in fact be managed.
            //

            if (g_verbose) {
                fprintf(stdout, "window info: \n");
                window_serialize(stdout, window, 0);
                fprintf(stdout, "\n");
            }
        }
    } else {
        debug("%s ignoring child window %s %d\n", __FUNCTION__, window->application->name, window->id);
        window_set_flag(window, WINDOW_FLOAT);

        //
        // NOTE(asmvik): Print window information when debug_output is enabled.
        //

        if (g_verbose) {
            fprintf(stdout, "window info: \n");
            window_serialize(stdout, window, 0);
            fprintf(stdout, "\n");
        }
    }

out:
    if (one_shot_owner_pid) rule_cleanup_consumed_one_shots(application);
    return window;
}

struct window *window_manager_create_and_add_window(struct space_manager *sm, struct window_manager *wm,
                                                    struct application *application, AXUIElementRef window_ref,
                                                    uint32_t window_id, bool one_shot_rules,
                                                    pid_t one_shot_owner_pid, bool suppress_rule_follow, bool *retry)
{
    return window_manager_create_and_add_window_with_server_record(
        sm, wm, application, window_ref, window_id, NULL,
        one_shot_rules, one_shot_owner_pid, suppress_rule_follow, retry);
}

void window_manager_capture_window_origin(uint64_t *sid, bool *fixed)
{
    if (!sid || !fixed) return;
    *sid = 0;
    *fixed = false;
    if (g_window_manager.window_origin_mode == WINDOW_ORIGIN_FOCUSED) {
        *sid = g_space_manager.current_space_id;
    } else if (g_window_manager.window_origin_mode == WINDOW_ORIGIN_CURSOR) {
        *sid = space_manager_cursor_space();
    }
    *fixed = *sid != 0;
}

bool window_manager_request_application_refresh(struct window_manager *wm,
                                                struct application *application);

struct window **window_manager_add_application_windows(struct space_manager *sm, struct window_manager *wm, struct application *application, int *count)
{
    *count = 0;
    struct window **list = NULL;
    bool capture_ok = true;
    application->launch_refresh = true;
    if (!rule_retry_pending_one_shots() || !rule_reserve_one_shots(application)) {
        window_manager_request_application_refresh(wm, application);
        return NULL;
    }
#ifdef TESTS
    CFArrayRef window_list = window_manager_test_application_window_list
                           ? window_manager_test_application_window_list(application)
                           : application_window_list(application);
#else
    CFArrayRef window_list = application_window_list(application);
#endif

    if (window_list) {
        uint64_t origin_sid = 0;
        bool origin_fixed = false;
        window_manager_capture_window_origin(&origin_sid, &origin_fixed);
        int window_count = (int) CFArrayGetCount(window_list);
        for (int i = 0; i < window_count; ++i) {
            AXUIElementRef window_ref = CFArrayGetValueAtIndex(window_list, i);
            uint32_t window_id = window_manager_ax_window_id(window_ref);
            if (!window_id || window_manager_find_window(wm, window_id)) continue;

            bool retry = false;
            AXUIElementRef owned_window_ref = (AXUIElementRef) CFRetain(window_ref);
            struct window *window = window_manager_create_and_add_window(sm, wm, application, owned_window_ref, window_id, true,
                                                                          application->pid, application->initial_window_inventory, &retry);
            if (window) {
                if (capture_ok && !buf_try_push(list, window)) {
                    capture_ok = false;
                    buf_free(list);
                    list = NULL;
                }
            } else if (retry) {
                if (!window_manager_schedule_window_created_retry(
                        owned_window_ref, application, origin_sid, origin_fixed, 0, 100,
                        true, application->pid, application->initial_window_inventory)) {
                    window_manager_request_application_refresh(wm, application);
                }
                // create-and-add conditionally returns this retained reference to
                // the retry path; the analyzer cannot model that ownership result.
                [[clang::suppress]] {
                    window_manager_release_window_created_ref(owned_window_ref);
                }
            }
        }
        CFRelease(window_list);
    }

    bool inventory_ok = capture_ok && window_manager_add_existing_application_windows(
        sm, wm, application, -1, &list, count);
    if (!capture_ok || !inventory_ok) {
        buf_free(list);
        *count = 0;
        (void)window_manager_request_application_refresh(wm, application);
        return NULL;
    }
    *count = buf_len(list);
    return list;
}

#ifdef TESTS
static bool (*window_manager_test_existing_application_window_list)(
    struct application *, uint32_t **, int *, struct window_server_snapshot **);
static AXUIElementRef (*window_manager_test_remote_token)(CFDataRef);
static AXError (*window_manager_test_copy_role)(AXUIElementRef, CFTypeRef *);
static bool (*window_manager_test_role_is_window)(CFTypeRef);
static uint32_t (*window_manager_test_ax_window_id)(AXUIElementRef);
static void (*window_manager_test_cf_release)(CFTypeRef);
static struct window *(*window_manager_test_create_window)(
    struct space_manager *, struct window_manager *, struct application *, AXUIElementRef,
    uint32_t, const struct window_server_window_record *, bool, pid_t);
#endif

static bool window_manager_existing_application_window_list_with_snapshot(
    struct application *application, uint32_t **window_list, int *window_count,
    struct window_server_snapshot **snapshot_out)
{
    *window_list = NULL;
    *window_count = 0;
    if (snapshot_out) *snapshot_out = NULL;

    bool inventory_succeeded = false;
    struct window_server_snapshot *snapshot = NULL;
#ifdef TESTS
    if (window_manager_test_existing_application_window_list) {
        inventory_succeeded = window_manager_test_existing_application_window_list(
            application, window_list, window_count, &snapshot);
    } else
#endif
    {
        int display_count;
        uint32_t *display_list = display_manager_active_display_list(&display_count);
        if (!display_list) return false;

        int space_count = 0;
        uint64_t *space_list = NULL;

        for (int i = 0; i < display_count; ++i) {
            int count;
            uint64_t *list = display_space_list(display_list[i], &count);
            if (!list) return false;

            //
            // NOTE(asmvik): display_space_list(..) uses a linear allocator,
            // and so we only need to track the beginning of the first list along
            // with the total number of windows that have been allocated.
            //

            if (!space_list) space_list = list;
            space_count += count;
        }

        if (!space_list) return display_count == 0;
        *window_list = space_window_list_for_connection_with_snapshot(
            space_list, space_count, application ? application->connection : 0,
            window_count, true, &inventory_succeeded, &snapshot);
    }

    if (!inventory_succeeded || *window_count < 0 || (*window_count > 0 && !*window_list)) goto fail;
    if (*window_count > 0) {
        if (!snapshot) goto fail;
        for (int i = 0; i < *window_count; ++i) {
            if (!window_server_snapshot_find(snapshot, (*window_list)[i])) goto fail;
        }
    }

    if (snapshot_out) {
        *snapshot_out = snapshot;
    } else {
        window_server_snapshot_destroy(snapshot);
    }
    return true;

fail:
    window_server_snapshot_destroy(snapshot);
    *window_list = NULL;
    *window_count = 0;
    return false;
}

static bool window_manager_existing_application_window_list_with_status(
    struct application *application, uint32_t **window_list, int *window_count)
{
    return window_manager_existing_application_window_list_with_snapshot(
        application, window_list, window_count, NULL);
}

static bool window_manager_window_list_is_resolved(struct window_manager *wm, uint32_t *window_list, int window_count)
{
    for (int i = 0; i < window_count; ++i) {
        if (!window_manager_find_window(wm, window_list[i])) return false;
    }
    return true;
}

bool window_manager_request_application_refresh(struct window_manager *wm, struct application *application)
{
    for (int i = 0; i < buf_len(wm->applications_to_refresh); ++i) {
        if (wm->applications_to_refresh[i] == application) return true;
    }
    return buf_try_push(wm->applications_to_refresh, application);
}

bool window_manager_remove_application_refresh(struct window_manager *wm, struct application *application)
{
    for (int i = 0; i < buf_len(wm->applications_to_refresh); ++i) {
        if (wm->applications_to_refresh[i] == application) {
            int old_count = buf_len(wm->applications_to_refresh);
            int cursor = old_count ? wm->application_refresh_cursor % old_count : 0;
            if (cursor < 0) cursor += old_count;
            int old_final = old_count - 1;
            buf_del(wm->applications_to_refresh, i);
            int count = buf_len(wm->applications_to_refresh);
            if (!count) {
                wm->application_refresh_cursor = 0;
            } else if (cursor == i || cursor == old_final) {
                wm->application_refresh_cursor = i % count;
            } else {
                wm->application_refresh_cursor = cursor % count;
            }
            return true;
        }
    }
    return false;
}

static int window_manager_inactive_probe_budget;

void window_manager_begin_inactive_probe_pass(int budget)
{
    window_manager_inactive_probe_budget = max(0, budget);
}

int window_manager_inactive_probe_budget_remaining(void)
{
    return window_manager_inactive_probe_budget;
}

bool window_manager_add_existing_application_windows(struct space_manager *sm, struct window_manager *wm, struct application *application, int refresh_index, struct window ***created_windows, int *created_count)
{
    if (refresh_index == -1) window_manager_begin_inactive_probe_pass(4096);
    bool result = false;
    bool capture_ok = true;
    if (created_count) *created_count = 0;
    if (application->launch_refresh && !rule_retry_pending_one_shots()) {
        window_manager_request_application_refresh(wm, application);
        return false;
    }
    bool one_shot_rules = application->launch_refresh;
    pid_t one_shot_owner_pid = one_shot_rules ? application->pid : 0;

    int global_window_count;
    uint32_t *global_window_list;
    struct window_server_snapshot *window_server_snapshot = NULL;
    if (!window_manager_existing_application_window_list_with_snapshot(
            application, &global_window_list, &global_window_count, &window_server_snapshot)) {
        window_manager_request_application_refresh(wm, application);
        return false;
    }

#ifdef TESTS
    CFArrayRef window_list_ref = window_manager_test_application_window_list ? window_manager_test_application_window_list(application) : application_window_list(application);
#else
    CFArrayRef window_list_ref = application_window_list(application);
#endif
    int window_count = window_list_ref ? (int) CFArrayGetCount(window_list_ref) : 0;

    for (int i = 0; i < window_count; ++i) {
        AXUIElementRef window_ref = CFArrayGetValueAtIndex(window_list_ref, i);
        uint32_t window_id = window_manager_ax_window_id(window_ref);

        //
        // @cleanup
        //
        // :Workaround
        //
        // NOTE(asmvik): The AX API appears to always include a single element for Finder that returns an empty window id.
        // This is likely the desktop window. Other similar cases should be ignored.
        //

        if (!window_id) continue;

        if (!window_manager_find_window(wm, window_id)) {
            const struct window_server_window_record *server_record =
                window_server_snapshot_find(window_server_snapshot, window_id);
            struct window *window = window_manager_create_and_add_window_with_server_record(
                sm, wm, application, CFRetain(window_ref), window_id, server_record,
                one_shot_rules, one_shot_owner_pid, application->initial_window_inventory, NULL);
            if (window && created_windows && capture_ok &&
                !buf_try_push(*created_windows, window)) capture_ok = false;
        }
    }

    if (!window_manager_window_list_is_resolved(wm, global_window_list, global_window_count)) {
            bool missing_window = false;
            bool probe_list_ok = true;
            uint32_t *app_window_list = NULL;

            int probe_role_count = 0;
            int probe_window_count = 0;
            uint64_t probe_last_window_element_id = 0;

            for (int i = 0; i < global_window_count; ++i) {
                struct window *window = window_manager_find_window(wm, global_window_list[i]);
                if (!window) {
                    missing_window = true;
                    if (!ts_buf_try_push(app_window_list, global_window_list[i])) {
                        probe_list_ok = false;
                        break;
                    }
                }
            }

            if (missing_window && probe_list_ok) {
                debug("%s: %s has %d windows that are not yet resolved, attempting workaround\n", __FUNCTION__, application->name, ts_buf_len(app_window_list));

                //
                // NOTE(asmvik): MacOS API does not return AXUIElementRef of windows on inactive spaces.
                // However, we can just brute-force the element_id and create the AXUIElementRef ourselves.
                //
                // :Attribution
                // https://github.com/decodism
                // https://github.com/lwouis/alt-tab-macos/issues/1324#issuecomment-2631035482
                //

                CFMutableDataRef data_ref = CFDataCreateMutable(NULL, 0x14);
                if (!data_ref) goto probe_complete;
                CFDataIncreaseLength(data_ref, 0x14);

                uint8_t *data = CFDataGetMutableBytePtr(data_ref);
                *(uint32_t *) (data + 0x0) = application->pid;
                *(uint32_t *) (data + 0x8) = 0x636f636f;

                enum { INACTIVE_WINDOW_PROBE_LIMIT = 0x7fff };
                while (window_manager_inactive_probe_budget > 0) {
                    --window_manager_inactive_probe_budget;
                    int app_window_list_len = ts_buf_len(app_window_list);
                    if (app_window_list_len == 0) break;

                    uint64_t element_id = application->inactive_probe_cursor;
                    application->inactive_probe_cursor = (application->inactive_probe_cursor + 1) % INACTIVE_WINDOW_PROBE_LIMIT;
                    memcpy(data+0xc, &element_id, sizeof(uint64_t));
#ifdef TESTS
                    AXUIElementRef element_ref = window_manager_test_remote_token ? window_manager_test_remote_token(data_ref) : _AXUIElementCreateWithRemoteToken(data_ref);
#else
                    AXUIElementRef element_ref = _AXUIElementCreateWithRemoteToken(data_ref);
#endif
                    if (!element_ref) continue;
                    bool element_consumed = false;

                    CFTypeRef role = NULL;
#ifdef TESTS
                    if (window_manager_test_copy_role) window_manager_test_copy_role(element_ref, &role);
                    else AXUIElementCopyAttributeValue(element_ref, kAXRoleAttribute, &role);
#else
                    AXUIElementCopyAttributeValue(element_ref, kAXRoleAttribute, &role);
#endif

                    if (role) {
                        ++probe_role_count;
#ifdef TESTS
                        bool role_is_window = window_manager_test_role_is_window ? window_manager_test_role_is_window(role) : CFEqual(role, kAXWindowRole);
#else
                        bool role_is_window = CFEqual(role, kAXWindowRole);
#endif
                        if (role_is_window) {
#ifdef TESTS
                            uint32_t element_wid = window_manager_test_ax_window_id ? window_manager_test_ax_window_id(element_ref) : ax_window_id(element_ref);
#else
                            uint32_t element_wid = ax_window_id(element_ref);
#endif
                            bool matched = false;

                            ++probe_window_count;
                            probe_last_window_element_id = element_id;
                            debug("%s: probe %s element_id=%llu wid=%d\n", __FUNCTION__, application->name, element_id, element_wid);

                            int match_index = -1;
                            if (element_wid != 0) {
                                for (int i = 0; i < app_window_list_len; ++i) {
                                    if (app_window_list[i] == element_wid) {
                                        matched = true;
                                        match_index = i;
                                        break;
                                    }
                                }
                            }

                            if (matched) {
                                element_consumed = true;
#ifdef TESTS
                                const struct window_server_window_record *server_record =
                                    window_server_snapshot_find(window_server_snapshot, element_wid);
                                struct window *window = window_manager_test_create_window ?
                                    window_manager_test_create_window(sm, wm, application, element_ref, element_wid,
                                                                      server_record, one_shot_rules, one_shot_owner_pid) :
                                    window_manager_create_and_add_window_with_server_record(
                                        sm, wm, application, element_ref, element_wid, server_record,
                                        one_shot_rules, one_shot_owner_pid, application->initial_window_inventory, NULL);
#else
                                const struct window_server_window_record *server_record =
                                    window_server_snapshot_find(window_server_snapshot, element_wid);
                                struct window *window = window_manager_create_and_add_window_with_server_record(
                                    sm, wm, application, element_ref, element_wid, server_record,
                                    one_shot_rules, one_shot_owner_pid, application->initial_window_inventory, NULL);
#endif
                                if (window) {
                                    if (created_windows && capture_ok &&
                                        !buf_try_push(*created_windows, window)) capture_ok = false;
                                    ts_buf_del(app_window_list, match_index);
                                }
                            }
                        }

#ifdef TESTS
                        if (window_manager_test_cf_release) window_manager_test_cf_release(role); else CFRelease(role);
#else
                        CFRelease(role);
#endif
                    }
                    if (!element_consumed) {
#ifdef TESTS
                        if (window_manager_test_cf_release) window_manager_test_cf_release(element_ref); else CFRelease(element_ref);
#else
                        CFRelease(element_ref);
#endif
                    }
                }

                CFRelease(data_ref);
            }

probe_complete:
            if (!probe_list_ok) {
                debug("%s: could not allocate inactive-window probe storage for %s\n",
                      __FUNCTION__, application->name);
                (void)window_manager_request_application_refresh(wm, application);
            } else if (ts_buf_len(app_window_list) > 0) {
                debug("%s: workaround failed to resolve all windows for %s (probed roles=%d windows=%d last_window_element_id=%llu unresolved=%d)\n",
                      __FUNCTION__, application->name, probe_role_count, probe_window_count, probe_last_window_element_id, ts_buf_len(app_window_list));
                for (int i = 0; i < ts_buf_len(app_window_list); ++i) {
                    debug("%s:   unresolved wid=%d for %s\n", __FUNCTION__, app_window_list[i], application->name);
                }
                window_manager_request_application_refresh(wm, application);
            } else {
                debug("%s: workaround resolved all windows for %s\n", __FUNCTION__, application->name);
            }
    }

    bool fully_resolved = capture_ok &&
                          window_manager_window_list_is_resolved(wm, global_window_list, global_window_count);
    bool finalization_ok = !fully_resolved || !application->launch_refresh ||
                           rule_finalize_one_shots(application);
    if (fully_resolved && finalization_ok && refresh_index != -1 &&
        refresh_index < buf_len(wm->applications_to_refresh) &&
        wm->applications_to_refresh[refresh_index] == application) {
        debug("%s: all windows for %s are now resolved\n", __FUNCTION__, application->name);
        result = window_manager_remove_application_refresh(wm, application);
    }

    if (window_list_ref) CFRelease(window_list_ref);
    window_server_snapshot_destroy(window_server_snapshot);
    if (!capture_ok && created_windows) {
        buf_free(*created_windows);
        *created_windows = NULL;
        (void)window_manager_request_application_refresh(wm, application);
    }
    if (created_count && created_windows) *created_count = buf_len(*created_windows);
    if (fully_resolved && finalization_ok) {
        application->inactive_probe_cursor = 0;
        application->launch_refresh = false;
        // Future windows use ordinary rule-follow behavior after startup inventory converges.
        application->initial_window_inventory = false;
    } else if (fully_resolved) {
        window_manager_request_application_refresh(wm, application);
    }

    return result || (refresh_index == -1 && fully_resolved && finalization_ok);
}

enum window_op_error window_manager_set_window_insertion(struct space_manager *sm, struct window *window, int direction)
{
    TIME_FUNCTION;

    if (!sm || !window) return WINDOW_OP_ERROR_INVALID_SRC_VIEW;
    uint64_t sid = window_space(window->id);
    struct view *view = space_manager_find_view(sm, sid);
    if (!view || view->layout != VIEW_BSP) return WINDOW_OP_ERROR_INVALID_SRC_VIEW;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node) return WINDOW_OP_ERROR_INVALID_SRC_NODE;

    struct layout_history_image before;
    layout_history_begin(&g_window_manager, sm == &g_space_manager ? view : NULL, &before);
    if (view->insertion_point && view->insertion_point != window->id) {
        struct window_node *insert_node = view_find_window_node(view, view->insertion_point);
        if (insert_node) {
            insert_feedback_destroy(insert_node);
            insert_node->split = SPLIT_NONE;
            insert_node->child = CHILD_NONE;
            insert_node->insert_dir = 0;
        }
    }

    if (direction == node->insert_dir) {
        insert_feedback_destroy(node);
        node->split = SPLIT_NONE;
        node->child = CHILD_NONE;
        node->insert_dir = 0;
        view->insertion_point = 0;
        if (sm == &g_space_manager) layout_history_record(&g_window_manager, view, &before);
        return WINDOW_OP_ERROR_SUCCESS;
    }

    if (direction == DIR_NORTH) {
        node->split = SPLIT_X;
        node->child = CHILD_FIRST;
    } else if (direction == DIR_EAST) {
        node->split = SPLIT_Y;
        node->child = CHILD_SECOND;
    } else if (direction == DIR_SOUTH) {
        node->split = SPLIT_X;
        node->child = CHILD_SECOND;
    } else if (direction == DIR_WEST) {
        node->split = SPLIT_Y;
        node->child = CHILD_FIRST;
    }

    node->insert_dir = direction;
    view->insertion_point = node->window_order[0];
    insert_feedback_show(node);
    if (sm == &g_space_manager) layout_history_record(&g_window_manager, view, &before);

    return WINDOW_OP_ERROR_SUCCESS;
}

#ifdef TESTS
static bool (*window_manager_test_order_window)(uint32_t, int, uint32_t);
#endif

enum window_op_error window_manager_stack_window(struct space_manager *sm, struct window_manager *wm, struct window *a, struct window *b)
{
    TIME_FUNCTION;

    if (!sm || !wm || !a) return WINDOW_OP_ERROR_INVALID_SRC_NODE;
    if (!b) return WINDOW_OP_ERROR_INVALID_DST_NODE;
    if (a->id == b->id) return WINDOW_OP_ERROR_SAME_WINDOW;

    struct view *a_view = window_manager_find_managed_window(wm, a);
    if (!a_view) return WINDOW_OP_ERROR_INVALID_SRC_NODE;

    struct window_node *a_node = view_find_window_node(a_view, a->id);
    if (!a_node) return WINDOW_OP_ERROR_INVALID_SRC_NODE;
    if (view_layout_is_tracks(a_view->layout)) return WINDOW_OP_ERROR_TRACK_STACK;
    if (a_node->window_count >= NODE_MAX_WINDOW_COUNT) return WINDOW_OP_ERROR_MAX_STACK;

    struct view *b_view = window_manager_find_managed_window(wm, b);
    if (!b_view && window_check_flag(b, WINDOW_FLOAT) && !window_manager_is_window_eligible(b)) {
        return WINDOW_OP_ERROR_INVALID_SRC_NODE;
    }
    struct layout_history_image before;
    layout_history_begin(wm, a_view == b_view ? a_view : NULL, &before);
    bool reserved_mapping = !b_view;
    if (reserved_mapping && !table_try_add(&wm->managed_window, &b->id, a_view)) return WINDOW_OP_ERROR_INVALID_OPERATION;
    if (b_view) {
        space_manager_untile_window(b_view, b);
        window_manager_purify_window(wm, b);
    } else if (window_check_flag(b, WINDOW_FLOAT)) {
        window_clear_flag(b, WINDOW_FLOAT);
        if (window_check_flag(b, WINDOW_STICKY)) window_manager_make_window_sticky(sm, wm, b, false);
    }

    a_node = view_find_window_node(a_view, a->id);
    if (!a_node) return WINDOW_OP_ERROR_INVALID_SRC_NODE;
    if (a_node->window_count >= NODE_MAX_WINDOW_COUNT) return WINDOW_OP_ERROR_MAX_STACK;
    if (!view_stack_window_node(a_node, b)) return WINDOW_OP_ERROR_MAX_STACK;

    if (!window_manager_add_managed_window(wm, b, a_view)) {
        if (reserved_mapping) table_remove(&wm->managed_window, &b->id);
        return WINDOW_OP_ERROR_INVALID_OPERATION;
    }
    if (reserved_mapping && wm == &g_window_manager && declarative_installed_has_scaffold()) {
        declarative_configuration_request_reconcile();
    }
    window_manager_adjust_layer(b, LAYER_BELOW);
#ifdef TESTS
    if (window_manager_test_order_window) {
        window_manager_test_order_window(b->id, 1, a_node->window_order[1]);
    } else
#endif
    scripting_addition_order_window(b->id, 1, a_node->window_order[1]);

    if (view_layout_is_accordion(a_view->layout)) {
        view_update(a_view);
        view_flush(a_view);
    } else {
        struct area area = a_node->zoom ? a_node->zoom->area : a_node->area;
        window_manager_animate_window((struct window_capture) { b, area.x, area.y, area.w, area.h });
    }
    layout_history_record(wm, a_view, &before);
    return WINDOW_OP_ERROR_SUCCESS;
}

enum window_op_error window_manager_warp_window(struct space_manager *sm, struct window_manager *wm, struct window *a, struct window *b)
{
    TIME_FUNCTION;

    if (!sm || !wm || !a) return WINDOW_OP_ERROR_INVALID_SRC_VIEW;
    if (!b) return WINDOW_OP_ERROR_INVALID_DST_VIEW;
    if (a->id == b->id) return WINDOW_OP_ERROR_SAME_WINDOW;

    uint64_t a_sid = window_space(a->id);
    struct view *a_view = space_manager_find_view(sm, a_sid);
    if (!a_view || a_view->layout != VIEW_BSP) return WINDOW_OP_ERROR_INVALID_SRC_VIEW;

    uint64_t b_sid = window_space(b->id);
    struct view *b_view = space_manager_find_view(sm, b_sid);
    if (!b_view || b_view->layout != VIEW_BSP) return WINDOW_OP_ERROR_INVALID_DST_VIEW;

    struct window_node *a_node = view_find_window_node(a_view, a->id);
    if (!a_node) return WINDOW_OP_ERROR_INVALID_SRC_NODE;
    if (window_manager_find_managed_window(wm, a) != a_view) return WINDOW_OP_ERROR_INVALID_OPERATION;

    struct window_node *b_node = view_find_window_node(b_view, b->id);
    if (!b_node) return WINDOW_OP_ERROR_INVALID_DST_NODE;

    if (a_node == b_node) return WINDOW_OP_ERROR_SAME_STACK;
    if (b_node->insert_dir == STACK && b_node->window_count >= NODE_MAX_WINDOW_COUNT) return WINDOW_OP_ERROR_MAX_STACK;

    struct layout_history_image before;
    layout_history_begin(wm, a_view == b_view ? a_view : NULL, &before);
    if (a_node->parent && b_node->parent &&
        a_node->parent == b_node->parent &&
        a_node->window_count == 1) {
        if (window_node_contains_window(b_node, b_view->insertion_point)) {
            struct view_insertion_plan plan;
            if (!view_prepare_window_node_insertion(b_view, a, b->id, &plan)) return WINDOW_OP_ERROR_INVALID_OPERATION;
            b_node->parent->split = b_node->split;
            b_node->parent->child = b_node->child;

            view_remove_window_node(a_view, a);
            struct window_node *a_node_add = view_commit_window_node_insertion(b_view, a, b->id, &plan);
            view_abort_window_node_insertion(&plan);
            if (!a_node_add || !window_manager_add_managed_window(wm, a, b_view)) return WINDOW_OP_ERROR_INVALID_OPERATION;

            struct window_capture *window_list = NULL;
            window_node_capture_windows(a_node_add, &window_list);
            window_manager_animate_window_list(window_list, ts_buf_len(window_list));
        } else {
            if (window_node_contains_window(a_node, a_view->insertion_point)) {
                a_view->insertion_point = b->id;
            }

            window_node_swap_window_list(a_node, b_node);

            struct window_capture *window_list = NULL;
            window_node_capture_windows(a_node, &window_list);
            window_node_capture_windows(b_node, &window_list);
            window_manager_animate_window_list(window_list, ts_buf_len(window_list));
        }
    } else {
        struct view_insertion_plan plan;
        if (!view_prepare_window_node_insertion(b_view, a, b->id, &plan)) return WINDOW_OP_ERROR_INVALID_OPERATION;
        if (a_view->sid == b_view->sid) {

            //
            // :NaturalWarp
            //
            // NOTE(asmvik): Precalculate both target areas and select the one that has the closest distance to the source area.
            // This allows the warp to feel more natural in terms of where the window is placed on screen, however, this is only utilized
            // for warp operations where both operands belong to the same space. There may be a better system to handle this if/when multiple
            // monitors should be supported.
            //

            struct area cf, cs;
            area_make_pair(window_node_get_split(b_view, b_node), window_node_get_gap(b_view), window_node_get_ratio(b_view, b_node), &b_node->area, &cf, &cs);

            CGPoint ca = { (int)(0.5f + a_node->area.x + a_node->area.w / 2.0f), (int)(0.5f + a_node->area.y + a_node->area.h / 2.0f) };
            float dcf = powf((ca.x - (int)(0.5f + cf.x + cf.w / 2.0f)), 2.0f) + powf((ca.y - (int)(0.5f + cf.y + cf.h / 2.0f)), 2.0f);
            float dcs = powf((ca.x - (int)(0.5f + cs.x + cs.w / 2.0f)), 2.0f) + powf((ca.y - (int)(0.5f + cs.y + cs.h / 2.0f)), 2.0f);

            if (dcf < dcs) {
                b_node->child = CHILD_FIRST;
            } else if (dcf > dcs) {
                b_node->child = CHILD_SECOND;
            } else {
                b_node->child = window_node_is_left_child(a_node) ? CHILD_FIRST : CHILD_SECOND;
            }

            struct window_node *a_node_rm = view_remove_window_node(a_view, a);
            struct window_node *a_node_add = view_commit_window_node_insertion(b_view, a, b->id, &plan);
            view_abort_window_node_insertion(&plan);
            if (!a_node_add) return WINDOW_OP_ERROR_INVALID_OPERATION;

            struct window_capture *window_list = NULL;
            if (a_node_rm) {
                window_node_capture_windows(a_node_rm, &window_list);
            }

            if (a_node_rm != a_node_add && a_node_rm != a_node_add->parent) {
                window_node_capture_windows(a_node_add, &window_list);
            }

            window_manager_animate_window_list(window_list, ts_buf_len(window_list));
        } else {
            if (!space_manager_move_window_to_space(b_view->sid, a)) {
                view_abort_window_node_insertion(&plan);
                return WINDOW_OP_ERROR_SPACE_MOVE_FAILED;
            }
            if (wm->focused_window_id == a->id) {
                struct window *next = window_manager_find_window_on_space_by_rank_filtering_window(wm, a_view->sid, 1, a->id);
                if (next) {
                    window_manager_focus_window_with_raise(&next->application->psn, next->id, next->ref);
                } else {
                    _SLPSSetFrontProcessWithOptions(&g_process_manager.finder_psn, 0, kCPSNoWindows);
                }
            }

            //
            // :NaturalWarp
            //
            // TODO(asmvik): Warp operations with operands that belong to different monitors does not yet implement a heuristic to select
            // the target area that feels the most natural in terms of where the window is placed on screen. Is it possible to do better when
            // warping between spaces that belong to the same monitor as well??
            //

            struct window_node *changed = view_remove_window_node(a_view, a);
            struct window_node *added = view_commit_window_node_insertion(b_view, a, b->id, &plan);
            view_abort_window_node_insertion(&plan);
            if (!added || !window_manager_add_managed_window(wm, a, b_view)) {
                (void) space_manager_move_window_to_space(a_view->sid, a);
                return WINDOW_OP_ERROR_INVALID_OPERATION;
            }
            window_manager_adjust_layer(a, LAYER_BELOW);
            if (changed) {
                if (view_space_is_visible(a_view->sid)) window_node_flush(changed);
                else view_set_flag(a_view, VIEW_IS_DIRTY);
            }
            if (view_space_is_visible(b_view->sid)) window_node_flush(added);
            else view_set_flag(b_view, VIEW_IS_DIRTY);
        }
    }
    if (a_view == b_view) layout_history_record(wm, a_view, &before);

    return WINDOW_OP_ERROR_SUCCESS;
}

static void window_manager_remap_node_windows(struct window_manager *wm, struct window_node *node, struct view *view)
{
    for (int i = 0; i < node->window_count; ++i) {
        struct window *window = window_manager_find_window(wm, node->window_list[i]);
        (void) window_manager_add_managed_window(wm, window, view);
    }
}

bool window_manager_move_node_windows_between_spaces(struct window_manager *wm,
                                                      struct window_node *a_node, uint64_t a_sid,
                                                      struct window_node *b_node, uint64_t b_sid)
{
    if (!wm || !a_node || !b_node || !a_sid || !b_sid) return false;
    if (a_sid == b_sid) return true;

    struct window *a_windows[NODE_MAX_WINDOW_COUNT] = {0};
    struct window *b_windows[NODE_MAX_WINDOW_COUNT] = {0};
    for (int i = 0; i < a_node->window_count; ++i) {
        a_windows[i] = window_manager_find_window(wm, a_node->window_list[i]);
        if (!a_windows[i]) return false;
    }
    for (int i = 0; i < b_node->window_count; ++i) {
        b_windows[i] = window_manager_find_window(wm, b_node->window_list[i]);
        if (!b_windows[i]) return false;
    }

    int moved_a = 0;
    int moved_b = 0;
    for (; moved_a < a_node->window_count; ++moved_a) {
        if (!space_manager_move_window_to_space(b_sid, a_windows[moved_a])) goto rollback;
    }
    for (; moved_b < b_node->window_count; ++moved_b) {
        if (!space_manager_move_window_to_space(a_sid, b_windows[moved_b])) goto rollback;
    }
    return true;

rollback:;
    bool rollback_ok = true;
    while (moved_b > 0) rollback_ok &= space_manager_move_window_to_space(b_sid, b_windows[--moved_b]);
    while (moved_a > 0) rollback_ok &= space_manager_move_window_to_space(a_sid, a_windows[--moved_a]);
    if (!rollback_ok) {
        warn("%s: a Space-move rollback was incomplete; scheduling topology reconciliation\n", __FUNCTION__);
        declarative_configuration_request_reconcile();
    }
    return false;
}

static void window_manager_update_swap_insertion_points(struct view *a_view, struct window_node *a_node, uint32_t a_window_id, struct view *b_view, struct window_node *b_node, uint32_t b_window_id)
{
    if (a_view == b_view) {
        if (window_node_contains_window(a_node, a_view->insertion_point)) {
            a_view->insertion_point = b_window_id;
        } else if (window_node_contains_window(b_node, b_view->insertion_point)) {
            b_view->insertion_point = a_window_id;
        }
    } else {
        if (window_node_contains_window(a_node, a_view->insertion_point)) a_view->insertion_point = b_window_id;
        if (window_node_contains_window(b_node, b_view->insertion_point)) b_view->insertion_point = a_window_id;
    }
}

static void window_manager_swap_node_window_lists_and_remap(struct window_manager *wm, struct window_node *a_node, struct view *a_view, struct window_node *b_node, struct view *b_view)
{
    window_node_swap_window_list(a_node, b_node);

    if (a_view->sid != b_view->sid) {
        window_manager_remap_node_windows(wm, a_node, a_view);
        window_manager_remap_node_windows(wm, b_node, b_view);
    }
}

static bool window_manager_defer_accordion_swap_flush(struct view *view, uint32_t focused_window_id,
                                                        uint32_t a_window_id, uint32_t b_window_id)
{
    return view_layout_is_accordion(view->layout) &&
           (focused_window_id == a_window_id || focused_window_id == b_window_id);
}

enum window_op_error window_manager_swap_window(struct space_manager *sm, struct window_manager *wm, struct window *a, struct window *b)
{
    TIME_FUNCTION;

    if (!sm || !wm || !a) return WINDOW_OP_ERROR_INVALID_SRC_VIEW;
    if (!b) return WINDOW_OP_ERROR_INVALID_DST_VIEW;
    if (a->id == b->id) return WINDOW_OP_ERROR_SAME_WINDOW;

    uint64_t a_sid = window_space(a->id);
    struct view *a_view = space_manager_find_view(sm, a_sid);

    uint64_t b_sid = window_space(b->id);
    struct view *b_view = space_manager_find_view(sm, b_sid);
    if (!a_view || !b_view) return WINDOW_OP_ERROR_INVALID_SRC_VIEW;

    struct window_node *a_node = view_find_window_node(a_view, a->id);
    if (!a_node) return WINDOW_OP_ERROR_INVALID_SRC_NODE;

    struct window_node *b_node = view_find_window_node(b_view, b->id);
    if (!b_node) return WINDOW_OP_ERROR_INVALID_DST_NODE;

    struct layout_history_image before;
    layout_history_begin(wm, a_view == b_view ? a_view : NULL, &before);
    if (a_node == b_node) {
        bool tracks = view_layout_is_tracks(a_view->layout);
        window_node_swap_window_slots(a_node, a->id, b->id, !tracks);

        bool defer_accordion_flush = window_manager_defer_accordion_swap_flush(a_view,
            wm->focused_window_id, a->id, b->id);
        if (!tracks && a->id == wm->focused_window_id) {
            window_manager_focus_window_with_raise(&b->application->psn, b->id, b->ref);
        } else if (!tracks && b->id == wm->focused_window_id) {
            window_manager_focus_window_with_raise(&a->application->psn, a->id, a->ref);
        }

        if (view_layout_has_window_areas(a_view->layout) && !defer_accordion_flush) {
            view_update(a_view);
            view_flush(a_view);
        }
        layout_history_record(wm, a_view, &before);
        return WINDOW_OP_ERROR_SUCCESS;
    }

    if (a_view->layout != VIEW_BSP) return WINDOW_OP_ERROR_INVALID_SRC_VIEW;
    if (b_view->layout != VIEW_BSP) return WINDOW_OP_ERROR_INVALID_DST_VIEW;

    if (a_view->sid != b_view->sid &&
        !window_manager_move_node_windows_between_spaces(wm, a_node, a_view->sid, b_node, b_view->sid)) {
        return WINDOW_OP_ERROR_SPACE_MOVE_FAILED;
    }

    window_manager_update_swap_insertion_points(a_view, a_node, a->id, b_view, b_node, b->id);

    bool a_visible = space_is_visible(a_view->sid);
    bool b_visible = space_is_visible(b_view->sid);

    if (a_view->sid != b_view->sid) {
        if (a_visible && !b_visible && a->id == wm->focused_window_id) {
            window_manager_focus_window_with_raise(&b->application->psn, b->id, b->ref);
        } else if (b_visible && !a_visible && b->id == wm->focused_window_id) {
            window_manager_focus_window_with_raise(&a->application->psn, a->id, a->ref);
        }
    }

    window_manager_swap_node_window_lists_and_remap(wm, a_node, a_view, b_node, b_view);

    struct window_capture *window_list = NULL;

    if (a_visible) {
        window_node_capture_windows(a_node, &window_list);
    } else {
        view_set_flag(a_view, VIEW_IS_DIRTY);
    }

    if (b_visible) {
        window_node_capture_windows(b_node, &window_list);
    } else {
        view_set_flag(b_view, VIEW_IS_DIRTY);
    }

    window_manager_animate_window_list(window_list, ts_buf_len(window_list));
    if (a_view == b_view) layout_history_record(wm, a_view, &before);
    return WINDOW_OP_ERROR_SUCCESS;
}

enum window_op_error window_manager_minimize_window(struct window *window)
{
    TIME_FUNCTION;

    if (!window) return WINDOW_OP_ERROR_MINIMIZE_FAILED;
    if (!window_can_minimize(window)) return WINDOW_OP_ERROR_CANT_MINIMIZE;
    if (window_check_flag(window, WINDOW_MINIMIZE)) return WINDOW_OP_ERROR_ALREADY_MINIMIZED;

    AXError result = AXUIElementSetAttributeValue(window->ref, kAXMinimizedAttribute, kCFBooleanTrue);
    return result == kAXErrorSuccess ? WINDOW_OP_ERROR_SUCCESS : WINDOW_OP_ERROR_MINIMIZE_FAILED;
}

enum window_op_error window_manager_deminimize_window(struct window *window)
{
    TIME_FUNCTION;

    if (!window) return WINDOW_OP_ERROR_DEMINIMIZE_FAILED;
    if (!window_check_flag(window, WINDOW_MINIMIZE)) return WINDOW_OP_ERROR_NOT_MINIMIZED;

    AXError result = AXUIElementSetAttributeValue(window->ref, kAXMinimizedAttribute, kCFBooleanFalse);
    return result == kAXErrorSuccess ? WINDOW_OP_ERROR_SUCCESS : WINDOW_OP_ERROR_DEMINIMIZE_FAILED;
}

#ifdef TESTS
static AXError (*window_manager_close_copy_attribute)(AXUIElementRef, CFStringRef, CFTypeRef *) =
    AXUIElementCopyAttributeValue;
static AXError (*window_manager_close_perform_action)(AXUIElementRef, CFStringRef) = AXUIElementPerformAction;
static void (*window_manager_close_release)(CFTypeRef) = CFRelease;
#else
#define window_manager_close_copy_attribute AXUIElementCopyAttributeValue
#define window_manager_close_perform_action AXUIElementPerformAction
#define window_manager_close_release CFRelease
#endif

bool window_manager_close_window(struct window *window)
{
    TIME_FUNCTION;
    if (!window) return false;

    CFTypeRef button = NULL;
    AXError result = window_manager_close_copy_attribute(window->ref, kAXCloseButtonAttribute, &button);
    if (!button) return false;

    if (result == kAXErrorSuccess) {
        result = window_manager_close_perform_action(button, kAXPressAction);
    }
    window_manager_close_release(button);

    return result == kAXErrorSuccess;
}

#ifdef TESTS
static CGError (*window_manager_set_space_front_psn)(int, uint64_t, ProcessSerialNumber) = SLSSpaceSetFrontPSN;
#else
#define window_manager_set_space_front_psn SLSSpaceSetFrontPSN
#endif

static bool window_manager_send_window_to_space_internal(struct space_manager *sm, struct window_manager *wm,
                                                         struct window *window, uint64_t dst_sid, bool moved_by_rule,
                                                         bool verify_membership)
{
    TIME_FUNCTION;

    if (!sm || !wm || !window || !dst_sid) return false;
    uint64_t src_sid = verify_membership ? space_manager_observe_window_single_space(window->id) : window_space(window->id);
    if (!src_sid && verify_membership) return false;
    if (src_sid == dst_sid) return true;
    struct view *src_view = window_manager_find_managed_window(wm, window);
    struct view *dst_view = space_manager_find_view(sm, dst_sid);
    if (src_view && !dst_view) return false;

    bool (*move)(uint64_t, struct window *) = verify_membership
                                            ? space_manager_move_window_to_space_verified : space_manager_move_window_to_space;
    if (!move(dst_sid, window)) {
        if (verify_membership) declarative_configuration_request_reconcile();
        return false;
    }

    if (src_view) {
        if (dst_view->layout == VIEW_FLOAT) {
            space_manager_untile_window(src_view, window);
            window_manager_remove_managed_window(wm, window->id);
            window_manager_purify_window(wm, window);
        } else {
            if (!window_manager_transfer_managed_window(wm, window, src_view, dst_view, 0)) {
                bool rolled_back = move(src_sid, window);
                if (!rolled_back) declarative_configuration_request_reconcile();
                return false;
            }
        }
    } else if (window_manager_should_manage_window(window)) {
        if (window_manager_tile_window_on_space(sm, wm, window, dst_sid, 0, true) == MANAGED_WINDOW_FAILED) {
            bool rolled_back = move(src_sid, window);
            if (!rolled_back) declarative_configuration_request_reconcile();
            return false;
        }
    }

    if (space_is_visible(src_sid) && (moved_by_rule || wm->focused_window_id == window->id)) {
        struct window *next = window_manager_find_window_on_space_by_rank_filtering_window(wm, src_sid, 1, window->id);
        if (next) {
            window_manager_focus_window_with_raise(&next->application->psn, next->id, next->ref);
        } else {
            _SLPSSetFrontProcessWithOptions(&g_process_manager.finder_psn, 0, kCPSNoWindows);
        }
    }
    window_manager_set_space_front_psn(g_connection, dst_sid, window->application->psn);
    return true;
}

bool window_manager_send_window_to_space(struct space_manager *sm, struct window_manager *wm, struct window *window, uint64_t dst_sid, bool moved_by_rule)
{
    return window_manager_send_window_to_space_internal(sm, wm, window, dst_sid, moved_by_rule, false);
}

bool window_manager_summon_window_to_space(struct space_manager *sm, struct window_manager *wm, struct window *window, uint64_t dst_sid)
{
    return window_manager_send_window_to_space_internal(sm, wm, window, dst_sid, false, true);
}

enum window_op_error window_manager_apply_grid(struct space_manager *sm, struct window_manager *wm, struct window *window, unsigned r, unsigned c, unsigned x, unsigned y, unsigned w, unsigned h)
{
    TIME_FUNCTION;

    if (!sm || !wm || !window || !r || !c) return WINDOW_OP_ERROR_INVALID_SRC_VIEW;
    struct view *view = window_manager_find_managed_window(wm, window);
    if (view) return WINDOW_OP_ERROR_INVALID_SRC_VIEW;

    uint32_t did = window_display_id(window->id);
    if (!did) return WINDOW_OP_ERROR_INVALID_SRC_VIEW;

    if (x >=   c) x = c - 1;
    if (y >=   r) y = r - 1;
    if (w <=   0) w = 1;
    if (h <=   0) h = 1;
    if (w >  c-x) w = c - x;
    if (h >  r-y) h = r - y;

    CGRect bounds = display_bounds_constrained(did, false);
    struct view *dview = space_manager_find_view(sm, display_space_id(did));

    if (dview) {
        if (view_check_flag(dview, VIEW_ENABLE_PADDING)) {
            bounds.origin.x    += dview->left_padding;
            bounds.size.width  -= view_padding_sum(dview->left_padding, dview->right_padding);
            bounds.origin.y    += dview->top_padding;
            bounds.size.height -= view_padding_sum(dview->top_padding, dview->bottom_padding);
        }

        if (view_check_flag(dview, VIEW_ENABLE_GAP)) {
            int gap = window_node_get_gap(dview);

            if (x > 0) {
                bounds.origin.x   += gap;
                bounds.size.width -= gap;
            }

            if (y > 0) {
                bounds.origin.y    += gap;
                bounds.size.height -= gap;
            }

            if (c > x+w) bounds.size.width  -= gap;
            if (r > y+h) bounds.size.height -= gap;
        }
    }

    bounds.size.width = fmax(0.0, bounds.size.width);
    bounds.size.height = fmax(0.0, bounds.size.height);
    float cw = bounds.size.width / c;
    float ch = bounds.size.height / r;
    float fx = bounds.origin.x + bounds.size.width  - cw * (c - x);
    float fy = bounds.origin.y + bounds.size.height - ch * (r - y);
    float fw = cw * w;
    float fh = ch * h;

    window_manager_animate_window((struct window_capture) { .window = window, .x = fx, .y = fy, .w = fw, .h = fh });
    return WINDOW_OP_ERROR_SUCCESS;
}

void window_manager_make_window_floating(struct space_manager *sm, struct window_manager *wm, struct window *window, bool should_float, bool force)
{
    TIME_FUNCTION;

    if (!window_manager_is_window_eligible(window)) return;

    if (!force) {
        if (!window_is_standard(window) || !window_level_is_standard(window) || !window_can_move(window)) {
            if (!window_check_rule_flag(window, WINDOW_RULE_MANAGED)) {
                return;
            }
        }
    }

    if (should_float) {
        struct view *view = window_manager_find_managed_window(wm, window);
        if (view) {
            space_manager_untile_window(view, window);
            window_manager_remove_managed_window(wm, window->id);
            window_manager_purify_window(wm, window);
        }
        window_set_flag(window, WINDOW_FLOAT);
    } else {
        window_clear_flag(window, WINDOW_FLOAT);

        if (!window_check_flag(window, WINDOW_STICKY)) {
            if ((window_manager_should_manage_window(window)) && (!window_manager_find_managed_window(wm, window))) {
                if (window_manager_tile_window_on_space(sm, wm, window, space_manager_active_space(), 0, true) == MANAGED_WINDOW_FAILED) return;
            }
        }
    }
}

static void window_manager_apply_manage_policy_to_window(struct space_manager *sm, struct window_manager *wm,
                                                         struct window *window, bool should_float, bool force)
{
    if (should_float || !force) {
        window_manager_make_window_floating(sm, wm, window, should_float, force);
        return;
    }

    window_clear_flag(window, WINDOW_FLOAT);
    if (window_check_flag(window, WINDOW_STICKY) || !window_manager_should_manage_window(window)) {
        window_set_flag(window, WINDOW_FLOAT);
        return;
    }
    if (window_manager_find_managed_window(wm, window)) return;

    uint64_t sid = window_space(window->id);
    if (!sid || window_manager_tile_window_on_space(sm, wm, window, sid, 0, true) == MANAGED_WINDOW_FAILED) {
        window_set_flag(window, WINDOW_FLOAT);
    }
}

#ifdef TESTS
static void (*window_manager_manage_policy_set_floating)(struct space_manager *, struct window_manager *, struct window *, bool, bool) = window_manager_apply_manage_policy_to_window;
#else
#define window_manager_manage_policy_set_floating window_manager_apply_manage_policy_to_window
#endif

void window_manager_reconcile_manage_policy(struct space_manager *sm, struct window_manager *wm)
{
    table_for (struct window *window, wm->window, {
        if (window_check_rule_flag(window, WINDOW_RULE_MANAGED) ||
            window_check_flag(window, WINDOW_MANAGED_EXPLICIT)) continue;

        if (!wm->disable_management) {
            if (!window_manager_is_window_eligible(window) ||
                !window_check_flag(window, WINDOW_FLOAT_MANAGE_DEFAULT)) continue;
            window_manager_manage_policy_set_floating(sm, wm, window, false, true);
            if (window_manager_find_managed_window(wm, window)) {
                window_clear_flag(window, WINDOW_FLOAT_MANAGE_DEFAULT);
            }
        } else if (window_manager_find_managed_window(wm, window)) {
            window_set_flag(window, WINDOW_FLOAT_MANAGE_DEFAULT);
            window_manager_manage_policy_set_floating(sm, wm, window, true, true);
        }
    })
}

void window_manager_set_manage_enabled(struct space_manager *sm, struct window_manager *wm, bool enabled)
{
    wm->disable_management = !enabled;
    window_manager_reconcile_manage_policy(sm, wm);
}

void window_manager_toggle_window_floating(struct space_manager *sm, struct window_manager *wm, struct window *window)
{
    bool should_float = !window_check_flag(window, WINDOW_FLOAT);
    window_clear_flag(window, WINDOW_FLOAT_MANAGE_DEFAULT);
    if (should_float) {
        window_clear_flag(window, WINDOW_MANAGED_EXPLICIT);
    } else {
        window_set_flag(window, WINDOW_MANAGED_EXPLICIT);
    }
    window_manager_manage_policy_set_floating(sm, wm, window, should_float, false);
}

void window_manager_make_window_sticky(struct space_manager *sm, struct window_manager *wm, struct window *window, bool should_sticky)
{
    TIME_FUNCTION;

    if (!window_manager_is_window_eligible(window)) return;

    if (should_sticky) {
        if (scripting_addition_set_sticky(window->id, true)) {
            struct view *view = window_manager_find_managed_window(wm, window);
            if (view) {
                space_manager_untile_window(view, window);
                window_manager_remove_managed_window(wm, window->id);
                window_manager_purify_window(wm, window);
            }
            window_set_flag(window, WINDOW_STICKY);
        }
    } else {
        if (scripting_addition_set_sticky(window->id, false)) {
            window_clear_flag(window, WINDOW_STICKY);

            if (!window_check_flag(window, WINDOW_FLOAT)) {
                if ((window_manager_should_manage_window(window)) && (!window_manager_find_managed_window(wm, window))) {
                    if (window_manager_tile_window_on_space(sm, wm, window, space_manager_active_space(), 0, true) == MANAGED_WINDOW_FAILED) return;
                }
            }
        }
    }
}

void window_manager_toggle_window_shadow(struct window *window)
{
    TIME_FUNCTION;

    bool shadow = !window_check_flag(window, WINDOW_SHADOW);
    if (scripting_addition_set_shadow(window->id, shadow)) {
        if (shadow) {
            window_set_flag(window, WINDOW_SHADOW);
        } else {
            window_clear_flag(window, WINDOW_SHADOW);
        }
    }
}

#define NATIVE_FULLSCREEN_WAIT_ATTEMPTS 100
#define NATIVE_FULLSCREEN_WAIT_INTERVAL_US 100000

bool window_manager_wait_for_native_fullscreen_transition(struct window *window, bool fullscreen)
{
    TIME_FUNCTION;

    for (int attempt = 0; attempt < NATIVE_FULLSCREEN_WAIT_ATTEMPTS; ++attempt) {
        uint64_t sid = window_space(window->id);
        if (sid && space_is_user(sid) != fullscreen) return true;
        usleep(NATIVE_FULLSCREEN_WAIT_INTERVAL_US);
    }
    return false;
}

bool window_manager_toggle_window_native_fullscreen(struct window *window)
{
    TIME_FUNCTION;
    if (!window) return false;

    uint64_t sid = window_space(window->id);
    if (!sid) return false;

    //
    // NOTE(asmvik): The window must become the focused window
    // before we can change its fullscreen attribute. We focus the
    // window and spin lock until a potential space animation has finished.
    //

    window_manager_focus_window_with_raise(&window->application->psn, window->id, window->ref);
    bool focused = false;
    for (int attempt = 0; attempt < NATIVE_FULLSCREEN_WAIT_ATTEMPTS; ++attempt) {
        if (sid == space_manager_active_space()) {
            focused = true;
            break;
        }
        usleep(NATIVE_FULLSCREEN_WAIT_INTERVAL_US);
    }
    if (!focused) return false;

    bool fullscreen = !window_is_fullscreen(window);
    AXError result = AXUIElementSetAttributeValue(window->ref, kAXFullscreenAttribute,
                                                   fullscreen ? kCFBooleanTrue : kCFBooleanFalse);
    if (result != kAXErrorSuccess) return false;

    //
    // NOTE(asmvik): We toggled the fullscreen attribute and must
    // now spin lock until the post-exit space animation has finished.
    //

    return window_manager_wait_for_native_fullscreen_transition(window, fullscreen);
}

static struct window_node *window_node_toggle_zoom_parent(struct window_node *node)
{
    if (!node->parent) return NULL;

    if (node->zoom == node->parent) {
        node->zoom = NULL;
        return node->parent;
    }

    node->parent->left->zoom = NULL;
    node->parent->right->zoom = NULL;
    node->zoom = node->parent;
    return node->parent;
}

void window_manager_toggle_window_zoom_parent(struct window_manager *wm, struct window *window)
{
    TIME_FUNCTION;

    struct view *view = window_manager_find_managed_window(wm, window);
    if (!view || view->layout != VIEW_BSP) return;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node) {
        warn("%s: managed-window ownership is stale; dropping it before zoom-parent\n", __FUNCTION__);
        window_manager_remove_managed_window(wm, window->id);
        return;
    }

    struct layout_history_image before;
    layout_history_begin(wm, view, &before);
    struct window_node *flush_node = window_node_toggle_zoom_parent(node);
    if (!flush_node) return;

    if (view_space_is_visible(view->sid)) {
        window_node_flush(flush_node);
    } else {
        view_set_flag(view, VIEW_IS_DIRTY);
    }
    layout_history_record(wm, view, &before);
}

void window_manager_toggle_window_zoom_fullscreen(struct window_manager *wm, struct window *window)
{
    TIME_FUNCTION;

    struct view *view = window_manager_find_managed_window(wm, window);
    if (!view || view->layout != VIEW_BSP) return;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node) {
        warn("%s: managed-window ownership is stale; dropping it before zoom-fullscreen\n", __FUNCTION__);
        window_manager_remove_managed_window(wm, window->id);
        return;
    }

    struct layout_history_image before;
    layout_history_begin(wm, view, &before);
    if (node == view->root) {
        if (!view_toggle_single_window_zoom(view)) return;
        view_flush(view);
        layout_history_record(wm, view, &before);
        return;
    }

    if (node->zoom == view->root) {
        node->zoom = NULL;
        if (view_space_is_visible(view->sid)) {
            window_node_flush(view->root);
        } else {
            view_set_flag(view, VIEW_IS_DIRTY);
        }
    } else {
        node->zoom = view->root;
        if (view_space_is_visible(view->sid)) {
            window_node_flush(node);
        } else {
            view_set_flag(view, VIEW_IS_DIRTY);
        }
    }
    layout_history_record(wm, view, &before);
}

void window_manager_toggle_window_windowed_fullscreen(struct window *window)
{
    TIME_FUNCTION;

    uint32_t did = window_display_id(window->id);
    if (!did) return;

    if (window_check_flag(window, WINDOW_WINDOWED)) {
        window_clear_flag(window, WINDOW_WINDOWED);
        window_manager_animate_window((struct window_capture) { .window = window, .x = window->windowed_frame.origin.x , .y = window->windowed_frame.origin.y, .w = window->windowed_frame.size.width, .h = window->windowed_frame.size.height });
    } else {
        window_set_flag(window, WINDOW_WINDOWED);
        window->windowed_frame = window->frame;
        CGRect bounds = display_bounds_constrained(did, false);
        window_manager_animate_window((struct window_capture) { .window = window, .x = bounds.origin.x, .y = bounds.origin.y, .w = bounds.size.width, .h = bounds.size.height });
    }
}

void window_manager_toggle_window_expose(struct window *window)
{
    TIME_FUNCTION;

    window_manager_focus_window_with_raise(&window->application->psn, window->id, window->ref);
    CoreDockSendNotification(CFSTR("com.apple.expose.front.awake"), 0);
}

void window_manager_toggle_window_pip(struct space_manager *sm, struct window *window)
{
    TIME_FUNCTION;

    uint32_t did = window_display_id(window->id);
    if (!did) return;

    uint64_t sid = display_space_id(did);
    struct view *dview = space_manager_find_view(sm, sid);

    CGRect bounds = display_bounds_constrained(did, false);
    if (dview && view_check_flag(dview, VIEW_ENABLE_PADDING)) {
        bounds.origin.x    += dview->left_padding;
        bounds.size.width  -= view_padding_sum(dview->left_padding, dview->right_padding);
        bounds.origin.y    += dview->top_padding;
        bounds.size.height -= view_padding_sum(dview->top_padding, dview->bottom_padding);
    }

    bounds.size.width = fmax(0.0, bounds.size.width);
    bounds.size.height = fmax(0.0, bounds.size.height);
    scripting_addition_scale_window(window->id, bounds.origin.x, bounds.origin.y, bounds.size.width, bounds.size.height);
}

static inline struct window *window_manager_find_scratchpad_window(struct window_manager *wm, char *label)
{
    for (int i = 0; i < buf_len(wm->scratchpad_window); ++i) {
        if (string_equals(wm->scratchpad_window[i].label, label)) {
            return wm->scratchpad_window[i].window;
        }
    }

    return NULL;
}

bool window_manager_toggle_scratchpad_window_by_label(struct window_manager *wm, char *label)
{
    struct window *window = window_manager_find_scratchpad_window(wm, label);
    return window ? window_manager_toggle_scratchpad_window(wm, window, 0) : false;
}

#ifdef TESTS
static CGError (*window_manager_window_is_ordered_in)(int, uint32_t, uint8_t *) = SLSWindowIsOrderedIn;
#else
#define window_manager_window_is_ordered_in SLSWindowIsOrderedIn
#endif

#ifdef TESTS
static void (*window_manager_scratchpad_membership)(uint32_t, uint64_t *, bool *) = window_space_and_sticky;
#else
#define window_manager_scratchpad_membership window_space_and_sticky
#endif

// One Space-membership query answers both "on this Space" and "sticky".
static bool window_manager_scratchpad_on_visible_space(struct window *window, uint64_t sid)
{
    uint64_t window_sid = 0;
    bool is_sticky = false;
    window_manager_scratchpad_membership(window->id, &window_sid, &is_sticky);
    return window_sid == sid || is_sticky;
}

static bool window_manager_scratchpad_ordered_state(struct window *window, int forced_mode, uint8_t *ordered_in)
{
    return forced_mode != 0 ||
           window_manager_window_is_ordered_in(g_connection, window->id, ordered_in) == kCGErrorSuccess;
}

bool window_manager_toggle_scratchpad_window(struct window_manager *wm, struct window *window, int forced_mode)
{
    TIME_FUNCTION;

    uint64_t sid = space_manager_active_space();
    if (!sid) return false;

    bool visible_space = window_manager_scratchpad_on_visible_space(window, sid);

    uint8_t ordered_in = 0;
    if (!window_manager_scratchpad_ordered_state(window, forced_mode, &ordered_in)) return false;

    switch (forced_mode) {
    case 0: goto mode_0;
    case 1: goto mode_1;
    case 2: goto mode_2;
    case 3: goto mode_3;
    }

mode_0:;
    if (visible_space && ordered_in) {
mode_1:;
        struct window *next = window_manager_find_window_on_space_by_rank_filtering_window(wm, sid, 1, window->id);
        if (next) {
            window_manager_focus_window_with_raise(&next->application->psn, next->id, next->ref);
        } else {
            _SLPSSetFrontProcessWithOptions(&g_process_manager.finder_psn, 0, kCPSNoWindows);
        }
        scripting_addition_order_window(window->id, 0, 0);
    } else if (visible_space && !ordered_in) {
mode_2:;
        scripting_addition_order_window(window->id, 1, 0);
        window_manager_focus_window_with_raise(&window->application->psn, window->id, window->ref);
    } else {
mode_3:;
        space_manager_move_window_to_space(sid, window);
        scripting_addition_order_window(window->id, 1, 0);
        window_manager_focus_window_with_raise(&window->application->psn, window->id, window->ref);
    }

    return true;
}

bool window_manager_set_scratchpad_for_window(struct window_manager *wm, struct window *window, char *label)
{
    if (!wm || !window || !label) return false;
    struct window *existing_window = window_manager_find_scratchpad_window(wm, label);
    if (existing_window) return false;

    bool replaces_existing = false;
    for (int i = 0; i < buf_len(wm->scratchpad_window); ++i) {
        if (wm->scratchpad_window[i].window == window) {
            replaces_existing = true;
            break;
        }
    }
    if (!replaces_existing && !buf_try_fit(wm->scratchpad_window, 1)) return false;

    window_manager_remove_scratchpad_for_window(wm, window, false);
    if (!buf_try_push(wm->scratchpad_window, ((struct scratchpad) {
        .label = label,
        .window = window
    }))) return false;
    window->scratchpad = label;
    window_manager_make_window_floating(&g_space_manager, wm, window, true, false);

    return true;
}

bool window_manager_remove_scratchpad_for_window(struct window_manager *wm, struct window *window, bool unfloat)
{
    if (!wm || !window) return false;
    for (int i = 0; i < buf_len(wm->scratchpad_window); ++i) {
        if (wm->scratchpad_window[i].window == window) {
            window->scratchpad = NULL;

            free(wm->scratchpad_window[i].label);
            buf_del(wm->scratchpad_window, i);

            if (unfloat) {
                window_manager_toggle_scratchpad_window(wm, window, 3);
                window_manager_make_window_floating(&g_space_manager, wm, window, false, false);
            }

            return true;
        }
    }

    return false;
}

#ifdef TESTS
static bool (*window_manager_scratchpad_existing_application_window_list)(struct application *, uint32_t **, int *) = window_manager_existing_application_window_list_with_status;
static bool (*window_manager_scratchpad_order_window_in)(uint32_t *, int) = scripting_addition_order_window_in;
static bool (*window_manager_scratchpad_refresh_application_windows)(struct space_manager *) = space_manager_refresh_application_windows;
#else
#define window_manager_scratchpad_existing_application_window_list window_manager_existing_application_window_list_with_status
#define window_manager_scratchpad_order_window_in scripting_addition_order_window_in
#define window_manager_scratchpad_refresh_application_windows space_manager_refresh_application_windows
#endif

bool window_manager_scratchpad_recover_windows(void)
{
    int window_count = 0;
    uint32_t *window_list = NULL;
    if (!window_manager_scratchpad_existing_application_window_list(NULL, &window_list, &window_count)) return false;
    if (!window_count) return true;
    if (!window_list) return false;

    for (int offset = 0; offset < window_count; offset += 1022) {
        int batch_count = min(1022, window_count - offset);
        if (!window_manager_scratchpad_order_window_in(window_list + offset, batch_count)) return false;
    }
    if (!window_manager_scratchpad_refresh_application_windows(&g_space_manager)) return false;
    event_loop_window_inventory_did_change();
    return true;
}

static void window_manager_record_mutated_view(struct view **views, int *count, int capacity, struct view *view)
{
    for (int i = 0; i < *count; ++i) {
        if (views[i] == view) return;
    }
    if (*count < capacity) views[(*count)++] = view;
}

static void window_manager_validate_windows_on_space(struct window_manager *wm, struct view *view, uint32_t *window_list, int window_count, struct view **mutated_views, int *mutated_count, int mutated_capacity)
{
    int view_window_count;
    uint32_t *view_window_list = view_find_window_list(view, &view_window_count);

    for (int i = 0; i < view_window_count; ++i) {
        bool found = false;

        for (int j = 0; j < window_count; ++j) {
            if (view_window_list[i] == window_list[j]) {
                found = true;
                break;
            }
        }

        if (!found) {
            struct window *window = window_manager_find_window(wm, view_window_list[i]);
            if (!window) continue;

            // A visible-window inventory can transiently omit a window while it
            // exits native fullscreen. Preserve the existing split while the
            // window remains eligible and still belongs to this Space.
            if (!window_check_flag(window, WINDOW_FULLSCREEN) &&
                window_manager_should_manage_window(window) &&
                window_space(window->id) == view->sid) continue;

            //
            // @cleanup
            //
            // :AXBatching
            //
            // NOTE(asmvik): Batch all operations and mark the view as dirty so that we can perform a single flush,
            // making sure that each window is only moved and resized a single time, when the final layout has been computed.
            // This is necessary to make sure that we do not call the AX API for each modification to the tree.
            //

            if (window_manager_should_save_fullscreen_slot(view, window)) {
                view_remove_window_node_for_fullscreen(wm, view, window);
            } else {
                view_remove_window_node(view, window);
            }
            window_manager_adjust_layer(window, LAYER_NORMAL);
            window_manager_remove_managed_window(wm, window->id);
            window_manager_purify_window(wm, window);

            view_set_flag(view, VIEW_IS_DIRTY);
            window_manager_record_mutated_view(mutated_views, mutated_count, mutated_capacity, view);
        }
    }
}

static bool window_manager_check_for_windows_on_space(struct window_manager *wm, struct view *view, uint32_t *window_list, int window_count, struct view **mutated_views, int *mutated_count, int mutated_capacity)
{
    for (int i = 0; i < window_count; ++i) {
        struct window *window = window_manager_find_window(wm, window_list[i]);
        if (!window || !window_manager_should_manage_window(window)) continue;

        struct view *existing_view = window_manager_find_managed_window(wm, window);
        if (existing_view && existing_view->layout != VIEW_FLOAT && existing_view != view) {
            // A title-bar or modifier drag appears in the destination Space's
            // inventory before mouse-up. Leave ownership with the gesture until
            // its drop handler commits the transfer.
            if (window == g_mouse_state.window) continue;
            if (!window_manager_transfer_managed_window_internal(wm, window, existing_view, view, 0, true)) {
                return false;
            }
            view_set_flag(existing_view, VIEW_IS_DIRTY);
            view_set_flag(view, VIEW_IS_DIRTY);
            window_manager_record_mutated_view(mutated_views, mutated_count, mutated_capacity, existing_view);
        }

        if (!existing_view) {

            //
            // @cleanup
            //
            // :AXBatching
            //
            // NOTE(asmvik): Batch all operations and mark the view as dirty so that we can perform a single flush,
            // making sure that each window is only moved and resized a single time, when the final layout has been computed.
            // This is necessary to make sure that we do not call the AX API for each modification to the tree.
            //

            enum managed_window_result managed_result = window_manager_tile_window_on_space(&g_space_manager, wm,
                                                                                             window, view->sid, 0, false);
            if (managed_result == MANAGED_WINDOW_FAILED) return false;
            view_set_flag(view, VIEW_IS_DIRTY);
            window_manager_record_mutated_view(mutated_views, mutated_count, mutated_capacity, view);
        }
    }
    return true;
}

static void window_manager_finalize_mutated_views(struct view **mutated_views, int mutated_count)
{
    for (int i = 0; i < mutated_count; ++i) {
        struct view *mutated_view = mutated_views[i];
        if (view_layout_is_tracks(mutated_view->layout) && !view_is_invalid(mutated_view) &&
            !view_is_dirty(mutated_view)) continue;
        if (view_layout_has_window_areas(mutated_view->layout)) view_update(mutated_view);
        if (view_is_dirty(mutated_view)) view_flush(mutated_view);
    }
}

bool window_manager_reconcile_windows_on_space_with_storage(struct window_manager *wm, struct view *view, uint32_t *window_list, int window_count, bool inventory_succeeded, struct view **mutated_views, int mutated_capacity)
{
    if (!inventory_succeeded || window_count < 0 || (window_count && !window_list) ||
        !mutated_views || mutated_capacity < 1 || window_count > mutated_capacity - 1) return false;

    int mutated_count = 0;
    window_manager_record_mutated_view(mutated_views, &mutated_count, mutated_capacity, view);
    window_manager_validate_windows_on_space(wm, view, window_list, window_count, mutated_views, &mutated_count, mutated_capacity);
    if (!window_manager_check_for_windows_on_space(wm, view, window_list, window_count,
                                                   mutated_views, &mutated_count, mutated_capacity)) {
        window_manager_finalize_mutated_views(mutated_views, mutated_count);
        return false;
    }

    window_manager_finalize_mutated_views(mutated_views, mutated_count);
    return true;
}

bool window_manager_reconcile_windows_on_space(struct window_manager *wm, struct view *view, uint32_t *window_list, int window_count, bool inventory_succeeded)
{
    if (!inventory_succeeded || window_count < 0 || window_count == INT_MAX) return false;
    int capacity = window_count + 1;
    struct view **mutated_views = calloc((size_t) capacity, sizeof(struct view *));
    if (!mutated_views) return false;
    bool result = window_manager_reconcile_windows_on_space_with_storage(wm, view, window_list, window_count, true, mutated_views, capacity);
    free(mutated_views);
    return result;
}

void window_manager_validate_and_check_for_windows_on_space(struct space_manager *sm, struct window_manager *wm, uint64_t sid)
{
    struct view *view = space_manager_find_view(sm, sid);
    if (!view || view->layout == VIEW_FLOAT) return;

    int window_count = 0;
    bool inventory_succeeded = false;
    uint32_t *window_list = space_window_list_for_connection_with_status(&sid, 1, 0, &window_count, false, &inventory_succeeded);
    window_manager_reconcile_windows_on_space(wm, view, window_list, window_count, inventory_succeeded);
}

void window_manager_correct_for_mission_control_changes(struct space_manager *sm, struct window_manager *wm)
{
    int display_count;
    uint32_t *display_list = display_manager_active_display_list(&display_count);
    if (!display_list) return;

    float animation_duration = wm->window_animation_duration;
    wm->window_animation_duration = 0.0f;

    for (int i = 0; i < display_count; ++i) {
        uint32_t did = display_list[i];

        int space_count;
        uint64_t *space_list = display_space_list(did, &space_count);
        if (!space_list) continue;

        uint64_t sid = display_space_id(did);
        for (int j = 0; j < space_count; ++j) {
            if (space_list[j] == sid) {
                window_manager_validate_and_check_for_windows_on_space(sm, wm, sid);
            } else {
                space_manager_mark_view_invalid(sm, space_list[j]);
            }
        }
    }

    wm->window_animation_duration = animation_duration;
}

bool window_manager_handle_display_add_and_remove(struct space_manager *sm, struct window_manager *wm, uint32_t did)
{
    int space_count;
    uint64_t *space_list = display_space_list(did, &space_count);
    if (!space_list || space_count < 0) return false;
    /* Validate the same inventory we are about to populate, not an earlier
     * query that may have raced a display reconfiguration. */
    for (int i = 0; i < space_count; ++i) {
        if (event_loop_space_creation_needs_remap(space_list[i])) return false;
    }

    for (int i = 0; i < space_count; ++i) {
        if (space_is_user(space_list[i])) {
            int window_count;
            bool inventory_succeeded = false;
            uint32_t *window_list = space_window_list_for_connection_with_status(&space_list[i], 1, 0,
                                                                                  &window_count, false,
                                                                                  &inventory_succeeded);
            if (!inventory_succeeded || window_count < 0 || window_count >= INT_MAX) return false;
            struct view *view = space_manager_find_view(sm, space_list[i]);
            if (!view) return false;
            if (view->layout != VIEW_FLOAT) {
                int mutated_count = 0;
                int capacity = window_count + 1;
                struct view **mutated_views = calloc((size_t) capacity, sizeof(struct view *));
                if (!mutated_views) return false;
                window_manager_check_for_windows_on_space(wm, view, window_list, window_count, mutated_views, &mutated_count, capacity);
                window_manager_finalize_mutated_views(mutated_views, mutated_count);
                free(mutated_views);
            }
            break;
        }
    }

    uint64_t sid = display_space_id(did);
    for (int i = 0; i < space_count; ++i) {
        struct view *view = space_manager_find_view(sm, space_list[i]);
        if (!view) return false;
        if (space_list[i] == sid) {
            if (view->layout != VIEW_FLOAT) {
                view_update(view);
                view_flush(view);
            }
        } else if (view->layout != VIEW_FLOAT) {
            view_clear_flag(view, VIEW_IS_VALID);
        }
    }
    if (!sid) return false;

    // Adding or removing one display can move the menu bar or Dock on another
    // display without changing that display's CoreGraphics bounds. Recompute
    // visible Spaces on the other displays, and invalidate their inactive
    // Spaces so constrained singleton widths follow the new usable frames.
    space_manager_mark_other_display_spaces_invalid(sm, did);
    return true;
}

void window_manager_init(struct window_manager *wm)
{
    wm->system_element = AXUIElementCreateSystemWide();
    AXUIElementSetMessagingTimeout(wm->system_element, 1.0);

    wm->configured_ffm_mode = FFM_DISABLED;
    wm->ffm_menu_suspend_count = 0;
    wm->ffm_anonymous_menu_suspend_count = 0;
    window_manager_recompute_effective_ffm_mode(wm);
    wm->purify_mode = PURIFY_DISABLED;
    wm->window_origin_mode = WINDOW_ORIGIN_DEFAULT;
    wm->window_focus_fallback = WINDOW_FOCUS_FALLBACK_OFF;
    wm->enable_mff = false;
    wm->focus_wrap = false;
    wm->disable_management = false;
    wm->disable_window_sublayer_auto = false;
    wm->enable_window_opacity = false;
    wm->menubar_opacity = 1.0f;
    wm->active_window_opacity = 1.0f;
    wm->normal_window_opacity = 1.0f;
    wm->inactive_window_dim = 0.0f;
    wm->inactive_window_opacity = 1.0f;
    wm->dim_opacity_retry_after = 0;
    wm->window_opacity_duration = 0.0f;
    wm->window_animation_duration = 0.0f;
    wm->window_animation_easing = ease_out_circ_type;
    wm->enable_active_window_highlight = false;
    wm->active_window_highlight_color = rgba_color_from_hex(ACTIVE_WINDOW_HIGHLIGHT_COLOR_DEFAULT);
    wm->active_window_highlight_radius = ACTIVE_WINDOW_HIGHLIGHT_RADIUS_DEFAULT;
    wm->active_window_highlight_width = ACTIVE_WINDOW_HIGHLIGHT_WIDTH_DEFAULT;
    wm->insert_feedback_color = rgba_color_from_hex(0xffd75f5f);
    wm->insert_feedback_radius = INSERT_FEEDBACK_RADIUS_DEFAULT;
    wm->insert_feedback_width = INSERT_FEEDBACK_WIDTH_DEFAULT;

    table_init(&wm->application, 150, hash_wm, compare_wm);
    table_init(&wm->window, 150, hash_wm, compare_wm);
    table_init(&wm->managed_window, 150, hash_wm, compare_wm);
    table_init(&wm->window_lost_focused_event, 150, hash_wm, compare_wm);
    table_init(&wm->application_lost_front_switched_event, 150, hash_psn, compare_psn);
    table_init(&wm->window_animations_table, 150, hash_wm, compare_wm);
    table_init(&wm->insert_feedback, 150, hash_wm, compare_wm);
    pthread_mutex_init(&wm->window_animations_lock, NULL);
}

#ifdef TESTS
static bool (*window_manager_test_application_is_observable)(struct process *) = workspace_application_is_observable;
#endif

void window_manager_begin(struct space_manager *sm, struct window_manager *wm)
{
    NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
    table_for (struct process *process, g_process_manager.process, {
#ifdef TESTS
        if (window_manager_test_application_is_observable(process)) {
#else
        if (workspace_application_is_observable(process)) {
#endif
            // Preserve startup semantics if application creation or observation is retried asynchronously.
            process_initial_window_inventory_store(process, true);
            struct application *application = application_create(process);
            if (!application) {
                event_loop_schedule_application_launch_retry(process);
                continue;
            }

            if (application_observe(application)) {
                if (window_manager_add_application(wm, application)) {
                    process_launch_retries_reset(process);
                    window_manager_add_existing_application_windows(sm, wm, application, -1, NULL, NULL);
                } else {
                    application_unobserve(application);
                    application_destroy(application);
                    event_loop_schedule_application_launch_retry(process);
                }
            } else {
                bool ax_retry = application->ax_retry;

                application_unobserve(application);
                application_destroy(application);
                debug("%s: could not observe notifications for %s (%d) (%d)\n", __FUNCTION__, process->name, process->pid, ax_retry);

                //
                // NOTE(hankun): The accessibility API reports kAXErrorCannotComplete for applications that
                // are busy or have not settled yet. This is common when yabai is (re)started right after the
                // system wakes from sleep, and previously caused such applications to be dropped permanently.
                // Retry through the regular application-launched path instead, matching the behaviour of
                // EVENT_HANDLER(APPLICATION_LAUNCHED).
                //

                if (ax_retry) event_loop_schedule_application_launch_retry(process);
            }
        } else {
            debug("%s: %s (%d) is not observable, subscribing to activationPolicy changes\n", __FUNCTION__, process->name, process->pid);
            workspace_application_observe_activation_policy(g_workspace_context, process);
        }
    })
    [pool drain];

    struct window *window = window_manager_focused_window(wm);
    if (window) {
        wm->last_window_id = window->id;
        wm->focused_window_id = window->id;
        wm->focused_window_psn = window->application->psn;
        window_manager_set_window_opacity(wm, window, wm->active_window_opacity);
    }
    window_manager_refresh_active_window_highlight(wm);
    event_loop_active_window_highlight_target_did_change();
}
