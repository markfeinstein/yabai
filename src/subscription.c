#include "workspace_state.m"

#define SUBSCRIPTION_STATE_BATCH_NS (100 * NSEC_PER_MSEC)
#define SUBSCRIPTION_STATE_IDLE_NS (30 * NSEC_PER_SEC)
#define SUBSCRIPTION_STATE_RETRY_NS (16 * NSEC_PER_MSEC)
#define SUBSCRIPTION_STATE_WRITE_TIMEOUT_NS (5 * NSEC_PER_SEC)

// Owned by the event loop. One response frame per line. State peers can keep
// one bounded partially sent frame, never a backlog of revisions.
struct subscription
{
    int fd;
    uint64_t mask;
    uint64_t sequence;
    unsigned state_sections;
    uint64_t revision;
    NSDictionary *previous[WORKSPACE_STATE_SECTION_COUNT];
    NSData *pending_frame;
    size_t pending_offset;
    uint64_t write_deadline;
    bool refresh_after_send;
};

_Static_assert(SIGNAL_TYPE_COUNT <= 64, "subscription mask too small");
static struct subscription subscriptions[32];
static int subscription_count;
static int subscription_state_count;
static uint64_t subscription_state_sample_due;
static uint64_t subscription_state_write_due;

static void subscription_dispose(struct subscription *sub)
{
    socket_close(sub->fd);
    [sub->pending_frame release];
    for (unsigned i = 0; i < WORKSPACE_STATE_SECTION_COUNT; ++i) [sub->previous[i] release];
}

static void subscription_remove(int index)
{
    struct subscription *sub = &subscriptions[index];
    if (sub->state_sections && --subscription_state_count == 0) {
        subscription_state_sample_due = 0;
        subscription_state_write_due = 0;
    }
    subscription_dispose(sub);
    int last = --subscription_count;
    if (index != last) *sub = subscriptions[last];
    subscriptions[last] = (struct subscription) {0};
}

static void subscription_close_state(void)
{
    for (int i = subscription_count - 1; i >= 0; --i) {
        if (subscriptions[i].state_sections) subscription_remove(i);
    }
}

static void subscription_close_all(void)
{
    while (subscription_count) subscription_remove(subscription_count - 1);
}

static bool subscription_send(struct subscription *sub, const char *event, const char *fields)
{
    struct {
        struct daemon_response_frame header;
        char body[512];
    } frame = { .header.magic = DAEMON_RESPONSE_FRAME_MAGIC };
    int length = snprintf(frame.body, sizeof(frame.body),
                          "{\"event\":\"%s\",\"sequence\":%" PRIu64 "%s}\n", event, sub->sequence++, fields);
    if (length < 0 || (size_t) length >= sizeof(frame.body)) return false;
    frame.header.length = (uint32_t) length;
    size_t size = sizeof(frame.header) + frame.header.length;
    return send(sub->fd, &frame, size, MSG_DONTWAIT) == (ssize_t) size;
}

static bool subscription_peer_is_open(int fd)
{
    // Subscribers keep their write half open but never send another request.
    char byte;
    return recv(fd, &byte, 1, MSG_PEEK | MSG_DONTWAIT) < 0 &&
           (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR);
}

static bool subscription_state_stage(struct subscription *sub, NSDictionary *record, uint64_t now)
{
    NSData *body = [NSJSONSerialization dataWithJSONObject:record options:0 error:NULL];
    if (!body || [body length] >= WORKSPACE_STATE_MAX_BYTES) return false;
    struct daemon_response_frame header = {
        .magic = DAEMON_RESPONSE_FRAME_MAGIC,
        .length = (uint32_t) [body length] + 1
    };
    NSMutableData *frame = [[NSMutableData alloc] initWithCapacity:sizeof(header) + header.length];
    if (!frame) return false;
    [frame appendBytes:&header length:sizeof(header)];
    [frame appendData:body];
    [frame appendBytes:"\n" length:1];
    sub->pending_frame = frame;
    sub->write_deadline = now + SUBSCRIPTION_STATE_WRITE_TIMEOUT_NS;
    return true;
}

