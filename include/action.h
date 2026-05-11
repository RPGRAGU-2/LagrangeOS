#pragma once
// ============================================================
// ACTION Language v2 — Lagrange OS Scripting (.lx)
// ============================================================
// Run    : action <file.lx>
// Help   : action --help   |   usage action
//
// Blocks:  sys { }    — system/OS control
//          state { }  — logic, variables, arithmetic
// Functions at top level only: fn name(type param) { ... }
//
// UNIQUE KEYWORDS (not shared with any shell command):
//   spr(x)    print without newline
//   sprn(x)   print with newline
//   dev       read keyboard input → str expression
//   mov expr  return value from function
//   xif       if
//   xelse     else
//   xelif     else-if
//   xwhile    while
//   xfor      for
//   xin       in
//   xbreak    break
//   xnext     continue
//   xfn       function definition
//   xsys      system block
//   xstate    logic block
//   xtrue     boolean true
//   xfalse    boolean false
//
// Types: int  str  bool
// Mandatory semicolons: every statement ends with ;
// ============================================================

#include "types.h"

// ── Limits (memory-optimized) ────────────────────────────────
#define ACT_MAX_TOKENS    1024   // max tokens per script
#define ACT_MAX_BYTECODE  2048   // max bytecode instructions
#define ACT_MAX_STACK     128    // VM stack depth
#define ACT_MAX_VARS       64    // max variables (globals or locals)
#define ACT_MAX_FUNCS      16    // max user functions
#define ACT_MAX_STR       128    // max string length
#define ACT_STRTAB_SIZE  4096    // string table total bytes
#define ACT_STRTAB_COUNT  256    // max distinct strings
#define ACT_MAX_FRAMES      8    // max call depth
#define ACT_MAX_LOCALS     32    // locals per function
#define ACT_TOK_TEXT       32    // max token text length
#define ACT_NAME_LEN       32    // max identifier/function name

// ── Token types ──────────────────────────────────────────────
enum act_tok_t : uint8_t {
    T_INT_LIT, T_STR_LIT, T_BOOL_LIT,    // literals
    T_IDENT,                               // identifiers
    // Type keywords
    T_KW_INT, T_KW_STR, T_KW_BOOL,
    // I/O keywords (unique names)
    T_KW_SPR,    // spr(x)   — print no newline
    T_KW_SPRN,   // sprn(x)  — print with newline
    T_KW_DEV,    // dev      — read keyboard input
    // Control flow keywords
    T_KW_XIF,    // xif
    T_KW_XELSE,  // xelse
    T_KW_XELIF,  // xelif
    T_KW_XWHILE, // xwhile
    T_KW_XFOR,   // xfor
    T_KW_XIN,    // xin
    T_KW_XBREAK, // xbreak
    T_KW_XNEXT,  // xnext (continue)
    // Function / return
    T_KW_XFN,    // xfn
    T_KW_MOV,    // mov  (return)
    // Block types
    T_KW_XSYS,   // xsys
    T_KW_XSTATE, // xstate
    // Boolean literals
    T_KW_XTRUE,  // xtrue
    T_KW_XFALSE, // xfalse
    // Operators
    T_PLUS, T_MINUS, T_STAR, T_SLASH, T_PERCENT,
    T_EQ, T_NEQ, T_LT, T_GT, T_LE, T_GE,
    T_AND, T_OR, T_NOT,
    T_ASSIGN, T_PLUSEQ, T_MINUSEQ, T_STAREQ, T_SLASHEQ,
    // Punctuation
    T_LBRACE, T_RBRACE, T_LPAREN, T_RPAREN,
    T_SEMICOLON, T_COMMA, T_DOT, T_DOTDOT,
    T_AT,      // @ raw shell command
    T_EOF, T_UNKNOWN,
};

