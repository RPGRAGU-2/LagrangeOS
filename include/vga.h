#pragma once
#include "types.h"

enum vga_color {
    VGA_BLACK=0,VGA_BLUE=1,VGA_GREEN=2,VGA_CYAN=3,VGA_RED=4,
    VGA_MAGENTA=5,VGA_BROWN=6,VGA_LIGHT_GREY=7,VGA_DARK_GREY=8,
    VGA_LIGHT_BLUE=9,VGA_LIGHT_GREEN=10,VGA_LIGHT_CYAN=11,
    VGA_LIGHT_RED=12,VGA_LIGHT_MAGENTA=13,VGA_YELLOW=14,
    VGA_LIGHT_BROWN=14,VGA_WHITE=15,
};

#define VGA_WIDTH   80
#define VGA_HEIGHT  25
#define VGA_MEMORY  ((uint16_t*)0xB8000)

// Shell usable area (title=0, shell=1..19, taskman=20..24)
#define VGA_SHELL_TOP    1
#define VGA_SHELL_BOTTOM 19

static INLINE uint8_t  vga_attr(uint8_t fg,uint8_t bg){ return (bg<<4)|(fg&0x0F); }
static INLINE uint16_t vga_entry(char c,uint8_t a)    { return (uint16_t)c|((uint16_t)a<<8); }

#ifdef __cplusplus
extern "C" {
#endif
void vga_init();
void vga_clear();
void vga_clear_color(uint8_t attr);
void vga_putchar(char c);
void vga_putchar_at(char c,uint8_t attr,int x,int y);
void vga_puts(const char* s);
void vga_puts_color(const char* s,uint8_t attr);
void vga_puts_at(const char* s,uint8_t attr,int x,int y);
void vga_set_color(uint8_t fg,uint8_t bg);
void vga_set_cursor(int x,int y);
void vga_get_cursor(int* x,int* y);
void vga_scroll();
void vga_fill_rect(int x,int y,int w,int h,uint8_t attr);
void vga_draw_box(int x,int y,int w,int h,uint8_t attr);
void vga_draw_hline(int x,int y,int w,uint8_t attr);
void vga_draw_vline(int x,int y,int h,uint8_t attr);
void vga_printf(const char* fmt,...);
void vga_printf_at(int x,int y,uint8_t attr,const char* fmt,...);
int  vga_get_col();
int  vga_get_row();
void vga_save_screen(uint16_t* buf);
void vga_restore_screen(uint16_t* buf);
void vga_enable_cursor(uint8_t s,uint8_t e);
void vga_disable_cursor();
// Scrollback buffer (PageUp/PageDown)
void vga_scrollback_up(int lines);
void vga_scrollback_down(int lines);
void vga_scrollback_reset();
bool vga_in_scrollback();
#ifdef __cplusplus
}
#endif

#define BOX_TL  '\xDA'
#define BOX_TR  '\xBF'
#define BOX_BL  '\xC0'
#define BOX_BR  '\xD9'
#define BOX_H   '\xC4'
#define BOX_V   '\xB3'
#define BOX_TL2 '\xC9'
#define BOX_TR2 '\xBB'
#define BOX_BL2 '\xC8'
#define BOX_BR2 '\xBC'
#define BOX_H2  '\xCD'
#define BOX_V2  '\xBA'
#define BOX_LTEE '\xC3'
#define BOX_RTEE '\xB4'
#define BOX_SHADE '\xB1'
#define BOX_BLOCK '\xDB'
