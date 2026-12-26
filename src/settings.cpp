// FNV-Domovoi. Copyright (c) 2026 joschi127. zlib licence, see LICENSE.

#include "settings.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>

#include <windows.h>

namespace domovoi
{
    namespace
    {
        std::string Read(const std::string& path, const char* section, const char* key, const char* fallback)
        {
            char value[128];
            GetPrivateProfileStringA(section, key, fallback, value, sizeof(value), path.c_str());
            return value;
        }

        bool Flag(const std::string& path, const char* section, const char* key, bool fallback)
        {
            std::string v = Read(path, section, key, fallback ? "1" : "0");
            for (char& c : v)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (v.empty())
                return fallback;
            return !(v[0] == '0' || v == "false" || v == "off" || v == "no");
        }
    }

    std::vector<std::string> ReadSection(const std::string& path, const char* section, bool* cut)
    {
        std::vector<std::string> lines;
        // A temporary buffer, gone when the call returns (the list has some hundred short lines)
        std::vector<char> buffer(64 * 1024);
        DWORD size = GetPrivateProfileSectionA(section, buffer.data(), static_cast<DWORD>(buffer.size()), path.c_str());
        // The call fills the buffer up to two bytes short when the section does not fit: the rest is lost
        if (cut)
            *cut = size + 2 >= buffer.size();
        for (DWORD i = 0; i < size;)
        {
            const char* line = buffer.data() + i;
            size_t length = std::strlen(line);
            if (length && line[0] != ';' && line[0] != '#')
                lines.emplace_back(line, length);
            i += static_cast<DWORD>(length) + 1;
        }
        return lines;
    }

    bool SettingsFile::Refresh()
    {
        WIN32_FILE_ATTRIBUTE_DATA data{};
        unsigned long long stamp = 0;
        if (GetFileAttributesExA(m_path.c_str(), GetFileExInfoStandard, &data))
            stamp = (static_cast<unsigned long long>(data.ftLastWriteTime.dwHighDateTime) << 32) |
                data.ftLastWriteTime.dwLowDateTime;
        if (stamp == m_stamp)
            return false;
        m_stamp = stamp;
        Settings s;  // defaults for whatever the file leaves out (or no file)
        s.enabled = Flag(m_path, "General", "bEnabled", s.enabled);
        s.messages = Flag(m_path, "General", "bMessages", s.messages);
        s.weaponWear = std::clamp(static_cast<float>(std::atof(Read(m_path, "Character", "fWeaponWear", "1").c_str())), 0.0f, 10.0f);
        s.armorWear = std::clamp(static_cast<float>(std::atof(Read(m_path, "Character", "fArmorWear", "1").c_str())), 0.0f, 10.0f);
        s.messageSeconds = static_cast<float>(std::atof(Read(m_path, "General", "fMessageSeconds", "6").c_str()));
        s.levelUpCloseDelay = static_cast<float>(std::atof(Read(m_path, "Character", "fCloseDelay", "1").c_str()));
        s.character = Flag(m_path, "Character", "bEnabled", s.character);
        s.build = Read(m_path, "Character", "sBuild", s.build.c_str());
        s.equip = Flag(m_path, "Equip", "bEnabled", s.equip);
        s.margin = static_cast<float>(std::atof(Read(m_path, "Equip", "fMargin", "1.0").c_str()));
        s.clothingGuardDT = static_cast<float>(std::atof(Read(m_path, "Equip", "fClothingGuardDT", "5").c_str()));
        s.afterContainer = Flag(m_path, "Equip", "bAfterContainer", s.afterContainer);
        s.afterBarter = Flag(m_path, "Equip", "bAfterBarter", s.afterBarter);
        s.afterSleepWait = Flag(m_path, "Equip", "bAfterSleepWait", s.afterSleepWait);
        s.weapons = Flag(m_path, "Weapons", "bEnabled", s.weapons);
        s.weaponBetter = static_cast<float>(std::atof(Read(m_path, "Weapons", "fBetter", "0.15").c_str()));
        s.weaponMinMagazines = std::atoi(Read(m_path, "Weapons", "iMinMagazines", "3").c_str());
        s.weaponMinRounds = std::atoi(Read(m_path, "Weapons", "iMinRounds", "20").c_str());
        s.weaponHoldSeconds = std::atoi(Read(m_path, "Weapons", "iHoldSeconds", "120").c_str());
        s.weaponOutOfAmmo = Flag(m_path, "Weapons", "bOutOfAmmo", s.weaponOutOfAmmo);
        s.hotkeys = Flag(m_path, "Hotkeys", "bEnabled", s.hotkeys);
        for (const HotkeyCell& cell : HotkeyCells())
        {
            std::string key = std::string("s") + cell.key;
            std::string value = Read(m_path, "Hotkeys", key.c_str(), HotkeyKindName(cell.kind));
            s.hotkeyLayout[cell.slot] = HotkeyKindFromName(value, cell.kind);
            if (HotkeyKindFromName(value, HotkeyKind::kAny) == HotkeyKind::kAny &&
                HotkeyKindFromName(value, HotkeyKind::kOff) == HotkeyKind::kOff)
                s.hotkeyUnknown += (s.hotkeyUnknown.empty() ? "" : ", ") + key + "=" + value;
        }
        s.carryWeight = std::atoi(Read(m_path, "Character", "iCarryWeight", "0").c_str());
        s.selling = Flag(m_path, "Selling", "bEnabled", s.selling);
        s.sellKeepWeapons = std::clamp(std::atoi(Read(m_path, "Selling", "iKeepWeapons", "2").c_str()), 1, 20);
        s.sellKeepArmor = std::clamp(std::atoi(Read(m_path, "Selling", "iKeepArmor", "2").c_str()), 1, 20);
        s.sellRareValue = static_cast<float>(std::atof(Read(m_path, "Selling", "fRareValue", "1000").c_str()));
        if (s.sellRareValue <= 0)
            s.sellRareValue = 1000.0f;
        s.tidyAfterLoad = Flag(m_path, "Test", "bTidyAfterLoad", s.tidyAfterLoad);
        s.tidyNow = Flag(m_path, "Test", "bTidyNow", s.tidyNow);
        m_settings = s;
        return true;
    }

    void SettingsFile::ClearTidyNow()
    {
        m_settings.tidyNow = false;
        WritePrivateProfileStringA("Test", "bTidyNow", "0", m_path.c_str());
    }
}
