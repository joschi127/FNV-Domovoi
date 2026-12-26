// FNV-Domovoi. Copyright (c) 2026 joschi127. zlib licence, see LICENSE.
//
// Game addresses are for FalloutNV.exe 1.4.0.525 and are the ones in xNVSE's public headers and sources.

#include "game.h"

#include "log.h"

#include "nvse/PluginAPI.h"
#include "nvse/GameAPI.h"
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

namespace domovoi::game
{
    namespace
    {
        using Element = NVSEArrayVarInterface::Element;

        constexpr uintptr_t kPlayerSingleton = 0x011DEA3C;  // PlayerCharacter**
        constexpr uintptr_t kFormMap = 0x011C54C0;          // NiTPointerMap<TESForm>* by form ID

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
            kAddSkillFirst,  // one per skill
            kCount = kAddSkillFirst + kSkillCount
        };
        Function g_functions[kCount];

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
