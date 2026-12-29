    .intel_syntax noprefix
    .text

    .macro capture extra
    mov [r11 + 0x78], rax
    mov [r11 + 0x80], rcx
    mov [r11 + 0x88], rdx
    mov [r11 + 0x90], rbx
    lea rax, [rsp + \extra + 8]
    mov [r11 + 0x98], rax
    mov [r11 + 0xa0], rbp
    mov [r11 + 0xa8], rsi
    mov [r11 + 0xb0], rdi
    mov [r11 + 0xb8], r8
    mov [r11 + 0xc0], r9
    mov [r11 + 0xc8], r10
    mov [r11 + 0xd8], r12
    mov [r11 + 0xe0], r13
    mov [r11 + 0xe8], r14
    mov [r11 + 0xf0], r15
    mov rax, [rsp + \extra]
    mov [r11 + 0xf8], rax
    mov dword ptr [r11 + 0x30], 0x10000b
    stmxcsr [r11 + 0x34]
    .irp i, 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
    movups [r11 + 0x1a0 + 16 * \i], xmm\i
    .endr
    .endm

    .globl vp_pe_capture
    .hidden vp_pe_capture
vp_pe_capture:
    mov r11, rcx
    capture 0
    ret

    .set ROOM, 1232 + 8
    .macro raise name, target
    .globl \name
    .hidden \name
\name:
    sub rsp, ROOM
    mov r11, rsp
    capture ROOM
    mov rdi, rcx
    mov rsi, rdx
    mov rdx, r8
    mov rcx, r9
    mov r8, rsp
    call \target
    ud2
    .endm
    raise vp_pe_throw, vp_pe_on_throw
    raise vp_pe_raise, vp_pe_on_raise
    raise vp_pe_unwind, vp_pe_on_unwind
    raise vp_pe_long_jump, vp_pe_on_long_jump

// __current_exception: what it calls keeps the registers, so they need not come back from the context
    .globl vp_pe_current
    .hidden vp_pe_current
vp_pe_current:
    sub rsp, ROOM
    mov r11, rsp
    capture ROOM
    mov rcx, rsp
    sub rsp, 32
    call vp_pe_on_current
    add rsp, ROOM + 32
    ret

    .globl vp_pe_local_unwind
    .hidden vp_pe_local_unwind
vp_pe_local_unwind:
    xor r8d, r8d
    xor r9d, r9d
    jmp vp_pe_unwind

// _setjmp keeps no frame: longjmp then only puts the registers back. _setjmpex(buffer, frame): longjmp unwinds to that frame.
    .globl vp_pe_set_jump, vp_pe_set_jump_ex
    .hidden vp_pe_set_jump, vp_pe_set_jump_ex
vp_pe_set_jump:
    xor edx, edx
vp_pe_set_jump_ex:
    mov [rcx], rdx
    mov [rcx + 0x08], rbx
    lea rax, [rsp + 8]
    mov [rcx + 0x10], rax
    mov [rcx + 0x18], rbp
    mov [rcx + 0x20], rsi
    mov [rcx + 0x28], rdi
    mov [rcx + 0x30], r12
    mov [rcx + 0x38], r13
    mov [rcx + 0x40], r14
    mov [rcx + 0x48], r15
    mov rax, [rsp]
    mov [rcx + 0x50], rax
    stmxcsr [rcx + 0x58]
    fnstcw [rcx + 0x5c]
    .irp i, 6,7,8,9,10,11,12,13,14,15
    movups [rcx + 16 * \i], xmm\i
    .endr
    xor eax, eax
    ret

    .globl vp_pe_resume
    .hidden vp_pe_resume
vp_pe_resume:
    test dword ptr [rdi + 0x30], 8
    jz 1f
    cmp dword ptr [rdi + 0x34], 0
    je 1f
    and dword ptr [rdi + 0x34], 0xffff
    ldmxcsr [rdi + 0x34]
