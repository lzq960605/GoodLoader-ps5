#pragma once
#include <netinet/in.h>
#include <signal.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#ifndef IPV6_PKTINFO
#define IPV6_PKTINFO 46
#endif
#define CHANNEL_WORDS 5
#define CHANNEL_SIZE_AT 12
#define CHANNEL_SIZE 0x4000

typedef int (*ChannelSet)(int socket, int level, int option, const void* value, socklen_t size);

static int channel_rest(const int* sockets, uint64_t pipe, ChannelSet set) {
    const uint32_t nothing[CHANNEL_WORDS] = {CHANNEL_SIZE};
    const uint64_t at = pipe + CHANNEL_SIZE_AT;
    uint32_t where[CHANNEL_WORDS] = {0};
    if (!sockets || sockets[0] < 0 || sockets[1] < 0 || pipe >> 48 != 0xffff) return -1;
    memcpy(where, &at, sizeof at);
    if (set(sockets[0], IPPROTO_IPV6, IPV6_PKTINFO, where, sizeof where)) return -1;
    return set(sockets[1], IPPROTO_IPV6, IPV6_PKTINFO, nothing, sizeof nothing) ? -1 : 0;
}

#ifdef __PROSPERO__
#include <ps5/payload.h>
static void kernel_rest(void) {
    const payload_args_t* const args = payload_get_args();
    if (args) channel_rest(args->rwpair, (uint64_t)args->kpipe_addr, (ChannelSet)setsockopt);
}
#elif !defined(kernel_rest)
static inline void kernel_rest(void) {}
#endif

// The channel is a pipe whose buffer points wherever the last copy went. When the program ends like that, the kernel frees that place as if it were the pipe's own memory: this has switched consoles off.
// So it is at rest whenever nothing is copied: every wait of the main thread is a nap, and every way out goes through here. (atexit: the start code reads the kernel once more after main.)
static void nap(unsigned ms) {
    kernel_rest();
    usleep(ms * 1000);
}
static void rest_and_die(int number) {
    kernel_rest();
    signal(number, SIG_DFL), raise(number);
}
static void rest_at_the_end(void) {
    static const int kSignals[] = {SIGHUP, SIGINT, SIGQUIT, SIGILL, SIGABRT, SIGFPE, SIGBUS, SIGSEGV, SIGTERM};
    atexit(kernel_rest);
    for (size_t i = 0; i < sizeof kSignals / sizeof *kSignals; i++) signal(kSignals[i], rest_and_die);
}
