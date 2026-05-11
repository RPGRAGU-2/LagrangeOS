// ============================================================
// Lagrange OS - IDT and Interrupt Handling
// ============================================================

#include "../include/idt.h"
#include "../include/vga.h"
#include "../include/kstring.h"
#include "../include/panic.h"

static struct idt_entry idt[256];
static struct idt_ptr   idt_p;

static isr_t isr_handlers[32];
static isr_t irq_handlers[16];

static const char* exception_names[] = {
    "Division By Zero",       "Debug",                  "NMI",
    "Breakpoint",             "Overflow",               "Bound Range Exceeded",
    "Invalid Opcode",         "Device Not Available",   "Double Fault",
    "Coprocessor Overrun",    "Invalid TSS",            "Segment Not Present",
    "Stack Fault",            "General Protection Fault","Page Fault",
    "Reserved",               "x87 FPU Error",          "Alignment Check",
    "Machine Check",          "SIMD Float Exception",   "Virtualization Exception",
    "Reserved","Reserved","Reserved","Reserved","Reserved","Reserved","Reserved",
    "Reserved","Reserved",    "Security Exception",      "Reserved"
};

static void idt_set_gate(uint8_t num, uint32_t base, uint16_t sel, uint8_t flags) {
    idt[num].base_low  = base & 0xFFFF;
    idt[num].base_high = (base >> 16) & 0xFFFF;
    idt[num].selector  = sel;
    idt[num].zero      = 0;
    idt[num].flags     = flags;
}

void idt_init() {
    idt_p.limit = sizeof(idt) - 1;
    idt_p.base  = (uint32_t)&idt;

    memset(&idt, 0, sizeof(idt));
    memset(isr_handlers, 0, sizeof(isr_handlers));
    memset(irq_handlers, 0, sizeof(irq_handlers));

    // Remap PIC
    outb(0x20, 0x11); outb(0xA0, 0x11);  // ICW1: init
    outb(0x21, 0x20); outb(0xA1, 0x28);  // ICW2: vector offsets
    outb(0x21, 0x04); outb(0xA1, 0x02);  // ICW3: cascade
    outb(0x21, 0x01); outb(0xA1, 0x01);  // ICW4: 8086 mode
    outb(0x21, 0x00); outb(0xA1, 0x00);  // Unmask all IRQs

    // Install exception gates
    idt_set_gate(0,  (uint32_t)isr0,  0x08, 0x8E);
    idt_set_gate(1,  (uint32_t)isr1,  0x08, 0x8E);
    idt_set_gate(2,  (uint32_t)isr2,  0x08, 0x8E);
    idt_set_gate(3,  (uint32_t)isr3,  0x08, 0x8E);
    idt_set_gate(4,  (uint32_t)isr4,  0x08, 0x8E);
    idt_set_gate(5,  (uint32_t)isr5,  0x08, 0x8E);
    idt_set_gate(6,  (uint32_t)isr6,  0x08, 0x8E);
    idt_set_gate(7,  (uint32_t)isr7,  0x08, 0x8E);
    idt_set_gate(8,  (uint32_t)isr8,  0x08, 0x8E);
    idt_set_gate(9,  (uint32_t)isr9,  0x08, 0x8E);
    idt_set_gate(10, (uint32_t)isr10, 0x08, 0x8E);
    idt_set_gate(11, (uint32_t)isr11, 0x08, 0x8E);
    idt_set_gate(12, (uint32_t)isr12, 0x08, 0x8E);
    idt_set_gate(13, (uint32_t)isr13, 0x08, 0x8E);
    idt_set_gate(14, (uint32_t)isr14, 0x08, 0x8E);
    idt_set_gate(15, (uint32_t)isr15, 0x08, 0x8E);
    idt_set_gate(16, (uint32_t)isr16, 0x08, 0x8E);
    idt_set_gate(17, (uint32_t)isr17, 0x08, 0x8E);
    idt_set_gate(18, (uint32_t)isr18, 0x08, 0x8E);
    idt_set_gate(19, (uint32_t)isr19, 0x08, 0x8E);
    idt_set_gate(20, (uint32_t)isr20, 0x08, 0x8E);
    idt_set_gate(21, (uint32_t)isr21, 0x08, 0x8E);
    idt_set_gate(22, (uint32_t)isr22, 0x08, 0x8E);
    idt_set_gate(23, (uint32_t)isr23, 0x08, 0x8E);
    idt_set_gate(24, (uint32_t)isr24, 0x08, 0x8E);
    idt_set_gate(25, (uint32_t)isr25, 0x08, 0x8E);
    idt_set_gate(26, (uint32_t)isr26, 0x08, 0x8E);
    idt_set_gate(27, (uint32_t)isr27, 0x08, 0x8E);
    idt_set_gate(28, (uint32_t)isr28, 0x08, 0x8E);
    idt_set_gate(29, (uint32_t)isr29, 0x08, 0x8E);
    idt_set_gate(30, (uint32_t)isr30, 0x08, 0x8E);
    idt_set_gate(31, (uint32_t)isr31, 0x08, 0x8E);

    // IRQ gates (remapped to 32-47)
    idt_set_gate(32, (uint32_t)irq0,  0x08, 0x8E);
    idt_set_gate(33, (uint32_t)irq1,  0x08, 0x8E);
    idt_set_gate(34, (uint32_t)irq2,  0x08, 0x8E);
    idt_set_gate(35, (uint32_t)irq3,  0x08, 0x8E);
    idt_set_gate(36, (uint32_t)irq4,  0x08, 0x8E);
    idt_set_gate(37, (uint32_t)irq5,  0x08, 0x8E);
    idt_set_gate(38, (uint32_t)irq6,  0x08, 0x8E);
    idt_set_gate(39, (uint32_t)irq7,  0x08, 0x8E);
    idt_set_gate(40, (uint32_t)irq8,  0x08, 0x8E);
    idt_set_gate(41, (uint32_t)irq9,  0x08, 0x8E);
    idt_set_gate(42, (uint32_t)irq10, 0x08, 0x8E);
    idt_set_gate(43, (uint32_t)irq11, 0x08, 0x8E);
    idt_set_gate(44, (uint32_t)irq12, 0x08, 0x8E);
    idt_set_gate(45, (uint32_t)irq13, 0x08, 0x8E);
    idt_set_gate(46, (uint32_t)irq14, 0x08, 0x8E);
    idt_set_gate(47, (uint32_t)irq15, 0x08, 0x8E);

    idt_flush((uint32_t)&idt_p);
}

