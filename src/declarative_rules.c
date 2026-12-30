#ifdef TESTS
static size_t declarative_rules_allocation_ordinal;
static size_t declarative_rules_fail_ordinal;
static void **declarative_rules_allocations;
static size_t declarative_rules_allocation_count;
static size_t declarative_rules_allocation_capacity;
static size_t declarative_rules_topology_validation_count;
static size_t declarative_rules_target_lookup_count;

static bool declarative_rules_should_fail(void)
{
    return ++declarative_rules_allocation_ordinal == declarative_rules_fail_ordinal;
}

static bool declarative_rules_track(void *value)
{
    if (!value) return true;
    if (declarative_rules_allocation_count == declarative_rules_allocation_capacity) {
        size_t capacity = declarative_rules_allocation_capacity ? declarative_rules_allocation_capacity * 2 : 256;
        if (capacity < declarative_rules_allocation_capacity || capacity > SIZE_MAX / sizeof(*declarative_rules_allocations)) return false;
        void **allocations = realloc(declarative_rules_allocations, capacity * sizeof(*allocations));
        if (!allocations) return false;
        declarative_rules_allocations = allocations;
        declarative_rules_allocation_capacity = capacity;
    }
    declarative_rules_allocations[declarative_rules_allocation_count++] = value;
    return true;
}

void declarative_rules_test_note_free(void *value)
{
    if (!value) return;
    for (size_t i = 0; i < declarative_rules_allocation_count; ++i) {
        if (declarative_rules_allocations[i] == value) {
            declarative_rules_allocations[i] = declarative_rules_allocations[--declarative_rules_allocation_count];
            if (declarative_rules_allocation_count == 0) {
                free(declarative_rules_allocations);
                declarative_rules_allocations = NULL;
                declarative_rules_allocation_capacity = 0;
            }
            return;
        }
    }
}

void declarative_rules_test_fail_allocation_at(size_t ordinal)
{
    declarative_rules_allocation_ordinal = 0;
    declarative_rules_fail_ordinal = ordinal;
}

size_t declarative_rules_test_outstanding_allocations(void) { return declarative_rules_allocation_count; }

void declarative_rules_test_reset_allocator(void)
{
    declarative_rules_allocation_ordinal = 0;
    declarative_rules_fail_ordinal = 0;
}

void declarative_rules_test_reset_operation_counts(void)
{
    declarative_rules_topology_validation_count = 0;
    declarative_rules_target_lookup_count = 0;
}

size_t declarative_rules_test_topology_validation_count(void) { return declarative_rules_topology_validation_count; }
size_t declarative_rules_test_target_lookup_count(void) { return declarative_rules_target_lookup_count; }
#else
static bool declarative_rules_should_fail(void) { return false; }
#endif

static void *declarative_rules_calloc(size_t count, size_t size)
{
    if (declarative_rules_should_fail()) return NULL;
    void *value = calloc(count, size);
#ifdef TESTS
    if (!declarative_rules_track(value)) {
        free(value);
        return NULL;
    }
#endif
    return value;
}

static char *declarative_rules_strdup(const char *value)
{
    if (!value) return NULL;
    if (declarative_rules_should_fail()) return NULL;
    char *copy = strdup(value);
#ifdef TESTS
    if (!declarative_rules_track(copy)) {
        free(copy);
        return NULL;
    }
#endif
    return copy;
}

static void declarative_rules_free(void *value)
{
#ifdef TESTS
    declarative_rules_test_note_free(value);
#endif
    free(value);
}

static bool declarative_rule_usable_uuid(const char *uuid)
{
    return uuid && uuid[0] != '\0';
}

static bool declarative_rule_space_identity(const struct declarative_rule_space_entry *space,
                                            struct declarative_space_identity *identity)
{
    if (!space || !identity) return false;
    *identity = space->identity;
    if (declarative_space_identity_valid(identity)) return true;
    if (!space->uuid || !space->uuid[0] || strlen(space->uuid) >= sizeof(identity->uuid)) return false;
    *identity = (struct declarative_space_identity) {
        .has_uuid = true, .sid = space->sid, .kind = space->kind,
        .mission_control_ordinal = space->mission_control_ordinal
    };
    memcpy(identity->uuid, space->uuid, strlen(space->uuid) + 1);
    identity->fingerprint = declarative_space_identity_fingerprint(identity);
    return declarative_space_identity_valid(identity);
}

