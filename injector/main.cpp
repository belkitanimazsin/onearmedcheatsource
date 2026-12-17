#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <TlHelp32.h>
#include <cstdio>
#include <filesystem>
#include <string>
#include <thread>
#include <chrono>

namespace fs = std::filesystem;

static DWORD FindProcessByName(const wchar_t* processName) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) {
        return 0;
    }

    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    DWORD pid = 0;

    if (Process32FirstW(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, processName) == 0) {
                pid = pe.th32ProcessID;
                break;
            }
        } while (Process32NextW(snap, &pe));
    }

    CloseHandle(snap);
    return pid;
}

struct WindowSearch {
    DWORD pid;
    HWND hwnd;
};

static BOOL CALLBACK EnumWindowsForPid(HWND hwnd, LPARAM lParam) {
    auto* search = reinterpret_cast<WindowSearch*>(lParam);
    DWORD winPid = 0;
    GetWindowThreadProcessId(hwnd, &winPid);
    if (winPid == search->pid && IsWindowVisible(hwnd) && GetWindowTextLengthW(hwnd) > 0) {
        search->hwnd = hwnd;
        return FALSE;
    }
    return TRUE;
}

static bool HasVisibleWindow(DWORD pid) {
    WindowSearch search{pid, nullptr};
    EnumWindows(EnumWindowsForPid, reinterpret_cast<LPARAM>(&search));
    return search.hwnd != nullptr;
}

static bool IsModuleLoaded(DWORD pid, const wchar_t* moduleName) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snap == INVALID_HANDLE_VALUE) {
        return false;
    }

    MODULEENTRY32W me{};
    me.dwSize = sizeof(me);
    bool found = false;
    if (Module32FirstW(snap, &me)) {
        do {
            if (_wcsicmp(me.szModule, moduleName) == 0) {
                found = true;
                break;
            }
        } while (Module32NextW(snap, &me));
    }

    CloseHandle(snap);
    return found;
}

static bool InjectDll(DWORD pid, const std::wstring& dllPath) {
    HANDLE hProc = OpenProcess(
        PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION |
        PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ,
        FALSE, pid);

    if (!hProc) {
        std::printf("[!] OpenProcess failed (error %lu). Try running as Administrator.\n", GetLastError());
        return false;
    }

    const size_t sizeBytes = (dllPath.size() + 1) * sizeof(wchar_t);
    void* remoteMem = VirtualAllocEx(hProc, nullptr, sizeBytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remoteMem) {
        std::printf("[!] VirtualAllocEx failed (error %lu).\n", GetLastError());
        CloseHandle(hProc);
        return false;
    }

    if (!WriteProcessMemory(hProc, remoteMem, dllPath.c_str(), sizeBytes, nullptr)) {
        std::printf("[!] WriteProcessMemory failed (error %lu).\n", GetLastError());
        VirtualFreeEx(hProc, remoteMem, 0, MEM_RELEASE);
        CloseHandle(hProc);
        return false;
    }

    HMODULE hKernel32 = GetModuleHandleW(L"kernel32.dll");
    auto pLoadLibraryW = reinterpret_cast<LPTHREAD_START_ROUTINE>(GetProcAddress(hKernel32, "LoadLibraryW"));

    HANDLE hThread = CreateRemoteThread(hProc, nullptr, 0, pLoadLibraryW, remoteMem, 0, nullptr);
    if (!hThread) {
        std::printf("[!] CreateRemoteThread failed (error %lu).\n", GetLastError());
        VirtualFreeEx(hProc, remoteMem, 0, MEM_RELEASE);
        CloseHandle(hProc);
        return false;
    }

    WaitForSingleObject(hThread, 10000);
    DWORD exitCode = 0;
    GetExitCodeThread(hThread, &exitCode);

    CloseHandle(hThread);
    VirtualFreeEx(hProc, remoteMem, 0, MEM_RELEASE);
    CloseHandle(hProc);

    if (exitCode == 0) {
        std::printf("[!] Remote LoadLibraryW returned NULL.\n");
        return false;
    }

    return true;
}

int wmain() {
    SetConsoleTitleW(L"OAR Injector - Waiting for One-Armed Robber");

    wchar_t exePath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    fs::path dllPath = fs::path(exePath).parent_path() / L"OARInternal.dll";

    if (!fs::exists(dllPath)) {
        std::printf("[!] Missing DLL: %ls\n", dllPath.c_str());
        std::printf("    Make sure OARInternal.dll is in the same folder as OARInjector.exe.\n");
        std::getchar();
        return 1;
    }

    const wchar_t* targetExe = L"OAR-Win64-Shipping.exe";
    std::printf("[*] Waiting for %ls...\n", targetExe);
    std::printf("    Launch One-Armed Robber from Steam whenever you're ready.\n");

    DWORD pid = 0;
    while ((pid = FindProcessByName(targetExe)) == 0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
    }

    std::printf("[+] Found %ls (PID: %lu)\n", targetExe, pid);

    if (IsModuleLoaded(pid, L"OARInternal.dll")) {
        std::printf("[!] OARInternal.dll is already injected.\n");
        std::this_thread::sleep_for(std::chrono::seconds(2));
        return 0;
    }

    std::printf("[*] Waiting for game window & D3D11 initialization...\n");
    while (!HasVisibleWindow(pid) || !IsModuleLoaded(pid, L"d3d11.dll")) {
        if (FindProcessByName(targetExe) != pid) {
            std::printf("[!] Game exited before initialization completed.\n");
            return 1;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
    }

    // Give UE4 a brief moment to finish creating the swapchain.
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));

    std::printf("[*] Injecting %ls...\n", dllPath.filename().c_str());
    if (InjectDll(pid, dllPath.wstring())) {
        std::printf("[+] Injected successfully!\n");
        std::printf("    Controls in-game:\n");
        std::printf("      INSERT : Toggle GXD Menu\n");
        std::printf("      END    : Unload cheat safely\n");
        std::this_thread::sleep_for(std::chrono::seconds(3));
        return 0;
    }

    std::printf("[!] Injection failed.\n");
    std::getchar();
    return 1;
}
