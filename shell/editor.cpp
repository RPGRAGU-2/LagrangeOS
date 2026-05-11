// ============================================================
// Lagrange OS — LEdit IDE
// Features:
//   Syntax highlighting (.lx ACTION, C-style)
//   Auto-close brackets () [] {} ""
//   Tab completion of ACTION keywords
//   F5 = save + action <file>
//   Ctrl+S = save   Ctrl+Q = quit   Ctrl+X = save+quit
//   Ctrl+K = cut line   Ctrl+U = paste
//   Ctrl+F = find   PgUp/PgDn = scroll
//   Line numbers in gutter
// ============================================================
#include "../include/editor.h"
#include "../include/vga.h"
#include "../include/keyboard.h"
#include "../include/vfs.h"
#include "../include/memory.h"
#include "../include/kstring.h"
#include "../include/timer.h"
#include "../include/shell.h"
#include "../include/wm.h"

// ── Layout ────────────────────────────────────────────────────
#define ED_TOP    1
#define ED_ROWS   21      // content rows (rows 1-21)
#define ED_BOTTOM (ED_TOP + ED_ROWS - 1)
#define ED_GUTTER 4       // line number gutter width
#define ED_COLS   (VGA_WIDTH - ED_GUTTER)  // 76 usable columns
#define ED_STATUS_ROW 22  // status bar row

// ── Theme ─────────────────────────────────────────────────────
#define E_BG    vga_attr(VGA_BLUE,        VGA_LIGHT_GREY)
#define E_TITLE vga_attr(VGA_WHITE,       VGA_BLUE)
#define E_STAT  vga_attr(VGA_WHITE,       VGA_BLUE)
#define E_GUT   vga_attr(VGA_DARK_GREY,   VGA_LIGHT_GREY)
#define E_CUR   vga_attr(VGA_WHITE,       VGA_BLUE)
#define E_MOD   vga_attr(VGA_YELLOW,      VGA_BLUE)

// Syntax highlight colours
#define SH_KW   vga_attr(VGA_LIGHT_BLUE,  VGA_LIGHT_GREY)  // keywords
#define SH_STR  vga_attr(VGA_GREEN,       VGA_LIGHT_GREY)  // strings
#define SH_NUM  vga_attr(VGA_LIGHT_RED,   VGA_LIGHT_GREY)  // numbers
#define SH_CMT  vga_attr(VGA_DARK_GREY,   VGA_LIGHT_GREY)  // comments
#define SH_OP   vga_attr(VGA_CYAN,        VGA_LIGHT_GREY)  // operators
#define SH_TYPE vga_attr(VGA_MAGENTA,     VGA_LIGHT_GREY)  // types
#define SH_FN   vga_attr(VGA_BROWN,       VGA_LIGHT_GREY)  // function names
#define SH_SYS  vga_attr(VGA_RED,         VGA_LIGHT_GREY)  // sys commands
#define SH_NORM vga_attr(VGA_BLUE,        VGA_LIGHT_GREY)  // normal text

// ── Syntax token types ────────────────────────────────────────
enum tok_class : uint8_t {
    TC_NORM, TC_KW, TC_TYPE, TC_STR, TC_CMT, TC_NUM, TC_OP, TC_FN, TC_SYS
};

// ACTION v2 + C-like keywords for highlighting
static const char* KEYWORDS[] = {
    "xif","xelse","xelif","xwhile","xfor","xin","xbreak","xnext",
    "xfn","mov","xsys","xstate","xtrue","xfalse",
    "if","else","elif","while","for","in","break","continue",
    "fn","return","sys","state","true","false",
    nullptr
};
static const char* TYPES[] = {
    "int","str","bool","void","char","unsigned","static","const",nullptr
};
static const char* SYS_CMDS[] = {
    "write","read","mkdir","rm","exists","sleep","exit",
    "spr","sprn","dev","echo","ls","cd","cat",nullptr
};

static bool word_match(const char* text, int ti, const char* kw, int len) {
    int klen = strlen(kw);
    if (klen != len) return false;
    return memcmp(text + ti, kw, klen) == 0;
}

