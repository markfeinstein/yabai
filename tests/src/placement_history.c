static bool placement_test_query(char *message, const char *expected)
{
    FILE *rsp = tmpfile();
    if (!rsp) return false;
    handle_domain_window(rsp, message_test_token("window"), message);
    rewind(rsp);
    char line[4096] = {0};
    bool found = fgets(line, sizeof(line), rsp) && strstr(line, expected);
    fclose(rsp);
    return found;
}

TEST_FUNC(placement_history_tracks_window_lifetime_and_removal,
{
    MESSAGE_TEST_LAYOUT_FIXTURE;
    char query[] = "12300\0--explain\0";
    char bad[] = "12300\0--explain\0--close\0";
    TEST_CHECK(placement_test_query(query, "\"event\":\"tracked\""), true);
    TEST_CHECK(placement_test_query(bad, "does not take arguments"), true);
    fixture.windows[0].is_root = true;
    fixture.windows[0].is_eligible = true;
    window_set_rule_flag(&fixture.windows[0], WINDOW_RULE_MANAGED);
    TEST_CHECK(placement_test_query(query, "\"eligible\":true"), true);
    window_clear_rule_flag(&fixture.windows[0], WINDOW_RULE_MANAGED);
    TEST_CHECK(placement_test_query(query, "\"eligible\":false"), true);
    TEST_OVERRIDE(g_window_manager.rules, NULL);
    char label[] = "terminal\"one";
    struct rule rule = { .label = label };
    TEST_CHECK(buf_try_push(g_window_manager.rules, rule), true);
    window_manager_apply_manage_rules_to_window(&g_space_manager, &g_window_manager, &fixture.windows[0],
                                               "private title", "AXWindow", "AXStandardWindow", false, 0);
    buf_free(g_window_manager.rules);
    label[0] = 'x';
    TEST_CHECK(placement_test_query(query, "\"label\":\"terminal\\\"one\""), true);
    TEST_CHECK(placement_test_query(query, "private title"), false);
    for (int i = 0; i < PLACEMENT_CAPACITY; ++i) placement_record(&fixture.windows[1], "other", 0, 0);
    TEST_CHECK(placement_test_query(query, "\"history\":[]"), true);
    window_manager_remove_managed_window(&g_window_manager, 12300);
    TEST_CHECK(placement_test_query(query, "\"event\":\"untiled\""), true);
    window_manager_remove_window(&g_window_manager, 12300);
    TEST_CHECK(window_manager_add_window(&g_window_manager, &fixture.windows[0]), true);
    TEST_CHECK(placement_test_query(query, "\"event\":\"untiled\""), false);
    TEST_CHECK(placement_test_query(query, "\"event\":\"tracked\""), true);
});
