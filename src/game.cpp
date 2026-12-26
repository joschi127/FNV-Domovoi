// FNV-Domovoi. Copyright (c) 2026 joschi127. zlib licence, see LICENSE.
//
// Game addresses are for FalloutNV.exe 1.4.0.525 and are the ones in xNVSE's public headers and sources.

#include "game.h"

#include "log.h"

#include "nvse/PluginAPI.h"
#include "nvse/GameAPI.h"
#include "nvse/GameData.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/NiTypes.h"

#include <cmath>
#include <cstring>
#include <memory>

// xNVSE's inline helpers (NVSEArrayVarInterface::Element) need the game's heap functions; xNVSE's own definitions
// live in GameAPI.cpp, which a plugin does not compile. QueueUIMessage the same, at the address in GameAPI.cpp.
extern const _FormHeap_Allocate FormHeap_Allocate = reinterpret_cast<_FormHeap_Allocate>(0x00401000);
extern const _FormHeap_Free FormHeap_Free = reinterpret_cast<_FormHeap_Free>(0x00401030);
extern const _QueueUIMessage QueueUIMessage = reinterpret_cast<_QueueUIMessage>(0x007052F0);
// The game's message box and the button it stores when one is clicked (GameAPI.cpp's addresses)
extern const _ShowMessageBox ShowMessageBox = reinterpret_cast<_ShowMessageBox>(0x00703E80);
extern const _ShowMessageBox_button ShowMessageBox_button = reinterpret_cast<_ShowMessageBox_button>(0x0118C684);

namespace domovoi::game
{
    namespace
    {
        using Element = NVSEArrayVarInterface::Element;

        constexpr uintptr_t kPlayerSingleton = 0x011DEA3C;  // PlayerCharacter**
        constexpr uintptr_t kFormMap = 0x011C54C0;          // NiTPointerMap<TESForm>* by form ID
        constexpr uintptr_t kDataHandler = 0x011C3F2C;      // DataHandler* (GameData.cpp)
        constexpr uint32_t kCaps = 0x0000000F;              // Caps001

        constexpr uintptr_t kShowMessageBoxCallback = 0x005B4A70;  // xNVSE's ShowMessageBox_Callback

        NVSEScriptInterface* g_script = nullptr;
        NVSEArrayVarInterface* g_arrays = nullptr;
        bool g_prepared = false;

        // One compiled script function. xNVSE never frees compiled scripts, so the plugin compiles a fixed set once.
        struct Function
        {
            const char* name;
            std::string text;
            Script* script = nullptr;
        };

        enum Id
        {
            kActiveMenu, kCalm, kLevel, kSkills, kMenuSkillPoints, kMenuPerks, kPerks, kAddPerk, kPage, kClearPoints,
            kArmor, kPowerArmorTraining, kEquip, kWorn, kName, kWeapons, kWeaponInHand, kEquipWeapon, kCarryWeight,
            kHotkeys, kSetHotkey, kClearHotkey, kItemCount, kBlast, kWearGet, kWearSet,
            kBarterOpen, kMerchant, kSellItems, kMoveStack, kTakeCaps, kRefreshBarter,
            kAddSkillFirst,  // one per skill
            kCount = kAddSkillFirst + kSkillCount
        };
        Function g_functions[kCount];

        // The open question (Ask): its text stays alive while the game shows it
        bool g_asking = false;
        int g_answer = -1;
        std::string g_question;

        void AnswerCallback()
        {
            // The game's own callback stores the clicked button first (as for MessageBoxEx)
            reinterpret_cast<void (*)()>(kShowMessageBoxCallback)();
            if (g_asking)
                g_answer = *ShowMessageBox_button;
            g_asking = false;
        }

        std::string Fn(const std::string& params, const std::string& body)
        {
            return "Begin Function {" + params + "}\n" + body + "\nEnd\n";
        }

        // Script lines that set iRounds to the rounds the player carries for weapon <w> (all ammo types of its ammo
        // list); -1 if it takes none or recharges itself. Needs the variables rAmmo, rA, iRounds, iN, iI.
        std::string AmmoCount(const std::string& w)
        {
            return "let iRounds := -1\n"
                "let rAmmo := GetWeaponAmmo " + w + "\n"
                "if rAmmo\n"
                " let iRounds := 0\n"
                " if GetObjectType rAmmo == 85\n"
                "  let iN := ListGetCount rAmmo\n"
                "  let iI := 0\n"
                "  while iI < iN\n"
                "   let rA := ListGetNthForm rAmmo iI\n"
                "   let iRounds += player.GetItemCount rA\n"
                "   let iI += 1\n"
                "  loop\n"
                " else\n"
                "  let iRounds := player.GetItemCount rAmmo\n"
                " endif\n"
                "endif\n"
                // Weapons that recharge their own ammo (Recharger rifle and pistol) run dry by design: treat them
                // as needing none
                "if GetWeaponRegenRate " + w + " > 0\n"
                " let iRounds := -1\n"
                "endif\n";
        }

