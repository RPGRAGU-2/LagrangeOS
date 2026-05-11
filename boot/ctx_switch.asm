; ============================================================
; Lagrange OS - Context Switch
; ctx_switch(uint32_t* old_esp_ptr, uint32_t new_esp)
;
; Called ONLY from sched_yield() / sched_sleep() - never from
; inside an IRQ handler.
;
; cdecl args on entry (before any pushes):
;   [esp+4]  = old_esp_ptr  (where to save current esp)
;   [esp+8]  = new_esp      (esp of task to switch to)
;
; We save callee-saved registers, swap stacks, restore regs.
; The matching initial stack frame built in sched_create_task
; must use the SAME push order as this routine.
; ============================================================

section .text
global ctx_switch

ctx_switch:
    ; ── Save outgoing task ───────────────────────────────────
    ; Push callee-saved registers (cdecl: ebx, esi, edi, ebp)
    push ebx
    push esi
    push edi
    push ebp

    ; After 4 pushes (16 bytes) + return address (4 bytes) = 20 bytes
    ; So original args are at:
    ;   [esp + 20] = old_esp_ptr
    ;   [esp + 24] = new_esp
    mov eax, [esp + 20]
    mov [eax], esp          ; *old_esp_ptr = current esp

    ; ── Switch to incoming task ──────────────────────────────
    ; Read new_esp from OLD stack BEFORE changing esp
    mov edx, [esp + 24]
    mov esp, edx            ; switch stack

    ; ── Restore incoming task ────────────────────────────────
    ; Pop in REVERSE order of push above
    pop ebp
    pop edi
    pop esi
    pop ebx

    ; ret pops return address → resumes where incoming task yielded
    ret
section .note.GNU-stack noalloc noexec nowrite progbits
