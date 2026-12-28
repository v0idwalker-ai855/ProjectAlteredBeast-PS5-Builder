#pragma once
// The PS5 title's picture settings (ps5/menu_ps5.cpp) for PCSX2's renderer. GPL-3.0-or-later.
namespace ps2::gs::pcsx2 {
struct AbPicture {
    int fxaa = 0, aniso = 4, sharpen = 40, brightness = 50, contrast = 50, saturation = 50, vsync = 0;
    int upscaler = 2;    // 0 none (bilinear), 1 CAS, 2 FSR 1
    int aspect = 1;      // 4:3, 16:9, 16:10, 21:9, 32:9
    int fill = 0;        // the picture fills the signal: for a screen that has the chosen shape and stretches what it gets
    int film_clean = 1;  // films: block edges and bands softened, enlarged from their own resolution
    int framegen = 60;   // pictures a second, some of them made between two of the game: 0, 60, 120
    int smooth = 1;      // the menus' letters and signs, which the game draws as squares, smoothed
    int film_wide = 1;   // films as wide as the game's picture (16:9 at most) instead of 4:3
};
constexpr float kAbAspects[] = {4.f / 3, 16.f / 9, 16.f / 10, 64.f / 27, 32.f / 9};
void ab_graphics(const AbPicture &picture, bool live);
const AbPicture &ab_picture();
void ab_forget_pictures();            // no picture is made between the last one and the next (after a load, after the menu)
bool ab_film();                       // a film is playing
float ab_target_aspect(float window);  // the proportion the picture gets in a window (or screen) of this one
}
// runtime/src/system.cpp. wanted: what the game's camera shall use from its next set-up on (0: nothing is changed); seen: what it uses now
namespace ps2 { void ab_set_aspect(float wanted); float ab_seen_aspect(); }
