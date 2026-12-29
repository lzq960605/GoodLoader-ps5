#pragma once
static inline int mdbg_copyout(pid_t p, intptr_t a, void* b, size_t n) { return (void)p, (void)a, (void)b, (void)n, -1; }
