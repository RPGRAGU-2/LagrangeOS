// ============================================================
// Lagrange OS - GDT Setup
// 5 segments: null, kernel code, kernel data, user code, user data + TSS
// ============================================================

#include "../include/gdt.h"
#include "../include/kstring.h"

#define GDT_ENTRIES 6

static struct gdt_entry gdt[GDT_ENTRIES];
static struct gdt_ptr   gdt_p;
static struct tss_entry tss;

static void gdt_set_entry(int i, uint32_t base, uint32_t limit, uint8_t access, uint8_t gran) {
    gdt[i].base_low    = (base & 0xFFFF);
    gdt[i].base_middle = (base >> 16) & 0xFF;
    gdt[i].base_high   = (base >> 24) & 0xFF;
    gdt[i].limit_low   = (limit & 0xFFFF);
    gdt[i].granularity = ((limit >> 16) & 0x0F) | (gran & 0xF0);
    gdt[i].access      = access;
}

static void tss_write(int32_t num, uint16_t ss0, uint32_t esp0) {
    uint32_t base  = (uint32_t)&tss;
    uint32_t limit = base + sizeof(tss);
    gdt_set_entry(num, base, limit, 0xE9, 0x00);
    memset(&tss, 0, sizeof(tss));
    tss.ss0  = ss0;
    tss.esp0 = esp0;
    tss.cs   = 0x0B;
    tss.ss = tss.ds = tss.es = tss.fs = tss.gs = 0x13;
    tss.iomap_base = sizeof(tss);
}

void gdt_init() {
    gdt_p.limit = sizeof(gdt) - 1;
    gdt_p.base  = (uint32_t)&gdt;

    gdt_set_entry(0, 0, 0,          0,    0);         // Null
    gdt_set_entry(1, 0, 0xFFFFFFFF, 0x9A, 0xCF);      // Kernel code
    gdt_set_entry(2, 0, 0xFFFFFFFF, 0x92, 0xCF);      // Kernel data
    gdt_set_entry(3, 0, 0xFFFFFFFF, 0xFA, 0xCF);      // User code
    gdt_set_entry(4, 0, 0xFFFFFFFF, 0xF2, 0xCF);      // User data
    tss_write(5, 0x10, 0x0);                           // TSS

    gdt_flush((uint32_t)&gdt_p);
    tss_flush();
}

void gdt_set_kernel_stack(uint32_t stack) {
    tss.esp0 = stack;
}
