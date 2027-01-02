#include <Foundation/Foundation.h>

#include <mach-o/getsect.h>
#include <mach-o/dyld.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <mach/vm_map.h>
#include <mach/vm_page_size.h>
#include <objc/message.h>
#include <objc/runtime.h>

#include <CoreGraphics/CoreGraphics.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <sys/un.h>
#include <unistd.h>
#include <libproc.h>
#include <netdb.h>
#include <dlfcn.h>

#include <pthread.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "common.h"
#include "socket_path.h"
#include "socket_identity.h"
#include "socket_deadline.h"
#include "pattern.h"

#ifdef __x86_64__
#include "x64_payload.m"
#elif __arm64__
#include "arm64_payload.m"
#include <ptrauth.h>
#endif

#define page_align(addr) (vm_address_t)((uintptr_t)(addr) & (~(vm_page_size - 1)))
#define try_unpack(v) (message + sizeof(v) <= message_end ? (memcpy(&v, message, sizeof(v)), message += sizeof(v), true) : false)
#define unpack(v) if (!try_unpack(v)) return false
#define unpack_capacity(size) ((message_end - message) / (int)(size))

static char *message_end;

// The daemon stops waiting for a reply after a second and closes its end. A
// reply after that must fail without raising SIGPIPE, which Dock neither
// ignores nor catches. SO_NOSIGPIPE cannot be set on a connection whose peer
// has already closed, so every reply passes MSG_NOSIGNAL instead.
static void payload_reply(int sockfd, const void *bytes, size_t length)
{
    send(sockfd, bytes, length, MSG_NOSIGNAL);
}

extern int SLSMainConnectionID(void);
extern CGError SLSGetConnectionPSN(int cid, ProcessSerialNumber *psn);
extern CGError SLSGetWindowAlpha(int cid, uint32_t wid, float *alpha);
extern CGError SLSSetWindowAlpha(int cid, uint32_t wid, float alpha);
extern OSStatus SLSMoveWindowWithGroup(int cid, uint32_t wid, CGPoint *point);
extern CGError SLSReassociateWindowsSpacesByGeometry(int cid, CFArrayRef window_list);
extern CGError SLSGetWindowOwner(int cid, uint32_t wid, int *window_cid);
extern CGError SLSConnectionGetPID(int cid, pid_t *pid);
extern CGError SLSSetWindowTags(int cid, uint32_t wid, uint64_t *tags, size_t tag_size);
extern CGError SLSClearWindowTags(int cid, uint32_t wid, uint64_t *tags, size_t tag_size);
extern CGError SLSGetWindowBounds(int cid, uint32_t wid, CGRect *frame);
extern CGError SLSGetWindowTransform(int cid, uint32_t wid, CGAffineTransform *t);
extern CGError SLSSetWindowTransform(int cid, uint32_t wid, CGAffineTransform t);
extern CGError SLSOrderWindow(int cid, uint32_t wid, int order, uint32_t rel_wid);
extern void SLSManagedDisplaySetCurrentSpace(int cid, CFStringRef display_ref, uint64_t sid);
extern uint64_t SLSManagedDisplayGetCurrentSpace(int cid, CFStringRef display_ref);
extern CFStringRef SLSCopyManagedDisplayForSpace(int cid, uint64_t sid);
extern CFArrayRef SLSCopyManagedDisplaySpaces(int cid);
extern CGError SLSMoveManagedSpaceToDisplayIndex(int cid, uint64_t sid, CFStringRef display_uuid, uint32_t index);
extern void SLSMoveWindowsToManagedSpace(int cid, CFArrayRef window_list, uint64_t sid);
extern void SLSShowSpaces(int cid, CFArrayRef space_list);
extern void SLSHideSpaces(int cid, CFArrayRef space_list);
extern CFTypeRef SLSTransactionCreate(int cid);
extern CGError SLSTransactionCommit(CFTypeRef transaction, int synchronous);
extern CGError SLSTransactionOrderWindowGroup(CFTypeRef transaction, uint32_t wid, int order, uint32_t rel_wid);
extern CGError SLSTransactionSetWindowSystemAlpha(CFTypeRef transaction, uint32_t wid, float alpha);
extern CGError SLSTransactionSetSpaceAlpha(CFTypeRef transaction, uint64_t sid, float alpha);
extern CGError SLSTransactionSetSpaceAbsoluteLevel(CFTypeRef transaction, uint64_t sid, int level);
extern CGError SLSTransactionShowSpace(CFTypeRef transaction, uint64_t sid);
extern CGError SLSTransactionHideSpace(CFTypeRef transaction, uint64_t sid);
extern CGError SLSTransactionSetManagedDisplayCurrentSpace(CFTypeRef transaction, CFStringRef display_ref, uint64_t sid);
extern CFArrayRef SLSCopyWindowsWithOptionsAndTags(int cid, uint32_t owner, CFArrayRef spaces, uint32_t options, uint64_t *set_tags, uint64_t *clear_tags);
extern CGError SLSGetWindowLevel(int cid, uint32_t wid, int *level);
extern float SLSSpaceGetAlpha(int cid, uint64_t sid);
extern int SLSSpaceGetAbsoluteLevel(int cid, uint64_t sid);
extern CGError SLSSetWindowSubLevel(int cid, uint32_t wid, int level);

static id dock_spaces;
static id dp_desktop_picture_manager;
static uint64_t add_space_fp;
static uint64_t remove_space_fp;
static uint64_t move_space_fp;
static uint64_t set_front_window_fp;
static uint64_t animation_time_addr;
static bool macOSSequoia;
static bool macOSGoldenGate;

//
// NOTE: Since macOS 27, move_space_fp is a Swift method of the Dock that takes the display
// UUID as a Swift String. Strings are made with String(cString:) and released through the
// Swift runtime, both resolved when the payload loads.
//

struct swift_string { uint64_t bits; void *object; };
typedef struct swift_string (*swift_string_create_call)(const char *cstring) __attribute__((swiftcall));
typedef void (*swift_bridge_object_release_call)(void *object);
static swift_string_create_call swift_string_create;
static swift_bridge_object_release_call swift_bridge_object_release;

static pthread_t daemon_thread;
static int daemon_sockfd;
static SecRequirementRef daemon_requirement;

