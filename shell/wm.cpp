// ============================================================
// Lagrange OS — Window Manager Implementation
// ============================================================
#include "../include/wm.h"
#include "../include/keyboard.h"
#include "../include/kstring.h"
#include "../include/timer.h"
#include "../include/lagfs.h"

static win_state wins[WM_MAX_WINDOWS];
static int       focused  = 0;
static int       nwins    = 0;

// VGA direct access
static uint16_t* VGA = (uint16_t*)0xB8000;

static uint8_t TB_ACT  = 0;  // active tab
static uint8_t TB_INA  = 0;  // inactive tab
static uint8_t TB_BAR  = 0;  // tab bar bg
static uint8_t TB_TITL = 0;  // title bar
static uint8_t TB_FKEY = 0;  // f-key bar
static uint8_t TB_FVAL = 0;  // f-key accent

static void init_colors() {
    TB_ACT  = vga_attr(VGA_WHITE,      VGA_BLUE);
    TB_INA  = vga_attr(VGA_DARK_GREY,  VGA_LIGHT_GREY);
    TB_BAR  = vga_attr(VGA_BLUE,       VGA_LIGHT_GREY);
    TB_TITL = vga_attr(VGA_WHITE,      VGA_BLUE);
    TB_FKEY = vga_attr(VGA_BLUE,       VGA_WHITE);
    TB_FVAL = vga_attr(VGA_WHITE,      VGA_BLUE);
}

void wm_init() {
    memset(wins, 0, sizeof(wins));
    init_colors();
}

static const char* type_name(win_type t) {
    switch(t) {
        case WIN_SHELL:   return "SHELL";
        case WIN_EDITOR:  return "EDITOR";
        case WIN_TASKMAN: return "TASKS";
    }
    return "WIN";
}

int wm_open(win_type type, const char* title) {
    if (nwins >= WM_MAX_WINDOWS) return -1;
    // Find free slot
    int slot = -1;
    for (int i = 0; i < WM_MAX_WINDOWS; i++) {
        if (!wins[i].active) { slot = i; break; }
    }
    if (slot < 0) return -1;
    memset(&wins[slot], 0, sizeof(win_state));
    wins[slot].active = true;
    wins[slot].type   = type;
    strncpy(wins[slot].title, title ? title : type_name(type), 31);
    // Fill buffer with blank
    uint16_t blank = vga_entry(' ', vga_attr(VGA_BLUE, VGA_LIGHT_GREY));
    for (int i = 0; i < WM_BUF_SIZE; i++) wins[slot].buf[i] = blank;
    nwins++;
    return slot;
}

void wm_close(int idx) {
    if (idx < 0 || idx >= WM_MAX_WINDOWS || !wins[idx].active) return;
    wins[idx].active = false;
    nwins--;
    // Switch to another window
    if (focused == idx) {
        for (int i = 0; i < WM_MAX_WINDOWS; i++) {
            if (wins[i].active) { wm_focus(i); return; }
        }
        focused = 0;
    }
}

void wm_save_current() {
    if (focused < 0 || focused >= WM_MAX_WINDOWS) return;
    win_state* w = &wins[focused];
    for (int r = 0; r < WM_CONTENT_ROWS; r++)
        for (int c = 0; c < WM_CONTENT_COLS; c++)
            w->buf[r * WM_CONTENT_COLS + c] =
                VGA[(WM_CONTENT_TOP + r) * VGA_WIDTH + c];
    // Save cursor
    vga_get_cursor(&w->cursor_x, &w->cursor_y);
}

void wm_restore_current() {
    if (focused < 0 || focused >= WM_MAX_WINDOWS) return;
    win_state* w = &wins[focused];
    for (int r = 0; r < WM_CONTENT_ROWS; r++)
        for (int c = 0; c < WM_CONTENT_COLS; c++)
            VGA[(WM_CONTENT_TOP + r) * VGA_WIDTH + c] =
                w->buf[r * WM_CONTENT_COLS + c];
    vga_set_cursor(w->cursor_x, w->cursor_y);
}

void wm_focus(int idx) {
    if (idx < 0 || idx >= WM_MAX_WINDOWS || !wins[idx].active) return;
    wm_save_current();
    focused = idx;
    wm_restore_current();
    wm_draw_chrome();
}

void wm_next() {
    int start = focused;
    for (int i = 1; i <= WM_MAX_WINDOWS; i++) {
        int next = (start + i) % WM_MAX_WINDOWS;
        if (wins[next].active) { wm_focus(next); return; }
    }
}

