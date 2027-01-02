#define SCRPT_ADD_LOAD_OPT      "--load-sa"
#define SCRPT_ADD_UNINSTALL_OPT "--uninstall-sa"
#define SERVICE_INSTALL_OPT     "--install-service"
#define SERVICE_UNINSTALL_OPT   "--uninstall-service"
#define SERVICE_START_OPT       "--start-service"
#define SERVICE_RESTART_OPT     "--restart-service"
#define SERVICE_STOP_OPT        "--stop-service"
#include "window_picker.m"
#include "workspace_overview.m"
#include "command_palette.m"
#define PALETTE_OPT_LONG        "--palette"
#define CLIENT_OPT_LONG         "--message"
#define CLIENT_OPT_SHRT         "-m"
#define CONFIG_OPT_LONG         "--config"
#define CONFIG_OPT_SHRT         "-c"
#define NATIVE_CONFIG_OPT_LONG  "--config-jsonc"
#define DEBUG_VERBOSE_OPT_LONG  "--verbose"
#define DEBUG_VERBOSE_OPT_SHRT  "-V"
#define VERSION_OPT_LONG        "--version"
#define VERSION_OPT_SHRT        "-v"
#define HELP_OPT_LONG           "--help"
#define HELP_OPT_SHRT           "-h"
#define DOCTOR_OPT_LONG         "--doctor"

#define CLIENT_RESPONSE_INACTIVITY_TIMEOUT_MS 30000

#ifndef YABAI_VERSION
#define YABAI_VERSION "0.0.1"
#endif

struct signal *g_signal_event[SIGNAL_TYPE_COUNT];
struct process_manager g_process_manager;
struct display_manager g_display_manager;
struct window_manager g_window_manager;
struct space_manager g_space_manager;
struct memory_pool g_signal_storage;
struct mouse_state g_mouse_state;
struct event_loop g_event_loop;
void *g_workspace_context;

enum mission_control_mode g_mission_control_mode;
int g_layer_normal_window_level;
int g_layer_below_window_level;
int g_layer_above_window_level;
uint8_t *g_event_bytes;

char g_sa_socket_file[MAXLEN];
char g_socket_file[MAXLEN];
char g_config_file[4096];
char g_native_config_file[PATH_MAX];
char g_lock_file[MAXLEN];
struct declarative_startup_state g_declarative_startup;
static bool g_native_config_explicit;
static int g_lock_fd = -1;

int g_connection;
bool g_verbose;
pid_t g_pid;

static int client_read_response_fd(int sockfd, FILE *standard_output, FILE *standard_error,
                                   uint32_t inactivity_timeout_ms)
{
    struct daemon_response_frame frame = {0};
    uint64_t deadline = socket_io_deadline_after_ms(inactivity_timeout_ms);
    if (!socket_io_read_exact_until(sockfd, &frame, sizeof(frame), deadline) ||
        !daemon_response_frame_is_valid(&frame)) return EXIT_FAILURE;

    int result = frame.failed ? EXIT_FAILURE : EXIT_SUCCESS;
    FILE *output = frame.failed ? standard_error : standard_output;
    size_t remaining = frame.length;
    bool first_byte = true;
    char rsp[BUFSIZ];

    while (remaining) {
        size_t capacity = remaining < sizeof(rsp) ? remaining : sizeof(rsp);
        size_t bytes_read = 0;
        deadline = socket_io_deadline_after_ms(inactivity_timeout_ms);
        if (socket_io_read_some_until(sockfd, rsp, capacity, deadline, &bytes_read) != SOCKET_IO_READ_DATA ||
            !bytes_read || bytes_read > remaining) return EXIT_FAILURE;

        size_t offset = 0;
        if (first_byte) {
            first_byte = false;
            if (frame.failed && rsp[0] == FAILURE_MESSAGE[0]) offset = 1;
        }

        size_t output_length = bytes_read - offset;
        if ((output_length && fwrite(rsp + offset, 1, output_length, output) != output_length) ||
            fflush(output) != 0) return EXIT_FAILURE;
        remaining -= bytes_read;
    }

    return result;
}

