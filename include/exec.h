#pragma once
#include "types.h"

// ============================================================
// Lagrange Binary Execution
//
// LBin format (simple flat executable):
//   Offset 0:  Magic  "LBIN" (4 bytes)
//   Offset 4:  Version (uint32)
//   Offset 8:  Entry point offset from start of code (uint32)
//   Offset 12: Code size (uint32)
//   Offset 16: Data size (uint32)
//   Offset 20: BSS size  (uint32)
//   Offset 24: Stack size (uint32) — 0 = use default 16KB
//   Offset 28: Reserved (uint32)
//   Offset 32: Code+Data bytes follow
//
// Process loads at USER_BASE, entry called as:
//   void entry(int argc, char** argv)
//
// We also support "script" execution: if the file starts with
//   #!tinyc  — run through the TinyC interpreter
// ============================================================

#define LBIN_MAGIC    0x4E49424Cu   // "LBIN"
#define LBIN_VERSION  1
#define LBIN_HDR_SIZE 32

struct lbin_header {
    uint32_t magic;
    uint32_t version;
    uint32_t entry_offset;
    uint32_t code_size;
    uint32_t data_size;
    uint32_t bss_size;
    uint32_t stack_size;
    uint32_t reserved;
} PACKED;

// Process control block (extended task info)
struct process {
    uint32_t  pid;
    char      name[32];
    char      args[128];
    uint32_t  load_addr;    // where code was loaded
    uint32_t  load_size;    // total size loaded
    uint32_t  entry_addr;
    int       exit_code;
    bool      running;
};

#ifdef __cplusplus
extern "C" {
#endif

// Execute a file (auto-detects LBin or TinyC script)
// Returns exit code or -1 on error
int exec_file(const char* path, int argc, const char** argv);

// Execute a LBin binary
int exec_lbin(const char* path, int argc, const char** argv);

// Execute a TinyC script
int exec_script(const char* path, int argc, const char** argv);


// Current process info
process* exec_current_process();

#ifdef __cplusplus
}
#endif
