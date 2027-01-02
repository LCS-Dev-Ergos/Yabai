// The lists that display and Space queries print are complete JSON whatever is
// missing: no display is active while the only one sleeps, a display can have
// no Spaces yet, and a Space may have no view.
static uint32_t test_query_displays[] = { 7, 8 };
static uint64_t test_query_spaces[] = { 41, 42 };
static int test_query_display_count;
static uint32_t test_query_display_without_spaces;

uint32_t *display_manager_active_display_list(int *count)
{
    *count = test_query_display_count;
    return test_query_displays;
}

// Display 7 has Space 41 and display 8 both.
uint64_t *display_space_list(uint32_t did, int *count)
{
    if (did == test_query_display_without_spaces) return NULL;
    *count = did == 7 ? 1 : 2;
    return test_query_spaces;
}

uint64_t *window_space_list(uint32_t wid, int *count)
{
    return display_space_list(8, count);
}

enum test_query_list { TEST_QUERY_DISPLAYS, TEST_QUERY_SPACES, TEST_QUERY_DISPLAY_SPACES, TEST_QUERY_WINDOW_SPACES };

// Whether the query prints exactly the expected text, leaving out white space.
static bool test_query_prints(enum test_query_list list, const char *expected)
{
    char *output = NULL;
    size_t size = 0;
    struct window window = { .id = 601 };
    FILE *response = open_memstream(&output, &size);
    switch (list) {
    case TEST_QUERY_DISPLAYS:       display_manager_query_displays(response, DISPLAY_PROPERTY_ID); break;
    case TEST_QUERY_SPACES:         space_manager_query_spaces_for_displays(response, SPACE_PROPERTY_ID); break;
    case TEST_QUERY_DISPLAY_SPACES: space_manager_query_spaces_for_display(response, 8, SPACE_PROPERTY_ID); break;
    case TEST_QUERY_WINDOW_SPACES:  space_manager_query_spaces_for_window(response, &window, SPACE_PROPERTY_ID); break;
    }
    fclose(response);

    char *end = output;
    for (char *c = output; *c; ++c) if (!isspace((unsigned char) *c)) *end++ = *c;
    *end = '\0';

    bool matches = string_equals(output, expected);
    if (!matches) printf("                   expected %s, got %s\n", expected, output);
    free(output);
    return matches;
}

TEST_FUNC(query_lists,
{
    struct table saved_views = g_space_manager.view;
    bool saved_did_begin = g_space_manager.did_begin;
    struct view first = { .sid = 41 };
    struct view second = { .sid = 42 };
    g_space_manager.did_begin = false;
    table_init(&g_space_manager.view, 7, unit_hash_view, unit_compare_view);
    table_add(&g_space_manager.view, &first.sid, &first);
    table_add(&g_space_manager.view, &second.sid, &second);

    TEST_CHECK(test_query_prints(TEST_QUERY_DISPLAYS, "[]"), true);
    TEST_CHECK(test_query_prints(TEST_QUERY_SPACES, "[]"), true);

    test_query_display_count = 2;
    TEST_CHECK(test_query_prints(TEST_QUERY_DISPLAYS, "[{\"id\":7},{\"id\":8}]"), true);
    TEST_CHECK(test_query_prints(TEST_QUERY_SPACES, "[{\"id\":41},{\"id\":41},{\"id\":42}]"), true);
    TEST_CHECK(test_query_prints(TEST_QUERY_DISPLAY_SPACES, "[{\"id\":41},{\"id\":42}]"), true);
    TEST_CHECK(test_query_prints(TEST_QUERY_WINDOW_SPACES, "[{\"id\":41},{\"id\":42}]"), true);

    test_query_display_without_spaces = 8;
    TEST_CHECK(test_query_prints(TEST_QUERY_SPACES, "[{\"id\":41}]"), true);
    test_query_display_without_spaces = 7;
    TEST_CHECK(test_query_prints(TEST_QUERY_SPACES, "[{\"id\":41},{\"id\":42}]"), true);
    test_query_display_without_spaces = 0;

    table_remove(&g_space_manager.view, &second.sid);
    TEST_CHECK(test_query_prints(TEST_QUERY_SPACES, "[{\"id\":41},{\"id\":41}]"), true);
    TEST_CHECK(test_query_prints(TEST_QUERY_DISPLAY_SPACES, "[{\"id\":41}]"), true);
    TEST_CHECK(test_query_prints(TEST_QUERY_WINDOW_SPACES, "[{\"id\":41}]"), true);

    table_free(&g_space_manager.view);
    g_space_manager.view = saved_views;
    g_space_manager.did_begin = saved_did_begin;
    test_query_display_count = 0;
});
