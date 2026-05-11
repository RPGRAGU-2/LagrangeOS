// ============================================================
// Lagrange OS - PIT Timer Driver (IRQ0)
// IMPORTANT: sched_tick() is called here but ctx_switch must
// NOT be called from inside the IRQ handler. Instead we set
// a "needs_reschedule" flag and let the scheduler switch
// cooperatively at the next yield/sleep boundary.
// ============================================================

#include "../include/timer.h"
#include "../include/idt.h"
#include "../include/scheduler.h"

#define PIT_CMD   0x43
#define PIT_CH0   0x40

static volatile uint32_t ticks = 0;
static uint32_t           timer_freq_hz = TIMER_FREQ_HZ;
static timer_callback_t   user_cb = nullptr;

static void timer_irq(struct registers* r) {
    (void)r;
    ticks++;

    // Safe to call: sched_tick only updates counters, wakes sleeping tasks,
    // and sets needs_reschedule flag. It does NOT call ctx_switch from here.
    sched_tick();

    if (user_cb) user_cb(ticks);
}

void timer_init(uint32_t freq) {
    timer_freq_hz = freq;
    uint32_t div = PIT_FREQUENCY / freq;
    outb(PIT_CMD, 0x36);
    outb(PIT_CH0, (uint8_t)(div & 0xFF));
    outb(PIT_CH0, (uint8_t)(div >> 8));
    irq_register_handler(0, timer_irq);
}

uint32_t timer_get_ticks()   { return ticks; }
uint32_t timer_get_seconds() { return ticks / timer_freq_hz; }
uint32_t timer_get_uptime()  { return ticks / timer_freq_hz; }

void timer_sleep(uint32_t ms) {
    uint32_t end = ticks + (ms * timer_freq_hz) / 1000;
    // Use pause-based spin instead of hlt to avoid scheduler interaction
    while (ticks < end) {
        __asm__ volatile("pause");
    }
}

void timer_sleep_ticks(uint32_t t) {
    uint32_t end = ticks + t;
    while (ticks < end) {
        __asm__ volatile("pause");
    }
}

void timer_register_callback(timer_callback_t cb) { user_cb = cb; }