bool declarative_rule_topology_validate(const struct declarative_rule_topology_snapshot *snapshot)
{
#ifdef TESTS
    ++declarative_rules_topology_validation_count;
#endif
    if (!snapshot || (!snapshot->displays && snapshot->display_count) ||
        (!snapshot->spaces && snapshot->space_count) || snapshot->display_count == 0 ||
        snapshot->space_count == 0 || snapshot->display_count > DECLARATIVE_CONFIG_MAX_SPACES ||
        snapshot->space_count > DECLARATIVE_CONFIG_MAX_SPACES) return false;

    for (size_t i = 0; i < snapshot->display_count; ++i) {
        const struct declarative_rule_display_entry *display = &snapshot->displays[i];
        if (!display->did || !declarative_rule_usable_uuid(display->uuid) ||
            !isfinite(display->center.x) || !isfinite(display->center.y) ||
            display->managed_ordinal < 0 || (size_t) display->managed_ordinal >= snapshot->display_count) return false;
        for (size_t j = 0; j < i; ++j) {
            if (snapshot->displays[j].did == display->did ||
                strcmp(snapshot->displays[j].uuid, display->uuid) == 0 ||
                snapshot->displays[j].managed_ordinal == display->managed_ordinal) return false;
        }
    }

    bool display_has_space[snapshot->display_count];
    memset(display_has_space, 0, sizeof(display_has_space));
    for (size_t i = 0; i < snapshot->space_count; ++i) {
        const struct declarative_rule_space_entry *space = &snapshot->spaces[i];
        struct declarative_space_identity identity = {0};
        if (!space->sid || !space->uuid || space->kind < 0 ||
            space->mission_control_ordinal < 0 || (size_t) space->mission_control_ordinal >= snapshot->space_count ||
            !space->parent_did || !declarative_rule_usable_uuid(space->parent_display_uuid) ||
            space->parent_display_ordinal < 0 || (size_t) space->parent_display_ordinal >= snapshot->display_count ||
            !declarative_rule_space_identity(space, &identity)) return false;

        const struct declarative_rule_display_entry *parent = NULL;
        for (size_t j = 0; j < snapshot->display_count; ++j) {
            const struct declarative_rule_display_entry *candidate = &snapshot->displays[j];
            if (candidate->did == space->parent_did) parent = candidate;
        }
        if (!parent || parent->managed_ordinal != space->parent_display_ordinal ||
            strcmp(parent->uuid, space->parent_display_uuid) != 0 ||
            identity.sid != space->sid || identity.kind != space->kind ||
            identity.mission_control_ordinal != space->mission_control_ordinal ||
            strcmp(identity.uuid, space->uuid) != 0 ||
            (!identity.has_uuid &&
             (identity.parent_did != space->parent_did ||
              identity.parent_display_ordinal != space->parent_display_ordinal ||
              strcmp(identity.parent_display_uuid, space->parent_display_uuid) != 0))) return false;
        display_has_space[parent->managed_ordinal] = true;

        for (size_t j = 0; j < i; ++j) {
            bool duplicate_uuid = space->uuid[0] && snapshot->spaces[j].uuid[0] &&
                                  strcmp(snapshot->spaces[j].uuid, space->uuid) == 0;
            struct declarative_space_identity previous_identity = {0};
            if (!declarative_rule_space_identity(&snapshot->spaces[j], &previous_identity)) return false;
            bool same_identity = declarative_space_identity_equal(&previous_identity, &identity);
            bool collision = previous_identity.fingerprint == identity.fingerprint && !same_identity;
            if (snapshot->spaces[j].sid == space->sid || duplicate_uuid || same_identity || collision ||
                snapshot->spaces[j].mission_control_ordinal == space->mission_control_ordinal) return false;
        }
    }
    for (size_t i = 0; i < snapshot->display_count; ++i) if (!display_has_space[i]) return false;
    return true;
}

struct rule_fold_context
{
    struct declarative_rule_display_entry *displays;
    size_t display_count;
    struct declarative_rule_space_entry *spaces;
    size_t space_count;
    const struct declarative_space_identity *last_desktop;
    bool uuid_target_blocked[];
};

