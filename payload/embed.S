    .section .rodata
    .globl vp_host_begin, vp_host_end
    .balign 16
vp_host_begin:
    .incbin VP_HOST_BIN
vp_host_end:
    .section .note.GNU-stack,"",@progbits
