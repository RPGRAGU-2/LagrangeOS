#pragma once
#include "types.h"

#define KB_DATA_PORT    0x60
#define KB_STATUS_PORT  0x64
#define KB_BUFFER_SIZE  256

// Special key codes
#define KEY_ESCAPE      0x01
#define KEY_BACKSPACE   0x0E
#define KEY_TAB         0x0F
#define KEY_ENTER       0x1C
#define KEY_LCTRL       0x1D
#define KEY_LSHIFT      0x2A
#define KEY_RSHIFT      0x36
#define KEY_LALT        0x38
#define KEY_CAPSLOCK    0x3A
#define KEY_F1          0x3B
#define KEY_F2          0x3C
#define KEY_F3          0x3D
#define KEY_F4          0x3E
#define KEY_F5          0x3F
#define KEY_F6          0x40
#define KEY_F7          0x41
#define KEY_F8          0x42
#define KEY_F9          0x43
#define KEY_F10         0x44
#define KEY_F11         0x57
#define KEY_F12         0x58
#define KEY_UP          0x48
#define KEY_DOWN        0x50
#define KEY_LEFT        0x4B
#define KEY_RIGHT       0x4D
#define KEY_HOME        0x47
#define KEY_END         0x4F
#define KEY_PGUP        0x49
#define KEY_PGDN        0x51
#define KEY_DEL         0x53
#define KEY_INSERT      0x52

struct key_event {
    uint8_t scancode;
    char    ascii;
    bool    pressed;
    bool    shift;
    bool    ctrl;
    bool    alt;
    bool    caps;
};

#ifdef __cplusplus
extern "C" {
#endif

void keyboard_init();
bool keyboard_has_key();
char keyboard_getchar();
char keyboard_try_getchar();  // non-blocking, returns 0 if empty
key_event keyboard_get_event();
void keyboard_flush();
bool keyboard_is_shift();
bool keyboard_is_ctrl();
bool keyboard_is_alt();

// Blocking read line
int keyboard_readline(char* buf, int max_len, bool echo);

#ifdef __cplusplus
}
#endif
