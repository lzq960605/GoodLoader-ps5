// the two records of the console's sysctl that the loader reads (FreeBSD's own are longer)
#pragma once
#include <stdint.h>
#include <sys/sysctl.h>
#define KERN_PROC_PROC 8
#define KERN_PROC_VMMAP 32
#define kinfo_proc console_proc // the Mac has one of its own
struct kinfo_proc { int ki_structsize, ki_pid; char ki_comm[20]; };
struct kinfo_vmentry { int kve_structsize, kve_protection; uint64_t kve_start, kve_end; char kve_path[1]; };
