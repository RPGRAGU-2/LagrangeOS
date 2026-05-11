// ============================================================
// Lagrange OS - Binary Execution / Process Loader
// Supports: LBin flat binary format (magic "LBIN")
// Auto-detects file type and reports unsupported formats.
// ============================================================

#include "../include/exec.h"
#include "../include/vfs.h"
#include "../include/lagfs.h"
#include "../include/memory.h"
#include "../include/scheduler.h"
#include "../include/kstring.h"
#include "../include/vga.h"
#include "../include/panic.h"

static process current_proc;
static uint8_t C_ERR  = 0;
static uint8_t C_WARN = 0;

process* exec_current_process() { return &current_proc; }

// ── File loader: try VFS first, then LagFS disk ──────────────
static uint8_t* load_file(const char* path, uint32_t* sz) {
    // Try VFS (in-memory)
    vfs_node* f = vfs_find(path);
    if (f && f->type == VFS_FILE && f->data && f->size) {
        *sz = f->size;
        uint8_t* buf = (uint8_t*)kmalloc(*sz + 1);
        if (!buf) return nullptr;
        memcpy(buf, f->data, *sz);
        buf[*sz] = 0;
        return buf;
    }
    // Try LagFS disk
    if (lagfs_mounted()) {
        int fd = lagfs_open(path, false);
        if (fd >= 0) {
            *sz = lagfs_size(fd);
            if (*sz > 0 && *sz <= 512*1024) {
                uint8_t* buf = (uint8_t*)kmalloc(*sz + 1);
                if (buf) {
                    lagfs_read(fd, buf, *sz);
                    lagfs_close(fd);
                    buf[*sz] = 0;
                    return buf;
                }
            }
            lagfs_close(fd);
        }
    }
    return nullptr;
}

// ── LBin execution ───────────────────────────────────────────
typedef int (*lbin_fn)(int argc, const char** argv);

int exec_lbin(const char* path, int argc, const char** argv) {
    if (!C_ERR) {
        C_ERR  = vga_attr(VGA_RED,   VGA_LIGHT_GREY);
        C_WARN = vga_attr(VGA_BROWN, VGA_LIGHT_GREY);
    }
    uint32_t size = 0;
    uint8_t* data = load_file(path, &size);
    if (!data) {
        vga_puts_color("  exec: file not found\n", C_ERR);
        return -1;
    }

    // Validate header
    if (size < LBIN_HDR_SIZE) {
        vga_puts_color("  exec: file too small for LBin header\n", C_ERR);
        kfree(data); return -1;
    }
    lbin_header* hdr = (lbin_header*)data;
    if (hdr->magic != LBIN_MAGIC) {
        char b[48]; snprintf(b,sizeof(b),"  exec: bad magic 0x%08X (expected LBIN)\n",(unsigned)hdr->magic);
        vga_puts_color(b, C_ERR);
        kfree(data); return -1;
    }
    if (hdr->version != LBIN_VERSION) {
        vga_puts_color("  exec: unsupported LBin version\n", C_ERR);
        kfree(data); return -1;
    }
    uint32_t code_total = hdr->code_size + hdr->data_size;
    if (code_total == 0 || code_total > 512*1024) {
        vga_puts_color("  exec: invalid code/data size\n", C_ERR);
        kfree(data); return -1;
    }
    if (LBIN_HDR_SIZE + code_total > size) {
        vga_puts_color("  exec: file truncated\n", C_ERR);
        kfree(data); return -1;
    }

    // Allocate and copy executable
    uint8_t* exec_buf = (uint8_t*)kmalloc(code_total + hdr->bss_size + 16);
    if (!exec_buf) {
        vga_puts_color("  exec: out of kernel heap\n", C_ERR);
        kfree(data); return -1;
    }
    memcpy(exec_buf, data + LBIN_HDR_SIZE, code_total);
    if (hdr->bss_size) memset(exec_buf + code_total, 0, hdr->bss_size);
    kfree(data);

    // Validate entry point
    if (hdr->entry_offset >= code_total) {
        vga_puts_color("  exec: entry point outside code segment\n", C_ERR);
        kfree(exec_buf); return -1;
    }

    // Record process info
    memset(&current_proc, 0, sizeof(current_proc));
    strncpy(current_proc.name, path, 31);
    current_proc.pid        = sched_current()->id;
    current_proc.load_addr  = (uint32_t)exec_buf;
    current_proc.load_size  = code_total + hdr->bss_size;
    current_proc.entry_addr = (uint32_t)exec_buf + hdr->entry_offset;
    current_proc.running    = true;

    lbin_fn entry = (lbin_fn)(exec_buf + hdr->entry_offset);
    int ret = entry(argc, argv);

    current_proc.running   = false;
    current_proc.exit_code = ret;
    kfree(exec_buf);
    return ret;
}

// ── Auto-detect and run ───────────────────────────────────────
int exec_file(const char* path, int argc, const char** argv) {
    if (!C_ERR) {
        C_ERR  = vga_attr(VGA_RED,   VGA_LIGHT_GREY);
        C_WARN = vga_attr(VGA_BROWN, VGA_LIGHT_GREY);
    }
    if (!path || !*path) return -1;

    uint32_t size = 0;
    uint8_t* data = load_file(path, &size);
    if (!data || !size) {
        vga_puts_color("  exec: cannot read file\n", C_ERR);
        if (data) kfree(data);
        return -1;
    }

    bool is_lbin = (size >= 4 && *(uint32_t*)data == LBIN_MAGIC);
    kfree(data);

    if (is_lbin) return exec_lbin(path, argc, argv);

    // Unknown type
    char b[80];
    snprintf(b, sizeof(b), "  exec: '%s' is not a recognised executable (LBin format required)\n", path);
    vga_puts_color(b, C_WARN);
    return -1;
}

// Stub - not implemented
int  exec_script(const char* p, int a, const char** v) { (void)p;(void)a;(void)v; return -1; }
bool compile_to_lbin(const char* s, const char* d) { (void)s;(void)d; return false; }
