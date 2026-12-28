#ifndef CONFIG_FILE_H
#define CONFIG_FILE_H

#include <crt_externs.h>
#include <fcntl.h>
#include <spawn.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include "files.h"
#include "log.h"
#include "notify.h"

// Finds and runs the configuration file.

static bool get_config_file(char *restrict filename, char *restrict buffer, int buffer_size)
{
    char *xdg_home = getenv("XDG_CONFIG_HOME");
    if (xdg_home && *xdg_home) {
        snprintf(buffer, buffer_size, "%s/yabai/%s", xdg_home, filename);
        if (file_exists(buffer)) return true;
    }

    char *home = getenv("HOME");
    if (!home) return false;

    snprintf(buffer, buffer_size, "%s/.config/yabai/%s", home, filename);
    if (file_exists(buffer)) return true;

    snprintf(buffer, buffer_size, "%s/.%s", home, filename);
    return file_exists(buffer);
}

static void exec_config_file(char *config_file, int config_file_size)
{
    if (config_file[0] == '\0' && !get_config_file("yabairc", config_file, config_file_size)) {
        warn("yabai: could not locate config file..\n");
        notify("configuration", "could not locate config file..");
        return;
    }

    if (!file_exists(config_file)) {
        warn("yabai: configuration file '%s' does not exist..\n", config_file);
        notify("configuration", "file '%s' does not exist..", config_file);
        return;
    }

    // The path is an argument, never shell text, so spaces and shell characters in
    // it stay part of the name. An executable file runs as sh's "$0", which honours
    // its interpreter line and falls back to sh without one; any other file is a
    // script for sh. Unlike a signal action, the configuration keeps our
    // permissions: it is the user's own file, which we run once at start.
    char *executable[] = { "/usr/bin/env", "sh", "-c", "\"$0\"", config_file, NULL };
    char *script[] = { "/usr/bin/env", "sh", config_file, NULL };
    char **exec = file_can_execute(config_file) ? executable : script;

    posix_spawnattr_t attributes;
    posix_spawn_file_actions_t actions;
    int status = posix_spawnattr_init(&attributes);
    if (!status) {
        status = posix_spawn_file_actions_init(&actions);
        if (status) posix_spawnattr_destroy(&attributes);
    }

    // We are multithreaded by now, so a fork could inherit a lock some other thread
    // held; and the file gets our standard streams but none of our sockets.
    if (!status) {
        status = posix_spawnattr_setflags(&attributes, POSIX_SPAWN_CLOEXEC_DEFAULT);
        for (int fd = STDIN_FILENO; !status && fd <= STDERR_FILENO; ++fd) {
            if (fcntl(fd, F_GETFD) != -1) status = posix_spawn_file_actions_addinherit_np(&actions, fd);
        }

        if (!status) status = posix_spawn(NULL, exec[0], &actions, &attributes, exec, *_NSGetEnviron());

        posix_spawn_file_actions_destroy(&actions);
        posix_spawnattr_destroy(&attributes);
    }

    if (status) {
        warn("yabai: failed to load config file '%s'\n", config_file);
        notify("configuration", "failed to load file '%s'", config_file);
    }
}

#endif
