// Checks FindPluginContaining with two DLLs in an NVSE\Plugins folder, one holding the marker.
// Build and run: tests/modules.sh
#include "support/modules.hpp"

#include <cassert>
#include <cstdio>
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
    std::puts("modules: PASS");
    return 0;
}
