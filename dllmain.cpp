#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <thread>
#include <chrono>
#include "ue4.hpp"
#include "d3d11_hook.hpp"

static HMODULE g_Module = nullptr;

static DWORD WINAPI MainThread(LPVOID) {
    if (!ue4::Initialize()) {
        FreeLibraryAndExitThread(g_Module, 1);
        return 1;
    }

    if (!d3d11_hook::Initialize()) {
        FreeLibraryAndExitThread(g_Module, 1);
        return 1;
    }

    while ((GetAsyncKeyState(VK_END) & 0x8000) == 0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    d3d11_hook::Shutdown();
    ue4::Shutdown();
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    FreeLibraryAndExitThread(g_Module, 0);
    return 0;
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_Module = hModule;
        DisableThreadLibraryCalls(hModule);
        HANDLE hThread = CreateThread(nullptr, 0, MainThread, nullptr, 0, nullptr);
        if (hThread) {
            CloseHandle(hThread);
        }
    }
    return TRUE;
}
