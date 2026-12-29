#pragma once
/* stands in for the console SDK, so that the loader's headers compile on a Mac; nothing here is ever called */
#include <stdint.h>
#include <sys/types.h>
#define KERN_PROC_VMMAP 32
struct kinfo_vmentry { int kve_structsize, kve_protection; uint64_t kve_start, kve_end; char kve_path[1024]; };
static uint64_t KERNEL_OFFSET_PROC_P_PID, KERNEL_OFFSET_PROC_P_VMSPACE, KERNEL_OFFSET_VMSPACE_VM_PMAP;
static inline uint64_t kernel_get_ucred_authid(pid_t p) { return (void)p, 0; }
static inline int kernel_get_ucred_caps(pid_t p, uint8_t c[16]) { return (void)p, (void)c, -1; }
static inline int kernel_set_ucred_authid(pid_t p, uint64_t v) { return (void)p, (void)v, -1; }
static inline int kernel_set_ucred_caps(pid_t p, const uint8_t c[16]) { return (void)p, (void)c, -1; }
static inline intptr_t kernel_get_proc(pid_t p) { return (void)p, 0; }
static inline int kernel_copyout(intptr_t a, void* b, size_t n) { return (void)a, (void)b, (void)n, -1; }
static inline int kernel_copyin(const void* a, intptr_t b, size_t n) { return (void)a, (void)b, (void)n, -1; }
static inline int kernel_get_vmem_protection(pid_t p, intptr_t a, size_t n) { return (void)p, (void)a, (void)n, -1; }
static inline int kernel_set_vmem_protection(pid_t p, intptr_t a, size_t n, int v) { return (void)p, (void)a, (void)n, (void)v, -1; }
