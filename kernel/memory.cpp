// ============================================================
// Lagrange OS - Memory Management
// PMM (16KB bitmap) + VMM (2-level paging) + Kernel Heap
// RAM target: < 512MB supported, < 8MB kernel footprint
// ============================================================

#include "../include/memory.h"
#include "../include/kstring.h"
#include "../include/panic.h"
#include "../include/vga.h"

// ════════════════════════════════════════════════════════════
// PHYSICAL MEMORY MANAGER
// 16KB bitmap → 131072 frames → 512MB addressable
// ════════════════════════════════════════════════════════════

static uint32_t pmm_bitmap[PMM_BITMAP_WORDS];   // 16KB in BSS
static uint32_t pmm_total_frames = 0;
static uint32_t pmm_free_frames  = 0;
static uint32_t pmm_total_kb     = 0;
// First-fit search hint: skip fully-used words
static uint32_t pmm_first_free_word = 0;

static inline void pmm_set(uint32_t f) {
    pmm_bitmap[f>>5] |=  (1u << (f & 31));
}
static inline void pmm_clr(uint32_t f) {
    pmm_bitmap[f>>5] &= ~(1u << (f & 31));
}
static inline bool pmm_tst(uint32_t f) {
    return !!(pmm_bitmap[f>>5] & (1u << (f & 31)));
}

void pmm_init(multiboot_info* mb) {
    if (mb && (mb->flags & 1))
        pmm_total_kb = mb->mem_lower + mb->mem_upper;
    else
        pmm_total_kb = 32 * 1024;   // safe 32MB default

    pmm_total_frames = pmm_total_kb / 4;  // 4KB per frame
    if (pmm_total_frames > PMM_BITMAP_WORDS * 32)
        pmm_total_frames = PMM_BITMAP_WORDS * 32;

    // Mark everything used
    memset(pmm_bitmap, 0xFF, sizeof(pmm_bitmap));
    pmm_free_frames = 0;

    // Free everything from 4MB upward (kernel lives in 0-4MB)
    uint32_t free_start = 0x400000 >> 12;
    for (uint32_t f = free_start; f < pmm_total_frames; f++) {
        pmm_clr(f);
        pmm_free_frames++;
    }
    pmm_first_free_word = free_start >> 5;
}

uint32_t pmm_alloc_frame() {
    for (uint32_t i = pmm_first_free_word; i < PMM_BITMAP_WORDS; i++) {
        if (pmm_bitmap[i] == 0xFFFFFFFFu) continue;
        for (int b = 0; b < 32; b++) {
            if (!(pmm_bitmap[i] & (1u << b))) {
                uint32_t f = i * 32 + b;
                if (f >= pmm_total_frames) return 0;
                pmm_set(f);
                if (pmm_free_frames) pmm_free_frames--;
                pmm_first_free_word = i;
                return f << 12;   // physical address
            }
        }
    }
    return 0;  // OOM
}

uint32_t pmm_alloc_frames(uint32_t count) {
    if (count == 0) return 0;
    if (count == 1) return pmm_alloc_frame();
    // Find `count` contiguous free frames
    uint32_t run = 0, run_start = 0;
    for (uint32_t f = (pmm_first_free_word * 32); f < pmm_total_frames; f++) {
        if (!pmm_tst(f)) {
            if (run == 0) run_start = f;
            if (++run == count) {
                for (uint32_t j = 0; j < count; j++) pmm_set(run_start + j);
                pmm_free_frames -= count;
                return run_start << 12;
            }
        } else {
            run = 0;
        }
    }
    return 0;
}

void pmm_free_frame(uint32_t phys) {
    uint32_t f = phys >> 12;
    if (f >= pmm_total_frames) return;
    if (pmm_tst(f)) {
        pmm_clr(f);
        pmm_free_frames++;
        if ((f >> 5) < pmm_first_free_word)
            pmm_first_free_word = f >> 5;
    }
}

void pmm_release_frames(uint32_t phys, uint32_t count) {
    for (uint32_t i = 0; i < count; i++)
        pmm_free_frame(phys + (i << 12));
}