void wm_draw_titlebar() {
    init_colors();
    char left[64], right[16];
    win_state* w = &wins[focused];
    const char* fs = lagfs_mounted() ? "LagFS" : "NoFS";
    uint32_t up = timer_get_uptime();
    snprintf(left, sizeof(left),
        "  Lagrange OS v1.2  \xB3  %s: %s  \xB3  %s",
        type_name(w->type), w->subtitle[0] ? w->subtitle : w->title, fs);
    snprintf(right, sizeof(right), " %02u:%02u:%02u ",
        (unsigned)(up/3600), (unsigned)((up%3600)/60), (unsigned)(up%60));
    vga_fill_rect(0, 0, VGA_WIDTH, 1, TB_TITL);
    vga_puts_at(left,  TB_TITL, 0, 0);
    vga_puts_at(right, TB_TITL, VGA_WIDTH - (int)strlen(right), 0);
}

void wm_draw_fkeys() {
    vga_fill_rect(0, WM_FKEY_ROW, VGA_WIDTH, 1, TB_FKEY);
    win_state* w = (focused >= 0 && focused < WM_MAX_WINDOWS) ? &wins[focused] : nullptr;
    win_type wt  = w ? w->type : WIN_SHELL;

    const char* left = nullptr;
    const char* right = "  Alt+Tab=Switch  Alt+1-4=Jump";

    switch (wt) {
        case WIN_EDITOR:
            left = " Ctrl+S=Save  Ctrl+Q=Quit  Ctrl+X=Save+Quit  "
                   "Ctrl+K=Cut  Ctrl+U=Paste  Ctrl+F=Find  F5=Run";
            break;
        case WIN_TASKMAN:
            left = " Q=Quit  K=Kill task  R=Refresh";
            break;
        case WIN_SHELL:
        default:
            left = " F1=Help  F2=Clear  F3=Info  F4=Mem  F5=Tasks  "
                   "F9=Banner  F10=Disk  Tab=Complete  Up/Down=History";
            break;
    }

    int llen = left  ? (int)strlen(left)  : 0;
    int rlen = right ? (int)strlen(right) : 0;
    if (left)  vga_puts_at(left,  TB_FKEY, 0, WM_FKEY_ROW);
    if (right && rlen < VGA_WIDTH) vga_puts_at(right, TB_FVAL, VGA_WIDTH - rlen, WM_FKEY_ROW);
}

void wm_draw_tabbar() {
    // Row 23: window tabs
    vga_fill_rect(0, WM_TABBAR_ROW, VGA_WIDTH, 1, TB_BAR);
    int x = 0;
    for (int i = 0; i < WM_MAX_WINDOWS; i++) {
        if (!wins[i].active) continue;
        char tab[24];
        snprintf(tab, sizeof(tab), " %d:%s ", i+1, wins[i].title);
        if ((int)strlen(tab) + x > VGA_WIDTH) break;
        uint8_t attr = (i == focused) ? TB_ACT : TB_INA;
        vga_puts_at(tab, attr, x, WM_TABBAR_ROW);
        x += strlen(tab);
    }
    // Hint on the right
    const char* hint = " Alt+Tab ";
    int hx = VGA_WIDTH - (int)strlen(hint);
    if (hx > x) vga_puts_at(hint, TB_FVAL, hx, WM_TABBAR_ROW);
}

static uint32_t last_chrome_tick = 0;

void wm_draw_chrome() {
    // Always redraw tab bar and fkeys (cheap, static content)
    wm_draw_tabbar();
    wm_draw_fkeys();
    // Throttle title bar: only redraw if >50 timer ticks (~500ms) elapsed
    extern uint32_t timer_get_ticks();
    uint32_t now = timer_get_ticks();
    if (now - last_chrome_tick >= 50 || last_chrome_tick == 0) {
        wm_draw_titlebar();
        last_chrome_tick = now;
    }
    // Restore cursor to window's last known position
    win_state* w = &wins[focused];
    vga_set_cursor(w->cursor_x, w->cursor_y);
}

bool wm_alt_pressed() { return keyboard_is_alt(); }

bool wm_handle_key(char c) {
    if (!keyboard_is_alt()) return false;
    // Alt+Tab
    if (c == '\t') { wm_next(); return true; }
    // Alt+1..4
    if (c >= '1' && c <= '4') {
        int idx = c - '1';
        if (wins[idx].active) { wm_focus(idx); return true; }
    }
    return false;
}

int  wm_focused()      { return focused; }
int  wm_count()        { return nwins;   }
win_state* wm_get(int i){ return (i>=0&&i<WM_MAX_WINDOWS)?&wins[i]:nullptr; }

// Set the subtitle (shown in title bar, e.g. filename)
extern "C" void wm_set_subtitle(int idx, const char* s) {
    if (idx < 0 || idx >= WM_MAX_WINDOWS) return;
    strncpy(wins[idx].subtitle, s ? s : "", 31);
}
