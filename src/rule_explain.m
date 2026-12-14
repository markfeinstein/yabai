// Preview the two passes of `rule --apply` on one tracked window. There are
// deliberately no window operations, warning reservations or one-shot claims.
struct rule_preview {
    uint16_t failed;
    const char *skip;
    const char *role_mismatch;
};

static NSString *rule_query_key(enum declarative_rule_field_id field)
{
    return @(declarative_rule_field_descriptors[field].query_name);
}

static NSDictionary *rule_explain_conditions(struct rule *rule, uint16_t failed)
{
    static const struct { enum rule_flag flag; enum declarative_rule_field_id field; } fields[] = {
        { RULE_APP_VALID, DECLARATIVE_RULE_FIELD_APP },
        { RULE_TITLE_VALID, DECLARATIVE_RULE_FIELD_TITLE },
        { RULE_ROLE_VALID, DECLARATIVE_RULE_FIELD_ROLE },
        { RULE_SUBROLE_VALID, DECLARATIVE_RULE_FIELD_SUBROLE },
        { RULE_IDENTIFIER_VALID, DECLARATIVE_RULE_FIELD_IDENTIFIER }
    };
    NSMutableDictionary *conditions = [NSMutableDictionary dictionary];
    for (size_t i = 0; i < array_count(fields); ++i) {
        if (rule_check_flag(rule, fields[i].flag)) {
            conditions[rule_query_key(fields[i].field)] = [NSNumber numberWithBool:!(failed & fields[i].flag)];
        }
    }
    return conditions;
}

static void rule_explain_winner(NSMutableDictionary *winners, enum declarative_rule_field_id field,
                                int index, id value)
{
    winners[rule_query_key(field)] = @{ @"rule": @(index), @"value": value };
}

static NSDictionary *rule_explain_effects(struct rule_effects *effects, struct rule_effect_sources *sources,
                                          int manage_index, bool managed)
{
    NSMutableDictionary *winners = [NSMutableDictionary dictionary];
    if (manage_index >= 0) rule_explain_winner(winners, DECLARATIVE_RULE_FIELD_MANAGE, manage_index, @(managed));
    if (effects->sid || effects->did) {
        if (effects->sid) rule_explain_winner(winners, DECLARATIVE_RULE_FIELD_SPACE, sources->target, @(effects->sid));
        else rule_explain_winner(winners, DECLARATIVE_RULE_FIELD_DISPLAY, sources->target, @(effects->did));
        rule_explain_winner(winners, DECLARATIVE_RULE_FIELD_FOLLOW, sources->target,
                            @(rule_effects_check_flag(effects, RULE_FOLLOW_SPACE)));
    }
    if (effects->sticky) rule_explain_winner(winners, DECLARATIVE_RULE_FIELD_STICKY, sources->sticky,
                                           [NSNumber numberWithBool:effects->sticky == RULE_PROP_ON]);
    if (effects->mff) rule_explain_winner(winners, DECLARATIVE_RULE_FIELD_MFF, sources->mff,
                                         [NSNumber numberWithBool:effects->mff == RULE_PROP_ON]);
    if (effects->fullscreen) rule_explain_winner(winners, DECLARATIVE_RULE_FIELD_FULLSCREEN, sources->fullscreen,
                                               [NSNumber numberWithBool:effects->fullscreen == RULE_PROP_ON]);
    if (rule_effects_check_flag(effects, RULE_OPACITY))
        rule_explain_winner(winners, DECLARATIVE_RULE_FIELD_OPACITY, sources->opacity, @(effects->opacity));
    if (rule_effects_check_flag(effects, RULE_LAYER))
        rule_explain_winner(winners, DECLARATIVE_RULE_FIELD_SUB_LAYER, sources->layer, @(layer_str[effects->layer]));
    if (effects->scratchpad)
        rule_explain_winner(winners, DECLARATIVE_RULE_FIELD_SCRATCHPAD, sources->scratchpad, @(effects->scratchpad));
    if (effects->grid[0]) {
        unsigned *g = effects->grid;
        rule_explain_winner(winners, DECLARATIVE_RULE_FIELD_GRID, sources->grid,
                            @[ @(g[0]), @(g[1]), @(g[2]), @(g[3]), @(g[4]), @(g[5]) ]);
    }
    return winners;
}

