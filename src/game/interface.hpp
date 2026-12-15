// The game's own message box.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once

namespace game {

// Shows text in the game's message menu with an OK button. False while the interface does not exist yet (before
// the main menu): call again later.
bool ShowMessage(const char* text);

// Shows text for a few seconds in the corner notification, without pausing the game.
void ShowCornerMessage(const char* text);

} // namespace game
