/* Lagrange OS - Kernel Linker Script
 * Links all kernel objects into a flat ELF binary
 * loaded at 1MB (0x100000) by GRUB
 */

OUTPUT_FORMAT("elf32-i386")
ENTRY(_start)

SECTIONS {
    /* Kernel loaded at 1MB physical */
    . = 0x00100000;

    /* Multiboot header must be within first 8KB */
    .multiboot ALIGN(4) : {
        *(.multiboot)
    }

    /* Text section */
    .text ALIGN(4096) : {
        *(.text*)
    }

    /* Read-only data */
    .rodata ALIGN(4096) : {
        *(.rodata*)
    }

    /* Data section */
    .data ALIGN(4096) : {
        *(.data*)
        /* C++ constructors */
        __init_array_start = .;
        *(.init_array*)
        __init_array_end = .;
    }

    /* BSS section (zero-initialized) */
    .bss ALIGN(4096) : {
        *(COMMON)
        *(.bss*)
    }

    /* Mark end of kernel */
    kernel_end = .;
}
