; ============================================================
; Lagrange OS - Paging ASM helpers
; ============================================================
section .text

global load_page_dir
global enable_paging
global disable_paging
global flush_tlb
global flush_tlb_entry
global get_cr2
global get_cr3
global get_cr0

load_page_dir:
    mov eax, [esp+4]
    mov cr3, eax
    ret

enable_paging:
    mov eax, cr0
    or  eax, 0x80000001
    mov cr0, eax
    ret

disable_paging:
    mov eax, cr0
    and eax, 0x7FFFFFFF
    mov cr0, eax
    ret

flush_tlb:
    mov eax, cr3
    mov cr3, eax
    ret

; void flush_tlb_entry(uint32_t virt)
flush_tlb_entry:
    mov eax, [esp+4]
    invlpg [eax]
    ret

get_cr2:
    mov eax, cr2
    ret

get_cr3:
    mov eax, cr3
    ret

get_cr0:
    mov eax, cr0
    ret

section .note.GNU-stack noalloc noexec nowrite progbits
