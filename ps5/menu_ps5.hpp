#pragma once
// The settings screen of the PS5 title: before the game starts and, with a button combination, while it is played. It only knows the
// settings, the controller's buttons and how the screen looks; host/window.cpp holds the game and shows the picture. No PS5 calls here, so
// tests/menu_test.cpp draws it on any computer. GPL-3.0-or-later.
#include <cstdint>
#include <string>
#include <vector>

namespace ab {

// The controller's buttons as bits: SDL's numbers 0 to 14 (A B X Y back guide start L3 R3 L1 R1 up down left right), then L2 and R2.
enum Button { Cross, Circle, Square, Triangle, Touchpad, Guide, Options, L3, R3, L1, R1, Up, Down, Left, Right, L2, R2, kButtons };
constexpr std::uint32_t bit(int b) { return 1u << b; }

struct Settings {
    int scale = 4, vsync = 0;  // 0 on, 1 low latency, 2 off
    int fxaa = 0, aniso = 8, sharpen = 40, brightness = 50, contrast = 50, saturation = 50;
    int upscaler = 2;                    // to the screen's resolution: 0 none, 1 CAS, 2 FSR 1
    int film_clean = 1, film_wide = 1;   // films: cleaned, as wide as the game
    int framegen = 60, output120 = 1;    // pictures a second made between the game's 30: 0, 60, 120; the display's 120 Hz, from the next start on
    int smooth = 1;                      // the letters and signs of the game's menus
    int aspect = 1, fill = 0;            // 4:3, 16:9, 16:10, 21:9, 32:9; stretched over the whole signal (ultrawide screens)
    int preset = 1;                      // performance, balanced, quality, ultra, 4 the player's own mix; follows from the others
    void use_preset();
    void find_preset();
    int volume = 100, vibration = 1;
    int cam_speed = 100, invert_y = 0, invert_x = 0, dead_zone = 8;  // the right stick: percent, percent
    int show = 1;                                                    // this screen when the game starts
    int language = 0;           // the menu's: an index of kLangCodes
    bool language_auto = true;  // it is the system's, until the player chooses one
    std::uint32_t combo = bit(L3) | bit(R3);
    int map[kButtons];  // for each button of the PS2's pad (same numbers; Touchpad is Select, Options is Start) the PS5 button that is it
    Settings() { for (int i = 0; i < kButtons; ++i) map[i] = i; }
    void set(const std::string &name, const std::string &value);
    std::string text() const;  // settings.ini
};

// The right stick's two bytes (0x80 in the middle) with the camera's speed, dead zone and directions
void camera(const Settings &s, std::uint8_t &x, std::uint8_t &y);

struct Picture {
    std::vector<std::uint32_t> rgba;  // straight alpha, red in the low byte
    int width = 0, height = 0, x = 0, y = 0;
};

class Menu {
public:
    explicit Menu(Settings &s) : s_(s) {}
    bool open() const { return open_; }
    void show(bool at_start, std::uint32_t now);
    // the first controller's buttons; true when something changed that has to be applied
    bool input(std::uint32_t held, std::uint32_t now);
    bool wants_close() const { return closing_ && fade_ <= 0; }
    void closed() { open_ = false; }
    // true when the picture is another one than before (the caller shows it)
    bool draw(int window_width, int window_height, std::uint32_t now, Picture &out);

private:
    struct Row;
    std::vector<Row> rows() const;
    void change(int row, int step);
    void go_tab(int step, std::uint32_t now);
    Settings &s_;
    bool open_ = false, at_start_ = true, closing_ = false, dirty_ = true, wait_release_ = true;
    int tab_ = 0, row_ = 0;
    int capture_ = -1;  // the row that waits for a button
    std::uint32_t captured_ = 0, capture_until_ = 0;
    std::uint32_t before_ = 0, repeat_at_ = 0, last_draw_ = 0;
    float fade_ = 0, mark_ = 0, slide_ = 0, tab_mark_ = 0, scroll_ = 0;
    std::vector<float> knobs_;
};

int language_index(const std::string &code);
int console_language(int number);  // the console's own number of its language (SCE_SYSTEM_PARAM_LANG_*); English when the menu does not have it

}  // namespace ab
