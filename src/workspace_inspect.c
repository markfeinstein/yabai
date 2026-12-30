/* Included by message.c. Serialize committed state only, never build a view. */
static void workspace_ids(FILE *rsp, const uint32_t *ids, int count)
{
    fputc('[', rsp);
    for (int i = 0; i < count; ++i) fprintf(rsp, "%s%u", i ? "," : "", ids[i]);
    fputc(']', rsp);
}

static void workspace_node(FILE *rsp, const struct window_node *node)
{
    if (!node) { fputs("null", rsp); return; }
    struct area a = node->area;
    fprintf(rsp, "{\"frame\":{\"x\":%.9g,\"y\":%.9g,\"w\":%.9g,\"h\":%.9g},"
                 "\"split\":\"%s\",\"ratio\":%.9g,\"zoom\":%s,\"windows\":",
            a.x, a.y, a.w, a.h, window_node_split_str[node->split], node->ratio, json_bool(node->zoom != NULL));
    workspace_ids(rsp, node->window_list, node->window_count);
    fputs(",\"order\":", rsp);
    workspace_ids(rsp, node->window_order, node->window_count);
    fputs(",\"areas\":[", rsp);
    for (int i = 0; node->has_window_areas && i < node->window_count; ++i) {
        struct area frame = node->window_area[i];
        fprintf(rsp, "%s{\"x\":%.9g,\"y\":%.9g,\"w\":%.9g,\"h\":%.9g}",
                i ? "," : "", frame.x, frame.y, frame.w, frame.h);
    }
    fputs("],\"children\":[", rsp);
    if (node->left) {
        workspace_node(rsp, node->left);
        fputc(',', rsp);
        workspace_node(rsp, node->right);
    }
    fputs("]}", rsp);
}

static void workspace_tree(FILE *rsp, const struct view *view)
{
    fprintf(rsp, "{\"sid\":%" PRIu64 ",\"layout\":\"%s\",\"insertion\":%u,\"root\":",
            view->sid, view_type_str[view->layout], view->insertion_point);
    workspace_node(rsp, view->root);
    fputs("}\n", rsp);
}

static const char *workspace_keys[] = {
    "layout", "top_padding", "bottom_padding", "left_padding", "right_padding",
    "window_gap", "accordion_padding", "single_window_max_width", "single_window_min_width",
    "single_window_width_ratio", "split_ratio", "split_type", "auto_balance", "track_limit", "track_weights"
};
_Static_assert(array_count(workspace_keys) == DECLARATIVE_RUNTIME_SPACE_FIELD_COUNT, "update Space workspace_keys");

static void workspace_field_value(FILE *rsp, int i, union declarative_runtime_scalar v)
{
    switch (i) {
    case DECLARATIVE_RUNTIME_SPACE_LAYOUT: fprintf(rsp, "\"%s\"", view_type_str[v.integer]); break;
    case DECLARATIVE_RUNTIME_SPACE_SPLIT_TYPE: fprintf(rsp, "\"%s\"", window_node_split_str[v.integer]); break;
    case DECLARATIVE_RUNTIME_SPACE_AUTO_BALANCE: fprintf(rsp, "%u", v.u32); break;
    case DECLARATIVE_RUNTIME_SPACE_TRACK_WEIGHTS: {
        int n = 0;
        while (n < NODE_MAX_WINDOW_COUNT && v.track_weights.values[n]) ++n;
        workspace_ids(rsp, v.track_weights.values, n);
    } break;
    case DECLARATIVE_RUNTIME_SPACE_SINGLE_WINDOW_WIDTH_RATIO:
    case DECLARATIVE_RUNTIME_SPACE_SPLIT_RATIO: fprintf(rsp, "%.9g", v.real); break;
    default: fprintf(rsp, "%d", v.integer); break;
    }
}

static void workspace_explain(FILE *rsp, const struct view *view)
{
    static const char *sources[] = {"builtin","global","display","space","runtime-global","runtime-space"};
    struct declarative_space_effective current = {0};
    declarative_space_read_view(view, &current);
    fputc('{', rsp);
    for (int i = 0; i < DECLARATIVE_RUNTIME_SPACE_FIELD_COUNT; ++i) {
        enum declarative_setting_source source = view->policy_source[i];
        for (int id = 0; id < DECLARATIVE_CONFIG_COUNT; ++id) {
            if (declarative_space_field_for_id(id) == i && g_declarative_runtime_state.global[id].present)
                source = DECLARATIVE_SETTING_RUNTIME_GLOBAL;
        }
        if (view->runtime_ownership[i].present) source = DECLARATIVE_SETTING_RUNTIME_SPACE;
        fprintf(rsp, "%s\"%s\":{\"value\":", i ? "," : "", workspace_keys[i]);
        workspace_field_value(rsp, i, current.fields[i].value);
        const struct declarative_config_model *model = declarative_installed_model();
        uint32_t index = view->policy_index[i];
        const char *layer = sources[view->policy_source[i]];
        if (model && view->policy_source[i] == DECLARATIVE_SETTING_NATIVE_SPACE && index > model->space_count) {
            layer = "mode";
            index -= (uint32_t)model->space_count;
        }
        fprintf(rsp, ",\"source\":\"%s\",\"policy\":%u,\"layer\":\"%s\"}",
                sources[source], index, layer);
    }
    fputs("}\n", rsp);
}