        void Define()
        {
            g_functions[kActiveMenu] = {"ActiveMenu", Fn("", "SetFunctionValue GetActiveMenuMode")};
            g_functions[kCalm] = {"CalmMoment", Fn("",
                "int iCalm\n"
                "let iCalm := 1\n"
                "if MenuMode\n let iCalm := 0\n"
                "elseif player.IsInCombat\n let iCalm := 0\n"
                "elseif player.GetDead\n let iCalm := 0\n"
                "elseif player.GetSitting\n let iCalm := 0\n"
                "endif\n"
                "SetFunctionValue iCalm")};
            g_functions[kLevel] = {"PlayerLevel", Fn("", "SetFunctionValue player.GetLevel")};
            // Raise the carry weight by iBonus once (ModAV, kept in the save) if it is still below iBonus;
            // the carry weight before, as a negative number if nothing was done
            g_functions[kCarryWeight] = {"CarryWeight", Fn("int iBonus",
                "int iNow\nlet iNow := player.GetAV CarryWeight\nif iNow >= iBonus\n SetFunctionValue (0 - iNow)\n"
                " return\nendif\nplayer.ModAV CarryWeight iBonus\nSetFunctionValue iNow")};
            std::string skills = "array_var aSkills\nlet aSkills := ar_List ";
            for (int s = 0; s < kSkillCount; ++s)
                skills += std::string(s ? ", " : "") + "(player.GetBaseAV " + kSkillNames[s] + ")";
            g_functions[kSkills] = {"Skills", Fn("", skills + "\nSetFunctionValue aSkills")};
            g_functions[kMenuSkillPoints] = {"MenuSkillPoints", Fn("", "SetFunctionValue (GetLevelUpMenuPoints 0 0)")};
            g_functions[kMenuPerks] = {"MenuPerks", Fn("", "SetFunctionValue (GetLevelUpMenuPoints 1 0)")};
            g_functions[kPerks] = {"AvailablePerks", Fn("", "SetFunctionValue (player.GetAvailablePerks)")};
            // Success = the rank went up (JIP HasPerkRank; the menu also offers rank 2 and up)
            g_functions[kAddPerk] = {"AddPerk", Fn("ref rPerk",
                "int iBefore\nlet iBefore := player.HasPerkRank rPerk\nplayer.AddPerk rPerk\n"
                "SetFunctionValue ((player.HasPerkRank rPerk) > iBefore)")};
            g_functions[kPage] = {"LevelUpPage", Fn("int iPage", "SetFunctionValue (SetLevelUpMenuCurrentPage iPage)")};
            // The skill points the menu still offers (ShowOff, on the skill page)
            g_functions[kClearPoints] = {"MenuPointsLeft", Fn("int iLeft",
                "SetFunctionValue (SetLevelUpMenuPoints 0 iLeft)")};
            // Per armor in the inventory: form, slots, DT, DR, condition 0..1, value, weight, flags
            // (1 worn, 2 power armor, 4 quest, 8 playable, 16 object effect, 32 faction gear)
            g_functions[kArmor] = {"Armor", Fn("",
                "array_var aOut\n"
                "ref rItem\nref rBase\nref rEffect\nfloat fMax\nfloat fHealth\nint iFlags\n"
                "let aOut := ar_Construct \"array\"\n"
                "foreach rItem <- player\n"
                " let rBase := rItem.GetBaseObject\n"
                " if GetObjectType rBase == 24\n"
                "  let iFlags := 0\n"
                "  if rItem.IsEquipped\n   let iFlags += 1\n  endif\n"
                "  if IsPowerArmor rBase\n   let iFlags += 2\n  endif\n"
                "  if IsQuestItem rBase\n   let iFlags += 4\n  endif\n"
                "  if IsPlayable rBase\n   let iFlags += 8\n  endif\n"
                "  let rEffect := GetEnchantment rBase\n"
                "  if rEffect\n   let iFlags += 16\n  endif\n"
                "  if ListGetFormIndex FactionGearNVNCR rBase >= 0 || ListGetFormIndex FactionGearNVCaesar rBase >= 0"
                " || ListGetFormIndex FactionGearNVGreatKhans rBase >= 0 || ListGetFormIndex FactionGearNVPowder rBase >= 0"
                " || ListGetFormIndex FactionGearNVBrotherhood rBase >= 0\n   let iFlags += 32\n  endif\n"
                // JIP: the stack's condition as a share (1 when undamaged); xNVSE GetCurrentHealth gives the object's
                // destruction health for armor
                "  let fHealth := rItem.GetItemRefCurrentHealth 1\n"
                "  ar_Append aOut rBase\n"
                "  ar_Append aOut (GetEquipmentSlotsMask rBase)\n"
                "  ar_Append aOut (GetArmorDT rBase)\n"
                "  ar_Append aOut ((GetArmorAR rBase) / 100)\n"
                "  ar_Append aOut fHealth\n"
                "  ar_Append aOut (GetValue rBase)\n"
                "  ar_Append aOut (GetWeight rBase)\n"
                "  ar_Append aOut iFlags\n"
                " endif\n"
                "loop\n"
                "SetFunctionValue aOut")};
            g_functions[kPowerArmorTraining] = {"PowerArmorTraining",
                Fn("", "SetFunctionValue (player.HasPerk PowerArmorTraining)")};
            // Puts on the stack of <rBase> whose condition is nearest <fHealth> (copies of one armor differ). The
            // inventory references of foreach are only valid inside the loop: find the best match, then equip it in
            // a second loop.
            g_functions[kEquip] = {"Equip", Fn("ref rBase, float fHealth",
                "ref rItem\nfloat fNow\nfloat fDiff\nfloat fBest\nint iDone\n"
                "let fBest := 10\n"
                "foreach rItem <- player\n"
                " if rItem.GetBaseObject == rBase\n"
                "  let fNow := rItem.GetItemRefCurrentHealth 1\n"
                "  let fDiff := abs (fNow - fHealth)\n"
                "  if fDiff < fBest\n   let fBest := fDiff\n  endif\n"
                " endif\n"
                "loop\n"
                "foreach rItem <- player\n"
                " if iDone == 0 && rItem.GetBaseObject == rBase\n"
                "  let fNow := rItem.GetItemRefCurrentHealth 1\n"
                "  if abs (fNow - fHealth) <= fBest + 0.001\n   rItem.EquipMe\n   let iDone := 1\n  endif\n"
                " endif\n"
                "loop\n"
                "SetFunctionValue iDone")};
            // Per weapon stack in the inventory: form, type, skill (actor value), projectiles, scoped, damage per
            // second, condition 0..1, mods, clip, rounds, weight, flags (1 worn, 4 quest, 8 playable). Damage per
            // second: the game's figure for the weapon (JohnnyGuitar, as the Pip-Boy shows it) scaled by this stack's
            // damage against the plain weapon's (JIP: condition, damage mods, skills, perks, ammo); see behaviour.md
            g_functions[kWeapons] = {"Weapons", Fn("",
                "array_var aOut\n"
                "ref rItem\nref rBase\nref rAmmo\nref rA\nint iRounds\nint iN\nint iI\nint iMods\nint iScoped\n"
                "int iFlags\nfloat fDps\nfloat fDamage\nfloat fPlain\n"
                "let aOut := ar_Construct \"array\"\n"
                "foreach rItem <- player\n"
                " let rBase := rItem.GetBaseObject\n"
                " if GetObjectType rBase == 40\n"
                "  let iFlags := 0\n"
                "  if rItem.IsEquipped\n   let iFlags += 1\n  endif\n"
                "  if IsQuestItem rBase\n   let iFlags += 4\n  endif\n"
                "  if IsPlayable rBase\n   let iFlags += 8\n  endif\n"
                "  let iMods := rItem.GetWeaponRefModFlags\n"
                // The game's scope flag is also set when a scope is only offered as a mod (9mm pistol, varmint
                // rifle): built in = flag and no mod slot is a scope; an installed scope mod counts too
                "  let iScoped := GetWeaponHasScope rBase\n"
                "  let iI := 1\n"
                "  while iI <= 3\n"
                "   if (GetWeaponItemModEffect iI rBase) == 14\n"
                "    let iScoped := 0\n"
                "   endif\n"
                "   let iI += 1\n"
                "  loop\n"
                "  let iI := 1\n"
                "  while iI <= 3\n"
                "   if LogicalAnd iMods (LeftShift 1 (iI - 1))\n"
                "    if (GetWeaponItemModEffect iI rBase) == 14\n     let iScoped := 1\n    endif\n"
                "   endif\n"
                "   let iI += 1\n"
                "  loop\n"
                "  let fDps := GetCalculatedWeaponDPS rBase\n"
                "  let fPlain := GetCalculatedWeaponDamage rBase\n"
                "  let fDamage := rItem.GetCalculatedWeaponDamage\n"
                "  if fPlain > 0\n   let fDps := fDps * fDamage / fPlain\n  endif\n"
                + AmmoCount("rBase") +
                "  ar_Append aOut rBase\n"
                "  ar_Append aOut (GetWeaponType rBase)\n"
                "  ar_Append aOut (GetWeaponSkill rBase)\n"
                "  ar_Append aOut (GetWeaponNumProjectiles rBase)\n"
                "  ar_Append aOut iScoped\n"
                "  ar_Append aOut fDps\n"
                "  ar_Append aOut (rItem.GetItemRefCurrentHealth 1)\n"
                "  ar_Append aOut iMods\n"
                "  ar_Append aOut (GetWeaponClipRounds rBase)\n"
                "  ar_Append aOut iRounds\n"
                "  ar_Append aOut (GetWeight rBase)\n"
                "  ar_Append aOut iFlags\n"
                " endif\n"
                "loop\n"
                "SetFunctionValue aOut")};
            // The weapon in hand and its rounds; with none in hand the rounds for rLast. (A variable named rW does not
            // compile in xNVSE scripts, c109 w3.)
            // The weapon in hand and its rounds; with none in hand the rounds for rLast. (A variable named rW does not
            // compile in xNVSE scripts, c109 w3.)
            g_functions[kWeaponInHand] = {"WeaponInHand", Fn("ref rLast",
                "array_var aOut\nref rWeapon\nref rHeld\nref rAmmo\nref rA\nint iRounds\nint iN\nint iI\n"
                "let rHeld := player.GetEquippedObject 5\n"
                "if rHeld\n let rWeapon := rHeld\nelse\n let rWeapon := rLast\nendif\n"
                "let iRounds := -1\n"
                "if rWeapon\n"
                + AmmoCount("rWeapon") +
                "endif\n"
                "let aOut := ar_Construct \"array\"\n"
                "ar_Append aOut rHeld\n"
                "ar_Append aOut iRounds\n"
                "SetFunctionValue aOut")};
            // Puts on the stack of rBase with these mods whose condition is nearest fHealth (two loops, as Equip)
            g_functions[kEquipWeapon] = {"EquipWeapon", Fn("ref rBase, float fHealth, int iMods",
                "ref rItem\nfloat fNow\nfloat fDiff\nfloat fBest\nint iNow\nint iDone\n"
                "let fBest := 10\n"
                "foreach rItem <- player\n"
                " if rItem.GetBaseObject == rBase\n"
                "  let iNow := rItem.GetWeaponRefModFlags\n"
                "  if iNow == iMods\n"
                "   let fNow := rItem.GetItemRefCurrentHealth 1\n"
                "   let fDiff := abs (fNow - fHealth)\n"
                "   if fDiff < fBest\n    let fBest := fDiff\n   endif\n"
                "  endif\n"
                " endif\n"
                "loop\n"
                "foreach rItem <- player\n"
                " if iDone == 0 && rItem.GetBaseObject == rBase\n"
                "  let iNow := rItem.GetWeaponRefModFlags\n"
                "  if iNow == iMods\n"
                "   let fNow := rItem.GetItemRefCurrentHealth 1\n"
                "   if abs (fNow - fHealth) <= fBest + 0.001\n"
                "    rItem.EquipMe\n    let iDone := 1\n"
                "   endif\n"
                "  endif\n"
                " endif\n"
                "loop\n"
                "SetFunctionValue iDone")};
            // The quick wheel: xNVSE's hotkey commands take the game's slot + 1 (1..8)
            g_functions[kHotkeys] = {"Hotkeys", Fn("",
                "array_var aOut\nref rH\nint iI\n"
                "let aOut := ar_Construct \"array\"\n"
                "let iI := 1\n"
                "while iI <= 8\n"
                " let rH := GetHotkeyItem iI\n"
                " ar_Append aOut rH\n"
                " let iI += 1\n"
                "loop\n"
                "SetFunctionValue aOut")};
            g_functions[kSetHotkey] = {"SetHotkey", Fn("int iKey, ref rItem",
                "ref rH\nSetHotkeyItem iKey rItem\nlet rH := GetHotkeyItem iKey\nSetFunctionValue (rH == rItem)")};
            g_functions[kClearHotkey] = {"ClearHotkey", Fn("int iKey",
                "ref rH\nClearHotkey iKey\nlet rH := GetHotkeyItem iKey\nif rH\n SetFunctionValue 0\nelse\n"
                " SetFunctionValue 1\nendif")};
            g_functions[kItemCount] = {"ItemCount", Fn("ref rItem", "SetFunctionValue (player.GetItemCount rItem)")};
            // The damage of a grenade's explosion (JIP: projectile -> explosion -> trait 1, damage); the game's damage
            // per second leaves it out
            g_functions[kBlast] = {"Blast", Fn("ref rBase",
                "ref rProj\nref rExp\nfloat fBlast\n"
                "let rProj := GetWeaponProjectile rBase\n"
                "if rProj\n let rExp := GetProjectileExplosion rProj\n"
                " if rExp\n  let fBlast := GetExplosionTraitNumeric rExp 1\n endif\nendif\n"
                "SetFunctionValue fBlast")};
            // Wear: the game settings that take condition from weapons and armor when they are used or hit.
            // WearGet <i> reads one; WearSet <i + 8 * value in 1/100000> sets it (one int argument only)
            std::string get = "float fV\n", set = "int iI\nfloat fV\nlet iI := iArg % 8\nlet fV := (iArg - iI) / 800000\n";
            for (int i = 0; i < kWearSettings; ++i)
            {
                std::string name = kWearNames[i];
                get += std::string(i ? "elseif" : "if") + " iI == " + std::to_string(i) +
                    "\n let fV := GetNumericGameSetting \"" + name + "\"\n";
                set += std::string(i ? "elseif" : "if") + " iI == " + std::to_string(i) +
                    "\n SetNumericGameSetting \"" + name + "\" fV\n";
            }
            g_functions[kWearGet] = {"WearGet", Fn("int iI", get + "endif\nSetFunctionValue fV")};
            g_functions[kWearSet] = {"WearSet", Fn("int iArg", set + "endif\nSetFunctionValue 1")};
            g_functions[kWorn] = {"Worn", Fn("ref rItem", "SetFunctionValue (player.GetEquipped rItem)")};
            // Selling. The barter menu also counts while a message box is on top of it
            g_functions[kBarterOpen] = {"BarterOpen", Fn("", "SetFunctionValue (MenuMode 1053)")};
            // The barter menu's merchant (JIP GetMenuTargetRef), the container of its goods (JIP GetMerchantContainer;
            // the merchant itself if it has none), its caps, the barter menu's sell factor (JIP GetBarterPriceMult 1:
            // fBarterSellBase + fBarterSellMult x Barter skill, with perks) and the caps the menu shows
            g_functions[kMerchant] = {"Merchant", Fn("",
                "array_var aOut\nref rMerchant\nref rCont\nint iCaps\n"
                "let aOut := ar_Construct \"array\"\n"
                "let rMerchant := GetMenuTargetRef 1053\n"
                "if rMerchant\n"
                " let rCont := rMerchant.GetMerchantContainer\n"
                " if rCont == 0\n  let rCont := rMerchant\n endif\n"
                " let iCaps := rCont.GetItemCount Caps001\n"
                "endif\n"
                "ar_Append aOut rMerchant\n"
                "ar_Append aOut rCont\n"
                "ar_Append aOut iCaps\n"
                "ar_Append aOut (GetBarterPriceMult 1)\n"
                "ar_Append aOut (GetBarterGoldAlt)\n"
                "SetFunctionValue aOut")};
            // Per weapon, armor or misc stack in the inventory (14 fields): form, object type, count, base value,
            // condition 0..1, weapon mods, flags (1 worn, 4 quest, 8 playable, 16 object effect, 32 faction gear,
            // 64 power armor, 128 crafting part), then weapons: type, skill, projectiles, scoped, damage per second,
            // caliber (the first ammo of its ammo list), weight; armor: slots, DT, DR, 0, 0, 0, weight
            g_functions[kSellItems] = {"SellItems", Fn("",
                "array_var aOut\narray_var aR\n"
                "ref rItem\nref rBase\nref rAmmo\nref rEffect\nint iZero\nint iType\nint iFlags\nint iMods\nint iScoped\nint iI\n"
                "float fHealth\nfloat fDps\nfloat fDamage\nfloat fPlain\n"
                "let aOut := ar_Construct \"array\"\n"
                "foreach rItem <- player\n"
                " let rBase := rItem.GetBaseObject\n"
                " let iType := GetObjectType rBase\n"
                " if iType == 40 || iType == 24 || iType == 31\n"
                "  let iFlags := 0\n"
                "  let iMods := 0\n"
                "  let fHealth := 1\n"
                "  if rItem.IsEquipped\n   let iFlags += 1\n  endif\n"
                "  if IsQuestItem rBase\n   let iFlags += 4\n  endif\n"
                "  if iType == 31\n"
                "   let iFlags += 8\n"
                // JIP: the recipes that take the item (crafting parts are kept)
                "   let aR := GetFormRecipes rBase\n"
                "   let iI := ar_Size aR\n"
                "   if iI > 0\n    let iFlags += 128\n   endif\n"
                "  else\n"
                "   if IsPlayable rBase\n    let iFlags += 8\n   endif\n"
                "   let fHealth := rItem.GetItemRefCurrentHealth 1\n"
                "  endif\n"
                "  ar_Append aOut rBase\n"
                "  ar_Append aOut iType\n"
                "  ar_Append aOut (rItem.GetRefCount)\n"
                "  ar_Append aOut (GetValue rBase)\n"
                "  ar_Append aOut fHealth\n"
                "  if iType == 40\n"
                "   let iMods := rItem.GetWeaponRefModFlags\n"
                // Scope as in Weapons: built in (flag, no scope mod slot) or an installed scope mod
                "   let iScoped := GetWeaponHasScope rBase\n"
                "   let iI := 1\n"
                "   while iI <= 3\n"
                "    if (GetWeaponItemModEffect iI rBase) == 14\n"
                "     let iScoped := 0\n"
                "     if LogicalAnd iMods (LeftShift 1 (iI - 1))\n      let iScoped := 1\n     endif\n"
                "    endif\n"
                "    let iI += 1\n"
                "   loop\n"
                "   let fDps := GetCalculatedWeaponDPS rBase\n"
                "   let fPlain := GetCalculatedWeaponDamage rBase\n"
                "   let fDamage := rItem.GetCalculatedWeaponDamage\n"
                "   if fPlain > 0\n    let fDps := fDps * fDamage / fPlain\n   endif\n"
                "   let rAmmo := GetWeaponAmmo rBase\n"
                "   if rAmmo\n    if GetObjectType rAmmo == 85\n     let iI := 0\n     let rAmmo := ListGetNthForm rAmmo iI\n    endif\n   endif\n"
                "   ar_Append aOut iMods\n"
                "   ar_Append aOut iFlags\n"
                "   ar_Append aOut (GetWeaponType rBase)\n"
                "   ar_Append aOut (GetWeaponSkill rBase)\n"
                "   ar_Append aOut (GetWeaponNumProjectiles rBase)\n"
                "   ar_Append aOut iScoped\n"
                "   ar_Append aOut fDps\n"
                "   ar_Append aOut rAmmo\n"
                "  elseif iType == 24\n"
                "   if IsPowerArmor rBase\n    let iFlags += 64\n   endif\n"
                "   let rEffect := GetEnchantment rBase\n"
                "   if rEffect\n    let iFlags += 16\n   endif\n"
                "   if ListGetFormIndex FactionGearNVNCR rBase >= 0 || ListGetFormIndex FactionGearNVCaesar rBase >= 0"
                " || ListGetFormIndex FactionGearNVGreatKhans rBase >= 0 || ListGetFormIndex FactionGearNVPowder rBase >= 0"
                " || ListGetFormIndex FactionGearNVBrotherhood rBase >= 0\n    let iFlags += 32\n   endif\n"
                "   ar_Append aOut iZero\n"
                "   ar_Append aOut iFlags\n"
                "   ar_Append aOut (GetEquipmentSlotsMask rBase)\n"
                "   ar_Append aOut (GetArmorDT rBase)\n"
                "   ar_Append aOut ((GetArmorAR rBase) / 100)\n"
                "   ar_Append aOut iZero\n   ar_Append aOut iZero\n   ar_Append aOut iZero\n"
                "  else\n"
                "   ar_Append aOut iZero\n"
                "   ar_Append aOut iFlags\n"
                "   ar_Append aOut iZero\n   ar_Append aOut iZero\n   ar_Append aOut iZero\n"
                "   ar_Append aOut iZero\n   ar_Append aOut iZero\n   ar_Append aOut iZero\n"
                "  endif\n"
                "  ar_Append aOut (GetWeight rBase)\n"
                " endif\n"
                "loop\n"
                "SetFunctionValue aOut")};
            // Moves the stack of rBase with these mods (weapons) whose condition is nearest fHealth and that is not
            // worn to rCont (xNVSE RemoveMeIR keeps the stack's condition and mods): 1 if a stack was handed over,
            // 0 if none fits. The inventory reference is gone once moved, so the second loop stops right there. The
            // caller counts the items moved on a later frame (the removal may take effect only then).
            g_functions[kMoveStack] = {"MoveStack", Fn("ref rBase, float fHealth, int iMods, ref rCont",
                "ref rItem\nfloat fNow\nfloat fBest\nint iMoved\nint iFits\n"
                "let fBest := 10\n"
                "foreach rItem <- player\n"
                " if rItem.GetBaseObject == rBase\n"
                "  let iFits := 0\n"
                "  if rItem.IsEquipped == 0\n   let iFits := 1\n  endif\n"
                "  if iFits && GetObjectType rBase == 40\n"
                "   if rItem.GetWeaponRefModFlags != iMods\n    let iFits := 0\n   endif\n"
                "  endif\n"
                "  if iFits\n"
                "   let fNow := rItem.GetItemRefCurrentHealth 1\n"
                "   if abs (fNow - fHealth) < fBest\n    let fBest := abs (fNow - fHealth)\n   endif\n"
                "  endif\n"
                " endif\n"
                "loop\n"
                "foreach rItem <- player\n"
                " if rItem.GetBaseObject == rBase\n"
                "  let iFits := 0\n"
                "  if rItem.IsEquipped == 0\n   let iFits := 1\n  endif\n"
                "  if iFits && GetObjectType rBase == 40\n"
                "   if rItem.GetWeaponRefModFlags != iMods\n    let iFits := 0\n   endif\n"
                "  endif\n"
                "  if iFits\n"
                "   let fNow := rItem.GetItemRefCurrentHealth 1\n"
                "   if abs (fNow - fHealth) <= fBest + 0.001\n"
                "    rItem.RemoveMeIR rCont\n"
                "    let iMoved := 1\n"
                "    break\n"
                "   endif\n"
                "  endif\n"
                " endif\n"
                "loop\n"
                "SetFunctionValue iMoved")};
            g_functions[kTakeCaps] = {"TakeCaps", Fn("ref rCont, int iCaps",
                "int iHave\n"
                "let iHave := rCont.GetItemCount Caps001\n"
                "if iCaps > iHave\n let iCaps := iHave\nendif\n"
                "if iCaps > 0\n rCont.RemoveItem Caps001 iCaps 1\n player.AddItem Caps001 iCaps 1\nendif\n"
                "SetFunctionValue iCaps")};
            g_functions[kRefreshBarter] = {"RefreshBarter", Fn("", "RefreshItemsList\nSetFunctionValue 1")};

            g_functions[kName] = {"Name", Fn("ref rForm", "SetFunctionValue $rForm")};
            // SetAV on a player's skill sets the part of the base value that level-ups add (c107, c107b): read that
            // part (base now minus base with it at 0) and set it to that plus <iAdd>, all in the same frame
            for (int s = 0; s < kSkillCount; ++s)
            {
                std::string av = kSkillNames[s];
                g_functions[kAddSkillFirst + s] = {kSkillNames[s], Fn("int iAdd",
                    "int iOld\nint iDerived\nint iNew\n"
                    "let iOld := player.GetBaseAV " + av + "\n"
                    "player.SetAV " + av + " 0\n"
                    "let iDerived := player.GetBaseAV " + av + "\n"
                    "let iNew := iOld - iDerived + iAdd\n"
                    "player.SetAV " + av + " iNew\n"
                    "SetFunctionValue (player.GetBaseAV " + av + ")")};
            }
        }

