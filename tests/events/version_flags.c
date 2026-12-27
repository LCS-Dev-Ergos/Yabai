// The macOS version flags are set by one unit and read by all the others. This
// unit stands for yabai.c, which defines them, and workspace.m, which sets them;
// version_flags_reader.m stands for any other unit. It does not include
// workspace.h, so a header that gives each unit its own copy fails here at run
// time.

#include <assert.h>
#include <stdbool.h>
#include <stdio.h>

bool _workspace_is_macos_version_goldengate;
bool reader_is_macos_goldengate(void);

int main(void)
{
    assert(!reader_is_macos_goldengate());
    _workspace_is_macos_version_goldengate = true;
    assert(reader_is_macos_goldengate());

    puts("version flags: a flag set by one unit is seen by another");
    return 0;
}
