#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

static BOOL palette_name_valid(NSString *name, BOOL templateName)
{
    if (!name.length || name.length > 63) return NO;
    for (NSUInteger i = 0; i < name.length; ++i) {
        unichar c = [name characterAtIndex:i];
        BOOL alnum = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
        if (alnum) continue;
        if (templateName && i == 0) return NO;
        if (c != '_' && c != '-' && !(templateName && c == '.')) return NO;
    }
    return YES;
}

static int palette_open_templates_dir_under(const char *root)
{
    if (!root || !*root) return -1;
    int rootfd = open(root, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (rootfd < 0) return -1;
    static const char *const parts[] = {"Library", "Application Support", "yabai", "templates"};
    int dirfd = palette_open_subpath_nofollow(rootfd, parts, 4);
    close(rootfd);
    return dirfd;
}

static NSArray<NSString *> *palette_template_names_under(const char *root)
{
    int dirfd = palette_open_templates_dir_under(root);
    if (dirfd < 0) return @[];
    DIR *dir = fdopendir(dirfd);
    if (!dir) { close(dirfd); return @[]; }
    NSMutableArray *names = [NSMutableArray array];
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        NSString *file = [NSString stringWithUTF8String:entry->d_name];
        if (!file || ![file hasSuffix:@".json"]) continue;
        NSString *name = file.stringByDeletingPathExtension;
        if (!palette_name_valid(name, YES)) continue;
        struct stat info;
        if (fstatat(dirfd, entry->d_name, &info, AT_SYMLINK_NOFOLLOW) == 0 &&
            S_ISREG(info.st_mode) && info.st_size > 0 && info.st_size <= 256 * 1024) [names addObject:name];
    }
    closedir(dir);
    return [names sortedArrayUsingSelector:@selector(localizedStandardCompare:)];
}

static NSArray<NSString *> *palette_template_names(void)
{
    return palette_template_names_under(NSHomeDirectory().fileSystemRepresentation);
}

static NSData *palette_template_bytes_under(const char *root, NSString *name)
{
    if (!palette_name_valid(name, YES)) return nil;
    int dirfd = palette_open_templates_dir_under(root);
    if (dirfd < 0) return nil;
    NSString *filename = [name stringByAppendingString:@".json"];
    int fd = openat(dirfd, filename.fileSystemRepresentation, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    close(dirfd);
    if (fd < 0) return nil;
    struct stat info;
    NSData *data = nil;
    if (fstat(fd, &info) == 0 && S_ISREG(info.st_mode) && info.st_size > 0 && info.st_size <= 256 * 1024) {
        NSMutableData *bytes = [NSMutableData dataWithLength:(NSUInteger)info.st_size];
        size_t offset = 0;
        while (offset < bytes.length) {
            ssize_t n = read(fd, (char *)bytes.mutableBytes + offset, bytes.length - offset);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) break;
            offset += (size_t)n;
        }
        char extra;
        if (offset == bytes.length && read(fd, &extra, 1) == 0) data = bytes;
    }
    close(fd);
    return data;
}

static NSData *palette_template_bytes(NSString *name)
{
    return palette_template_bytes_under(NSHomeDirectory().fileSystemRepresentation, name);
}

static NSDictionary *palette_current_space(PaletteRequest request)
{
    return palette_dictionary(palette_action_query(request, @[@"--spaces", palette_space_identity, @"--space"]));
}

static NSDictionary *palette_template_plan(PaletteRequest request, NSArray *space, NSString *name, NSString **error)
{
    if (!request) {
        if (error) *error = @"The yabai daemon is unavailable.";
        return nil;
    }
    NSData *data = request(@[@"space", [space[1] stringValue], @"--preview-template", name], palette_action_timeout, error);
    NSDictionary *plan = data ? palette_dictionary([NSJSONSerialization JSONObjectWithData:data options:0 error:NULL]) : nil;
    if (!plan && data && error) *error = @"Yabai returned an unreadable layout preview.";
    return plan;
}

typedef NSData *(^PaletteTemplateRead)(NSString *name);

