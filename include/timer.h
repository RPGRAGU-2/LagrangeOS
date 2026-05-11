#pragma once
#include "types.h"

#define PIT_FREQUENCY   1193180  // Hz
#define TIMER_FREQ_HZ   100      // ticks per second

#ifdef __cplusplus
extern "C" {
#endif

void     timer_init(uint32_t freq);
uint32_t timer_get_ticks();
uint32_t timer_get_seconds();
uint32_t timer_get_uptime();
void     timer_sleep(uint32_t ms);
void     timer_sleep_ticks(uint32_t ticks);

// Callback registration
typedef void (*timer_callback_t)(uint32_t ticks);
void timer_register_callback(timer_callback_t cb);

#ifdef __cplusplus
}
#endif
