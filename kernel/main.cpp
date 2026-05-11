// ============================================================
// Lagrange OS v1.2 - Kernel Main Entry
// FIXED boot order: ATA + LagFS mount BEFORE vfs_init()
// so disk files are loaded into VFS on every boot.
// ============================================================
#include "include/types.h"
#include "include/vga.h"
#include "include/gdt.h"
#include "include/idt.h"
#include "include/memory.h"
#include "include/timer.h"
#include "include/keyboard.h"
#include "include/scheduler.h"
#include "include/vfs.h"
#include "include/shell.h"
#include "include/kstring.h"
#include "include/panic.h"
#include "include/ata.h"
#include "include/lagfs.h"
#include "include/wm.h"

#define MULTIBOOT_MAGIC 0x2BADB002
extern "C" void tasks_init();

#define BOOT_TITLE  vga_attr(VGA_WHITE,      VGA_BLUE)
#define BOOT_BODY   vga_attr(VGA_BLUE,       VGA_LIGHT_GREY)
#define BOOT_OK     vga_attr(VGA_GREEN,      VGA_LIGHT_GREY)
#define BOOT_PEND   vga_attr(VGA_DARK_GREY,  VGA_LIGHT_GREY)
#define BOOT_ACT    vga_attr(VGA_BROWN,      VGA_LIGHT_GREY)

static void io_delay(uint32_t n){
    for(uint32_t i=0;i<n;i++){outb(0x80,0);outb(0x80,0);}
}

static const char* STEPS[] = {
    "GDT  : Segment descriptors",
    "IDT  : Interrupts + PIC remap",
    "MEM  : Physical memory manager",
    "VMM  : Paging (4KB pages)",
    "HEAP : Kernel heap allocator",
    "IRQ  : Exception handlers",
    "PIT  : Timer 100Hz",
    "KB   : PS/2 keyboard",
    "SCHED: Task scheduler",
    "ATA  : Disk controller",        // step 9  - BEFORE vfs_init
    "FS   : LagFS auto-mount",       // step 10 - BEFORE vfs_init
    "VFS  : Virtual filesystem",     // step 11 - AFTER disk mounted
    "SHELL: Command interpreter",    // step 12
};
static const int NSTEPS = 13;

static void draw_boot(int step){
    vga_fill_rect(0,0,VGA_WIDTH,VGA_HEIGHT,BOOT_BODY);
    vga_fill_rect(0,0,VGA_WIDTH,1,BOOT_TITLE);
    vga_puts_at("  TENXOR v1.0  |  LAGRANGE OS v1.2  |  x86 Protected Mode  ",BOOT_TITLE,0,0);
    vga_draw_box(5,1,70,8,BOOT_BODY);
    uint8_t la=vga_attr(VGA_BLUE,VGA_LIGHT_GREY);
    vga_puts_at(" _                                          ",la,6,2);
    vga_puts_at("| |    __ _  __ _ _ __ __ _ _ __   __ _  ___",la,6,3);
    vga_puts_at("| |   / _`|/ _`| '__/ _`| '_ \\ / _`/ _ \\",la,6,4);
    vga_puts_at("| |__| (_| | (_| | | | (_| | | | | (_| |  __/",la,6,5);
    vga_puts_at("|_____\\__,_|\\__,_|_|  \\__,_|_| |_|\\__, |\\___|",la,6,6);
    vga_puts_at("                                     |___/     ",la,6,7);
    vga_draw_box(5,9,70,NSTEPS+2,BOOT_BODY);
    for(int i=0;i<NSTEPS;i++){
        int row=10+i; char buf[72];
        if(i<step){snprintf(buf,sizeof(buf),"  [  OK  ]  %s",STEPS[i]);vga_puts_at(buf,BOOT_OK,6,row);}
        else if(i==step){snprintf(buf,sizeof(buf),"  [ INIT ]  %s",STEPS[i]);vga_puts_at(buf,BOOT_ACT,6,row);}
        else{snprintf(buf,sizeof(buf),"  [      ]  %s",STEPS[i]);vga_puts_at(buf,BOOT_PEND,6,row);}
    }
    int bar_row=10+NSTEPS;
    int filled=step*60/NSTEPS;
    vga_putchar_at('[',BOOT_BODY,6,bar_row);
    for(int c=0;c<60;c++){
        uint8_t a=(c<filled)?vga_attr(VGA_WHITE,VGA_BLUE):vga_attr(VGA_DARK_GREY,VGA_LIGHT_GREY);
        vga_putchar_at(c<filled?'\xDB':'\xB0',a,7+c,bar_row);
    }
    char pct[8];snprintf(pct,sizeof(pct),"] %d%%",step*100/NSTEPS);
    vga_puts_at(pct,BOOT_BODY,67,bar_row);
    vga_set_cursor(0,bar_row);
}

