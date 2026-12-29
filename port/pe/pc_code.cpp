#include "pc_code.h"

#include <string.h>

#include "../win32/pcimage.h"
#include "abi.h"
#include "pc_blips.h"
#include "pc_camera.h"
#include "pc_crowd.h"
#include "pc_lock.h"
#include "pc_menu.h"
#include "pc_money.h"
#include "pc_places.h"
#include "pc_player.h"
#include "pc_pose.h"
#include "pc_prints.h"
#include "pc_script.h"
#include "pc_tick.h"
#include "pc_tuning.h"
#include "pc_weather.h"
#include "pc_world.h"
#include "../../host/core/world.h"

namespace vp {
namespace pe {
namespace {

constexpr uint32_t kNoTransactionAt = 0xAB3CD80;
constexpr uint32_t kNewIdAt = 0xABB6900;
constexpr uint32_t kCurrencyTableAt = 0xABB75A0;

constexpr uint32_t kJumpSize = 14;

// The places of the PC game's functions that ours stand in for. A jump to ours lies there, until a mod's own file shows the first bytes that the PC game has there.
struct Place { uint32_t rva; PcCall call; };
constexpr Place kPlaces[] = {
    {0x0004380, PcCall::Nothing}, {kPcScriptProgram, PcCall::ScriptProgram}, {kPcLockTake, PcCall::LockTake}, {kPcWeaponOf, PcCall::WeaponOf}, {0x00BF810, PcCall::ModelInfo},
    {0x0129270, PcCall::Ready}, {0x0129282, PcCall::Ready}, {kPcHandleOfObject, PcCall::HandleOfObject}, {0x04372D0, PcCall::PedEntity}, {0x07A0E80, PcCall::PieceLoad},
    {0x07BA630, PcCall::EntityObject}, {0x08D04C0, PcCall::Copy16}, {0x08F8C70, PcCall::FindSlots}, {kPcLayout, PcCall::MenuLayout}, {kPcCameraSwitch, PcCall::Nothing},
    {0x0B7C910, PcCall::Bank}, {0x0B7C990, PcCall::Stash}, {0x0B7C9E0, PcCall::Cash}, {0x0B7CA10, PcCall::InventoryCash}, {0x0B7CA30, PcCall::Total}, {0x0B7CA60, PcCall::Hud},
    {0x0B7CA90, PcCall::InventoryCash}, {0x0BFE920, PcCall::FreeChange}, {kPcBlipName, PcCall::BlipName}, {kPcStringFree, PcCall::StringFree}, {0x0D35050, PcCall::VehicleObject},
    {0x0DAABA0, PcCall::Commit}, {0x0FE83B0, PcCall::PiecesOf}, {0x1244DC0, PcCall::PartIn}, {0x13B41F0, PcCall::Copy4}, {kPcBlipOf, PcCall::BlipOf}, {0x15A4F20, PcCall::AddChange},
    {0x19E4DD0, PcCall::PieceReady}, {0x19E4E60, PcCall::PutOn}, {0x19E50C0, PcCall::TakeOffItem}, {0x1A67930, PcCall::PieceKeyOf}, {0x1AD8A60, PcCall::OutfitTieAsWorn},
    {0x1AD8D40, PcCall::OutfitNew}, {0x1AD8E10, PcCall::OutfitTie}, {kPcEvent, PcCall::MenuEvent}, {0x1D82990, PcCall::Remove}, {kPcHandleOf, PcCall::HandleOf}, {0x205D410, PcCall::Unpin},
    {kPcButtons, PcCall::MenuButtons}, {0x27724C0, PcCall::OutfitFree}, {0x2772770, PcCall::OutfitFill}, {0x2778940, PcCall::LookFile}, {0x2799220, PcCall::OutfitFreeBy},
    {0x27993D0, PcCall::OutfitBuild}, {0x27AB720, PcCall::TakeOff}, {0x2EB6CA0, PcCall::ItemLookup}, {0x2EB7360, PcCall::ForEach}, {0x2EBA520, PcCall::MakeChange},
    {0x2EC22C0, PcCall::FindRemovals}, {0x2EC2410, PcCall::NewTransaction}, {0x2EC47E0, PcCall::Pay}, {0x2FA9450, PcCall::Copy20}, {0x3338D40, PcCall::CurrencyDef},
    {kPcString, PcCall::String}, {0x3816DB0, PcCall::PartSlots}, {0x3817190, PcCall::SlotParts}, {0x381A110, PcCall::Pin}, {kPcOutfitBuilt, PcCall::OutfitBuilt},
    {kPcUnfitPart, PcCall::UnfitPart}, {0x3D1E560, PcCall::FitPart}, {kPcBoneIndex, PcCall::BoneIndex}, {kPcClosestPed, PcCall::Nobody}, {0x4D9C130, PcCall::Free},
    {0x4D9C150, PcCall::Free}, {kPcLockFree, PcCall::LockLeave}, {kPcEvalPose, PcCall::EvalPose}, {kPcParentOf, PcCall::ParentOf}, {kPcSkeletonOf, PcCall::SkeletonOf},
    {0x4E68150, PcCall::PartsOf}, {0x4E681D0, PcCall::PartsOf}, {kPcBlipsAsked, PcCall::BlipsAsked}, {kPcPedsNear, PcCall::PedsNear}, {0x50AB0D0, PcCall::EntityFromHandle},
    {0x50AB0F0, PcCall::EntityFromHandle}, {kPcPlayerInner, PcCall::PlayerRef}, {0x526E340, PcCall::PedEntity}, {0x5B56080, PcCall::LookKey},
    {0x2EB6D14, PcCall::ItemLookup}, {kPcUpdateEnter, PcCall::ScriptEnter}, {kPcUpdateLeave, PcCall::ScriptLeave}, {kPcUpdateFind, PcCall::ScriptFind},
};

// Most mods compare the first bytes of a function before they call it. They bring those bytes themselves: known by their fingerprint (pc_prints.h) they are taken out of the mod's file and laid down, and the
// place runs through them. So there is one form for each length that mods bring: how it goes on behind the first n bytes. It ends the instruction they may stop in and takes back what they did; then
// comes the jump to ours, unless it ends by itself. Lengths begin at 12, fewer could be guessed back from their fingerprint. 0: code of our own that is always there.
struct Form { uint32_t rva; uint8_t n, size; bool ends; uint8_t tail[72]; };
constexpr Form kForms[] = {
    {0x0004380, 12, 0, true, {}},
    {kPcLockTake, 12, 12, false, {0x48, 0x83, 0xC4, 0x28, 0x5B, 0x5D, 0x5F, 0x5E, 0x41, 0x5E, 0x41, 0x5F}},
    {kPcLockTake, 16, 11, false, {0x83, 0xC4, 0x28, 0x5B, 0x5D, 0x5F, 0x5E, 0x41, 0x5E, 0x41, 0x5F}},
    {kPcLockTake, 18, 12, false, {0x48, 0x83, 0xC4, 0x28, 0x5B, 0x5D, 0x5F, 0x5E, 0x41, 0x5E, 0x41, 0x5F}},
    {kPcWeaponOf, 16, 15, false, {0x1F, 0, 0x48, 0x83, 0xC4, 0x28, 0x5B, 0x5F, 0x5E, 0x41, 0x5C, 0x41, 0x5E, 0x41, 0x5F}},
    {0x00BF810, 12, 8, false, {0, 0, 0, 0, 0x5B, 0x5D, 0x5F, 0x5E}},
    {0x0129270, 12, 3, true, {0xC0, 0xEB, 0x03}},
    {kPcHandleOfObject, 16, 9, false, {0x48, 0x83, 0xC4, 0x38, 0x5B, 0x5F, 0x5E, 0x41, 0x5E}},
    {kPcHandleOfObject, 24, 10, false, {0, 0x48, 0x83, 0xC4, 0x38, 0x5B, 0x5F, 0x5E, 0x41, 0x5E}},
    {kPcHandleOfObject, 29, 15, false, {0x48, 0x89, 0xF9, 0x48, 0x89, 0xF2, 0x48, 0x83, 0xC4, 0x38, 0x5B, 0x5F, 0x5E, 0x41, 0x5E}},
    {0x07A0E80, 13, 13, false, {0, 0, 0, 0, 0x49, 0x89, 0xC1, 0x48, 0x83, 0xC4, 0x78, 0x5F, 0x5E}},
    {0x07A0E80, 16, 10, false, {0, 0x49, 0x89, 0xC1, 0x48, 0x83, 0xC4, 0x78, 0x5F, 0x5E}},
    {0x07A0E80, 20, 9, false, {0x49, 0x89, 0xC1, 0x48, 0x83, 0xC4, 0x78, 0x5F, 0x5E}},
    {0x07A0E80, 24, 16, false, {0, 0, 0, 0, 0x48, 0x89, 0xF9, 0x49, 0x89, 0xC1, 0x48, 0x83, 0xC4, 0x78, 0x5F, 0x5E}},
    {0x07A0E80, 28, 12, false, {0x48, 0x89, 0xF9, 0x49, 0x89, 0xC1, 0x48, 0x83, 0xC4, 0x78, 0x5F, 0x5E}},
    {0x08D04C0, 12, 5, true, {0xC0, 0x0F, 0x11, 0x01, 0xC3}},
    {0x08F8C70, 12, 15, false, {0xC4, 0, 0, 0, 0, 0x5B, 0x5D, 0x5F, 0x5E, 0x41, 0x5C, 0x41, 0x5E, 0x41, 0x5F}},
    {kPcLayout, 15, 16, false, {0, 0, 0, 0, 0x48, 0x81, 0xC4, 0x38, 0x01, 0, 0, 0x5B, 0x5F, 0x5E, 0x41, 0x5E}},
    {kPcLayout, 19, 12, false, {0x48, 0x81, 0xC4, 0x38, 0x01, 0, 0, 0x5B, 0x5F, 0x5E, 0x41, 0x5E}},
    {kPcCameraSwitch, 22, 8, true, {0x48, 0x83, 0xC4, 0x20, 0x5B, 0x5F, 0x5E, 0xC3}},
    {0x0B7C910, 12, 3, false, {0x83, 0xC4, 0x28}},
    {0x0B7C990, 12, 3, false, {0x83, 0xC4, 0x28}},
    {0x0B7C9E0, 12, 3, false, {0x83, 0xC4, 0x28}},
    {0x0B7CA10, 12, 11, true, {0, 0, 0, 0, 0xEB, 0x03, 0xCC, 0xCC, 0xCC, 0xEB, 0x69}},
    {0x0B7CA30, 12, 3, false, {0x83, 0xC4, 0x28}},
    {0x0B7CA60, 12, 6, false, {0x20, 0, 0x48, 0x83, 0xC4, 0x48}},
    {0x0BFE920, 12, 10, false, {0x83, 0xC4, 0x20, 0x5B, 0x5F, 0x5E, 0x41, 0x5E, 0x41, 0x5F}},
    {kPcBlipName, 12, 8, false, {0, 0x48, 0x83, 0xC4, 0x20, 0x5B, 0x5F, 0x5E}},
    {kPcBlipName, 16, 7, false, {0x48, 0x83, 0xC4, 0x20, 0x5B, 0x5F, 0x5E}},
    {kPcBlipName, 21, 13, false, {0x48, 0x89, 0xF1, 0x48, 0x89, 0xFA, 0x48, 0x83, 0xC4, 0x20, 0x5B, 0x5F, 0x5E}},
    {0x0DAABA0, 12, 8, false, {0xC1, 0x48, 0x83, 0xC4, 0x20, 0x5B, 0x5F, 0x5E}},
    {0x0FE83B0, 12, 0, false, {}},
    {0x11FC930, 12, 9, true, {0, 0, 0, 0xB8, 0xFF, 0xFF, 0xFF, 0xFF, 0xC3}},
    {0x13B41F0, 16, 0, true, {}},
    {kPcBlipOf, 12, 7, false, {0x89, 0xF1, 0x48, 0x83, 0xC4, 0x20, 0x5E}},
    {0x15A4F20, 12, 12, false, {0x48, 0x81, 0xC4, 0x18, 0x02, 0, 0, 0x5B, 0x5F, 0x5E, 0x41, 0x5E}},
    {0x19E4DD0, 16, 7, false, {0xC0, 0x48, 0x83, 0xC4, 0x28, 0x5F, 0x5E}},
    {0x19E4DD0, 20, 9, false, {0x48, 0x89, 0xF1, 0x48, 0x83, 0xC4, 0x28, 0x5F, 0x5E}},
    {0x19E4DD0, 21, 13, false, {0, 0, 0, 0, 0x48, 0x89, 0xD1, 0x48, 0x83, 0xC4, 0x30, 0x5F, 0x5E}},
    {0x19E4E60, 16, 12, false, {0, 0, 0x48, 0x81, 0xC4, 0x90, 0, 0, 0, 0x5B, 0x5F, 0x5E}},
    {0x19E4E60, 18, 10, false, {0x48, 0x81, 0xC4, 0x90, 0, 0, 0, 0x5B, 0x5F, 0x5E}},
    {0x19E50C0, 16, 12, false, {0, 0, 0, 0, 0x48, 0x83, 0xC4, 0x30, 0x5B, 0x5D, 0x5F, 0x5E}},
    {0x1A67930, 14, 8, false, {0x48, 0x83, 0xC4, 0x28, 0x5B, 0x5D, 0x5F, 0x5E}},
    {0x1A67930, 16, 8, false, {0x48, 0x83, 0xC4, 0x28, 0x5B, 0x5D, 0x5F, 0x5E}},
    {0x1A67930, 20, 8, false, {0x48, 0x83, 0xC4, 0x28, 0x5B, 0x5D, 0x5F, 0x5E}},
    {0x1A67930, 24, 10, false, {0, 0x03, 0x48, 0x83, 0xC4, 0x28, 0x5B, 0x5D, 0x5F, 0x5E}},
    {0x1AD8A60, 16, 0, true, {}},
    {kPcEvent, 19, 19, false, {0x48, 0x81, 0xC4, 0x78, 0x01, 0, 0, 0x5B, 0x5D, 0x5F, 0x5E, 0x41, 0x5C, 0x41, 0x5D, 0x41, 0x5E, 0x41, 0x5F}},
    {0x1D82990, 12, 11, false, {0x20, 0, 0x48, 0x83, 0xC4, 0x68, 0x5B, 0x5F, 0x5E, 0x41, 0x5E}},
    {0x1F6D020, 12, 5, true, {0x48, 0x83, 0xC4, 0x28, 0xC3}},
    {0x205D410, 16, 13, false, {0x48, 0x83, 0xC4, 0x28, 0x5B, 0x5F, 0x5E, 0x41, 0x5C, 0x41, 0x5E, 0x41, 0x5F}},
    {kPcButtons, 16, 10, false, {0x48, 0x89, 0xF9, 0x48, 0x83, 0xC4, 0x30, 0x5B, 0x5F, 0x5E}},
    {0x2772770, 16, 22, false, {0, 0, 0, 0x48, 0x81, 0xC4, 0xA8, 0, 0, 0, 0x5B, 0x5F, 0x5E, 0x41, 0x5C, 0x41, 0x5D, 0x41, 0x5E, 0x41, 0x5F, 0x5D}},
    {0x2778940, 15, 7, false, {0x48, 0x83, 0xC4, 0x30, 0x5B, 0x5F, 0x5E}},
    {0x2799220, 16, 0, true, {}},
    {0x27993D0, 14, 12, false, {0x48, 0x81, 0xC4, 0x98, 0, 0, 0, 0x5B, 0x5F, 0x5E, 0x41, 0x5E}},
    {0x27AB720, 16, 12, false, {0xF8, 0, 0x48, 0x83, 0xC4, 0x30, 0x5B, 0x5D, 0x5F, 0x5E, 0x41, 0x5E}},
    {0x27AB720, 20, 9, false, {0x83, 0xC4, 0x30, 0x5B, 0x5D, 0x5F, 0x5E, 0x41, 0x5E}},
    {0x27AB720, 30, 10, false, {0x48, 0x83, 0xC4, 0x30, 0x5B, 0x5D, 0x5F, 0x5E, 0x41, 0x5E}},
    {0x2EB6CA0, 12, 3, false, {0, 0x5F, 0x5E}},
    {0x2EB7360, 12, 12, false, {0x48, 0x81, 0xC4, 0xF8, 0, 0, 0, 0x5B, 0x5F, 0x5E, 0x41, 0x5E}},
    {0x2EBA520, 12, 15, false, {0, 0, 0, 0x48, 0x83, 0xC4, 0x48, 0x5B, 0x5D, 0x5F, 0x5E, 0x41, 0x5E, 0x41, 0x5F}},
    {0x2EC22C0, 12, 13, false, {0, 0, 0, 0, 0x5B, 0x5F, 0x5E, 0x41, 0x5C, 0x41, 0x5E, 0x41, 0x5F}},
    {0x2EC2410, 12, 8, false, {0x39, 0xC0, 0x89, 0xC2, 0x48, 0x83, 0xC4, 0x28}},
    {0x3338D40, 12, 2, false, {0, 0x5E}},
    {kPcString, 16, 10, false, {0xC0, 0x48, 0x83, 0xC4, 0x28, 0x5B, 0x5F, 0x5E, 0x41, 0x5E}},
    {kPcString, 24, 16, false, {0xC0, 0x48, 0x89, 0xF9, 0x48, 0x89, 0xF2, 0x48, 0x83, 0xC4, 0x28, 0x5B, 0x5F, 0x5E, 0x41, 0x5E}},
    {kPcString, 28, 18, false, {0x48, 0x89, 0xF9, 0x48, 0x89, 0xF2, 0x41, 0x89, 0xD8, 0x48, 0x83, 0xC4, 0x28, 0x5B, 0x5F, 0x5E, 0x41, 0x5E}},
    {0x381A110, 16, 13, false, {0x48, 0x83, 0xC4, 0x38, 0x5B, 0x5F, 0x5E, 0x41, 0x5C, 0x41, 0x5E, 0x41, 0x5F}},
    {kPcOutfitBuilt, 16, 6, false, {0x48, 0x83, 0xC4, 0x78, 0x5F, 0x5E}},
    {kPcOutfitBuilt, 29, 6, false, {0x48, 0x83, 0xC4, 0x78, 0x5F, 0x5E}},
    {kPcUnfitPart, 16, 11, false, {0x83, 0xC4, 0x68, 0x5B, 0x5D, 0x5F, 0x5E, 0x41, 0x5E, 0x41, 0x5F}},
    {kPcUnfitPart, 24, 20, false, {0x48, 0x89, 0xF1, 0x89, 0xEA, 0x41, 0x89, 0xD8, 0x48, 0x83, 0xC4, 0x68, 0x5B, 0x5D, 0x5F, 0x5E, 0x41, 0x5E, 0x41, 0x5F}},
    {0x3D1E560, 22, 19, false, {0x48, 0x81, 0xC4, 0x58, 0x04, 0, 0, 0x5B, 0x5D, 0x5F, 0x5E, 0x41, 0x5C, 0x41, 0x5D, 0x41, 0x5E, 0x41, 0x5F}},
    {kPcSetMission, 15, 0, true, {}},
    {kPcPlayerNative, 16, 48, true, {0x48, 0x8D, 0x4C, 0x24, 0x20, 0xEB, 0x10, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xE8, 0, 0, 0, 0, 0x0F, 0x10, 0x44, 0x24, 0x20, 0x48, 0x8B, 0x46, 0x08, 0x0F, 0x11, 0, 0x48, 0x83, 0xC4, 0x30, 0x5B, 0x5F, 0x5E, 0xC3}},
    {0x4D9C130, 12, 0, true, {}},
    {kPcLockFree, 12, 6, false, {0, 0, 0, 0, 0, 0}},
    {kPcLockFree, 16, 2, false, {0, 0}},
    {kPcEvalPose, 12, 12, false, {0x5B, 0x5D, 0x5F, 0x5E, 0x41, 0x5C, 0x41, 0x5D, 0x41, 0x5E, 0x41, 0x5F}},
    {0x50AB0D0, 12, 5, true, {0x48, 0x83, 0xC4, 0x28, 0xC3}},
    {0x526E340, 12, 7, true, {0xC9, 0x48, 0x83, 0xC4, 0x20, 0x5E, 0xC3}},
    {0x5B56080, 16, 10, false, {0, 0, 0x48, 0x83, 0xC4, 0x28, 0x5B, 0x5D, 0x5F, 0x5E}},
    {0x5B56080, 18, 8, false, {0x48, 0x83, 0xC4, 0x28, 0x5B, 0x5D, 0x5F, 0x5E}},
    {0x2EB6D14, 0, 2, false, {0x5F, 0x5E}},
    // three functions of our own that mods find by the calls of the script update; the four arguments wait in the room every Windows caller leaves for them
    {kPcUpdateEnter, 0, 70, false, {0x48, 0x89, 0x4C, 0x24, 0x08, 0x48, 0x89, 0x54, 0x24, 0x10, 0x4C, 0x89, 0x44, 0x24, 0x18, 0x4C, 0x89, 0x4C, 0x24, 0x20, 0x48, 0x83, 0xEC, 0x28, 0xEB, 0x07, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC,
                                    0xE8, 0, 0, 0, 0, 0x33, 0xC9, 0x90, 0xE8, 0, 0, 0, 0, 0x48, 0x83, 0xC4, 0x28,
                                    0x48, 0x8B, 0x4C, 0x24, 0x08, 0x48, 0x8B, 0x54, 0x24, 0x10, 0x4C, 0x8B, 0x44, 0x24, 0x18, 0x4C, 0x8B, 0x4C, 0x24, 0x20}},
    {kPcUpdateLeave, 0, 17, false, {0x48, 0x89, 0x4C, 0x24, 0x08, 0x0F, 0x1F, 0x44, 0, 0, 0x48, 0x8D, 0x05, 0, 0, 0, 0}},
    {kPcUpdateFind, 0, 28, false, {0x8B, 0xC1, 0x0F, 0x1F, 0x80, 0, 0, 0, 0, 0x0F, 0x1F, 0x84, 0, 0, 0, 0, 0, 0x66, 0x90, 0x48, 0x8D, 0x0D, 0, 0, 0, 0, 0x8B, 0xC8}},
};

// Instructions that hold the way to a variable or a function of the PC game's, for mods that read it out of there or lead a call to their own function.
struct Op { uint8_t code[4], size, after; };
constexpr Op kLoad64 = {{0x48, 0x8B, 0x05}, 3, 0}, kLoad32 = {{0x8B, 0x05}, 2, 0}, kLoadEdx = {{0x8B, 0x15}, 2, 0}, kLoadReal = {{0xC5, 0xFA, 0x10, 0x05}, 4, 0}, kCompareByte = {{0x80, 0x3D}, 2, 1},
             kStoreZero = {{0xC7, 0x05}, 2, 4}, kLoadWord = {{0x0F, 0xB7, 0x15}, 3, 0}, kLoadR8 = {{0x4C, 0x8B, 0x05}, 3, 0}, kLoadRcx = {{0x48, 0x8B, 0x0D}, 3, 0}, kReturnReal = {{0xF3, 0x0F, 0x10, 0x05}, 4, 0},
             kStoreCl = {{0x88, 0x0D}, 2, 0}, kCall = {{0xE8}, 1, 0}, kJump = {{0xE9}, 1, 0};
struct Points { uint32_t rva; Op op; uint32_t to; };
constexpr Points kWays[] = {
    {0x00FCE84, kLoad64, 0x9DF7A28}, {0x00FCE93, kLoad64, 0x9DF7A30}, {0x06867F6, kLoadEdx, 0x7C22880}, {0x0686807, kLoad64, 0x7C22888}, {0x17F9695, kLoad64, 0x856E340}, {0x2370891, kLoadReal, 0xAB46540}, {0x2370976, kLoad32, 0xAB461E8}, {0x2370E28, kCompareByte, 0xAB461C6}, {0x2370ECF, kLoad32, 0xAB461B0}, {0x2370EEC, kLoad64, 0xAB461C5}, {0x2370F62, kCompareByte, 0xAB461D0}, {0x2370F9B, kCompareByte, 0xAB461CC}, {0x2370FA8, kLoad32, 0xAB46548}, {0x2370FAE, kLoad64, 0xAB46538}, {0x2370FB5, kLoad32, 0xAB4654C}, {0x2371055, kStoreZero, 0xAB461C8}, {0x2371079, kLoad32, 0xAB46418}, {0x23710A9, kLoad32, 0xAB46140}, {0x23710C3, kLoadReal, 0xAB46144}, {0x2B219D1, kLoadWord, 0x7BD5A48}, {0x2B219DD, kLoadR8, 0x7BD5A40}, {0x3E90E17, kCall, 0x3E95DE0}, {0x3E93953, kLoadRcx, 0x3E93F00}, {0x3EB0740, kLoad32, 0x98F84A8},
    {0x11FC93C, kJump, 0x2EC47E0}, {0x1F6D020, kReturnReal, 0xAB46408}, {kPcSetMission, kStoreCl, kPcMissionFlag}, {kPcFrameCall, kCall, kPcScriptUpdate}, {0x3E95144, kCall, 0x2370EB0},
    {kPcCameraUpdate + 10, kJump, kPcCameraSite}, {kPcCameraCall, kCall, kPcCameraSwitch}, {kPcPlayerCall, kCall, kPcPlayerInner},
};

// Code of our own at places that mods reach by their address. Where a mod may lead a call to its own function that call stands where the PC game has it, the rest is as short as it can be.
struct Own { uint32_t rva; uint8_t size, code[64]; };
constexpr Own kOwn[] = {
    {0x00BF864, 7, {0x5B, 0x5D, 0x5F, 0x5E, 0x31, 0xC0, 0xC3}},                     // the end of +0xBF810 and of others below, where their first bytes jump to
    {kPcCameraSwitch + 0x41, 8, {0x83, 0xBE, 0x98, 0, 0, 0, 0x02, 0xC3}},           // the view (+0x98) and its number for the first person
    {0x11FC930, 12, {0x49, 0x83, 0xF9, 0, 0x7F, 0x06, 0xB8, 0xFF, 0xFF, 0xFF, 0xFF, 0xC3}}, // nothing to pay: no transaction
    {0x1F6D028, 1, {0xC3}},
    {0x27AB777, 11, {0x48, 0x83, 0xC4, 0x30, 0x5B, 0x5D, 0x5F, 0x5E, 0x41, 0x5E, 0xC3}},
    {kPcFrameTask, 13, {0x48, 0x83, 0xEC, 0x28, 0x0F, 0xB6, 0x89, 0xF6, 0x06, 0, 0, 0x66, 0x90}}, {kPcFrameTask + 18, 5, {0x48, 0x83, 0xC4, 0x28, 0xC3}},
    {0x384FE10, 7, {0x48, 0x83, 0xC4, 0x78, 0x5F, 0x5E, 0xC3}},
    // pc_tick.cpp fills in where its variables lie: two calls, "the first?", the list of the scripts, how many
    {kPcScriptUpdate, 57, {0x53, 0x56, 0x57, 0x41, 0x56, 0x41, 0x57, 0x48, 0x81, 0xEC, 0xB0, 0, 0, 0, 0x8B, 0xD9, 0xE8, 0, 0, 0, 0, 0xE8, 0, 0, 0, 0, 0x80, 0x3D, 0, 0, 0, 0, 0x01, 0xC6, 0x05, 0, 0, 0, 0, 0,
                           0x75, 0x1F, 0x48, 0x8B, 0x0D, 0, 0, 0, 0, 0x44, 0x0F, 0xB7, 0x05, 0, 0, 0, 0}},
    {kPcScriptUpdate + 0x49, 15, {0x48, 0x81, 0xC4, 0xB0, 0, 0, 0, 0x41, 0x5F, 0x41, 0x5E, 0x5F, 0x5E, 0x5B, 0xC3}},
    {kPcScriptUpdate + 0x6F, 7, {0x83, 0xBF, 0, 0, 0, 0, 0}}, {kPcScriptUpdate + 0x78, 6, {0x8A, 0x87, 0, 0, 0, 0}}, {kPcScriptUpdate + 0x113, 5, {0xE8, 0, 0, 0, 0}}, {kPcScriptUpdate + 0x13A, 5, {0xE8, 0, 0, 0, 0}},
    {0x3E950FF, 3, {0x41, 0x8B, 0xD8}}, {0x3E9513F, 5, {0x8B, 0xC8, 0x41, 0xB0, 0x01}}, {kPcSetMission + 6, 1, {0xC3}},
    {kPcCameraUpdate, 10, {0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xD9, 0x33, 0xC0}}, {kPcCameraSite, 5, {0x48, 0x8B, 0xCB, 0xEB, 0x19}}, {kPcCameraCall + 5, 6, {0x48, 0x83, 0xC4, 0x20, 0x5B, 0xC3}},
    {kPcCameraDone, 6, {0x48, 0x83, 0xC4, 0x20, 0x5B, 0xC3}},
    {kPcPlayerNative, 15, {0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B, 0xD9, 0x48, 0x8D, 0x4C, 0x24, 0x20, 0xEB, 0x18}},
    {kPcPlayerCall + 5, 18, {0x0F, 0x10, 0x44, 0x24, 0x20, 0x48, 0x8B, 0x43, 0x08, 0x0F, 0x11, 0, 0x48, 0x83, 0xC4, 0x30, 0x5B, 0xC3}}, {kPcPlayerNative + 0x47, 2, {0xEB, 0xC7}},
    {kPcLockFree + 0x32, 1, {0xC3}}, {kPcSkeletonOf + 0x50, 1, {0xC3}},
};

struct Span { uint32_t from, to; };
constexpr Span span(const Place& p) { return {p.rva, p.rva + kJumpSize}; }
constexpr Span span(const Form& f) { return {f.rva, f.rva + f.n + f.size + (f.ends ? 0 : kJumpSize)}; }
constexpr Span span(const Points& w) { return {w.rva, w.rva + w.op.size + 4 + w.op.after}; }
constexpr Span span(const Own& o) { return {o.rva, o.rva + o.size}; }
template <class F> constexpr void each_span(F f) {
    for (const auto& p : kPlaces) f(span(p));
    for (const auto& p : kForms) f(span(p));
    for (const auto& p : kWays) f(span(p));
    for (const auto& p : kOwn) f(span(p));
}

struct Fact { uint32_t rva, size; };
constexpr Fact kFacts[] = {{kPcActions, 3432}, {kPcCameraFunctions, 48}, {kPcProperties, 16}, {kPcAtmosphere, 8}, {kPcStoryFlag, 8}, {kPcConditions, 16}, {kPcMissionFlag, 1}, {kPcRelationship, 8}, {kPcLock, kPcLockSize}, {kNoTransactionAt, 4}, {kPcWeather, kWeatherSize}, {kPcPlayer, 8}, {kPcPedGrid, 8}, {kPcItemCatalog, 16}, {kNewIdAt, 16}, {kPcPedPool, 8}, {kCurrencyTableAt, 8}, {kPcObjectPool, 8}, {kPcCarPool, 8}, {kPcScriptHeap, 8}, {kPcScriptHeapSize, 8}};

constexpr void add_pages(VpPcRequest* r, uint32_t from, uint32_t to) {
    const uint32_t begin = from & ~(VP_PC_PAGE - 1), end = (to + VP_PC_PAGE - 1) & ~(VP_PC_PAGE - 1);
    VpPcPiece* const last = r->count ? &r->pieces[r->count - 1] : nullptr;
    if (last && begin <= last->rva + last->size) {
        if (end > last->rva + last->size) last->size = end - last->rva;
    } else r->pieces[r->count++] = {begin, end - begin};
}
constexpr VpPcRequest make_request() {
    VpPcRequest r{VP_PC_MAGIC, 0, kPcRealSize, 0, {}};
    add_pages(&r, 0, kPcHeaderSize);
    for (uint32_t done = 0;;) { // in their order: the next one that begins behind the last
        Span next = {~0u, 0};
        each_span([&](Span s) { if (s.from >= done && s.from < next.from) next = s; });
        if (!next.to) break;
        each_span([&](Span s) { if (s.from == next.from && s.to > next.to) next.to = s.to; });
        add_pages(&r, next.from, next.to), done = next.from + 1;
    }
    for (const Fact& f : kFacts) add_pages(&r, f.rva, f.rva + f.size);
    add_pages(&r, kPcLowPage, kPcLowPage + kPcLowSize);
    add_pages(&r, kPcSpare, kPcSpare + kPcSpareSize);
    r.span = kPcSpare + kPcSpareSize;
    return r;
}
constexpr VpPcRequest kRequest = make_request();
volatile VpPcRequest g_request = kRequest;

template <class T> void put(uint64_t at, T v) { memcpy(reinterpret_cast<void*>(at), &v, sizeof v); }

// functions of the PC game's that are only a few instructions long
void nothing() {}
uint64_t nobody() { return 0; }
void lock_leave(uint64_t lock) {
    constexpr uint64_t kHeld = 0x10;
    if (--*reinterpret_cast<int32_t*>(lock + kHeld) == 0) reinterpret_cast<MsFn<void, uint64_t>>(pc_lock_call(PcCall::LockFree))(lock);
}
template <size_t n> void copy_to(void* to, const void* from) { if (to) memcpy(to, from, n); }
uint32_t outfit_tie_as_worn(uint64_t object, uint32_t outfit) {
    constexpr uint8_t kAsWorn = 2;
    return reinterpret_cast<MsFn<uint32_t, uint64_t, uint32_t, uint8_t>>(pc_world_call(PcCall::OutfitTie))(object, outfit, kAsWorn);
}
void outfit_free_by(const uint32_t* outfit) { reinterpret_cast<MsFn<void, uint32_t>>(pc_world_call(PcCall::OutfitFree))(*outfit); }
uint64_t small_call(PcCall c) {
    switch (c) {
    case PcCall::Nobody: return reinterpret_cast<uint64_t>(&Ms<&nobody>::call);
    case PcCall::LockLeave: return reinterpret_cast<uint64_t>(&Ms<&lock_leave>::call);
    case PcCall::Copy4: return reinterpret_cast<uint64_t>(&Ms<&copy_to<4>>::call);
    case PcCall::Copy16: return reinterpret_cast<uint64_t>(&Ms<&copy_to<16>>::call);
    case PcCall::Copy20: return reinterpret_cast<uint64_t>(&Ms<&copy_to<20>>::call);
    case PcCall::OutfitTieAsWorn: return reinterpret_cast<uint64_t>(&Ms<&outfit_tie_as_worn>::call);
    case PcCall::OutfitFreeBy: return reinterpret_cast<uint64_t>(&Ms<&outfit_free_by>::call);
    default: return reinterpret_cast<uint64_t>(&Ms<&nothing>::call);
    }
}

uint64_t call_of(PcCall c) {
    return c >= PcCall::Nothing ? small_call(c) : c < PcCall::Count ? pc_money_call(c) : c < PcCall::ScriptEnter ? pc_script_call(c) : c < PcCall::EntityObject ? pc_tick_call(c) : c == PcCall::WeaponOf ? pc_tuning_call() :
           c >= PcCall::HandleOfObject ? pc_world_call(c) : c >= PcCall::LockTake ? pc_lock_call(c) : c >= PcCall::BlipOf ? pc_blip_call(c) : c >= PcCall::PedsNear ? pc_crowd_call() : c >= PcCall::BoneIndex ? pc_pose_call(c) :
           c >= PcCall::MenuLayout ? pc_menu_call(c) : pc_world_call(c);
}
void put_jump(uint32_t rva, uint64_t to) {
    const uint8_t jump[6] = {0xFF, 0x25, 0, 0, 0, 0};
    memcpy(reinterpret_cast<void*>(g_request.base + rva), jump, sizeof jump), put(g_request.base + rva + sizeof jump, to);
}
void put_way(const Points& w) {
    const Span s = span(w);
    memset(reinterpret_cast<void*>(g_request.base + w.rva), 0, s.to - s.from), memcpy(reinterpret_cast<void*>(g_request.base + w.rva), w.op.code, w.op.size);
    put(g_request.base + w.rva + w.op.size, static_cast<int32_t>(w.to - s.to)), pc_known(s.from, s.to - s.from);
}

constexpr int kPlaceCount = sizeof kPlaces / sizeof *kPlaces, kFormCount = sizeof kForms / sizeof *kForms;
const Form* g_form[kPlaceCount]; // the one that lies there, nullptr: only the jump
int place_at(uint64_t rva) {
    for (int i = 0; i < kPlaceCount; i++)
        if (kPlaces[i].rva == rva) return i;
    return -1;
}
// first: the n bytes the PC game has there, out of a mod's file
void put_form(const Form& f, const uint8_t* first) {
    const int place = place_at(f.rva);
    uint8_t* const at = reinterpret_cast<uint8_t*>(g_request.base + f.rva);
    memcpy(at, first, f.n), memcpy(at + f.n, f.tail, f.size), pc_known(f.rva, f.n + f.size);
    if (!f.ends) put_jump(f.rva + f.n + f.size, call_of(f.rva == kPcLockFree ? PcCall::LockFree : kPlaces[place].call)); // its first bytes have counted down already
    if (place >= 0) g_form[place] = &f;
    for (const Points& w : kWays)
        if (w.rva > f.rva + f.n && w.rva < f.rva + f.n + f.size) put_way(w);
}

void put_nothing(uint64_t base) {
    constexpr uint32_t kPage = 0x1000;
    const auto runs = [](uint32_t page, uint32_t size) {
        bool any = false;
        each_span([&](Span s) { any |= s.from < page + size && s.to > page; });
        return any;
    };
    for (uint32_t i = 0; i < g_request.count; i++)
        for (uint32_t page = g_request.pieces[i].rva, end = page + g_request.pieces[i].size; page < end; page += VP_PC_PAGE) {
            if (!runs(page, VP_PC_PAGE)) continue;
            for (uint32_t k = 0; k < VP_PC_PAGE; k += 2) put(base + page + k, uint16_t{0x0B0F});
            for (uint32_t k = 0; k < VP_PC_PAGE; k += kPage)
                if (runs(page + k, kPage)) pc_code_page(page + k);
        }
}
constexpr bool data_apart() {
    bool ok = true;
    each_span([&](Span s) {
        const uint32_t from = s.from & ~(VP_PC_PAGE - 1), to = (s.to + VP_PC_PAGE - 1) & ~(VP_PC_PAGE - 1);
        for (const Fact& f : kFacts) ok &= f.rva >= to || f.rva + f.size <= from;
        ok &= (kPcLowPage >= to || kPcLowPage + kPcLowSize <= from) && (kPcSpare >= to || kPcSpare + kPcSpareSize <= from) && from >= kPcHeaderSize;
    });
    return ok;
}
static_assert(data_apart(), "there is data in a piece with code");

struct Hooked { uint32_t rva; uint64_t was; };
constexpr int kMostHooks = 4;
Hooked g_hooked[kMostHooks];
constexpr bool can_hook(PcCall c) { return c == PcCall::MenuLayout || c == PcCall::MenuEvent || c == PcCall::MenuButtons || c == PcCall::EvalPose; }
int hook_at(uint64_t rva) {
    const int i = place_at(rva);
    return i >= 0 && can_hook(kPlaces[i].call) ? i : -1;
}
uint64_t* jump_of(int place) {
    const Form* const f = g_form[place];
    return reinterpret_cast<uint64_t*>(g_request.base + kPlaces[place].rva + (f ? f->n + f->size : 0) + 6);
}
Hooked* hooked_at(uint64_t rva) {
    for (Hooked& h : g_hooked)
        if (h.rva && h.rva == rva) return &h;
    return nullptr;
}

}

PcHook pc_hook(uint64_t rva, uint64_t detour, uint64_t* original, const uint8_t* expected, uint32_t n) {
    const int e = g_request.base ? hook_at(rva) : -1;
    if (e < 0) return PcHook::Unknown;
    if (hooked_at(rva)) return PcHook::Taken;
    if (n) pc_code_confirm(expected, n);
    if (n && memcmp(reinterpret_cast<const void*>(g_request.base + rva), expected, n)) return PcHook::Different;
    for (Hooked& h : g_hooked) {
        if (h.rva) continue;
        h = {kPlaces[e].rva, *jump_of(e)};
        if (original) *original = h.was;
        return __atomic_store_n(jump_of(e), detour, __ATOMIC_RELEASE), PcHook::Ok;
    }
    return PcHook::Unknown;
}
bool pc_unhook(uint64_t rva) {
    Hooked* const h = hooked_at(rva);
    const int e = h ? hook_at(rva) : -1;
    if (e < 0) return false;
    __atomic_store_n(jump_of(e), h->was, __ATOMIC_RELEASE);
    return *h = {}, true;
}
bool pc_hooked(uint64_t rva) { return hooked_at(rva) != nullptr; }
uint64_t pc_leads_to(uint64_t rva) {
    constexpr int kMostJumps = 4;
    const int e = hooked_at(rva) ? hook_at(rva) : -1;
    uint64_t at = e >= 0 ? *jump_of(e) : g_request.base + rva;
    for (int i = 0; i < kMostJumps && pc_holds(at); i++) {
        const uint8_t* const code = reinterpret_cast<const uint8_t*>(at);
        int32_t far;
        if (*code == 0xE8 || *code == 0xE9) memcpy(&far, code + 1, sizeof far), at += 5 + static_cast<int64_t>(far);
        else if (code[0] == 0xFF && code[1] == 0x25) memcpy(&far, code + 2, sizeof far), memcpy(&at, code + 6 + far, sizeof at);
        else break;
    }
    return at;
}

// Rolls over the file with the fingerprint of the shortest length; what fits it is compared in full, and the longest form counts.
void pc_code_confirm(const uint8_t* file, size_t size) {
    static_assert(sizeof kPrints / sizeof *kPrints == kFormCount, "pc_prints.h must provide one fingerprint per form");
    if (!g_request.base || size < kPrintLeast) return;
    static uint64_t maybe[64]; // one bit for the upper twelve of each
    uint64_t out = 1;
    for (uint32_t i = 0; i < kPrintLeast; i++) out *= kPrintStep;
    for (const Print& p : kPrints) maybe[p.first >> 58] |= uint64_t{p.n != 0} << (p.first >> 52 & 63);
    uint64_t h = print_of(file, kPrintLeast);
    for (size_t at = 0;; at++) {
        for (int i = 0; maybe[h >> 58] >> (h >> 52 & 63) & 1 && i < kFormCount; i++) {
            const Print& p = kPrints[i];
            const int place = p.n && p.first == h ? place_at(kForms[i].rva) : -1;
            const bool better = place >= 0 ? !g_form[place] || g_form[place]->n < p.n : p.n && p.first == h;
            if (better && p.n <= size - at && !hooked_at(kForms[i].rva) && print_of(file + at, p.n) == p.whole) put_form(kForms[i], file + at);
        }
        if (at + kPrintLeast >= size) return;
        h = h * kPrintStep + file[at + kPrintLeast] + 1 - (file[at] + uint64_t{1}) * out;
    }
}

int pc_code_confirmed() {
    int n = 0;
    for (const Form* const f : g_form) n += f && f->n;
    return n;
}

VpPcRequest* pc_request() { return const_cast<VpPcRequest*>(&g_request); }

bool pc_code_install() {
    const uint64_t base = g_request.base;
    if (!base) return false;
    put_nothing(base);
    for (const Place& p : kPlaces) put_jump(p.rva, call_of(p.call));
    for (const Form& f : kForms)
        if (!f.n) put_form(f, nullptr);
    for (const Own& o : kOwn) memcpy(reinterpret_cast<void*>(base + o.rva), o.code, o.size), pc_known(o.rva, o.size);
    for (const Points& w : kWays) put_way(w);
    put(base + kPcPlayer, uint64_t{0});
    put(base + kNoTransactionAt, kPcNoTransaction);
    put(base + kNewIdAt, uint64_t{0}), put(base + kNewIdAt + 8, uint64_t{0});
    put(base + kCurrencyTableAt, uint64_t{0});
    put(base + kPcPedPool, uint64_t{0}), put(base + kPcPedGrid, pc_crowd_table());
    put(base + kPcItemCatalog, uint64_t{0}), put(base + kPcItemCatalog + 8, uint64_t{0});
    pc_known(kPcPlayer, 8), pc_known(kNoTransactionAt, 4), pc_known(kNewIdAt, 16), pc_known(kPcPedPool, 8), pc_known(kPcPedGrid, 8), pc_known(kPcItemCatalog, 16), pc_known(kPcWeather, kWeatherSize);
    pc_known(kPcScriptHeap, 8), pc_known(kPcScriptHeapSize, 8);
    pc_known(kPcObjectPool, 8), pc_known(kPcCarPool, 8), pc_known(kPcLock, kPcLockSize), pc_lock_install(base);
    pc_world_install(base);
    pc_tick_install(base);
    pc_player_install(base);
    pc_camera_install(base);
    pc_places_install(base);
    pc_tuning_install(base);
    pc_weather_install(base);
    pc_menu_install(base);
    pc_pose_install(base);
    pc_place(base);
    return true;
}

}
}
