#include "menu_ps5.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <map>

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "stb_truetype.h"

namespace ab {
namespace {
struct Glyph { std::uint8_t font; std::uint16_t id; std::int32_t x; std::int16_t y; };
struct Shaped { int first, count, width; };
struct Ascii { std::uint16_t id; std::int16_t width; };
#include "text_data.inc"

struct Color { float r, g, b; };
constexpr int kTabs = 5;
constexpr Color kPanel{.075f, .05f, .085f}, kPanelLow{.13f, .045f, .07f}, kCard{.16f, .11f, .165f}, kText{.95f, .91f, .88f}, kSoft{.66f, .59f, .63f},
    kGold{1.f, .73f, .40f}, kDark{.10f, .05f, .07f}, kLine{.27f, .19f, .27f};
Color mix(Color a, Color b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }

struct Bitmap { int w = 0, h = 0, x = 0, y = 0; std::vector<std::uint8_t> a; };
const Bitmap &glyph(int font, int id, int size) {
    static stbtt_fontinfo info[kFontCount];
    static bool ready = false;
    static std::map<std::uint64_t, Bitmap> cache;
    if (!ready) {
        for (int i = 0; i < kFontCount; ++i) stbtt_InitFont(&info[i], kFonts[i], stbtt_GetFontOffsetForIndex(kFonts[i], 0));
        ready = true;
    }
    Bitmap &b = cache[static_cast<std::uint64_t>(font) << 40 | static_cast<std::uint64_t>(id) << 16 | static_cast<unsigned>(size)];
    if (b.w || b.h < 0) return b;
    const float scale = stbtt_ScaleForMappingEmToPixels(&info[font], static_cast<float>(size));
    int x0, y0, x1, y1;
    stbtt_GetGlyphBitmapBox(&info[font], id, scale, scale, &x0, &y0, &x1, &y1);
    b.w = x1 - x0, b.h = y1 - y0, b.x = x0, b.y = y0;
    if (b.w <= 0 || b.h <= 0) { b.w = 0, b.h = -1; return b; }
    b.a.resize(static_cast<std::size_t>(b.w) * b.h);
    stbtt_MakeGlyphBitmap(&info[font], b.a.data(), b.w, b.h, b.w, scale, scale, id);
    return b;
}

// An opaque picture while it is drawn; the panel's shape and the fade go into the alpha at the end.
struct Canvas {
    int w, h;
    std::vector<std::uint32_t> &px;
    int clip0 = 0, clip1 = 1 << 30;
    void blend(int x, int y, Color c, float a) {
        std::uint32_t &p = px[static_cast<std::size_t>(y) * w + x];
        const int k = static_cast<int>(a * 256);
        const int r = p & 255, g = p >> 8 & 255, b = p >> 16 & 255;
        p = static_cast<std::uint32_t>(r + ((static_cast<int>(c.r * 255) - r) * k >> 8)) | static_cast<std::uint32_t>(g + ((static_cast<int>(c.g * 255) - g) * k >> 8)) << 8 |
            static_cast<std::uint32_t>(b + ((static_cast<int>(c.b * 255) - b) * k >> 8)) << 16 | 0xFF000000u;
    }
    void box(float x, float y, float bw, float bh, float r, Color c, float a = 1) {
        if (a <= 0 || bw <= 0 || bh <= 0) return;
        r = std::min({r, bw / 2, bh / 2});
        const int y0 = std::max({0, clip0, static_cast<int>(y)}), y1 = std::min({h, clip1, static_cast<int>(std::ceil(y + bh))});
        const int x0 = std::max(0, static_cast<int>(x)), x1 = std::min(w, static_cast<int>(std::ceil(x + bw)));
        for (int j = y0; j < y1; ++j) {
            const float dy = std::max({y + r - (j + .5f), (j + .5f) - (y + bh - r), 0.f});
            for (int i = x0; i < x1; ++i) {
                const float dx = std::max({x + r - (i + .5f), (i + .5f) - (x + bw - r), 0.f});
                float cover = 1;
                if (dx > 0 && dy > 0) cover = std::clamp(r + .5f - std::sqrt(dx * dx + dy * dy), 0.f, 1.f);
                else cover = std::clamp(r + .5f - std::max(dx, dy), 0.f, 1.f);
                if (cover > 0) blend(i, j, c, a * cover);
            }
        }
    }
    void put(int font, int id, int size, float x, float base, Color c, float a) {
        const Bitmap &b = glyph(font, id, size);
        const int gx = static_cast<int>(std::lround(x)) + b.x, gy = static_cast<int>(std::lround(base)) + b.y;
        for (int j = std::max({0, clip0 - gy, -gy}); j < b.h && gy + j < std::min(h, clip1); ++j)
            for (int i = std::max(0, -gx); i < b.w && gx + i < w; ++i)
                if (const std::uint8_t v = b.a[static_cast<std::size_t>(j) * b.w + i]) blend(gx + i, gy + j, c, a * v / 255.f);
    }
};

// A text: pieces of the language's own words and plain ASCII ("4x", "L3 + R3")
struct Words {
    struct Piece { const Shaped *shaped; std::string ascii; };
    std::vector<Piece> pieces;
    Words &add(int lang, int key) { pieces.push_back({&kTexts[lang][key], {}}); return *this; }
    Words &add(const std::string &s) { pieces.push_back({nullptr, s}); return *this; }
    float width(int size) const {
        float w = 0;
        for (const Piece &p : pieces) {
            if (p.shaped) w += p.shaped->width;
            for (const char c : p.ascii) w += kAscii[std::clamp(c - 32, 0, 94)].width;
        }
        return w * size / 1000;
    }
};
// align: 0 from x to the right, 1 around x, 2 ends at x. Returns where it ended. Too long a text gets smaller.
float words(Canvas &c, const Words &t, int size, float x, float base, int align, Color color, float a = 1, float room = 1e9f, bool rtl = false) {
    float w = t.width(size);
    if (w > room) size = std::max(8, static_cast<int>(size * room / w)), w = t.width(size);
    x -= align == 1 ? w / 2 : align == 2 ? w : 0;
    const float k = size / 1000.f;
    const auto piece = [&](const Words::Piece &p) {
        if (p.shaped) {
            for (int i = 0; i < p.shaped->count; ++i) {
                const Glyph &g = kGlyphs[p.shaped->first + i];
                c.put(g.font, g.id, size, x + g.x * k, base - g.y * k, color, a);
            }
            x += p.shaped->width * k;
        }
        for (const char ch : p.ascii) {
            const Ascii &g = kAscii[std::clamp(ch - 32, 0, 94)];
            c.put(0, g.id, size, x, base, color, a);
            x += g.width * k;
        }
    };
    if (rtl) for (auto p = t.pieces.rbegin(); p != t.pieces.rend(); ++p) piece(*p);
    else for (const auto &p : t.pieces) piece(p);
    return x;
}

const char *button_name(int b) {
    static const char *const names[] = {"", "", "", "", "Touchpad", "PS", "Options", "L3", "R3", "L1", "R1", "", "", "", "", "L2", "R2"};
    return names[b];
}
void add_button(Words &w, int lang, int b) {
    static const int keys[kButtons] = {T_cross, T_circle, T_square, T_triangle, -1, -1, -1, -1, -1, -1, -1, T_up, T_down, T_left, T_right, -1, -1};
    if (keys[b] >= 0) w.add(lang, keys[b]);
    else w.add(button_name(b));
}
Words combo_words(int lang, std::uint32_t combo) {
    Words w;
    bool first = true;
    for (const int b : {L1, R1, L2, R2, L3, R3, Touchpad, Options, Up, Down, Left, Right, Cross, Circle, Square, Triangle})
        if (combo & bit(b)) {
            if (!first) w.add(" + ");
            first = false;
            add_button(w, lang, b);
        }
    return w;
}
int to_int(const std::string &v, int low, int high, int otherwise) {
    char *end = nullptr;
    const long n = std::strtol(v.c_str(), &end, 10);
    return end == v.c_str() ? otherwise : static_cast<int>(std::clamp<long>(n, low, high));
}
const char *const kMapNames[kButtons] = {"cross", "circle", "square", "triangle", "select", nullptr, "start", "l3", "r3", "l1", "r1", "up", "down", "left", "right", "l2", "r2"};
struct Number { const char *name; int Settings::*value; int low, high; };
const Number kNumbers[] = {
    {"PS2_SCALE", &Settings::scale, 1, 8}, {"AB_VSYNC", &Settings::vsync, 0, 2}, {"AB_FXAA", &Settings::fxaa, 0, 1}, {"AB_ANISOTROPY", &Settings::aniso, 0, 16},
    {"AB_UPSCALER", &Settings::upscaler, 0, 2}, {"AB_VIDEO_CLEAN", &Settings::film_clean, 0, 1}, {"AB_VIDEO_WIDE", &Settings::film_wide, 0, 1},
    {"AB_FRAMEGEN", &Settings::framegen, 0, 120}, {"AB_OUTPUT_120", &Settings::output120, 0, 1}, {"AB_SMOOTH_2D", &Settings::smooth, 0, 1}, {"AB_ASPECT", &Settings::aspect, 0, 4}, {"AB_ASPECT_FILL", &Settings::fill, 0, 1}, {"AB_SHARPEN", &Settings::sharpen, 0, 100}, {"AB_BRIGHTNESS", &Settings::brightness, 1, 100}, {"AB_CONTRAST", &Settings::contrast, 1, 100},
    {"AB_SATURATION", &Settings::saturation, 1, 100}, {"AB_VOLUME", &Settings::volume, 0, 100}, {"AB_VIBRATION", &Settings::vibration, 0, 1},
    {"AB_CAMERA_SPEED", &Settings::cam_speed, 25, 200}, {"AB_CAMERA_INVERT_UP_DOWN", &Settings::invert_y, 0, 1}, {"AB_CAMERA_INVERT_LEFT_RIGHT", &Settings::invert_x, 0, 1},
    {"AB_CAMERA_DEAD_ZONE", &Settings::dead_zone, 0, 40}, {"AB_SHOW_SETTINGS_AT_START", &Settings::show, 0, 1}};

struct Preset { int scale, upscaler, sharpen, aniso, fxaa, film_clean; };  // builder/ui.part has the same
constexpr Preset kPresets[] = {{3, 2, 50, 4, 0, 1}, {4, 2, 40, 8, 0, 1}, {6, 2, 30, 16, 0, 1}, {8, 2, 30, 16, 1, 1}};
}  // namespace

void Settings::use_preset() {
    if (preset < 0 || preset > 3) return;
    const Preset &p = kPresets[preset];
    scale = p.scale, upscaler = p.upscaler, sharpen = p.sharpen, aniso = p.aniso, fxaa = p.fxaa, film_clean = p.film_clean;
}

void Settings::find_preset() {
    preset = 4;
    for (int i = 0; i < 4; ++i) {
        const Preset &p = kPresets[i];
        if (scale == p.scale && upscaler == p.upscaler && sharpen == p.sharpen && aniso == p.aniso && fxaa == p.fxaa && film_clean == p.film_clean) preset = i;
    }
}

int language_index(const std::string &code) {
    for (int i = 0; i < kLangCount; ++i) if (code == kLangCodes[i]) return i;
    return 0;
}

int console_language(int number) {
    static const char *const codes[] = {"ja", "en", "fr", "es", "de", "it", "nl", "pt", "ru", "ko", "zh", "zh", "fi", "sv", "da", "no", "pl", "pt", "en", "tr",
                                        "es", "ar", "fr", "cs", "hu", "el", "ro", "th", "vi", "id"};
    return number >= 0 && number < static_cast<int>(std::size(codes)) ? language_index(codes[number]) : 0;
}

void Settings::set(const std::string &name, const std::string &value) {
    for (const Number &n : kNumbers) if (name == n.name) this->*n.value = to_int(value, n.low, n.high, this->*n.value);
    framegen = framegen >= 120 ? 120 : framegen >= 60 ? 60 : 0;
    find_preset();
    if (name == "AB_MENU_LANGUAGE" && value != "auto") language = language_index(value), language_auto = false;
    if (name == "AB_MENU_BUTTONS") {
        std::uint32_t found = 0;
        for (std::size_t at = 0; at < value.size();) {
            const std::size_t end = std::min(value.find('+', at), value.size());
            for (int b = 0; b < kButtons; ++b) if (kMapNames[b] && value.substr(at, end - at) == kMapNames[b]) found |= bit(b);
            at = end + 1;
        }
        if (found & (found - 1)) combo = found;
    }
    if (name.rfind("AB_PAD_", 0) == 0)
        for (int b = 0; b < kButtons; ++b)
            if (kMapNames[b] && name.substr(7) == kMapNames[b])
                for (int to = 0; to < kButtons; ++to) if (kMapNames[to] && value == kMapNames[to]) map[b] = to;
}

std::string Settings::text() const {
    std::string t = "# Altered Beast on PS5. The settings screen writes this file; it can be edited by hand too.\n";
    for (const Number &n : kNumbers) t += std::string(n.name) + "=" + std::to_string(this->*n.value) + "\n";
    t += std::string("AB_MENU_LANGUAGE=") + (language_auto ? "auto" : kLangCodes[language]) + "\nAB_MENU_BUTTONS=";
    bool first = true;
    for (int b = 0; b < kButtons; ++b)
        if (combo & bit(b)) t += std::string(first ? "" : "+") + kMapNames[b], first = false;
    t += "\n# a button of the PS2's controller = the PS5 button that presses it\n";
    for (int b = 0; b < kButtons; ++b) if (kMapNames[b]) t += std::string("AB_PAD_") + kMapNames[b] + "=" + kMapNames[map[b]] + "\n";
    return t;
}

void camera(const Settings &s, std::uint8_t &x, std::uint8_t &y) {
    float fx = (x - 128) / 127.f, fy = (y - 128) / 127.f;
    const float push = std::sqrt(fx * fx + fy * fy), dead = s.dead_zone / 100.f;
    if (push <= dead) { x = y = 0x80; return; }
    const float k = (push - dead) / (1 - dead) / push * s.cam_speed / 100.f;
    fx *= s.invert_x ? -k : k, fy *= s.invert_y ? -k : k;
    x = static_cast<std::uint8_t>(std::clamp(std::lround(128 + fx * 127), 0l, 255l));
    y = static_cast<std::uint8_t>(std::clamp(std::lround(128 + fy * 127), 0l, 255l));
}

enum class Kind { number, toggle, choice, bind, combo, language, reset };
struct Menu::Row { Kind kind; int label; int Settings::*value = nullptr; int low = 0, high = 0, step = 1; int button = 0; };

std::vector<Menu::Row> Menu::rows() const {
    using S = Settings;
    switch (tab_) {
    case 0: return {{Kind::toggle, T_show_at_start, &S::show, 0, 1}, {Kind::choice, T_preset, &S::preset, 0, 3}, {Kind::choice, T_resolution, &S::scale, 1, 8}, {Kind::choice, T_upscaler, &S::upscaler, 0, 2},
                    {Kind::number, T_sharpen, &S::sharpen, 0, 100, 5}, {Kind::choice, T_aniso, &S::aniso, 0, 16}, {Kind::toggle, T_fxaa, &S::fxaa, 0, 1},
                    {Kind::toggle, T_film_clean, &S::film_clean, 0, 1}, {Kind::choice, T_framegen, &S::framegen, 0, 120},
                    {Kind::toggle, T_output120, &S::output120, 0, 1}, {Kind::choice, T_vsync, &S::vsync, 0, 2}};
    case 1: return {{Kind::choice, T_aspect, &S::aspect, 0, 4}, {Kind::toggle, T_aspect_fill, &S::fill, 0, 1}, {Kind::toggle, T_film_wide, &S::film_wide, 0, 1}, {Kind::toggle, T_smooth_2d, &S::smooth, 0, 1},
                    {Kind::number, T_brightness, &S::brightness, 5, 100, 5}, {Kind::number, T_contrast, &S::contrast, 5, 100, 5}, {Kind::number, T_saturation, &S::saturation, 5, 100, 5}};
    case 2: {
        std::vector<Row> r;
        for (const int b : {Cross, Circle, Square, Triangle, L1, R1, L2, R2, L3, R3, Options, Touchpad, Up, Down, Left, Right}) r.push_back({Kind::bind, -1, nullptr, 0, 0, 1, b});
        return r;
    }
    case 3: return {{Kind::number, T_cam_speed, &S::cam_speed, 25, 200, 5}, {Kind::toggle, T_invert_v, &S::invert_y, 0, 1}, {Kind::toggle, T_invert_h, &S::invert_x, 0, 1},
                    {Kind::number, T_dead_zone, &S::dead_zone, 0, 40, 2}, {Kind::toggle, T_vibration, &S::vibration, 0, 1}};
    default: return {{Kind::combo, T_menu_combo}, {Kind::language, T_language, &S::language, 0, kLangCount - 1},
                     {Kind::number, T_volume, &S::volume, 0, 100, 5}, {Kind::reset, T_defaults}};
    }
}

void Menu::show(bool at_start, std::uint32_t now) {
    open_ = true, at_start_ = at_start, closing_ = false, dirty_ = wait_release_ = true;
    capture_ = -1, fade_ = 0, scroll_ = 0, last_draw_ = now;
    tab_ = 0, row_ = 1, mark_ = 1, tab_mark_ = 0;  // on the quality; "show this at the start" is above it, where it is seen at once
    knobs_.clear();
}

void Menu::go_tab(int step, std::uint32_t) {
    tab_ = (tab_ + step + kTabs) % kTabs, row_ = 0, slide_ = static_cast<float>(step), mark_ = 0, scroll_ = 0;
    knobs_.clear();
}

void Menu::change(int row, int step) {
    const Row r = rows()[static_cast<std::size_t>(row)];
    if (!r.value) return;
    int &v = s_.*r.value;
    if (r.kind == Kind::language) s_.language_auto = false;
    if (r.value == &Settings::preset) {
        v = v > 3 ? (step > 0 ? 0 : 3) : (v + step + 4) % 4;
        s_.use_preset();
        return;
    }
    if (r.kind == Kind::toggle) v = !v;
    else if (r.value == &Settings::framegen) v = (v + step * 60 + 180) % 180;
    else if (r.value == &Settings::aniso) {
        static const int steps[] = {0, 2, 4, 8, 16};
        int i = 0;
        while (i < 4 && steps[i] < v) ++i;
        v = steps[(i + step + 5) % 5];
    } else if (r.kind == Kind::number) v = std::clamp(v + step * r.step, r.low, r.high);
    else if (r.value == &Settings::aspect) {  // from narrow to wide: 4:3, 16:10, 16:9, 21:9, 32:9
        static const int order[] = {0, 2, 1, 3, 4};
        int i = 0;
        while (order[i] != v) ++i;
        v = order[(i + step + 5) % 5];
    } else v = (v - r.low + step + (r.high - r.low + 1)) % (r.high - r.low + 1) + r.low;
    s_.find_preset();
}

bool Menu::input(std::uint32_t held, std::uint32_t now) {
    if (!open_ || closing_) return false;
    const std::uint32_t down = held & ~before_;
    before_ = held;
    if (wait_release_) {  // the buttons that opened it do nothing in it
        if (!held) wait_release_ = false;
        return false;
    }
    const std::vector<Row> list = rows();
    const int last = static_cast<int>(list.size());  // the row after the last is the big button
    if (capture_ >= 0) {
        dirty_ = true;
        const bool combo = list[static_cast<std::size_t>(capture_)].kind == Kind::combo;
        if (static_cast<std::int32_t>(now - capture_until_) >= 0) { capture_ = -1, wait_release_ = true; return false; }
        captured_ |= held & ~bit(Guide);
        if (!captured_ || (combo && held)) return false;
        const std::uint32_t got = captured_;
        const int target = capture_;
        capture_ = -1, wait_release_ = true;
        if (combo) {
            const int n = __builtin_popcount(got);
            if (n < 2 || n > 3) return false;
            s_.combo = got;
            return true;
        }
        const int to = __builtin_ctz(got), action = list[static_cast<std::size_t>(target)].button, old = s_.map[action];
        for (int b = 0; b < kButtons; ++b) if (s_.map[b] == to) s_.map[b] = old;  // the two change places: no action is left without a button
        s_.map[action] = to;
        return true;
    }
    const std::uint32_t moves = bit(Up) | bit(Down) | bit(Left) | bit(Right);
    std::uint32_t act = down;
    if (down & moves) repeat_at_ = now + 380;
    else if ((held & moves) && static_cast<std::int32_t>(now - repeat_at_) >= 0) act |= held & moves, repeat_at_ = now + 90;
    if (!act) return false;
    dirty_ = true;
    if (act & (bit(L1) | bit(R1))) { go_tab(act & bit(R1) ? 1 : -1, now); return false; }
    if (act & (bit(Circle) | bit(Options))) { closing_ = true; return false; }
    const bool two = tab_ == 2;  // the controls have two columns
    const int columns = two ? 2 : 1;
    if (act & bit(Down)) row_ = row_ == last ? 0 : std::min(row_ + columns, last);
    if (act & bit(Up)) row_ = row_ == last ? last - columns : row_ < columns ? last : row_ - columns;
    if (row_ == last) {
        if (act & bit(Cross)) closing_ = true;
        return false;
    }
    const Row &r = list[static_cast<std::size_t>(row_)];
    const bool rtl = kLangRtl[s_.language];
    int step = act & bit(Right) ? 1 : act & bit(Left) ? -1 : 0;
    if (rtl) step = -step;
    if (two) {
        if (step) row_ = std::clamp((row_ & ~1) | (step > 0 ? 1 : 0), 0, last - 1);
        step = 0;
    }
    if (act & bit(Cross)) {
        if (r.kind == Kind::bind || r.kind == Kind::combo) {
            capture_ = row_, captured_ = 0, capture_until_ = now + 8000;
            wait_release_ = true;
            return false;
        }
        if (r.kind == Kind::reset) {
            const int language = s_.language;
            const bool automatic = s_.language_auto;
            s_ = Settings();
            s_.language = language, s_.language_auto = automatic;
            return true;
        }
        step = 1;
    }
    if (!step) return false;
    change(row_, step);
    return true;
}

bool Menu::draw(int ww, int wh, std::uint32_t now, Picture &out) {
    if (!open_) return false;
    const float dt = std::min(.05f, (now - last_draw_) / 1000.f);
    if (!dirty_ && now - last_draw_ < 14) return false;
    last_draw_ = now;
    bool moving = false;
    const auto ease = [&](float &v, float to, float speed) {
        const float d = to - v;
        if (std::fabs(d) < .003f) { v = to; return; }
        v += d * (1 - std::exp(-speed * dt));
        moving = true;
    };
    if (closing_) fade_ -= dt * 7, moving = true;
    else if (fade_ < 1) fade_ = std::min(1.f, fade_ + dt * 5), moving = true;
    const std::vector<Row> list = rows();
    const int last = static_cast<int>(list.size()), L = s_.language;
    const bool rtl = kLangRtl[L], two = tab_ == 2;
    ease(mark_, static_cast<float>(row_), 18), ease(slide_, 0, 14), ease(tab_mark_, static_cast<float>(tab_), 16);
    knobs_.resize(list.size(), -1);
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (!list[i].value) continue;
        const float to = static_cast<float>(s_.*list[i].value - list[i].low) / std::max(1, list[i].high - list[i].low);
        if (knobs_[i] < 0) knobs_[i] = to;
        ease(knobs_[i], to, 18);
    }
    const bool pulse = row_ == last || capture_ >= 0;
    if (!moving && !dirty_ && !pulse) return false;
    dirty_ = moving;

