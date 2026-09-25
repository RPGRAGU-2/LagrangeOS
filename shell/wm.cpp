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
    focused = 0;
    nwins = 0;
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
    (void)type;
    (void)title;
    if (nwins >= WM_MAX_WINDOWS) return -1;
    return 0;
}

void wm_close(int idx) {
    (void)idx;
}

void wm_save_current() {
}

void wm_restore_current() {
}

void wm_focus(int idx) {
    (void)idx;
}

void wm_next() {
}

void wm_draw_titlebar() {
}

void wm_draw_fkeys() {
}

void wm_draw_tabbar() {
}

void wm_draw_chrome() {
}

bool wm_alt_pressed() { return false; }

bool wm_handle_key(char c) {
    (void)c;
    return false;
}

int  wm_focused()      { return 0; }
int  wm_count()        { return 0; }
win_state* wm_get(int i){ (void)i; return nullptr; }

// Set the subtitle (shown in title bar, e.g. filename)
extern "C" void wm_set_subtitle(int idx, const char* s) {
    (void)idx;
    (void)s;
}
