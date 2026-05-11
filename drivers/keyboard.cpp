// ============================================================
// Lagrange OS - PS/2 Keyboard Driver (IRQ1)
//
// Key fixes over previous version:
//  1. No HLT in getchar - uses PAUSE spin (safe with scheduler)
//  2. Volatile ring buffer with memory barriers
//  3. PS/2 controller properly initialised with self-test
//  4. Timed escape sequence reads (plain ESC never blocks)
//  5. E0 extended prefix properly tracked
// ============================================================

#include "../include/keyboard.h"
#include "../include/idt.h"
#include "../include/vga.h"
#include "../include/kstring.h"

// ── Scancodes ─────────────────────────────────────────────────
static const char sc_normal[128] = {
    0,   27,  '1','2','3','4','5','6','7','8','9','0','-','=','\b',
    '\t','q','w','e','r','t','y','u','i','o','p','[',']','\n',
    0,   'a','s','d','f','g','h','j','k','l',';','\'','`',
    0,   '\\','z','x','c','v','b','n','m',',','.','/', 0,
    '*', 0,  ' ', 0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,
    0,   0,  0,  '-', 0,  0,  0, '+', 0,  0,  0,  0,  0,  0,  0,  0, 0
};
static const char sc_shift[128] = {
    0,   27,  '!','@','#','$','%','^','&','*','(',')', '_','+','\b',
    '\t','Q','W','E','R','T','Y','U','I','O','P','{','}','\n',
    0,   'A','S','D','F','G','H','J','K','L',':','"', '~',
    0,   '|','Z','X','C','V','B','N','M','<','>','?', 0,
    '*', 0,  ' ', 0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,
    0,   0,  0,  '-', 0,  0,  0, '+', 0,  0,  0,  0,  0,  0,  0,  0, 0
};

// ── Ring buffer ───────────────────────────────────────────────
static volatile char     kb_buf[KB_BUFFER_SIZE];
static volatile uint32_t kb_head = 0;
static volatile uint32_t kb_tail = 0;

// ── Modifier state ────────────────────────────────────────────
static volatile bool shift_held = false;
static volatile bool ctrl_held  = false;
static volatile bool alt_held   = false;
static volatile bool caps_lock  = false;
static volatile bool e0_prefix  = false;

static struct key_event last_event;

// ── Ring buffer helpers ───────────────────────────────────────
static void kb_push(char c) {
    uint32_t next = (kb_head + 1) % KB_BUFFER_SIZE;
    if (next != kb_tail) {
        kb_buf[kb_head] = c;
        __asm__ volatile("" ::: "memory");  // write barrier
        kb_head = next;
    }
}

static void kb_push_seq(const char* s) {
    while (*s) kb_push(*s++);
}

// ── PS/2 controller helpers ───────────────────────────────────
// Wait for PS/2 input buffer to be empty (safe to write)
static void ps2_wait_write() {
    uint32_t timeout = 100000;
    while (timeout-- && (inb(0x64) & 0x02)) __asm__ volatile("pause");
}

// Wait for PS/2 output buffer to have data (safe to read)
static bool ps2_wait_read(uint8_t* out) {
    uint32_t timeout = 100000;
    while (timeout--) {
        if (inb(0x64) & 0x01) { *out = inb(0x60); return true; }
        __asm__ volatile("pause");
    }
    return false;
}

// Flush any pending PS/2 output bytes
static void ps2_flush() {
    uint32_t limit = 16;
    while (limit-- && (inb(0x64) & 0x01)) inb(0x60);
}

