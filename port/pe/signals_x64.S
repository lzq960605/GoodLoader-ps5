    .intel_syntax noprefix
    .text

// (signal, info, context), System V: what the console calls. A thread that runs mods has a stack for signals (signals.cpp), and the kernel begins at its top with every fault, whatever still lies
// there. What a mod does in its handlers may take long, switch fibers and fault again. So all of it moves to the stack of the faulting code, unless that is what is missing, and back for the way out.
    .globl vp_pe_signal
    .hidden vp_pe_signal
vp_pe_signal:
    push rbp
    mov rbp, rsp
    push rbx
    sub rsp, 56             // struct SignalCall
    mov [rsp], rdi
    mov [rsp + 8], rsi
    mov [rsp + 16], rdx
    mov rbx, rsp
    mov rdi, rsp
    call vp_pe_signal_moves
    mov rsp, rax
    mov rdi, rax
    call vp_pe_on_signal
    mov rdi, rsp
    mov rsi, rbx
    call vp_pe_signal_back
    mov rsp, rbx
    add rsp, 56
    pop rbx
    pop rbp
    ret
    .section .note.GNU-stack,"",@progbits