// Classify a word starting at position ti, length len
static tok_class classify(const char* line, int ti, int len) {
    for (int i = 0; KEYWORDS[i]; i++)
        if (word_match(line, ti, KEYWORDS[i], len)) return TC_KW;
    for (int i = 0; TYPES[i]; i++)
        if (word_match(line, ti, TYPES[i], len)) return TC_TYPE;
    for (int i = 0; SYS_CMDS[i]; i++)
        if (word_match(line, ti, SYS_CMDS[i], len)) return TC_SYS;
    // Check if followed by '(' — treat as function name
    int end = ti + len;
    if (end < 512) {
        // we'll check in renderer
    }
    return TC_NORM;
}

static uint8_t class_to_attr(tok_class tc, bool is_fn_call) {
    switch (tc) {
        case TC_KW:   return SH_KW;
        case TC_TYPE: return SH_TYPE;
        case TC_STR:  return SH_STR;
        case TC_CMT:  return SH_CMT;
        case TC_NUM:  return SH_NUM;
        case TC_OP:   return SH_OP;
        case TC_SYS:  return SH_SYS;
        case TC_FN:   return SH_FN;
        default:      return is_fn_call ? SH_FN : SH_NORM;
    }
}

// ── Editor state ──────────────────────────────────────────────
struct Ed {
    char     buf[EDITOR_MAX_SIZE];
    uint32_t len;

    uint32_t line_start[EDITOR_MAX_LINES];
    uint16_t line_len  [EDITOR_MAX_LINES];
    int      nlines;

    int cx, cy;          // cursor col/row in file
    int scroll_y;        // first visible line

    char clipboard[EDITOR_LINE_MAX + 1];
    bool has_clip;

    bool modified;
    bool running;

    char filepath[VFS_MAX_PATH];
    bool is_lx;          // is this an ACTION .lx file?
};

static Ed E;

// ── Buffer helpers ────────────────────────────────────────────
static void rebuild_lines() {
    E.nlines = 0;
    uint32_t i = 0;
    while (i <= E.len && E.nlines < EDITOR_MAX_LINES - 1) {
        E.line_start[E.nlines] = i;
        uint32_t j = i;
        while (j < E.len && E.buf[j] != '\n') j++;
        E.line_len[E.nlines] = (uint16_t)(j - i);
        E.nlines++;
        if (j >= E.len) break;
        i = j + 1;
    }
    if (E.nlines == 0) { E.line_start[0]=0; E.line_len[0]=0; E.nlines=1; }
}

static bool buf_insert(uint32_t pos, const char* data, uint32_t count) {
    if (E.len + count >= EDITOR_MAX_SIZE) return false;
    if (pos > E.len) pos = E.len;
    memmove(E.buf + pos + count, E.buf + pos, E.len - pos);
    memcpy(E.buf + pos, data, count);
    E.len += count;
    E.buf[E.len] = 0;
    return true;
}
static void buf_delete(uint32_t pos, uint32_t count) {
    if (pos >= E.len) return;
    if (pos + count > E.len) count = E.len - pos;
    memmove(E.buf + pos, E.buf + pos + count, E.len - pos - count);
    E.len -= count;
    E.buf[E.len] = 0;
}

