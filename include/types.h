#pragma once

// Lagrange OS - Core Types
// Minimal type definitions for kernel use

typedef unsigned char      uint8_t;
typedef unsigned short     uint16_t;
typedef unsigned int       uint32_t;
typedef unsigned long long uint64_t;

typedef signed char        int8_t;
typedef signed short       int16_t;
typedef signed int         int32_t;
typedef signed long long   int64_t;

typedef uint32_t size_t;
typedef int32_t  ssize_t;
typedef uint32_t uintptr_t;
typedef int32_t  ptrdiff_t;

#ifndef __cplusplus
typedef uint8_t  bool;
#define true  1
#define false 0
#endif
#ifdef __cplusplus
#define NULL  nullptr
#else
#define NULL  ((void*)0)
#endif

// Compiler attributes
#define PACKED      __attribute__((packed))
#define ALIGNED(x)  __attribute__((aligned(x)))
#define NORETURN    __attribute__((noreturn))
#define INLINE      __attribute__((always_inline)) inline
#define NAKED       __attribute__((naked))

// Utility macros
#define ARRAY_SIZE(x)   (sizeof(x) / sizeof((x)[0]))
#define MIN(a, b)       ((a) < (b) ? (a) : (b))
#define MAX(a, b)       ((a) > (b) ? (a) : (b))
#define ALIGN_UP(x, a)  (((x) + (a) - 1) & ~((a) - 1))
#define ALIGN_DOWN(x,a) ((x) & ~((a) - 1))

// Bit manipulation
#define BIT(n)          (1U << (n))
#define SET_BIT(v,n)    ((v) |= BIT(n))
#define CLR_BIT(v,n)    ((v) &= ~BIT(n))
#define TST_BIT(v,n)    (!!((v) & BIT(n)))

// Port I/O
static INLINE uint8_t inb(uint16_t port) {
    uint8_t val;
    __asm__ volatile("inb %1, %0" : "=a"(val) : "dN"(port));
    return val;
}

static INLINE void outb(uint16_t port, uint8_t val) {
    __asm__ volatile("outb %1, %0" :: "dN"(port), "a"(val));
}

static INLINE uint16_t inw(uint16_t port) {
    uint16_t val;
    __asm__ volatile("inw %1, %0" : "=a"(val) : "dN"(port));
    return val;
}

static INLINE void outw(uint16_t port, uint16_t val) {
    __asm__ volatile("outw %1, %0" :: "dN"(port), "a"(val));
}

static INLINE void io_wait() {
    outb(0x80, 0);
}

static INLINE void cli() { __asm__ volatile("cli"); }
static INLINE void sti() { __asm__ volatile("sti"); }
static INLINE void hlt() { __asm__ volatile("hlt"); }

static INLINE uint32_t read_cr0() {
    uint32_t val;
    __asm__ volatile("mov %%cr0, %0" : "=r"(val));
    return val;
}

// Memory barrier
#define barrier() __asm__ volatile("" ::: "memory")
