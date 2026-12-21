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

// Calls found(p, end) for every byte p of the readable pages of [base, base + size), end being the page range's, until
// it returns true.
template <typename Found> bool SearchImage(const uint8_t* base, uint32_t size, Found found) {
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
            for (const uint8_t* p = region; p < end; ++p)
                if (found(p, end))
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

bool RefersTo(uintptr_t code, uintptr_t target) {
    if (!code) // GetModuleHandleEx answers 0 with the exe
        return false;
    const uint8_t* base = reinterpret_cast<const uint8_t*>(ModuleAt(code));
    uint32_t size;
    if (base) {
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        size = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew)->OptionalHeader.SizeOfImage;
    } else { // a stub in allocated memory
        MEMORY_BASIC_INFORMATION info;
        if (!VirtualQuery(reinterpret_cast<const void*>(code), &info, sizeof(info)))
            return false;
        base = static_cast<const uint8_t*>(info.BaseAddress);
        size = info.RegionSize;
    }
    return SearchImage(base, size, [&](const uint8_t* p, const uint8_t* end) {
        uint32_t value;
        if (p + 4 > end)
            return false;
        memcpy(&value, p, 4);
        if (value == target)
            return true;
        if ((*p != 0xE8 && *p != 0xE9) || p + 5 > end)
            return false;
        memcpy(&value, p + 1, 4);
        return reinterpret_cast<uintptr_t>(p) + 5 + value == target;
    });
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
        const size_t length = strlen(text);
        if (SearchImage(entry.modBaseAddr, entry.modBaseSize, [&](const uint8_t* p, const uint8_t* end) {
                return *p == static_cast<uint8_t>(text[0]) && p + length <= end && !memcmp(p, text, length);
            })) {
            lstrcpynA(name, entry.szModule, size);
            found = true;
        }
    }
    CloseHandle(snapshot);
    return found;
}
