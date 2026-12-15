#include "game/interface.hpp"

#include "game/addresses.hpp"

namespace game {

namespace {

// Interface::CreateMessageMenu: text, icon, title, callback, first button's result, context, background opacity
// and menu width overrides (0: default), then button labels ending in nullptr.
using CreateMessageMenuFn = bool(__cdecl*)(const char*, const char*, const char*, void*, int, int, float, float,
                                           const char*, ...);

} // namespace

bool ShowMessage(const char* text) {
    const auto create = reinterpret_cast<CreateMessageMenuFn>(addr::kCreateMessageMenu);
    // Context 23 and no callback, as the ShowMessage script command shows a message box.
    return create(text, nullptr, nullptr, nullptr, 0, 23, 0.0f, 0.0f, "OK", nullptr);
}

void ShowCornerMessage(const char* text) {
    using ShowFn = bool(__cdecl*)(const char*, int, const char*, const char*, float, bool);
    reinterpret_cast<ShowFn>(addr::kShowCornerMessage)(text, 0, nullptr, nullptr, 3.0f, true);
}

} // namespace game