// Wait indefinitely between events, not within a frame. Buffer one complete
// notification so a disconnected slow reader never prints a partial JSON line.
static int client_read_subscription(int fd, FILE *out, FILE *errors)
{
    for (bool first = true; ; first = false) {
        if (!first) {
            struct pollfd peer = { .fd = fd, .events = POLLIN };
            int ready;
            do { ready = poll(&peer, 1, -1); } while (ready < 0 && errno == EINTR);
            if (ready < 1) return EXIT_FAILURE;
        }
        struct daemon_response_frame frame;
        uint64_t deadline = socket_io_deadline_after_ms(CLIENT_RESPONSE_INACTIVITY_TIMEOUT_MS);
        if (!socket_io_read_exact_until(fd, &frame, sizeof(frame), deadline) ||
            !daemon_response_frame_is_valid(&frame) || !frame.length || frame.length > WORKSPACE_STATE_MAX_BYTES)
            return EXIT_FAILURE;
        char *line = malloc(frame.length);
        if (!line) return EXIT_FAILURE;
        bool complete = socket_io_read_exact_until(fd, line, frame.length, deadline);
        if (complete && frame.failed) {
            size_t skip = line[0] == FAILURE_MESSAGE[0];
            fwrite(line + skip, 1, frame.length - skip, errors);
        }
        bool printed = complete && !frame.failed && line[frame.length - 1] == '\n' &&
                       fwrite(line, 1, frame.length, out) == frame.length && fflush(out) == 0;
        free(line);
        if (!printed) return EXIT_FAILURE;
    }
}