    const float u = wh / 2160.f;  // drawn for 4K
    const int w = out.width = std::min(ww, static_cast<int>(2080 * u)), h = out.height = std::min(wh, static_cast<int>(1560 * u));
    out.rgba.resize(static_cast<std::size_t>(w) * h);
    for (int y = 0; y < h; ++y) {
        const Color c = mix(kPanel, kPanelLow, static_cast<float>(y) / h);
        std::fill_n(out.rgba.begin() + static_cast<std::ptrdiff_t>(y) * w, w, static_cast<std::uint32_t>(c.r * 255) | static_cast<std::uint32_t>(c.g * 255) << 8 | static_cast<std::uint32_t>(c.b * 255) << 16 | 0xFF000000u);
    }
    Canvas c{w, h, out.rgba};
    const auto px = [&](float v) { return v * u; };
    const auto fs = [&](float v) { return std::max(8, static_cast<int>(v * u)); };
    const float m = px(90), in = w - 2 * m;
    const auto side = [&](float x) { return rtl ? w - x : x; };  // Arabic and Urdu read from the right: everything is mirrored
    const float beat = .5f + .5f * std::sin(now * .006f);

    words(c, Words().add("ALTERED BEAST"), fs(74), side(m), px(118), rtl ? 2 : 0, kGold);
    c.box(side(m) - (rtl ? px(180) : 0), px(146), px(180), px(7), px(3), kGold, .8f);
    // the tabs
    static const int tabs[] = {T_graphics, T_picture, T_controls, T_camera, T_general};
    const float tw = in / kTabs, ty = px(190), th = px(84);
    c.box(m, ty, in, th, th / 2, kCard);
    c.box(rtl ? w - m - tw * (tab_mark_ + 1) : m + tw * tab_mark_, ty, tw, th, th / 2, kGold);
    for (int i = 0; i < kTabs; ++i) {
        const float on = std::clamp(1 - std::fabs(tab_mark_ - i), 0.f, 1.f);
        words(c, Words().add(L, tabs[i]), fs(42), side(m + tw * (i + .5f)), ty + px(57), 1, mix(kSoft, kDark, on), 1, tw - px(40));
    }
    words(c, Words().add("L1"), fs(34), m - px(16), ty + px(54), 2, kSoft);
    words(c, Words().add("R1"), fs(34), w - m + px(16), ty + px(54), 0, kSoft);

