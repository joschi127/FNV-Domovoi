// Domovoi-NV. Copyright (c) 2026 joschi127. zlib licence, see LICENSE.
//
// When to act and what to do: the level-up menu is answered as soon as it opens, armor is sorted out in the first
// calm moment after a container, a trader or sleeping/waiting closes (or when the INI asks).

#pragma once

#include "settings.h"

#include <cstdint>
#include <string>

namespace domovoi
{
    class Domovoi
    {
    public:
        explicit Domovoi(std::string iniPath) : m_ini(std::move(iniPath)) {}

        // Every game frame (cheap: real work only every few frames or when something happened)
        void Tick();
        // A save was loaded or a new game started: forget what belonged to the old one
        void OnLoad();
        void OnLeaveGame();

    private:
        void HandleLevelUp();
        void Tidy(const char* why);
        void Say(const std::string& text);

        SettingsFile m_ini;
        uint64_t m_frame = 0;
        int m_menu = 0;
        uint64_t m_levelUpSince = 0;   // frame the level-up menu was first seen (0: not open)
        bool m_levelUpDone = false;    // this menu was answered (or left to the player)
        uint64_t m_tidyAt = 0;         // tidy up at the first calm moment from this frame on (0: nothing pending)
        const char* m_tidyWhy = "";
        uint64_t m_nextIniCheck = 0;
    };
}
