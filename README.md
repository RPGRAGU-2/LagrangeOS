# Lagrange OS — README

```
  _                                       
 | |    __ _  __ _ _ __ __ _ _ __   __ _  ___ 
 | |   / _` |/ _` | '__/ _` | '_ \ / _` |/ _ \
 | |__| (_| | (_| | | | (_| | | | | (_| |  __/
 |_____\__,_|\__, |_|  \__,_|_| |_|\__, |\___|
              |___/                  |___/     

  Lagrange OS v1.0  |  Tenxor Bootloader  |  i386
```

---

## What Is Lagrange?

**Lagrange OS** is a minimal, retro-style operating system written in x86 Assembly (NASM) and C++. It runs entirely in 32-bit Protected Mode, uses a VGA text-mode interface (80×25, `0xB8000`), and is bootable via GRUB with its own stage-1 bootloader component called **Tenxor**.

It is designed to be:
- **Minimal** — no bloat, no userspace runtime, no libc
- **Educational** — every subsystem is readable and documented
- **Scalable** — structured to grow with more drivers/filesystems
- **Memory-efficient** — runs comfortably with less than 512 MB RAM
- **Retro** — BIOS-style TUI with box-drawing characters and color attributes

---

## Architecture Overview

```
┌─────────────────────────────────────────────────────┐
│                  VGA Text Mode (80x25)               │
│                    Shell / TUI Layer                  │
├──────────────┬──────────────┬────────────────────────┤
│  Filesystem  │  Scheduler   │   Shell Commands (40+) │
│  (in-memory  │  (round-     │                        │
│   VFS)       │   robin)     │                        │
├──────────────┴──────────────┴────────────────────────┤
│   Keyboard Driver │ Timer (PIT) │ VGA Driver          │
├───────────────────────────────────────────────────────┤
│   IDT (32 exceptions + 16 IRQs)   │   GDT (6 segs)   │
├───────────────────────────────────────────────────────┤
│   Paging (Identity Map)   │   Heap Allocator          │
│   Physical Memory Manager (bitmap)                    │
├───────────────────────────────────────────────────────┤
│        TENXOR BOOTLOADER  (ASM Multiboot entry)       │
└───────────────────────────────────────────────────────┘
```

---

## File Structure

```
lagrange/
├── boot/
│   ├── tenxor.asm        — Multiboot entry, stack setup, jump to kernel
│   ├── gdt_flush.asm     — Load GDT, reload segment registers
│   ├── isr_stubs.asm     — 48 ISR stubs (exceptions + IRQs)
│   └── paging.asm        — CR0/CR3 helpers, TLB flush
│
├── include/
│   ├── types.h           — uint8/16/32, bool, port I/O, macros
│   ├── vga.h             — VGA API and color constants
│   ├── gdt.h             — GDT/TSS structures
│   ├── idt.h             — IDT, registers struct, ISR/IRQ declarations
│   ├── memory.h          — PMM, paging, heap, new/delete
│   ├── keyboard.h        — PS/2 keyboard API
│   ├── timer.h           — PIT timer API
│   ├── scheduler.h       — Task struct and scheduler API
│   ├── vfs.h             — Virtual filesystem API
│   ├── shell.h           — Shell API
│   ├── kstring.h         — String/memory function declarations
│   └── panic.h           — PANIC / ASSERT macros
│
├── kernel/
│   ├── main.cpp          — kernel_main(), boot sequence
│   ├── gdt.cpp           — GDT + TSS setup
│   ├── idt.cpp           — IDT setup, PIC remap, fault handler
│   ├── memory.cpp        — PMM bitmap, paging, heap allocator, new/delete
│   ├── kstring.cpp       — strlen, memcpy, sprintf, vsnprintf, …
│   └── panic.cpp         — Kernel panic BSOD screen
│
├── drivers/
│   ├── vga.cpp           — VGA text driver (0xB8000), printf, box drawing
│   ├── timer.cpp         — PIT 8253 timer, IRQ0 handler
│   └── keyboard.cpp      — PS/2 keyboard, scancode→ASCII, readline
│
├── shell/
│   └── shell.cpp         — 40+ commands, history, prompt, title bar
│
├── tasks/
│   ├── scheduler.cpp     — Round-robin cooperative scheduler
│   └── tasks.cpp         — Idle task, live task-manager overlay
│
├── fs/
│   └── vfs.cpp           — In-memory VFS (mkdir, create, cat, ls, …)
│
├── iso/boot/grub/
│   └── grub.cfg          — GRUB boot menu (Normal + Safe Mode)
│
├── kernel.ld             — Linker script (loads at 0x00100000)
└── Makefile              — Full build system
```

---

## Memory Layout

| Range                   | Size   | Purpose                       |
|-------------------------|--------|-------------------------------|
| `0x00000000–0x000FFFFF` | 1 MB   | BIOS, IVT, VGA, legacy        |
| `0x000B8000–0x000BFFFF` | 32 KB  | **VGA Text Buffer**           |
| `0x00100000–0x003FFFFF` | 3 MB   | **Kernel code + data + BSS**  |
| `0x00400000–0x00CFFFFF` | 9 MB   | Free physical pages           |
| `0x00D00000–0x00FFFFFF` | 3 MB   | **Kernel Heap** (free-list)   |
| `0x01000000+`           | rest   | Extended physical memory      |

---

## How to Build

### Prerequisites

```bash
sudo apt install nasm gcc g++ gcc-multilib g++-multilib grub-pc-bin xorriso
```

### Build

```bash
cd lagrange/
make
```

Output: `lagrange.iso` (≈5 MB, bootable)

### Clean

```bash
make clean
```

---

## Running in VirtualBox

1. Open **VirtualBox** → New
2. Name: `Lagrange OS`, Type: `Other`, Version: `Other/Unknown (32-bit)`
3. RAM: **32–512 MB** (32 MB is enough)
4. No hard disk needed
5. Settings → Storage → Add Optical Drive → choose `lagrange.iso`
6. Settings → System → Boot Order: **Optical first**
7. Start

> **Note:** Also works in QEMU:  
> `qemu-system-i386 -cdrom lagrange.iso -m 64 -display sdl`

---

## Shell Commands Reference

### System
| Command     | Description                        |
|-------------|------------------------------------|
| `help`      | List all commands                  |
| `clear/cls` | Clear screen                       |
| `sysinfo`   | Full system information            |
| `uname [-a]`| OS name / full info                |
| `ver`       | OS version string                  |
| `uptime`    | System uptime (HH:MM:SS)           |
| `date/time` | Date & time from hardware RTC      |
| `reboot`    | Restart the system                 |
| `shutdown`  | Power off (APM/QEMU)               |

### Filesystem
| Command               | Description                      |
|-----------------------|----------------------------------|
| `ls [path]`           | List directory                   |
| `dir [path]`          | Alias for ls                     |
| `cd <path>`           | Change directory                 |
| `pwd`                 | Print working directory          |
| `mkdir <name>`        | Create directory                 |
| `cat <file>`          | Print file contents              |
| `write <file> <text>` | Write text to file               |
| `touch <file>`        | Create empty file                |
| `rm <file>`           | Delete file                      |
| `cp <src> <dst>`      | Copy file                        |
| `mv <src> <dst>`      | Move/rename file                 |
| `stat <path>`         | File/directory info              |

### Memory
| Command              | Description                       |
|----------------------|-----------------------------------|
| `mem`                | Memory usage + bar graph          |
| `memmap`             | Physical memory map               |
| `heap`               | Heap allocator stats              |
| `free`               | Quick free RAM display            |
| `alloc <bytes>`      | Test-allocate N bytes             |
| `memdump <addr> [n]` | Hex dump memory region            |
| `hexdump <addr> [n]` | Alias for memdump                 |
| `memtest`            | Basic memory integrity test       |

### Processes
| Command      | Description                         |
|--------------|-------------------------------------|
| `ps`         | List all tasks with state/CPU/mem   |
| `tasks`      | Alias for ps                        |
| `kill <pid>` | Terminate task by PID               |
| `top`        | Live refreshing task monitor        |

### Display
| Command          | Description                       |
|------------------|-----------------------------------|
| `color <fg> <bg>`| Set terminal fg/bg colors (0–15)  |
| `banner`         | Large ASCII art title             |
| `logo`           | Alias for banner                  |
| `splash`         | Full-screen splash                |

### Utilities
| Command              | Description                     |
|----------------------|---------------------------------|
| `echo <text...>`     | Print text                      |
| `calc <n> <op> <n>`  | Integer calculator (+−×÷%)      |
| `rand`               | Random number (LCG)             |
| `ascii`              | ASCII character table           |

---

## Kernel Subsystems

### Tenxor Bootloader
NASM multiboot entry point. Sets up a 64 KB stack, passes `ebx` (multiboot info pointer) and `eax` (magic) to `kernel_main`.

### GDT
6 descriptors: null, kernel code, kernel data, user code, user data, TSS. Loaded via `lgdt` + far jump.

### IDT + PIC
All 32 CPU exception gates + 16 IRQ gates. PIC remapped to `0x20–0x2F`. Unhandled exceptions display a red BSOD-style screen with register dump.

### Physical Memory Manager
Bitmap allocator. Each bit = one 4 KB page. Supports up to 4 GB address space. First 4 MB (kernel) and VGA region are permanently marked used.

### Paging
Identity maps the first 4 MB + heap region (13–16 MB). Enabled via `CR0.PG`. Page faults display the faulting address from `CR2`.

### Heap
Free-list allocator at `0x00D00000`. Supports split on alloc, coalesce on free, best-fit search. Backs C++ `new`/`delete`.

### Scheduler
Cooperative round-robin with up to 16 tasks. Each task has an 8 KB stack. `sched_yield()` rotates to next ready task. `sched_sleep(ms)` marks task sleeping until woken by timer tick.

### VFS
Fully in-memory tree of `vfs_node` structs. Pre-populated with `/bin`, `/etc`, `/home`, `/tmp`, `/dev`, `/var`, `/sys` plus sample files (`/etc/motd`, `/etc/version`, etc.).

### Task Manager Overlay
The idle task redraws the bottom 5 rows of the screen every 500 ms with a live view of all running tasks, RAM usage, and uptime — without disrupting the shell above.

---

## Extending Lagrange

### Add a New Shell Command
In `shell/shell.cpp`, write your handler:
```cpp
static void cmd_mycommand(int argc, char** argv) {
    vga_puts_color("Hello from mycommand!\n", C_SUCCESS);
}
```
Then register it in `register_all_cmds()`:
```cpp
shell_register_cmd("mycommand", "Does something cool", "mycommand [args]", cmd_mycommand);
```

### Add a New Background Task
In `tasks/tasks.cpp`:
```cpp
void my_background_task() {
    while (true) {
        // do work
        sched_sleep(1000); // sleep 1 second
    }
}
// in tasks_init():
sched_create_task("mytask", my_background_task, 1, true);
```

### Add a New Driver
1. Create `drivers/mydriver.cpp` and `include/mydriver.h`
2. Add to `Makefile` `CPP_SRCS`
3. Call `irq_register_handler(N, my_irq_fn)` if IRQ-driven

---

## Technical Notes

- **No libc.** All string/memory functions are implemented from scratch in `kernel/kstring.cpp`.
- **No C++ exceptions or RTTI.** Compiled with `-fno-exceptions -fno-rtti`.
- **No floating point.** All arithmetic is integer-only.
- **IRQ0 (timer) drives the scheduler tick** — every 10ms at 100 Hz.
- **IRQ1 (keyboard) buffers** scancodes in a 256-byte ring buffer.
- **VGA output is the only I/O** — no serial port, no network.
- Stack size per task: **8 KB** — sufficient for kernel tasks.
- Kernel ELF: **~75 KB** stripped. ISO: **~5 MB** (GRUB overhead).

---

## License

Lagrange OS is released as open-source for educational use.  
Written entirely from scratch — no borrowed code.

---

*"Simplicity is the soul of efficiency." — Austin Freeman*