static bool subscription_state_flush(struct subscription *sub, uint64_t now)
{
    if (now >= sub->write_deadline) return false;
    const char *bytes = [sub->pending_frame bytes];
    size_t length = [sub->pending_frame length];
    ssize_t count = send(sub->fd, bytes + sub->pending_offset, length - sub->pending_offset, MSG_DONTWAIT);
    if (count > 0) {
        sub->pending_offset += (size_t) count;
        if (sub->pending_offset == length) {
            [sub->pending_frame release];
            sub->pending_frame = nil;
            sub->pending_offset = 0;
        }
    } else if (count == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
        return false;
    }
    if (sub->pending_frame && !subscription_state_write_due) {
        subscription_state_write_due = now + SUBSCRIPTION_STATE_RETRY_NS;
    }
    return true;
}

static void subscription_state_remember(struct subscription *sub, const struct workspace_state_inventory *inventory)
{
    for (unsigned i = 0; i < WORKSPACE_STATE_SECTION_COUNT; ++i) {
        if (!(sub->state_sections & (1u << i))) continue;
        NSDictionary *current = [inventory[i].by_id retain];
        [sub->previous[i] release];
        sub->previous[i] = current;
    }
}

static void subscription_state_mark_dirty(uint64_t now)
{
    uint64_t due = now + SUBSCRIPTION_STATE_BATCH_NS;
    if (subscription_state_count && due < subscription_state_sample_due) subscription_state_sample_due = due;
}

static void subscription_state_resample(void)
{
    unsigned sections = 0;
    for (int i = subscription_count - 1; i >= 0; --i) {
        struct subscription *sub = &subscriptions[i];
        if (!sub->state_sections) continue;
        if (!subscription_peer_is_open(sub->fd)) subscription_remove(i);
        else if (sub->pending_frame) sub->refresh_after_send = true;
        else sections |= sub->state_sections;
    }
    if (!sections) return;

    @autoreleasepool {
        struct workspace_state_inventory inventory[WORKSPACE_STATE_SECTION_COUNT] = {0};
        unsigned available = workspace_state_capture(sections, inventory);
        for (int i = subscription_count - 1; i >= 0; --i) {
            struct subscription *sub = &subscriptions[i];
            if (!sub->state_sections || sub->pending_frame) continue;
            if ((available & sub->state_sections) != sub->state_sections) {
                subscription_remove(i);
                continue;
            }
            NSDictionary *delta = workspace_state_delta(sub->state_sections, sub->previous, inventory, sub->revision + 1);
            if (delta) {
                uint64_t write_time = socket_io_monotonic_ns();
                if (sub->revision == UINT64_MAX || !subscription_state_stage(sub, delta, write_time) ||
                    !subscription_state_flush(sub, write_time)) {
                    subscription_remove(i);
                    continue;
                }
                ++sub->revision;
            }
            subscription_state_remember(sub, inventory);
        }
    }
    ts_reset();
}

static uint64_t subscription_state_service(void)
{
    if (!subscription_state_count) return 0;
    uint64_t now = socket_io_monotonic_ns();
    if (subscription_state_write_due && now >= subscription_state_write_due) {
        subscription_state_write_due = 0;
        for (int i = subscription_count - 1; i >= 0; --i) {
            struct subscription *sub = &subscriptions[i];
            if (!sub->pending_frame) continue;
            if (!subscription_state_flush(sub, now)) subscription_remove(i);
            else if (!sub->pending_frame && sub->refresh_after_send) {
                sub->refresh_after_send = false;
                subscription_state_mark_dirty(now);
            }
        }
    }
    if (subscription_state_count && now >= subscription_state_sample_due) {
        subscription_state_sample_due = now + SUBSCRIPTION_STATE_IDLE_NS;
        subscription_state_resample();
    }
    return subscription_state_write_due && subscription_state_write_due < subscription_state_sample_due ?
           subscription_state_write_due : subscription_state_sample_due;
}

static bool subscription_open_state(struct subscription sub, FILE *error_stream)
{
    @autoreleasepool {
        struct workspace_state_inventory inventory[WORKSPACE_STATE_SECTION_COUNT] = {0};
        unsigned available = workspace_state_capture(sub.state_sections, inventory);
        uint64_t now = socket_io_monotonic_ns();
        if (available != sub.state_sections ||
            !subscription_state_stage(&sub, workspace_state_snapshot(sub.state_sections, inventory), now)) {
            fprintf(error_stream, "%cstate subscription inventory unavailable.\n", DAEMON_MESSAGE_FAILURE_MARKER);
            return false;
        }
        if (!subscription_state_flush(&sub, now)) {
            subscription_dispose(&sub);
            return true; // Do not write an error frame after any part of the snapshot.
        }
        subscription_state_remember(&sub, inventory);
        subscriptions[subscription_count++] = sub;
        if (!subscription_state_count++) subscription_state_sample_due = now + SUBSCRIPTION_STATE_IDLE_NS;
        return true;
    }
}

