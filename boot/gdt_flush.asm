; ============================================================
; GDT (Global Descriptor Table) loader
; ============================================================

section .text
global gdt_flush
global idt_flush
global tss_flush

; void gdt_flush(uint32_t gdt_ptr)
gdt_flush:
    mov eax, [esp+4]
    lgdt [eax]
    
    ; Reload segment registers
    mov ax, 0x10        ; Kernel data segment
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    
    ; Far jump to reload CS
    jmp 0x08:.flush
.flush:
    ret

; void idt_flush(uint32_t idt_ptr)
idt_flush:
    mov eax, [esp+4]
    lidt [eax]
    ret

; void tss_flush()
tss_flush:
    mov ax, 0x2B        ; TSS selector (0x28 | 0x3)
    ltr ax
    ret

section .note.GNU-stack noalloc noexec nowrite progbits