        TESObjectREFR* Player()
        {
            return *reinterpret_cast<TESObjectREFR**>(kPlayerSingleton);
        }

        TESForm* LookupForm(uint32_t id)
        {
            auto* forms = *reinterpret_cast<NiTPointerMap<TESForm>**>(kFormMap);
            return forms ? forms->Lookup(id) : nullptr;
        }

        bool Call(Id id, Element& result)
        {
            Script* script = g_functions[id].script;
            return script && Player() && g_script->CallFunction(script, Player(), nullptr, &result, 0);
        }

        bool CallInt(Id id, Element& result, int arg)
        {
            Script* script = g_functions[id].script;
            return script && Player() &&
                g_script->CallFunction(script, Player(), nullptr, &result, 1, reinterpret_cast<void*>(arg));
        }

        bool CallForm(Id id, Element& result, TESForm* form)
        {
            Script* script = g_functions[id].script;
            return script && Player() && form && g_script->CallFunction(script, Player(), nullptr, &result, 1, form);
        }

        bool CallIntForm(Id id, Element& result, int arg, TESForm* form)
        {
            Script* script = g_functions[id].script;
            return script && Player() &&
                g_script->CallFunction(script, Player(), nullptr, &result, 2, reinterpret_cast<void*>(arg), form);
        }

