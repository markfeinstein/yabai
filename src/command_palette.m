// A single catalog for the native picker, Alfred, and direct invocation.
struct palette_command {
    const char *id;
    NSString *title;
    NSString *keywords;
    char *const argv[5];
};

#define PALETTE_COMMAND(id, title, keywords, ...) { id, @title, @keywords, { "-m", __VA_ARGS__ } }
#define PALETTE_DIRECTIONS(id, title, flag) \
    PALETTE_COMMAND(id "-left",  title " Left",  "west",  "window", flag, "west"), \
    PALETTE_COMMAND(id "-down",  title " Down",  "south", "window", flag, "south"), \
    PALETTE_COMMAND(id "-up",    title " Up",    "north", "window", flag, "north"), \
    PALETTE_COMMAND(id "-right", title " Right", "east",  "window", flag, "east")
static const struct palette_command palette_commands[] = {
    PALETTE_DIRECTIONS("focus", "Focus Window", "--focus"),
    PALETTE_DIRECTIONS("swap", "Swap Window", "--swap"),
    PALETTE_DIRECTIONS("warp", "Move Window", "--warp"),
    PALETTE_COMMAND("toggle-float", "Toggle Window Floating", "tile untile", "window", "--toggle", "float"),
    PALETTE_COMMAND("toggle-zoom", "Toggle Window Zoom", "maximize fullscreen", "window", "--toggle", "zoom-fullscreen"),
    PALETTE_COMMAND("toggle-split", "Toggle Window Split", "horizontal vertical orientation", "window", "--toggle", "split"),
    PALETTE_COMMAND("space-prev", "Focus Previous Space", "desktop workspace", "space", "--focus", "prev"),
    PALETTE_COMMAND("space-next", "Focus Next Space", "desktop workspace", "space", "--focus", "next"),
    PALETTE_COMMAND("space-recent", "Focus Last Used Space", "desktop workspace recent back", "space", "--focus", "recent"),
    PALETTE_COMMAND("send-prev", "Send Window to Previous Space", "move desktop workspace", "window", "--space", "prev"),
    PALETTE_COMMAND("send-next", "Send Window to Next Space", "move desktop workspace", "window", "--space", "next"),
    PALETTE_COMMAND("display-prev", "Focus Previous Display", "monitor screen", "display", "--focus", "prev"),
    PALETTE_COMMAND("display-next", "Focus Next Display", "monitor screen", "display", "--focus", "next"),
    PALETTE_COMMAND("balance", "Balance Space", "equalize tiles sizes", "space", "--balance"),
    PALETTE_COMMAND("rotate", "Rotate Space Clockwise", "bsp 90", "space", "--rotate", "90"),
    PALETTE_COMMAND("layout-bsp", "Use BSP Layout", "tile binary split", "space", "--layout", "bsp"),
    PALETTE_COMMAND("layout-stack", "Use Stack Layout", "tile tab", "space", "--layout", "stack"),
    PALETTE_COMMAND("layout-float", "Use Floating Layout", "untile", "space", "--layout", "float"),
    PALETTE_COMMAND("layout-columns", "Use Columns Layout", "tile", "space", "--layout", "columns"),
    PALETTE_COMMAND("layout-rows", "Use Rows Layout", "tile", "space", "--layout", "rows"),
    PALETTE_COMMAND("layout-scrolling", "Use Scrolling Layout", "tile viewport columns", "space", "--layout", "scrolling"),
    PALETTE_COMMAND("undo", "Undo Layout Change", "history revert", "space", "--undo"),
    PALETTE_COMMAND("redo", "Redo Layout Change", "history", "space", "--redo"),
    PALETTE_COMMAND("reload", "Reload Configuration", "refresh config settings", "config", "reload"),
    PALETTE_COMMAND("overview", "Open Workspace Overview", "show spaces desktops windows map", "space", "--overview"),
    PALETTE_COMMAND("mark", "Mark Focused Window", "name label bookmark", "window", "--mark"),
};
#undef PALETTE_DIRECTIONS
#undef PALETTE_COMMAND

static const struct palette_command *palette_find(const char *id)
{
    for (size_t i = 0; i < sizeof(palette_commands)/sizeof(*palette_commands); ++i)
        if (strcmp(id, palette_commands[i].id) == 0) return &palette_commands[i];
    return NULL;
}

static int palette_argc(const struct palette_command *command)
{
    int n = 0;
    while (n < (int) (sizeof(command->argv)/sizeof(*command->argv)) && command->argv[n]) ++n;
    return n;
}

static NSString *palette_subtitle(const struct palette_command *command)
{
    NSMutableArray *words = [NSMutableArray arrayWithObject:@"yabai"];
    for (int i = 0, n = palette_argc(command); i < n; ++i) [words addObject:@(command->argv[i])];
    return [words componentsJoinedByString:@" "];
}

static NSString *palette_fold(NSString *value)
{
    return [[value precomposedStringWithCanonicalMapping]
        stringByFoldingWithOptions:NSCaseInsensitiveSearch | NSDiacriticInsensitiveSearch locale:nil];
}

static uint32_t *palette_decode_scalars(NSString *value, uint32_t *stackBuf, size_t stackCap, size_t *outCount)
{
    NSUInteger utf16Len = value.length;
    uint32_t *buf = utf16Len <= stackCap ? stackBuf : (uint32_t *)malloc(utf16Len * sizeof(uint32_t));
    if (!buf) { *outCount = 0; return NULL; }
    size_t n = 0;
    for (NSUInteger i = 0; i < utf16Len; ++i) {
        unichar c = [value characterAtIndex:i];
        uint32_t scalar = c;
        if (c >= 0xD800 && c <= 0xDBFF && i + 1 < utf16Len) {
            unichar lo = [value characterAtIndex:i + 1];
            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                scalar = 0x10000U + (((uint32_t)(c - 0xD800) << 10) | (uint32_t)(lo - 0xDC00));
                ++i;
            }
        }
        buf[n++] = scalar;
    }
    *outCount = n;
    return buf;
}

static BOOL palette_starts_word_scalar(const uint32_t *field, size_t index)
{
    return index == 0 ||
        !CFCharacterSetIsLongCharacterMember((CFCharacterSetRef)NSCharacterSet.alphanumericCharacterSet, field[index - 1]);
}

