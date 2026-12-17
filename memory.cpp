#include "memory.hpp"
#include <vector>
#include <cstdlib>

namespace mem {

uintptr_t FindPattern(HMODULE module, const char* pattern) {
    if (!module || !pattern) return 0;

    auto base = reinterpret_cast<const uint8_t*>(module);
    auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;

    auto nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return 0;

    const size_t sizeOfImage = nt->OptionalHeader.SizeOfImage;

    std::vector<int> bytes;
    const char* cur = pattern;
    while (*cur) {
        if (*cur == ' ') {
            ++cur;
            continue;
        }
        if (*cur == '?') {
            bytes.push_back(-1);
            ++cur;
            if (*cur == '?') ++cur;
        } else {
            char* end = nullptr;
            bytes.push_back(static_cast<int>(std::strtoul(cur, &end, 16)));
            cur = end;
        }
    }

    if (bytes.empty() || sizeOfImage < bytes.size()) return 0;

    const size_t patLen = bytes.size();
    const int* patData = bytes.data();

    for (size_t i = 0; i <= sizeOfImage - patLen; ++i) {
        bool match = true;
        for (size_t j = 0; j < patLen; ++j) {
            if (patData[j] != -1 && base[i + j] != static_cast<uint8_t>(patData[j])) {
                match = false;
                break;
            }
        }
        if (match) {
            return reinterpret_cast<uintptr_t>(base + i);
        }
    }

    return 0;
}

uintptr_t ResolveRip(uintptr_t instrAddr, int dispOffset, int instrSize) {
    if (!instrAddr) return 0;
    int32_t disp = *reinterpret_cast<const int32_t*>(instrAddr + dispOffset);
    return instrAddr + instrSize + disp;
}

}