        bool CallFormFloat(Id id, Element& result, TESForm* form, float value)
        {
            // xNVSE reads a float argument from the bits of the pointer-sized slot
            void* bits = nullptr;
            static_assert(sizeof(float) <= sizeof(void*));
            std::memcpy(&bits, &value, sizeof(float));
            Script* script = g_functions[id].script;
            return script && Player() && form &&
                g_script->CallFunction(script, Player(), nullptr, &result, 2, form, bits);
        }

        bool CallFormFloatInt(Id id, Element& result, TESForm* form, float value, int arg)
        {
            void* bits = nullptr;
            std::memcpy(&bits, &value, sizeof(float));
            Script* script = g_functions[id].script;
            return script && Player() && form &&
                g_script->CallFunction(script, Player(), nullptr, &result, 3, form, bits, reinterpret_cast<void*>(arg));
        }

        double Number(Id id, double fallback)
        {
            Element result;
            return Call(id, result) && result.GetType() == Element::kType_Numeric ? result.GetNumber() : fallback;
        }

        // The elements of an array result, in order; empty if it is no array
        std::vector<Element> Elements(const Element& result)
        {
            std::vector<Element> out;
            auto* array = result.GetArray();
            if (!array || !g_arrays)
                return out;
            UInt32 size = g_arrays->GetArraySize(array);
            if (!size)
                return out;
            out.resize(size);
            std::vector<Element> keys(size);
            if (!g_arrays->GetElements(array, out.data(), keys.data()))
                out.clear();
            return out;
        }
    }

