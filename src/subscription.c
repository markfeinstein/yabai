// Owned by the event loop. Use only the socket's bounded send queue; never
// wait for a reader or allocate a backlog. One normal response frame per line.
struct subscription
{
    int fd;
    uint64_t mask;
    uint64_t sequence;
};

_Static_assert(SIGNAL_TYPE_COUNT <= 64, "subscription mask too small");
static struct subscription subscriptions[32];
static int subscription_count;

static void subscription_remove(int index)
{
    socket_close(subscriptions[index].fd);
    subscriptions[index] = subscriptions[--subscription_count];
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

// Request validation has already established a double-NUL terminated body.
// On success the caller relinquishes the descriptor, not its admission slot.
static bool subscription_open(int fd, const char *args, FILE *error_stream)
{
    uint64_t mask = *args ? 0 : UINT64_MAX;
    for (; *args; args += strlen(args) + 1) {
        enum signal_type type = signal_type_from_string(args);
        if (!type) {
            fprintf(error_stream, "%cunknown subscription event.\n", DAEMON_MESSAGE_FAILURE_MARKER);
            return false;
        }
        mask |= UINT64_C(1) << type;
    }

    // Subscribers keep their write half open but never send another request.
    for (int i = subscription_count - 1; i >= 0; --i) {
        char byte;
        ssize_t n = recv(subscriptions[i].fd, &byte, 1, MSG_PEEK | MSG_DONTWAIT);
        if (n >= 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) subscription_remove(i);
    }
    int enabled = 1;
    int flags = fcntl(fd, F_GETFL);
    if (subscription_count == (int) (sizeof(subscriptions) / sizeof(*subscriptions)) ||
        flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0 ||
        setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &enabled, sizeof(enabled)) != 0) {
        fprintf(error_stream, "%csubscription unavailable.\n", DAEMON_MESSAGE_FAILURE_MARKER);
        return false;
    }
    struct subscription sub = { .fd = fd, .mask = mask };
    char fields[192];
    snprintf(fields, sizeof(fields), ",\"window\":%u,\"space\":%" PRIu64 ",\"display\":%u",
             g_window_manager.focused_window_id, g_space_manager.current_space_id, g_display_manager.current_display_id);
    if (subscription_send(&sub, "snapshot", fields)) subscriptions[subscription_count++] = sub;
    else socket_close(fd); // Never append an error frame after a short send.
    return true;
}

static void subscription_publish(enum signal_type type, void *context)
{
    if (!subscription_count) return;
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
