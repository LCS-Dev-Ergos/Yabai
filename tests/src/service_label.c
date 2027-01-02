// A service file of an earlier version is rewritten under this version's label
// with its user's changes, and only when it starts the same binary.
static TEST_SIG(service_relabel)
{
    char *test_name = "service_relabel";
    bool result = true;

    char legacy[64], path[64];
    snprintf(legacy, sizeof(legacy), "/tmp/yabai-service-test-%d.legacy", getpid());
    snprintf(path, sizeof(path), "/tmp/yabai-service-test-%d.plist", getpid());
    unlink(path);

    NSString *legacy_name = [NSString stringWithUTF8String:legacy];
    NSString *name = [NSString stringWithUTF8String:path];
    NSDictionary *service = @{ @"Label": @"com.asmvik.yabai", @"ProgramArguments": @[ @"/opt/bin/yabai", @"-V" ], @"Nice": @5 };
    TEST_CHECK([service writeToFile:legacy_name atomically:YES], true);

    TEST_CHECK(unit_service_relabel(legacy, path, "/opt/homebrew/bin/yabai"), false);
    TEST_CHECK(access(path, F_OK), -1);

    TEST_CHECK(unit_service_relabel(legacy, path, "/opt/bin/yabai"), true);
    NSMutableDictionary *expected = [NSMutableDictionary dictionaryWithDictionary:service];
    expected[@"Label"] = @"com.lcs.yabai";
    TEST_CHECK([expected isEqual:[NSDictionary dictionaryWithContentsOfFile:name]], true);

    // A file that is no property list is left alone.
    unlink(path);
    TEST_CHECK([@"yabai" writeToFile:legacy_name atomically:YES encoding:NSUTF8StringEncoding error:NULL], true);
    TEST_CHECK(unit_service_relabel(legacy, path, "/opt/bin/yabai"), false);
    TEST_CHECK(access(path, F_OK), -1);

    unlink(legacy);
    return result;
}
