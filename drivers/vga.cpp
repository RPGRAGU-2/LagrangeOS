// ============================================================
// Lagrange OS - VGA Text Mode Driver
// Protected scroll region: rows 1..SHELL_LAST (never touches
// title bar row 0 or task-manager rows SHELL_LAST+1..24)
// ============================================================
#include "../include/vga.h"
#include "../include/kstring.h"

static uint16_t* const VGA_BUF = (uint16_t*)0xB8000;
static int vga_row  = 0;
static int vga_col  = 0;
static uint8_t vga_color_attr = 0;

// Protected region constants
// Title bar  : row 0           (never scrolled into)
// Shell area : rows 1..21      (scrollable)
// Task mgr   : rows 20..24     (idle task redraws; shell stops at 19)
// Status bar : row 24          (drawn by shell, not scrolled)
#define SCROLL_TOP    1    // first scrollable row
#define SCROLL_BOTTOM 19   // last scrollable row (shell stops here)

#define VGA_CRTC_ADDR 0x3D4
#define VGA_CRTC_DATA 0x3D5

static inline void vga_outb(uint16_t p, uint8_t v) { __asm__ volatile("outb %1,%0"::  "dN"(p),"a"(v)); }
static inline uint8_t vga_inb(uint16_t p) { uint8_t v; __asm__ volatile("inb %1,%0":"=a"(v):"dN"(p)); return v; }

void vga_init() {
    vga_color_attr = vga_attr(VGA_BLUE, VGA_LIGHT_GREY);
    vga_row = SCROLL_TOP; vga_col = 0;
    vga_enable_cursor(14,15);
    vga_clear();
}

void vga_clear() {
    uint16_t blank = vga_entry(' ', vga_color_attr);
    for (int i = 0; i < VGA_WIDTH * VGA_HEIGHT; i++) VGA_BUF[i] = blank;
    vga_row = SCROLL_TOP; vga_col = 0;
    vga_set_cursor(0, SCROLL_TOP);
}

void vga_clear_color(uint8_t attr) {
    uint8_t old = vga_color_attr; vga_color_attr = attr;
    uint16_t blank = vga_entry(' ', attr);
    for (int i = 0; i < VGA_WIDTH * VGA_HEIGHT; i++) VGA_BUF[i] = blank;
    vga_row = SCROLL_TOP; vga_col = 0;
    vga_set_cursor(0, SCROLL_TOP);
    vga_color_attr = old;
}

// Scroll only the protected shell region (rows SCROLL_TOP..SCROLL_BOTTOM)
static void sb_push();  // defined below in scrollback section
void vga_scroll() {
    sb_push();   // save top row into scrollback before it disappears
    uint16_t blank = vga_entry(' ', vga_color_attr);
    for (int r = SCROLL_TOP + 1; r <= SCROLL_BOTTOM; r++)
        for (int c = 0; c < VGA_WIDTH; c++)
            VGA_BUF[(r-1)*VGA_WIDTH + c] = VGA_BUF[r*VGA_WIDTH + c];
    for (int c = 0; c < VGA_WIDTH; c++)
        VGA_BUF[SCROLL_BOTTOM * VGA_WIDTH + c] = blank;
    vga_row = SCROLL_BOTTOM;
}

void vga_set_cursor(int x, int y) {
    uint16_t pos = y * VGA_WIDTH + x;
    vga_outb(VGA_CRTC_ADDR, 0x0F); vga_outb(VGA_CRTC_DATA, (uint8_t)(pos & 0xFF));
    vga_outb(VGA_CRTC_ADDR, 0x0E); vga_outb(VGA_CRTC_DATA, (uint8_t)(pos >> 8));
}

void vga_get_cursor(int* x, int* y) { *x = vga_col; *y = vga_row; }