    bool Init(const NVSEInterface* nvse)
    {
        g_script = static_cast<NVSEScriptInterface*>(nvse->QueryInterface(kInterface_Script));
        g_arrays = static_cast<NVSEArrayVarInterface*>(nvse->QueryInterface(kInterface_ArrayVar));
        return g_script && g_arrays;
    }

    int Prepare()
    {
        if (g_prepared)
            return 0;
        g_prepared = true;
        Define();
        int failed = 0;
        for (Function& f : g_functions)
        {
            f.script = g_script->CompileScript(f.text.c_str());
            if (!f.script)
            {
                ++failed;
                Log("script function %s does not compile; what needs it is off. Its text:", f.name);
                size_t start = 0;
                for (int line = 1; start < f.text.size(); ++line)
                {
                    size_t end = f.text.find('\n', start);
                    if (end == std::string::npos)
                        end = f.text.size();
                    Log("  %3d %s", line, f.text.substr(start, end - start).c_str());
                    start = end + 1;
                }
            }
        }
        Log("script functions ready (%d of %d)", static_cast<int>(kCount) - failed, static_cast<int>(kCount));
        return failed;
    }

    bool Prepared()
    {
        return g_prepared;
    }

    bool WorldLoaded()
    {
        TESObjectREFR* player = Player();
        return player && player->parentCell;
    }

