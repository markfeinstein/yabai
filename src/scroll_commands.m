// Defaults are daemon-local and only consulted for scrolling views.
static NSMutableDictionary *strip_app_widths;

static bool strip_percent(struct token token, unsigned *value)
{
    if (token.length < 1 || token.length > 3 || !token_is_decimal(token) || token.text[0] < '0' || token.text[0] > '9') return false;
    *value = (unsigned)atoi(token.text);
    return *value >= 1 && *value <= 100;
}

static void strip_command(FILE *rsp, uint64_t sid, char *message)
{
    struct token key = get_token(&message), arg = get_token(&message);
    unsigned width = 0;
    if (token_equals(key,"app")) {
        struct token percent = get_token(&message);
        if (!token_is_valid(arg) || arg.length > 255 || !strip_percent(percent,&width) || token_is_valid(get_token(&message))) goto invalid;
        NSString *bundle = [NSString stringWithUTF8String:arg.text];
        if (!bundle || (strip_app_widths.count >= 64 && !strip_app_widths[bundle])) goto invalid;
        if (!strip_app_widths) strip_app_widths = [[NSMutableDictionary alloc] init];
        strip_app_widths[bundle] = @(width);
        return;
    }
    if (token_is_valid(get_token(&message))) goto invalid;
    if (token_equals(key,"wheel")) {
        if (!token_is_valid(arg)) {
            enum strip_wheel_mode current = __atomic_load_n(&strip_wheel_mode, __ATOMIC_ACQUIRE);
            fprintf(rsp, "%s\n", current == STRIP_WHEEL_SNAP ? "snap" : current == STRIP_WHEEL_STEP ? "on" : "off");
            return;
        }
        enum strip_wheel_mode mode;
        if (token_equals(arg,"on")) mode = STRIP_WHEEL_STEP;
        else if (token_equals(arg,"off")) mode = STRIP_WHEEL_OFF;
        else if (token_equals(arg,"snap")) mode = STRIP_WHEEL_SNAP;
        else goto invalid;
        __atomic_store_n(&strip_wheel_mode, mode, __ATOMIC_RELEASE);
        if (mode != STRIP_WHEEL_SNAP) strip_pan_cancel(strip_pan_can_flush());
        return;
    }
    if (!sid) {
        daemon_fail(rsp,"could not locate the space to act on!\n");
        return;
    }
    struct view *view = space_manager_lookup_view(&g_space_manager,sid);
    if (!view || view->layout != VIEW_SCROLLING || !view->root) {
        daemon_fail(rsp,"selected Space does not use scrolling.\n");
        return;
    }
    struct strip_settings next = view->strip;
    int track = view_track_index(view,g_window_manager.focused_window_id);
    if (token_equals(key,"center")) {
        if (token_equals(arg,"always")) next.mode = STRIP_CENTER;
        else if (token_equals(arg,"on_overflow")) next.mode = STRIP_OVERFLOW;
        else if (token_equals(arg,"never")) next.mode = STRIP_REVEAL;
        else goto invalid;
    } else if (token_equals(key,"default") && strip_percent(arg,&width)) {
        next.default_width = width;
    } else if (track >= 0 && token_equals(key,"width") && strip_percent(arg,&width)) {
        next.widths[track] = width;
        next.fit = 0;
    } else if (track >= 0 && token_equals(key,"fit") && !token_is_valid(arg)) {
        next.fit = next.fit == track+1 ? 0 : track+1;
    } else if (track >= 0 && token_equals(key,"cycle") && !token_is_valid(arg)) {
        const struct declarative_config_model *model = declarative_installed_model();
        struct strip_defaults defaults = model ? model->scrolling : (struct strip_defaults){0};
        unsigned current = next.widths[track] ?: next.default_width ?: defaults.width ?: 50;
        next.widths[track] = strip_cycle(&defaults,current);
        next.fit = 0;
    } else goto invalid;
    struct layout_history_image before;
    layout_history_begin(&g_window_manager,view,&before);
    view->strip = next;
    view_update(view);
    if (space_is_visible(sid)) view_flush(view);
    layout_history_record(&g_window_manager,view,&before);
    return;
invalid:
    daemon_fail(rsp,"expected --scroll center never|always|on_overflow, width PERCENT, default PERCENT, cycle, fit, app BUNDLE PERCENT or wheel on|snap|off.\n");
}