static int client_send_message(int argc, char *const *argv)
{
    if (argc <= 1) {
        error("yabai-msg: no arguments given! abort..\n");
    }

    struct yabai_runtime_paths runtime_paths;
    if (!yabai_runtime_prepare_for_real_uid(NULL, true, &runtime_paths)) {
        error("yabai-msg: could not prepare secure runtime directory! abort..\n");
    }

    size_t message_length = (size_t) argc;
    if (message_length > DAEMON_MESSAGE_MAX_LENGTH) {
        error("yabai-msg: message exceeds protocol limit! abort..\n");
    }
    for (int i = 1; i < argc; ++i) {
        size_t argument_length = strlen(argv[i]);
        if (argument_length > DAEMON_MESSAGE_MAX_LENGTH - message_length) {
            error("yabai-msg: message exceeds protocol limit! abort..\n");
        }
        message_length += argument_length;
    }

    int wire_message_length = (int) message_length;
    char *message = malloc(sizeof(wire_message_length) + message_length);
    if (!message) error("yabai-msg: failed to allocate message buffer! abort..\n");
    char *temp = sizeof(wire_message_length) + message;

    memcpy(message, &wire_message_length, sizeof(wire_message_length));
    for (int i = 1; i < argc; ++i) {
        size_t argument_length = strlen(argv[i]);
        memcpy(temp, argv[i], argument_length);
        temp += argument_length;
        *temp++ = '\0';
    }
    *temp++ = '\0';

    int sockfd;

    if (!socket_open(&sockfd)) {
        error("yabai-msg: failed to open socket..\n");
    }

    if (!socket_connect(sockfd, runtime_paths.daemon_socket)) {
        error("yabai-msg: failed to connect to socket..\n");
    }

    uint64_t deadline = socket_io_deadline_after_ms(SOCKET_IO_PRODUCTION_TIMEOUT_MS);
    if (!socket_io_write_all_until(sockfd, message, sizeof(wire_message_length) + message_length, deadline)) {
        error("yabai-msg: failed to send data..\n");
    }

    bool streaming = strcmp(argv[1], "subscribe") == 0;
    if (!streaming) shutdown(sockfd, SHUT_WR);
    free(message);

    int result = streaming ? client_read_subscription(sockfd, stdout, stderr)
                           : client_read_response_fd(sockfd, stdout, stderr, CLIENT_RESPONSE_INACTIVITY_TIMEOUT_MS);
    socket_close(sockfd);
    return result;
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
static inline bool configure_settings_and_acquire_lock(void)
{
    struct yabai_runtime_paths runtime_paths;
    if (!yabai_runtime_prepare_for_real_uid(NULL, true, &runtime_paths) ||
        snprintf(g_sa_socket_file, sizeof(g_sa_socket_file), "%s", runtime_paths.sa_socket) >= (int) sizeof(g_sa_socket_file) ||
        snprintf(g_socket_file, sizeof(g_socket_file), "%s", runtime_paths.daemon_socket) >= (int) sizeof(g_socket_file) ||
        snprintf(g_lock_file, sizeof(g_lock_file), "%s", runtime_paths.daemon_lock) >= (int) sizeof(g_lock_file)) {
        error("yabai: could not prepare secure runtime directory! abort..\n");
    }

    NSApplicationLoad();
    g_pid = getpid();
    g_event_bytes = calloc(1, 0x100);
    if (!g_event_bytes) error("yabai: could not allocate event storage! abort..\n");
    g_connection = SLSMainConnectionID();
    g_layer_normal_window_level = CGWindowLevelForKey(LAYER_NORMAL);
    g_layer_below_window_level  = CGWindowLevelForKey(LAYER_BELOW);
    g_layer_above_window_level  = CGWindowLevelForKey(LAYER_ABOVE);
    CGSGetConnectionPortById    = macho_find_symbol("/System/Library/PrivateFrameworks/SkyLight.framework/Versions/A/SkyLight", "_CGSGetConnectionPortById");
    SLSPerformAsynchronousBridgedWindowManagementOperation = macho_find_symbol("/System/Library/PrivateFrameworks/SkyLight.framework/Versions/A/SkyLight", "__ZL54SLSPerformAsynchronousBridgedWindowManagementOperationP47SLSAsynchronousBridgedWindowManagementOperation");

    signal(SIGCHLD, SIG_IGN);
    signal(SIGPIPE, SIG_IGN);
    CGSetLocalEventsSuppressionInterval(0.0f);
    CGEnableEventStateCombining(false);
    mouse_state_init(&g_mouse_state);

    g_lock_fd = yabai_runtime_acquire_lock(g_lock_file, getuid());
    if (g_lock_fd == -1) {
        error("yabai: could not securely acquire lock-file! abort..\n");
    }
    return true;
}
#pragma clang diagnostic pop

static void print_declarative_diagnostic(const struct declarative_error *diagnostic)
{
    declarative_report_error(stderr, diagnostic);
}

static bool capture_invocation_path(const char *path, char output[PATH_MAX], struct declarative_error *diagnostic)
{
    char cwd[PATH_MAX];
    if (path && path[0] == '/') return declarative_startup_capture_path(path, NULL, output, diagnostic);
    if (!getcwd(cwd, sizeof(cwd))) {
        memset(diagnostic, 0, sizeof(*diagnostic));
        diagnostic->stage = DECLARATIVE_ERROR_PATH;
        snprintf(diagnostic->json_path, sizeof(diagnostic->json_path), "%s", "$");
        snprintf(diagnostic->message, sizeof(diagnostic->message), "could not capture current directory");
        return false;
    }
    return declarative_startup_capture_path(path, cwd, output, diagnostic);
}

// Capture the ordinary message protocol without exiting on an error; the
// native picker needs to show that error while keeping its query and selection.
static NSData *client_palette_request(NSArray<NSString *> *arguments, uint32_t timeoutMS, NSString **failure)
{
    NSMutableData *message = [NSMutableData data];
    static const char zero = '\0';
    if (failure) *failure = @"Invalid palette request.";
    for (NSString *argument in arguments) {
        NSData *bytes = [argument dataUsingEncoding:NSUTF8StringEncoding];
        if (!bytes.length || bytes.length > DAEMON_MESSAGE_MAX_LENGTH || memchr(bytes.bytes, 0, bytes.length) ||
            message.length + bytes.length + 2 > DAEMON_MESSAGE_MAX_LENGTH) return nil;
        [message appendData:bytes];
        [message appendBytes:&zero length:1];
    }
    if (!message.length) return nil;
    [message appendBytes:&zero length:1];

    struct yabai_runtime_paths paths;
    int fd;
    if (failure) *failure = @"The yabai daemon is unavailable.";
    if (!yabai_runtime_prepare_for_real_uid(NULL, false, &paths) || !socket_open(&fd)) return nil;
    int flags = fcntl(fd, F_GETFL);
    uint64_t deadline = socket_io_deadline_after_ms(timeoutMS);
    if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0 ||
        !socket_io_connect_until(fd, paths.daemon_socket, deadline)) {
        socket_close(fd);
        return nil;
    }

    NSData *data = nil;
    const int length = (int)message.length;
    struct daemon_response_frame frame;
    if (failure) *failure = @"Yabai didn’t return a complete response. Check the result before retrying.";
    if (socket_io_write_all_until(fd, &length, sizeof(length), deadline) &&
        socket_io_write_all_until(fd, message.bytes, message.length, deadline) && shutdown(fd, SHUT_WR) == 0 &&
        socket_io_read_exact_until(fd, &frame, sizeof(frame), deadline) && daemon_response_frame_is_valid(&frame) &&
        frame.length <= 2U * 1024U * 1024U) {
        NSMutableData *payload = [NSMutableData dataWithLength:frame.length];
        if (payload && (!frame.length || socket_io_read_exact_until(fd, payload.mutableBytes, frame.length, deadline))) {
            if (!frame.failed) data = payload;
            else if (failure) {
                const char *bytes = payload.bytes;
                NSUInteger offset = payload.length && bytes[0] == DAEMON_MESSAGE_FAILURE_MARKER ? 1 : 0;
                NSString *reply = payload.length > offset ? [[[NSString alloc] initWithBytes:bytes + offset
                    length:payload.length - offset encoding:NSUTF8StringEncoding] autorelease] : nil;
                *failure = reply.length ? [reply stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet] : @"Yabai rejected the command.";
            }
        }
    }
    socket_close(fd);
    if (data && failure) *failure = nil;
    return data;
}

