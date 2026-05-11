# ============================================================
# Lagrange OS v1.2 - Build System
# Output: lagrange.img  (64MB raw bootable disk image)
# No TinyC, no ISO - clean raw .img for VirtualBox/QEMU
# ============================================================

CXX      := g++
ASM      := nasm
LD       := ld

ASMFLAGS := -f elf32
CXXFLAGS := -m32 -ffreestanding -fno-exceptions -fno-rtti \
            -nostdlib -nostdinc -fno-stack-protector \
            -fno-pie -fno-pic -O2 -Wall -Wextra -I.

LDFLAGS  := -m elf_i386 -T kernel.ld --oformat elf32-i386 -nostdlib

ASM_SRCS := boot/tenxor.asm      \
            boot/gdt_flush.asm   \
            boot/isr_stubs.asm   \
            boot/paging.asm      \
            boot/ctx_switch.asm

CPP_SRCS := kernel/main.cpp      \
            kernel/gdt.cpp       \
            kernel/idt.cpp       \
            kernel/memory.cpp    \
            kernel/kstring.cpp   \
            kernel/panic.cpp     \
            drivers/vga.cpp      \
            drivers/timer.cpp    \
            drivers/keyboard.cpp \
            drivers/ata.cpp      \
            shell/shell.cpp      \
            shell/editor.cpp \
            shell/wm.cpp     \
            tasks/scheduler.cpp  \
            tasks/tasks.cpp      \
            fs/vfs.cpp           \
            fs/lagfs.cpp         \
            fs/exec.cpp \
            fs/lx.cpp \
            fs/action.cpp

ASM_OBJS := $(ASM_SRCS:.asm=.o)
CPP_OBJS := $(CPP_SRCS:.cpp=.o)
ALL_OBJS := $(ASM_OBJS) $(CPP_OBJS)

KERNEL   := lagrange.elf
IMG      := lagrange.img

.PHONY: all clean info

all: $(IMG)
	@echo ""
	@echo "  ╔══════════════════════════════════════════════════╗"
	@echo "  ║   Lagrange OS v1.2 — Build Complete              ║"
	@echo "  ╠══════════════════════════════════════════════════╣"
	@echo "  ║   Output : lagrange.img (64MB raw disk)          ║"
	@echo "  ║   Kernel : lagrange.elf ($(shell size lagrange.elf | awk 'NR==2{print $$4}') bytes total) ║"
	@echo "  ╠══════════════════════════════════════════════════╣"
	@echo "  ║   VirtualBox setup:                              ║"
	@echo "  ║   1. New VM > Other/Unknown 32-bit               ║"
	@echo "  ║   2. RAM: 32MB minimum (512MB max)               ║"
	@echo "  ║   3. Storage > Add IDE Hard Disk > Use existing  ║"
	@echo "  ║      > select lagrange.img (raw disk)            ║"
	@echo "  ║   4. System > Boot Order: Hard Disk first        ║"
	@echo "  ║   5. For disk FS: add a second VDI disk          ║"
	@echo "  ╚══════════════════════════════════════════════════╝"

$(IMG): $(KERNEL)
	@bash scripts/build_img.sh

$(KERNEL): $(ALL_OBJS)
	@echo "  [LD]  Linking kernel..."
	@$(LD) $(LDFLAGS) -o $@ $(ALL_OBJS)
	@size $@ | tail -1 | awk '{printf "  [LD]  text=%s data=%s bss=%s total=%s\n",$$1,$$2,$$3,$$4}'

%.o: %.asm
	@echo "  [ASM] $<"
	@$(ASM) $(ASMFLAGS) $< -o $@

%.o: %.cpp
	@echo "  [CXX] $<"
	@$(CXX) $(CXXFLAGS) -c $< -o $@

clean:
	@find . -name "*.o" -delete
	@rm -f $(KERNEL) $(IMG) grub/core.img grub/boot_patched.img
	@echo "  [CLN] Done."

info:
	@echo "  Compiler : $(shell $(CXX) --version | head -1)"
	@echo "  Assembler: $(shell $(ASM) --version | head -1)"
	@echo "  Sources  : $(words $(CPP_SRCS)) C++ | $(words $(ASM_SRCS)) ASM"