void declarative_rule_fold_context_destroy(struct rule_fold_context *context)
{
    if (!context) return;
    if (context->displays) {
        for (size_t i = 0; i < context->display_count; ++i) {
            declarative_rules_free((void *) context->displays[i].uuid);
        }
    }
    if (context->spaces) {
        for (size_t i = 0; i < context->space_count; ++i) {
            declarative_rules_free((void *) context->spaces[i].uuid);
            declarative_rules_free((void *) context->spaces[i].parent_display_uuid);
        }
    }
    declarative_rules_free(context->displays);
    declarative_rules_free(context->spaces);
    declarative_rules_free(context);
}

struct rule_fold_context *declarative_rule_fold_context_create(const struct declarative_rule_topology_snapshot *snapshot)
{
    if (!declarative_rule_topology_validate(snapshot)) return NULL;

    struct rule_fold_context *context =
        declarative_rules_calloc(1, sizeof(*context) + snapshot->space_count * sizeof(bool));
    if (!context) return NULL;
    context->display_count = snapshot->display_count;
    context->space_count = snapshot->space_count;
    context->displays = declarative_rules_calloc(context->display_count, sizeof(*context->displays));
    context->spaces = declarative_rules_calloc(context->space_count, sizeof(*context->spaces));
    if (!context->displays || !context->spaces) goto fail;

    for (size_t i = 0; i < context->display_count; ++i) {
        context->displays[i] = snapshot->displays[i];
        context->displays[i].uuid = declarative_rules_strdup(snapshot->displays[i].uuid);
        if (!context->displays[i].uuid) goto fail;
    }
    for (size_t i = 0; i < context->space_count; ++i) {
        context->spaces[i] = snapshot->spaces[i];
        if (!declarative_rule_space_identity(&snapshot->spaces[i], &context->spaces[i].identity)) goto fail;
        const struct declarative_space_identity *identity = &context->spaces[i].identity;
        if (identity->kind == 0 && (!context->last_desktop ||
            identity->mission_control_ordinal > context->last_desktop->mission_control_ordinal)) {
            context->last_desktop = identity;
        }
        context->spaces[i].uuid = declarative_rules_strdup(snapshot->spaces[i].uuid);
        context->spaces[i].parent_display_uuid = declarative_rules_strdup(snapshot->spaces[i].parent_display_uuid);
        if (!context->spaces[i].uuid || !context->spaces[i].parent_display_uuid) goto fail;
    }
    return context;

fail:
    declarative_rule_fold_context_destroy(context);
    return NULL;
}

bool rule_fold_context_target_is_valid(const struct rule_fold_context *context, enum rule_target_kind target,
                                       uint64_t id, const char *uuid, int kind,
                                       const struct declarative_space_identity *identity)
{
    if (!context || !uuid || !id) return false;
    if (target == RULE_TARGET_DISPLAY) {
        for (size_t i = 0; i < context->display_count; ++i) {
#ifdef TESTS
            ++declarative_rules_target_lookup_count;
#endif
            if (context->displays[i].did == id) return strcmp(context->displays[i].uuid, uuid) == 0;
        }
    } else if (target == RULE_TARGET_SPACE) {
        for (size_t i = 0; i < context->space_count; ++i) {
#ifdef TESTS
            ++declarative_rules_target_lookup_count;
#endif
            if (context->spaces[i].sid == id) {
                if (context->spaces[i].kind != kind) return false;
                if (declarative_space_identity_valid(identity)) {
                    return declarative_space_identity_equal(&context->spaces[i].identity, identity);
                }
                return uuid && uuid[0] && strcmp(context->spaces[i].uuid, uuid) == 0;
            }
        }
    }
    return false;
}

int rule_fold_context_user_space_for_uuid(const struct rule_fold_context *context, const char *uuid, uint64_t *sid)
{
    *sid = 0;
    if (!context || !uuid || !uuid[0]) return 0;
    for (size_t i = 0; i < context->space_count; ++i) {
        const struct declarative_rule_space_entry *space = &context->spaces[i];
        /* The validated snapshot guarantees unique nonempty UUIDs. Only
         * ordinary Desktops are eligible for declarative Space policies. */
        if (!context->uuid_target_blocked[i] && space->kind == 0 && strcmp(space->uuid, uuid) == 0) {
            *sid = space->sid;
            return space->mission_control_ordinal + 1;
        }
    }
    return 0;
}