static NSDictionary *palette_template_preview_with_reader(PaletteRequest request, NSString *name, NSString **error, PaletteTemplateRead readTemplate)
{
    NSData *file = readTemplate ? readTemplate(name) : nil;
    if (!file) { if (error) *error = @"That layout template is unavailable."; return nil; }
    NSDictionary *active = palette_current_space(request);
    NSArray *space = palette_space_ref(active);
    if (!space || [active[@"is-native-fullscreen"] boolValue]) { if (error) *error = @"Select a Desktop Space before previewing a template."; return nil; }
    NSDictionary *plan = palette_template_plan(request, space, name, error);
    if (!plan) return nil;
    if (![file isEqual:readTemplate(name)] || ![space isEqual:palette_space_ref(palette_current_space(request))]) {
        if (error) *error = @"The template or active Space changed. Preview it again.";
        return nil;
    }
    NSMutableDictionary *labels = [NSMutableDictionary dictionary];
    for (id value in palette_array(palette_query(request, @[@"--windows", @"id,app,title"]))) {
        NSDictionary *window = palette_dictionary(value);
        NSNumber *wid = palette_positive_integer(window[@"id"], UINT32_MAX);
        NSString *title = palette_single_line(palette_string(window[@"title"]));
        if (!title.length) title = palette_single_line(palette_string(window[@"app"]));
        if (wid && title.length) labels[wid] = title;
    }
    return @{@"name": name, @"space": space, @"plan": plan, @"file": file, @"labels": labels};
}

static NSDictionary *palette_template_preview(PaletteRequest request, NSString *name, NSString **error)
{
    return palette_template_preview_with_reader(request, name, error, ^NSData *(NSString *file) { return palette_template_bytes(file); });
}

static NSString *palette_template_apply_with_reader(PaletteRequest request, NSDictionary *preview, PaletteTemplateRead readTemplate)
{
    NSString *name = preview[@"name"];
    NSArray *space = preview[@"space"];
    NSDictionary *plan = preview[@"plan"];
    if (![plan[@"applicable"] isEqual:@YES]) return @"This template is not applicable.";
    if (![preview[@"file"] isEqual:readTemplate(name)] || ![space isEqual:palette_space_ref(palette_current_space(request))])
        return @"The template or active Space changed. Preview it again.";
    NSString *failure = nil;
    NSDictionary *fresh = palette_template_plan(request, space, name, &failure);
    if (!fresh) return failure ?: @"Couldn’t refresh the layout preview.";
    if (![plan isEqual:fresh] || ![preview[@"file"] isEqual:readTemplate(name)] ||
        ![space isEqual:palette_space_ref(palette_current_space(request))]) return @"The layout preview changed. Review it again before applying.";
    return palette_request_action(request, @[@"space", [space[1] stringValue], @"--apply-template", name, @"--if-sid", [space[0] stringValue]]);
}

static NSString *palette_template_apply(PaletteRequest request, NSDictionary *preview)
{
    return palette_template_apply_with_reader(request, preview, ^NSData *(NSString *file) { return palette_template_bytes(file); });
}

static NSString *palette_template_description(NSDictionary *preview)
{
    NSDictionary *plan = preview[@"plan"];
    NSString *layout = palette_string(plan[@"layout"]) ?: @"layout";
    NSArray *windows = palette_array(plan[@"windows"]);
    NSArray *space = preview[@"space"];
    NSMutableString *text = [NSMutableString stringWithFormat:@"Space %@ · %@ · %lu matched window(s)", space[1], layout, (unsigned long)windows.count];
    if (palette_string(plan[@"reason"]).length) [text appendFormat:@"\n\n%@", plan[@"reason"]];
    NSArray *slots = palette_array(plan[@"slots"]);
    for (NSUInteger i = 0; i < MIN(slots.count, 16); ++i) {
        NSDictionary *slot = palette_dictionary(slots[i]);
        NSNumber *wid = palette_positive_integer(slot[@"window"], UINT32_MAX);
        NSString *label = wid ? preview[@"labels"][wid] : nil;
        NSString *result = label ?: (wid ? [NSString stringWithFormat:@"Window %@", wid] : palette_string(slot[@"status"]) ?: @"Unmatched");
        [text appendFormat:@"\nSlot %lu: %@", (unsigned long)i + 1, result];
    }
    if (slots.count > 16) [text appendFormat:@"\n… %lu more slots", (unsigned long)slots.count - 16];
    return text;
}

