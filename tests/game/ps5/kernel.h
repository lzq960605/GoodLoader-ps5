// what the loader uses of the console SDK's ps5/kernel.h; loader_test.c plays the kernel
#pragma once
#include <stdint.h>
#include <sys/types.h>
extern const off_t KERNEL_OFFSET_PROC_P_PID, KERNEL_OFFSET_PROC_P_VMSPACE, KERNEL_OFFSET_VMSPACE_VM_PMAP;
int kernel_copyin(const void* from, intptr_t to, size_t n);
int kernel_copyout(intptr_t from, void* to, size_t n);
intptr_t kernel_get_proc(pid_t pid);
uint64_t kernel_get_ucred_authid(pid_t pid);
int kernel_set_ucred_authid(pid_t pid, uint64_t id);
int kernel_get_ucred_caps(pid_t pid, uint8_t caps[16]);
int kernel_set_ucred_caps(pid_t pid, const uint8_t caps[16]);
int kernel_get_vmem_protection(pid_t pid, intptr_t at, size_t n);
int kernel_set_vmem_protection(pid_t pid, intptr_t at, size_t n, int rights);
int kernel_dynlib_handle(pid_t pid, const char* name, uint32_t* handle);
intptr_t kernel_dynlib_dlsym(pid_t pid, uint32_t handle, const char* name);
intptr_t kernel_dynlib_mapbase_addr(pid_t pid, uint32_t handle);
uint32_t kernel_get_fw_version(void);