static void dump_class_info(Class c)
{
    const char *name = class_getName(c);
    unsigned int count = 0;

    Ivar *ivar_list = class_copyIvarList(c, &count);
    for (unsigned int i = 0; i < count; i++) {
        Ivar ivar = ivar_list[i];
        const char *ivar_name = ivar_getName(ivar);
        NSLog(@"%s ivar: %s", name, ivar_name);
    }
    if (ivar_list) free(ivar_list);

    objc_property_t *property_list = class_copyPropertyList(c, &count);
    for (unsigned int i = 0; i < count; i++) {
        objc_property_t property = property_list[i];
        const char *prop_name = property_getName(property);
        NSLog(@"%s property: %s", name, prop_name);
    }
    if (property_list) free(property_list);

    Method *method_list = class_copyMethodList(c, &count);
    for (unsigned int i = 0; i < count; i++) {
        Method method = method_list[i];
        const char *method_name = sel_getName(method_getName(method));
        NSLog(@"%s method: %s", name, method_name);
    }
    if (method_list) free(method_list);
}

__unused static Class dump_class_info_by_name(const char *name)
{
    Class c = objc_getClass(name);
    if (c != nil) {
        dump_class_info(c);
    }
    return c;
}

static uint64_t static_base_address(void)
{
    const struct segment_command_64 *command = getsegbyname("__TEXT");
    uint64_t addr = command->vmaddr;
    return addr;
}

static uint64_t image_slide(void)
{
    char path[1024];
    uint32_t size = sizeof(path);

    if (_NSGetExecutablePath(path, &size) != 0) {
        return -1;
    }

    for (uint32_t i = 0; i < _dyld_image_count(); i++) {
        if (strcmp(_dyld_get_image_name(i), path) == 0) {
            return _dyld_get_image_vmaddr_slide(i);
        }
    }

    return 0;
}

static bool verify_os_version(NSOperatingSystemVersion os_version)
{
    NSLog(@"[yabai-sa] checking for macOS %ld.%ld.%ld compatibility!", os_version.majorVersion, os_version.minorVersion, os_version.patchVersion);

#ifdef __x86_64__
    if (os_version.majorVersion == 11) {
        return true; // Big Sur 11.0
    } else if (os_version.majorVersion == 12) {
        return true; // Monterey 12.0
    } else if (os_version.majorVersion == 13) {
        return true; // Ventura 13.0
    } else if (os_version.majorVersion == 14) {
        return true; // Sonoma 14.0
    } else if (os_version.majorVersion == 15) {
        macOSSequoia = true;
        return true; // Sequoia 15.0
    } else if (os_version.majorVersion == 26) {

        NSLog(@"[yabai-sa] Detected Tahoe Preview... flagging 'macOSSequoia=true.'");
        macOSSequoia = true;
        return true; // Tahoe preview
    }

    NSLog(@"[yabai-sa] spaces functionality is only supported on macOS Big Sur 11.0.0+, Monterey 12.0.0+, Ventura 13.0.0+, Sonoma 14.0.0+, and Sequoia 15.0");
#elif __arm64__
    if (os_version.majorVersion == 12) {
        return true; // Monterey 12.0
    } else if (os_version.majorVersion == 13) {
        return true; // Ventura 13.0
    } else if (os_version.majorVersion == 14) {
        return true; // Sonoma 14.0
    } else if (os_version.majorVersion == 15) {
        macOSSequoia = true;
        return true; // Sequoia 15.0
    } else if (os_version.majorVersion == 26) {

        NSLog(@"[yabai-sa] Detected Tahoe Preview... flagging 'macOSSequoia=true.'");
        macOSSequoia = true;
        return true; // Tahoe preview
    } else if (os_version.majorVersion == 27) {
        macOSSequoia = true;
        macOSGoldenGate = true;
        return true; // Golden Gate 27.0
    }

    NSLog(@"[yabai-sa] spaces functionality is only supported on macOS Monterey 12.0.0+, and Ventura 13.0.0+, Sonoma 14.0.0+, Sequoia 15.0, Tahoe 26.0 and Golden Gate 27.0");
#endif

    return false;
}