// ── Bytecode opcodes (packed into uint8_t) ───────────────────
enum act_op_t : uint8_t {
    OP_NOP = 0,
    // Stack manipulation
    OP_PUSH_INT,    // operand = int value
    OP_PUSH_STR,    // operand = strtab index (uint16)
    OP_PUSH_BOOL,   // operand = 0 or 1
    OP_POP,
    OP_DUP,
    // Variables
    OP_LOAD_L,      // operand = local index
    OP_STORE_L,     // operand = local index
    OP_LOAD_G,      // operand = global index
    OP_STORE_G,     // operand = global index
    // Arithmetic
    OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_MOD, OP_NEG,
    // Comparison
    OP_EQ, OP_NEQ, OP_LT, OP_GT, OP_LE, OP_GE,
    // Logic
    OP_AND, OP_OR, OP_NOT,
    // Control
    OP_JMP,         // operand = absolute ip
    OP_JZ,          // jump if zero
    OP_JNZ,         // jump if non-zero
    // Functions
    OP_CALL,        // operand = func index
    OP_RET,         // return void
    OP_MOV,         // return with value (mov keyword)
    // I/O
    OP_SPR,         // print top of stack, no newline
    OP_SPRN,        // print top of stack + newline
    OP_DEV,         // read keyboard line → push str
    // System
    OP_XCMD,        // run shell command (str on stack)
    OP_XWRITE,      // write file(path, content) — 2 args on stack
    OP_XREAD,       // read file(path) → push str
    OP_XMKDIR,      // mkdir(path)
    OP_XRM,         // rm(path)
    OP_XEXISTS,     // exists(path) → push bool
    OP_XSLEEP,      // sleep(ms)
    OP_XEXIT,       // exit(code)
    OP_HALT,
};

// ── Compact instruction: 5 bytes ─────────────────────────────
struct act_instr {
    act_op_t op;
    int32_t  operand;
} PACKED;

// ── Value: 5 bytes (string stored in strtab) ─────────────────
// When type==VT_STR: ival = index into runtime string table
// When type==VT_INT: ival = integer value
// When type==VT_BOOL: ival = 0 or 1
enum act_vtype : uint8_t { VT_INT=0, VT_STR, VT_BOOL };

struct act_val {
    act_vtype type;
    int32_t   ival;    // int value OR strtab idx for strings
} PACKED;

// ── Variable descriptor ───────────────────────────────────────
struct act_var {
    char      name[ACT_NAME_LEN];
    act_vtype type;
    bool      used;
};

// ── Function descriptor ───────────────────────────────────────
struct act_func {
    char      name[ACT_NAME_LEN];
    int16_t   code_start;
    int8_t    nparams;
    act_vtype param_types[8];
    char      param_names[8][16];
    act_vtype ret_type;
    bool      used;
};

// ── String table ─────────────────────────────────────────────
// Shared between compiler and VM. Strings are interned.
struct act_strtab {
    char     buf[ACT_STRTAB_SIZE];
    uint16_t offsets[ACT_STRTAB_COUNT];  // uint16 saves 512 bytes vs int[]
    uint16_t used;
    uint16_t count;
    int  intern(const char* s);
    const char* get(int idx) const;
    // Runtime string concat → new entry
    int  concat(int a, int b);
    // int→str conversion
    int  from_int(int32_t v);
};

// ── Compiler ─────────────────────────────────────────────────
struct act_compiler {
    struct Token {
        act_tok_t type;
        char      text[ACT_TOK_TEXT];
        int32_t   ival;
        uint16_t  line;
    } tokens[ACT_MAX_TOKENS];
    uint16_t ntokens, tpos;

    act_instr    code[ACT_MAX_BYTECODE];
    uint16_t     ncode;

    act_var      globals[ACT_MAX_VARS];
    uint8_t      nglobals;

    act_func     funcs[ACT_MAX_FUNCS];
    uint8_t      nfuncs;

    act_strtab   strtab;

    char         errmsg[96];
    uint16_t     error_line;
    bool         had_error;
};

// ── VM ────────────────────────────────────────────────────────
// Runtime strings stored in a separate small table (separate from compile strtab)
#define ACT_RT_STRTAB_SIZE  2048
#define ACT_RT_STR_COUNT    128

struct act_vm {
    act_instr*   code;
    uint16_t     ncode;
    act_strtab*  cstrtab;    // compiler string table (read-only at runtime)

    // Runtime string table for dynamically created strings (concat etc.)
    char         rtbuf[ACT_RT_STRTAB_SIZE];
    uint16_t     rtoffsets[ACT_RT_STR_COUNT];
    uint16_t     rtused, rtcount;

    // Stack
    act_val      stack[ACT_MAX_STACK];
    uint8_t      sp;

    // Call frames
    struct Frame {
        uint16_t ret_addr;
        act_val  locals[ACT_MAX_LOCALS];
        uint8_t  nlocals;
    } frames[ACT_MAX_FRAMES];
    uint8_t      fp;

    // Globals
    act_val      globals[ACT_MAX_VARS];
    act_var*     gdefs;
    uint8_t      nglobals;

    act_func*    funcs;
    uint8_t      nfuncs;

    bool         halted;
    int8_t       exit_code;
    char         errmsg[64];
};

#ifdef __cplusplus
extern "C" {
#endif
int  action_run(const char* path, int argc, const char** argv);
void action_print_docs();
#ifdef __cplusplus
}
#endif