static PaletteShortcutHints *client_palette_shortcuts_from_data(NSData *data)
{
    if (!data) return nil;
    NSDictionary *snapshot = palette_dictionary([NSJSONSerialization JSONObjectWithData:data options:0 error:NULL]);
    if (!snapshot) return nil;
    TISInputSourceRef input = TISCopyCurrentKeyboardLayoutInputSource();
    CFDataRef layoutData = input ? TISGetInputSourceProperty(input, kTISPropertyUnicodeKeyLayoutData) : NULL;
    const UCKeyboardLayout *layout = cf_is_type(layoutData, CFDataGetTypeID()) ? (const UCKeyboardLayout *) CFDataGetBytePtr(layoutData) : NULL;
    UInt32 keyboardType = (UInt32) LMGetKbdType();
    PaletteShortcutHints *hints = palette_shortcut_hints(snapshot, ^NSString *(NSDictionary *binding) {
        NSArray *modifiers = palette_array(binding[@"modifiers"]);
        if (![binding[@"keycode"] isKindOfClass:NSNumber.class] || !modifiers) return nil;
        uint16_t code = [binding[@"keycode"] unsignedShortValue];
        NSString *key = hotkey_cheat_sheet_key_label(code, layout, keyboardType);
        return palette_chord(modifiers, key ?: [NSString stringWithFormat:@"0x%02x", (unsigned int) code]);
    });
    if (input) CFRelease(input);
    return hints;
}

static PaletteShortcutHints *client_palette_shortcuts(void)
{
    return client_palette_shortcuts_from_data(client_palette_request(@[@"keyboard", @"--list"], 120, NULL));
}