void vga_enable_cursor(uint8_t s, uint8_t e) {
    vga_outb(VGA_CRTC_ADDR,0x0A); vga_outb(VGA_CRTC_DATA,(vga_inb(VGA_CRTC_DATA)&0xC0)|s);
    vga_outb(VGA_CRTC_ADDR,0x0B); vga_outb(VGA_CRTC_DATA,(vga_inb(VGA_CRTC_DATA)&0xE0)|e);
}
void vga_disable_cursor() { vga_outb(VGA_CRTC_ADDR,0x0A); vga_outb(VGA_CRTC_DATA,0x20); }

void vga_set_color(uint8_t fg, uint8_t bg) { vga_color_attr = vga_attr(fg,bg); }

void vga_putchar_at(char c, uint8_t attr, int x, int y) {
    if (x>=0 && x<VGA_WIDTH && y>=0 && y<VGA_HEIGHT)
        VGA_BUF[y*VGA_WIDTH+x] = vga_entry(c,attr);
}

void vga_putchar(char c) {
    // Clamp row to shell area — never write to row 0 (title) or row >=SCROLL_BOTTOM+1
    if (vga_row < SCROLL_TOP)  vga_row = SCROLL_TOP;
    if (vga_row > SCROLL_BOTTOM) { vga_scroll(); }

    switch (c) {
    case '\n':
        vga_col = 0;
        if (++vga_row > SCROLL_BOTTOM) vga_scroll();
        break;
    case '\r':
        vga_col = 0;
        break;
    case '\t':
        vga_col = (vga_col + 4) & ~3;
        if (vga_col >= VGA_WIDTH) {
            vga_col = 0;
            if (++vga_row > SCROLL_BOTTOM) vga_scroll();
        }
        break;
    case '\b':
        if (vga_col > 0) {
            vga_col--;
            VGA_BUF[vga_row*VGA_WIDTH+vga_col] = vga_entry(' ', vga_color_attr);
        }
        break;
    default:
        VGA_BUF[vga_row*VGA_WIDTH+vga_col] = vga_entry(c, vga_color_attr);
        if (++vga_col >= VGA_WIDTH) {
            vga_col = 0;
            if (++vga_row > SCROLL_BOTTOM) vga_scroll();
        }
    }
    vga_set_cursor(vga_col, vga_row);
}

void vga_puts(const char* s) { while (*s) vga_putchar(*s++); }

void vga_puts_color(const char* s, uint8_t attr) {
    uint8_t old = vga_color_attr; vga_color_attr = attr;
    while (*s) vga_putchar(*s++);
    vga_color_attr = old;
}

void vga_puts_at(const char* s, uint8_t attr, int x, int y) {
    int cx = x;
    while (*s && cx < VGA_WIDTH) { VGA_BUF[y*VGA_WIDTH+cx] = vga_entry(*s,attr); cx++; s++; }
}

void vga_fill_rect(int x, int y, int w, int h, uint8_t attr) {
    uint16_t blank = vga_entry(' ',attr);
    for (int r=y; r<y+h && r<VGA_HEIGHT; r++)
        for (int c=x; c<x+w && c<VGA_WIDTH; c++)
            VGA_BUF[r*VGA_WIDTH+c] = blank;
}

void vga_draw_hline(int x, int y, int w, uint8_t attr) {
    for (int c=x; c<x+w && c<VGA_WIDTH; c++) VGA_BUF[y*VGA_WIDTH+c]=vga_entry(BOX_H,attr);
}
void vga_draw_vline(int x, int y, int h, uint8_t attr) {
    for (int r=y; r<y+h && r<VGA_HEIGHT; r++) VGA_BUF[r*VGA_WIDTH+x]=vga_entry(BOX_V,attr);
}