// Request validation has already established a double-NUL terminated body.
// On success the caller relinquishes the descriptor, not its admission slot.
static bool subscription_open(int fd, const char *args, FILE *error_stream)
{
    struct subscription sub = { .fd = fd };
    if (strcmp(args, "--state") == 0) {
        const char *list = args + sizeof("--state");
        sub.state_sections = *list ? workspace_state_parse_sections(list) : WORKSPACE_STATE_ALL;
        if (!sub.state_sections || (*list && list[strlen(list) + 1])) {
            fprintf(error_stream, "%cexpected --state [windows,spaces,displays] without duplicates.\n",
                    DAEMON_MESSAGE_FAILURE_MARKER);
            return false;
        }
    } else {
        sub.mask = *args ? 0 : UINT64_MAX;
        for (; *args; args += strlen(args) + 1) {
            enum signal_type type = signal_type_from_string(args);
            if (!type) {
                fprintf(error_stream, "%cunknown subscription event.\n", DAEMON_MESSAGE_FAILURE_MARKER);
                return false;
            }
            sub.mask |= UINT64_C(1) << type;
        }
    }

    for (int i = subscription_count - 1; i >= 0; --i) {
        if (!subscription_peer_is_open(subscriptions[i].fd)) subscription_remove(i);
    }
    int enabled = 1;
    int flags = fcntl(fd, F_GETFL);
    if (subscription_count == (int) (sizeof(subscriptions) / sizeof(*subscriptions)) ||
        flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0 ||
        setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &enabled, sizeof(enabled)) != 0) {
        fprintf(error_stream, "%csubscription unavailable.\n", DAEMON_MESSAGE_FAILURE_MARKER);
        return false;
    }
    if (sub.state_sections) return subscription_open_state(sub, error_stream);
    char fields[192];
    snprintf(fields, sizeof(fields), ",\"window\":%u,\"space\":%" PRIu64 ",\"display\":%u",
             g_window_manager.focused_window_id, g_space_manager.current_space_id, g_display_manager.current_display_id);
    if (subscription_send(&sub, "snapshot", fields)) subscriptions[subscription_count++] = sub;
    else socket_close(fd); // Never append an error frame after a short send.
    return true;
}

static void subscription_publish(enum signal_type type, void *context)
{
    if (subscription_count == subscription_state_count) return;
    char fields[192] = {0};
    if (type >= SIGNAL_WINDOW_CREATED && type <= SIGNAL_WINDOW_TITLE_CHANGED) {
        snprintf(fields, sizeof(fields), ",\"window\":%u", ((struct window *) context)->id);
    } else if (type == SIGNAL_SPACE_CHANGED) {
        snprintf(fields, sizeof(fields), ",\"space\":%" PRIu64 ",\"previous\":%" PRIu64,
                 g_space_manager.current_space_id, g_space_manager.last_space_id);
    } else if (type == SIGNAL_SPACE_CREATED || type == SIGNAL_SPACE_DESTROYED) {
        snprintf(fields, sizeof(fields), ",\"space\":%" PRIu64, (uint64_t)(uintptr_t) context);
    } else if (type == SIGNAL_DISPLAY_CHANGED) {
        snprintf(fields, sizeof(fields), ",\"display\":%u,\"previous\":%u",
                 g_display_manager.current_display_id, g_display_manager.last_display_id);
    } else if (type >= SIGNAL_DISPLAY_ADDED && type <= SIGNAL_DISPLAY_RESIZED) {
        snprintf(fields, sizeof(fields), ",\"display\":%u", (uint32_t)(uintptr_t) context);
    } else if (type >= SIGNAL_APPLICATION_LAUNCHED && type <= SIGNAL_APPLICATION_HIDDEN) {
        pid_t pid = type == SIGNAL_APPLICATION_FRONT_SWITCHED ? g_process_manager.front_pid : ((struct application *) context)->pid;
        snprintf(fields, sizeof(fields), ",\"pid\":%d", pid);
    }
    for (int i = subscription_count - 1; i >= 0; --i) {
        struct subscription *sub = &subscriptions[i];
        if ((sub->mask & (UINT64_C(1) << type)) && !subscription_send(sub, signal_type_str[type], fields)) {
            subscription_remove(i);
        }
    }
}