uint32_t pmm_get_free_frames()  { return pmm_free_frames; }
uint32_t pmm_get_total_frames() { return pmm_total_frames; }
uint32_t pmm_get_total_memory() { return pmm_total_kb; }
uint32_t pmm_get_used_memory()  {
    return ((pmm_total_frames - pmm_free_frames) << 12) >> 10;
}

// ════════════════════════════════════════════════════════════
// VMM  —  2-level paging (32-bit, 4KB pages)
// Kernel page directory lives at a known physical address.
// We keep the kernel identity-mapped in the bottom 4MB so
// the kernel can run without address translation surprises.
// User processes get their own page directory created on fork.
// ════════════════════════════════════════════════════════════

// Kernel page directory: 1024 × 4 bytes = 4KB, page-aligned
static uint32_t kernel_pgdir[1024] ALIGNED(4096);
// Kernel page table for 0-4MB (identity mapped)
static uint32_t kpt_low[1024]      ALIGNED(4096);
// Kernel page table for heap region 4MB-12MB
static uint32_t kpt_heap[2][1024]  ALIGNED(4096);

static bool paging_enabled = false;

// Inline helpers
static inline uint32_t* pt_virt(uint32_t* pgdir, uint32_t virt) {
    uint32_t pde = pgdir[virt >> 22];
    if (!(pde & PAGE_PRESENT)) return nullptr;
    return (uint32_t*)((pde & ~0xFFF));
}

void vmm_map_page(uint32_t virt, uint32_t phys, uint32_t flags) {
    uint32_t pdi = virt >> 22;
    uint32_t pti = (virt >> 12) & 0x3FF;
    uint32_t* pgdir = kernel_pgdir;   // always operate on kernel dir for now

    if (!(pgdir[pdi] & PAGE_PRESENT)) {
        uint32_t pt_phys = pmm_alloc_frame();
        if (!pt_phys) { PANIC("vmm_map_page: OOM"); return; }
        memset((void*)pt_phys, 0, PAGE_SIZE);
        pgdir[pdi] = pt_phys | PAGE_PRESENT | PAGE_WRITE | (flags & PAGE_USER);
    }
    uint32_t* pt = (uint32_t*)(pgdir[pdi] & ~0xFFFu);
    pt[pti] = (phys & ~0xFFFu) | (flags | PAGE_PRESENT);
    flush_tlb();
}

void vmm_unmap_page(uint32_t virt) {
    uint32_t pdi = virt >> 22;
    uint32_t pti = (virt >> 12) & 0x3FF;
    if (!(kernel_pgdir[pdi] & PAGE_PRESENT)) return;
    uint32_t* pt = (uint32_t*)(kernel_pgdir[pdi] & ~0xFFFu);
    pt[pti] = 0;
    flush_tlb();
}

uint32_t vmm_get_phys(uint32_t virt) {
    uint32_t pdi = virt >> 22;
    uint32_t pti = (virt >> 12) & 0x3FF;
    if (!(kernel_pgdir[pdi] & PAGE_PRESENT)) return 0;
    uint32_t* pt = (uint32_t*)(kernel_pgdir[pdi] & ~0xFFFu);
    if (!(pt[pti] & PAGE_PRESENT)) return 0;
    return (pt[pti] & ~0xFFFu) + (virt & 0xFFF);
}

bool vmm_is_mapped(uint32_t virt) {
    return vmm_get_phys(virt) != 0;
}

uint32_t* vmm_get_kernel_dir() { return kernel_pgdir; }

void vmm_init() {
    memset(kernel_pgdir, 0, sizeof(kernel_pgdir));

    // Identity map 0-4MB via kpt_low
    for (uint32_t i = 0; i < 1024; i++)
        kpt_low[i] = (i << 12) | PAGE_PRESENT | PAGE_WRITE;
    kernel_pgdir[0] = (uint32_t)kpt_low | PAGE_PRESENT | PAGE_WRITE;

    // Map heap region 4MB-12MB (2 page tables, each covers 4MB)
    for (int t = 0; t < 2; t++) {
        for (uint32_t i = 0; i < 1024; i++) {
            uint32_t phys = (0x400000 + t * 0x400000 + (i << 12));
            kpt_heap[t][i] = phys | PAGE_PRESENT | PAGE_WRITE;
        }
        kernel_pgdir[1 + t] = (uint32_t)kpt_heap[t] | PAGE_PRESENT | PAGE_WRITE;
    }

    load_page_dir(kernel_pgdir);
    enable_paging();
    paging_enabled = true;
}

