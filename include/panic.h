#pragma once
#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

void kpanic(const char* msg, const char* file, uint32_t line);
void kassert_fail(const char* expr, const char* file, uint32_t line);

#define PANIC(msg)   kpanic(msg, __FILE__, __LINE__)
#define ASSERT(expr) do { if (!(expr)) kassert_fail(#expr, __FILE__, __LINE__); } while(0)

#ifdef __cplusplus
}
#endif