    // the rows
    const float top = px(312), rh = two ? px(104) : std::min(px(112), px(970) / std::max(1, last)), shift = slide_ * px(120) * (rtl ? -1 : 1), show = 1 - std::fabs(slide_);
    const auto place = [&](float at, float &x, float &y, float &bw) {
        if (two) {
            const int i = static_cast<int>(at + .5f);
            bw = (in - px(24)) / 2;
            x = m + (i & 1 ? bw + px(24) : 0), y = top + (i / 2) * rh;
            if (rtl) x = w - x - bw;
        } else x = m, y = top + at * rh, bw = in;
    };
    if (row_ < last) {
        float x, y, bw;
        place(two ? static_cast<float>(row_) : std::min(mark_, static_cast<float>(last - 1)), x, y, bw);
        c.box(x + shift - px(4), y - px(4), bw + px(8), rh - px(4), px(26), kGold, show * (capture_ >= 0 ? .5f + .5f * beat : 1));
    }
    for (int i = 0; i < last; ++i) {
        const Row &r = list[static_cast<std::size_t>(i)];
        float x, y, bw;
        place(static_cast<float>(i), x, y, bw);
        x += shift;
        const bool on = i == row_;
        c.box(x, y, bw, rh - px(12), px(22), on ? mix(kCard, kGold, .14f) : kCard, on ? 1 : show);
        const float base = y + rh / 2 + px(9), pad = px(36);
        const auto at = [&](float v) { return rtl ? x + bw - v : x + v; };  // from the reading side
        const Color tc = on ? kText : mix(kSoft, kText, .55f);
        Words label;
        if (r.kind == Kind::bind) {
            if (r.button == Touchpad) label.add("Select");
            else if (r.button == Options) label.add("Start");
            else add_button(label, L, r.button);
        } else label.add(L, r.label);
        const float vx = at(bw - pad);  // values end here
        const int end = rtl ? 0 : 2, begin = rtl ? 2 : 0;
        const bool waits = capture_ == i;
        words(c, label, fs(44), at(pad), base, begin, tc, show, two ? bw * .42f : bw * .56f);
        if (r.kind == Kind::toggle) {
            const float sw = px(116), sh = px(60), sx = rtl ? vx : vx - sw, sy = y + (rh - px(12) - sh) / 2, k = knobs_[static_cast<std::size_t>(i)];
            c.box(sx, sy, sw, sh, sh / 2, mix(on ? Color{.42f, .32f, .38f} : kLine, kGold, k), show);
            const float kx = rtl ? sx + (sw - sh) * (1 - k) : sx + (sw - sh) * k;
            c.box(kx + px(6), sy + px(6), sh - px(12), sh - px(12), sh / 2, mix(kSoft, kDark, k), show);
            words(c, Words().add(L, s_.*r.value ? T_on : T_off), fs(38), rtl ? sx + sw + px(28) : sx - px(28), base, end, on ? kGold : kSoft, show, px(220));
        } else if (r.kind == Kind::number) {
            const float sw = px(520), sx = rtl ? vx + px(170) : vx - px(170) - sw, sy = y + (rh - px(12)) / 2, k = knobs_[static_cast<std::size_t>(i)];
            c.box(sx, sy - px(7), sw, px(14), px(7), kLine, show);
            c.box(rtl ? sx + sw * (1 - k) : sx, sy - px(7), sw * k, px(14), px(7), kGold, show);
            const float kx = rtl ? sx + sw * (1 - k) : sx + sw * k, kr = px(on ? 22 : 17);
            c.box(kx - kr, sy - kr, kr * 2, kr * 2, kr, on ? kText : kSoft, show);
            words(c, Words().add(std::to_string(s_.*r.value) + (r.label == T_cam_speed || r.label == T_dead_zone || r.label == T_volume ? "%" : "")), fs(42), vx, base, end, on ? kGold : kSoft, show);
        } else {
            Words v;
            if (waits) v.add(L, r.kind == Kind::combo ? T_press_combo : T_press_button);
            else if (r.kind == Kind::bind) add_button(v, L, s_.map[r.button]);
            else if (r.kind == Kind::combo) v = combo_words(L, s_.combo);
            else if (r.kind == Kind::language) v.add(L, T_name);
            else if (r.label == T_resolution) v.add(std::to_string(s_.scale) + "x" + (s_.scale == 3 ? "  ~1080p" : s_.scale == 6 ? "  ~4K" : ""));
            else if (r.label == T_preset) {
                static const int names[] = {T_p_performance, T_p_balanced, T_p_quality, T_p_ultra, T_p_custom};
                v.add(L, names[s_.preset]);
            } else if (r.label == T_upscaler) { if (s_.upscaler) v.add(s_.upscaler == 1 ? "CAS" : "FSR 1"); else v.add(L, T_off); }
            else if (r.label == T_framegen) { if (s_.framegen) v.add(std::to_string(s_.framegen) + " fps"); else v.add(L, T_off); }
            else if (r.label == T_aspect) {
                static const char *const names[] = {"4:3", "16:9", "16:10", "21:9", "32:9"};
                v.add(names[s_.aspect]);
            } else if (r.label == T_vsync) v.add(L, s_.vsync == 0 ? T_vsync_on : s_.vsync == 1 ? T_vsync_low : T_vsync_off);
            else if (r.label == T_aniso) { if (s_.aniso) v.add(std::to_string(s_.aniso) + "x"); else v.add(L, T_off); }
            const bool arrows = r.kind == Kind::choice || r.kind == Kind::language;
            const float aw = arrows ? px(54) : 0;
            const float room = two ? bw * .46f : bw * .40f, vw = std::min(room, v.width(fs(42)));
            const Color vc = waits ? mix(kGold, kText, beat) : on ? kGold : kSoft;
            words(c, v, fs(42), rtl ? vx + aw : vx - aw, base, end, vc, show, room, rtl);
            if (arrows && on) {
                words(c, Words().add(">"), fs(42), vx, base, end, kGold, show * (.5f + .5f * beat));
                if (rtl) words(c, Words().add("<"), fs(42), vx + aw * 1.4f + vw, base, 0, kGold, show * (.5f + .5f * beat));
                else words(c, Words().add("<"), fs(42), vx - aw * 1.4f - vw, base, 2, kGold, show * (.5f + .5f * beat));
            }
        }
    }
    // the big button, the note and the hints
    const float by = h - px(262), bh = px(112), bw = px(900), bx = (w - bw) / 2;
    const bool big = row_ == last;
    if (big) c.box(bx - px(8) - px(8) * beat, by - px(8) - px(8) * beat, bw + px(16) + px(16) * beat, bh + px(16) + px(16) * beat, px(66), kGold, .28f);
    c.box(bx, by, bw, bh, bh / 2, big ? kGold : kCard);
    words(c, Words().add(L, at_start_ ? T_start : T_back_to_game), fs(50), w / 2.f, by + px(74), 1, big ? kDark : kText, 1, bw - px(80));
    if (tab_ == 1 && s_.fill) words(c, Words().add(L, T_fill_note), fs(38), w / 2.f, by - px(52), 1, kGold, 1, in, rtl);
    if (tab_ == 4) {
        Words info = combo_words(L, s_.combo);
        info.pieces.insert(info.pieces.begin(), {nullptr, "  "});
        info.pieces.insert(info.pieces.begin(), {&kTexts[L][T_combo_info], {}});
        words(c, info, fs(40), w / 2.f, by - px(52), 1, kGold, 1, in, rtl);
    }
    float x = side(m);
    const auto hint = [&](const std::string &button, int key) {
        Words b;
        if (button == "X") b.add(L, T_cross);
        else if (button == "O") b.add(L, T_circle);
        else if (button == "<>") b.add("< >");
        else b.add(button);
        const float cw = b.width(fs(32)) + px(36);
        c.box(rtl ? x - cw : x, h - px(98), cw, px(54), px(14), kLine);
        words(c, b, fs(32), rtl ? x - cw / 2 : x + cw / 2, h - px(60), 1, kText);
        const float room = px(300), lw = std::min(room, Words().add(L, key).width(fs(34)));
        words(c, Words().add(L, key), fs(34), rtl ? x - cw - px(16) : x + cw + px(16), h - px(59), rtl ? 2 : 0, kSoft, 1, room);
        x += (rtl ? -1 : 1) * (cw + lw + px(70));
    };
    hint("L1 / R1", T_tab_hint);
    hint("X", T_choose_hint);
    if (!two) hint("<>", T_change_hint);
    hint("O", T_close_hint);

    // the shape: round corners, the fade
    const float e = std::clamp(fade_, 0.f, 1.f), smooth = e * e * (3 - 2 * e), radius = px(56);
    for (int y = 0; y < h; ++y) {
        const float dy = std::max({radius - (y + .5f), (y + .5f) - (h - radius), 0.f});
        for (int i = 0; i < w; ++i) {
            float a = .965f * smooth;
            if (dy > 0 && (i < radius || i > w - radius)) {
                const float dx = std::max({radius - (i + .5f), (i + .5f) - (w - radius), 0.f});
                a *= std::clamp(radius + .5f - std::sqrt(dx * dx + dy * dy), 0.f, 1.f);
            }
            std::uint32_t &p = out.rgba[static_cast<std::size_t>(y) * w + i];
            p = (p & 0xFFFFFFu) | static_cast<std::uint32_t>(a * 255) << 24;
        }
    }
    out.x = (ww - w) / 2, out.y = static_cast<int>((wh - h) / 2 + (1 - smooth) * px(90));
    return true;
}

}  // namespace ab
