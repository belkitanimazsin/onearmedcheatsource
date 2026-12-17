#pragma once
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <cstdint>

namespace mem {
    uintptr_t FindPattern(HMODULE module, const char* pattern);
    uintptr_t ResolveRip(uintptr_t instrAddr, int dispOffset, int instrSize);

    inline bool IsValidPtr(const void* ptr) {
        auto addr = reinterpret_cast<uintptr_t>(ptr);
        return addr > 0x10000ULL && addr < 0x7FFFFFFFFFFFULL;
    }

    template <typename T>
    inline T Read(uintptr_t addr) {
        return *reinterpret_cast<const T*>(addr);
    }
}