// ── Syntax-highlighted line renderer ─────────────────────────
static void render_line(int screen_row, int file_line, bool is_cursor_line) {
    // Gutter
    char gut[8];
    snprintf(gut, sizeof(gut), "%3d ", file_line + 1);
    vga_puts_at(gut, E_GUT, 0, screen_row);

    if (file_line >= E.nlines) {
        vga_fill_rect(ED_GUTTER, screen_row, ED_COLS, 1, E_BG);
        return;
    }

    const char* text = E.buf + E.line_start[file_line];
    int len = (int)E.line_len[file_line];

    // Render with syntax highlighting (only for .lx files and C-like)
    uint8_t norm_bg = is_cursor_line ? E_CUR : E_BG;
    if (!E.is_lx) {
        // Plain text — just render
        char disp[ED_COLS + 1];
        int copy = len < ED_COLS ? len : ED_COLS;
        memcpy(disp, text, copy);
        for (int c = copy; c < ED_COLS; c++) disp[c] = ' ';
        disp[ED_COLS] = 0;
        vga_puts_at(disp, norm_bg, ED_GUTTER, screen_row);
        return;
    }

    // Syntax highlight pass
    int col = 0;
    bool in_str  = false;
    bool in_cmt  = false;
    char str_ch  = 0;

    int i = 0;
    while (i <= len && col < ED_COLS) {
        char ch = (i < len) ? text[i] : ' ';
        uint8_t attr = norm_bg;

        if (i >= len) {
            // Fill rest with background
            while (col < ED_COLS) {
                vga_putchar_at(' ', norm_bg, ED_GUTTER + col, screen_row);
                col++;
            }
            break;
        }

        // Block comment
        if (in_cmt) {
            if (ch == '*' && i+1 < len && text[i+1] == '/') {
                vga_putchar_at('*', SH_CMT, ED_GUTTER + col, screen_row); col++; i++;
                vga_putchar_at('/', SH_CMT, ED_GUTTER + col, screen_row); col++; i++;
                in_cmt = false; continue;
            }
            vga_putchar_at(ch, SH_CMT, ED_GUTTER + col, screen_row); col++; i++; continue;
        }

        // Line comment //
        if (!in_str && ch == '/' && i+1 < len && text[i+1] == '/') {
            while (i < len && col < ED_COLS) {
                vga_putchar_at(text[i], SH_CMT, ED_GUTTER + col, screen_row); col++; i++;
            }
            break;
        }
        // Block comment start
        if (!in_str && ch == '/' && i+1 < len && text[i+1] == '*') {
            in_cmt = true;
            vga_putchar_at(ch, SH_CMT, ED_GUTTER + col, screen_row); col++; i++; continue;
        }

        // String literal
        if (!in_str && (ch == '"' || ch == '\'')) {
            in_str = true; str_ch = ch;
            vga_putchar_at(ch, SH_STR, ED_GUTTER + col, screen_row); col++; i++; continue;
        }
        if (in_str) {
            if (ch == '\\' && i+1 < len) {
                vga_putchar_at(ch, SH_STR, ED_GUTTER + col, screen_row); col++; i++;
                vga_putchar_at(text[i], SH_STR, ED_GUTTER + col, screen_row); col++; i++;
                continue;
            }
            if (ch == str_ch) in_str = false;
            vga_putchar_at(ch, SH_STR, ED_GUTTER + col, screen_row); col++; i++; continue;
        }

        // Number
        if (ch >= '0' && ch <= '9') {
            while (i < len && text[i] >= '0' && text[i] <= '9' && col < ED_COLS) {
                vga_putchar_at(text[i], SH_NUM, ED_GUTTER + col, screen_row); col++; i++;
            }
            continue;
        }

        // @ raw shell command
        if (ch == '@') {
            while (i < len && col < ED_COLS) {
                vga_putchar_at(text[i], SH_SYS, ED_GUTTER + col, screen_row); col++; i++;
            }
            break;
        }

        // Operator
        if (ch == '+' || ch == '-' || ch == '*' || ch == '/' ||
            ch == '%' || ch == '=' || ch == '!' || ch == '<' ||
            ch == '>' || ch == '&' || ch == '|' || ch == ';') {
            vga_putchar_at(ch, SH_OP, ED_GUTTER + col, screen_row); col++; i++; continue;
        }

        // Identifier / keyword
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '_') {
            int word_start = i;
            int word_col   = col;
            while (i < len && col < ED_COLS &&
                   ((text[i]>='a'&&text[i]<='z')||(text[i]>='A'&&text[i]<='Z')||
                    (text[i]>='0'&&text[i]<='9')||text[i]=='_')) {
                i++; col++;
            }
            int wlen = i - word_start;
            // Check if followed by '(' = function call
            bool is_call = (i < len && text[i] == '(');
            tok_class tc = classify(text, word_start, wlen);
            uint8_t wa = (tc == TC_NORM && is_call) ? SH_FN : class_to_attr(tc, false);
            for (int w = 0; w < wlen; w++)
                vga_putchar_at(text[word_start + w], wa, ED_GUTTER + word_col + w, screen_row);
            continue;
        }

        // Default
        vga_putchar_at(ch, norm_bg, ED_GUTTER + col, screen_row); col++; i++;
    }
}

