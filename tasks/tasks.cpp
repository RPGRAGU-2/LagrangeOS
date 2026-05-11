// ============================================================
// Lagrange OS - Background Tasks
// idle_task: yields continuously, redraws task manager bar
// monitor_task: periodic stats update
// ============================================================

#include "../include/scheduler.h"
#include "../include/timer.h"
#include "../include/vga.h"
#include "../include/memory.h"
#include "../include/kstring.h"

// ── Theme ────────────────────────────────────────────────────
#define TM_TITLE  vga_attr(VGA_WHITE,      VGA_BLUE)
#define TM_HDR    vga_attr(VGA_BLUE,       VGA_WHITE)
#define TM_ROW    vga_attr(VGA_BLUE,       VGA_LIGHT_GREY)
#define TM_RUN    vga_attr(VGA_GREEN,      VGA_LIGHT_GREY)
#define TM_SLP    vga_attr(VGA_BROWN,      VGA_LIGHT_GREY)

static uint16_t          tm_save[VGA_WIDTH * 3];
static volatile uint32_t tm_last_tick = 0;

// ── VGA spinlock (prevents task-manager / shell VGA races) ───
// On a single-core VM this is purely for cooperative safety.
static volatile int vga_tm_lock = 0;
static inline void tm_lock()   { while (__sync_lock_test_and_set(&vga_tm_lock, 1)) __asm__ volatile("pause"); }
static inline void tm_unlock() { __sync_lock_release(&vga_tm_lock); }

static void fmt_mem(uint32_t kb, char* b) {
    if (kb >= 1024) snprintf(b, 12, "%uMB", kb/1024);
    else            snprintf(b, 12, "%uKB", kb);
}

static void taskman_draw() {
    tm_lock();

    // Save rows 20-22 (3 rows)
    uint16_t* vmem = (uint16_t*)0xB8000;
    for (int i = 0; i < VGA_WIDTH*3; i++)
        tm_save[i] = vmem[20*VGA_WIDTH + i];

    int base = 20;
    uint32_t up  = timer_get_uptime();
    uint32_t tot = pmm_get_total_memory();
    uint32_t use = pmm_get_used_memory();

    // Title bar
    vga_fill_rect(0, base, VGA_WIDTH, 1, TM_TITLE);
    char h[VGA_WIDTH+1];
    snprintf(h, sizeof(h),
        "  \xDB Task Manager | Tasks:%-2u | RAM:%uKB/%uKB | Up:%02u:%02u:%02u",
        (unsigned)sched_count(),
        (unsigned)use, (unsigned)tot,
        (unsigned)(up/3600),(unsigned)((up%3600)/60),(unsigned)(up%60));
    vga_puts_at(h, TM_TITLE, 0, base);

    // Column header
    vga_fill_rect(0, base+1, VGA_WIDTH, 1, TM_HDR);
    vga_puts_at("  PID  NAME              STATE      CPU%  MEMORY   PRIO", TM_HDR, 0, base+1);

    // Task rows (1 row only - compact)
    task* list[MAX_TASKS];
    int n = sched_list(list, MAX_TASKS);
    for (int i = 0; i < 1; i++) {
        int row = base + 2;
        vga_fill_rect(0, row, VGA_WIDTH, 1, TM_ROW);
        if (i < n) {
            task* t = list[i];
            const char* st =
                t->state == TASK_RUNNING  ? "RUNNING " :
                t->state == TASK_READY    ? "READY   " :
                t->state == TASK_SLEEPING ? "SLEEP   " : "BLOCKED ";
            char mem[12]; fmt_mem(t->mem_kb, mem);
            char buf[80];
            snprintf(buf, sizeof(buf),
                "  %-4u  %-16s  %-9s  %-5u %-8s %u",
                (unsigned)t->id, t->name, st,
                (unsigned)t->cpu_percent, mem, (unsigned)t->priority);
            uint8_t a = (t->state == TASK_RUNNING)  ? TM_RUN :
                        (t->state == TASK_SLEEPING) ? TM_SLP : TM_ROW;
            vga_puts_at(buf, a, 0, row);
        }
    }

    tm_unlock();
}

static void taskman_restore() {
    uint16_t* vmem = (uint16_t*)0xB8000;
    for (int i = 0; i < VGA_WIDTH*3; i++)
        vmem[20*VGA_WIDTH + i] = tm_save[i];
}

// ── idle_task ─────────────────────────────────────────────────
// Runs when no other task needs CPU.
// Redraws task-manager overlay every ~500ms.
// Must call sched_yield() continuously so other tasks get CPU.
void idle_task() {
    while (true) {
        uint32_t now = timer_get_ticks();
        if (now - tm_last_tick >= 50) {
            tm_last_tick = now;
            task* kt = sched_get(0);
            if (kt) kt->mem_kb = pmm_get_used_memory();
            taskman_draw();
        }
        sched_yield();
    }
}

// ── monitor_task ─────────────────────────────────────────────
// Lightweight periodic stats updater.
void monitor_task() {
    while (true) {
        task* self = sched_current();
        if (self) self->mem_kb = 4;
        sched_sleep(2000);
    }
}

extern "C" {

void tasks_init() {
    sched_create_task("idle",    idle_task,    0, true);
    sched_create_task("monitor", monitor_task, 1, true);
}

void taskman_toggle() {
    static bool visible = false;
    if (visible) { taskman_restore(); visible = false; }
    else         { taskman_draw();    visible = true;  }
}

} // extern "C"
