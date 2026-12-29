// `yabai --load-sa`, as root: installs the scripting addition when it is missing
// or outdated, has the loader inject its payload into the login user's Dock, and
// validates the payload with a handshake.
#include "sa.h"
#include "sa_install.h"
#include "../osax/socket_path.h"
#include "../osax/socket_identity.h"
#include "../osax/socket_deadline.h"
#include <errno.h>

static bool scripting_addition_parse_sudo_uid(const char *value, uid_t *uid)
{
    if (!value || !*value) return false;
    for (const char *cursor = value; *cursor; ++cursor) {
        if (*cursor < '0' || *cursor > '9') return false;
    }
    errno = 0;
    char *end;
    unsigned long parsed = strtoul(value, &end, 10);
    if (errno != 0 || *end != '\0' || (uid_t) parsed != parsed) return false;
    *uid = (uid_t) parsed;
    return true;
}

//
// NOTE: The payload runs in the Dock of the user who logged in. sudo names that
// user in SUDO_UID; nix-darwin's boot daemon runs --load-sa as root without
// sudo, and launchd starts it again until it exits 0, so then the user is the
// one who owns the console. Before anyone logs in, loginwindow's console
// belongs to root: there is no user yet, and the daemon tries again later.
//
static bool scripting_addition_login_uid(uid_t *uid)
{
    const char *sudo_uid = getenv("SUDO_UID");
    if (sudo_uid) return scripting_addition_parse_sudo_uid(sudo_uid, uid) && *uid != 0;

    struct stat console;
    if (stat("/dev/console", &console) != 0 || console.st_uid == 0) return false;

    *uid = console.st_uid;
    return true;
}

static bool scripting_addition_set_socket_path(void)
{
    uid_t uid = getuid();
    assert(uid == 0);

    if (!scripting_addition_login_uid(&uid)) return false;

    return yabai_socket_path(uid, YABAI_SOCKET_PAYLOAD,
                             g_sa_socket_file, sizeof(g_sa_socket_file), false);
}

//
// NOTE: The handshake reply is the payload's version, a NUL and its attribute
// bits. Whatever listens on the payload socket writes it and `--load-sa` reads
// it as root, so we read it only within the bytes that arrived, and give up on
// a listener that has not answered in a few seconds; a payload that has just
// loaded answers once it has looked up Dock's internals.
//

#define SA_HANDSHAKE_TIMEOUT_SECONDS 5

static bool scripting_addition_parse_handshake(const char *reply, size_t length, char *version, size_t version_size, uint32_t *attrib)
{
    const char *zero = memchr(reply, '\0', length);
    if (!zero) return false;

    size_t version_length = zero - reply;
    if (version_length >= version_size) return false;
    if (length - version_length - 1 < sizeof(uint32_t)) return false;

    memcpy(version, reply, version_length + 1);
    memcpy(attrib, zero + 1, sizeof(uint32_t));
    return true;
}

static bool scripting_addition_is_dock_peer(int sockfd)
{
    audit_token_t token;
    socklen_t size = sizeof(token);
    if (getsockopt(sockfd, SOL_LOCAL, LOCAL_PEERTOKEN, &token, &size) != 0 || size != sizeof(token)) return false;

    NSArray *dock = [NSRunningApplication runningApplicationsWithBundleIdentifier:@"com.apple.dock"];
    if (dock.count != 1 || ![dock[0] isFinishedLaunching] ||
        audit_token_to_pid(token) != [dock[0] processIdentifier]) return false;

    uid_t login_uid;
    if (!scripting_addition_login_uid(&login_uid) || audit_token_to_euid(token) != login_uid) return false;

    // The socket pathname belongs to the login user. Only Dock's Apple-signed
    // process may supply a successful root-side validation handshake.
    SecRequirementRef requirement = NULL;
    if (SecRequirementCreateWithString(CFSTR("anchor apple and identifier \"com.apple.dock\""),
                                       kSecCSDefaultFlags, &requirement) != errSecSuccess) return false;
    bool trusted = yabai_socket_peer_is_trusted(sockfd, login_uid, requirement);
    CFRelease(requirement);
    return trusted;
}

static bool scripting_addition_read_handshake(int sockfd, char *version, size_t version_size,
                                               uint32_t *attrib, unsigned timeout_seconds)
{
    char reply[BUFSIZ];
    uint64_t deadline;
    if (!yabai_socket_deadline_after_seconds(timeout_seconds, &deadline)) return false;

    size_t length = 0;
    while (length < sizeof(reply)) {
        ssize_t count = yabai_socket_recv_before_deadline(sockfd, reply + length,
                                                          sizeof(reply) - length, deadline);
        if (count < 0) return false;
        if (count == 0) return scripting_addition_parse_handshake(reply, length, version, version_size, attrib);
        length += (size_t) count;
    }
    return false;
}