static NSInteger palette_term_score(NSString *term, NSString *field)
{
    uint32_t termStack[64], fieldStack[256];
    size_t tLen = 0, fLen = 0;
    uint32_t *t = palette_decode_scalars(term, termStack, 64, &tLen);
    uint32_t *f = palette_decode_scalars(field, fieldStack, 256, &fLen);
    NSInteger best = 0;
    if (!t || !f || !tLen || tLen > fLen) goto out;

    for (size_t pos = 0; pos <= fLen - tLen; ++pos) {
        if (f[pos] == t[0] && memcmp(f + pos, t, tLen * sizeof(uint32_t)) == 0) {
            NSInteger score = (tLen == fLen && pos == 0) ? 1200 : palette_starts_word_scalar(f, pos) ? 1100 : 1000;
            best = score - (NSInteger)MIN(pos, (size_t)50);
            goto out;
        }
    }
    if (tLen < 2) goto out;

    // Reject non-matches in one linear pass and capture a baseline score before
    // refining across a bounded number of later starting positions.
    uint32_t firstScalar = t[0];
    size_t firstStart = SIZE_MAX, firstEnd = 0, j = 0;
    NSInteger firstBoundaries = 0;
    for (size_t k = 0; k < fLen && j < tLen; ++k) {
        if (f[k] != t[j]) continue;
        if (j == 0) firstStart = k;
        if (palette_starts_word_scalar(f, k)) ++firstBoundaries;
        firstEnd = k;
        ++j;
    }
    if (j < tLen) goto out;

    size_t firstGaps = firstEnd - firstStart + 1 - tLen;
    best = 200 + 15 * MIN(firstBoundaries, 10) - 3 * (NSInteger)MIN(firstGaps, (size_t)40) - (NSInteger)MIN(firstStart, (size_t)40);
    size_t maxStarts = 64, startsTried = 0;
    for (size_t start = firstStart + 1; start <= fLen - tLen && startsTried < maxStarts; ++start) {
        if (f[start] != firstScalar) continue;
        ++startsTried;
        size_t matchIndex = 1;
        size_t end = start;
        size_t limit = MIN(fLen, start + tLen + 128);
        NSInteger boundaries = palette_starts_word_scalar(f, start) ? 1 : 0;
        for (size_t k = start + 1; k < limit && matchIndex < tLen; ++k) {
            if (f[k] != t[matchIndex]) continue;
            if (palette_starts_word_scalar(f, k)) ++boundaries;
            end = k;
            ++matchIndex;
        }
        if (matchIndex == tLen) {
            size_t gaps = end - start + 1 - tLen;
            NSInteger score = 200 + 15 * MIN(boundaries, 10) - 3 * (NSInteger)MIN(gaps, (size_t)40) - (NSInteger)MIN(start, (size_t)40);
            best = MAX(best, score);
        }
    }
out:
    if (t && t != termStack) free(t);
    if (f && f != fieldStack) free(f);
    return best;
}

static NSArray<NSString *> *palette_terms(NSString *query)
{
    if (query.length > 256) {
        NSUInteger cut = 256;
        unichar last = [query characterAtIndex:cut - 1];
        if (last >= 0xD800 && last <= 0xDBFF) --cut;
        query = [query substringToIndex:cut];
    }
    NSMutableArray *terms = [NSMutableArray array];
    for (NSString *term in [palette_fold(query) componentsSeparatedByCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet]) {
        if (!term.length) continue;
        [terms addObject:term];
        if (terms.count >= 16) break;
    }
    return terms;
}

static NSInteger palette_match_score(NSArray<NSString *> *terms, NSArray<NSString *> *fields)
{
    if (!terms.count) return 0;
    NSMutableArray *folded = [NSMutableArray arrayWithCapacity:fields.count];
    for (NSString *field in fields) [folded addObject:palette_fold(field)];
    NSInteger score = 0;
    for (NSString *term in terms) {
        NSInteger best = 0;
        for (NSUInteger j = 0; j < folded.count; ++j) {
            NSInteger candidate = palette_term_score(term, folded[j]);
            if (candidate) best = MAX(best, candidate + 12 * (NSInteger) (folded.count - j - 1));
        }
        if (!best) return -1;
        score += best;
    }
    return score;
}

static NSDictionary *palette_dictionary(id value)
{
    return [value isKindOfClass:NSDictionary.class] ? value : nil;
}

static NSArray *palette_array(id value)
{
    return [value isKindOfClass:NSArray.class] ? value : nil;
}

#include "palette_inventory.m"
#include "palette_safari.m"
#include "palette_recents.m"
#include "palette_library.m"

static BOOL palette_action_matches(const struct palette_command *command, NSDictionary *action, BOOL *robust)
{
    *robust = NO;
    id type = action[@"type"];
    if ([type isEqual:@"yabai_command"]) {
        NSArray *args = palette_array(action[@"arguments"]);
        int argc = palette_argc(command);
        if (args.count != (NSUInteger) (argc - 1)) return NO;
        for (int i = 1; i < argc; ++i) {
            if (i == 2 && !strncmp(command->id, "focus-", 6) && [args[1] isEqual:@"--focus-robust"]) *robust = YES;
            else if (![args[(NSUInteger) (i - 1)] isEqual:@(command->argv[i])]) return NO;
        }
        return YES;
    }
    if (!strncmp(command->id, "focus-", 6) && [type isEqual:@"focus_window"]) {
        if (action[@"boundary"] || action[@"on_boundary"] || action[@"include_floating"]) return NO;
        *robust = [action[@"robust"] isEqual:@YES];
        return [action[@"direction"] isEqual:@(command->argv[3])];
    }
    if (!strncmp(command->id, "warp-", 5) && [type isEqual:@"warp_window"])
        return [action[@"direction"] isEqual:@(command->argv[3])];
    if (!strncmp(command->id, "layout-", 7) && [type isEqual:@"set_space_layout"])
        return [action[@"layout"] isEqual:@(command->argv[3])];
    if (!strcmp(command->id, "rotate")) return [type isEqual:@"rotate_space"] && [action[@"degrees"] isEqual:@90];
    if (!strcmp(command->id, "balance")) return [type isEqual:@"balance_space"];
    if (!strcmp(command->id, "space-recent")) return [type isEqual:@"focus_recent_space"];
    if (!strcmp(command->id, "toggle-float")) return [type isEqual:@"toggle_floating"];
    if (!strcmp(command->id, "toggle-zoom")) return [type isEqual:@"toggle_zoom_fullscreen"];
    if (!strcmp(command->id, "reload")) return [type isEqual:@"reload_configuration"];
    return NO;
}

static NSString *palette_chord(NSArray *modifiers, NSString *key)
{
    NSDictionary *glyphs = @{@"ctrl": @"⌃", @"alt": @"⌥", @"shift": @"⇧", @"cmd": @"⌘", @"fn": @"fn "};
    NSMutableString *chord = [NSMutableString string];
    for (id modifier in modifiers) {
        if (![modifier isKindOfClass:NSString.class]) continue;
        NSString *name = modifier;
        NSString *side = @"";
        if ([name hasPrefix:@"left_"]) { side = @"L"; name = [name substringFromIndex:5]; }
        if ([name hasPrefix:@"right_"]) { side = @"R"; name = [name substringFromIndex:6]; }
        NSString *glyph = glyphs[name];
        if (glyph) [chord appendFormat:@"%@%@", side, glyph];
        else [chord appendFormat:@"%@+", modifier];
    }
    NSDictionary *keyGlyphs = @{@"Backspace": @"⌫", @"Delete": @"⌦", @"Return": @"↩", @"Tab": @"⇥"};
    [chord appendString:keyGlyphs[key] ?: key];
    return chord;
}

typedef NSDictionary<NSString *, NSDictionary<NSString *, NSString *> *> PaletteShortcutHints;