// Exception handlers
static void pgf_hdl(struct registers* r){
    uint32_t cr2;__asm__ volatile("mov %%cr2,%0":"=r"(cr2));
    char b[80];snprintf(b,sizeof(b),"Page Fault @ 0x%08X err=%u eip=0x%08X",(unsigned)cr2,(unsigned)r->err_code,(unsigned)r->eip);
    kpanic(b,"vmm",0);
}
static void gpf_hdl(struct registers* r){char b[64];snprintf(b,sizeof(b),"GPF err=0x%X eip=0x%08X",(unsigned)r->err_code,(unsigned)r->eip);kpanic(b,"cpu/gpf",0);}
static void div0_hdl(struct registers* r){char b[48];snprintf(b,sizeof(b),"Div by Zero eip=0x%08X",(unsigned)r->eip);kpanic(b,"cpu",0);}
static void df_hdl(struct registers*){kpanic("Double Fault","cpu",0);}
static void ud_hdl(struct registers* r){char b[48];snprintf(b,sizeof(b),"Invalid Opcode eip=0x%08X",(unsigned)r->eip);kpanic(b,"cpu",0);}

extern "C" void kernel_main(uint32_t magic, multiboot_info* mboot){
    vga_init();
    if(magic!=MULTIBOOT_MAGIC||!mboot){
        vga_clear();vga_set_color(VGA_RED,VGA_LIGHT_GREY);
        vga_puts("TENXOR: Bad multiboot. Use GRUB2.\n");
        __asm__ volatile("cli;hlt");while(1);
    }
    draw_boot(0);

    // 1-2: CPU tables
    gdt_init();          draw_boot(1); io_delay(200);
    idt_init();          draw_boot(2); io_delay(200);

    // 3-5: Memory
    pmm_init(mboot);     draw_boot(3); io_delay(100);
    vmm_init();          draw_boot(4); io_delay(100);
    heap_init();         draw_boot(5); io_delay(100);

    // 6: Exception handlers (before STI)
    idt_register_handler(0,div0_hdl);
    idt_register_handler(6,ud_hdl);
    idt_register_handler(8,df_hdl);
    idt_register_handler(13,gpf_hdl);
    idt_register_handler(14,pgf_hdl);
    draw_boot(6); io_delay(100);

    // 7-8: Drivers
    sti();
    timer_init(TIMER_FREQ_HZ);  draw_boot(7); io_delay(100);
    keyboard_init();             draw_boot(8); io_delay(100);

    // 9: Scheduler
    sched_init();                draw_boot(9); io_delay(100);

    // ── CRITICAL FIX: ATA + LagFS BEFORE vfs_init ────────────
    // 10: ATA disk detection
    bool disk_ok = ata_init();
    draw_boot(10); io_delay(200);

    // 11: LagFS auto-mount
    // Try to mount existing LagFS on any drive.
    // If found: will be loaded into VFS in step 11.
    // If not found but disk present: auto-format with label "LAGRANGE".
    bool fs_ok = false;
    if(disk_ok){
        for(int d=0;d<2&&!fs_ok;d++){
            if(!ata_drive_present(d)) continue;
            if(lagfs_mount(d)){
                fs_ok=true;
            } else {
                // Auto-format blank disk
                if(lagfs_format(d,"LAGRANGE")){
                    fs_ok=lagfs_mount(d);
                }
            }
        }
    }
    draw_boot(11); io_delay(200);

    // 12: VFS init - NOW disk is already mounted, so load_disk_dir() works
    vfs_init();          draw_boot(12); io_delay(100);

    // 13: Background tasks + shell
    tasks_init();        draw_boot(13); io_delay(200);

    wm_init();
    wm_open(WIN_SHELL, "Shell");   // window 0 = main shell
    shell_init();
    vga_clear();
    vga_set_color(VGA_BLUE,VGA_LIGHT_GREY);
    shell_run();
    kpanic("Shell returned",__FILE__,__LINE__);
}
