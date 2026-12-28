// Draws the settings screen into .ppm files and tries its buttons: c++ -std=c++20 -O2 menu_test.cpp ../menu_ps5.cpp && ./a.out <folder>
#include "../menu_ps5.hpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>
using namespace ab;
static std::uint32_t t = 1000;
static Picture p;
static void need(bool ok, const char *what) { if (!ok) std::printf("FAILED: %s\n", what), std::exit(1); }
static void run(Menu &m, std::uint32_t ms) { for (const std::uint32_t end = t + ms; t < end; t += 16) m.input(0, t), m.draw(3840, 2160, t, p); }
static void press(Menu &m, std::uint32_t b) { m.input(b, t += 16); m.draw(3840, 2160, t, p); run(m, 60); }
static void save(const char *dir, const char *name) {
    std::FILE *f = std::fopen((std::string(dir) + "/" + name + ".ppm").c_str(), "wb");
    std::fprintf(f, "P6 %d %d 255\n", p.width, p.height);
    for (const std::uint32_t c : p.rgba) for (int s : {0, 8, 16}) std::fputc(static_cast<int>((c >> s & 255) * (c >> 24) / 255), f);
    std::fclose(f);
}
int main(int, char **v) {
    need(console_language(20) == language_index("es") && console_language(1) == 0 && console_language(16) == 0 && console_language(99) == 0, "the console's language");
    Settings s;
    Menu m(s);
    m.show(true, t);
    run(m, 600), save(v[1], "en0");
    need(s.preset == 1, "balanced at first"); press(m, bit(Up)); press(m, bit(Cross)); need(s.show == 0, "show at start"); press(m, bit(Cross)); need(s.show == 1, "and back"); press(m, bit(Down)); need(s.scale == 4 && s.preset == 1 && s.aniso == 8, "balanced preset");
    press(m, bit(Down)); press(m, bit(Right)); need(s.scale == 5 && s.preset == 4, "resolution");
    press(m, bit(Up)); press(m, bit(Right)); need(s.preset == 0 && s.scale == 3, "from the own mix to the first");
    press(m, bit(R1)); press(m, bit(Right)); need(s.aspect == 3, "16:9 to 21:9"); press(m, bit(Down)); press(m, bit(Cross)); need(s.fill == 1, "fill"); run(m, 500), save(v[1], "en4");
    press(m, bit(R1)); run(m, 500);
    press(m, bit(Cross)); press(m, bit(Circle)); need(s.map[Cross] == Circle && s.map[Circle] == Cross, "two buttons change places");
    run(m, 300), save(v[1], "en1");
    press(m, bit(R1)); press(m, bit(Down)); press(m, bit(Cross)); need(s.invert_y == 1, "camera upside down"); run(m, 500), save(v[1], "en2");
    std::uint8_t x = 0x80, y = 0xFF; camera(s, x, y); need(x == 0x80 && y == 1, "camera values");
    press(m, bit(R1)); press(m, bit(Cross)); m.input(bit(L1), t += 16); m.input(bit(L1) | bit(Touchpad), t += 16); m.input(0, t += 16);
    need(s.combo == (bit(L1) | bit(Touchpad)), "combination"); run(m, 500), save(v[1], "en3");
    const std::string text = s.text(); Settings again;
    for (std::size_t at = 0; at < text.size();) { const auto e = text.find('\n', at); const std::string l = text.substr(at, e - at); at = e + 1; if (const auto q = l.find('='); q != std::string::npos && l[0] != '#') again.set(l.substr(0, q), l.substr(q + 1)); }
    need(again.text() == text, "settings.ini is read back as it was written");
    for (const char *code : {"es", "ar", "hi", "zh", "bn", "ja", "ru", "ur", "de"}) { s.language = language_index(code); m.show(false, t); run(m, 50); for (int i = 0; i < 4; ++i) { run(m, 500); save(v[1], (std::string(code) + std::to_string(i)).c_str()); press(m, bit(R1)); } run(m, 600); save(v[1], code); }
    const auto a = std::chrono::steady_clock::now(); for (int i = 0; i < 50; ++i) press(m, i & 1 ? bit(Down) : bit(Up));
    std::printf("ok, %.1f ms per picture\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count() / 250);
    press(m, bit(Circle)); run(m, 400); need(m.wants_close(), "closes");
}