static PaletteShortcutHints *palette_shortcut_hints(NSDictionary *snapshot, NSString *(^format)(NSDictionary *))
{
    if (![snapshot[@"enabled"] isEqual:@YES]) return @{};
    NSMutableDictionary<NSString *, NSMutableOrderedSet<NSArray<NSString *> *> *> *sets = [NSMutableDictionary dictionary];
    for (id entry in palette_array(snapshot[@"bindings"])) {
        NSDictionary *binding = palette_dictionary(entry);
        NSArray *cases = palette_array(binding[@"cases"]);
        for (NSUInteger i = 0; i < cases.count; ++i) {
            NSDictionary *branch = palette_dictionary(cases[i]);
            NSDictionary *app = palette_dictionary(branch[@"application"]);
            NSDictionary *window = palette_dictionary(branch[@"window"]);
            if (!app || !window) continue;
            BOOL unconditional = app.count == 0 && window.count == 0;
            NSArray *actions = palette_array(branch[@"actions"]);
            if ([branch[@"disposition"] isEqual:@"consume"] && actions.count == 1 && branch[@"transition"] == NSNull.null) {
                NSDictionary *action = palette_dictionary(actions.firstObject);
                for (size_t j = 0; j < sizeof(palette_commands)/sizeof(*palette_commands); ++j) {
                    const struct palette_command *command = &palette_commands[j];
                    BOOL robust;
                    if (!palette_action_matches(command, action, &robust)) continue;
                    NSString *chord = format(binding);
                    if (!chord.length) continue;
                    NSString *identifier = @(command->id);
                    BOOL conditional = i || !unconditional;
                    NSString *note = conditional
                        ? (robust ? @" — Robust focus; depends on the focused app or window" : @" — Depends on the focused app or window")
                        : (robust ? @" — Robust focus (includes a screen-position fallback)" : @"");
                    if (!sets[identifier]) sets[identifier] = [NSMutableOrderedSet orderedSet];
                    [sets[identifier] addObject:@[chord, [chord stringByAppendingString:note]]];
                }
            }
            if (unconditional) break;
        }
    }
    NSMutableDictionary *hints = [NSMutableDictionary dictionaryWithCapacity:sets.count];
    for (NSString *identifier in sets) {
        NSMutableOrderedSet *chords = [NSMutableOrderedSet orderedSet];
        NSMutableArray *details = [NSMutableArray array];
        for (NSArray *pair in sets[identifier]) {
            [chords addObject:pair[0]];
            [details addObject:pair[1]];
        }
        hints[identifier] = @{@"label": [chords.array componentsJoinedByString:@" · "],
                              @"tooltip": [details componentsJoinedByString:@"\n"]};
    }
    return hints;
}

