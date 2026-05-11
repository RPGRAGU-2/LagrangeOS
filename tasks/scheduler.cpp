// ============================================================
// Lagrange OS - Cooperative/Preemptive Scheduler
//
// Design: sched_tick() (called from timer IRQ) ONLY updates
// counters and sets a needs_reschedule flag. The actual
// ctx_switch() is only called from:
//   - sched_yield() — voluntary yield
//   - sched_sleep() — voluntary sleep
//
// This avoids the "ctx_switch inside IRQ handler" problem
// which corrupts the IRQ return stack.
//
// Preemption works because keyboard_getchar() uses pause-spin
// instead of hlt, so it periodically returns to the scheduler
// via the sched_yield() call in idle_task.
// ============================================================

#include "../include/scheduler.h"
#include "../include/memory.h"
#include "../include/kstring.h"
#include "../include/timer.h"
#include "../include/panic.h"

static task     tasks[MAX_TASKS];
static int      cur_idx          = 0;
static bool     sched_active     = false;
static volatile bool needs_resched = false;

// tick sample window
#define SAMPLE_TICKS 100
static uint32_t sample_ctr = 0;

// ── Slot allocation ──────────────────────────────────────────
static int find_free_slot() {
    for (int i = 1; i < MAX_TASKS; i++)
        if (tasks[i].state == TASK_DEAD) return i;
    return -1;
}

// ── Init ─────────────────────────────────────────────────────
void sched_init() {
    memset(tasks, 0, sizeof(tasks));

    tasks[0].id        = 0;
    strncpy(tasks[0].name, "kernel", TASK_NAME_LEN);
    tasks[0].state     = TASK_RUNNING;
    tasks[0].priority  = 1;
    tasks[0].quantum   = TASK_QUANTUM;
    tasks[0].is_kernel = true;
    tasks[0].mem_kb    = 256;

    cur_idx      = 0;
    sched_active = true;
}

// ── Task creation ─────────────────────────────────────────────
task* sched_create_task(const char* name, task_func_t fn, uint32_t prio, bool kernel) {
    if (!fn) return nullptr;
    int slot = find_free_slot();
    if (slot < 0) return nullptr;

    void* stk = kmalloc(TASK_STACK_SIZE);
    if (!stk) return nullptr;
    memset(stk, 0, TASK_STACK_SIZE);

    task* t       = &tasks[slot];
    memset(t, 0, sizeof(task));
    t->id         = (uint32_t)slot;
    strncpy(t->name, name ? name : "task", TASK_NAME_LEN);
    t->state      = TASK_READY;
    t->priority   = prio ? prio : 1;
    t->quantum    = TASK_QUANTUM;
    t->is_kernel  = kernel;
    t->stack_mem  = stk;
    t->stack_base = (uint32_t)stk;
    t->mem_kb     = TASK_STACK_SIZE / 1024;

    // Build initial stack for ctx_switch:
    // ctx_switch pushes: ebx, esi, edi, ebp  then saves esp
    // ctx_switch pops:   ebp, edi, esi, ebx  then ret
    // So initial frame (from top/low to bottom/high):
    //   [ebx=0] [esi=0] [edi=0] [ebp=0] [fn_addr]
    // We build it in push order: fn first (highest), then regs
    uint32_t* top = (uint32_t*)((uint8_t*)stk + TASK_STACK_SIZE);
    *(--top) = (uint32_t)fn;   // return address
    *(--top) = 0;               // ebp (popped last by ctx_switch)
    *(--top) = 0;               // edi
    *(--top) = 0;               // esi
    *(--top) = 0;               // ebx (popped first by ctx_switch)
    t->esp = (uint32_t)top;

    return t;
}

// ── Reap zombies ─────────────────────────────────────────────
static void reap() {
    for (int i = 1; i < MAX_TASKS; i++) {
        if (tasks[i].state == TASK_ZOMBIE) {
            if (tasks[i].stack_mem) { kfree(tasks[i].stack_mem); tasks[i].stack_mem = nullptr; }
            tasks[i].state = TASK_DEAD;
        }
    }
}

// ── Pick next ready task ─────────────────────────────────────
static int pick_next() {
    // Round-robin from cur_idx+1
    for (int i = 1; i <= MAX_TASKS; i++) {
        int idx = (cur_idx + i) % MAX_TASKS;
        if (tasks[idx].state == TASK_READY) return idx;
    }
    // Fall back to task 0 (kernel/shell) if nothing else is ready
    if (tasks[0].state == TASK_READY || tasks[0].state == TASK_RUNNING)
        return 0;
    return cur_idx;  // stay
}