static void init_instances()
{
    NSOperatingSystemVersion os_version = [[NSProcessInfo processInfo] operatingSystemVersion];
    if (!verify_os_version(os_version)) return;

    uint64_t slide = image_slide();
    uint64_t baseaddr = static_base_address() + slide;

    //
    // NOTE: Every lookup matches code. Past the end of Dock's code a search would
    // read stubs, strings and data, where a match is no instruction, so it stops
    // there.
    //

    const struct section_64 *text = getsectbyname("__TEXT", "__text");
    if (!text) {
        NSLog(@"[yabai-sa] could not locate the code section of Dock.app!");
        return;
    }

    uint64_t text_end = text->addr + slide + text->size;

    uint64_t dock_spaces_addr = hex_find_seq(baseaddr + get_dock_spaces_offset(os_version), text_end, get_dock_spaces_pattern(os_version));
    if (dock_spaces_addr == 0) {
        dock_spaces = nil;
        NSLog(@"[yabai-sa] could not locate pointer to dock.spaces! spaces functionality will not work!");
    } else {
#ifdef __x86_64__
        uint32_t dock_spaces_offset = *(int32_t *)dock_spaces_addr;
        NSLog(@"[yabai-sa] (0x%llx) dock.spaces found at address 0x%llX (0x%llx)", baseaddr, dock_spaces_addr, dock_spaces_addr - baseaddr);
        dock_spaces = [(*(id *)(dock_spaces_addr + dock_spaces_offset + 0x4)) retain];
#elif __arm64__
        uint64_t dock_spaces_offset = decode_adrp_add(dock_spaces_addr, dock_spaces_addr - baseaddr);
        NSLog(@"[yabai-sa] (0x%llx) dock.spaces found at address 0x%llX (0x%llx)", baseaddr, dock_spaces_offset, dock_spaces_offset - baseaddr);
        dock_spaces = [(*(id *)(baseaddr + dock_spaces_offset)) retain];
#endif
    }

    uint64_t dppm_addr = hex_find_seq(baseaddr + get_dppm_offset(os_version), text_end, get_dppm_pattern(os_version));
    if (dppm_addr == 0) {
        dp_desktop_picture_manager = nil;
        if (!macOSGoldenGate) NSLog(@"[yabai-sa] could not locate pointer to dppm! moving spaces will not work!");
    } else {
#ifdef __x86_64__
        uint32_t dppm_offset = *(int32_t *)dppm_addr;
        NSLog(@"[yabai-sa] (0x%llx) dppm found at address 0x%llX (0x%llx)", baseaddr, dppm_addr, dppm_addr - baseaddr);
        dp_desktop_picture_manager = [(*(id *)(dppm_addr + dppm_offset + 0x4)) retain];
#elif __arm64__
        uint64_t dppm_offset = decode_adrp_add(dppm_addr, dppm_addr - baseaddr);
        NSLog(@"[yabai-sa] (0x%llx) dppm found at address 0x%llX (0x%llx)", baseaddr, dppm_offset, dppm_offset - baseaddr);
        dp_desktop_picture_manager = [(*(id *)(baseaddr + dppm_offset)) retain];
#endif

        //
        // @hack
        //
        // NOTE(asmvik): For whatever reason, in Sonoma, DPDesktopPictureManager is initialized and swapped
        // to an alternate storage location instead of where it used to be stored in previous macOS versions..
        //
        // This alternate storage location resides 8-bytes before the usual location, so we simply do
        // the subtract to arrive at the correct location in cases where the usual location is null.
        //

#ifdef __x86_64__
        if (dp_desktop_picture_manager == nil) {
            dp_desktop_picture_manager = [(*(id *)(dppm_addr + dppm_offset + 0x4 - 0x8)) retain];
        }
#elif __arm64__
        if (dp_desktop_picture_manager == nil) {
            dp_desktop_picture_manager = [(*(id *)(baseaddr + dppm_offset - 0x8)) retain];
        }
#endif
    }

    uint64_t add_space_addr = hex_find_seq(baseaddr + get_add_space_offset(os_version), text_end, get_add_space_pattern(os_version));
    if (add_space_addr == 0x0) {
        NSLog(@"[yabai-sa] failed to get pointer to addSpace function..");
        add_space_fp = 0;
    } else {
        NSLog(@"[yabai-sa] (0x%llx) addSpace found at address 0x%llX (0x%llx)", baseaddr, add_space_addr, add_space_addr - baseaddr);
#ifdef __x86_64__
        add_space_fp = add_space_addr;
#elif __arm64__
        add_space_fp = (uint64_t) ptrauth_sign_unauthenticated((void *) add_space_addr, ptrauth_key_asia, 0);
#endif
    }

    uint64_t remove_space_addr = hex_find_seq(baseaddr + get_remove_space_offset(os_version), text_end, get_remove_space_pattern(os_version));
    if (remove_space_addr == 0x0) {
        NSLog(@"[yabai-sa] failed to get pointer to removeSpace function..");
        remove_space_fp = 0;
    } else {
        NSLog(@"[yabai-sa] (0x%llx) removeSpace found at address 0x%llX (0x%llx)", baseaddr, remove_space_addr, remove_space_addr - baseaddr);
#ifdef __x86_64__
        remove_space_fp = remove_space_addr;
#elif __arm64__
        remove_space_fp = (uint64_t) ptrauth_sign_unauthenticated((void *) remove_space_addr, ptrauth_key_asia, 0);
#endif
    }

    uint64_t move_space_addr = hex_find_seq(baseaddr + get_move_space_offset(os_version), text_end, get_move_space_pattern(os_version));
    if (move_space_addr == 0x0) {
        NSLog(@"[yabai-sa] failed to get pointer to moveSpace function..");
        move_space_fp = 0;
    } else {
        NSLog(@"[yabai-sa] (0x%llx) moveSpace found at address 0x%llX (0x%llx)", baseaddr, move_space_addr, move_space_addr - baseaddr);
#ifdef __x86_64__
        move_space_fp = move_space_addr;
#elif __arm64__
        move_space_fp = (uint64_t) ptrauth_sign_unauthenticated((void *) move_space_addr, ptrauth_key_asia, 0);
#endif
    }

    if (macOSGoldenGate && move_space_fp) {
        swift_string_create = (swift_string_create_call) dlsym(RTLD_DEFAULT, "$sSS7cStringSSSPys4Int8VG_tcfC");
        swift_bridge_object_release = (swift_bridge_object_release_call) dlsym(RTLD_DEFAULT, "swift_bridgeObjectRelease");
        if (!swift_string_create || !swift_bridge_object_release) {
            NSLog(@"[yabai-sa] failed to resolve the Swift runtime; moving spaces will not work!");
            move_space_fp = 0;
        }
    }

    uint64_t set_front_window_addr = hex_find_seq(baseaddr + get_set_front_window_offset(os_version), text_end, get_set_front_window_pattern(os_version));
    if (set_front_window_addr == 0x0) {
        NSLog(@"[yabai-sa] failed to get pointer to setFrontWindow function..");
        set_front_window_fp = 0;
    } else {
        NSLog(@"[yabai-sa] (0x%llx) setFrontWindow found at address 0x%llX (0x%llx)", baseaddr, set_front_window_addr, set_front_window_addr - baseaddr);
#ifdef __x86_64__
        set_front_window_fp = set_front_window_addr;
#elif __arm64__
        set_front_window_fp = (uint64_t) ptrauth_sign_unauthenticated((void *) set_front_window_addr, ptrauth_key_asia, 0);
#endif
    }

    animation_time_addr = hex_find_seq(baseaddr + get_fix_animation_offset(os_version), text_end, get_fix_animation_pattern(os_version));
    if (animation_time_addr == 0x0) {
        NSLog(@"[yabai-sa] failed to get pointer to animation-time..");
    } else {
        NSLog(@"[yabai-sa] (0x%llx) animation_time_addr found at address 0x%llX (0x%llx)", baseaddr, animation_time_addr, animation_time_addr - baseaddr);
        if (vm_protect(mach_task_self(), page_align(animation_time_addr), vm_page_size, 0, VM_PROT_READ | VM_PROT_WRITE | VM_PROT_COPY) == KERN_SUCCESS) {
#ifdef __x86_64__
            *(uint64_t *) animation_time_addr = 0x660fefc0660fefc0;
#elif __arm64__
            *(uint32_t *) animation_time_addr = 0x2f00e400;
#endif
            vm_protect(mach_task_self(), page_align(animation_time_addr), vm_page_size, 0, VM_PROT_READ | VM_PROT_EXECUTE);
        } else {
            NSLog(@"[yabai-sa] animation_time_addr vm_protect failed; unable to patch instruction!");
        }
    }
}

static inline id get_ivar_value(id instance, const char *name)
{
    id result = nil;
    object_getInstanceVariable(instance, name, (void **) &result);
    return result;
}

static inline void set_ivar_value(id instance, const char *name, id value)
{
    object_setInstanceVariable(instance, name, value);
}

static inline uint64_t get_space_id(id space)
{
    return ((uint64_t (*)(id, SEL)) objc_msgSend)(space, @selector(spid));
}

static inline id space_for_display_with_id(CFStringRef display_uuid, uint64_t space_id)
{
    NSArray *spaces_for_display = ((NSArray *(*)(id, SEL, CFStringRef)) objc_msgSend)(dock_spaces, @selector(spacesForDisplay:), display_uuid);
    for (id space in spaces_for_display) {
        if (space_id == get_space_id(space)) {
            return space;
        }
    }
    return nil;
}