// Create a fresh user page directory (kernel mappings shared via high PDEs)
uint32_t* vmm_create_user_dir() {
    uint32_t phys = pmm_alloc_frame();
    if (!phys) return nullptr;
    uint32_t* dir = (uint32_t*)phys;
    memset(dir, 0, PAGE_SIZE);
    // Share kernel mappings (first 16 entries = 0-64MB)
    for (int i = 0; i < 16; i++) dir[i] = kernel_pgdir[i];
    return dir;
}

void vmm_destroy_user_dir(uint32_t* dir) {
    if (!dir) return;
    // Free all user page tables (entries 16-1023)
    for (int i = 16; i < 1024; i++) {
        if (dir[i] & PAGE_PRESENT) {
            uint32_t* pt = (uint32_t*)(dir[i] & ~0xFFFu);
            // Free all user frames in this table
            for (int j = 0; j < 1024; j++) {
                if ((pt[j] & PAGE_PRESENT) && (pt[j] & PAGE_USER))
                    pmm_free_frame(pt[j] & ~0xFFFu);
            }
            pmm_free_frame((uint32_t)pt);
        }
    }
    pmm_free_frame((uint32_t)dir);
}

void vmm_switch_dir(uint32_t* dir) {
    if (!dir) dir = kernel_pgdir;
    load_page_dir(dir);
}

// ════════════════════════════════════════════════════════════
// KERNEL HEAP  —  free-list with lazy expansion
// Lives at HEAP_START (4MB), max 8MB window
// Starts with 64KB committed; expands on demand.
// Header overhead: 16 bytes per block.
// ════════════════════════════════════════════════════════════

static heap_block* heap_head = nullptr;
static uint32_t    heap_brk  = HEAP_START;
static uint32_t    heap_committed = 0;  // bytes committed from PMM
static uint32_t    heap_used_bytes = 0;

// Commit `bytes` more memory from PMM into the heap window
static bool heap_commit(uint32_t bytes) {
    bytes = ALIGN_UP(bytes, PAGE_SIZE);
    if (heap_brk + bytes > HEAP_MAX) return false;
    // Pages are already identity-mapped by vmm_init kpt_heap
    // Nothing to do — they're physically present
    heap_committed += bytes;
    return true;
}

static heap_block* heap_sbrk(uint32_t size) {
    uint32_t total = ALIGN_UP(sizeof(heap_block) + size, 16);
    if (heap_brk + total > HEAP_MAX) return nullptr;
    // Ensure committed
    if (heap_brk + total > HEAP_START + heap_committed) {
        if (!heap_commit(total + PAGE_SIZE)) return nullptr;
    }
    heap_block* blk = (heap_block*)heap_brk;
    heap_brk += total;
    blk->magic = HEAP_MAGIC_FREE;
    blk->size  = total - sizeof(heap_block);
    blk->prev  = nullptr;
    blk->next  = nullptr;
    return blk;
}

void heap_init() {
    heap_head = nullptr;
    heap_brk  = HEAP_START;
    heap_committed = HEAP_MIN_SIZE;
    heap_used_bytes = 0;
    // Create initial free block
    heap_block* init = heap_sbrk(HEAP_MIN_SIZE - sizeof(heap_block));
    if (init) {
        init->magic   = HEAP_MAGIC_FREE;
        heap_head     = init;
    }
}

// Validate a block pointer defensively
static bool heap_valid_ptr(void* ptr) {
    if (!ptr) return false;
    uint32_t addr = (uint32_t)ptr;
    if (addr < HEAP_START + sizeof(heap_block)) return false;
    if (addr >= HEAP_MAX) return false;
    heap_block* blk = (heap_block*)(addr - sizeof(heap_block));
    return blk->magic == HEAP_MAGIC_USED;
}