static NSString *palette_search_filter(NSString **query)
{
    *query = [*query stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    for (NSString *kind in @[@"window", @"space", @"tab", @"cmd", @"template"]) {
        NSString *prefix = [kind stringByAppendingString:@":"];
        if ([(*query).lowercaseString hasPrefix:prefix]) {
            *query = [*query substringFromIndex:prefix.length];
            return kind;
        }
    }
    return nil;
}

static NSDictionary *palette_base_inventory(PaletteRequest request)
{
    NSMutableDictionary *inventory = [NSMutableDictionary dictionaryWithDictionary:palette_inventory(request)];
    inventory[@"recents"] = palette_recent_entries();
    inventory[@"templates"] = palette_template_names();
    return inventory;
}

static BOOL palette_wants_tabs(NSString *query, NSArray *recents)
{
    NSString *filter = palette_search_filter(&query);
    return filter ? [filter isEqual:@"tab"] : palette_terms(query).count != 0 || palette_has_recent_tab(recents);
}

static NSArray<NSDictionary *> *palette_results(NSString *query, NSDictionary *inventory, PaletteShortcutHints *shortcuts)
{
    NSString *filter = palette_search_filter(&query);
    NSArray *terms = palette_terms(query);
    NSArray *recents = palette_array(inventory[@"recents"]);
    BOOL empty = !terms.count && !filter;
    NSMutableArray *rows = [NSMutableArray array];
    for (size_t i = 0; (!filter || [filter isEqual:@"cmd"]) && i < sizeof(palette_commands)/sizeof(*palette_commands); ++i) {
        const struct palette_command *command = &palette_commands[i];
        NSString *identifier = @(command->id), *subtitle = palette_subtitle(command);
        NSInteger score = palette_match_score(terms, @[command->title, command->keywords, identifier, subtitle]);
        if (score < 0) continue;
        NSString *why = palette_unavailable(identifier, inventory[@"layout"]);
        NSDictionary *hint = why ? @{@"label": why, @"tooltip": why} : shortcuts[identifier] ?: @{};
        [rows addObject:@{@"arg": identifier, @"title": command->title, @"subtitle": subtitle,
                          @"kind": @"Command", @"hint": hint, @"unavailable": @(why != nil), @"score": @(score)}];
    }
    if (!inventory || (empty && !recents.count)) return rows;
    NSUInteger commandCount = rows.count;

    NSMutableDictionary *recentRank = [NSMutableDictionary dictionaryWithCapacity:recents.count];
    NSMutableSet *recentKinds = [NSMutableSet setWithCapacity:3];
    for (NSUInteger i = 0; i < recents.count; ++i) {
        NSArray *entry = palette_array(recents[i]);
        if (entry.count != 2 || recentRank[entry]) continue;
        recentRank[entry] = @(recents.count - i);
        if (palette_string(entry[0])) [recentKinds addObject:entry[0]];
    }
    NSMutableDictionary *ranks = [NSMutableDictionary dictionary];

    NSMutableDictionary *spaceNames = [NSMutableDictionary dictionary];
    NSArray *origin = palette_array(inventory[@"focused"]);
    for (id raw in palette_array(inventory[@"spaces"])) {
        NSDictionary *space = palette_dictionary(raw);
        NSArray *ref = palette_space_ref(space);
        if (!ref) continue;
        NSString *label = palette_single_line(palette_string(space[@"label"]));
        NSString *number = [NSString stringWithFormat:@"Space %@", ref[1]];
        if (label.length) spaceNames[ref[1]] = label;
        if (filter && ![filter isEqual:@"space"]) continue;
        if (empty && ![recentKinds containsObject:@"space"]) continue;
        NSNumber *rank = recentRank.count ? recentRank[palette_recent_entry_for(@"space", ref) ?: @[]] : nil;
        if (empty && !rank) continue;
        NSString *title = label.length ? label : number;
        NSInteger score = palette_match_score(terms, @[title, number, @"desktop workspace"]);
        if (score < 0) continue;
        NSString *arg = palette_selection_token(@"space", ref, nil);
        if (!arg) continue;
        if (rank) ranks[arg] = rank;
        NSString *detail = [NSString stringWithFormat:@"%@ · Display %@", number, space[@"display"] ?: @"?"];
        BOOL fullscreen = [space[@"is-native-fullscreen"] boolValue];
        NSString *alt = !fullscreen && palette_valid_ref(origin, YES) ? palette_selection_token(@"send", ref, origin) : nil;
        NSString *help = alt ? @"Return: Focus Space · Shift–Return: Send focused window" :
            fullscreen ? @"Windows can only be sent to a Desktop Space" : @"Focus a window before sending it to a Space";
        [rows addObject:@{@"arg": arg, @"title": title, @"subtitle": detail,
                          @"alt": alt ?: @"", @"altTitle": alt ? @"Send focused window here" : help,
                          @"kind": @"Space", @"hint": @{@"label": detail, @"tooltip": help}, @"score": @(score)}];
    }
    for (id raw in palette_array(inventory[@"windows"])) {
        if (filter && ![filter isEqual:@"window"]) break;
        if (empty && ![recentKinds containsObject:@"window"]) break;
        NSDictionary *window = palette_dictionary(raw);
        NSArray *ref = palette_window_ref(window);
        if (!ref) continue;
        NSNumber *rank = recentRank.count ? recentRank[palette_recent_entry_for(@"window", ref) ?: @[]] : nil;
        if (empty && !rank) continue;
        NSString *app = palette_single_line(palette_string(window[@"app"])) ?: @"";
        NSString *title = palette_single_line(palette_string(window[@"title"]));
        if (!title.length) title = app.length ? app : @"Untitled Window";
        NSNumber *index = palette_positive_integer(window[@"space"], INT_MAX);
        NSString *space = index ? spaceNames[index] ?: [NSString stringWithFormat:@"Space %@", index] : @"";
        NSString *detail = space.length ? [NSString stringWithFormat:@"%@ · %@", app.length ? app : @"Window", space] : app;
        NSString *mark = palette_string(window[@"mark"]) ?: @"";
        if (mark.length) detail = [NSString stringWithFormat:@"@%@ · %@", mark, detail];
        NSInteger score = palette_match_score(terms, @[mark, title, app, space, @"window"]);
        if (score < 0) continue;
        NSString *arg = palette_selection_token(@"window", ref, nil), *alt = palette_selection_token(@"summon", ref, nil);
        if (!arg || !alt) continue;
        if (rank) ranks[arg] = rank;
        [rows addObject:@{@"arg": arg, @"title": title, @"subtitle": detail, @"alt": alt, @"altTitle": @"Bring window to this Space",
                          @"kind": @"Window", @"hint": @{@"label": detail, @"tooltip": @"Return: Jump to window · Shift–Return: Bring window here"},
                          @"score": @(score + ([window[@"has-focus"] boolValue] ? 1 : 0))}];
    }
    for (id raw in palette_array(inventory[@"tabs"])) {
        if (filter && ![filter isEqual:@"tab"]) break;
        if (empty && ![recentKinds containsObject:@"tab"]) break;
        NSDictionary *tab = palette_dictionary(raw);
        NSString *title = palette_single_line(palette_string(tab[@"title"]));
        NSArray *ref = palette_array(tab[@"ref"]);
        if (!title.length || !ref) continue;
        NSNumber *rank = recentRank.count ? recentRank[palette_recent_entry_for(@"tab", ref) ?: @[]] : nil;
        if (empty && !rank) continue;
        NSInteger score = palette_match_score(terms, @[title, @"Safari Tab", @"browser tabs"]);
        if (score < 0) continue;
        NSString *arg = palette_selection_token(@"tab", ref, nil);
        if (!arg) continue;
        if (rank) ranks[arg] = rank;
        NSString *detail = @"Safari Tab";
        if (palette_positive_integer(tab[@"window-index"], INT_MAX))
            detail = [NSString stringWithFormat:@"Safari Tab · Window %@", tab[@"window-index"]];
        [rows addObject:@{@"arg": arg, @"title": title, @"subtitle": detail,
                          @"kind": @"Safari Tab", @"hint": @{@"label": detail, @"tooltip": @"Return: Switch to this Safari tab"}, @"score": @(score)}];
    }
    if (!empty && (!filter || [filter isEqual:@"template"])) {
        for (NSString *name in palette_array(inventory[@"templates"])) {
            NSInteger score = palette_match_score(terms, @[name, @"layout template preview restore"]);
            if (score >= 0) [rows addObject:@{@"arg": [@"template:" stringByAppendingString:name], @"title": name,
                                            @"kind": @"Layout Template", @"subtitle": @"Layout Template", @"hint": @{@"label": @"Layout Template", @"tooltip": @"Return: Review layout changes before applying"}, @"score": @(score)}];
        }
    }
    if (empty) {
        NSMutableArray *recentRows = [NSMutableArray array];
        for (NSUInteger i = commandCount; i < rows.count; ++i) if (ranks[rows[i][@"arg"]]) [recentRows addObject:rows[i]];
        [recentRows sortUsingComparator:^NSComparisonResult(NSDictionary *a, NSDictionary *b) { return [ranks[b[@"arg"]] compare:ranks[a[@"arg"]]]; }];
        if (recentRows.count > 5) [recentRows removeObjectsInRange:NSMakeRange(5, recentRows.count - 5)];
        [recentRows addObjectsFromArray:[rows subarrayWithRange:NSMakeRange(0, commandCount)]];
        return recentRows;
    }
    [rows sortWithOptions:NSSortStable usingComparator:^NSComparisonResult(NSDictionary *a, NSDictionary *b) {
        NSComparisonResult score = [b[@"score"] compare:a[@"score"]];
        return score != NSOrderedSame ? score : [(ranks[b[@"arg"]] ?: @0) compare:ranks[a[@"arg"]] ?: @0];
    }];
    return rows.count > 100 ? [rows subarrayWithRange:NSMakeRange(0, 100)] : rows;
}

static NSString *palette_labeled_detail(NSString *kind, NSString *detail)
{
    if (!detail.length) return kind;
    if ([detail isEqual:kind] || [detail hasPrefix:[kind stringByAppendingString:@" "]]) return detail;
    return [NSString stringWithFormat:@"%@ · %@", kind, detail];
}

static NSArray<NSDictionary *> *palette_source_issues(NSString *query, NSDictionary *inventory)
{
    NSString *filter = palette_search_filter(&query);
    BOOL hasRecents = [inventory[@"recents"] count] != 0;
    if (!filter && !palette_terms(query).count && !hasRecents) return @[];
    NSMutableArray *issues = [NSMutableArray array];
    for (NSArray *source in @[@[@"window", @"windowNotice", @"Windows unavailable"], @[@"space", @"spaceNotice", @"Spaces unavailable"],
                               @[@"tab", @"tabNotice", @"Safari tabs unavailable"]]) {
        if (filter && ![filter isEqual:source[0]]) continue;
        NSString *detail = palette_single_line(palette_string(inventory[source[1]]));
        if (detail.length) [issues addObject:@{@"id": source[0], @"title": source[2], @"detail": detail}];
    }
    return issues;
}

static NSData *palette_alfred_json(NSString *query, NSDictionary *inventory, PaletteShortcutHints *shortcuts)
{
    NSMutableArray *items = [NSMutableArray array];
    for (NSDictionary *row in palette_results(query, inventory, shortcuts)) {
        NSString *arg = row[@"arg"], *subtitle = row[@"subtitle"];
        NSString *label = row[@"hint"][@"label"];
        if (label.length && ![label isEqual:subtitle]) subtitle = [NSString stringWithFormat:@"%@  ·  %@", subtitle, label];
        subtitle = palette_labeled_detail(row[@"kind"], subtitle);
        NSMutableDictionary *item = [@{@"uid": arg, @"arg": arg, @"title": row[@"title"], @"subtitle": subtitle} mutableCopy];
        if ([row[@"unavailable"] boolValue]) item[@"valid"] = @NO;
        if (row[@"alt"]) item[@"mods"] = @{@"shift": @{@"valid": @([row[@"alt"] length] != 0), @"arg": row[@"alt"], @"subtitle": row[@"altTitle"]}};
        [items addObject:item];
        [item release];
    }
    for (NSDictionary *issue in palette_source_issues(query, inventory))
        [items addObject:@{@"uid": [@"unavailable:" stringByAppendingString:issue[@"id"]], @"title": issue[@"title"], @"subtitle": issue[@"detail"], @"valid": @NO}];
    if (!items.count) [items addObject:@{@"title": @"No matching results", @"valid": @NO}];
    return [NSJSONSerialization dataWithJSONObject:@{@"items": items, @"skipknowledge": @YES} options:0 error:NULL];
}

static NSString *palette_execute(NSString *identifier, PaletteRequest request)
{
    if ([identifier hasPrefix:@"pick:"]) return palette_execute_selection(identifier, request);
    const struct palette_command *command = identifier ? palette_find(identifier.UTF8String) : NULL;
    if (!command) return @"Unknown palette command.";
    NSMutableArray *args = [NSMutableArray array];
    for (int i = 1, n = palette_argc(command); i < n; ++i) [args addObject:@(command->argv[i])];
    return palette_request_action(request, args);
}

@interface YabaiCommandPalettePanel : NSPanel
@end
@implementation YabaiCommandPalettePanel
- (BOOL)canBecomeKeyWindow { return YES; }
- (BOOL)canBecomeMainWindow { return NO; }
@end

static NSTextField *palette_row_label(NSString *text, NSString *tooltip)
{
    NSTextField *label = [NSTextField labelWithString:text];
    label.cell.usesSingleLineMode = YES;
    label.lineBreakMode = NSLineBreakByTruncatingTail;
    label.toolTip = tooltip;
    return label;
}

@interface YabaiPaletteRow : NSTableCellView
@property(nonatomic, assign) NSTextField *keys;
@end

@implementation YabaiPaletteRow
- (void)setFrameSize:(NSSize)size
{
    [super setFrameSize:size];
    self.needsLayout = YES;
}
- (void)layout
{
    [super layout];
    NSRect bounds = self.bounds;
    CGFloat inset = MIN(8, NSWidth(bounds) / 2);
    CGFloat left = NSMinX(bounds) + inset;
    CGFloat available = NSWidth(bounds) - 2 * inset;
    NSSize titleSize = self.textField.intrinsicContentSize;
    CGFloat titleWidth = available;
    if (self.keys) {
        // Distribute the row evenly between two columns and a shared gutter.
        NSSize keySize = self.keys.intrinsicContentSize;
        CGFloat gap = MIN(20, available / 4);
        CGFloat usable = available - gap;
        titleWidth = floor(usable / 2);
        CGFloat keyWidth = usable - titleWidth;
        self.keys.frame = NSMakeRect(left + titleWidth + gap, NSMidY(bounds) - keySize.height / 2, keyWidth, keySize.height);
    }
    self.textField.frame = NSMakeRect(left, NSMidY(bounds) - titleSize.height / 2, titleWidth, titleSize.height);
}
@end

static NSTableCellView *palette_result_cell(NSString *name, NSString *tooltip, NSDictionary *shortcut)
{
    YabaiPaletteRow *cell = [[[YabaiPaletteRow alloc] initWithFrame:NSZeroRect] autorelease];
    NSTextField *title = palette_row_label(name, tooltip);
    title.font = [NSFont systemFontOfSize:16];
    [cell addSubview:title];
    cell.textField = title;
    NSString *chords = shortcut[@"label"];
    if (chords.length) {
        NSTextField *keys = palette_row_label(chords, shortcut[@"tooltip"]);
        keys.alignment = NSTextAlignmentRight;
        keys.font = [NSFont systemFontOfSize:14];
        [cell addSubview:keys];
        cell.keys = keys;
    }
    return cell;
}

static void palette_activate_for_alert(void)
{
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    [NSApp activateIgnoringOtherApps:YES];
#pragma clang diagnostic pop
}

@interface YabaiCommandPalette : NSObject <NSTableViewDataSource, NSTableViewDelegate, NSTextFieldDelegate, NSWindowDelegate>
{
    int32_t _automationPromptCount;
}
@property(nonatomic, assign) NSTextField *search;
@property(nonatomic, assign) NSTableView *table;
@property(nonatomic, assign) NSTextField *emptyState;
@property(nonatomic, assign) NSTextField *notice;
@property(nonatomic, assign) NSScrollView *scroll;
@property(nonatomic, assign) NSRect resultsFrame;
@property(nonatomic, retain) NSArray<NSDictionary *> *results;
@property(nonatomic, retain) PaletteShortcutHints *shortcuts;
@property(nonatomic, retain) NSDictionary *inventory;
@property(nonatomic, retain) NSDictionary *safariInventory;
@property(nonatomic, copy) NSString *query;
@property(nonatomic, copy) NSString *actionNotice;
@property(nonatomic, retain) NSArray<NSDictionary *> *sourceIssues;
@property(nonatomic, copy) NSString *pickedIdentifier;
@property(nonatomic, copy) PaletteRequest request;
@property(nonatomic, copy) NSDictionary *(^prepareOverview)(void);
@property(nonatomic, retain) NSDictionary *overviewState;
@property(nonatomic, retain) id resignObserver;
@property(nonatomic) NSUInteger inventoryGeneration, resignSuppressToken;
@property(nonatomic) BOOL loading, loadingTabs, busy, closed, updatingSelection, suppressingResign;
@end

@implementation YabaiCommandPalette
- (void)clearResignObserver
{
    if (_resignObserver) {
        [[NSNotificationCenter defaultCenter] removeObserver:_resignObserver];
        [_resignObserver release];
        _resignObserver = nil;
    }
}
- (void)dealloc
{
    [self clearResignObserver];
    [_results release]; [_shortcuts release]; [_inventory release]; [_safariInventory release]; [_query release]; [_request release];
    [_prepareOverview release]; [_overviewState release]; [_actionNotice release]; [_sourceIssues release]; [_pickedIdentifier release];
    [super dealloc];
}
- (NSInteger)numberOfRowsInTableView:(NSTableView *)table { (void) table; return (NSInteger) self.results.count; }
- (NSView *)tableView:(NSTableView *)table viewForTableColumn:(NSTableColumn *)column row:(NSInteger)row
{
    (void) table; (void) column;
    NSDictionary *result = self.results[(NSUInteger) row];
    NSDictionary *hint = result[@"hint"];
    NSString *label = palette_labeled_detail(result[@"kind"], hint[@"label"]);
    NSDictionary *typedHint = @{@"label": label, @"tooltip": hint[@"tooltip"] ?: label};
    NSTableCellView *cell = palette_result_cell(result[@"title"], [result[@"arg"] hasPrefix:@"pick:"] ? result[@"title"] : result[@"subtitle"], typedHint);
    if ([result[@"unavailable"] boolValue]) cell.textField.textColor = NSColor.secondaryLabelColor;
    return cell;
}
- (void)selectRow:(NSInteger)row
{
    if (row < 0 || row >= (NSInteger) self.results.count) return;
    [self.table selectRowIndexes:[NSIndexSet indexSetWithIndex:(NSUInteger) row] byExtendingSelection:NO];
    [self.table scrollRowToVisible:row];
}
- (void)rememberTablePick:(id)sender
{
    (void)sender;
    NSInteger row = self.table.selectedRow;
    if (!self.updatingSelection && row >= 0 && row < (NSInteger)self.results.count)
        self.pickedIdentifier = self.results[(NSUInteger)row][@"arg"];
}
- (void)tableViewSelectionDidChange:(NSNotification *)notification { [self rememberTablePick:notification]; }
- (void)moveSelectionBy:(NSInteger)offset
{
    if (!self.results.count) return;
    NSInteger current = self.table.selectedRow;
    NSInteger row = current < 0 ? 0 : MAX(0, MIN(current + offset, (NSInteger)self.results.count - 1));
    [self selectRow:row];
    [self rememberTablePick:nil];
}
- (void)updateNotice
{
    NSMutableArray *names = [NSMutableArray array];
    NSMutableArray *details = [NSMutableArray array];
    if (self.actionNotice.length) [details addObject:self.actionNotice];
    for (NSDictionary *issue in self.sourceIssues) {
        [names addObject:issue[@"title"]];
        [details addObject:[NSString stringWithFormat:@"%@: %@", issue[@"title"], issue[@"detail"]]];
    }
    NSString *message = self.actionNotice ?: [names componentsJoinedByString:@" · "];
    self.notice.hidden = !message.length;
    self.notice.stringValue = palette_single_line(message);
    self.notice.toolTip = details.count ? [details componentsJoinedByString:@"\n"] : nil;
    NSRect frame = self.resultsFrame;
    if (message.length) frame.size.height = MAX(0, NSHeight(frame) - 24);
    self.scroll.frame = frame;
    NSRect empty = self.emptyState.frame;
    empty.origin.y = NSMaxY(frame) - 22;
    self.emptyState.frame = empty;
}
- (void)displayNotice:(NSString *)message
{
    self.actionNotice = message.length ? message : nil;
    [self updateNotice];
}
- (void)refreshResults
{
    NSMutableDictionary *inventory = [NSMutableDictionary dictionaryWithDictionary:self.inventory ?: @{}];
    if (self.safariInventory) [inventory addEntriesFromDictionary:self.safariInventory];
    self.updatingSelection = YES;
    self.results = palette_results(self.query ?: @"", inventory, self.shortcuts);
    [self.table reloadData];
    self.emptyState.hidden = self.results.count != 0;
    self.sourceIssues = palette_source_issues(self.query ?: @"", inventory);
    self.emptyState.stringValue = self.loading || self.loadingTabs ? @"Searching…" :
        self.sourceIssues.count ? @"No matching results from available sources" : @"No matching results";
    [self updateNotice];
    NSString *identifier = self.pickedIdentifier;
    NSInteger row = identifier ? -1 : 0;
    if (identifier) {
        for (NSUInteger i = 0; i < self.results.count; ++i) {
            if ([self.results[i][@"arg"] isEqual:identifier]) { row = (NSInteger)i; break; }
        }
    }
    // If the picked row vanished, leave nothing selected. Return must not
    // silently act on whichever replacement happened to rank first.
    if (row < 0 || !self.results.count) [self.table deselectAll:nil];
    else [self selectRow:row];
    self.updatingSelection = NO;
}
- (void)ensureBaseInventoryLoading
{
    if (!self.request || self.inventory || self.loading) return;
    self.loading = YES;
    NSUInteger generation = self.inventoryGeneration;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        @autoreleasepool {
            [self publishInventory:palette_base_inventory(self.request) tabs:NO generation:generation];
        }
    });
}
- (void)endResignSuppressionForToken:(NSUInteger)token
{
    if (token != self.resignSuppressToken) return;
    [self clearResignObserver];
    if (!self.closed && !self.busy && self.table.window && !self.table.window.isKeyWindow) {
        [self.table.window makeKeyAndOrderFront:nil];
        if (self.search) [self.table.window makeFirstResponder:self.search];
    }
    self.suppressingResign = NO;
}
- (void)deactivateAfterAlert
{
    [self clearResignObserver];
    self.resignSuppressToken += 1;
    NSUInteger token = self.resignSuppressToken;
    self.suppressingResign = YES;
    __block YabaiCommandPalette *unretained = self;
    self.resignObserver = [[NSNotificationCenter defaultCenter]
        addObserverForName:NSApplicationDidResignActiveNotification
                    object:NSApp
                     queue:nil
                usingBlock:^(NSNotification *note) {
                    (void) note;
                    YabaiCommandPalette *strong = unretained;
                    CFRunLoopPerformBlock(CFRunLoopGetMain(), (CFStringRef)NSModalPanelRunLoopMode, ^{
                        [strong endResignSuppressionForToken:token];
                    });
                    CFRunLoopWakeUp(CFRunLoopGetMain());
                }];
    [NSApp deactivate];
    if (!NSApp.isActive) {
        CFRunLoopPerformBlock(CFRunLoopGetMain(), (CFStringRef)NSModalPanelRunLoopMode, ^{
            [self endResignSuppressionForToken:token];
        });
        CFRunLoopWakeUp(CFRunLoopGetMain());
    } else {
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(200 * NSEC_PER_MSEC)),
                       dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
            CFRunLoopPerformBlock(CFRunLoopGetMain(), (CFStringRef)NSModalPanelRunLoopMode, ^{
                [self endResignSuppressionForToken:token];
            });
            CFRunLoopWakeUp(CFRunLoopGetMain());
        });
    }
}
- (void)loadTabsIfNeeded
{
    if (self.busy || !self.request || !self.inventory || self.loadingTabs || self.safariInventory || !palette_wants_tabs(self.query ?: @"", self.inventory[@"recents"])) return;
    self.loadingTabs = YES;
    NSUInteger generation = self.inventoryGeneration;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        @autoreleasepool {
            __block BOOL didIncrement = NO;
            NSDictionary *inventory = palette_safari_inventory_with_options(YES, ^(BOOL prompting) {
                if (prompting) {
                    didIncrement = YES;
                    __atomic_fetch_add(&self->_automationPromptCount, 1, __ATOMIC_ACQ_REL);
                } else if (didIncrement) {
                    didIncrement = NO;
                    CFRunLoopPerformBlock(CFRunLoopGetMain(), (CFStringRef)NSModalPanelRunLoopMode, ^{
                        if (!self.closed && !self.busy && generation == self.inventoryGeneration && !self.table.window.isKeyWindow) {
                            [self.table.window makeKeyAndOrderFront:nil];
                        }
                        __atomic_fetch_sub(&self->_automationPromptCount, 1, __ATOMIC_ACQ_REL);
                    });
                    CFRunLoopWakeUp(CFRunLoopGetMain());
                }
            });
            [self publishInventory:inventory tabs:YES generation:generation];
        }
    });
}
- (void)applyInventory:(NSDictionary *)inventory tabs:(BOOL)tabs generation:(NSUInteger)generation
{
    if (self.closed || generation != self.inventoryGeneration) return;
    if (tabs) {
        self.loadingTabs = NO;
        self.safariInventory = inventory;
        if (!inventory[@"tabNotice"]) palette_prune_stale_tab_recents(inventory[@"tabs"]);
    } else {
        self.loading = NO;
        self.inventory = inventory;
        if (!self.busy) [self loadTabsIfNeeded];
    }
    [self refreshResults];
}
- (void)publishInventory:(NSDictionary *)inventory tabs:(BOOL)tabs generation:(NSUInteger)generation
{
    CFRunLoopPerformBlock(CFRunLoopGetMain(), (CFStringRef)NSModalPanelRunLoopMode, ^{
        [self applyInventory:inventory tabs:tabs generation:generation];
    });
    CFRunLoopWakeUp(CFRunLoopGetMain());
}
- (void)refilter:(NSString *)query
{
    self.query = query;
    self.pickedIdentifier = nil;
    [self displayNotice:nil];
    [self ensureBaseInventoryLoading];
    [self loadTabsIfNeeded];
    [self refreshResults];
}
- (void)controlTextDidChange:(NSNotification *)notification { if (!self.busy) [self refilter:[notification.object stringValue]]; }
- (void)finishAction:(NSString *)identifier error:(NSString *)error overview:(NSDictionary *)overview
{
    if (self.closed) return;
    self.busy = NO;
    self.search.editable = YES;
    if (error) {
        self.inventoryGeneration += 1;
        self.loading = NO;
        self.loadingTabs = NO;
        self.inventory = nil;
        self.safariInventory = nil;
        [self displayNotice:error];
        [self ensureBaseInventoryLoading];
        [self loadTabsIfNeeded];
        [self refreshResults];
        if (!self.table.window.isKeyWindow) [self.table.window makeKeyAndOrderFront:nil];
        if (self.search) [self.table.window makeFirstResponder:self.search];
    } else {
        palette_record_recent(identifier);
        self.overviewState = overview;
        [NSApp stopModal];
    }
}
- (void)review:(NSDictionary *)prepared identifier:(NSString *)identifier template:(BOOL)isTemplate
{
    palette_activate_for_alert();
    NSDictionary *edit = isTemplate ? nil : palette_prompt_mark(prepared);
    BOOL accepted = isTemplate ? palette_confirm_template(prepared) : edit != nil;
    [self deactivateAfterAlert];
    if (!accepted) {
        self.busy = NO;
        self.search.editable = YES;
        [self loadTabsIfNeeded];
        if (!self.table.window.isKeyWindow) [self.table.window makeKeyAndOrderFront:nil];
        if (self.search) [self.table.window makeFirstResponder:self.search];
        return;
    }
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        @autoreleasepool {
            NSString *error = isTemplate ? palette_template_apply(self.request, prepared) : palette_set_mark(self.request, prepared, edit);
            CFRunLoopPerformBlock(CFRunLoopGetMain(), (CFStringRef)NSModalPanelRunLoopMode, ^{
                [self finishAction:identifier error:error overview:nil];
            });
            CFRunLoopWakeUp(CFRunLoopGetMain());
        }
    });
}
- (void)choose:(id)sender
{
    (void) sender;
    if (self.busy) return;
    NSInteger row = self.table.selectedRow;
    if (row < 0 || row >= (NSInteger)self.results.count) {
        if (self.pickedIdentifier) [self displayNotice:@"That result is no longer available. Select another result."];
        else NSBeep();
        return;
    }
    NSDictionary *result = self.results[(NSUInteger) row];
    NSEvent *event = NSApp.currentEvent;
    BOOL alternate = event.type == NSEventTypeKeyDown && (event.modifierFlags & NSEventModifierFlagShift) && result[@"alt"] != nil;
    NSString *identifier = alternate ? result[@"alt"] : result[@"arg"];
    if (!identifier.length) { [self displayNotice:result[@"altTitle"]]; return; }
    BOOL openOverview = [identifier isEqual:@"overview"], isTemplate = [identifier hasPrefix:@"template:"], mark = [identifier isEqual:@"mark"];
    [self displayNotice:nil];
    self.busy = YES;
    self.search.editable = NO;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        @autoreleasepool {
            NSDictionary *prepared = nil, *overview = nil;
            NSString *error = nil;
            if (isTemplate) {
                prepared = palette_template_preview(self.request, [identifier substringFromIndex:9], &error);
                if (!prepared && !error) error = @"Couldn’t load the template preview.";
            } else if (mark) {
                prepared = palette_mark_target(self.request);
                if (!prepared) error = @"Focus a window before assigning a mark.";
            } else if (openOverview) {
                overview = self.prepareOverview ? self.prepareOverview() : nil;
                if (!overview) error = @"Couldn’t load the workspace overview from yabai.";
            } else {
                if ([result[@"unavailable"] boolValue]) {
                    NSString *layout = palette_string(palette_dictionary(palette_action_query(self.request, @[@"--spaces", @"type", @"--space"]))[@"type"]);
                    error = palette_unavailable(identifier, layout);
                }
                if (!error) error = palette_execute(identifier, self.request);
            }
            CFRunLoopPerformBlock(CFRunLoopGetMain(), (CFStringRef)NSModalPanelRunLoopMode, ^{
                if (self.closed) return;
                if (prepared) [self review:prepared identifier:identifier template:isTemplate];
                else [self finishAction:identifier error:error overview:overview];
            });
            CFRunLoopWakeUp(CFRunLoopGetMain());
        }
    });
}
- (BOOL)control:(NSControl *)control textView:(NSTextView *)editor doCommandBySelector:(SEL)command
{
    (void) control; (void) editor;
    if (self.busy) {
        if (command == @selector(moveDown:) || command == @selector(moveUp:) ||
            command == @selector(insertNewline:) || command == @selector(cancelOperation:)) return YES;
        return NO;
    }
    if (command == @selector(moveDown:)) { [self moveSelectionBy:1]; return YES; }
    if (command == @selector(moveUp:)) { [self moveSelectionBy:-1]; return YES; }
    if (command == @selector(insertNewline:)) { [self choose:nil]; return YES; }
    if (command == @selector(cancelOperation:)) { [NSApp abortModal]; return YES; }
    return NO;
}
- (void)windowDidResignKey:(NSNotification *)notification
{
    (void) notification;
    if (self.closed) return;
    if (self.suppressingResign) {
        if (!self.busy && self.table.window) [self.table.window makeKeyAndOrderFront:nil];
        return;
    }
    if (!self.busy && __atomic_load_n(&self->_automationPromptCount, __ATOMIC_ACQUIRE) == 0) [NSApp abortModal];
}
- (BOOL)windowShouldClose:(NSWindow *)window { (void) window; if (!self.busy) [NSApp abortModal]; return NO; }
@end