static inline id display_space_for_display_uuid(CFStringRef display_uuid)
{
    id result = nil;

    NSArray *display_spaces = get_ivar_value(dock_spaces, "_displaySpaces");
    if (display_spaces != nil) {
        for (id display_space in display_spaces) {
            id display_source_space = get_ivar_value(display_space, "_currentSpace");
            uint64_t sid = get_space_id(display_source_space);
            CFStringRef uuid = SLSCopyManagedDisplayForSpace(SLSMainConnectionID(), sid);
            if (!uuid) continue;

            bool match = CFEqual(uuid, display_uuid);
            CFRelease(uuid);
            if (match) {
                result = display_space;
                break;
            }
        }
    }

    return result;
}

static inline id display_space_for_space_with_id(uint64_t space_id)
{
    NSArray *display_spaces = get_ivar_value(dock_spaces, "_displaySpaces");
    if (display_spaces != nil) {
        for (id display_space in display_spaces) {
            id display_source_space = get_ivar_value(display_space, "_currentSpace");
            if (get_space_id(display_source_space) == space_id) {
                return display_space;
            }
        }
    }
    return nil;
}

//
// NOTE: Since macOS 27, Mission Control runs in WindowManager.app. It moves a space in
// WindowServer, then reports the move to the Dock, whose handler updates the Dock's spaces
// and tells WallpaperAgent which space became first on each display. Moving a space does
// the same: SLSMoveManagedSpaceToDisplayIndex, then that handler. When the handler rejects
// the move, the Dock rebuilds its spaces from WindowServer, as it does for such a report.
// The whole move runs on the main queue, where the Dock applies those reports.
//

typedef uint64_t (*space_moved_to_display_call)(uint64_t space_id, uint64_t display_uuid_bits, void *display_uuid_object, uint64_t after_space_id, uint8_t after_space_is_nil, void *dock_spaces __attribute__((swift_context))) __attribute__((swiftcall));

static bool space_move_index(CFStringRef source_display_uuid, CFStringRef dest_display_uuid, uint64_t space_id, uint64_t after_space_id, uint32_t *index)
{
    bool found = false;
    bool source_keeps_user_space = CFEqual(source_display_uuid, dest_display_uuid);

    CFArrayRef display_spaces_ref = SLSCopyManagedDisplaySpaces(SLSMainConnectionID());
    if (!display_spaces_ref) return false;

    for (CFIndex i = 0; i < CFArrayGetCount(display_spaces_ref); ++i) {
        CFDictionaryRef display_ref = CFArrayGetValueAtIndex(display_spaces_ref, i);
        CFStringRef identifier = CFDictionaryGetValue(display_ref, CFSTR("Display Identifier"));
        if (!identifier) continue;

        bool is_source = CFEqual(identifier, source_display_uuid);
        bool is_dest = CFEqual(identifier, dest_display_uuid);
        if (!is_source && !is_dest) continue;

        CFArrayRef spaces_ref = CFDictionaryGetValue(display_ref, CFSTR("Spaces"));
        if (!spaces_ref) continue;

        //
        // NOTE: The index is the position space_id takes after the move, among the other
        // spaces of the display, as the Dock computes it for the moves it makes itself.
        // Like Mission Control, a move must leave a user space on the source display.
        //

        uint32_t position = 0;
        for (CFIndex j = 0; j < CFArrayGetCount(spaces_ref); ++j) {
            CFDictionaryRef space_ref = CFArrayGetValueAtIndex(spaces_ref, j);
            CFNumberRef sid_ref = CFDictionaryGetValue(space_ref, CFSTR("id64"));
            CFNumberRef type_ref = CFDictionaryGetValue(space_ref, CFSTR("type"));

            uint64_t sid = 0;
            if (!sid_ref || !CFNumberGetValue(sid_ref, kCFNumberSInt64Type, &sid)) continue;
            if (sid == space_id) continue;

            int type = -1;
            if (is_source && type_ref && CFNumberGetValue(type_ref, kCFNumberIntType, &type) && type == 0) {
                source_keeps_user_space = true;
            }

            if (!is_dest) continue;

            ++position;

            if (sid == after_space_id) {
                *index = position;
                found = true;
            }
        }
    }

    CFRelease(display_spaces_ref);
    return found && source_keeps_user_space;
}

static void space_move_to_display_index(uint64_t source_space_id, uint64_t dest_space_id, CFStringRef dest_display_uuid, uint32_t index)
{
    char uuid[64];
    if (!CFStringGetCString(dest_display_uuid, uuid, sizeof(uuid), kCFStringEncodingUTF8)) return;

    SLSMoveManagedSpaceToDisplayIndex(SLSMainConnectionID(), source_space_id, dest_display_uuid, index);

    struct swift_string display_uuid = swift_string_create(uuid);
    uint64_t applied = ((space_moved_to_display_call) move_space_fp)(source_space_id, display_uuid.bits, display_uuid.object, dest_space_id, 0, dock_spaces);
    swift_bridge_object_release(display_uuid.object);

    if (!(applied & 1) && [dock_spaces respondsToSelector:@selector(refreshSpacesIfNeeded)]) {
        ((void (*)(id, SEL)) objc_msgSend)(dock_spaces, @selector(refreshSpacesIfNeeded));
    }
}

