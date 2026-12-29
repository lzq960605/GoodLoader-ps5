#pragma once
#include <stdint.h>

namespace vp {
namespace pe {

// How the first bytes of the PC game's functions are known when a mod's file has them, one for each of kForms in pc_code.cpp. Made by a tool outside of this project; the bytes themselves are not in here.
constexpr uint64_t kPrintStep = 0x9e3779b97f4a7c15ull;
constexpr uint32_t kPrintLeast = 12;
struct Print { uint8_t n; uint64_t first, whole; }; // of the first 12 and of all n
constexpr Print kPrints[] = {
    {12, 0x83b5933d626bebaf, 0x83b5933d626bebaf}, // 0x0004380
    {12, 0x7e2b1feabff2fc9b, 0x7e2b1feabff2fc9b}, // kPcLockTake
    {16, 0x7e2b1feabff2fc9b, 0x90bef65b2e87320b}, // kPcLockTake
    {18, 0x7e2b1feabff2fc9b, 0xfebec14429ecd889}, // kPcLockTake
    {16, 0x30bcfad9943aad3b, 0x7ffcc61bc9466178}, // kPcWeaponOf
    {12, 0x03c5e2d8e924f502, 0x03c5e2d8e924f502}, // 0x00BF810
    {12, 0x7fa7844b58a4e9f6, 0x7fa7844b58a4e9f6}, // 0x0129270
    {16, 0xcc2a92484246d2ba, 0x5a32a60173679c71}, // kPcHandleOfObject
    {24, 0xcc2a92484246d2ba, 0xb2707e2771d41993}, // kPcHandleOfObject
    {29, 0xcc2a92484246d2ba, 0xbe0d65e2f4ab9d9e}, // kPcHandleOfObject
    {13, 0xacf3fb1b2984234c, 0x5f97bcf750e7b561}, // 0x07A0E80
    {16, 0xacf3fb1b2984234c, 0x940b553f19222cd4}, // 0x07A0E80
    {20, 0xacf3fb1b2984234c, 0x8e1c5bd733c4bca4}, // 0x07A0E80
    {24, 0xacf3fb1b2984234c, 0x1d3eb04f3b37971b}, // 0x07A0E80
    {28, 0xacf3fb1b2984234c, 0x47c220e16ae70397}, // 0x07A0E80
    {12, 0xa3d9e6a9acf92fe7, 0xa3d9e6a9acf92fe7}, // 0x08D04C0
    {12, 0x1276975f76e9df46, 0x1276975f76e9df46}, // 0x08F8C70
    {15, 0x39e32530a897f15d, 0x012f7362cea7a9ee}, // kPcLayout
    {19, 0x39e32530a897f15d, 0x9e8bd565607d94e0}, // kPcLayout
    {22, 0xd7fcc19c78cc7636, 0xacdca208644303c5}, // kPcCameraSwitch
    {12, 0xd0342a957ce01057, 0xd0342a957ce01057}, // 0x0B7C910
    {12, 0x119bcbdb9014f0aa, 0x119bcbdb9014f0aa}, // 0x0B7C990
    {12, 0x2c8c8d017768895a, 0x2c8c8d017768895a}, // 0x0B7C9E0
    {12, 0x4490acd0ffb4312c, 0x4490acd0ffb4312c}, // 0x0B7CA10
    {12, 0x2a96ed973304dadd, 0x2a96ed973304dadd}, // 0x0B7CA30
    {12, 0xc94524a924bb0e19, 0xc94524a924bb0e19}, // 0x0B7CA60
    {12, 0x7bd3cd430dee6b9a, 0x7bd3cd430dee6b9a}, // 0x0BFE920
    {12, 0x4f3eeabe643622ea, 0x4f3eeabe643622ea}, // kPcBlipName
    {16, 0x4f3eeabe643622ea, 0xb61b75de403b3be2}, // kPcBlipName
    {21, 0x4f3eeabe643622ea, 0xc6d470120ca3adbf}, // kPcBlipName
    {12, 0x07d0c8e019db4696, 0x07d0c8e019db4696}, // 0x0DAABA0
    {12, 0x53ed82aa135117b3, 0x53ed82aa135117b3}, // 0x0FE83B0
    {12, 0xc8247a3ab58a77a4, 0xc8247a3ab58a77a4}, // 0x11FC930
    {16, 0xf8ed41e273a8e304, 0xb1398f3aa0848490}, // 0x13B41F0
    {12, 0x6a11ed5d1ad5b6d7, 0x6a11ed5d1ad5b6d7}, // kPcBlipOf
    {12, 0x0fdbb5ddbb014576, 0x0fdbb5ddbb014576}, // 0x15A4F20
    {16, 0x3d03cf6d1aec16ac, 0xd1e80a60e0d2b2cd}, // 0x19E4DD0
    {20, 0x3d03cf6d1aec16ac, 0x8145e6420a8bb0b5}, // 0x19E4DD0
    {21, 0x3d03cf6d1aec16ac, 0x1af1795e665f2bc2}, // 0x19E4DD0
    {16, 0x994a7518bef1d5f4, 0x95e773ce43f2b710}, // 0x19E4E60
    {18, 0x994a7518bef1d5f4, 0x37176b1a57d556a6}, // 0x19E4E60
    {16, 0x6360e1d2973ff081, 0xddebae51ec8d9585}, // 0x19E50C0
    {14, 0x88ba74a619607bfd, 0x0926605bf52372ed}, // 0x1A67930
    {16, 0x88ba74a619607bfd, 0x1b1f9d99206155a9}, // 0x1A67930
    {20, 0x88ba74a619607bfd, 0x7a20861d5dcc18cb}, // 0x1A67930
    {24, 0x88ba74a619607bfd, 0xcd59eeb9486a0172}, // 0x1A67930
    {16, 0xbd019b51b87046f7, 0xce3f47801900a493}, // 0x1AD8A60
    {19, 0xef2f4be4586a8027, 0x8ca1d26c0008cd10}, // kPcEvent
    {12, 0xb4a21271ee9faefb, 0xb4a21271ee9faefb}, // 0x1D82990
    {12, 0x1d230472233f9c3b, 0x1d230472233f9c3b}, // 0x1F6D020
    {16, 0x30bcfad9943aad3b, 0xc23ff37e92cfe227}, // 0x205D410
    {16, 0x3173a925c7a62ec0, 0x70571ef3f9e0efe6}, // kPcButtons
    {16, 0xdfaca766b2fa78a3, 0x5a1c5e5c309b7294}, // 0x2772770
    {15, 0x1593f33f44f0b75c, 0xe963a50fee81d50a}, // 0x2778940
    {16, 0xc960a36d5e38d2c0, 0xa10da2e46d06e98c}, // 0x2799220
    {14, 0x7681cd6f0deca884, 0x64ae9ec891e28f85}, // 0x27993D0
    {16, 0x0782c1acfd17616c, 0xe86caa63cf18073c}, // 0x27AB720
    {20, 0x0782c1acfd17616c, 0xc669fc82432605fa}, // 0x27AB720
    {30, 0x0782c1acfd17616c, 0x886f42784f815a83}, // 0x27AB720
    {12, 0xf0442ca5619f5096, 0xf0442ca5619f5096}, // 0x2EB6CA0
    {12, 0x9264a2d04189b964, 0x9264a2d04189b964}, // 0x2EB7360
    {12, 0xbfa2c5a523624949, 0xbfa2c5a523624949}, // 0x2EBA520
    {12, 0xf44e076695a5b511, 0xf44e076695a5b511}, // 0x2EC22C0
    {12, 0x4c423bdffa8ac924, 0x4c423bdffa8ac924}, // 0x2EC2410
    {12, 0xbe9d88c2fdcd7119, 0xbe9d88c2fdcd7119}, // 0x3338D40
    {16, 0x292cf2a079b7b3f9, 0xf19fbea577fa51fa}, // kPcString
    {24, 0x292cf2a079b7b3f9, 0x0b42999bf4771002}, // kPcString
    {28, 0x292cf2a079b7b3f9, 0xbf3b79c153d1277d}, // kPcString
    {16, 0x30bcfad9943aad3b, 0xc38564abad597ebb}, // 0x381A110
    {16, 0x48597a76dbebb5fa, 0x59fcab68938cc605}, // kPcOutfitBuilt
    {29, 0x48597a76dbebb5fa, 0x9b302f8193e87146}, // kPcOutfitBuilt
    {16, 0x7e2b1feabff2fcdb, 0x9939ed2dd88ba83e}, // kPcUnfitPart
    {24, 0x7e2b1feabff2fcdb, 0x2e69ce7d35dd7b24}, // kPcUnfitPart
    {22, 0xef2f4be4586a8027, 0x6c0067ad0fa80121}, // 0x3D1E560
    {15, 0x220a74bcc967f353, 0xf28101f270a70f3c}, // kPcSetMission
    {16, 0x2bddfcee73c7fa8b, 0xd33352ab80ec6219}, // kPcPlayerNative
    {12, 0x2ad4843bd26147b0, 0x2ad4843bd26147b0}, // 0x4D9C130
    {12, 0x895b10b012cf3ff8, 0x895b10b012cf3ff8}, // kPcLockFree
    {16, 0x895b10b012cf3ff8, 0x7db43f3c3e9d6a5e}, // kPcLockFree
    {12, 0xef2f4be4586a8027, 0xef2f4be4586a8027}, // kPcEvalPose
    {12, 0xde851eb4dd955013, 0xde851eb4dd955013}, // 0x50AB0D0
    {12, 0x23d695a43a1bece6, 0x23d695a43a1bece6}, // 0x526E340
    {16, 0xb0ec9059c6ef265a, 0xb4399b7f3536d96b}, // 0x5B56080
    {18, 0xb0ec9059c6ef265a, 0x811448eac37b42a7}, // 0x5B56080
    {0, 0x0000000000000000, 0x0000000000000000}, // 0x2EB6D14
    {0, 0x0000000000000000, 0x0000000000000000}, // kPcUpdateEnter
    {0, 0x0000000000000000, 0x0000000000000000}, // kPcUpdateLeave
    {0, 0x0000000000000000, 0x0000000000000000}, // kPcUpdateFind
};
inline uint64_t print_of(const uint8_t* p, uint32_t n) {
    uint64_t h = 0;
    while (n--) h = h * kPrintStep + *p++ + 1;
    return h;
}

}
}