static void palette_install_edit_menu(void)
{
    if (NSApp.mainMenu) return;
    NSMenu *bar = [[[NSMenu alloc] init] autorelease];
    NSMenuItem *editItem = [[[NSMenuItem alloc] init] autorelease];
    NSMenu *edit = [[[NSMenu alloc] initWithTitle:@"Edit"] autorelease];
    [edit addItemWithTitle:@"Undo" action:@selector(undo:) keyEquivalent:@"z"];
    [edit addItemWithTitle:@"Redo" action:@selector(redo:) keyEquivalent:@"Z"];
    [edit addItemWithTitle:@"Cut" action:@selector(cut:) keyEquivalent:@"x"];
    [edit addItemWithTitle:@"Copy" action:@selector(copy:) keyEquivalent:@"c"];
    [edit addItemWithTitle:@"Paste" action:@selector(paste:) keyEquivalent:@"v"];
    [edit addItemWithTitle:@"Select All" action:@selector(selectAll:) keyEquivalent:@"a"];
    editItem.submenu = edit;
    [bar addItem:editItem];
    NSApp.mainMenu = bar;
}

static NSScrollView *palette_results_view(NSRect frame, YabaiCommandPalette *controller)
{
    NSScrollView *scroll = [[[NSScrollView alloc] initWithFrame:frame] autorelease];
    // Keep scrolling available to the wheel and keyboard without drawing a bar.
    scroll.hasVerticalScroller = NO;
    scroll.hasHorizontalScroller = NO;
    scroll.drawsBackground = NO;
    NSTableView *table = [[[NSTableView alloc] initWithFrame:scroll.contentView.bounds] autorelease];
    table.style = NSTableViewStylePlain;
    table.autoresizingMask = NSViewWidthSizable;
    table.backgroundColor = NSColor.clearColor;
    table.intercellSpacing = NSMakeSize(0, table.intercellSpacing.height);
    table.columnAutoresizingStyle = NSTableViewLastColumnOnlyAutoresizingStyle;
    // One column leaves no separate shortcut column for AppKit to place
    // beyond the clip view's trailing edge.
    NSTableColumn *column = [[[NSTableColumn alloc] initWithIdentifier:@"command"] autorelease];
    column.resizingMask = NSTableColumnAutoresizingMask;
    column.width = scroll.contentSize.width;
    [table addTableColumn:column];
    table.headerView = nil;
    table.rowHeight = 30;
    table.dataSource = controller;
    table.delegate = controller;
    table.target = controller;
    table.action = @selector(rememberTablePick:);
    table.doubleAction = @selector(choose:);
    controller.table = table;
    scroll.documentView = table;
    return scroll;
}