static bool space_move(uint64_t source_space_id, uint64_t dest_space_id, uint64_t source_prev_space_id, bool focus_dest_space)
{
    CFStringRef source_display_uuid = SLSCopyManagedDisplayForSpace(SLSMainConnectionID(), source_space_id);
    if (!source_display_uuid) return false;

    CFStringRef dest_display_uuid = SLSCopyManagedDisplayForSpace(SLSMainConnectionID(), dest_space_id);
    if (!dest_display_uuid) {
        CFRelease(source_display_uuid);
        return false;
    }

    bool result = false;
    uint32_t dest_index = 0;
    if (macOSGoldenGate && !space_move_index(source_display_uuid, dest_display_uuid, source_space_id, dest_space_id, &dest_index)) {
        goto out;
    }

    id source_space = space_for_display_with_id(source_display_uuid, source_space_id);
    id source_display_space = display_space_for_display_uuid(source_display_uuid);
    id dest_display_space = display_space_for_display_uuid(dest_display_uuid);

    //
    // NOTE: The Dock expects every display to have a current space; never store nil,
    // for instance when source_prev_space_id is not a space of the source display.
    //

    if (source_prev_space_id) {
        id new_source_space = space_for_display_with_id(source_display_uuid, source_prev_space_id);
        if (!new_source_space) goto out;

        NSArray *ns_source_space = @[ @(source_space_id) ];
        NSArray *ns_dest_space = @[ @(source_prev_space_id) ];
        SLSShowSpaces(SLSMainConnectionID(), (__bridge CFArrayRef) ns_dest_space);
        SLSHideSpaces(SLSMainConnectionID(), (__bridge CFArrayRef) ns_source_space);
        SLSManagedDisplaySetCurrentSpace(SLSMainConnectionID(), source_display_uuid, source_prev_space_id);
        set_ivar_value(source_display_space, "_currentSpace", [new_source_space retain]);
    }

    if (macOSGoldenGate) {
        space_move_to_display_index(source_space_id, dest_space_id, dest_display_uuid, dest_index);
    } else {
        id dest_space = space_for_display_with_id(dest_display_uuid, dest_space_id);
        unsigned dest_display_id = ((unsigned (*)(id, SEL, id)) objc_msgSend)(dock_spaces, @selector(displayIDForSpace:), dest_space);

        asm__call_move_space(source_space, dest_space, dest_display_uuid, dock_spaces, move_space_fp);

        dispatch_sync(dispatch_get_main_queue(), ^{
            ((void (*)(id, SEL, id, unsigned, CFStringRef)) objc_msgSend)(dp_desktop_picture_manager, @selector(moveSpace:toDisplay:displayUUID:), source_space, dest_display_id, dest_display_uuid);
        });
    }

    if (focus_dest_space && source_space) {
        uint64_t new_source_space_id = SLSManagedDisplayGetCurrentSpace(SLSMainConnectionID(), source_display_uuid);
        id new_source_space = space_for_display_with_id(source_display_uuid, new_source_space_id);
        if (new_source_space) set_ivar_value(source_display_space, "_currentSpace", [new_source_space retain]);

        NSArray *ns_dest_monitor_space = @[ @(dest_space_id) ];
        SLSHideSpaces(SLSMainConnectionID(), (__bridge CFArrayRef) ns_dest_monitor_space);
        SLSManagedDisplaySetCurrentSpace(SLSMainConnectionID(), dest_display_uuid, source_space_id);
        set_ivar_value(dest_display_space, "_currentSpace", [source_space retain]);
    }

    result = true;

out:
    CFRelease(source_display_uuid);
    CFRelease(dest_display_uuid);
    return result;
}

static bool do_space_move(char *message)
{
    if (dock_spaces == nil || move_space_fp == 0) return false;
    if (!macOSGoldenGate && dp_desktop_picture_manager == nil) return false;

    uint64_t source_space_id, dest_space_id, source_prev_space_id;
    unpack(source_space_id);
    unpack(dest_space_id);
    unpack(source_prev_space_id);

    // NOTE: Booleans are unpacked as bytes; any other value than 0 or 1 is not a valid bool.
    uint8_t focus_dest_space;
    unpack(focus_dest_space);

    if (macOSGoldenGate) {
        __block bool moved = false;
        dispatch_sync(dispatch_get_main_queue(), ^{
            moved = space_move(source_space_id, dest_space_id, source_prev_space_id, focus_dest_space);
        });
        return moved;
    }

    return space_move(source_space_id, dest_space_id, source_prev_space_id, focus_dest_space);
}

typedef void (*remove_space_call)(id space, id display_space, id dock_spaces, uint64_t space_id1, uint64_t space_id2);
static bool do_space_destroy(char *message)
{
    if (dock_spaces == nil || remove_space_fp == 0) return false;

    uint64_t space_id;
    unpack(space_id);

    CFStringRef display_uuid = SLSCopyManagedDisplayForSpace(SLSMainConnectionID(), space_id);
    if (!display_uuid) return false;

    uint64_t active_space_id = SLSManagedDisplayGetCurrentSpace(SLSMainConnectionID(), display_uuid);

    id space = space_for_display_with_id(display_uuid, space_id);
    id display_space = display_space_for_display_uuid(display_uuid);

    if (space == nil || display_space == nil) {
        CFRelease(display_uuid);
        return false;
    }

    dispatch_sync(dispatch_get_main_queue(), ^{
        ((remove_space_call) remove_space_fp)(space, display_space, dock_spaces, space_id, space_id);
    });

    if (active_space_id == space_id) {
        uint64_t dest_space_id = SLSManagedDisplayGetCurrentSpace(SLSMainConnectionID(), display_uuid);
        id dest_space = space_for_display_with_id(display_uuid, dest_space_id);

        // As in space_move: never store nil. Dock keeps the Space it had.
        if (dest_space) set_ivar_value(display_space, "_currentSpace", [dest_space retain]);
    }

    CFRelease(display_uuid);

    return true;
}

static bool do_space_create(char *message)
{
    if (dock_spaces == nil || add_space_fp == 0) return false;

    uint64_t space_id;
    unpack(space_id);

    CFStringRef __block display_uuid = SLSCopyManagedDisplayForSpace(SLSMainConnectionID(), space_id);
    if (!display_uuid) return false;

    __block bool created = false;
    dispatch_sync(dispatch_get_main_queue(), ^{
        id display_space = display_space_for_display_uuid(display_uuid);
        if (display_space != nil) {
            id new_space = macOSSequoia
                         ? [[objc_getClass("ManagedSpace") alloc] init]
                         : [[objc_getClass("Dock.ManagedSpace") alloc] init];
            asm__call_add_space(new_space, display_space, add_space_fp);
            [new_space release];
            created = true;
        }
        CFRelease(display_uuid);
    });
    return created;
}

static inline id current_space_for_display(CFStringRef display_uuid, uint64_t space_id)
{
    SEL selector = macOSSequoia ? @selector(currentSpaceForDisplayUUID:) : @selector(currentSpaceforDisplayUUID:);
    if ([dock_spaces respondsToSelector:selector]) {
        return ((id (*)(id, SEL, CFStringRef)) objc_msgSend)(dock_spaces, selector, display_uuid);
    }

    //
    // NOTE: macOS 27.2 replaced currentSpaceForDisplayUUID: with currentSpaceForDisplay:,
    // which takes a CGDirectDisplayID instead of the display uuid.
    //

    if ([dock_spaces respondsToSelector:@selector(displayForSPID:)] &&
        [dock_spaces respondsToSelector:@selector(currentSpaceForDisplay:)]) {
        uint32_t display_id = ((uint32_t (*)(id, SEL, uint64_t)) objc_msgSend)(dock_spaces, @selector(displayForSPID:), space_id);
        return ((id (*)(id, SEL, uint32_t)) objc_msgSend)(dock_spaces, @selector(currentSpaceForDisplay:), display_id);
    }

    return nil;
}