void vga_draw_box(int x, int y, int w, int h, uint8_t attr) {
    vga_fill_rect(x+1,y+1,w-2,h-2,attr);
    for (int c=x+1; c<x+w-1; c++) {
        VGA_BUF[y*VGA_WIDTH+c]       = vga_entry(BOX_H2,attr);
        VGA_BUF[(y+h-1)*VGA_WIDTH+c] = vga_entry(BOX_H2,attr);
    }
    for (int r=y+1; r<y+h-1; r++) {
        VGA_BUF[r*VGA_WIDTH+x]       = vga_entry(BOX_V2,attr);
        VGA_BUF[r*VGA_WIDTH+x+w-1]   = vga_entry(BOX_V2,attr);
    }
    VGA_BUF[y*VGA_WIDTH+x]           = vga_entry(BOX_TL2,attr);
    VGA_BUF[y*VGA_WIDTH+x+w-1]       = vga_entry(BOX_TR2,attr);
    VGA_BUF[(y+h-1)*VGA_WIDTH+x]     = vga_entry(BOX_BL2,attr);
    VGA_BUF[(y+h-1)*VGA_WIDTH+x+w-1] = vga_entry(BOX_BR2,attr);
}

int  vga_get_col() { return vga_col; }
int  vga_get_row() { return vga_row; }

void vga_save_screen(uint16_t* buf)    { for (int i=0;i<VGA_WIDTH*VGA_HEIGHT;i++) buf[i]=VGA_BUF[i]; }
void vga_restore_screen(uint16_t* buf) { for (int i=0;i<VGA_WIDTH*VGA_HEIGHT;i++) VGA_BUF[i]=buf[i]; }

static void print_num(uint32_t n, int base, bool sign, int width, char pad) {
    char tmp[32]; int i=0; bool neg=false;
    if (sign&&(int32_t)n<0){neg=true;n=(uint32_t)(-(int32_t)n);}
    if (!n) tmp[i++]='0';
    else while(n){int d=n%base;tmp[i++]=(d<10)?'0'+d:'a'+d-10;n/=base;}
    if (neg) tmp[i++]='-';
    for (int p=i;p<width;p++) vga_putchar(pad);
    while (i>0) vga_putchar(tmp[--i]);
}

void vga_printf(const char* fmt, ...) {
    __builtin_va_list a; __builtin_va_start(a,fmt);
    for (const char* p=fmt;*p;p++) {
        if (*p!='%'){vga_putchar(*p);continue;}
        p++; int w=0; char pad=' ';
        if (*p=='0'){pad='0';p++;}
        while(*p>='0'&&*p<='9'){w=w*10+(*p-'0');p++;}
        switch(*p){
            case 'd': print_num((uint32_t)__builtin_va_arg(a,int),10,true,w,pad);break;
            case 'u': print_num(__builtin_va_arg(a,uint32_t),10,false,w,pad);break;
            case 'x': print_num(__builtin_va_arg(a,uint32_t),16,false,w,pad);break;
            case 'c': vga_putchar((char)__builtin_va_arg(a,int));break;
            case 's': {const char* s=__builtin_va_arg(a,const char*);if(s)vga_puts(s);else vga_puts("(null)");break;}
            case '%': vga_putchar('%');break;
            default:  vga_putchar('%');vga_putchar(*p);break;
        }
    }
    __builtin_va_end(a);
}

void vga_printf_at(int x, int y, uint8_t attr, const char* fmt, ...) {
    char buf[256]; __builtin_va_list a; __builtin_va_start(a,fmt);
    vsnprintf(buf,sizeof(buf),fmt,a); __builtin_va_end(a);
    vga_puts_at(buf,attr,x,y);
}

// ── Scrollback Buffer ─────────────────────────────────────────
// Stores 80 rows of history. PageUp/Down scrolls through it.
// Only the shell region (rows 1-19) is stored.

// ============================================================
// Scrollback buffer — PageUp/PageDown through shell output
// ============================================================
#define SCROLLBACK_ROWS 100
#define SHELL_ROWS      (SCROLL_BOTTOM - SCROLL_TOP + 1)   // 19

static uint16_t sb_buf[SCROLLBACK_ROWS][VGA_WIDTH];
static int  sb_write  = 0;    // circular write head
static int  sb_count  = 0;    // rows stored
static int  sb_offset = 0;    // pages scrolled back (0 = live)
static bool sb_active = false;

