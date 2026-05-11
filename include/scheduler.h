#pragma once
#include "types.h"

#define MAX_TASKS         16
#define TASK_STACK_SIZE   4096    // 4KB kernel stack per task (was 8KB)
#define TASK_NAME_LEN     32
#define TASK_QUANTUM      10      // timer ticks before preemption

// Privilege levels
#define PRIV_KERNEL  0
#define PRIV_USER    3

enum task_state {
    TASK_DEAD     = 0,
    TASK_RUNNING  = 1,
    TASK_READY    = 2,
    TASK_BLOCKED  = 3,
    TASK_SLEEPING = 4,
    TASK_ZOMBIE   = 5,    // exited, waiting for parent to reap
};

// Saved CPU context for context switch (matches isr_stubs pusha order)
struct cpu_context {
    uint32_t ds;
    uint32_t edi, esi, ebp, esp_dummy, ebx, edx, ecx, eax;
    uint32_t eip, cs, eflags, useresp, ss;
};

struct task {
    uint32_t    id;
    char        name[TASK_NAME_LEN];
    task_state  state;
    uint32_t    esp;          // saved kernel stack pointer
    uint32_t    stack_base;   // bottom of kernel stack
    void*       stack_mem;    // heap ptr to free on death
    uint32_t    priority;
    uint32_t    quantum;      // ticks remaining in time slice
    uint32_t    ticks_total;  // all time used
    uint32_t    sleep_until;  // wake tick
    uint32_t    cpu_percent;  // rolling 0-100
    uint32_t    mem_kb;
    uint32_t    exit_code;
    bool        is_kernel;
    uint32_t*   page_dir;     // nullptr = use kernel dir
};

typedef void (*task_func_t)();

#ifdef __cplusplus
extern "C" {
#endif

void     sched_init();
task*    sched_create_task(const char* name, task_func_t fn, uint32_t prio, bool kernel);
void     sched_exit(uint32_t code);      // current task exits
void     sched_kill(uint32_t id);
void     sched_yield();
void     sched_sleep(uint32_t ms);
void     sched_tick();                   // called from timer IRQ
task*    sched_current();
task*    sched_get(uint32_t id);
int      sched_list(task** out, int max);
uint32_t sched_count();
bool     sched_started();
bool     sched_needs_resched();
void     sched_exit(uint32_t code);

// Context switch (ASM)
extern void ctx_switch(uint32_t* old_esp, uint32_t new_esp);

#ifdef __cplusplus
}
#endif

// Legacy compatibility aliases
#ifdef __cplusplus
extern "C" {
#endif
task*    sched_get_current();
task*    sched_get_task(uint32_t id);
int      sched_get_all(task** out, int max);
uint32_t sched_get_task_count();
void     sched_kill_task(uint32_t id);
#ifdef __cplusplus
}
#endif