static bool do_space_focus(char *message)
{
    if (dock_spaces == nil) return false;

    uint64_t dest_space_id;
    unpack(dest_space_id);

    bool focused = false;
    if (dest_space_id) {
        CFStringRef dest_display = SLSCopyManagedDisplayForSpace(SLSMainConnectionID(), dest_space_id);
        if (!dest_display) return false;

        id source_space = current_space_for_display(dest_display, dest_space_id);
        uint64_t source_space_id = get_space_id(source_space);

        if (source_space_id == dest_space_id) {
            focused = true;
        } else {
            id dest_space = space_for_display_with_id(dest_display, dest_space_id);
            if (dest_space != nil) {
                id display_space = display_space_for_space_with_id(source_space_id);
                if (display_space != nil) {
                    NSArray *ns_source_space = @[ @(source_space_id) ];
                    NSArray *ns_dest_space = @[ @(dest_space_id) ];
                    SLSShowSpaces(SLSMainConnectionID(), (__bridge CFArrayRef) ns_dest_space);
                    SLSHideSpaces(SLSMainConnectionID(), (__bridge CFArrayRef) ns_source_space);
                    SLSManagedDisplaySetCurrentSpace(SLSMainConnectionID(), dest_display, dest_space_id);
                    set_ivar_value(display_space, "_currentSpace", [dest_space retain]);
                    focused = true;
                }
            }
        }

        CFRelease(dest_display);
    }
    return focused;
}

static bool do_window_scale(char *message)
{
    uint32_t wid;
    unpack(wid);
    if (!wid) return false;

    CGRect frame = {};
    if (SLSGetWindowBounds(SLSMainConnectionID(), wid, &frame) != 0) return false;
    if (!isfinite(frame.origin.x) || !isfinite(frame.origin.y) ||
        !isfinite(frame.size.width) || !isfinite(frame.size.height) ||
        !(frame.size.width > 0.0 && frame.size.height > 0.0)) return false;
    CGAffineTransform original_transform = CGAffineTransformMakeTranslation(-frame.origin.x, -frame.origin.y);

    // Without the current transform we cannot tell whether to scale or restore.
    CGAffineTransform current_transform;
    if (SLSGetWindowTransform(SLSMainConnectionID(), wid, &current_transform) != 0) return false;

    if (CGAffineTransformEqualToTransform(current_transform, original_transform)) {
        float dx, dy, dw, dh;
        unpack(dx);
        unpack(dy);
        unpack(dw);
        unpack(dh);

        //
        // NOTE: The window is scaled to a quarter of the display width; reject
        // values that cannot describe a display and windows without an area.
        //

        if (!isfinite(dx) || !isfinite(dy) || !isfinite(dh) ||
            !(dw >= 4.0f && dw <= 65536.0f)) return false;

        int target_width = dw / 4;
        double height = (double) target_width * frame.size.height / frame.size.width;
        // Check the floating result before converting it to an integer.
        if (!isfinite(height) || height < 1.0 || height > INT_MAX) return false;
        int target_height = (int) height;

        CGFloat x_scale = frame.size.width / target_width;
        CGFloat y_scale = frame.size.height / target_height;
        if (!isfinite(x_scale) || !isfinite(y_scale) ||
            !(x_scale > 0.0 && y_scale > 0.0)) return false;

        CGFloat transformed_x = -(dx + dw) + (frame.size.width / x_scale);
        CGFloat transformed_y = -dy;

        CGAffineTransform scale = CGAffineTransformMakeScale(x_scale, y_scale);
        CGAffineTransform transform = CGAffineTransformTranslate(scale, transformed_x, transformed_y);
        if (!isfinite(transform.a) || !isfinite(transform.b) ||
            !isfinite(transform.c) || !isfinite(transform.d) ||
            !isfinite(transform.tx) || !isfinite(transform.ty)) return false;
        SLSSetWindowTransform(SLSMainConnectionID(), wid, transform);
    } else {
        SLSSetWindowTransform(SLSMainConnectionID(), wid, original_transform);
    }

    return true;
}

static bool do_window_move(char *message)
{
    uint32_t wid;
    unpack(wid);
    if (!wid) return false;

    int x, y;
    unpack(x);
    unpack(y);

    CGPoint point = CGPointMake(x, y);
    SLSMoveWindowWithGroup(SLSMainConnectionID(), wid, &point);

    NSArray *window_list = @[ @(wid) ];
    SLSReassociateWindowsSpacesByGeometry(SLSMainConnectionID(), (__bridge CFArrayRef) window_list);

    return true;
}

#include "window_fade.c"
#include "window_fade_display.m"
#include "window_fade_navigation.c"
#include "window_opacity_handlers.c"

static bool do_window_opacity(char *message)
{
    uint32_t wid;
    unpack(wid);

    float alpha;
    unpack(alpha);

    window_fade_set(wid, alpha, 0.0f);

    return true;
}

static bool do_window_opacity_fade(char *message)
{
    uint32_t wid;
    unpack(wid);

    float alpha, duration;
    unpack(alpha);
    unpack(duration);

    window_fade_set(wid, alpha, duration);

    return true;
}

static bool do_window_layer(char *message)
{
    uint32_t wid;
    unpack(wid);
    if (!wid) return false;

    int layer;
    unpack(layer);

    SLSSetWindowSubLevel(SLSMainConnectionID(), wid, CGWindowLevelForKey(layer));

    return true;
}

static bool do_window_sticky(char *message)
{
    uint32_t wid;
    unpack(wid);
    if (!wid) return false;

    uint8_t value;
    unpack(value);

    uint64_t tags = (1 << 11);
    if (value == 1) {
        SLSSetWindowTags(SLSMainConnectionID(), wid, &tags, 64);
    } else {
        SLSClearWindowTags(SLSMainConnectionID(), wid, &tags, 64);
    }

    return true;
}

typedef void (*focus_window_call)(ProcessSerialNumber psn, uint32_t wid);
static bool do_window_focus(char *message)
{
    if (set_front_window_fp == 0) return false;

    int window_connection;
    ProcessSerialNumber window_psn;

    uint32_t wid;
    unpack(wid);

    SLSGetWindowOwner(SLSMainConnectionID(), wid, &window_connection);
    SLSGetConnectionPSN(SLSMainConnectionID(), &window_psn);

    ((focus_window_call) set_front_window_fp)(window_psn, wid);

    return true;
}