    int ActiveMenu()
    {
        return static_cast<int>(Number(kActiveMenu, 0));
    }

    bool CalmMoment()
    {
        return Number(kCalm, 0) != 0;
    }

    const char* const kWearNames[kWearSettings] = {"fDamageWeaponMult", "fDamageToWeaponValue", "fDamageToWeaponGunMult",
        "fDamageToWeaponEnergyMult", "fDamageToWeaponLauncherMult", "fDamageToWeaponMeleeMult", "fDamageToArmorPercentage"};

    bool GetWear(int index, float& value)
    {
        Element result;
        if (index < 0 || index >= kWearSettings || !CallInt(kWearGet, result, index) ||
            result.GetType() != Element::kType_Numeric)
            return false;
        value = static_cast<float>(result.GetNumber());
        return true;
    }

    bool SetWear(int index, float value)
    {
        Element result;
        long scaled = std::lround(value * 100000.0);
        if (index < 0 || index >= kWearSettings || scaled < 0 || scaled > 2000000)
            return false;
        return CallInt(kWearSet, result, index + 8 * static_cast<int>(scaled)) && result.GetNumber() != 0;
    }

    int RaiseCarryWeight(int bonus)
    {
        Element result;
        if (!CallInt(kCarryWeight, result, bonus) || result.GetType() != Element::kType_Numeric)
            return 0;
        return static_cast<int>(result.GetNumber());
    }

    int PlayerLevel()
    {
        return static_cast<int>(Number(kLevel, 0));
    }

    bool ReadSkills(Skills& base)
    {
        Element result;
        if (!Call(kSkills, result))
            return false;
        std::vector<Element> values = Elements(result);
        if (values.size() != kSkillCount)
            return false;
        for (int s = 0; s < kSkillCount; ++s)
            base[s] = static_cast<int>(std::lround(values[s].GetNumber()));
        return true;
    }

    int AddSkill(Skill skill, int add)
    {
        Element result;
        if (!CallInt(static_cast<Id>(kAddSkillFirst + skill), result, add))
            return -1;
        return static_cast<int>(std::lround(result.GetNumber()));
    }

    int LevelUpSkillPoints()
    {
        return static_cast<int>(Number(kMenuSkillPoints, -1));
    }

    int LevelUpPerks()
    {
        return static_cast<int>(Number(kMenuPerks, -1));
    }

    std::vector<uint32_t> AvailablePerks()
    {
        std::vector<uint32_t> perks;
        Element result;
        if (!Call(kPerks, result))
            return perks;
        for (const Element& e : Elements(result))
            if (uint32_t id = e.GetFormID())
                perks.push_back(id);
        return perks;
    }