void* kmalloc(uint32_t size) {
    if (!size) return nullptr;
    size = ALIGN_UP(size, 8);

    // Best-fit search
    heap_block* best = nullptr;
    for (heap_block* b = heap_head; b; b = b->next) {
        if (b->magic != HEAP_MAGIC_FREE) continue;
        if (b->size >= size) {
            if (!best || b->size < best->size) best = b;
        }
    }

    // No free block found — grow heap
    if (!best) {
        uint32_t grow = size + sizeof(heap_block);
        grow = ALIGN_UP(grow, PAGE_SIZE);
        best = heap_sbrk(grow);
        if (!best) return nullptr;
        // Link into list
        heap_block* tail = heap_head;
        if (tail) {
            while (tail->next) tail = tail->next;
            tail->next = best;
            best->prev = tail;
        } else {
            heap_head = best;
        }
    }

    // Split if large enough to leave a useful remainder (>32 bytes)
    if (best->size > size + sizeof(heap_block) + 32) {
        heap_block* split = (heap_block*)((uint8_t*)best + sizeof(heap_block) + size);
        split->magic = HEAP_MAGIC_FREE;
        split->size  = best->size - size - sizeof(heap_block);
        split->prev  = best;
        split->next  = best->next;
        if (best->next) best->next->prev = split;
        best->next = split;
        best->size = size;
    }

    best->magic = HEAP_MAGIC_USED;
    heap_used_bytes += best->size;
    return (void*)((uint8_t*)best + sizeof(heap_block));
}

void* kcalloc(uint32_t n, uint32_t size) {
    void* p = kmalloc(n * size);
    if (p) memset(p, 0, n * size);
    return p;
}

void kfree(void* ptr) {
    if (!ptr) return;
    if (!heap_valid_ptr(ptr)) {
        // Double-free or bad pointer — log and ignore rather than panic
        return;
    }
    heap_block* blk = (heap_block*)((uint8_t*)ptr - sizeof(heap_block));
    if (heap_used_bytes >= blk->size) heap_used_bytes -= blk->size;
    blk->magic = HEAP_MAGIC_FREE;

    // Coalesce right neighbor
    if (blk->next && blk->next->magic == HEAP_MAGIC_FREE) {
        heap_block* r = blk->next;
        blk->size += sizeof(heap_block) + r->size;
        blk->next  = r->next;
        if (r->next) r->next->prev = blk;
    }
    // Coalesce left neighbor
    if (blk->prev && blk->prev->magic == HEAP_MAGIC_FREE) {
        heap_block* l = blk->prev;
        l->size += sizeof(heap_block) + blk->size;
        l->next  = blk->next;
        if (blk->next) blk->next->prev = l;
    }
}

void* krealloc(void* ptr, uint32_t size) {
    if (!ptr) return kmalloc(size);
    if (!size) { kfree(ptr); return nullptr; }
    if (!heap_valid_ptr(ptr)) return kmalloc(size);
    heap_block* blk = (heap_block*)((uint8_t*)ptr - sizeof(heap_block));
    if (blk->size >= size) return ptr;
    void* np = kmalloc(size);
    if (!np) return nullptr;
    memcpy(np, ptr, blk->size);
    kfree(ptr);
    return np;
}

uint32_t heap_used()       { return heap_used_bytes; }
uint32_t heap_free_space() { return HEAP_MAX - heap_brk + (heap_committed - heap_used_bytes); }

bool heap_validate() {
    uint32_t counted = 0;
    for (heap_block* b = heap_head; b; b = b->next) {
        if (b->magic != HEAP_MAGIC_FREE && b->magic != HEAP_MAGIC_USED)
            return false;
        if ((uint32_t)b < HEAP_START || (uint32_t)b >= HEAP_MAX)
            return false;
        counted++;
        if (counted > 16384) return false; // cycle detection
    }
    return true;
}

// User allocations (currently same heap, will be per-process later)
void* umalloc(uint32_t size) { return kmalloc(size); }
void  ufree(void* p)          { kfree(p); }

// C++ operators
void* operator new(size_t s)               { return kmalloc((uint32_t)s); }
void* operator new[](size_t s)             { return kmalloc((uint32_t)s); }
void  operator delete(void* p) noexcept    { kfree(p); }
void  operator delete[](void* p) noexcept  { kfree(p); }
void  operator delete(void* p, size_t) noexcept   { kfree(p); }
void  operator delete[](void* p, size_t) noexcept { kfree(p); }