static bool do_window_shadow(char *message)
{
    uint32_t wid;
    unpack(wid);
    if (!wid) return false;

    uint8_t value;
    unpack(value);

    uint64_t tags = (1 << 3);
    if (value == 1) {
        SLSClearWindowTags(SLSMainConnectionID(), wid, &tags, 64);
    } else {
        SLSSetWindowTags(SLSMainConnectionID(), wid, &tags, 64);
    }

    return true;
}

// A zero window ID is a one-word sentinel; every other entry needs a proxy ID.
// Validate the entire request before making any WindowServer transaction.
static bool proxy_swap_request_complete(const char *cursor, int count)
{
    for (int i = 0; i < count; ++i) {
        if (cursor > message_end || (size_t) (message_end - cursor) < sizeof(uint32_t)) return false;
        uint32_t wid;
        memcpy(&wid, cursor, sizeof(wid));
        cursor += sizeof(wid);
        if (wid) {
            if (cursor > message_end || (size_t) (message_end - cursor) < sizeof(uint32_t)) return false;
            cursor += sizeof(uint32_t);
        }
    }

    return true;
}

static bool do_window_swap_proxy_in(char *message)
{
    int count = 0;
    unpack(count);
    if (count <= 0 || count > unpack_capacity(sizeof(uint32_t)) ||
        !proxy_swap_request_complete(message, count)) return false;

    CFTypeRef transaction = SLSTransactionCreate(SLSMainConnectionID());
    for (int i = 0; i < count; ++i) {
        uint32_t wid;
        if (!try_unpack(wid)) break;
        if (!wid) continue;

        uint32_t proxy_wid;
        if (!try_unpack(proxy_wid)) break;

        SLSTransactionOrderWindowGroup(transaction, proxy_wid, 1, wid);
        SLSTransactionSetWindowSystemAlpha(transaction, wid, 0);
    }
    SLSTransactionCommit(transaction, 0);
    CFRelease(transaction);

    return true;
}

static bool do_window_swap_proxy_out(char *message)
{
    int count = 0;
    unpack(count);
    if (count <= 0 || count > unpack_capacity(sizeof(uint32_t)) ||
        !proxy_swap_request_complete(message, count)) return false;

    CFTypeRef transaction = SLSTransactionCreate(SLSMainConnectionID());
    for (int i = 0; i < count; ++i) {
        uint32_t wid;
        if (!try_unpack(wid)) break;
        if (!wid) continue;

        uint32_t proxy_wid;
        if (!try_unpack(proxy_wid)) break;

        SLSTransactionSetWindowSystemAlpha(transaction, wid, 1.0f);
        SLSTransactionOrderWindowGroup(transaction, proxy_wid, 0, wid);
    }
    SLSTransactionCommit(transaction, 0);
    CFRelease(transaction);

    return true;
}

static bool do_window_order(char *message)
{
    uint32_t a_wid;
    unpack(a_wid);
    if (!a_wid) return false;

    int order;
    unpack(order);

    uint32_t b_wid;
    unpack(b_wid);

    SLSOrderWindow(SLSMainConnectionID(), a_wid, order, b_wid);

    return true;
}

static bool do_window_order_in(char *message)
{
    int count = 0;
    unpack(count);
    if (count <= 0 || count > unpack_capacity(sizeof(uint32_t))) return false;

    CFTypeRef transaction = SLSTransactionCreate(SLSMainConnectionID());
    for (int i = 0; i < count; ++i) {
        uint32_t wid;
        if (!try_unpack(wid)) break;
        if (!wid) continue;

        SLSTransactionOrderWindowGroup(transaction, wid, 1, 0);
    }
    SLSTransactionCommit(transaction, 0);
    CFRelease(transaction);

    return true;
}

static inline CFArrayRef cfarray_create_of_cfnumbers(void *values, size_t size, int count, CFNumberType type)
{
    CFNumberRef temp[count];

    for (int i = 0; i < count; ++i) {
        temp[i] = CFNumberCreate(NULL, type, (void *)((uintptr_t) values + size * i));
    }

    CFArrayRef result = CFArrayCreate(NULL, (const void **)temp, count, &kCFTypeArrayCallBacks);

    for (int i = 0; i < count; ++i) {
        CFRelease(temp[i]);
    }

    return result;
}

static bool do_window_list_move_to_space(char *message)
{
    uint64_t sid;
    unpack(sid);

    int count = 0;
    unpack(count);
    if (count <= 0 || count > unpack_capacity(sizeof(uint32_t))) return false;

    uint32_t window_list[count];
    memcpy(window_list, message, sizeof(window_list));

    CFArrayRef window_list_ref = cfarray_create_of_cfnumbers(window_list, sizeof(uint32_t), count, kCFNumberSInt32Type);
    SLSMoveWindowsToManagedSpace(SLSMainConnectionID(), window_list_ref, sid);
    CFRelease(window_list_ref);

    return true;
}

static bool do_window_move_to_space(char *message)
{
    uint64_t sid;
    unpack(sid);

    uint32_t wid;
    unpack(wid);

    CFArrayRef window_list_ref = cfarray_create_of_cfnumbers(&wid, sizeof(uint32_t), 1, kCFNumberSInt32Type);
    SLSMoveWindowsToManagedSpace(SLSMainConnectionID(), window_list_ref, sid);
    CFRelease(window_list_ref);

    return true;
}

static void do_handshake(int sockfd)
{
    uint32_t attrib = 0;

    if (dock_spaces != nil)                attrib |= OSAX_ATTRIB_DOCK_SPACES;
    if (dp_desktop_picture_manager != nil) attrib |= OSAX_ATTRIB_DPPM;
    if (add_space_fp)                      attrib |= OSAX_ATTRIB_ADD_SPACE;
    if (remove_space_fp)                   attrib |= OSAX_ATTRIB_REM_SPACE;
    if (move_space_fp)                     attrib |= OSAX_ATTRIB_MOV_SPACE;
    if (set_front_window_fp)               attrib |= OSAX_ATTRIB_SET_WINDOW;
    if (animation_time_addr)               attrib |= OSAX_ATTRIB_ANIM_TIME;

    char bytes[BUFSIZ] = {};
    int version_length = strlen(OSAX_VERSION);
    int attrib_length = sizeof(uint32_t);
    int bytes_length = version_length + 1 + attrib_length;

    memcpy(bytes, OSAX_VERSION, version_length);
    memcpy(bytes + version_length + 1, &attrib, attrib_length);
    bytes[version_length] = '\0';
    bytes[bytes_length] = '\n';

    payload_reply(sockfd, bytes, bytes_length+1);
}

