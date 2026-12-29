#pragma once
#include <stdint.h>

namespace vp {
namespace pe {

struct SigAction {
    void* handler;
    int32_t flags;
    uint32_t mask[4];
};
using SigActionFn = int (*)(int sig, const SigAction* now, SigAction* before);

struct SigStack { void* at; uint64_t size; int32_t flags; };
using SigStackFn = int (*)(const SigStack* now, SigStack* before);

bool signals_install(SigActionFn fn, SigStackFn stack); // stack: sigaltstack, may be null
void signals_thread(); // a mod is about to run on this thread: once it gets a stack for signals
bool on_signal_stack(); // the caller runs there: only while a mod deals with a stack that is used up

}
}
