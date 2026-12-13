#include "support/modules.hpp"

#include <cstring>
#include <tlhelp32.h>

namespace {

HMODULE ModuleAt(uintptr_t address) {
    HMODULE module = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCSTR>(address), &module);
    return module;
}

bool InPluginsFolder(const char* path) {
    char lower[MAX_PATH];
    lstrcpynA(lower, path, MAX_PATH);
    for (char* c = lower; *c; ++c)
        if (*c >= 'A' && *c <= 'Z')
            *c += 'a' - 'A';
    return strstr(lower, "\\nvse\\plugins\\") != nullptr;
}

// Searches the readable pages of [base, base + size).
bool ImageContains(const uint8_t* base, uint32_t size, const char* text) {
    const size_t length = strlen(text);
    for (const uint8_t* region = base; region < base + size;) {
        MEMORY_BASIC_INFORMATION info;
        if (!VirtualQuery(region, &info, sizeof(info)))
            return false;
        const uint8_t* end = static_cast<const uint8_t*>(info.BaseAddress) + info.RegionSize;
        if (end > base + size)
            end = base + size;
        const DWORD readable = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ |
                               PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
        if (info.State == MEM_COMMIT && (info.Protect & readable) && !(info.Protect & PAGE_GUARD))
            for (const uint8_t* p = region; p + length <= end; ++p)
                if (*p == static_cast<uint8_t>(text[0]) && !memcmp(p, text, length))
                    return true;
        region = end;
    }
    return false;
}

} // namespace

bool ModuleNameAt(uintptr_t address, char* name, uint32_t size) {
    char path[MAX_PATH];
    const HMODULE module = ModuleAt(address);
    if (!module || !GetModuleFileNameA(module, path, sizeof(path)))
        return false;
    const char* slash = strrchr(path, '\\');
    lstrcpynA(name, slash ? slash + 1 : path, size);
    return true;
}

bool FindPluginContaining(const char* text, char* name, uint32_t size) {
    const HMODULE self = ModuleAt(reinterpret_cast<uintptr_t>(&FindPluginContaining));
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
        return false;
    MODULEENTRY32 entry = {};
    entry.dwSize = sizeof(entry);
    bool found = false;
    for (BOOL more = Module32First(snapshot, &entry); more && !found; more = Module32Next(snapshot, &entry)) {
        if (entry.hModule == self || !InPluginsFolder(entry.szExePath))
            continue;
        if (ImageContains(entry.modBaseAddr, entry.modBaseSize, text)) {
            lstrcpynA(name, entry.szModule, size);
            found = true;
        }
    }
    CloseHandle(snapshot);
    return found;
}
