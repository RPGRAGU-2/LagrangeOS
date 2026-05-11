#pragma once
#include "types.h"

// Max editor buffer: 8KB of text
#define EDITOR_MAX_SIZE   8192
#define EDITOR_MAX_LINES  256
#define EDITOR_LINE_MAX   160   // max chars per line (2x screen width)
#define EDITOR_TAB_WIDTH  4

#ifdef __cplusplus
extern "C" {
#endif

// Open editor. If path exists loads it; otherwise creates new buffer.
// Returns 0 if file saved, -1 if quit without save, 1 if error.
void editor_open(const char* path);

#ifdef __cplusplus
}
#endif