const struct declarative_space_identity *rule_fold_context_last_desktop(const struct rule_fold_context *context)
{
    return context ? context->last_desktop : NULL;
}

void declarative_rule_fold_context_restrict_live_targets(struct rule_fold_context *candidate,
                                                          const struct rule_fold_context *installed)
{
    /* A validation-only publication can invalidate the old slot but cannot
     * newly bind a Desktop without also committing the Space policy. */
    if (!declarative_space_identity_same_position(candidate->last_desktop,
                                                  rule_fold_context_last_desktop(installed))) {
        candidate->last_desktop = NULL;
    }
    for (size_t i = 0; i < candidate->space_count; ++i) {
        const struct declarative_rule_space_entry *space = &candidate->spaces[i];
        uint64_t sid;
        candidate->uuid_target_blocked[i] =
            !rule_fold_context_user_space_for_uuid(installed, space->uuid, &sid) || sid != space->sid;
    }
}

static int declarative_rule_display_compare(const struct declarative_rule_display_entry *a,
                                            const struct declarative_rule_display_entry *b, int order)
{
    double ap = order == DISPLAY_ARRANGEMENT_ORDER_Y ? a->center.y : a->center.x;
    double bp = order == DISPLAY_ARRANGEMENT_ORDER_Y ? b->center.y : b->center.x;
    if (ap < bp) return -1;
    if (ap > bp) return 1;
    double as = order == DISPLAY_ARRANGEMENT_ORDER_Y ? a->center.x : a->center.y;
    double bs = order == DISPLAY_ARRANGEMENT_ORDER_Y ? b->center.x : b->center.y;
    if (as < bs) return -1;
    if (as > bs) return 1;
    return (a->managed_ordinal > b->managed_ordinal) - (a->managed_ordinal < b->managed_ordinal);
}

static char *declarative_rule_strdup(const char *value)
{
    return declarative_rules_strdup(value);
}

enum declarative_rule_matcher_copy_result
{
    DECLARATIVE_RULE_MATCHER_COPY_OK,
    DECLARATIVE_RULE_MATCHER_COPY_ALLOCATION_FAILED,
    DECLARATIVE_RULE_MATCHER_COPY_INVALID
};

static enum declarative_rule_matcher_copy_result
declarative_rule_copy_matcher(struct rule *rule, int index, const char *pattern, bool exclude)
{
    char **strings[] = { &rule->app, &rule->title, &rule->role, &rule->subrole, &rule->identifier };
    regex_t *regexes[] = { &rule->app_regex, &rule->title_regex, &rule->role_regex, &rule->subrole_regex, &rule->identifier_regex };
    enum rule_flag valid[] = { RULE_APP_VALID, RULE_TITLE_VALID, RULE_ROLE_VALID, RULE_SUBROLE_VALID, RULE_IDENTIFIER_VALID };
    enum rule_flag excluded[] = { RULE_APP_EXCLUDE, RULE_TITLE_EXCLUDE, RULE_ROLE_EXCLUDE, RULE_SUBROLE_EXCLUDE, RULE_IDENTIFIER_EXCLUDE };
    if (pattern_compile(regexes[index], pattern) != PATTERN_COMPILE_OK) {
        return DECLARATIVE_RULE_MATCHER_COPY_INVALID;
    }
    *strings[index] = declarative_rule_strdup(pattern);
    if (!*strings[index]) {
        regfree(regexes[index]);
        memset(regexes[index], 0, sizeof(*regexes[index]));
        return DECLARATIVE_RULE_MATCHER_COPY_ALLOCATION_FAILED;
    }
    rule_set_flag(rule, valid[index]);
    if (exclude) rule_set_flag(rule, excluded[index]);
    return DECLARATIVE_RULE_MATCHER_COPY_OK;
}

