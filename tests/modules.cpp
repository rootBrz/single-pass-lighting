// Checks FindPluginContaining with two DLLs in an NVSE\Plugins folder, one holding the marker, and RefersTo with a
// detour that keeps the function it replaced, one that does not, and stubs outside any DLL.
// Build and run: tests/modules.sh
#include "support/modules.hpp"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <windows.h>

int main() {
    char name[MAX_PATH];
    assert(LoadLibraryA("modules_test\\Data\\NVSE\\Plugins\\plain.dll"));
    assert(!FindPluginContaining("ObjectTemplate", name, sizeof(name))); // this exe holds it too, but is no plugin
    assert(LoadLibraryA("modules_test\\Data\\NVSE\\Plugins\\marker.dll"));
    assert(FindPluginContaining("ObjectTemplate", name, sizeof(name)) && !lstrcmpiA(name, "marker.dll"));
    assert(ModuleNameAt(reinterpret_cast<uintptr_t>(GetProcAddress(GetModuleHandleA("plain.dll"), "Plain")), name,
                        sizeof(name)) &&
           !lstrcmpiA(name, "plain.dll"));
    // detour.dll's Detour(old) keeps old, as a hook that calls on does.
    const HMODULE detour = LoadLibraryA("modules_test\\Data\\NVSE\\Plugins\\detour.dll");
    const uintptr_t code = reinterpret_cast<uintptr_t>(GetProcAddress(detour, "Detour"));
    const uintptr_t hook = 0x5A17C0DE; // no function there: only its address is looked for
    assert(code && !RefersTo(code, hook));
    reinterpret_cast<void (*)(uintptr_t)>(code)(hook);
    assert(RefersTo(code, hook));
    assert(!RefersTo(reinterpret_cast<uintptr_t>(GetProcAddress(GetModuleHandleA("plain.dll"), "Plain")), hook));
    // A stub in allocated memory, jumping to the hook from the last bytes of its page.
    auto* page = static_cast<uint8_t*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    assert(page && !RefersTo(reinterpret_cast<uintptr_t>(page), hook));
    page[4091] = 0xE9;
    const uint32_t offset = hook - reinterpret_cast<uintptr_t>(page + 4096);
    memcpy(page + 4092, &offset, 4);
    assert(RefersTo(reinterpret_cast<uintptr_t>(page), hook));
    assert(!RefersTo(0, hook));
    std::puts("modules: PASS");
    return 0;
}