// ── Full screen render ────────────────────────────────────────
static void render_all() {
    for (int r = 0; r < ED_ROWS; r++) {
        int file_line = E.scroll_y + r;
        bool is_cur = (file_line == E.cy);
        render_line(ED_TOP + r, file_line, is_cur);
    }
    // Status bar (row 22)
    vga_fill_rect(0, ED_STATUS_ROW, VGA_WIDTH, 1, E_STAT);
    char stat[VGA_WIDTH + 1];
    snprintf(stat, sizeof(stat),
        "  %s%s  \xB3  Ln %d/%d  Col %d  \xB3  %s%s",
        E.filepath,
        E.modified ? " [+]" : "",
        E.cy + 1, E.nlines, E.cx + 1,
        E.is_lx ? "ACTION .lx" : "Text",
        E.is_lx ? "  \xB3  F5=Run  Ctrl+S=Save" : "  \xB3  Ctrl+S=Save");
    vga_puts_at(stat, E_STAT, 0, ED_STATUS_ROW);
    // Cursor
    int screen_cx = ED_GUTTER + E.cx;
    int screen_cy = ED_TOP + (E.cy - E.scroll_y);
    if (screen_cx < VGA_WIDTH && screen_cy >= ED_TOP && screen_cy <= ED_STATUS_ROW-1)
        vga_set_cursor(screen_cx, screen_cy);
}

// ── Scroll to keep cursor visible ────────────────────────────
static void scroll_to_cursor() {
    if (E.cy < E.scroll_y) E.scroll_y = E.cy;
    if (E.cy >= E.scroll_y + ED_ROWS) E.scroll_y = E.cy - ED_ROWS + 1;
    if (E.scroll_y < 0) E.scroll_y = 0;
}

// ── Save ─────────────────────────────────────────────────────
static bool do_save() {
    // Null-terminate
    E.buf[E.len] = 0;
    vfs_node* f = vfs_find(E.filepath);
    if (!f) f = vfs_create(E.filepath, "");
    if (!f) return false;
    // Update node content
    if (f->data) { kfree(f->data); f->data = nullptr; }
    f->size = E.len;
    if (E.len > 0) {
        f->data = (uint8_t*)kmalloc(E.len + 1);
        if (f->data) { memcpy(f->data, E.buf, E.len + 1); }
    }
    // Write-through to disk
    extern void disk_write_node_pub(vfs_node*);
    // Use the public VFS write path
    vfs_create(E.filepath, E.buf);  // re-creates/updates
    E.modified = false;
    return true;
}

// ── Run .lx file with action ─────────────────────────────────
static void do_f5_run() {
    if (!E.is_lx) {
        // Show error in status bar briefly
        vga_fill_rect(0, ED_STATUS_ROW, VGA_WIDTH, 1, vga_attr(VGA_RED, VGA_WHITE));
        vga_puts_at("  F5: Only .lx ACTION scripts can be run", vga_attr(VGA_RED, VGA_WHITE), 0, ED_STATUS_ROW);
        timer_sleep(1500);
        return;
    }
    // Save first
    do_save();
    // Clear content area and run
    vga_fill_rect(0, ED_TOP, VGA_WIDTH, ED_ROWS + 1, vga_attr(VGA_BLUE, VGA_LIGHT_GREY));
    vga_set_cursor(0, ED_TOP);
    vga_set_color(VGA_BLUE, VGA_LIGHT_GREY);

    // Show running indicator
    vga_fill_rect(0, ED_STATUS_ROW, VGA_WIDTH, 1, vga_attr(VGA_GREEN, VGA_BLUE));
    char msg[80]; snprintf(msg, sizeof(msg), "  Running: action %s ...", E.filepath);
    vga_puts_at(msg, vga_attr(VGA_WHITE, VGA_GREEN), 0, ED_STATUS_ROW);

    // Set cursor inside content area for output
    vga_set_cursor(0, ED_TOP);

    // Build and execute command
    char cmd[VFS_MAX_PATH + 16];
    snprintf(cmd, sizeof(cmd), "action %s", E.filepath);
    shell_execute(cmd);

    // Wait for keypress to return to editor
    vga_fill_rect(0, ED_STATUS_ROW, VGA_WIDTH, 1, E_STAT);
    vga_puts_at("  [Done] Press any key to return to editor", E_STAT, 0, ED_STATUS_ROW);
    keyboard_flush();
    keyboard_getchar();

    // Redraw editor
    render_all();
}

