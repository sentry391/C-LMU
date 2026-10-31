#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <exception>
#include "core/Application.h"

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int nCmdShow) {
    try {
        Application app(hInstance, nCmdShow);
        return app.run();
    } catch (const std::exception& e) {
        // Application construction may throw (reader init, window creation):
        // surface it instead of letting the process die silently (L7).
        MessageBoxA(nullptr, e.what(), "LMU Broadcast error", MB_OK | MB_ICONERROR);
    } catch (...) {
        MessageBoxA(nullptr, "Unknown error", "LMU Broadcast error", MB_OK | MB_ICONERROR);
    }
    return 1;
}