    bool AddPerk(uint32_t perk)
    {
        Element result;
        return CallForm(kAddPerk, result, LookupForm(perk)) && result.GetNumber() > 0;
    }

    bool SetLevelUpPage(int page)
    {
        Element result;
        return CallInt(kPage, result, page) && result.GetNumber() != 0;
    }

    bool SetLevelUpSkillPointsLeft(int left)
    {
        Element result;
        return CallInt(kClearPoints, result, left) && result.GetNumber() != 0;
    }

    bool ReadArmor(std::vector<ArmorItem>& items, bool& powerArmorTraining)
    {
        items.clear();
        powerArmorTraining = Number(kPowerArmorTraining, 0) != 0;
        Element result;
        if (!Call(kArmor, result))
            return false;
        std::vector<Element> values = Elements(result);
        constexpr size_t kFields = 8;
        if (values.size() % kFields)
            return false;
        for (size_t i = 0; i < values.size(); i += kFields)
        {
            ArmorItem item;
            item.form = values[i].GetFormID();
            item.slots = static_cast<uint32_t>(values[i + 1].GetNumber());
            item.dt = static_cast<float>(values[i + 2].GetNumber());
            item.dr = static_cast<float>(values[i + 3].GetNumber());
            item.health = static_cast<float>(values[i + 4].GetNumber());
            item.value = static_cast<int>(values[i + 5].GetNumber());
            item.weight = static_cast<float>(values[i + 6].GetNumber());
            int flags = static_cast<int>(values[i + 7].GetNumber());
            item.equipped = flags & 1;
            item.powerArmor = flags & 2;
            item.quest = flags & 4;
            item.playable = flags & 8;
            item.enchanted = flags & 16;
            item.factionGear = flags & 32;
            if (item.form)
                items.push_back(item);
        }
        return true;
    }

    bool Equip(uint32_t form, float health)
    {
        Element result;
        return CallFormFloat(kEquip, result, LookupForm(form), health) && result.GetNumber() > 0;
    }

    bool Worn(uint32_t form)
    {
        Element result;
        return CallForm(kWorn, result, LookupForm(form)) && result.GetNumber() > 0;
    }

    bool ReadWeapons(std::vector<WeaponItem>& items)
    {
        items.clear();
        Element result;
        if (!Call(kWeapons, result))
            return false;
        std::vector<Element> values = Elements(result);
        constexpr size_t kFields = 12;
        if (values.size() % kFields)
            return false;
        for (size_t i = 0; i < values.size(); i += kFields)
        {
            WeaponItem w;
            w.form = values[i].GetFormID();
            w.type = static_cast<int>(values[i + 1].GetNumber());
            w.skill = SkillOfActorValue(static_cast<int>(values[i + 2].GetNumber()));
            w.projectiles = static_cast<int>(values[i + 3].GetNumber());
            w.scoped = values[i + 4].GetNumber() != 0;
            w.dps = static_cast<float>(values[i + 5].GetNumber());
            w.health = static_cast<float>(values[i + 6].GetNumber());
            w.mods = static_cast<uint32_t>(values[i + 7].GetNumber());
            w.clip = static_cast<int>(values[i + 8].GetNumber());
            w.rounds = static_cast<int>(values[i + 9].GetNumber());
            w.weight = static_cast<float>(values[i + 10].GetNumber());
            int flags = static_cast<int>(values[i + 11].GetNumber());
            w.equipped = flags & 1;
            w.quest = flags & 4;
            w.playable = flags & 8;
            if (w.form)
                items.push_back(w);
        }
        return true;
    }

    bool WeaponInHand(uint32_t last, uint32_t& form, int& rounds)
    {
        form = 0;
        rounds = -1;
        Element result;
        TESForm* lastForm = last ? LookupForm(last) : nullptr;
        Script* script = g_functions[kWeaponInHand].script;
        if (!script || !Player() || !g_script->CallFunction(script, Player(), nullptr, &result, 1, lastForm))
            return false;
        std::vector<Element> values = Elements(result);
        if (values.size() != 2)
            return false;
        form = values[0].GetFormID();
        rounds = static_cast<int>(values[1].GetNumber());
        return true;
    }

    bool EquipWeapon(uint32_t form, float health, uint32_t mods)
    {
        Element result;
        return CallFormFloatInt(kEquipWeapon, result, LookupForm(form), health, static_cast<int>(mods)) &&
            result.GetNumber() > 0;
    }

    bool ReadHotkeys(Hotkeys& forms)
    {
        forms.fill(0);
        Element result;
        if (!Call(kHotkeys, result))
            return false;
        std::vector<Element> values = Elements(result);
        if (values.size() != kHotkeySlots)
            return false;
        for (int slot = 0; slot < kHotkeySlots; ++slot)
            forms[slot] = values[slot].GetFormID();
        return true;
    }

    bool SetHotkey(int slot, uint32_t form)
    {
        Element result;
        TESForm* f = LookupForm(form);  // SetHotkeyItem dereferences the form: never pass a null one
        return f && slot >= 0 && slot < kHotkeySlots && CallIntForm(kSetHotkey, result, slot + 1, f) &&
            result.GetNumber() > 0;
    }

    bool ClearHotkey(int slot)
    {
        Element result;
        return slot >= 0 && slot < kHotkeySlots && CallInt(kClearHotkey, result, slot + 1) && result.GetNumber() > 0;
    }

    int ItemCount(uint32_t form)
    {
        Element result;
        TESForm* f = LookupForm(form);
        if (!f)
            return 0;  // not in the load order
        if (!CallForm(kItemCount, result, f) || result.GetType() != Element::kType_Numeric)
            return -1;
        return static_cast<int>(result.GetNumber());
    }

    float GrenadeBlast(uint32_t form)
    {
        Element result;
        if (!CallForm(kBlast, result, LookupForm(form)) || result.GetType() != Element::kType_Numeric)
            return 0;
        return static_cast<float>(result.GetNumber());
    }

    bool HotkeysReady()
    {
        for (Id id : {kHotkeys, kSetHotkey, kClearHotkey, kItemCount})
            if (!g_functions[id].script)
                return false;
        return true;
    }

    bool BarterOpen()
    {
        return Number(kBarterOpen, 0) != 0;
    }