static NSDictionary *rule_preview_window(struct window *window, struct rule_preview *preview, struct rule_effects *effects)
{
    struct rule *rules = g_window_manager.rules;
    char *title = window_title_ts(window), *role = window_role_ts(window);
    char *subrole = window_subrole_ts(window), *identifier = window_identifier_ts(window);
    if (!title || !role || !subrole || !identifier) return nil;

    // Only manage=on needs the implicit role checks in the first pass. If
    // nothing writes manage, the existing rule flag survives reapplication.
    int manage_index = -1;
    bool managed = window_check_rule_flag(window, WINDOW_RULE_MANAGED);
    for (int i = 0; i < buf_len(rules); ++i) {
        struct rule *rule = &rules[i];
        struct rule_preview *p = &preview[i];
        p->failed = window_manager_rule_mismatches(rule, window, title, role, subrole, identifier, true);
        if (!window->is_root) p->skip = "not-root";
        else if (!window_manager_rule_is_available(rule, window->application, false, 0, window->id)) p->skip = "one-shot";
        else if (p->failed) p->skip = "conditions";
        if (p->skip) continue;
        p->role_mismatch = window_manager_rule_role_mismatch(rule, role, subrole);
        if (rule->effects.manage == RULE_PROP_UD || (rule->effects.manage == RULE_PROP_ON && p->role_mismatch)) continue;
        managed = rule->effects.manage == RULE_PROP_ON;
        manage_index = i;
    }

    bool eligible = window_manager_eligible_with_rule(window, managed);
    NSMutableArray *entries = [NSMutableArray array];
    struct rule_effect_sources sources = {0};
    for (int i = 0; i < buf_len(rules); ++i) {
        struct rule *rule = &rules[i];
        struct rule_preview *p = &preview[i];
        NSMutableDictionary *entry = [NSMutableDictionary dictionary];
        entry[@"index"] = @(i);
        entry[@"label"] = rule->label ? @(rule->label) : @"";
        entry[@"owner"] = rule->owner == RULE_OWNER_NATIVE ? @"native" : @"runtime";
        entry[@"conditions"] = rule_explain_conditions(rule, p->failed);
        const char *manage_skip = p->skip;
        if (!manage_skip && rule->effects.manage == RULE_PROP_ON) manage_skip = p->role_mismatch;
        if (manage_skip) entry[@"manage-skip"] = @(manage_skip);
        const char *skip = p->skip;
        if (!skip && !eligible) skip = "not-eligible";
        if (!skip && !managed) skip = p->role_mismatch;
        if (skip) {
            entry[@"effects-skip"] = @(skip);
        } else {
            struct rule_effects contribution;
            const char *error = rule_resolve_contribution(rule, NULL, false, &contribution);
            if (error) entry[@"target-error"] = @(error);
            if (!rule_fold_effects(&contribution, effects, &sources, i)) return nil;
        }
        [entries addObject:entry];
    }
    return @{ @"window": @(window->id), @"eligible": @(eligible), @"rules": entries,
              @"effects": rule_explain_effects(effects, &sources, manage_index, managed) };
}

bool window_manager_explain_rules(FILE *rsp, struct window *window)
{
    @autoreleasepool {
        int count = buf_len(g_window_manager.rules);
        struct rule_preview *preview = count ? calloc(count, sizeof(*preview)) : NULL;
        if (count && !preview) return false;
        struct rule_effects effects = {0};
        NSDictionary *report = rule_preview_window(window, preview, &effects);
        free(effects.scratchpad);
        free(preview);
        if (!report) return false;
        NSData *json = [NSJSONSerialization dataWithJSONObject:report options:NSJSONWritingSortedKeys error:NULL];
        if (!json) return false;
        fwrite(json.bytes, 1, json.length, rsp);
        fputc('\n', rsp);
        return true;
    }
}