static bool declarative_rule_clone(const struct rule *source, struct rule *destination)
{
    memset(destination, 0, sizeof(*destination));
    destination->owner = source->owner;
    destination->source_rule_index = source->source_rule_index;
    destination->generation = source->generation;
    strcpy(destination->display_preference, source->display_preference);
    destination->target_unavailable = source->target_unavailable;
    destination->space_by_uuid = source->space_by_uuid;
    destination->expected_space_kind = source->expected_space_kind;
    destination->space_identity = source->space_identity;
    destination->warning_state = source->warning_state;
    destination->effects = source->effects;
    destination->effects.scratchpad = NULL;
    destination->flags = source->flags & ~(RULE_APP_VALID | RULE_TITLE_VALID | RULE_ROLE_VALID | RULE_SUBROLE_VALID |
                                           RULE_IDENTIFIER_VALID | RULE_ONE_SHOT_REMOVE);

    if ((source->label && !(destination->label = declarative_rule_strdup(source->label))) ||
        (source->display_uuid && !(destination->display_uuid = declarative_rule_strdup(source->display_uuid))) ||
        (source->space_uuid && !(destination->space_uuid = declarative_rule_strdup(source->space_uuid))) ||
        (source->effects.scratchpad && !(destination->effects.scratchpad = declarative_rule_strdup(source->effects.scratchpad)))) goto fail;

    const char *patterns[] = { source->app, source->title, source->role, source->subrole, source->identifier };
    enum rule_flag valid[] = { RULE_APP_VALID, RULE_TITLE_VALID, RULE_ROLE_VALID, RULE_SUBROLE_VALID, RULE_IDENTIFIER_VALID };
    enum rule_flag excluded[] = { RULE_APP_EXCLUDE, RULE_TITLE_EXCLUDE, RULE_ROLE_EXCLUDE, RULE_SUBROLE_EXCLUDE, RULE_IDENTIFIER_EXCLUDE };
    for (int i = 0; i < 5; ++i) {
        if (rule_check_flag((struct rule *) source, valid[i]) &&
            declarative_rule_copy_matcher(destination, i, patterns[i],
                                          rule_check_flag((struct rule *) source, excluded[i])) !=
                DECLARATIVE_RULE_MATCHER_COPY_OK) goto fail;
    }
    return true;
fail:
    rule_destroy(destination);
    return false;
}

static enum declarative_rule_prepare_result declarative_rule_from_model(const struct declarative_rule_model *model,
                                                                         size_t model_index, uint64_t generation,
                                                                         const struct declarative_rule_display_entry *display,
                                                                         const struct declarative_rule_space_entry *space,
                                                                         bool target_unavailable,
                                                                         struct rule *rule)
{
    memset(rule, 0, sizeof(*rule));
    rule->owner = RULE_OWNER_NATIVE;
    rule->source_rule_index = (uint32_t) model_index;
    rule->generation = generation;
    if (!model->space_present) strcpy(rule->display_preference, model->display_preference);
    rule->target_unavailable = target_unavailable;
    if (model->label && !(rule->label = declarative_rule_strdup(model->label))) goto allocation_failure;
    for (int i = 0; i < 5; ++i) {
        if (model->matcher_present[i]) {
            enum declarative_rule_matcher_copy_result copy =
                declarative_rule_copy_matcher(rule, i, model->matchers[i].pattern,
                                              model->matchers[i].exclude);
            if (copy == DECLARATIVE_RULE_MATCHER_COPY_INVALID) {
                rule_destroy(rule);
                return DECLARATIVE_RULE_PREPARE_INVALID_REGEX;
            }
            if (copy == DECLARATIVE_RULE_MATCHER_COPY_ALLOCATION_FAILED) goto allocation_failure;
        }
    }
    if (model->one_shot) rule_set_flag(rule, RULE_ONE_SHOT);
    if (display) {
        rule->effects.did = display->did;
        if (!(rule->display_uuid = declarative_rule_strdup(display->uuid))) goto allocation_failure;
    }
    rule->effects.space_by_last = model->space_by_last;
    if (model->space_uuid) {
        rule->space_by_uuid = true;
        if (!(rule->space_uuid = declarative_rule_strdup(model->space_uuid))) goto allocation_failure;
    } else if (space) {
        rule->effects.sid = space->sid;
        rule->expected_space_kind = space->kind;
        if (!declarative_rule_space_identity(space, &rule->space_identity)) goto allocation_failure;
        if (!(rule->space_uuid = declarative_rule_strdup(space->uuid))) goto allocation_failure;
    }
    if ((model->display_present || model->space_present) && model->follow) rule_effects_set_flag(&rule->effects, RULE_FOLLOW_SPACE);
    if (model->grid_present) memcpy(rule->effects.grid, model->grid, sizeof(model->grid));
    if (model->opacity_present) { rule->effects.opacity = model->opacity; rule_effects_set_flag(&rule->effects, RULE_OPACITY); }
    rule->effects.manage = model->scratchpad ? RULE_PROP_OFF :
                           model->manage_present ? (model->manage ? RULE_PROP_ON : RULE_PROP_OFF) : RULE_PROP_UD;
    rule->effects.sticky = model->sticky_present ? (model->sticky ? RULE_PROP_ON : RULE_PROP_OFF) : RULE_PROP_UD;
    rule->effects.mff = model->mff_present ? (model->mff ? RULE_PROP_ON : RULE_PROP_OFF) : RULE_PROP_UD;
    rule->effects.fullscreen = model->fullscreen_present ? (model->fullscreen ? RULE_PROP_ON : RULE_PROP_OFF) : RULE_PROP_UD;
    if (model->layer_present) { rule->effects.layer = model->layer; rule_effects_set_flag(&rule->effects, RULE_LAYER); }
    if (model->scratchpad && !(rule->effects.scratchpad = declarative_rule_strdup(model->scratchpad))) goto allocation_failure;
    return DECLARATIVE_RULE_PREPARE_OK;
allocation_failure:
    rule_destroy(rule);
    return DECLARATIVE_RULE_PREPARE_ALLOCATION_FAILED;
}

