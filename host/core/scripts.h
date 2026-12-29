#pragma once
#include <stdint.h>

namespace vp {

struct ScriptsGame {
    uint64_t pool, count;          // the game's script threads: pointer to the list of them, and how many it holds
    uint64_t call;                 // void (context, function, argc, args, ret, retc)
    uint64_t heap, heap_size;      // pointer to the memory of the scripts' heaps, and its size
    uint64_t heaps;                // three pointers in a row to the books of those heaps
    uint64_t array_type;           // the type record every array has
};
void scripts_install(const ScriptsGame& game);

// The running scripts, read from the game's own list: its two natives for that share one place in the list with the
// game's scripts, and would move it under them.
int scripts_running(uint32_t* ids, uint32_t* names, int cap);
// Where the script thread ID keeps the statics of PROGRAM (0: its own); null when it doesn't run or doesn't use it.
uint8_t* scripts_statics(uint32_t id, uint32_t program);
// A program (by the hash of its name) as a running script has it, 0 when none has.
uint64_t scripts_program(uint32_t name);
// Calls the function at OFFSET of PROGRAM in the script we run in. Null when it returned, else why not.
const char* scripts_call(uint32_t program, uint32_t offset, const uint64_t* args, int argc, uint64_t* ret, int retc);
// Until the next call with 0, natives take us for the script thread ID.
bool scripts_stand_for(uint32_t id);

// Reading what the scripts keep in their heap. The game moves things in it when it tidies up: what one of these gave
// holds only while still() says so.
constexpr uint64_t kScriptHeader = ~uint64_t{0} >> 8;
struct ScriptType { uint32_t program, near_to; uint64_t identity; };
uint64_t scripts_type(const ScriptType& type);  // the type's record, 0 while no running script has the program
struct ScriptHeap { uint64_t begin, end, turn; };
bool scripts_heap(ScriptHeap* out);  // false: not there yet, or the game is tidying it up just now
bool scripts_still(const ScriptHeap& heap);
// An object of the type TYPE at P with SIZE bytes behind its header; an array there whose elements are of the type ELEMENT
// (0: any) and SIZE bytes each.
bool scripts_object(const ScriptHeap& heap, uint64_t p, uint64_t type, uint32_t size);
struct ScriptArray { const uint8_t* items; uint32_t length; };
bool scripts_array(const ScriptHeap& heap, uint64_t p, uint64_t element, uint32_t size, ScriptArray* out);
uint64_t scripts_array_type();
constexpr uint64_t kArrayElement = 0x20, kArrayItems = 0x28;

}
