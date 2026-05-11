#pragma once
#include "types.h"

// ============================================================
// LX — Lagrange Executable / Script Format
//
// File extension: .lx
// LX files are plain text scripts executed by the LX interpreter.
// They are the .sh/.bat equivalent of Lagrange OS.
//
// Syntax overview:
//   # comment
//   echo Hello World          — print text
//   set VAR value             — set variable
//   $VAR                      — variable expansion
//   if COND; then ... end     — conditional
//   while COND; do ... end    — loop
//   for VAR in a b c; do ... end — for loop
//   fn name; ... end          — define function
//   call name [args]          — call function
//   exit [code]               — exit script
//   @cmd [args]               — run a shell command
//   read VAR                  — read from keyboard into VAR
//   sleep MS                  — sleep milliseconds
//   include /path/file.lx     — include another script
//
// Built-in variables:
//   $0   script path
//   $1..$9  positional args
//   $?   last command exit code
//   $#   argument count
// ============================================================

#define LX_MAX_VARS    64
#define LX_VAR_NAME    32
#define LX_VAR_VAL     256
#define LX_MAX_LINES   512
#define LX_LINE_LEN    256
#define LX_MAX_FUNCS   32
#define LX_FUNC_NAME   32
#define LX_STACK_DEPTH 16

struct lx_var {
    char name[LX_VAR_NAME];
    char val[LX_VAR_VAL];
    bool used;
};

struct lx_func {
    char   name[LX_FUNC_NAME];
    int    start_line;   // line index in lx_state.lines
    bool   used;
};

struct lx_state {
    // Script source
    char  lines[LX_MAX_LINES][LX_LINE_LEN];
    int   nlines;
    int   ip;           // instruction pointer (current line)

    // Variables
    lx_var vars[LX_MAX_VARS];

    // Functions
    lx_func funcs[LX_MAX_FUNCS];

    // Call stack (for fn/call)
    int   call_stack[LX_STACK_DEPTH];
    int   call_depth;

    // Control flow stack (for if/while/for)
    struct {
        enum { CF_IF, CF_WHILE, CF_FOR } type;
        int    loop_start;  // line to jump back to
        bool   active;      // are we executing this block?
        bool   skip;        // skip until matching end
        // for loops
        char   for_var[LX_VAR_NAME];
        char   for_items[16][64];
        int    for_count;
        int    for_idx;
    } cf_stack[LX_STACK_DEPTH];
    int cf_depth;

    // Status
    int  last_exit;
    bool running;
    bool do_exit;
    int  exit_code;

    // Args ($0..$9, $#)
    char args[10][LX_VAR_VAL];
    int  argc;

    // Script path
    char path[256];
};

#ifdef __cplusplus
extern "C" {
#endif

// Execute a .lx script file. Returns exit code.
int lx_run(const char* path, int argc, const char** argv);

// Execute a string of LX code directly
int lx_exec_string(const char* code, int argc, const char** argv);

// Print LX language documentation to VGA
void lx_print_docs();

#ifdef __cplusplus
}
#endif