void declarative_prepared_rules_destroy(struct declarative_prepared_rules *prepared)
{
    if (!prepared) return;
    for (size_t i = 0; i < prepared->count; ++i) {
        if (prepared->templates) rule_destroy(&prepared->templates[i]);
        if (prepared->live && prepared->live_present && prepared->live_present[i]) rule_destroy(&prepared->live[i]);
    }
    declarative_rules_free(prepared->templates);
    declarative_rules_free(prepared->live);
    declarative_rules_free(prepared->live_present);
    declarative_rules_free(prepared->warning_states);
    memset(prepared, 0, sizeof(*prepared));
}

bool declarative_prepared_rule_rearm(struct declarative_prepared_rules *prepared, size_t index)
{
    if (!prepared || index >= prepared->count) return false;
    struct rule replacement = {0};
    if (!declarative_rule_clone(&prepared->templates[index], &replacement)) return false;
    if (prepared->live_present[index]) rule_destroy(&prepared->live[index]);
    prepared->live[index] = replacement;
    prepared->live_present[index] = true;
    return true;
}

enum declarative_rule_prepare_result declarative_prepare_rules(const struct declarative_rule_model *models, size_t count,
                                                                const struct declarative_rule_topology_snapshot *snapshot,
                                                                int display_order, uint64_t generation,
                                                                const char *const *runtime_labels, size_t runtime_label_count,
                                                                struct declarative_prepared_rules *prepared)
{
    if (!prepared) return DECLARATIVE_RULE_PREPARE_INVALID_TOPOLOGY;
    memset(prepared, 0, sizeof(*prepared));
    if (generation == 0) return DECLARATIVE_RULE_PREPARE_INVALID_GENERATION;
    if (!declarative_rule_topology_validate(snapshot) ||
        display_order < DISPLAY_ARRANGEMENT_ORDER_DEFAULT || display_order > DISPLAY_ARRANGEMENT_ORDER_Y)
        return DECLARATIVE_RULE_PREPARE_INVALID_TOPOLOGY;
    if ((!models && count) || (!runtime_labels && runtime_label_count) ||
        count > DECLARATIVE_CONFIG_MAX_RULES) return DECLARATIVE_RULE_PREPARE_INVALID_TOPOLOGY;

    for (size_t i = 0; i < count; ++i) {
        if (!models[i].label) continue;
        for (size_t j = 0; j < i; ++j) if (models[j].label && strcmp(models[i].label, models[j].label) == 0)
            return DECLARATIVE_RULE_PREPARE_LABEL_COLLISION;
        for (size_t j = 0; j < runtime_label_count; ++j) if (runtime_labels[j] && strcmp(models[i].label, runtime_labels[j]) == 0)
            return DECLARATIVE_RULE_PREPARE_LABEL_COLLISION;
    }

