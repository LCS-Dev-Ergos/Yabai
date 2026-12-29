#ifndef SA_INSTALL_H
#define SA_INSTALL_H

// What loading needs of the installation (sa_install.m). Every function runs as
// root in `yabai --load-sa`; the daemon calls none of them.

// Holds the installation lock until the descriptor is closed; -1 on failure.
int scripting_addition_lock(void);

// 0 when the installed copy is protected, current and signed like this yabai.
int scripting_addition_check(void);

// 0 when installed. Dock restarts, so the payload can only load afterwards.
int scripting_addition_install(void);
void scripting_addition_restart_dock(void);

#endif