// ── Auto-close bracket/quote ─────────────────────────────────
static char auto_close(char c) {
    switch (c) {
        case '(':  return ')';
        case '[':  return ']';
        case '{':  return '}';
        case '"':  return '"';
        case '\'': return '\'';
    }
    return 0;
}

// ── Keyword completion (Tab key for .lx files) ────────────────
static const char* COMPLETIONS[] = {
    "xif","xelse","xelif","xwhile","xfor","xin","xbreak","xnext",
    "xfn","xsys","xstate","xtrue","xfalse","mov","sprn","spr","dev",
    "int","str","bool","write","read","mkdir","rm","exists","sleep","exit",
    nullptr
};

static bool try_complete() {
    if (!E.is_lx || E.cy >= E.nlines) return false;
    // Find word before cursor
    const char* line = E.buf + E.line_start[E.cy];
    int cx = E.cx;
    if (cx <= 0) return false;
    int wend = cx;
    int wstart = wend - 1;
    while (wstart > 0 && (
        (line[wstart-1]>='a'&&line[wstart-1]<='z')||
        (line[wstart-1]>='A'&&line[wstart-1]<='Z')||
        line[wstart-1]=='_' )) wstart--;
    if (wstart >= wend) return false;
    int wlen = wend - wstart;
    const char* word = line + wstart;

    // Find a unique completion
    const char* match = nullptr; int nmatches = 0;
    for (int i = 0; COMPLETIONS[i]; i++) {
        if (strncmp(COMPLETIONS[i], word, wlen) == 0) {
            match = COMPLETIONS[i]; nmatches++;
        }
    }
    if (nmatches != 1 || !match) return false;
    // Insert the rest of the completion
    const char* rest = match + wlen;
    int rlen = strlen(rest);
    if (rlen <= 0) return false;
    uint32_t pos = E.line_start[E.cy] + E.cx;
    if (buf_insert(pos, rest, rlen)) {
        rebuild_lines();
        E.cx += rlen;
        E.modified = true;
        return true;
    }
    return false;
}

// ── Find/search ──────────────────────────────────────────────
static void do_find() {
    // Show prompt in status bar
    vga_fill_rect(0, ED_STATUS_ROW, VGA_WIDTH, 1, E_STAT);
    vga_puts_at("  Find: ", E_STAT, 0, ED_STATUS_ROW);
    vga_set_cursor(8, ED_STATUS_ROW);

    char needle[64]; keyboard_readline(needle, sizeof(needle), true);
    if (!needle[0]) { render_all(); return; }

    // Search forward from cursor
    uint32_t start_pos = E.line_start[E.cy] + E.cx + 1;
    const char* found = nullptr;
    for (uint32_t p = start_pos; p + strlen(needle) <= E.len; p++) {
        if (strncmp(E.buf + p, needle, strlen(needle)) == 0) {
            // Found — jump there
            uint32_t target = p;
            // Find which line
            for (int l = 0; l < E.nlines; l++) {
                if (E.line_start[l] <= target &&
                    (l + 1 >= E.nlines || E.line_start[l+1] > target)) {
                    E.cy = l;
                    E.cx = target - E.line_start[l];
                    scroll_to_cursor();
                    render_all();
                    return;
                }
            }
        }
    }
    // Not found
    vga_fill_rect(0, ED_STATUS_ROW, VGA_WIDTH, 1, E_STAT);
    vga_puts_at("  Not found", E_STAT, 0, ED_STATUS_ROW);
    timer_sleep(600);
    render_all();
}

