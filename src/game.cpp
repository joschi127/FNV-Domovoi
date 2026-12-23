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
            kArmor, kPowerArmorTraining, kEquip, kWorn, kName,
            kAddSkillFirst,  // one per skill
            kCount = kAddSkillFirst + kSkillCount
        };
        Function g_functions[kCount];

        std::string Fn(const std::string& params, const std::string& body)
        {
            return "Begin Function {" + params + "}\n" + body + "\nEnd\n";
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
                Log("script function %s does not compile; what needs it is off", f.name);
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

    std::string Name(uint32_t form)
    {
        Element result;
        if (CallForm(kName, result, LookupForm(form)) && result.GetString() && result.GetString()[0])
            return result.GetString();
        return "?";
    }

    void Message(const std::string& text)
    {
        QueueUIMessage(text.c_str(), 0, nullptr, nullptr, 3.0f, false);
    }
}
