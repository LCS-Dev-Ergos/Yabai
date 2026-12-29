#ifndef CONFIG_FILE_H
#define CONFIG_FILE_H

// Runs the configuration file. An empty config_file is replaced by the path of
// the one found in the standard locations.
void exec_config_file(char *config_file, int config_file_size);

#endif
