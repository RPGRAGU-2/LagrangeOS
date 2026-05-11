#pragma once
#include "types.h"

// ── Memory Map ───────────────────────────────────────────────
//  0x00000000 - 0x000FFFFF  1MB    BIOS/IVT/VGA ROM
//  0x00100000 - 0x001FFFFF  1MB    Kernel code+data
//  0x00200000 - 0x002FFFFF  1MB    Kernel BSS / stacks
//  0x00300000 - 0x003FFFFF  1MB    PMM bitmap + page tables
//  0x00400000 - 0x00BFFFFF  8MB    Kernel heap
//  0x00C00000 - 0x00FFFFFF  4MB    Kernel reserved
//  0x01000000 - 0x3FFFFFFF  ~1GB   User space (per-process)
//
// Physical pages: 4KB each.  PMM bitmap: 16KB → 512MB support.

#define PAGE_SIZE           4096
#define PAGE_PRESENT        0x001
#define PAGE_WRITE          0x002
#define PAGE_USER           0x004
#define PAGE_ACCESSED       0x020
#define PAGE_DIRTY          0x040

// Kernel heap: 8MB window starting at 4MB
#define HEAP_START          0x00400000
#define HEAP_MAX            0x00C00000   // 8MB
#define HEAP_MIN_SIZE       0x00010000   // 64KB initial commit

// User space: processes load here
#define USER_BASE           0x01000000   // 16MB
#define USER_STACK_TOP      0x3FFFF000   // near 1GB
#define USER_STACK_SIZE     0x00004000   // 16KB per user stack
#define USER_HEAP_BASE      0x02000000   // user heap start

// PMM: 16KB bitmap → 512MB / 4KB = 131072 frames
#define PMM_BITMAP_WORDS    4096         // 4096 × 32 = 131072 bits

// Multiboot info (passed from bootloader)
struct multiboot_info {
    uint32_t flags;
    uint32_t mem_lower;
    uint32_t mem_upper;
    uint32_t boot_device;
    uint32_t cmdline;
    uint32_t mods_count;
    uint32_t mods_addr;
    uint8_t  syms[16];
    uint32_t mmap_length;
    uint32_t mmap_addr;
    uint32_t drives_length;
    uint32_t drives_addr;
    uint32_t config_table;
    uint32_t boot_loader_name;
    uint32_t apm_table;
    uint32_t vbe_control_info;
    uint32_t vbe_mode_info;
    uint16_t vbe_mode;
    uint16_t vbe_interface_seg;
    uint16_t vbe_interface_off;
    uint16_t vbe_interface_len;
} PACKED;

// Heap block header (free-list allocator)
struct heap_block {
    uint32_t     magic;   // 0xCAFEBABE = in use, 0xDEADBEEF = free
    uint32_t     size;    // payload bytes (not including header)
    heap_block*  prev;
    heap_block*  next;
};
#define HEAP_MAGIC_USED  0xCAFEBABEu
#define HEAP_MAGIC_FREE  0xDEADBEEFu

#ifdef __cplusplus
extern "C" {
#endif

// ── PMM ─────────────────────────────────────────────────────
void     pmm_init(multiboot_info* mb);
uint32_t pmm_alloc_frame();
uint32_t pmm_alloc_frames(uint32_t count);  // contiguous
void     pmm_free_frame(uint32_t phys);
void     pmm_release_frames(uint32_t phys, uint32_t count);
uint32_t pmm_get_free_frames();
uint32_t pmm_get_total_frames();
uint32_t pmm_get_total_memory();  // KB
uint32_t pmm_get_used_memory();   // KB

// ── VMM / Paging ────────────────────────────────────────────
void     vmm_init();
void     vmm_map_page(uint32_t virt, uint32_t phys, uint32_t flags);
void     vmm_unmap_page(uint32_t virt);
uint32_t vmm_get_phys(uint32_t virt);
bool     vmm_is_mapped(uint32_t virt);
void     vmm_switch_dir(uint32_t* page_dir_phys);
uint32_t* vmm_create_user_dir();
void     vmm_destroy_user_dir(uint32_t* dir);
uint32_t* vmm_get_kernel_dir();

// ── Kernel Heap ─────────────────────────────────────────────
void     heap_init();
void*    kmalloc(uint32_t size);
void*    kcalloc(uint32_t n, uint32_t size);
void*    krealloc(void* ptr, uint32_t size);
void     kfree(void* ptr);
uint32_t heap_used();
uint32_t heap_free_space();
bool     heap_validate();         // walk and verify magic numbers

// ── User memory ─────────────────────────────────────────────
void*    umalloc(uint32_t size);  // allocate in current user space
void     ufree(void* ptr);

// ── ASM stubs ───────────────────────────────────────────────
extern void load_page_dir(uint32_t* dir);
extern void enable_paging();
extern void disable_paging();
extern void flush_tlb_entry(uint32_t virt);
extern void flush_tlb();
extern uint32_t get_cr2();
extern uint32_t get_cr3();

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
void* operator new(size_t size);
void* operator new[](size_t size);
void  operator delete(void* p) noexcept;
void  operator delete[](void* p) noexcept;
void  operator delete(void* p, size_t) noexcept;
void  operator delete[](void* p, size_t) noexcept;
#endif
