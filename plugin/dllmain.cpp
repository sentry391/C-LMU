#include <windows.h>
#include <exception>
#include "../DOCS/PluginObjects.hpp"
#include "LMUBroadcastPlugin.h"

// ======================================================================
// DllMain - the plugin object is owned by the host and torn down through
// DestroyPluginObject(), so there is nothing to do here (L40).
// ======================================================================

BOOL APIENTRY DllMain(HMODULE /*hModule*/, DWORD /*ul_reason_for_call*/, LPVOID /*lpReserved*/)
{
    return TRUE;
}

// ======================================================================
// Required exports for LMU plugin system
// ======================================================================

extern "C" __declspec(dllexport) const char* __cdecl GetPluginName()
{
    return "LMU Broadcast Bridge";
}

extern "C" __declspec(dllexport) PluginObjectType __cdecl GetPluginType()
{
    return PO_INTERNALS;
}

extern "C" __declspec(dllexport) int __cdecl GetPluginVersion()
{
    return 8; // InternalsPluginV08
}

extern "C" __declspec(dllexport) PluginObject* __cdecl CreatePluginObject()
{
    // An exception here would propagate into the game's plugin loader; return
    // nullptr instead so the host reports "failed to load" cleanly (L41).
    try {
        return new LMUBroadcastPlugin();
    } catch (const std::exception& e) {
        OutputDebugStringA("LMU Broadcast: CreatePluginObject failed: ");
        OutputDebugStringA(e.what());
        OutputDebugStringA("\n");
    } catch (...) {
        OutputDebugStringA("LMU Broadcast: CreatePluginObject failed (unknown)\n");
    }
    return nullptr;
}

extern "C" __declspec(dllexport) void __cdecl DestroyPluginObject(PluginObject* obj)
{
    delete static_cast<LMUBroadcastPlugin*>(obj);
}