// Alerts are explicit review steps. Cancel is the default for layout changes.
static BOOL palette_confirm_template(NSDictionary *preview)
{
    NSAlert *alert = [[[NSAlert alloc] init] autorelease];
    alert.messageText = [NSString stringWithFormat:@"Preview Layout: %@", preview[@"name"]];
    alert.informativeText = palette_template_description(preview);
    BOOL applicable = [preview[@"plan"][@"applicable"] isEqual:@YES];
    [alert addButtonWithTitle:applicable ? @"Cancel" : @"Done"];
    if (applicable) [alert addButtonWithTitle:@"Apply Layout"];
    return [alert runModal] == NSAlertSecondButtonReturn && applicable;
}

static NSDictionary *palette_mark_target(PaletteRequest request)
{
    NSDictionary *window = palette_dictionary(palette_action_query(request, @[@"--windows", @"id,pid,identifier,app,title,mark", @"--window"]));
    return palette_window_ref(window) ? window : nil;
}

static NSDictionary *palette_prompt_mark(NSDictionary *window)
{
    NSAlert *alert = [[[NSAlert alloc] init] autorelease];
    alert.messageText = @"Mark Focused Window";
    NSString *title = palette_single_line(palette_string(window[@"title"]));
    if (!title.length) title = palette_single_line(palette_string(window[@"app"]));
    alert.informativeText = title.length ? [NSString stringWithFormat:@"%@\nUse letters, digits, underscores or hyphens.", title]
                                         : @"Use letters, digits, underscores or hyphens.";
    NSString *mark = palette_string(window[@"mark"]) ?: @"";
    NSTextField *name = [[[NSTextField alloc] initWithFrame:NSMakeRect(0, 0, 260, 24)] autorelease];
    name.stringValue = mark;
    name.accessibilityLabel = @"Window mark";
    alert.accessoryView = name;
    [alert addButtonWithTitle:@"Save Mark"];
    [alert addButtonWithTitle:@"Cancel"];
    if (mark.length) [alert addButtonWithTitle:@"Remove Mark"];
    [alert layout];
    alert.window.initialFirstResponder = name;
    NSModalResponse response = [alert runModal];
    if (response == NSAlertFirstButtonReturn) return @{@"mark": name.stringValue};
    if (response == NSAlertThirdButtonReturn && mark.length) return @{@"remove": @YES};
    return nil;
}

static NSString *palette_set_mark(PaletteRequest request, NSDictionary *window, NSDictionary *edit)
{
    NSArray *ref = palette_window_ref(window);
    if (!ref || !palette_find_window(request, ref)) return @"The window changed before it could be marked.";
    if ([edit[@"remove"] isEqual:@YES]) return palette_request_action(request, @[@"window", [ref[0] stringValue], @"--unmark"]);
    NSString *mark = palette_string(edit[@"mark"]);
    if (!palette_name_valid(mark, NO)) return @"A window mark must contain 1–63 letters, digits, underscores or hyphens.";
    return palette_request_action(request, @[@"window", [ref[0] stringValue], @"--mark", mark]);
}

static NSString *palette_unavailable(NSString *identifier, NSString *layout)
{
    BOOL bspOnly = [identifier hasPrefix:@"warp-"] || [@[@"rotate", @"balance", @"toggle-split"] containsObject:identifier];
    BOOL known = [@[@"bsp", @"stack", @"float", @"columns", @"rows", @"scrolling", @"accordion_horizontal", @"accordion_vertical"] containsObject:layout ?: @""];
    return bspOnly && known && ![layout isEqual:@"bsp"] ? @"Requires a BSP Space" : nil;
}
