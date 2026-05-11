#pragma once
// ============================================================
// Lagrange OS — Window Manager
// VGA 80x25 text mode windowing system
//
// Layout:
//   Row  0      : Global title bar
//   Rows 1-22   : Active window content area
//   Row  23     : Window tab bar (Alt+Tab hint)
//   Row  24     : F-key hint bar
//
// Windows:
//   Max 4 windows. Each has its own screen buffer (80x22).
//   Alt+Tab cycles between open windows.
//   Alt+N (N=1-4) jumps to window N.
//   Ctrl+W closes current window.
//   Each window is one of: SHELL, EDITOR, TASKMAN
// ============================================================

#include "types.h"
#include "vga.h"

#define WM_MAX_WINDOWS   4
#define WM_CONTENT_TOP   1
#define WM_CONTENT_ROWS  22
#define WM_CONTENT_COLS  80
#define WM_TABBAR_ROW    23
#define WM_FKEY_ROW      24
#define WM_BUF_SIZE      (WM_CONTENT_ROWS * WM_CONTENT_COLS)  // 1760 uint16_t per window

enum win_type : uint8_t {
    WIN_SHELL  = 0,
    WIN_EDITOR = 1,
    WIN_TASKMAN= 2,
};

struct win_state {
    uint16_t buf[WM_BUF_SIZE];  // saved VGA content (3520 bytes)
    int      cursor_x;
    int      cursor_y;
    win_type type;
    bool     active;
    bool     dirty;             // content changed while not focused
    char     title[32];
    char     subtitle[32];      // e.g. filename for editor
};

#ifdef __cplusplus
extern "C" {
#endif

// Initialise window manager (call once at startup)
void wm_init();

// Open a new window of given type. Returns window index or -1 if full.
int  wm_open(win_type type, const char* title);

// Close a window by index
void wm_close(int idx);

// Switch focus to window idx
void wm_focus(int idx);

// Cycle to next window (Alt+Tab)
void wm_next();

// Save current window's VGA content into its buffer
void wm_save_current();

// Restore focused window's buffer to VGA
void wm_restore_current();

// Redraw the tab bar and global title bar
void wm_draw_chrome();

// Get current focused window index
int  wm_focused();

// Get window state
win_state* wm_get(int idx);

// Handle Alt+Tab and Alt+1..4 — returns true if consumed
bool wm_handle_key(char c);

// Is Alt key held right now?
bool wm_alt_pressed();

// Count of open windows
int  wm_count();

// Update title bar (called periodically)
void wm_draw_titlebar();

// Draw F-key hint bar
void wm_draw_fkeys();

#ifdef __cplusplus
}
#endif