static int client_run_palette(int argc, char **argv)
{
    @autoreleasepool {
        PaletteRequest request = ^NSData *(NSArray<NSString *> *args, uint32_t timeoutMS, NSString **failure) {
            return client_palette_request(args, timeoutMS, failure);
        };
        if (argc == 2) {
            NSDictionary *overview = palette_pick(client_palette_shortcuts(), request, ^NSDictionary *{
                return overview_inventory_with_query(^NSArray *(NSString *section, NSString *fields) {
                    return palette_array(palette_action_query(request, @[section, fields]));
                });
            });
            return overview ? overview_run_with_inventory(nil, overview) : EXIT_SUCCESS;
        } else if ((argc == 3 || argc == 4) && string_equals(argv[2], "--alfred")) {
            NSString *query = argc == 4 ? @(argv[3]) : @"";
            if (!query) error("yabai: palette query must be UTF-8.\n");
            NSArray *recents = palette_recent_entries();
            BOOL wantsTabs = palette_wants_tabs(query, recents);
            __block NSDictionary *base = nil, *safari = nil;
            __block NSData *shortcutData = nil;
            dispatch_group_t group = dispatch_group_create();
            dispatch_queue_t queue = dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0);
            dispatch_group_async(group, queue, ^{
                @autoreleasepool {
                    NSMutableDictionary *inv = [NSMutableDictionary dictionaryWithDictionary:palette_inventory(request)];
                    inv[@"recents"] = recents;
                    inv[@"templates"] = palette_template_names();
                    base = [inv retain];
                }
            });
            dispatch_group_async(group, queue, ^{
                @autoreleasepool {
                    shortcutData = [client_palette_request(@[@"keyboard", @"--list"], 120, NULL) retain];
                }
            });
            if (wantsTabs) {
                dispatch_group_async(group, queue, ^{
                    @autoreleasepool {
                        safari = [palette_safari_inventory_with_options(NO, nil) retain];
                    }
                });
            }
            dispatch_group_wait(group, DISPATCH_TIME_FOREVER);
            dispatch_release(group);
            [base autorelease];
            [safari autorelease];
            [shortcutData autorelease];
            NSMutableDictionary *inventory = [NSMutableDictionary dictionaryWithDictionary:base ?: @{}];
            if (safari) {
                [inventory addEntriesFromDictionary:safari];
                if (!safari[@"tabNotice"]) palette_prune_stale_tab_recents(safari[@"tabs"]);
            }
            NSData *json = palette_alfred_json(query, inventory, client_palette_shortcuts_from_data(shortcutData));
            return json && fwrite(json.bytes, 1, json.length, stdout) == json.length &&
                   fputc('\n', stdout) != EOF && fflush(stdout) != EOF ? EXIT_SUCCESS : EXIT_FAILURE;
        } else if (argc == 4 && string_equals(argv[2], "--run")) {
            NSString *identifier = @(argv[3]);
            if (!identifier) error("yabai: palette selection must be UTF-8.\n");
            if ([identifier isEqual:@"overview"]) return overview_run(nil);
            NSString *failure = nil;
            if ([identifier hasPrefix:@"template:"]) {
                NSDictionary *preview = palette_template_preview(request, [identifier substringFromIndex:9], &failure);
                if (preview) {
                    [NSApplication sharedApplication];
                    [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
                    palette_install_edit_menu();
                    palette_activate_for_alert();
                    if (palette_confirm_template(preview)) failure = palette_template_apply(request, preview);
                } else if (!failure) failure = @"Couldn’t load the template preview.";
            } else if ([identifier isEqual:@"mark"]) {
                NSDictionary *window = palette_mark_target(request);
                if (window) {
                    [NSApplication sharedApplication];
                    [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
                    palette_install_edit_menu();
                    palette_activate_for_alert();
                    NSDictionary *edit = palette_prompt_mark(window);
                    if (edit) failure = palette_set_mark(request, window, edit);
                } else failure = @"Focus a window before assigning a mark.";
            } else {
                failure = palette_execute(identifier, request);
                if (!failure) palette_record_recent(identifier);
            }
            if (failure) error("yabai: %s\n", failure.UTF8String);
            return EXIT_SUCCESS;
        }
        error("Usage: yabai --palette [--alfred [query] | --run <id>]\n");
    }
}

static void parse_arguments(int argc, char **argv)
{
    if (string_equals(argv[1], PALETTE_OPT_LONG)) exit(client_run_palette(argc, argv));

    enum declarative_primary_action primary_action = declarative_primary_action_classify(argc, argv);

    if (primary_action == DECLARATIVE_PRIMARY_INVALID_CHECK) {
        struct declarative_error diagnostic = { .stage = DECLARATIVE_ERROR_PATH };
        snprintf(diagnostic.json_path, sizeof(diagnostic.json_path), "%s", "$");
        snprintf(diagnostic.message, sizeof(diagnostic.message), "--check-config requires exactly one path and cannot be combined with other arguments");
        print_declarative_diagnostic(&diagnostic);
        exit(EXIT_FAILURE);
    }

    if ((string_equals(argv[1], HELP_OPT_LONG)) ||
        (string_equals(argv[1], HELP_OPT_SHRT))) {
        fprintf(stdout, "Usage: yabai [option]\n"
                        "Options:\n"
                        "    --load-sa              Install and load the scripting-addition.\n"
                        "    --uninstall-sa         Uninstall the scripting-addition.\n"
                        "    --install-service      Write launchd service file to disk.\n"
                        "    --uninstall-service    Remove launchd service file from disk.\n"
                        "    --start-service        Enable, load, and start the launchd service.\n"
                        "    --restart-service      Attempts to restart the service instance.\n"
                        "    --stop-service         Stops a running instance of the service.\n"
                        "    --message, -m <msg>    Send message to a running instance of yabai.\n"
                        "    --config, -c <config>  Use the specified configuration file.\n"
                        "    --config-jsonc <config> Use the specified native JSONC configuration file.\n"
                        "    --check-config <config> Validate JSONC schema only; exit 0 if valid, nonzero otherwise.\n"
                        "    --doctor               Run read-only installation and compatibility diagnostics.\n"
                        "    --palette              Search commands, windows, Spaces and Safari tabs.\n"
                        "    --palette --alfred [query]  Write results as Alfred Script Filter JSON.\n"
                        "    --palette --run <id>   Run a palette selection.\n"
                        "    --verbose, -V          Output debug information to stdout.\n"
                        "    --version, -v          Print version to stdout and exit.\n"
                        "    --help, -h             Print options to stdout and exit.\n"
                        "Type `man yabai` for more information, or visit: "
                        "https://github.com/markfeinstein/yabai/blob/main/doc/yabai.asciidoc\n");
        exit(EXIT_SUCCESS);
    }

    if ((string_equals(argv[1], VERSION_OPT_LONG)) ||
        (string_equals(argv[1], VERSION_OPT_SHRT))) {
        fprintf(stdout, "yabai-v%s\n", YABAI_VERSION);
        exit(EXIT_SUCCESS);
    }

    if (string_equals(argv[1], DOCTOR_OPT_LONG)) {
        if (argc != 2) error("yabai: option '%s' does not accept arguments!\n", DOCTOR_OPT_LONG);
        exit(doctor_run());
    }

    if ((string_equals(argv[1], CLIENT_OPT_LONG)) ||
        (string_equals(argv[1], CLIENT_OPT_SHRT))) {
        if (argc >= 4 && string_equals(argv[2], "window") && string_equals(argv[3], "--hints")) {
            @autoreleasepool {
                exit(argc > 5 ? 1 : picker_run(argc == 5 ? [NSString stringWithUTF8String:argv[4]] : @"focus"));
            }
        }
        if (argc >= 4 && string_equals(argv[2], "space") && string_equals(argv[3], "--overview")) {
            @autoreleasepool {
                exit(argc > 5 ? 1 : overview_run(argc == 5 ? [NSString stringWithUTF8String:argv[4]] : nil));
            }
        }
        exit(client_send_message(argc-1, argv+1));
    }

    if (string_equals(argv[1], SCRPT_ADD_UNINSTALL_OPT)) {
        exit(scripting_addition_uninstall());
    }

    if (string_equals(argv[1], SCRPT_ADD_LOAD_OPT)) {
        exit(scripting_addition_load());
    }

    if (string_equals(argv[1], SERVICE_INSTALL_OPT)) {
        exit(service_install());
    }

    if (string_equals(argv[1], SERVICE_UNINSTALL_OPT)) {
        exit(service_uninstall());
    }

    if (string_equals(argv[1], SERVICE_START_OPT)) {
        exit(service_start());
    }

    if (string_equals(argv[1], SERVICE_RESTART_OPT)) {
        exit(service_restart());
    }

    if (string_equals(argv[1], SERVICE_STOP_OPT)) {
        exit(service_stop());
    }

    if (primary_action == DECLARATIVE_PRIMARY_CHECK) {
        char path[PATH_MAX];
        struct declarative_error diagnostic = {0};
        struct declarative_config_model *model = NULL;
        if (!capture_invocation_path(argv[2], path, &diagnostic) ||
            !declarative_config_parse_file(path, &model, &diagnostic)) {
            print_declarative_diagnostic(&diagnostic);
            declarative_config_destroy(model);
            exit(EXIT_FAILURE);
        }
        declarative_config_destroy(model);
        fputs("configuration is valid; runtime preparation was not checked\n", stdout);
        exit(EXIT_SUCCESS);
    }

    for (int i = 1; i < argc; ++i) {
        char *opt = argv[i];

        if ((string_equals(opt, DEBUG_VERBOSE_OPT_LONG)) ||
            (string_equals(opt, DEBUG_VERBOSE_OPT_SHRT))) {
            g_verbose = true;
        } else if ((string_equals(opt, CONFIG_OPT_LONG)) ||
                   (string_equals(opt, CONFIG_OPT_SHRT))) {
            char *val = i < argc - 1 ? argv[++i] : NULL;
            if (!val) error("yabai: option '%s|%s' requires an argument!\n", CONFIG_OPT_LONG, CONFIG_OPT_SHRT);
            snprintf(g_config_file, sizeof(g_config_file), "%s", val);
        } else if (string_equals(opt, NATIVE_CONFIG_OPT_LONG)) {
            char *val = i < argc - 1 ? argv[++i] : NULL;
            if (!val) error("yabai: option '%s' requires an argument!\n", NATIVE_CONFIG_OPT_LONG);
            if (g_native_config_explicit) error("yabai: option '%s' may only be specified once!\n", NATIVE_CONFIG_OPT_LONG);
            struct declarative_error diagnostic = {0};
            if (!capture_invocation_path(val, g_native_config_file, &diagnostic)) {
                print_declarative_diagnostic(&diagnostic);
                exit(EXIT_FAILURE);
            }
            g_native_config_explicit = true;
        } else {
            error("yabai: '%s' is not a valid option!\n", opt);
        }
    }
}

static bool declarative_startup_bootstrap(void *context)
{
    return declarative_startup_install(context, NULL);
}

#ifdef TESTS
static struct declarative_startup_completion_ops declarative_startup_production_test_overrides;
#endif

static bool menu_bar_startup_staging_seal_on_event_loop(void *context)
{
    (void) context;
    return menu_bar_manager_startup_staging_seal();
}

static bool declarative_startup_inventory_on_event_loop(void *context)
{
    (void) context;
    if (!declarative_installed_generation()) {
        window_manager_init(&g_window_manager);
        if (!space_manager_begin(&g_space_manager)) return false;
    }
    window_manager_begin(&g_space_manager, &g_window_manager);
    // Seed both caches on the inventory owner before enabling the keyboard tap.
    // If focus changed during discovery, never pair a new app with the old title.
    @autoreleasepool {
        NSRunningApplication *front = [[NSWorkspace sharedWorkspace] frontmostApplication];
        pid_t pid = [front processIdentifier];
        hotkey_manager_update_frontmost_application(pid, [[front localizedName] UTF8String]);
        struct window *focused = window_manager_find_window(&g_window_manager, g_window_manager.focused_window_id);
        if (focused && focused->application && focused->application->pid == pid) {
            event_loop_update_hotkey_focused_window(focused);
        }
    }
    return true;
}

static bool declarative_startup_inventory_done;

static void declarative_startup_inventory(void *context)
{
    (void) context;
#ifdef TESTS
    if (declarative_startup_production_test_overrides.inventory) {
        declarative_startup_production_test_overrides.inventory(declarative_startup_production_test_overrides.context);
        return;
    }
#endif
    //
    // NOTE(asmvik): window_manager_init/space_manager_begin/window_manager_begin write
    // g_window_manager and g_space_manager, which the event-loop thread, the mouse-handler
    // thread, and WindowServer/Carbon callback threads can already observe or mutate once
    // the event loop is running and notifications are registered. Perform the entire
    // inventory on the event-loop thread so it is serialized with every other access
    // instead of racing with it from the main thread, and do so before any notification,
    // hotkey, or mouse-handler registration is reachable. declarative_startup_complete
    // also invokes this as its inventory step, so guard against running it twice.
    //
    if (declarative_startup_inventory_done) return;
    if (!event_loop_perform_sync(&g_event_loop, declarative_startup_inventory_on_event_loop, NULL)) {
        error("yabai: could not start space manager! abort..\n");
    }
    declarative_startup_inventory_done = true;
}

static bool declarative_startup_rebuild_notifications(void *context)
{
    (void) context;
#ifdef TESTS
    if (declarative_startup_production_test_overrides.rebuild_notifications) {
        return declarative_startup_production_test_overrides.rebuild_notifications(
            declarative_startup_production_test_overrides.context);
    }
#endif
    return update_window_notifications();
}

static bool declarative_startup_seal_menu(void *context)
{
    (void) context;
#ifdef TESTS
    if (declarative_startup_production_test_overrides.seal_menu_staging) {
        return declarative_startup_production_test_overrides.seal_menu_staging(
            declarative_startup_production_test_overrides.context);
    }
#endif
    return event_loop_perform_sync(&g_event_loop, menu_bar_startup_staging_seal_on_event_loop, NULL);
}

static bool declarative_startup_start_socket(void *context)
{
    (void) context;
#ifdef TESTS
    if (declarative_startup_production_test_overrides.start_socket) {
        return declarative_startup_production_test_overrides.start_socket(
            declarative_startup_production_test_overrides.context);
    }
#endif
    return message_loop_begin(g_socket_file);
}

static void declarative_startup_execute_legacy_config(void *context)
{
    (void) context;
#ifdef TESTS
    if (declarative_startup_production_test_overrides.execute_legacy_config) {
        declarative_startup_production_test_overrides.execute_legacy_config(
            declarative_startup_production_test_overrides.context);
        return;
    }
#endif
    exec_config_file(g_config_file, sizeof(g_config_file));
}

static struct declarative_startup_completion_ops declarative_startup_production_completion_ops(void)
{
    return (struct declarative_startup_completion_ops) {
        .inventory = declarative_startup_inventory,
        .rebuild_notifications = declarative_startup_rebuild_notifications,
        .seal_menu_staging = declarative_startup_seal_menu,
        .start_socket = declarative_startup_start_socket,
        .execute_legacy_config = declarative_startup_execute_legacy_config,
        .notifications_required = true
    };
}

#ifndef TESTS
static bool declarative_startup_reconcile_uuid_rules(void *context)
{
    (void) context;
    if (declarative_config_needs_live_space_topology(declarative_installed_model())) {
        declarative_configuration_request_reconcile();
    }
    return true;
}

int main(int argc, char **argv)
{
    if (argc > 1) {
        parse_arguments(argc, argv);
    }

    struct declarative_error native_diagnostic = {0};
    if (!declarative_startup_select(&g_declarative_startup,
                                    g_native_config_explicit ? g_native_config_file : NULL,
                                    getenv("XDG_CONFIG_HOME"), getenv("HOME"),
                                    &native_diagnostic)) {
        print_declarative_diagnostic(&native_diagnostic);
        declarative_startup_destroy(&g_declarative_startup);
        return EXIT_FAILURE;
    }

    if (is_root()) {
        require("yabai: running as root is not allowed! abort..\n");
    }

    if (!ax_privilege()) {
        require("yabai: could not access accessibility features! abort..\n");
    }

    if (!(SLSGetSpaceManagementMode(SLSMainConnectionID()) == 1)) {
        require("yabai: 'display has separate spaces' is disabled! abort..\n");
    }

    if (!ts_init(MEGABYTES(8))) {
        error("yabai: could not allocate temporary storage! abort..\n");
    }

    if (!memory_pool_init(&g_signal_storage, KILOBYTES(256))) {
        error("yabai: could not allocate event signal storage! abort..\n");
    }

    if (!configure_settings_and_acquire_lock()) {
        error("yabai: could not acquire lock-file! abort..\n");
    }

    if (!accessibility_preferences_begin()) {
        warn("yabai: could not observe accessibility display preferences; using the initial snapshot\n");
    }

    if (!menu_bar_manager_init()) {
        error("yabai: could not initialize menu bar manager! abort..\n");
    }
    menu_bar_manager_startup_staging_open();
    display_names_initialize();
    hotkey_keyboard_layout_cache_initialize();

    if (!event_loop_begin_bootstrap(&g_event_loop, declarative_startup_bootstrap, &g_declarative_startup)) {
        menu_bar_manager_startup_staging_abort();
        menu_bar_manager_shutdown();
        accessibility_preferences_end();
        declarative_report_runtime(stderr, "runtime", g_declarative_startup.path, "$", 0, 0,
                                   "startup runtime preparation failed");
        declarative_startup_destroy(&g_declarative_startup);
        return EXIT_FAILURE;
    }

    if (!workspace_event_handler_begin(&g_workspace_context)) {
        error("yabai: could not start workspace context! abort..\n");
    }

    if (!process_manager_begin(&g_process_manager)) {
        error("yabai: could not start process manager! abort..\n");
    }

    //
    // NOTE(asmvik): Establish the window/space inventory on the event-loop thread (see
    // declarative_startup_inventory) after the process inventory exists but before
    // registering anything below that can deliver WindowServer notifications, hotkeys,
    // or mouse events referencing g_window_manager or g_space_manager from another thread.
    //
    declarative_startup_inventory(NULL);

    bool native_installed = declarative_installed_generation() != 0;
    if (!(native_installed ? display_manager_observe() : display_manager_begin(&g_display_manager))) {
        error("yabai: could not start display manager! abort..\n");
    }

    if (!hotkey_manager_begin()) {
        warn("yabai: native keyboard shortcuts are unavailable; verify Accessibility permission and secure-input state\n");
    }

    (void) mouse_handler_begin(&g_mouse_state, MOUSE_EVENT_MASK_FFM);

    mission_control_ensure_observed();
    SLSRegisterConnectionNotifyProc(g_connection, connection_handler, 1327, NULL);
    SLSRegisterConnectionNotifyProc(g_connection, connection_handler, 1328, NULL);

    SLSRegisterConnectionNotifyProc(g_connection, connection_handler, 808, NULL);
    SLSRegisterConnectionNotifyProc(g_connection, connection_handler, 1202, NULL);

    // On macOS 27 the Dock no longer emits AXExpose notifications. WindowManager
    // instead creates display-sized backdrop windows while Mission Control is active.
    if (workspace_is_macos_golden_gate() || workspace_is_macos_future()) {
        SLSRegisterConnectionNotifyProc(g_connection, connection_handler, 1325, NULL);
        SLSRegisterConnectionNotifyProc(g_connection, connection_handler, 1326, NULL);
    }

    SLSRegisterConnectionNotifyProc(g_connection, connection_handler, 804, NULL);

    // Delivered for the complete managed-window subscription maintained above.
    SLSRegisterConnectionNotifyProc(g_connection, connection_handler, 815, NULL);
    SLSRegisterConnectionNotifyProc(g_connection, connection_handler, 816, NULL);

    struct declarative_startup_completion_ops completion = declarative_startup_production_completion_ops();
    switch (declarative_startup_complete(&completion)) {
    case DECLARATIVE_STARTUP_COMPLETION_OK: break;
    case DECLARATIVE_STARTUP_COMPLETION_NOTIFICATION_FAILED:
        error("yabai: could not rebuild window notifications! abort..\n");
    case DECLARATIVE_STARTUP_COMPLETION_MENU_FAILED:
        error("yabai: could not seal startup menu bar staging! abort..\n");
    case DECLARATIVE_STARTUP_COMPLETION_SOCKET_FAILED:
        error("yabai: could not start message loop! abort..\n");
    case DECLARATIVE_STARTUP_COMPLETION_INVALID:
        error("yabai: invalid startup completion contract! abort..\n");
    }

    /* Catch topology changes between startup capture and observer registration. */
    (void) event_loop_perform_sync(&g_event_loop, declarative_startup_reconcile_uuid_rules, NULL);

    [NSApp run];
    mouse_handler_end(&g_mouse_state);
    hotkey_manager_end();
    hotkey_keyboard_layout_cache_shutdown();
    accessibility_preferences_end();

    return 0;
}
#endif

PROFILER_END_TRANSLATION_UNIT