void idt_register_handler(uint8_t n, isr_t handler) {
    if (n < 32) isr_handlers[n] = handler;
}

void irq_register_handler(uint8_t n, isr_t handler) {
    if (n < 16) irq_handlers[n] = handler;
}

extern "C" void isr_handler(struct registers* r) {
    if (r->int_no < 32) {
        if (isr_handlers[r->int_no]) {
            isr_handlers[r->int_no](r);
            return;
        }
        // Unhandled exception - show BSOD-style screen
        uint8_t attr = vga_attr(VGA_WHITE, VGA_RED);
        vga_clear_color(attr);
        vga_set_color(VGA_WHITE, VGA_RED);
        vga_set_cursor(0, 0);
        vga_draw_box(10, 5, 60, 14, attr);
        vga_puts_at(" LAGRANGE OS - KERNEL EXCEPTION ", attr, 24, 5);
        char buf[128];
        snprintf(buf, sizeof(buf), "Exception #%02u: %s",
            (unsigned)r->int_no,
            r->int_no < 32 ? exception_names[r->int_no] : "Unknown");
        vga_puts_at(buf, attr, 12, 7);
        snprintf(buf, sizeof(buf), "Error Code : 0x%08X", (unsigned)r->err_code);
        vga_puts_at(buf, attr, 12, 8);
        snprintf(buf, sizeof(buf), "EIP        : 0x%08X", (unsigned)r->eip);
        vga_puts_at(buf, attr, 12, 9);
        snprintf(buf, sizeof(buf), "CS         : 0x%04X", (unsigned)r->cs);
        vga_puts_at(buf, attr, 12, 10);
        snprintf(buf, sizeof(buf), "EFLAGS     : 0x%08X", (unsigned)r->eflags);
        vga_puts_at(buf, attr, 12, 11);
        snprintf(buf, sizeof(buf), "EAX=%08X EBX=%08X ECX=%08X EDX=%08X",
            (unsigned)r->eax,(unsigned)r->ebx,(unsigned)r->ecx,(unsigned)r->edx);
        vga_puts_at(buf, attr, 12, 12);
        vga_puts_at("System halted. Please reset your computer.", attr, 19, 15);
        __asm__ volatile("cli; hlt");
    }
}

extern "C" void irq_handler(struct registers* r) {
    uint8_t irq_num = r->int_no - 32;

    // EOI
    if (irq_num >= 8) outb(0xA0, 0x20);
    outb(0x20, 0x20);

    if (irq_handlers[irq_num])
        irq_handlers[irq_num](r);
}
