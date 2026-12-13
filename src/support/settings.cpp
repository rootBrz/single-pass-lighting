#include "support/settings.hpp"

#include <cstring>

namespace {

Settings gSettings;

} // namespace

void LoadSettings() {
    char path[MAX_PATH];
    HMODULE self = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCSTR>(&LoadSettings), &self);
    const DWORD length = GetModuleFileNameA(self, path, MAX_PATH);
    if (length <= 4 || length >= MAX_PATH)
        return;
    strcpy(path + length - 3, "ini"); // SinglePassLighting.dll -> SinglePassLighting.ini

    Settings& s = gSettings;
    s.singlePass = GetPrivateProfileIntA("Lighting", "bSinglePass", s.singlePass, path) != 0;
}

const Settings& GetSettings() {
    return gSettings;
}