1:
    .irp i, 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
    movups xmm\i, [rdi + 0x1a0 + 16 * \i]
    .endr
    mov rcx, [rdi + 0x98]
    mov rax, [rdi + 0xf8]
    mov [rcx - 8], rax
    mov rax, [rdi + 0x80]
    mov [rcx - 16], rax
    mov rax, [rdi + 0xb0]
    mov [rcx - 24], rax
    lea rsp, [rcx - 24]
    mov rax, [rdi + 0x78]
    mov rdx, [rdi + 0x88]
    mov rbx, [rdi + 0x90]
    mov rbp, [rdi + 0xa0]
    mov rsi, [rdi + 0xa8]
    mov r8, [rdi + 0xb8]
    mov r9, [rdi + 0xc0]
    mov r10, [rdi + 0xc8]
    mov r11, [rdi + 0xd0]
    mov r12, [rdi + 0xd8]
    mov r13, [rdi + 0xe0]
    mov r14, [rdi + 0xe8]
    mov r15, [rdi + 0xf0]
    pop rdi
    pop rcx
    ret

// uint64_t vp_pe_call(fn, a, b, c, d, mark): calls the mod; a walk that comes back out of it finds the mark (struct Mark in except.cpp) 32 bytes up.
    .globl vp_pe_call, vp_pe_call_back
    .hidden vp_pe_call, vp_pe_call_back
vp_pe_call:
    push r9
    sub rsp, 32
    mov rax, rdi
    mov r9, r8
    mov r8, rcx
    mov rcx, rsi
    call rax
vp_pe_call_back:
    add rsp, 40
    ret

    .globl vp_pe_copy_begin, vp_pe_copy_end, vp_pe_memcpy, vp_pe_memmove, vp_pe_memset
    .hidden vp_pe_copy_begin, vp_pe_copy_end, vp_pe_memcpy, vp_pe_memmove, vp_pe_memset
vp_pe_copy_begin:
vp_pe_memcpy:
vp_pe_memmove:
    mov r9, rdi
    mov r10, rsi
    mov rax, rcx
    mov r11, rcx
    sub r11, rdx
    mov rdi, rcx
    mov rsi, rdx
    mov rcx, r8
    cmp r11, r8
    jb 1f
    rep movsb
    mov rdi, r9
    mov rsi, r10
    ret
1:  lea rdi, [rdi + r8 - 1]
    lea rsi, [rsi + r8 - 1]
    std
    rep movsb
    cld
    mov rdi, r9
    mov rsi, r10
    ret
vp_pe_memset:
    mov r9, rdi
    mov r10, rsi
    mov r11, rcx
    mov rdi, rcx
    mov eax, edx
    mov rcx, r8
    rep stosb
    mov rdi, r9
    mov rax, r11
    ret
vp_pe_copy_end:

// int (to, from, n), System V: 0 when a fault came, fault_handle() leads there
    .globl vp_pe_try_copy, vp_pe_try_end, vp_pe_try_failed
    .hidden vp_pe_try_copy, vp_pe_try_end, vp_pe_try_failed
vp_pe_try_copy:
    mov rcx, rdx
    rep movsb
vp_pe_try_end:
    mov eax, 1
    ret
vp_pe_try_failed:
    xor eax, eax
    ret

    .globl vp_pe_probe, vp_pe_probe_fault, vp_pe_probe_back
    .hidden vp_pe_probe, vp_pe_probe_fault, vp_pe_probe_back
vp_pe_probe:
    push rbp
    push rbx
    push r12
    push r13
    push r14
    push r15
    push rsi
    mov [rdx], rsp
    .irp i, 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
    movups xmm\i, [rdi + 144 + 16 * \i]
    .endr
    mov rax, [rdi]
    mov rcx, [rdi + 8]
    mov rdx, [rdi + 16]
    mov rbx, [rdi + 24]
    mov rbp, [rdi + 40]
    mov rsi, [rdi + 48]
    .irp i, 8,9,10,11,12,13,14,15
    mov r\i, [rdi + 8 * \i]
    .endr
    mov rdi, [rdi + 56]
vp_pe_probe_fault:
    cmp byte ptr ds:[16], 0
vp_pe_probe_back:
    push rax
    mov rax, [rsp + 8]
    mov [rax + 8], rcx
    mov [rax + 16], rdx
    mov [rax + 24], rbx
    mov [rax + 40], rbp
    mov [rax + 48], rsi
    mov [rax + 56], rdi
    .irp i, 8,9,10,11,12,13,14,15
    mov [rax + 8 * \i], r\i
    .endr
    pop rcx
    mov [rax], rcx
    .irp i, 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
    movups [rax + 144 + 16 * \i], xmm\i
    .endr
    pop rsi
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    pop rbp
    ret
    .section .note.GNU-stack,"",@progbits
