// FNV-Domovoi. Copyright (c) 2026 joschi127. zlib licence, see LICENSE.
//
// xNVSE plugin entry. Settings: Data\Config\FNV-Domovoi.ini (read again when it changes); log: FNV-Domovoi.log next
// to FalloutNV.exe. No ESP and nothing of its own in the save.

#include "domovoi.h"
#include "game.h"
#include "log.h"

#include "nvse/PluginAPI.h"

#include <memory>
#include <string>

namespace
{
    PluginHandle g_handle = static_cast<PluginHandle>(kPluginHandle_Invalid);
    std::unique_ptr<domovoi::Domovoi> g_domovoi;

    void OnMessage(NVSEMessagingInterface::Message* message)
    {
        if (!g_domovoi)
            return;
        switch (message->type)
        {
        case NVSEMessagingInterface::kMessage_MainGameLoop:
            g_domovoi->Tick();
            break;
        case NVSEMessagingInterface::kMessage_PostLoadGame:
        case NVSEMessagingInterface::kMessage_NewGame:
            g_domovoi->OnLoad();
            break;
        case NVSEMessagingInterface::kMessage_ExitToMainMenu:
        case NVSEMessagingInterface::kMessage_PreLoadGame:
            g_domovoi->OnLeaveGame();
            break;
        default:
            break;
        }
    }
}

extern "C"
{
    bool NVSEPlugin_Query(const NVSEInterface* nvse, PluginInfo* info)
    {
        info->infoVersion = PluginInfo::kInfoVersion;
        info->name = "FNV-Domovoi";
        info->version = DOMOVOI_VERSION_NUMBER;
        return !nvse->isEditor && nvse->runtimeVersion == RUNTIME_VERSION_1_4_0_525;
    }

    bool NVSEPlugin_Load(NVSEInterface* nvse)
    {
        g_handle = nvse->GetPluginHandle();
        std::string root = nvse->GetRuntimeDirectory();
        domovoi::OpenLog(root + "FNV-Domovoi.log");
        domovoi::Log("FNV-Domovoi " DOMOVOI_VERSION " loaded (xNVSE %08X)", nvse->nvseVersion);
        // NVSEScriptInterface::CompileScript exists since xNVSE 6.2.6; the interface has no version field
        if (nvse->nvseVersion < MAKE_NEW_VEGAS_VERSION(6, 2, 6))
        {
            domovoi::Log("xNVSE 6.2.6 or newer is needed; off");
            return true;
        }
        if (!domovoi::game::Init(nvse))
        {
            domovoi::Log("xNVSE lacks the script or array interface; off");
            return true;
        }
        auto* messaging = static_cast<NVSEMessagingInterface*>(nvse->QueryInterface(kInterface_Messaging));
        if (!messaging || !messaging->RegisterListener(g_handle, "NVSE", OnMessage))
        {
            domovoi::Log("could not listen to xNVSE messages; off");
            return true;
        }
        g_domovoi = std::make_unique<domovoi::Domovoi>(root + "Data\\Config\\FNV-Domovoi.ini");
        return true;
    }
}
