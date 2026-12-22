// Included by hotkey_action.m to share verified focus and serialized action execution.
static NSArray *hotkey_running_applications_with_bundle(NSString *bundle_id)
{
    return [NSRunningApplication runningApplicationsWithBundleIdentifier:bundle_id];
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
static pid_t hotkey_read_front_pid(void)
{
    ProcessSerialNumber psn = {0};
    pid_t pid = 0;
    if (_SLPSGetFrontProcess(&psn) != noErr || GetProcessPID(&psn, &pid) != noErr) return 0;
    return pid;
}
#pragma clang diagnostic pop

static NSURL *hotkey_find_application_launch_url(NSString *bundle_id)
{
    NSURL *url = [[NSWorkspace sharedWorkspace] URLForApplicationWithBundleIdentifier:bundle_id];
    if (!url || ![[[NSBundle bundleWithURL:url] bundleIdentifier] isEqualToString:bundle_id]) return nil;
    return url;
}

static void hotkey_open_application_at_url(NSURL *url, void (^completion)(NSRunningApplication *, NSError *))
{
    NSWorkspaceOpenConfiguration *configuration = [NSWorkspaceOpenConfiguration configuration];
    configuration.activates = YES;
    configuration.createsNewApplicationInstance = NO;
    configuration.promptsUserIfNeeded = NO;
    [[NSWorkspace sharedWorkspace] openApplicationAtURL:url configuration:configuration completionHandler:completion];
}

#ifdef TESTS
static NSArray *(*hotkey_running_applications_for_bundle)(NSString *) = hotkey_running_applications_with_bundle;
static pid_t (*hotkey_application_front_pid)(void) = hotkey_read_front_pid;
static NSURL *(*hotkey_application_launch_url)(NSString *) = hotkey_find_application_launch_url;
static void (*hotkey_application_open)(NSURL *, void (^)(NSRunningApplication *, NSError *)) = hotkey_open_application_at_url;
static OSStatus (*hotkey_application_check_automation)(const AEAddressDesc *, AEEventClass, AEEventID, Boolean) =
    AEDeterminePermissionToAutomateTarget;
static OSStatus (*hotkey_application_send_event)(const AppleEvent *, AppleEvent *, AESendMode, long) = AESendMessage;
static uint64_t (*hotkey_application_active_space)(void) = space_manager_active_space;
static uint64_t *(*hotkey_application_window_spaces)(uint32_t, int *, bool *) = window_space_list_with_status;
static bool (*hotkey_application_space_visible)(uint64_t) = space_is_visible;
static bool (*hotkey_application_space_user)(uint64_t) = space_is_user;
static uint32_t (*hotkey_application_recent_window)(struct application *) = application_focused_window;
static bool (*hotkey_application_move_window)(struct space_manager *, struct window_manager *, struct window *, uint64_t, bool) =
    window_manager_send_window_to_space;
#else
#define hotkey_running_applications_for_bundle hotkey_running_applications_with_bundle
#define hotkey_application_front_pid hotkey_read_front_pid
#define hotkey_application_launch_url hotkey_find_application_launch_url
#define hotkey_application_open hotkey_open_application_at_url
#define hotkey_application_check_automation AEDeterminePermissionToAutomateTarget
#define hotkey_application_send_event AESendMessage
#define hotkey_application_active_space space_manager_active_space
#define hotkey_application_window_spaces window_space_list_with_status
#define hotkey_application_space_visible space_is_visible
#define hotkey_application_space_user space_is_user
#define hotkey_application_recent_window application_focused_window
#define hotkey_application_move_window window_manager_send_window_to_space
#endif

static NSRunningApplication *hotkey_find_running_application(NSString *bundle_id, pid_t front_pid)
{
    NSRunningApplication *best = nil;
    for (NSRunningApplication *application in hotkey_running_applications_for_bundle(bundle_id)) {
        pid_t pid = application.processIdentifier;
        if (pid <= 0 || application.terminated || ![application.bundleIdentifier isEqualToString:bundle_id]) continue;
        if (pid == front_pid) return application;
        if (!best || pid < best.processIdentifier) best = application;
    }
    return best;
}

static pthread_mutex_t hotkey_application_launch_lock = PTHREAD_MUTEX_INITIALIZER;
static NSMutableSet *hotkey_application_pending_launches;

static void hotkey_finish_application_launch(NSString *bundle_id)
{
    pthread_mutex_lock(&hotkey_application_launch_lock);
    [hotkey_application_pending_launches removeObject:bundle_id];
    if (![hotkey_application_pending_launches count]) {
        [hotkey_application_pending_launches release];
        hotkey_application_pending_launches = nil;
    }
    pthread_mutex_unlock(&hotkey_application_launch_lock);
}

static bool hotkey_launch_application(NSString *bundle_id)
{
    pthread_mutex_lock(&hotkey_application_launch_lock);
    if ([hotkey_application_pending_launches containsObject:bundle_id]) {
        pthread_mutex_unlock(&hotkey_application_launch_lock);
        return true;
    }
    if (!hotkey_application_pending_launches) hotkey_application_pending_launches = [[NSMutableSet alloc] init];
    bool tracked = hotkey_application_pending_launches != nil;
    if (tracked) [hotkey_application_pending_launches addObject:bundle_id];
    pthread_mutex_unlock(&hotkey_application_launch_lock);
    if (!tracked) return false;

    NSURL *url = hotkey_application_launch_url(bundle_id);
    if (!url) {
        hotkey_finish_application_launch(bundle_id);
        return false;
    }
    // The workspace owns the copied completion (and its NSString), not the keymap or action job.
    hotkey_application_open(url, ^(NSRunningApplication *application, NSError *error) {
        if (!application || error) debug("hotkey application launch failed: %s\n", [bundle_id UTF8String]);
        hotkey_finish_application_launch(bundle_id);
    });
    return true;
}

static bool hotkey_request_new_window(pid_t pid)
{
    if (pid <= 0 || pid == getpid()) return false;
    AEAddressDesc target = {0};
    AppleEvent event = {0}, reply = {0};
    OSType object_class = cWindow;
    SInt32 application_error = 0;
    Size error_size = 0;
    bool accepted = false;
    if (AECreateDesc(typeKernelProcessID, &pid, sizeof(pid), &target) != noErr) goto done;
    // A hotkey may use an existing Automation grant but never asks for one.
    if (hotkey_application_check_automation(&target, kAECoreSuite, kAECreateElement, false) != noErr) goto done;
    if (AECreateAppleEvent(kAECoreSuite, kAECreateElement, &target, kAutoGenerateReturnID,
                           kAnyTransactionID, &event) != noErr ||
        AEPutParamPtr(&event, keyAEObjectClass, typeType, &object_class, sizeof(object_class)) != noErr) goto done;

    // Permission can change after the check, so the send must also suppress consent prompts.
    // Wait at most 30 ticks (0.5 seconds) for a reply on the action worker, not the tap or main thread.
    if (hotkey_application_send_event(&event, &reply, kAEWaitReply | kAEDoNotPromptForUserConsent, 30) == noErr &&
        reply.descriptorType == typeAppleEvent) {
        OSStatus status = AEGetParamPtr(&reply, keyErrorNumber, typeSInt32, NULL, &application_error,
                                        sizeof(application_error), &error_size);
        accepted = status == errAEDescNotFound ||
                   (status == noErr && error_size == sizeof(application_error) && application_error == noErr);
    }
done:
    if (reply.dataHandle) AEDisposeDesc(&reply);
    if (event.dataHandle) AEDisposeDesc(&event);
    if (target.dataHandle) AEDisposeDesc(&target);
    return accepted;
}

enum hotkey_application_window_rank
{
    HOTKEY_APPLICATION_WINDOW_INELIGIBLE = -1,
    HOTKEY_APPLICATION_WINDOW_CURRENT,
    HOTKEY_APPLICATION_WINDOW_VISIBLE,
    HOTKEY_APPLICATION_WINDOW_OTHER
};

static enum hotkey_application_window_rank hotkey_rank_application_window(struct window *window, uint64_t active_sid,
                                                                          bool summon)
{
    if (!window->id || !window->ref || window->scratchpad || !hotkey_focus_candidate(window) ||
        !window_manager_is_window_eligible(window) || (summon && window_check_flag(window, WINDOW_FULLSCREEN))) {
        return HOTKEY_APPLICATION_WINDOW_INELIGIBLE;
    }
    int count = 0;
    bool known = false;
    uint64_t *spaces = hotkey_application_window_spaces(window->id, &count, &known);
    if (!known || count <= 0 || !spaces || !spaces[0]) return HOTKEY_APPLICATION_WINDOW_INELIGIBLE;
    for (int i = 0; i < count; ++i) {
        if (spaces[i] == active_sid) return HOTKEY_APPLICATION_WINDOW_CURRENT;
    }
    if (summon && (count != 1 || window_check_flag(window, WINDOW_STICKY) || !hotkey_application_space_user(spaces[0]))) {
        return HOTKEY_APPLICATION_WINDOW_INELIGIBLE;
    }
    for (int i = 0; i < count; ++i) {
        if (spaces[i] && hotkey_application_space_visible(spaces[i])) return HOTKEY_APPLICATION_WINDOW_VISIBLE;
    }
    return HOTKEY_APPLICATION_WINDOW_OTHER;
}

static unsigned hotkey_application_window_recency(uint32_t wid, uint32_t recent)
{
    if (wid == recent) return 0;
    if (wid == g_window_manager.last_window_id) return 1;
    return 2;
}

static struct window *hotkey_select_application_window(struct application *application, uint64_t active_sid,
                                                        uint32_t cycle_from, bool summon)
{
    uint32_t recent = hotkey_application_recent_window(application);
    struct window *best = NULL, *first = NULL, *next = NULL;
    bool cycle_from_eligible = false;
    enum hotkey_application_window_rank best_rank = HOTKEY_APPLICATION_WINDOW_OTHER;
    unsigned best_recency = UINT_MAX;
    table_for (struct window *window, g_window_manager.window, {
        if (window->application != application) continue;
        enum hotkey_application_window_rank rank = hotkey_rank_application_window(window, active_sid, summon);
        if (rank == HOTKEY_APPLICATION_WINDOW_INELIGIBLE) continue;
        unsigned recency = hotkey_application_window_recency(window->id, recent);
        if (!best || rank < best_rank || (rank == best_rank &&
            (recency < best_recency || (recency == best_recency && window->id < best->id)))) {
            best = window;
            best_rank = rank;
            best_recency = recency;
        }
        if (cycle_from) {
            if (window->id == cycle_from) cycle_from_eligible = true;
            if (!first || window->id < first->id) first = window;
            if (window->id > cycle_from && (!next || window->id < next->id)) next = window;
        }
    });
    return cycle_from_eligible ? (next ? next : first) : best;
}

static bool hotkey_activate_application(NSRunningApplication *application)
{
    if (application.terminated) return false;
    if (application.hidden && ![application unhide]) return false;
    pid_t pid = application.processIdentifier;
    if (hotkey_application_front_pid() == pid) return true;
    if (![application activateWithOptions:0]) return false;
    if (hotkey_application_front_pid() == pid) return true;
    // There may be no focused-window notification for an app without an eligible window.
    const struct timespec delay = { .tv_nsec = 12 * NSEC_PER_MSEC };
    nanosleep(&delay, NULL);
    return hotkey_application_front_pid() == pid;
}

static bool hotkey_focus_application_window(NSRunningApplication *application, struct window *window)
{
    if (application.terminated || application.hidden || !hotkey_focus_candidate(window)) return false;
    if (hotkey_focus_confirmed(window)) return true;
    hotkey_raise(&window->application->psn, window->id, window->ref);
    if (hotkey_await_focus(window)) return true;
    if (application.terminated || application.hidden || !hotkey_focus_candidate(window)) return false;
    (void)[application activateWithOptions:0];
    return hotkey_await_focus(window);
}

static bool hotkey_execute_application_action(enum hotkey_application_action action, const char *identifier)
{
    @autoreleasepool {
        NSString *bundle_id = @(identifier);
        if (![bundle_id length]) return false;
        pid_t front = hotkey_application_front_pid();
        NSRunningApplication *running = hotkey_find_running_application(bundle_id, front);
        if (!running) return action == HOTKEY_APPLICATION_FOCUS_OR_LAUNCH && hotkey_launch_application(bundle_id);
        if (running.terminated) return false;

        pid_t pid = running.processIdentifier;
        bool focus = action == HOTKEY_APPLICATION_FOCUS_OR_LAUNCH || action == HOTKEY_APPLICATION_FOCUS_OR_HIDE;
        bool summon = action == HOTKEY_APPLICATION_SUMMON;
        if (action == HOTKEY_APPLICATION_NEW_WINDOW) return running.finishedLaunching && hotkey_request_new_window(pid);
        if (action == HOTKEY_APPLICATION_FOCUS_OR_HIDE && !running.hidden && hotkey_application_front_pid() == pid) {
            return [running hide];
        }
        if (running.hidden) return focus && hotkey_activate_application(running);

        uint64_t active_sid = hotkey_application_active_space();
        if (summon && (!active_sid || !hotkey_application_space_user(active_sid))) return false;
        struct application *application = window_manager_find_application(&g_window_manager, pid);
        if (!application) return focus && hotkey_activate_application(running);
        struct window *focused = action == HOTKEY_APPLICATION_CYCLE && front == pid
                               ? hotkey_focused_window(&g_window_manager) : NULL;
        uint32_t cycle_from = focused && focused->application == application ? focused->id : 0;
        struct window *window = hotkey_select_application_window(application, active_sid, cycle_from, summon);
        if (!window) return focus && hotkey_activate_application(running);
        if (summon) {
            enum hotkey_application_window_rank rank = hotkey_rank_application_window(window, active_sid, true);
            if (rank == HOTKEY_APPLICATION_WINDOW_INELIGIBLE || hotkey_application_active_space() != active_sid) return false;
            if (rank != HOTKEY_APPLICATION_WINDOW_CURRENT) {
                if (!hotkey_application_move_window(&g_space_manager, &g_window_manager, window, active_sid, false)) return false;
                if (hotkey_rank_application_window(window, active_sid, true) != HOTKEY_APPLICATION_WINDOW_CURRENT) {
                    // The normal move path may have updated tiling; let reconciliation repair it.
                    declarative_configuration_request_reconcile();
                    return false;
                }
                menu_bar_manager_mark_dirty(MENU_BAR_DIRTY_WINDOW | MENU_BAR_DIRTY_SPACE);
                if (hotkey_application_active_space() != active_sid) return false;
            }
        }
        return hotkey_focus_application_window(running, window);
    }
}