static bool scripting_addition_request_handshake(char *version, size_t version_size, uint32_t *attrib)
{
    int sockfd;
    bool result = false;
    char bytes[] = { 0x01, 0x00, SA_OPCODE_HANDSHAKE };

    if (socket_open(&sockfd)) {
        // The payload closes the connection after its reply.
        if (socket_connect(sockfd, g_sa_socket_file) && scripting_addition_is_dock_peer(sockfd) &&
            send(sockfd, bytes, sizeof(bytes), MSG_NOSIGNAL) == sizeof(bytes)) {
            result = scripting_addition_read_handshake(sockfd, version, version_size, attrib,
                                                        SA_HANDSHAKE_TIMEOUT_SECONDS);
        }

        socket_close(sockfd);
    }

    return result;
}

static uint32_t scripting_addition_expected_attrib(void)
{
    //
    // NOTE: macOS 27 removed DPDesktopPictureManager, whose work the move_space lookup
    // now covers, and the payload no longer looks up setFrontWindow, which yabai does not use.
    //

    if ([[NSProcessInfo processInfo] operatingSystemVersion].majorVersion >= 27) {
        return OSAX_ATTRIB_ALL & ~(OSAX_ATTRIB_DPPM | OSAX_ATTRIB_SET_WINDOW);
    }

    return OSAX_ATTRIB_ALL;
}

static int scripting_addition_perform_validation(void)
{
    uint32_t attrib = 0;
    char version[SA_SOCKET_BUFF_LEN] = {0};
    bool is_latest_version_installed = scripting_addition_check() == 0;

    if (!scripting_addition_request_handshake(version, sizeof(version), &attrib)) {
        notify("scripting-addition", "connection failed!");
        return 1;
    }

    if (string_equals(version, OSAX_VERSION)) {
        uint32_t expected = scripting_addition_expected_attrib();
        if ((attrib & expected) == expected) {
            notify("scripting-addition", "payload v%s", version);
            return 0;
        }

        notify("scripting-addition", "payload (0x%X) doesn't support this macOS version!", attrib);
        return 1;
    }

    if (!is_latest_version_installed) {
        notify("scripting-addition", "payload is outdated, updating..");
        if (scripting_addition_install() != 0) return 1;
        notify("scripting-addition", "installed; retry --load-sa after Dock restarts");
        return 1;
    }

    notify("scripting-addition", "payload is outdated, restarting Dock.app..");
    scripting_addition_restart_dock();
    return 1;
}

#ifdef __arm64__
static bool scripting_addition_is_arm64e_enabled(void)
{
    char bootargs[2048];
    size_t len = sizeof(bootargs) - 1;

    if (sysctlbyname("kern.bootargs", bootargs, &len, NULL, 0) == 0) {
        if (strnstr(bootargs, "-arm64e_preview_abi", len)) {
            return true;
        }
    }

    return false;
}
#endif

static bool mach_loader_inject_payload(void)
{
    FILE *handle = popen("/Library/ScriptingAdditions/yabai.osax/Contents/MacOS/loader", "r");
    if (!handle) return false;

    int result = pclose(handle);
    if (WIFEXITED(result)) {
        return WEXITSTATUS(result) == 0;
    } else if (WIFSIGNALED(result)) {
        return false;
    } else if (WIFSTOPPED(result)) {
        return false;
    }

    return false;
}

int scripting_addition_load(void)
{
    int result = 0;
    int lockfd = -1;
    NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];

    if (!is_root()) {
        warn("yabai: scripting-addition must be loaded as root!\n");
        notify("scripting-addition", "must be loaded as root!");
        result = 1;
        goto out;
    }

    if (!scripting_addition_is_sip_friendly()) {
        warn("yabai: System Integrity Protection: Filesystem Protections and Debugging Restrictions must be disabled!\n");
        notify("scripting-addition", "System Integrity Protection: Filesystem Protections and Debugging Restrictions must be disabled!");
        result = 1;
        goto out;
    }

    if (!scripting_addition_set_socket_path()) {
        warn("yabai: could not determine the logged-in user whose Dock gets the scripting-addition!\n");
        notify("scripting-addition", "could not determine the logged-in user!");
        result = 1;
        goto out;
    }

    lockfd = scripting_addition_lock();
    if (lockfd == -1) {
        warn("yabai: could not lock the scripting-addition installation!\n");
        notify("scripting-addition", "could not lock the installation!");
        result = 1;
        goto out;
    }

    if (scripting_addition_check() != 0) {
        result = scripting_addition_install();
        if (result == 0) {
            notify("scripting-addition", "installed; retry --load-sa after Dock restarts");
            result = 1;
        }
        goto out;
    }

#ifdef __arm64__
    if (!scripting_addition_is_arm64e_enabled()) {
        warn("yabai: missing required nvram boot-arg '-arm64e_preview_abi'!\n");
        notify("scripting-addition", "missing required nvram boot-arg '-arm64e_preview_abi'!");
        result = 1;
        goto out;
    }
#endif

    if (!mach_loader_inject_payload()) {
        warn("yabai: scripting-addition failed to inject payload into Dock.app!\n");
        notify("scripting-addition", "failed to inject payload into Dock.app!");
        result = 1;
        goto out;
    }

    result = scripting_addition_perform_validation();

out:
    if (lockfd != -1) close(lockfd);
    [pool drain];
    return result;
}