// ── IRQ1 handler ─────────────────────────────────────────────
static void keyboard_irq(struct registers* r) {
    (void)r;

    // Only read if data is actually available
    if (!(inb(0x64) & 0x01)) return;
    uint8_t sc = inb(0x60);

    // Extended prefix
    if (sc == 0xE0) { e0_prefix = true; return; }
    bool ext      = e0_prefix;
    e0_prefix     = false;
    bool released = !!(sc & 0x80);
    sc &= 0x7F;

    // ── Modifier tracking ─────────────────────────────────
    if (!ext) {
        if (sc == KEY_LSHIFT || sc == KEY_RSHIFT) { shift_held = !released; return; }
        if (sc == KEY_LCTRL)                       { ctrl_held  = !released; return; }
        if (sc == KEY_LALT)                        { alt_held   = !released; return; }
        if (sc == KEY_CAPSLOCK && !released)       { caps_lock  = !caps_lock; return; }
    } else {
        if (sc == 0x1D) { ctrl_held = !released; return; }
        if (sc == 0x38) { alt_held  = !released; return; }
    }
    if (released) return;

    // ── Extended nav keys ─────────────────────────────────
    if (ext) {
        switch (sc) {
            case 0x48: kb_push_seq("\x1B[A");  return;
            case 0x50: kb_push_seq("\x1B[B");  return;
            case 0x4D: kb_push_seq("\x1B[C");  return;
            case 0x4B: kb_push_seq("\x1B[D");  return;
            case 0x47: kb_push_seq("\x1B[H");  return;
            case 0x4F: kb_push_seq("\x1B[F");  return;
            case 0x49: kb_push_seq("\x1B[5~"); return;
            case 0x51: kb_push_seq("\x1B[6~"); return;
            case 0x52: kb_push_seq("\x1B[2~"); return;
            case 0x53: kb_push_seq("\x1B[3~"); return;
        }
        return;
    }

    // ── Non-extended arrow fallback ───────────────────────
    switch (sc) {
        case KEY_UP:    kb_push_seq("\x1B[A");  return;
        case KEY_DOWN:  kb_push_seq("\x1B[B");  return;
        case KEY_RIGHT: kb_push_seq("\x1B[C");  return;
        case KEY_LEFT:  kb_push_seq("\x1B[D");  return;
        case KEY_HOME:  kb_push_seq("\x1B[H");  return;
        case KEY_END:   kb_push_seq("\x1B[F");  return;
        case KEY_PGUP:  kb_push_seq("\x1B[5~"); return;
        case KEY_PGDN:  kb_push_seq("\x1B[6~"); return;
        case KEY_DEL:   kb_push_seq("\x1B[3~"); return;
        case KEY_INSERT:kb_push_seq("\x1B[2~"); return;
    }

    // ── F-keys ────────────────────────────────────────────
    static const char* fseqs[10] = {
        "\x1B[11~","\x1B[12~","\x1B[13~","\x1B[14~","\x1B[15~",
        "\x1B[17~","\x1B[18~","\x1B[19~","\x1B[20~","\x1B[21~"
    };
    if (sc >= KEY_F1  && sc <= KEY_F10) { kb_push_seq(fseqs[sc-KEY_F1]); return; }
    if (sc == KEY_F11) { kb_push_seq("\x1B[23~"); return; }
    if (sc == KEY_F12) { kb_push_seq("\x1B[24~"); return; }

    // ── Regular ASCII ─────────────────────────────────────
    last_event.scancode = sc;
    last_event.pressed  = true;
    last_event.shift    = shift_held;
    last_event.ctrl     = ctrl_held;
    last_event.alt      = alt_held;
    last_event.caps     = caps_lock;

    char c = 0;
    if (sc < 128) {
        bool use_shift = shift_held ^ (caps_lock && sc >= 0x10 && sc <= 0x32);
        c = use_shift ? sc_shift[sc] : sc_normal[sc];
    }
    if (ctrl_held && c >= 'a' && c <= 'z') c = (char)(c - 96);
    if (ctrl_held && c >= 'A' && c <= 'Z') c = (char)(c - 64);

    last_event.ascii = c;
    if (c) kb_push(c);
}

// ── Public API ────────────────────────────────────────────────

