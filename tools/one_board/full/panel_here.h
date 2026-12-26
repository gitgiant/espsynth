// The e-ink terminal on the same chip as its host: the link is two buffers in memory, no cable.
#pragma once
#include <Arduino.h>
namespace eink { class Files; }
eink::Files &panelCard();    // the SD card, for the synth's own files (songs, store.cpp)
Stream &panelHereStart();   // starts the terminal's task; returns the host's end of the link
bool panelFlipped();         // the picture is turned by 180 degrees, for a panel mounted the other way up
void panelFlip(bool on);     // kept over a restart
bool panelTall();             // the panel is mounted upright: 272 wide, 792 high
void panelSetTall(bool on);   // kept over a restart; terminal.cpp then sends its screens anew
const int WALLPAPERS = 10;     // Off, and wallpaper.h's scenes
int panelWallpaper();         // the one on the home screen, 0: none
void panelSetWallpaper(int v);   // kept over a restart
bool panelKeys();              // chords and Live FX show what the number keys do, in place of the wallpaper
void panelSetKeys(bool on);    // kept over a restart
const int TIMING_MOST = 24;     // when a wallpaper steps: 12 is on the beat as measured, each one more is 25 ms earlier
int panelTiming();
void panelSetTiming(int v);
String panelTimingText(int v);
String panelWallpaperJson();  // which it is, and its cost
struct SongLook;
struct SliceLook;
struct FxLook;
struct ChordLook;
struct SoundLook;
void panelChords(const ChordLook &look);   // upright: the chord pad, the same picture
void panelSound(const SoundLook &look);    // and above the menus of a sound
void panelFx(const FxLook *look);         // or Live FX, the same too
void panelSlices(const SliceLook *look);   // or a sample's slices, the same picture
void panelSong(const SongLook &look);   // what the Song tab's picture shows (songview.h), the panel's picture 1
void panelTouched();         // a key of the numpad: a wallpaper may move
void panelLoad(int &cpu, uint32_t &dropouts);   // the audio core's load in % over about a second; buffers that came late since the start
bool panelDark();            // white on black
void panelSetDark(bool on);  // kept over a restart
