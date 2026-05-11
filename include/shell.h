#pragma once
#include "types.h"

#define SHELL_CMD_MAX   128
#define SHELL_HIST_SIZE 32
#define SHELL_ARGS_MAX  16

typedef void (*cmd_handler_t)(int argc, char** argv);

struct shell_cmd {
    const char*   name;
    const char*   desc;
    const char*   usage;
    cmd_handler_t handler;
};

#ifdef __cplusplus
extern "C" {
#endif

void shell_init();
void shell_run();
void shell_register_cmd(const char* name, const char* desc, const char* usage, cmd_handler_t fn);
void shell_execute(const char* line);

#ifdef __cplusplus
}
#endif