    const struct declarative_rule_display_entry **ordered = declarative_rules_calloc(snapshot->display_count, sizeof(*ordered));
    if (!ordered) return DECLARATIVE_RULE_PREPARE_ALLOCATION_FAILED;
    for (size_t i = 0; i < snapshot->display_count; ++i) ordered[snapshot->displays[i].managed_ordinal] = &snapshot->displays[i];
    if (display_order != DISPLAY_ARRANGEMENT_ORDER_DEFAULT) {
        for (size_t i = 1; i < snapshot->display_count; ++i) {
            const struct declarative_rule_display_entry *entry = ordered[i];
            size_t j = i;
            while (j > 0 && declarative_rule_display_compare(entry, ordered[j - 1], display_order) < 0) {
                ordered[j] = ordered[j - 1];
                --j;
            }
            ordered[j] = entry;
        }
    }

    prepared->templates = declarative_rules_calloc(count, sizeof(*prepared->templates));
    prepared->live = declarative_rules_calloc(count, sizeof(*prepared->live));
    prepared->live_present = declarative_rules_calloc(count, sizeof(*prepared->live_present));
    prepared->warning_states = declarative_rules_calloc(count, sizeof(*prepared->warning_states));
    prepared->count = count;
    if (count && (!prepared->templates || !prepared->live || !prepared->live_present || !prepared->warning_states)) {
        declarative_rules_free(ordered);
        declarative_prepared_rules_destroy(prepared);
        return DECLARATIVE_RULE_PREPARE_ALLOCATION_FAILED;
    }

    enum declarative_rule_prepare_result result = DECLARATIVE_RULE_PREPARE_OK;
    for (size_t i = 0; i < count; ++i) {
        const struct declarative_rule_display_entry *display = NULL;
        const struct declarative_rule_space_entry *space = NULL;
        bool target_unavailable = false;
        if (models[i].display_present && !models[i].display_preference[0] && models[i].display_index <= 0) {
            result = DECLARATIVE_RULE_PREPARE_INVALID_TOPOLOGY;
            break;
        }
        if (models[i].space_by_last
                ? (!models[i].space_present || models[i].space_uuid || models[i].space_index != 0)
                : models[i].space_uuid
                ? (!models[i].space_present || !models[i].space_uuid[0] || models[i].space_index != 0)
                : (models[i].space_present && models[i].space_index <= 0)) {
            result = DECLARATIVE_RULE_PREPARE_INVALID_TOPOLOGY;
            break;
        }

        /* Space wins over display. Live targets resolve against the published
         * context, so only index targets need a numeric binding here. */
        if (models[i].space_present && !models[i].space_uuid && !models[i].space_by_last) {
            if ((size_t) models[i].space_index > snapshot->space_count) {
                target_unavailable = true;
            } else {
                for (size_t j = 0; j < snapshot->space_count; ++j) {
                    if (snapshot->spaces[j].mission_control_ordinal == models[i].space_index - 1) {
                        space = &snapshot->spaces[j];
                        break;
                    }
                }
                if (!space) { result = DECLARATIVE_RULE_PREPARE_INVALID_TOPOLOGY; break; }
            }
            if (space && models[i].display_present && !models[i].display_preference[0] && (size_t) models[i].display_index <= snapshot->display_count) {
                display = ordered[models[i].display_index - 1];
                if (!display) { result = DECLARATIVE_RULE_PREPARE_INVALID_TOPOLOGY; break; }
            }
        } else if (!models[i].space_present && models[i].display_present && !models[i].display_preference[0]) {
            if ((size_t) models[i].display_index > snapshot->display_count) {
                target_unavailable = true;
            } else {
                display = ordered[models[i].display_index - 1];
                if (!display) { result = DECLARATIVE_RULE_PREPARE_INVALID_TOPOLOGY; break; }
            }
        }
        result = declarative_rule_from_model(&models[i], i, generation, display, space,
                                             target_unavailable, &prepared->templates[i]);
        if (result != DECLARATIVE_RULE_PREPARE_OK) break;
        prepared->templates[i].warning_state = &prepared->warning_states[i];
        if (!declarative_rule_clone(&prepared->templates[i], &prepared->live[i])) { result = DECLARATIVE_RULE_PREPARE_ALLOCATION_FAILED; break; }
        prepared->live_present[i] = true;
    }
    declarative_rules_free(ordered);
    if (result != DECLARATIVE_RULE_PREPARE_OK) declarative_prepared_rules_destroy(prepared);
    return result;
}
