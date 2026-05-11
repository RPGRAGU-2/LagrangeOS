// ============================================================
// Lagrange OS - Kernel Panic / BSOD
// Blue text on white — matches OS theme
// ============================================================

#include "../include/panic.h"
#include "../include/vga.h"
#include "../include/kstring.h"

void kpanic(const char* msg, const char* file, uint32_t line) {
    __asm__ volatile("cli");

    // Blue on white theme — inverse of typical BSOD
    uint8_t bg   = vga_attr(VGA_BLUE, VGA_WHITE);
    uint8_t body = vga_attr(VGA_BLUE, VGA_LIGHT_GREY);
    uint8_t hi   = vga_attr(VGA_RED,  VGA_WHITE);

    // Fill screen
    vga_fill_rect(0, 0, VGA_WIDTH, VGA_HEIGHT, body);

    // Title bar
    vga_fill_rect(0, 0, VGA_WIDTH, 1, bg);
    vga_puts_at("  LAGRANGE OS  >>>  KERNEL PANIC  <<<  SYSTEM HALTED  ", bg, 13, 0);

    // Main box
    vga_draw_box(4, 2, 72, 18, body);

    // Header inside box
    vga_fill_rect(5, 3, 70, 1, hi);
    vga_puts_at("  A fatal error has occurred and Lagrange OS cannot continue.  ", hi, 5, 3);

    char buf[128];

    // Panic message
    snprintf(buf, sizeof(buf), "  ERROR : %s", msg ? msg : "(no message)");
    vga_puts_at(buf, body, 5, 5);

    // Location
    snprintf(buf, sizeof(buf), "  FILE  : %s", file ? file : "unknown");
    vga_puts_at(buf, body, 5, 6);
    snprintf(buf, sizeof(buf), "  LINE  : %u", (unsigned)line);
    vga_puts_at(buf, body, 5, 7);

    // Separator
    for (int c = 5; c < 75; c++) vga_putchar_at(BOX_H, body, c, 9);

    // Tips
    vga_puts_at("  What to do:", vga_attr(VGA_DARK_GREY, VGA_LIGHT_GREY), 5, 10);
    vga_puts_at("  1. Note the error above and check the relevant source file.", body, 5, 11);
    vga_puts_at("  2. Restart the virtual machine to reboot.", body, 5, 12);
    vga_puts_at("  3. If this repeats, the kernel has a bug in the shown file.", body, 5, 13);

    // Bottom bar
    vga_fill_rect(0, VGA_HEIGHT-1, VGA_WIDTH, 1, bg);
    vga_puts_at("  Lagrange OS v1.0  |  Tenxor Bootloader  |  System Halted  ", bg, 10, VGA_HEIGHT-1);

    vga_disable_cursor();
    __asm__ volatile("cli");
    while(1) __asm__ volatile("hlt");
}

void kassert_fail(const char* expr, const char* file, uint32_t line) {
    char buf[128];
    snprintf(buf, sizeof(buf), "Assertion failed: %s", expr ? expr : "?");
    kpanic(buf, file, line);
}