// Called from vga_scroll(): save the topmost shell row before it scrolls off
static void sb_push() {
    for (int c = 0; c < VGA_WIDTH; c++)
        sb_buf[sb_write][c] = VGA_BUF[SCROLL_TOP * VGA_WIDTH + c];
    sb_write = (sb_write + 1) % SCROLLBACK_ROWS;
    if (sb_count < SCROLLBACK_ROWS) sb_count++;
}

// Draw the scrollback view into the shell region
static void sb_render() {
    // We want to show SHELL_ROWS rows ending at (sb_count - sb_offset*SHELL_ROWS)
    int end_idx = sb_count - sb_offset * SHELL_ROWS;
    for (int r = 0; r < SHELL_ROWS; r++) {
        int screen_row = SCROLL_TOP + r;
        int hist = end_idx - SHELL_ROWS + r;
        if (hist < 0 || hist >= sb_count) {
            uint16_t blank = vga_entry(' ', vga_attr(VGA_BLUE, VGA_LIGHT_GREY));
            for (int c = 0; c < VGA_WIDTH; c++)
                VGA_BUF[screen_row * VGA_WIDTH + c] = blank;
        } else {
            int slot = (sb_write - sb_count + hist + SCROLLBACK_ROWS) % SCROLLBACK_ROWS;
            for (int c = 0; c < VGA_WIDTH; c++)
                VGA_BUF[screen_row * VGA_WIDTH + c] = sb_buf[slot][c];
        }
    }
    // Indicator in title bar
    uint8_t a = vga_attr(VGA_YELLOW, VGA_BLUE);
    char msg[48];
    snprintf(msg, sizeof(msg), " [SCROLL -%d pg]  PgDn=live ", sb_offset);
    vga_fill_rect(VGA_WIDTH-(int)strlen(msg), 0, (int)strlen(msg), 1, a);
    vga_puts_at(msg, a, VGA_WIDTH-(int)strlen(msg), 0);
}

// Restore cursor after exiting scrollback
static void sb_restore_live() {
    vga_enable_cursor(14, 15);
    vga_set_cursor(vga_col, vga_row);
}

void vga_scrollback_up(int /*pages*/) {
    if (!sb_active) {
        // First PageUp: push the current live screen rows into history
        for (int r = 0; r < SHELL_ROWS; r++) {
            for (int c = 0; c < VGA_WIDTH; c++)
                sb_buf[(sb_write + r) % SCROLLBACK_ROWS][c] =
                    VGA_BUF[(SCROLL_TOP + r) * VGA_WIDTH + c];
        }
        sb_active = true;
    }
    int max_off = (sb_count + SHELL_ROWS - 1) / SHELL_ROWS;
    if (sb_offset < max_off) {
        sb_offset++;
        sb_render();
        vga_disable_cursor();
    }
}

void vga_scrollback_down(int /*pages*/) {
    if (!sb_active) return;
    if (sb_offset > 1) {
        sb_offset--;
        sb_render();
    } else {
        vga_scrollback_reset();
    }
}

void vga_scrollback_reset() {
    if (!sb_active) return;
    sb_offset = 0;
    sb_active = false;
    // Redraw live rows from the saved snapshot we took on first PageUp
    int end_idx = sb_count;
    for (int r = 0; r < SHELL_ROWS; r++) {
        int screen_row = SCROLL_TOP + r;
        int hist = end_idx - SHELL_ROWS + r;
        if (hist >= 0 && hist < sb_count) {
            int slot = (sb_write - sb_count + hist + SCROLLBACK_ROWS) % SCROLLBACK_ROWS;
            for (int c = 0; c < VGA_WIDTH; c++)
                VGA_BUF[screen_row * VGA_WIDTH + c] = sb_buf[slot][c];
        }
    }
    sb_restore_live();
}

bool vga_in_scrollback() { return sb_active; }
