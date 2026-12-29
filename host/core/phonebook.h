#pragma once
#include <stdint.h>

namespace vp {

// What the player's phone holds, read from the memory of the game's scripts; nothing here writes. Shapes and meanings are
// ViceHook's (sdk/inc/main.h, "The in-game phone"). Each gives how many there are, -1 when it can't be read now:
// phonebook_why() then says why.
struct PhoneThread { uint32_t thread; int32_t messages; uint32_t newest; int32_t unread; };
struct PhoneContact { uint32_t contact; int32_t sim_count; uint32_t sims[4]; };
struct PhoneSim { uint32_t sim, lead, newest; };
int phonebook_threads(PhoneThread* out, int cap);
int phonebook_messages(uint32_t thread, uint32_t* out, int cap);
int phonebook_message_state(uint32_t message);
int phonebook_contacts(PhoneContact* out, int cap);
int phonebook_sims(PhoneSim* out, int cap);
int phonebook_sim_threads(uint32_t sim, uint32_t* out, int cap);

enum { kCallNone, kCallRinging, kCallDialing, kCallTalking, kCallEnded };
enum { kCallIncoming = 1, kCallOutgoing };
enum { kCallHeard = 1, kCallNotAnswered, kCallHungUp };
struct PhoneCall {
    int32_t state;
    uint32_t contact;
    int32_t direction, end;
    uint32_t set, conversation;
    int32_t handle, phase;
    uint32_t flags;
    int32_t reserved[4];
};
static_assert(sizeof(PhoneCall) == 52, "ViceHook's");
int phonebook_call(PhoneCall* out);  // 1 during a call, 0 when there is none
void phonebook_frame();              // follows the call between two questions

const char* phonebook_why();

}
