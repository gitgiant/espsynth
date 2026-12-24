// Which board this is built for, as switches for the few places in the shared sources that differ. This one is the
// DevKit board; tools/one_board/full/build.sh writes another in its place for the CrowPanel e-ink board.
#pragma once
#define BOARD_NAME "synth"     // its name on the network: synth.local
#define BOARD_PANEL 0          // 1: the e-ink terminal runs on this same chip (panel_here.cpp), not at the end of a cable
#define BOARD_NUMPAD 0         // 1: the numpad over Bluetooth (blepad.cpp) and the panel's screens made for it (tabs.inc)
#define BOARD_MONO 0           // 1: the amp plays one side only, so it gets both sides mixed
#define BUILD_ID ""            // the commit and time it was built from, where the build script fills it in
#define BACKUP_NETWORK "ESP32-Matrix"   // its own Wi-Fi, while there is no other
#define SYNTH_NETWORK "ESP32-Synth"     // the e-ink synth's own Wi-Fi: joined when home is not there (matrixlink.h)