// Every request is answered once its handler has run. A handler fails when it
// gave the request up; the status of a WindowServer call it made is not reported.
static void handle_message(int sockfd, char *message)
{
    enum sa_opcode op = *message++;
    bool success = false;

    switch (op) {
    case SA_OPCODE_HANDSHAKE: {
        do_handshake(sockfd);
    } return;
    case SA_OPCODE_SPACE_FOCUS: {
        success = do_space_focus(message);
    } break;
    case SA_OPCODE_SPACE_CREATE: {
        success = do_space_create(message);
    } break;
    case SA_OPCODE_SPACE_DESTROY: {
        success = do_space_destroy(message);
    } break;
    case SA_OPCODE_SPACE_MOVE: {
        success = do_space_move(message);
    } break;
    case SA_OPCODE_WINDOW_MOVE: {
        success = do_window_move(message);
    } break;
    case SA_OPCODE_WINDOW_OPACITY: {
        success = do_window_opacity(message);
    } break;
    case SA_OPCODE_WINDOW_OPACITY_FADE: {
        success = do_window_opacity_fade(message);
    } break;
    case SA_OPCODE_WINDOW_OPACITY_FOCUS: {
        success = do_window_opacity_focus(message);
    } break;
    case SA_OPCODE_WINDOW_OPACITY_BATCH: {
        success = do_window_opacity_batch(message);
    } break;
    case SA_OPCODE_WINDOW_LAYER: {
        success = do_window_layer(message);
    } break;
    case SA_OPCODE_WINDOW_STICKY: {
        success = do_window_sticky(message);
    } break;
    case SA_OPCODE_WINDOW_SHADOW: {
        success = do_window_shadow(message);
    } break;
    case SA_OPCODE_WINDOW_FOCUS: {
        success = do_window_focus(message);
    } break;
    case SA_OPCODE_WINDOW_SCALE: {
        success = do_window_scale(message);
    } break;
    case SA_OPCODE_WINDOW_SWAP_PROXY_IN: {
        success = do_window_swap_proxy_in(message);
    } break;
    case SA_OPCODE_WINDOW_SWAP_PROXY_OUT: {
        success = do_window_swap_proxy_out(message);
    } break;
    case SA_OPCODE_WINDOW_ORDER: {
        success = do_window_order(message);
    } break;
    case SA_OPCODE_WINDOW_ORDER_IN: {
        success = do_window_order_in(message);
    } break;
    case SA_OPCODE_WINDOW_LIST_TO_SPACE: {
        success = do_window_list_move_to_space(message);
    } break;
    case SA_OPCODE_WINDOW_TO_SPACE: {
        success = do_window_move_to_space(message);
    } break;
    }

    char reply = success ? SA_REPLY_DONE : SA_REPLY_REFUSED;
    payload_reply(sockfd, &reply, sizeof(reply));
}

// The complete framed request, including its header, has one deadline.
#define PAYLOAD_READ_TIMEOUT_SECONDS 1

static inline bool read_message(int sockfd, char *message)
{
    uint64_t deadline;
    int16_t bytes_to_read;
    if (!yabai_socket_deadline_after_seconds(PAYLOAD_READ_TIMEOUT_SECONDS, &deadline)) return false;
    if (!yabai_socket_read_exact_before_deadline(sockfd, &bytes_to_read, sizeof(bytes_to_read), deadline)) return false;
    if (bytes_to_read <= 0 || bytes_to_read >= SA_SOCKET_BUFF_LEN) return false;
    if (!yabai_socket_read_exact_before_deadline(sockfd, message, bytes_to_read, deadline)) return false;
    message_end = message + bytes_to_read;

    return true;
}

//
// NOTE: Every request is a new connection from the same daemon, which waits
// while we check it: the full signature check costs about half a millisecond,
// the check of code we already trust a kernel query. Only the connection
// thread uses the cache.
//

static struct yabai_socket_trusted_code daemon_trusted_code;

// False for a peer we do not serve, or one that has already gone.
static bool payload_connection_admit(int sockfd)
{
    return yabai_socket_peer_is_trusted_cached(sockfd, getuid(), daemon_requirement, &daemon_trusted_code);
}

static void *handle_connection(void *__unused unused)
{
    for (;;) {
        int sockfd = accept(daemon_sockfd, NULL, 0);
        if (sockfd == -1) continue;
        if (!payload_connection_admit(sockfd)) {
            close(sockfd);
            continue;
        }

        //
        // NOTE: Handlers create autoreleased objects (array literals, SkyLight
        // results) on this thread, so each request drains its own pool.
        //

        char message[SA_SOCKET_BUFF_LEN];
        if (read_message(sockfd, message)) {
            @autoreleasepool {
                handle_message(sockfd, message);
            }
        }

        shutdown(sockfd, SHUT_RDWR);
        close(sockfd);
    }

    return NULL;
}

static bool start_daemon(char *socket_path)
{
    struct sockaddr_un socket_address;
    socket_address.sun_family = AF_UNIX;
    snprintf(socket_address.sun_path, sizeof(socket_address.sun_path), "%s", socket_path);
    if (!yabai_socket_remove_stale(socket_path, getuid())) return false;

    if ((daemon_sockfd = socket(AF_UNIX, SOCK_STREAM, 0)) == -1) {
        return false;
    }

    if (bind(daemon_sockfd, (struct sockaddr *) &socket_address, sizeof(socket_address)) == -1) {
        goto fail;
    }

    if (chmod(socket_path, 0600) != 0) {
        goto fail;
    }

    if (listen(daemon_sockfd, SOMAXCONN) == -1) {
        goto fail;
    }

    init_instances();
    if (pthread_create(&daemon_thread, NULL, &handle_connection, NULL) != 0) {
        goto fail;
    }

    return true;

fail:
    close(daemon_sockfd);
    return false;
}

__attribute__((constructor))
void load_payload(void)
{
    NSLog(@"[yabai-sa] loaded payload..");

    if (!YABAI_ALLOW_UNSIGNED_LOCAL) {
        CFDataRef data = yabai_socket_copy_installed_requirement_data();
        daemon_requirement = yabai_socket_requirement_from_data(data);
        if (data) CFRelease(data);
        if (!daemon_requirement) {
            NSLog(@"[yabai-sa] daemon signature requirement is unavailable..");
            return;
        }
    }

    char socket_file[255];
    if (!yabai_socket_path(getuid(), YABAI_SOCKET_PAYLOAD,
                           socket_file, sizeof(socket_file), true)) {
        NSLog(@"[yabai-sa] private socket directory is unavailable..");
        return;
    }

    if (start_daemon(socket_file)) {
        NSLog(@"[yabai-sa] now listening..");
    } else {
        NSLog(@"[yabai-sa] failed to spawn thread..");
    }
}