// ── Main editor entry point ───────────────────────────────────
void editor_open(const char* path) {
    memset(&E, 0, sizeof(E));
    strncpy(E.filepath, path, VFS_MAX_PATH - 1);
    E.running = true;

    // Detect file type
    int plen = strlen(path);
    E.is_lx = (plen >= 3 && path[plen-3] == '.' && path[plen-2] == 'l' && path[plen-1] == 'x');

    // Load content from VFS
    vfs_node* f = vfs_find(path);
    if (f && f->type == VFS_FILE && f->data && f->size > 0) {
        uint32_t sz = f->size < EDITOR_MAX_SIZE - 1 ? f->size : EDITOR_MAX_SIZE - 1;
        memcpy(E.buf, f->data, sz);
        E.len = sz;
        E.buf[E.len] = 0;
    } else {
        // New file
        E.len = 0; E.buf[0] = 0;
        // If new .lx file, insert template
        if (E.is_lx) {
            const char* tmpl =
                "// ACTION script\n"
                "xstate {\n"
                "    sprn(\"Hello from ACTION!\");\n"
                "}\n";
            uint32_t tlen = strlen(tmpl);
            if (tlen < EDITOR_MAX_SIZE - 1) {
                memcpy(E.buf, tmpl, tlen);
                E.len = tlen;
                E.buf[E.len] = 0;
                E.modified = true;
            }
        }
    }

    rebuild_lines();

    // Update window manager subtitle
    // Extract filename from path
    const char* fname = strrchr(path, '/');
    fname = fname ? fname + 1 : path;
    int wfoc = wm_focused();
    if (wfoc >= 0) {
        win_state* ws = wm_get(wfoc);
        if (ws) {
            strncpy(ws->subtitle, fname, 31);
            ws->type = WIN_EDITOR;
        }
    }

    // Draw initial screen
    vga_fill_rect(0, 0, VGA_WIDTH, VGA_HEIGHT, E_BG);
    vga_fill_rect(0, 0, VGA_WIDTH, 1, E_TITLE);
    char title[VGA_WIDTH + 1];
    snprintf(title, sizeof(title),
        "  LEdit IDE  \xB3  %s  \xB3  %s",
        fname, E.is_lx ? "ACTION .lx  \xB3  F5=Run  Tab=Complete  Ctrl+S=Save" :
                          "Text  \xB3  Ctrl+S=Save  Ctrl+Q=Quit");
    vga_puts_at(title, E_TITLE, 0, 0);
    // Hint bar row 23
    vga_fill_rect(0, 23, VGA_WIDTH, 1, vga_attr(VGA_BLUE, VGA_WHITE));
    vga_puts_at(
        "  Ctrl+S=Save  Ctrl+Q=Quit  Ctrl+X=Save+Quit  Ctrl+K=Cut  "
        "Ctrl+U=Paste  Ctrl+F=Find  F5=Run",
        vga_attr(VGA_BLUE, VGA_WHITE), 0, 23);
    // F-key bar row 24
    vga_fill_rect(0, 24, VGA_WIDTH, 1, vga_attr(VGA_BLUE, VGA_WHITE));
    vga_puts_at(
        "  F1=Help  F5=Save+Run  PgUp/PgDn=Scroll  Home/End=Line  "
        "Ctrl+Home/End=File",
        vga_attr(VGA_BLUE, VGA_WHITE), 0, 24);

    render_all();
    vga_enable_cursor(13, 14);

    // ── Main edit loop ────────────────────────────────────────
    while (E.running) {
        char c = keyboard_getchar();

        // Alt+Tab → pass to WM
        if (keyboard_is_alt() && (c == '\t' || (c >= '1' && c <= '4'))) {
            if (wm_handle_key(c)) {
                // WM switched focus — we need to redraw
                render_all();
            }
            continue;
        }

        // Ctrl combos
        if (c >= 1 && c <= 26) {
            switch (c) {
                case 19: // Ctrl+S — save
                    do_save();
                    render_all();
                    break;
                case 17: // Ctrl+Q — quit
                    if (E.modified) {
                        vga_fill_rect(0, ED_STATUS_ROW, VGA_WIDTH, 1, E_MOD);
                        vga_puts_at("  Unsaved changes! Press Q again to quit, any other key to stay.",
                            E_MOD, 0, ED_STATUS_ROW);
                        char confirm = keyboard_getchar();
                        if (confirm == 'q' || confirm == 'Q' || confirm == 17) E.running = false;
                        else render_all();
                    } else E.running = false;
                    break;
                case 24: // Ctrl+X — save+quit
                    do_save(); E.running = false; break;
                case 11: { // Ctrl+K — cut line
                    if (E.cy < E.nlines) {
                        uint32_t ls = E.line_start[E.cy];
                        uint32_t ll = E.line_len[E.cy];
                        memcpy(E.clipboard, E.buf + ls, ll);
                        E.clipboard[ll] = 0; E.has_clip = true;
                        uint32_t del = ll + (ls + ll < E.len ? 1 : 0);
                        buf_delete(ls, del);
                        rebuild_lines();
                        if (E.cy >= E.nlines) E.cy = E.nlines - 1;
                        E.cx = 0; E.modified = true; scroll_to_cursor(); render_all();
                    }
                    break;
                }
                case 21: // Ctrl+U — paste
                    if (E.has_clip) {
                        uint32_t pos = E.line_start[E.cy];
                        int clen = strlen(E.clipboard);
                        char nl = '\n';
                        buf_insert(pos, E.clipboard, clen);
                        buf_insert(pos + clen, &nl, 1);
                        rebuild_lines(); E.modified = true;
                        scroll_to_cursor(); render_all();
                    }
                    break;
                case 6: // Ctrl+F — find
                    do_find(); break;
                case 12: // Ctrl+L — redraw
                    render_all(); break;
                default: break;
            }
            continue;
        }

        // Escape sequences (arrows, F-keys, etc.)
        if (c == '\x1B') {
            char s1 = 0;
            for (int w = 0; w < 5000 && !keyboard_has_key(); w++) __asm__ volatile("pause");
            if (!keyboard_has_key()) continue;
            s1 = keyboard_getchar();
            if (s1 != '[') continue;
            char s2 = 0;
            for (int w = 0; w < 5000 && !keyboard_has_key(); w++) __asm__ volatile("pause");
            if (!keyboard_has_key()) continue;
            s2 = keyboard_getchar();

            if (s2 == 'A') { // Up
                if (E.cy > 0) { E.cy--; if (E.cx > (int)E.line_len[E.cy]) E.cx = E.line_len[E.cy]; }
            } else if (s2 == 'B') { // Down
                if (E.cy < E.nlines - 1) { E.cy++; if (E.cx > (int)E.line_len[E.cy]) E.cx = E.line_len[E.cy]; }
            } else if (s2 == 'C') { // Right
                if (E.cx < (int)E.line_len[E.cy]) E.cx++;
                else if (E.cy < E.nlines - 1) { E.cy++; E.cx = 0; }
            } else if (s2 == 'D') { // Left
                if (E.cx > 0) E.cx--;
                else if (E.cy > 0) { E.cy--; E.cx = E.line_len[E.cy]; }
            } else if (s2 == 'H') { // Home
                E.cx = 0;
            } else if (s2 == 'F') { // End
                E.cx = E.line_len[E.cy];
            } else if (s2 >= '0' && s2 <= '9') {
                // Multi-char sequence
                char s3 = 0;
                for (int w = 0; w < 5000 && !keyboard_has_key(); w++) __asm__ volatile("pause");
                if (keyboard_has_key()) s3 = keyboard_getchar();
                int code = s2 - '0';
                if (s3 >= '0' && s3 <= '9') {
                    code = code * 10 + (s3 - '0');
                    for (int w = 0; w < 5000 && !keyboard_has_key(); w++) __asm__ volatile("pause");
                    if (keyboard_has_key()) keyboard_getchar(); // consume ~
                }
                switch (code) {
                    case 5:  // PgUp
                        E.cy = (E.cy > ED_ROWS) ? E.cy - ED_ROWS : 0;
                        if (E.cx > (int)E.line_len[E.cy]) E.cx = E.line_len[E.cy];
                        break;
                    case 6:  // PgDn
                        E.cy = (E.cy + ED_ROWS < E.nlines) ? E.cy + ED_ROWS : E.nlines - 1;
                        if (E.cx > (int)E.line_len[E.cy]) E.cx = E.line_len[E.cy];
                        break;
                    case 1:  // Ctrl+Home (some terminals)
                        E.cy = 0; E.cx = 0; break;
                    case 4:  // Ctrl+End
                        E.cy = E.nlines - 1; E.cx = E.line_len[E.cy]; break;
                    case 11: // F1 — show help overlay
                    case 12: // F2
                    case 13: case 14: break;
                    case 15: // F5 — save + run
                        do_f5_run();
                        render_all();
                        break;
                    case 3:  // Delete key
                        if (E.cx < (int)E.line_len[E.cy]) {
                            buf_delete(E.line_start[E.cy] + E.cx, 1);
                            rebuild_lines(); E.modified = true;
                        } else if (E.cy < E.nlines - 1) {
                            buf_delete(E.line_start[E.cy] + E.line_len[E.cy], 1);
                            rebuild_lines(); E.modified = true;
                        }
                        break;
                    default: break;
                }
            }
            scroll_to_cursor();
            render_all();
            continue;
        }

        // Tab — auto-complete for .lx, else insert spaces
        if (c == '\t') {
            if (!try_complete()) {
                // Insert 4 spaces
                uint32_t pos = E.line_start[E.cy] + E.cx;
                const char* spaces = "    ";
                if (buf_insert(pos, spaces, 4)) {
                    rebuild_lines(); E.cx += 4; E.modified = true;
                }
            }
            scroll_to_cursor(); render_all(); continue;
        }

        // Backspace
        if (c == '\b') {
            if (E.cx > 0) {
                uint32_t pos = E.line_start[E.cy] + E.cx - 1;
                buf_delete(pos, 1);
                rebuild_lines(); E.cx--; E.modified = true;
            } else if (E.cy > 0) {
                int prev_len = E.line_len[E.cy - 1];
                buf_delete(E.line_start[E.cy] - 1, 1);
                rebuild_lines(); E.cy--; E.cx = prev_len; E.modified = true;
            }
            scroll_to_cursor(); render_all(); continue;
        }

        // Enter
        if (c == '\n' || c == '\r') {
            // Auto-indent: copy leading whitespace of current line
            const char* cur_line = E.buf + E.line_start[E.cy];
            int indent = 0;
            while (indent < (int)E.line_len[E.cy] && cur_line[indent] == ' ') indent++;
            // Extra indent after {
            bool extra = (E.cx > 0 && cur_line[E.cx - 1] == '{');
            if (extra) indent += 4;

            uint32_t pos = E.line_start[E.cy] + E.cx;
            char nl[1] = {'\n'};
            if (buf_insert(pos, nl, 1)) {
                pos++;
                char spaces[64]; memset(spaces, ' ', indent > 63 ? 63 : indent);
                if (indent > 0) buf_insert(pos, spaces, indent > 63 ? 63 : indent);
                rebuild_lines(); E.cy++;
                E.cx = indent > 63 ? 63 : indent;
                E.modified = true;
            }
            scroll_to_cursor(); render_all(); continue;
        }

        // Printable character
        if (c >= 32 && c < 127) {
            uint32_t pos = E.line_start[E.cy] + E.cx;
            char ins[2] = {c, 0};
            if (buf_insert(pos, ins, 1)) {
                rebuild_lines(); E.cx++; E.modified = true;
                // Auto-close brackets/quotes
                char close = auto_close(c);
                if (close) {
                    char cls[1] = {close};
                    buf_insert(pos + 1, cls, 1);
                    rebuild_lines();
                    // cursor stays between the pair
                }
            }
            scroll_to_cursor(); render_all(); continue;
        }
    }

    vga_enable_cursor(14, 15);
    vga_set_color(VGA_BLUE, VGA_LIGHT_GREY);
}