    bool ReadMerchant(Merchant& merchant)
    {
        merchant = {};
        Element result;
        if (!Call(kMerchant, result))
            return false;
        std::vector<Element> values = Elements(result);
        if (values.size() != 5)
            return false;
        merchant.ref = values[0].GetFormID();
        merchant.container = values[1].GetFormID();
        merchant.caps = static_cast<int>(values[2].GetNumber());
        merchant.sellFactor = static_cast<float>(values[3].GetNumber());
        merchant.gold = static_cast<int>(values[4].GetNumber());
        return merchant.ref && merchant.container;
    }

    bool ReadSellItems(std::vector<SellItem>& items, bool& powerArmorTraining)
    {
        items.clear();
        powerArmorTraining = Number(kPowerArmorTraining, 0) != 0;
        Element result;
        if (!Call(kSellItems, result))
            return false;
        std::vector<Element> values = Elements(result);
        constexpr size_t kFields = 14;
        if (values.size() % kFields)
            return false;
        items.reserve(values.size() / kFields);
        for (size_t i = 0; i < values.size(); i += kFields)
        {
            const Element* v = &values[i];
            SellItem item;
            item.form = v[0].GetFormID();
            const int type = static_cast<int>(v[1].GetNumber());
            item.count = static_cast<int>(v[2].GetNumber());
            item.value = static_cast<int>(v[3].GetNumber());
            item.health = static_cast<float>(v[4].GetNumber());
            item.mods = static_cast<uint32_t>(v[5].GetNumber());
            const int flags = static_cast<int>(v[6].GetNumber());
            item.equipped = flags & 1;
            item.quest = flags & 4;
            item.playable = flags & 8;
            item.craftingPart = flags & 128;
            const float weight = static_cast<float>(v[13].GetNumber());
            if (type == 40)
            {
                item.category = SellCategory::kWeapon;
                WeaponItem& w = item.weapon;
                w.form = item.form;
                w.type = static_cast<int>(v[7].GetNumber());
                w.skill = SkillOfActorValue(static_cast<int>(v[8].GetNumber()));
                w.projectiles = static_cast<int>(v[9].GetNumber());
                w.scoped = v[10].GetNumber() != 0;
                w.dps = static_cast<float>(v[11].GetNumber());
                w.health = item.health;
                w.mods = item.mods;
                w.weight = weight;
                w.equipped = item.equipped;
                w.quest = item.quest;
                w.playable = item.playable;
                item.caliber = v[12].GetFormID();
            }
            else if (type == 24)
            {
                item.category = SellCategory::kArmor;
                ArmorItem& a = item.armor;
                a.form = item.form;
                a.slots = static_cast<uint32_t>(v[7].GetNumber());
                a.dt = static_cast<float>(v[8].GetNumber());
                a.dr = static_cast<float>(v[9].GetNumber());
                a.health = item.health;
                a.value = item.value;
                a.weight = weight;
                a.equipped = item.equipped;
                a.quest = item.quest;
                a.playable = item.playable;
                a.enchanted = flags & 16;
                a.factionGear = flags & 32;
                a.powerArmor = flags & 64;
            }
            else
                item.category = SellCategory::kMisc;
            if (item.form && item.form != kCaps && item.count > 0)  // caps are misc items too
                items.push_back(item);
        }
        return true;
    }

    int MoveStack(const SellItem& item, uint32_t container)
    {
        TESForm* base = LookupForm(item.form);
        TESForm* target = LookupForm(container);
        Script* script = g_functions[kMoveStack].script;
        if (!base || !target || !script || !Player())
            return -1;
        void* bits = nullptr;
        std::memcpy(&bits, &item.health, sizeof(float));
        Element result;
        if (!g_script->CallFunction(script, Player(), nullptr, &result, 4, base, bits,
                reinterpret_cast<void*>(static_cast<uintptr_t>(item.mods)), target) ||
            result.GetType() != Element::kType_Numeric)
            return -1;
        return static_cast<int>(result.GetNumber());
    }

    int TakeCaps(uint32_t container, int caps)
    {
        Element result;
        TESForm* from = LookupForm(container);
        Script* script = g_functions[kTakeCaps].script;
        if (!from || !script || !Player() || caps <= 0 ||
            !g_script->CallFunction(script, Player(), nullptr, &result, 2, from, reinterpret_cast<void*>(caps)))
            return 0;
        return static_cast<int>(result.GetNumber());
    }

    void RefreshBarter()
    {
        Element result;
        Call(kRefreshBarter, result);
    }

    int ModIndex(const std::string& file)
    {
        // The loaded files by load order index (read only; a string argument does not reach GetModIndex in a script
        // function, c124)
        auto* data = *reinterpret_cast<DataHandler**>(kDataHandler);
        if (!data)
            return -1;
        const UInt32 count = (std::min)(data->modList.loadedModCount, static_cast<UInt32>(0xFF));
        for (UInt32 i = 0; i < count; ++i)
        {
            const ModInfo* mod = data->modList.loadedMods[i];
            if (mod && _stricmp(mod->name, file.c_str()) == 0)
                return static_cast<int>(i);
        }
        return -1;
    }

    bool FormExists(uint32_t form)
    {
        return LookupForm(form) != nullptr;
    }

    bool Ask(const std::string& text, const char* first, const char* second)
    {
        if (g_asking)
            return false;
        g_question = text;
        g_answer = -1;
        g_asking = true;
        // The buttons, then NULL (see xNVSE's GameAPI.h); 0x17: the game's message box menu
        if (!ShowMessageBox(g_question.c_str(), 0, 0, AnswerCallback, 0, 0x17, 0.0f, 0.0f, first, second, nullptr))
        {
            g_asking = false;
            return false;
        }
        return true;
    }

    int Answer()
    {
        return g_asking ? -1 : g_answer;
    }

    void Forget()
    {
        g_asking = false;
        g_answer = -1;
    }

    std::string Name(uint32_t form)
    {
        Element result;
        if (CallForm(kName, result, LookupForm(form)) && result.GetString() && result.GetString()[0])
            return result.GetString();
        return "?";
    }

    void Message(const std::string& text, float seconds)
    {
        QueueUIMessage(text.c_str(), 0, nullptr, nullptr, seconds, false);
    }
}