// ── Context switch (only called from non-IRQ context) ────────
static void do_switch(int next) {
    if (next == cur_idx) {
        tasks[cur_idx].state  = TASK_RUNNING;
        tasks[cur_idx].quantum = TASK_QUANTUM;
        return;
    }
    int prev = cur_idx;
    if (tasks[prev].state == TASK_RUNNING) tasks[prev].state = TASK_READY;
    cur_idx = next;
    tasks[next].state  = TASK_RUNNING;
    tasks[next].quantum = TASK_QUANTUM;
    ctx_switch(&tasks[prev].esp, tasks[next].esp);
}

// ── sched_tick — safe to call from IRQ, NO ctx_switch ────────
void sched_tick() {
    if (!sched_active) return;

    sample_ctr++;
    if (tasks[cur_idx].state == TASK_RUNNING) tasks[cur_idx].ticks_total++;

    // Rolling CPU% every SAMPLE_TICKS
    if (sample_ctr >= SAMPLE_TICKS) {
        sample_ctr = 0;
        for (int i = 0; i < MAX_TASKS; i++) {
            if (tasks[i].state != TASK_DEAD) {
                tasks[i].cpu_percent = tasks[i].ticks_total;
                tasks[i].ticks_total = 0;
            }
        }
    }

    // Wake sleeping tasks
    uint32_t now = timer_get_ticks();
    for (int i = 0; i < MAX_TASKS; i++) {
        if (tasks[i].state == TASK_SLEEPING && now >= tasks[i].sleep_until)
            tasks[i].state = TASK_READY;
    }

    // Decrement quantum and flag if expired
    if (tasks[cur_idx].quantum > 0) tasks[cur_idx].quantum--;
    if (tasks[cur_idx].quantum == 0) needs_resched = true;
}

// ── sched_yield — voluntary, safe to ctx_switch ──────────────
void sched_yield() {
    if (!sched_active) return;
    needs_resched = false;
    reap();
    int next = pick_next();
    do_switch(next);
}

// ── sched_sleep ──────────────────────────────────────────────
void sched_sleep(uint32_t ms) {
    if (!ms) return;
    uint32_t ticks = (ms * TIMER_FREQ_HZ) / 1000;
    if (!ticks) ticks = 1;
    tasks[cur_idx].sleep_until = timer_get_ticks() + ticks;
    tasks[cur_idx].state       = TASK_SLEEPING;
    sched_yield();
}

// ── sched_exit / kill ─────────────────────────────────────────
void sched_exit(uint32_t code) {
    tasks[cur_idx].state     = TASK_ZOMBIE;
    tasks[cur_idx].exit_code = code;
    sched_yield();
}

void sched_kill(uint32_t id) {
    if (id == 0 || id >= MAX_TASKS) return;
    if (tasks[id].state == TASK_DEAD || tasks[id].state == TASK_ZOMBIE) return;
    if (tasks[id].stack_mem) { kfree(tasks[id].stack_mem); tasks[id].stack_mem = nullptr; }
    tasks[id].state = TASK_DEAD;
}

// ── Accessors ─────────────────────────────────────────────────
task*    sched_current()  { return &tasks[cur_idx]; }
bool     sched_started()  { return sched_active; }
bool     sched_needs_resched() { return needs_resched; }

task* sched_get(uint32_t id) {
    if (id >= MAX_TASKS || tasks[id].state == TASK_DEAD) return nullptr;
    return &tasks[id];
}

int sched_list(task** out, int max) {
    int n = 0;
    for (int i = 0; i < MAX_TASKS && n < max; i++)
        if (tasks[i].state != TASK_DEAD) out[n++] = &tasks[i];
    return n;
}

uint32_t sched_count() {
    uint32_t n = 0;
    for (int i = 0; i < MAX_TASKS; i++)
        if (tasks[i].state != TASK_DEAD) n++;
    return n;
}

// Legacy compatibility aliases
extern "C" {
task*    sched_get_current()             { return sched_current(); }
task*    sched_get_task(uint32_t id)     { return sched_get(id); }
int      sched_get_all(task** o, int m)  { return sched_list(o, m); }
uint32_t sched_get_task_count()          { return sched_count(); }
void     sched_kill_task(uint32_t id)    { sched_kill(id); }
}