static NSDictionary *palette_pick(PaletteShortcutHints *shortcuts, PaletteRequest request, NSDictionary *(^prepareOverview)(void))
{
    [NSApplication sharedApplication];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
    palette_install_edit_menu();
    NSScreen *screen = NSScreen.mainScreen;
    NSPoint pointer = NSEvent.mouseLocation;
    for (NSScreen *candidate in NSScreen.screens) if (NSPointInRect(pointer, candidate.frame)) { screen = candidate; break; }
    if (!screen) return nil;
    NSRect usable = screen.visibleFrame;
    CGFloat width = MIN(540, NSWidth(usable) - 32), height = MIN(380, NSHeight(usable) - 64);
    if (width < 180 || height < 120) return nil;
    NSRect frame = NSMakeRect(NSMidX(usable) - width/2, NSMidY(usable) - height/2, width, height);
    YabaiCommandPalettePanel *panel = [[[YabaiCommandPalettePanel alloc] initWithContentRect:frame
        styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
        backing:NSBackingStoreBuffered defer:NO] autorelease];
    panel.accessibilityLabel = @"Yabai Commands";
    panel.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
    panel.backgroundColor = [NSColor colorWithSRGBRed:28.0/255 green:28.0/255 blue:28.0/255 alpha:1.0];
    panel.opaque = YES;
    panel.hasShadow = YES;
    panel.level = NSFloatingWindowLevel;
    panel.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorTransient |
                               NSWindowCollectionBehaviorFullScreenAuxiliary | NSWindowCollectionBehaviorIgnoresCycle;
    panel.releasedWhenClosed = NO;
    panel.becomesKeyOnlyIfNeeded = NO;
    panel.hidesOnDeactivate = NO;
    panel.animationBehavior = NSWindowAnimationBehaviorNone;

    YabaiCommandPalette *controller = [[[YabaiCommandPalette alloc] init] autorelease];
    panel.delegate = controller;
    controller.shortcuts = shortcuts;
    controller.request = request;
    controller.prepareOverview = prepareOverview;
    NSTextField *search = [[[NSTextField alloc] initWithFrame:NSMakeRect(16, height - 40, width - 32, 28)] autorelease];
    search.bordered = NO;
    search.bezeled = NO;
    search.drawsBackground = NO;
    search.focusRingType = NSFocusRingTypeNone;
    search.editable = YES;
    search.selectable = YES;
    search.font = [NSFont systemFontOfSize:18];
    search.cell.usesSingleLineMode = YES;
    search.cell.scrollable = YES;
    search.accessibilityLabel = @"Search yabai commands";
    search.delegate = controller;
    controller.search = search;
    [panel.contentView addSubview:search];

    NSScrollView *scroll = palette_results_view(NSMakeRect(12, 12, width - 24, height - 58), controller);
    NSTableView *table = controller.table;
    controller.scroll = scroll;
    controller.resultsFrame = scroll.frame;
    [panel.contentView addSubview:scroll];

    NSTextField *notice = [NSTextField labelWithString:@""];
    notice.frame = NSMakeRect(20, height - 68, width - 40, 20);
    notice.font = [NSFont systemFontOfSize:14];
    notice.textColor = NSColor.systemRedColor;
    notice.lineBreakMode = NSLineBreakByTruncatingTail;
    controller.notice = notice;
    [panel.contentView addSubview:notice];

    NSTextField *empty = [NSTextField labelWithString:@"No matching yabai commands"];
    empty.frame = NSMakeRect(20, height - 70, width - 40, 20);
    empty.font = [NSFont systemFontOfSize:14];
    empty.lineBreakMode = NSLineBreakByTruncatingTail;
    empty.textColor = NSColor.secondaryLabelColor;
    controller.emptyState = empty;
    [panel.contentView addSubview:empty];
    [controller refilter:@""];
    [panel makeFirstResponder:search];
    [panel makeKeyAndOrderFront:nil];
    [search selectText:nil];
    NSText *editor = search.currentEditor;
    if ([editor isKindOfClass:NSTextView.class])
        ((NSTextView *)editor).insertionPointColor = [NSColor colorWithWhite:0.85 alpha:1.0];
    // The search editor handles text and its IME; handle navigation keys when
    // focus is outside the editor (table or panel) and Escape whenever not composing.
    id monitor = [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown handler:^NSEvent *(NSEvent *event) {
        if (event.window != panel) return event;
        if (controller.busy) return nil;
        NSResponder *responder = panel.firstResponder;
        BOOL inEditor = [responder isKindOfClass:NSTextView.class];
        BOOL composing = inEditor && [(NSTextView *)responder hasMarkedText];
        if (event.keyCode == 53 && !composing) { [NSApp abortModal]; return nil; }
        if (!inEditor && (event.keyCode == 125 || event.keyCode == 126) &&
            !(event.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagControl | NSEventModifierFlagOption | NSEventModifierFlagShift))) {
            [controller moveSelectionBy:event.keyCode == 125 ? 1 : -1];
            return nil;
        }
        NSEventModifierFlags nonShift = NSEventModifierFlagCommand | NSEventModifierFlagControl | NSEventModifierFlagOption;
        if ((event.keyCode == 36 || event.keyCode == 76) && !(event.modifierFlags & nonShift)) {
            if (!inEditor || ((event.modifierFlags & NSEventModifierFlagShift) && !composing)) {
                [controller choose:nil];
                return nil;
            }
        }
        return event;
    }];
    [NSApp runModalForWindow:panel];
    controller.closed = YES;
    [controller clearResignObserver];
    [NSEvent removeMonitor:monitor];
    search.delegate = nil;
    table.delegate = nil;
    table.dataSource = nil;
    table.target = nil;
    panel.delegate = nil;
    [panel orderOut:nil];
    return controller.overviewState;
}
