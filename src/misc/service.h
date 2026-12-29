#ifndef SERVICE_H
#define SERVICE_H

// Each returns the exit status of the --*-service option it implements.
int service_install(void);
int service_uninstall(void);
int service_start(void);
int service_restart(void);
int service_stop(void);

#endif