void keyboard_init() {
    // ── Step 1: Disable PS/2 ports during init ─────────────
    ps2_wait_write(); outb(0x64, 0xAD);  // disable port 1
    ps2_wait_write(); outb(0x64, 0xA7);  // disable port 2

    // ── Step 2: Flush any pending data ─────────────────────
    ps2_flush();

    // ── Step 3: Read and patch controller configuration ────
    ps2_wait_write(); outb(0x64, 0x20);  // read config byte
    uint8_t config = 0;
    ps2_wait_read(&config);
    // Enable IRQ1 (bit 0), disable port 1 translation (bit 6)
    config |=  0x01;   // enable keyboard IRQ
    config &= ~0x40;   // disable scancode translation (we handle raw)
    config &= ~0x10;   // ensure port 1 clock enabled
    ps2_wait_write(); outb(0x64, 0x60);  // write config byte
    ps2_wait_write(); outb(0x60, config);

    // ── Step 4: PS/2 controller self-test ──────────────────
    ps2_wait_write(); outb(0x64, 0xAA);
    uint8_t test_result = 0;
    if (ps2_wait_read(&test_result) && test_result != 0x55) {
        // Self-test failed — try to continue anyway (some VMs skip it)
    }

    // ── Step 5: Re-enable port 1 ───────────────────────────
    ps2_wait_write(); outb(0x64, 0xAE);

    // ── Step 6: Reset keyboard device ──────────────────────
    ps2_wait_write(); outb(0x60, 0xFF);  // reset command
    uint8_t ack = 0;
    ps2_wait_read(&ack);   // 0xFA = ACK
    uint8_t bat = 0;
    ps2_wait_read(&bat);   // 0xAA = BAT passed

    // ── Step 7: Set scancode set 1 explicitly ──────────────
    ps2_wait_write(); outb(0x60, 0xF0);  // set scancode set
    ps2_wait_read(&ack);
    ps2_wait_write(); outb(0x60, 0x01);  // set 1
    ps2_wait_read(&ack);

    // ── Step 8: Enable scanning ────────────────────────────
    ps2_wait_write(); outb(0x60, 0xF4);  // enable scanning
    ps2_wait_read(&ack);

    // ── Step 9: Final flush and set up software state ──────
    ps2_flush();
    kb_head = kb_tail = 0;
    memset((void*)kb_buf, 0, sizeof(kb_buf));
    shift_held = ctrl_held = alt_held = caps_lock = e0_prefix = false;

    // ── Step 10: Register IRQ1 handler ─────────────────────
    irq_register_handler(1, keyboard_irq);

    // Also ensure IRQ1 is unmasked in the PIC
    uint8_t mask = inb(0x21);
    mask &= ~0x02;   // clear bit 1 = unmask IRQ1
    outb(0x21, mask);
}

bool keyboard_has_key() {
    __asm__ volatile("" ::: "memory");
    return kb_head != kb_tail;
}

char keyboard_try_getchar() {
    if (!keyboard_has_key()) return 0;
    char c = (char)kb_buf[kb_tail];
    __asm__ volatile("" ::: "memory");
    kb_tail = (kb_tail + 1) % KB_BUFFER_SIZE;
    return c;
}

// Blocking: PAUSE spin — never uses HLT to avoid scheduler conflicts
char keyboard_getchar() {
    while (!keyboard_has_key()) {
        __asm__ volatile("pause");
    }
    char c = (char)kb_buf[kb_tail];
    __asm__ volatile("" ::: "memory");
    kb_tail = (kb_tail + 1) % KB_BUFFER_SIZE;
    return c;
}

key_event keyboard_get_event() { return last_event; }
void keyboard_flush()           { kb_head = kb_tail = 0; }
bool keyboard_is_shift()        { return shift_held; }
bool keyboard_is_ctrl()         { return ctrl_held;  }
bool keyboard_is_alt()          { return alt_held;   }

int keyboard_readline(char* buf, int max_len, bool echo) {
    int pos = 0; buf[0] = 0;
    while (true) {
        char c = keyboard_getchar();
        if (c == '\n' || c == '\r') {
            buf[pos] = 0;
            if (echo) vga_putchar('\n');
            return pos;
        }
        if (c == '\b') {
            if (pos > 0) { pos--; buf[pos] = 0; if (echo) vga_putchar('\b'); }
        } else if (c == '\x1B') {
            // Swallow complete escape sequence with timeout
            for (int w = 0; w < 5000 && !keyboard_has_key(); w++) __asm__ volatile("pause");
            if (keyboard_has_key()) {
                char s1 = keyboard_getchar();
                if (s1 == '[') {
                    for (int w = 0; w < 5000 && !keyboard_has_key(); w++) __asm__ volatile("pause");
                    if (keyboard_has_key()) {
                        char s2 = keyboard_getchar();
                        if (s2 >= '0' && s2 <= '9') {
                            for (int w = 0; w < 5000 && !keyboard_has_key(); w++) __asm__ volatile("pause");
                            if (keyboard_has_key()) keyboard_getchar();
                        }
                        (void)s2;
                    }
                }
            }
        } else if (c >= 32 && c < 127 && pos < max_len - 1) {
            buf[pos++] = c; buf[pos] = 0;
            if (echo) vga_putchar(c);
        }
    }
}
