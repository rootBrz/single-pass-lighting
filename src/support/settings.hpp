// SinglePassLighting.ini next to the DLL. Missing keys keep these defaults.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once

struct Settings {
    bool singlePass = true; // [Lighting] bSinglePass; 0 keeps stock multi-pass lighting
};

void LoadSettings();
const Settings& GetSettings();
