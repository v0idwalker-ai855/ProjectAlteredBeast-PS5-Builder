// ProjectAlteredBeast-PS5-Builder: makes the PS5 title folder PPSA91988 from the player's own Altered Beast disc image.
// GPL-3.0-or-later. Inspired by LoZazaMastro's TheSimpsonsGame-PS5-Builder. No game data is in this program.
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define NOMINMAX
#include <windows.h>
#include <d2d1.h>
#include <dwmapi.h>
#include <dwrite.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <windowsx.h>
#include <bcrypt.h>
#include <mmsystem.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <stdexcept>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "recipe.hpp"
#include "text_data.hpp"

namespace fs = std::filesystem;
using Bytes = std::vector<std::uint8_t>;

static int g_lang = 0;  // an index of kLangCodes
static const wchar_t *tr(int key) { return kTexts[g_lang][key]; }
#define STBI_NO_STDIO
#define STBI_NO_THREAD_LOCALS  // see -femulated-tls in scripts/build_kit.sh
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#include "stb_image.h"
#define STBI_WRITE_NO_STDIO
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#include "stb_image_write.h"
#define DR_MP3_NO_STDIO
#define DR_MP3_IMPLEMENTATION
#include "dr_mp3.h"

struct Fail : std::runtime_error {
    std::wstring text;
    explicit Fail(std::wstring t) : std::runtime_error("failed"), text(std::move(t)) {}
};
struct Cancelled {};

// the PS2 pad's buttons, and with the same names the PS5's: the menu's file uses them (ps5/menu_ps5.cpp)
static const char *const kPad[16] = {"cross", "circle", "square", "triangle", "l1", "r1", "l2", "r2", "l3", "r3", "up", "down", "left", "right", "select", "start"};
static const char *const kCombos[] = {"l3+r3", "l1+r1+l3", "l1+r1+r3", "l1+r1+select", "l2+r2+select", "select+start"};
struct Settings {
    int pad[16] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15}, combo = 0;
    fs::path iso, out, cover, music, objects;  // objects: for tests, a folder of compiled files that are taken as they are
    int preset = 1, upscaler = 2, aspect = 1;  // the presets are ui.part's kPresets; 0 none, 1 CAS, 2 FSR 1; 4:3, 16:9, 16:10, 21:9, 32:9
    bool fill = false, film_clean = true, film_wide = true, smooth = true, output120 = true;
    int framegen = 60;
    int scale = 4, language = 1, present = 0, aniso = 8, sharpen = 40, volume = 100, brightness = 50, contrast = 50, saturation = 50;
    int cam_speed = 100, dead_zone = 8;
    bool fxaa = false, invert_v = false, invert_h = false, show = true, vibration = true;
};

// ---------------------------------------------------------------- log and progress
static std::mutex g_lock;
static std::wstring g_pending;
static FILE *g_log = nullptr;
static std::atomic<int> g_percent{0}, g_stage{0};  // g_stage: 1 to 5, the step of build()
static std::atomic<bool> g_cancel{false};
static bool g_console = false;
static std::string utf8(const std::wstring &w) {
    std::string s(WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr), 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), (int)s.size(), nullptr, nullptr);
    return s;
}
static std::wstring wide(const std::string &s) {
    std::wstring w(MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0), 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), (int)w.size());
    return w;
}
static void say(const std::wstring &line) {
    std::lock_guard<std::mutex> hold(g_lock);
    g_pending += line + L"\r\n";
    if (g_log) std::fprintf(g_log, "%s\n", utf8(line).c_str()), std::fflush(g_log);
    if (g_console) std::printf("%s\n", utf8(line).c_str()), std::fflush(stdout);
}
static void check() { if (g_cancel) throw Cancelled{}; }

// ---------------------------------------------------------------- files
static Bytes read_file(const fs::path &p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) throw Fail(std::wstring(L"Cannot read ") + p.wstring());
    return Bytes(std::istreambuf_iterator<char>(f), {});
}
static void write_file(const fs::path &p, const void *data, std::size_t size) {
    std::ofstream f(p, std::ios::binary);
    f.write(static_cast<const char *>(data), (std::streamsize)size);
    if (!f) throw Fail(std::wstring(L"Cannot write ") + p.wstring());
}
static void write_text(const fs::path &p, const std::string &s) { write_file(p, s.data(), s.size()); }
static std::uint32_t le32(const std::uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (std::uint32_t)p[3] << 24; }

static std::string sha256(const Bytes &data) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    std::uint8_t out[32] = {};
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) || BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) ||
        BCryptHashData(hash, const_cast<PUCHAR>(data.data()), (ULONG)data.size(), 0) || BCryptFinishHash(hash, out, 32, 0)) throw Fail(L"SHA-256");
    BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(alg, 0);
    char text[65];
    for (int i = 0; i < 32; ++i) std::snprintf(text + i * 2, 3, "%02x", out[i]);
    return text;
}

// a file of the disc's top folder (ISO 9660)
static Bytes from_iso(const fs::path &iso, const std::string &wanted) {
    std::ifstream f(iso, std::ios::binary);
    std::uint8_t pvd[2048];
    if (!f.seekg(16 * 2048) || !f.read((char *)pvd, 2048) || std::memcmp(pvd + 1, "CD001", 5))
        throw Fail(tr(T_b_wrong_disc));
    Bytes table(std::min<std::uint32_t>(le32(pvd + 166), 1u << 20));
    f.seekg((std::streamoff)le32(pvd + 158) * 2048);
    f.read((char *)table.data(), (std::streamsize)table.size());
    for (std::size_t at = 0; at + 34 < table.size();) {
        const unsigned n = table[at];
        if (!n) { at = (at / 2048 + 1) * 2048; continue; }
        if (at + n > table.size()) break;
        std::string name((char *)&table[at + 33], std::min<unsigned>(table[at + 32], n - 33));
        name = name.substr(0, name.find(';'));
        if (name == wanted) {
            Bytes data(std::min<std::uint32_t>(le32(&table[at + 10]), 64u << 20));
            f.clear();
            f.seekg((std::streamoff)le32(&table[at + 2]) * 2048);
            f.read((char *)data.data(), (std::streamsize)data.size());
            if (!f) throw Fail(L"The disc image is incomplete.");
            return data;
        }
        at += n;
    }
    throw Fail(tr(T_b_wrong_disc));
}
static std::size_t file_offset(const Bytes &elf, std::uint32_t address) {
    const std::uint32_t at = le32(&elf[28]);
    for (unsigned i = 0; i < elf[44]; ++i) {
        const std::uint8_t *h = &elf[at + i * 32];
        if (le32(h) == 1 && address >= le32(h + 8) && address < le32(h + 8) + le32(h + 16)) return le32(h + 4) + address - le32(h + 8);
    }
    throw Fail(L"patch address");
}

// ---------------------------------------------------------------- programs
static fs::path kit() {
    wchar_t p[32768];
    GetModuleFileNameW(nullptr, p, 32768);
    return fs::path(p).parent_path() / L"toolchain";
}
static HANDLE g_job = nullptr;  // ends the compilers when the builder is closed or cancelled
// Runs a program in the folder `where`, returns its exit code; its output goes into `out`.
static DWORD run(const std::wstring &command, const fs::path &where, std::string &out) {
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE rd, wr;
    if (!CreatePipe(&rd, &wr, &sa, 1 << 16)) throw Fail(L"CreatePipe");
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
    // only these two handles are inherited: another compiler started at the same moment must not keep this pipe open
    STARTUPINFOEXW si{};
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    Bytes list(size);
    si.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(list.data());
    InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &size);
    HANDLE inherit[2] = {wr, nul};
    UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherit, sizeof inherit, nullptr, nullptr);
    si.StartupInfo.cb = sizeof si;
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = nul;
    si.StartupInfo.hStdOutput = si.StartupInfo.hStdError = wr;
    PROCESS_INFORMATION pi{};
    std::wstring cmd = command;
    const BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED | BELOW_NORMAL_PRIORITY_CLASS | EXTENDED_STARTUPINFO_PRESENT,
                                   nullptr, where.c_str(), &si.StartupInfo, &pi);
    CloseHandle(wr);
    CloseHandle(nul);
    DeleteProcThreadAttributeList(si.lpAttributeList);
    if (!ok) { CloseHandle(rd); throw Fail(std::wstring(L"Could not start: ") + command.substr(0, 200)); }
    if (g_job) AssignProcessToJobObject(g_job, pi.hProcess);
    ResumeThread(pi.hThread);
    char buffer[4096];
    for (DWORD n; ReadFile(rd, buffer, sizeof buffer, &n, nullptr) && n;) out.append(buffer, n);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(rd), CloseHandle(pi.hThread), CloseHandle(pi.hProcess);
    return code;
}
static std::wstring q(const fs::path &p) { return L"\"" + p.wstring() + L"\""; }
static void must(const std::wstring &what, const std::wstring &command, const fs::path &where) {
    check();
    std::string out;
    const DWORD code = run(command, where, out);
    check();
    if (code) {
        say(wide(out.size() > 6000 ? out.substr(out.size() - 6000) : out));
        throw Fail(what + L" failed (code " + std::to_wstring(code) + L").");
    }
}

// ---------------------------------------------------------------- the player's own cover: icon and backgrounds are made from it on this PC only
struct Part { int X, Y, Width, Height; };
struct Image {
    UINT w = 0, h = 0;
    std::vector<std::uint32_t> px;  // blue in the low byte, opaque
};
static Fail no_image() { return Fail(L"The cover image could not be read. Try a PNG or JPG."); }
static Image load_image(const fs::path &file) {  // with a decoder of its own (stb_image), the same on every Windows
    const Bytes data = read_file(file);
    int w = 0, h = 0, n = 0;
    if (data.size() > (64u << 20) || !stbi_info_from_memory(data.data(), (int)data.size(), &w, &h, &n) || w < 16 || h < 16 || w > 8192 || h > 8192) throw no_image();
    std::unique_ptr<stbi_uc, void (*)(void *)> rgb(stbi_load_from_memory(data.data(), (int)data.size(), &w, &h, &n, 3), stbi_image_free);
    if (!rgb) throw no_image();
    Image i{(UINT)w, (UINT)h, std::vector<std::uint32_t>((std::size_t)w * h)};
    for (std::size_t k = 0; k < i.px.size(); ++k) i.px[k] = 0xFF000000u | rgb.get()[k * 3] << 16 | rgb.get()[k * 3 + 1] << 8 | rgb.get()[k * 3 + 2];
    return i;
}
// a cubic filter in both directions, sharp or (soft) smooth without steps however large it gets
static Image scaled(const Image &from, Part part, UINT w, UINT h, bool soft = false) {
    const auto curve = [soft](float x) {
        x = std::fabs(x);
        if (x >= 2) return 0.f;
        const float b = soft ? 1.f : 0.f, c = soft ? 0.f : .5f;
        return (x < 1 ? (12 - 9 * b - 6 * c) * x * x * x + (-18 + 12 * b + 6 * c) * x * x + 6 - 2 * b
                      : (-b - 6 * c) * x * x * x + (6 * b + 30 * c) * x * x + (-12 * b - 48 * c) * x + 8 * b + 24 * c) / 6;
    };
    struct Tap { int first; std::vector<float> weight; };
    const auto taps = [&](int size, UINT to) {
        std::vector<Tap> all(to);
        const float ratio = (float)size / to, wide = std::max(1.f, ratio);
        for (UINT i = 0; i < to; ++i) {
            const float middle = (i + .5f) * ratio - .5f;
            Tap &t = all[i];
            t.first = (int)std::ceil(middle - 2 * wide);
            float sum = 0;
            for (int k = t.first; k <= middle + 2 * wide; ++k) t.weight.push_back(curve((k - middle) / wide)), sum += t.weight.back();
            for (float &v : t.weight) v /= sum;
        }
        return all;
    };
    const std::vector<Tap> across = taps(part.Width, w), down = taps(part.Height, h);
    std::vector<float> half((std::size_t)w * part.Height * 3);
    Image out{w, h, std::vector<std::uint32_t>((std::size_t)w * h)};
    const auto rows = [](UINT count, auto work) {  // on all cores
        std::atomic<UINT> next{0};
        std::vector<std::thread> threads;
        for (unsigned t = 0; t < std::max(1u, std::thread::hardware_concurrency()); ++t) threads.emplace_back([&] { for (UINT y; (y = next++) < count;) work(y); });
        for (std::thread &t : threads) t.join();
    };
    rows(part.Height, [&](UINT y) {
        const std::uint32_t *line = &from.px[(std::size_t)(part.Y + y) * from.w + part.X];
        float *to = &half[(std::size_t)y * w * 3];
        for (UINT x = 0; x < w; ++x, to += 3)
            for (std::size_t k = 0; k < across[x].weight.size(); ++k) {
                const std::uint32_t p = line[std::clamp(across[x].first + (int)k, 0, (int)part.Width - 1)];
                for (int c = 0; c < 3; ++c) to[c] += (p >> (8 * c) & 255) * across[x].weight[k];
            }
    });
    rows(h, [&](UINT y) {
        std::vector<float> sum((std::size_t)w * 3);
        for (std::size_t k = 0; k < down[y].weight.size(); ++k) {
            const float *line = &half[(std::size_t)std::clamp(down[y].first + (int)k, 0, (int)part.Height - 1) * w * 3], f = down[y].weight[k];
            for (std::size_t x = 0; x < sum.size(); ++x) sum[x] += line[x] * f;
        }
        for (UINT x = 0; x < w; ++x) {
            std::uint32_t v = 0xFF000000u;
            for (int c = 0; c < 3; ++c) v |= (std::uint32_t)std::clamp((int)(sum[x * 3 + c] + .5f), 0, 255) << (8 * c);
            out.px[(std::size_t)y * w + x] = v;
        }
    });
    return out;
}
// the largest part with that shape; of a tall picture it is a little above the middle, where the title and the faces are
static Part part_of(const Image &i, double shape) {
    Part r{0, 0, (int)i.w, (int)i.h};
    if ((double)i.w / i.h > shape) r.Width = std::max(1, (int)(i.h * shape)), r.X = (i.w - r.Width) / 2;
    else r.Height = std::max(1, (int)(i.w / shape)), r.Y = (int)((i.h - r.Height) * .4);
    return r;
}
static Image cover_icon(const Image &i, UINT size) { return scaled(i, part_of(i, 1), size, size); }
// 16:9: a wide picture fills it; a tall one stands at the right, over a dark, blurred copy of itself
static Image cover_wide(const Image &i, UINT w, UINT h) {
    const double shape = (double)i.w / i.h;
    if (shape > 1.45) return scaled(i, part_of(i, (double)w / h), w, h);
    const Image tiny = scaled(i, part_of(i, (double)w / h), 24, 14);
    Image out = scaled(tiny, {0, 0, 24, 14}, w, h, true);
    const UINT cw = std::min(w, (UINT)(h * shape));
    const Image c = scaled(i, {0, 0, (int)i.w, (int)i.h}, cw, h);
    const UINT x0 = w - cw, fade = cw / 4;
    for (UINT y = 0; y < h; ++y)
        for (UINT x = 0; x < w; ++x) {
            std::uint32_t &p = out.px[(std::size_t)y * w + x];
            const std::uint32_t f = x < x0 ? 0 : c.px[(std::size_t)y * cw + x - x0];
            float a = x < x0 ? 0 : std::min(1.f, (float)(x - x0) / fade);
            a = a * a * (3 - 2 * a);
            std::uint32_t v = 0xFF000000u;
            for (int s = 0; s < 24; s += 8) v |= (std::uint32_t)((p >> s & 255) * .55f * (1 - a) + (f >> s & 255) * a) << s;
            p = v;
        }
    return out;
}
static void write_png(const Image &i, const fs::path &file) {
    std::vector<std::uint8_t> rgb(i.px.size() * 3);
    for (std::size_t k = 0; k < i.px.size(); ++k) rgb[k * 3] = i.px[k] >> 16, rgb[k * 3 + 1] = i.px[k] >> 8, rgb[k * 3 + 2] = i.px[k];
    Bytes png;
    if (!stbi_write_png_to_func([](void *to, void *data, int size) { static_cast<Bytes *>(to)->insert(static_cast<Bytes *>(to)->end(), (std::uint8_t *)data, (std::uint8_t *)data + size); },
                                &png, (int)i.w, (int)i.h, 3, rgb.data(), (int)i.w * 3)) throw no_image();
    write_file(file, png.data(), png.size());
}
// BC7, mode 6 only: one line of colours with 16 steps for each 4 x 4 block
static void bc7_block(const std::uint32_t (&px)[16], std::uint8_t *out) {
    float c[16][3], mean[3] = {};
    for (int i = 0; i < 16; ++i) for (int k = 0; k < 3; ++k) mean[k] += (c[i][k] = (float)(px[i] >> (16 - 8 * k) & 255)) / 16;
    float m[3][3] = {}, axis[3] = {1, 1, 1};
    for (auto &p : c) for (int a = 0; a < 3; ++a) for (int b = 0; b < 3; ++b) m[a][b] += (p[a] - mean[a]) * (p[b] - mean[b]);
    for (int step = 0; step < 8; ++step) {  // the direction the colours spread in
        float n[3], length = 0;
        for (int a = 0; a < 3; ++a) n[a] = m[a][0] * axis[0] + m[a][1] * axis[1] + m[a][2] * axis[2], length = std::max(length, std::fabs(n[a]));
        if (length < 1e-6f) break;
        for (int a = 0; a < 3; ++a) axis[a] = n[a] / length;
    }
    const float square = axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2];
    float low = 1e9f, high = -1e9f, at[16];
    for (int i = 0; i < 16; ++i) {
        at[i] = ((c[i][0] - mean[0]) * axis[0] + (c[i][1] - mean[1]) * axis[1] + (c[i][2] - mean[2]) * axis[2]) / square;
        low = std::min(low, at[i]), high = std::max(high, at[i]);
    }
    int e[2][3];
    for (int k = 0; k < 3; ++k) e[0][k] = std::clamp((int)((mean[k] + axis[k] * low) / 2), 0, 127), e[1][k] = std::clamp((int)((mean[k] + axis[k] * high) / 2), 0, 127);
    static const int weights[16] = {0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64};
    int index[16];
    for (int i = 0; i < 16; ++i) {
        int best = 1 << 30;
        for (int j = 0; j < 16; ++j) {
            int error = 0;
            for (int k = 0; k < 3; ++k) {
                const int d = (((e[0][k] * 2 + 1) * (64 - weights[j]) + (e[1][k] * 2 + 1) * weights[j] + 32) >> 6) - (int)c[i][k];
                error += d * d;
            }
            if (error < best) best = error, index[i] = j;
        }
    }
    if (index[0] > 7) {  // the first index has one bit less
        std::swap(e[0], e[1]);
        for (int &i : index) i = 15 - i;
    }
    std::uint64_t bits[2] = {};
    int n = 0;
    const auto put = [&](std::uint64_t v, int count) { for (int i = 0; i < count; ++i, ++n) bits[n >> 6] |= (v >> i & 1) << (n & 63); };
    put(64, 7);
    for (int k = 0; k < 3; ++k) put(e[0][k], 7), put(e[1][k], 7);
    put(127, 7), put(127, 7), put(1, 1), put(1, 1);
    for (int i = 0; i < 16; ++i) put(index[i], i ? 4 : 3);
    std::memcpy(out, bits, 16);
}
// `file` is the project's own picture: its header says the size and the format the console wants, the colours are replaced
static void write_dds(const Image &i, const fs::path &file) {
    Bytes d = read_file(file);
    const UINT bw = i.w / 4, bh = i.h / 4;
    if (d.size() != 148 + (std::size_t)bw * bh * 16) throw Fail(L"The title's picture has another size than expected.");
    std::atomic<UINT> next{0};
    std::vector<std::thread> threads;
    for (unsigned t = 0; t < std::max(1u, std::thread::hardware_concurrency()); ++t)
        threads.emplace_back([&] {
            for (UINT y; (y = next++) < bh;)
                for (UINT x = 0; x < bw; ++x) {
                    std::uint32_t px[16];
                    for (int k = 0; k < 16; ++k) px[k] = i.px[(std::size_t)(y * 4 + k / 4) * i.w + x * 4 + k % 4];
                    bc7_block(px, &d[148 + ((std::size_t)y * bw + x) * 16]);
                }
        });
    for (std::thread &t : threads) t.join();
    write_file(file, d.data(), d.size());
}

// ---------------------------------------------------------------- the player's own music: heard here and on the console's home screen
struct Sound {
    UINT rate = 0;
    std::vector<std::int16_t> samples;  // left, right, left…
};
static Fail no_sound() { return Fail(L"The music could not be read. Use an MP3 or a 16-bit WAV file."); }
static Sound load_sound(const fs::path &file) {
    const Bytes data = read_file(file);
    Sound s;
    const auto u16 = [&](std::size_t at) { return (UINT)(data[at] | data[at + 1] << 8); };
    const auto u32 = [&](std::size_t at) { return u16(at) | u16(at + 2) << 16; };
    const std::int16_t *pcm = nullptr;
    std::size_t frames = 0;
    UINT channels = 0;
    drmp3_int16 *mp3 = nullptr;
    if (data.size() > 44 && !std::memcmp(data.data(), "RIFF", 4) && !std::memcmp(&data[8], "WAVE", 4)) {
        UINT bits = 0;
        for (std::size_t at = 12; at + 8 <= data.size();) {
            const std::size_t size = std::min<std::size_t>(u32(at + 4), data.size() - at - 8);
            if (!std::memcmp(&data[at], "fmt ", 4) && size >= 16) channels = u16(at + 10), s.rate = u32(at + 12), bits = u16(at + 22);
            if (!std::memcmp(&data[at], "data", 4) && channels && bits == 16) { pcm = reinterpret_cast<const std::int16_t *>(&data[at + 8]), frames = size / 2 / channels; break; }
            at += 8 + size + (size & 1);
        }
    } else {
        drmp3_config config{};
        drmp3_uint64 count = 0;
        mp3 = drmp3_open_memory_and_read_pcm_frames_s16(data.data(), data.size(), &config, &count, nullptr);
        pcm = mp3, frames = (std::size_t)count, channels = config.channels, s.rate = config.sampleRate;
    }
    if (pcm && frames && (channels == 1 || channels == 2) && s.rate >= 8000 && s.rate <= 192000) {
        frames = std::min<std::size_t>(frames, (std::size_t)s.rate * 600);
        s.samples.resize(frames * 2);
        for (std::size_t i = 0; i < frames; ++i) s.samples[i * 2] = pcm[i * channels], s.samples[i * 2 + 1] = pcm[i * channels + channels - 1];
    }
    drmp3_free(mp3, nullptr);
    if (s.samples.size() < s.rate) throw no_sound();
    return s;
}
static void write_wav(const Sound &s, float gain, const fs::path &file) {
    const std::uint32_t bytes = (std::uint32_t)s.samples.size() * 2, head[11] = {0x46464952, bytes + 36, 0x45564157, 0x20746D66, 16, 0x00020001, s.rate, s.rate * 4, 0x00100004, 0x61746164, bytes};
    Bytes out(44 + bytes);
    std::memcpy(out.data(), head, 44);
    for (std::size_t i = 0; i < s.samples.size(); ++i) {
        const std::int16_t v = (std::int16_t)(s.samples[i] * gain);
        std::memcpy(&out[44 + i * 2], &v, 2);
    }
    write_file(file, out.data(), out.size());
}

// ---------------------------------------------------------------- the build
static void copy_with_progress(const fs::path &from, const fs::path &to, int first, int last) {
    struct State { int first, last; } state{first, last};
    const auto step = [](LARGE_INTEGER total, LARGE_INTEGER done, LARGE_INTEGER, LARGE_INTEGER, DWORD, DWORD, HANDLE, HANDLE, void *p) -> DWORD {
        const State *s = static_cast<State *>(p);
        if (total.QuadPart) g_percent = s->first + (int)((s->last - s->first) * done.QuadPart / total.QuadPart);
        return g_cancel ? PROGRESS_CANCEL : PROGRESS_CONTINUE;
    };
    if (!CopyFileExW(from.c_str(), to.c_str(), step, &state, nullptr, 0)) {
        check();
        throw Fail(tr(T_b_no_space));
    }
}

static void copy_tree(const fs::path &from, const fs::path &to) {
    std::error_code error;
    fs::create_directories(to, error);
    for (const auto &e : fs::directory_iterator(from))
        if (e.is_directory()) copy_tree(e.path(), to / e.path().filename());
        else if (!CopyFileW(e.path().c_str(), (to / e.path().filename()).c_str(), FALSE)) throw Fail(tr(T_b_no_space));
}

static fs::path build(const Settings &s) {
    const fs::path tools = kit(), title = s.out / L"PPSA91988", partial = s.out / L"PPSA91988.partial", work = s.out / L"PPSA91988.work";
    if (!fs::exists(tools / L"clang.rsp")) throw Fail(L"The \"toolchain\" folder is missing beside the program. Extract the whole ZIP.");
    if (fs::exists(title)) throw Fail(tr(T_b_exists));
    struct Cleanup {
        fs::path a, b;
        ~Cleanup() { std::error_code e; fs::remove_all(a, e); fs::remove_all(b, e); }
    } cleanup{partial, work};
    std::error_code error;
    fs::remove_all(partial, error), fs::remove_all(work, error);

    g_stage = 1;
    say(L"1/6  Checking the disc…");
    g_percent = 1;
    const std::string program = recipe::kProgram;
    Bytes elf = from_iso(s.iso, program);
    if (sha256(elf) != recipe::kSha256)
        throw Fail(tr(T_b_wrong_disc));
    fs::create_directories(work / L"gen"), fs::create_directories(work / L"vu1"), fs::create_directories(work / L"vu0"), fs::create_directories(work / L"obj");

    g_stage = 2;
    if (!s.music.empty()) load_sound(s.music);
    if (!s.cover.empty()) load_image(s.cover);  // a picture that cannot be read is noticed before the long part
    say(L"2/6  Translating the game's code to C++…");
    g_percent = 3;
    for (unsigned i = 0; i < std::size(recipe::kImages); ++i) {
        Bytes micro(16384);
        for (const auto &c : recipe::kImages[i])
            if (c.size) std::copy_n(elf.begin() + c.from, c.size, micro.begin() + c.to);
        for (const unsigned start : recipe::kStarts) {
            wchar_t name[64];
            swprintf(name, 64, L"%016X_%04X.bin", i * 65536 + start, start);
            write_file(work / L"vu1" / name, micro.data(), micro.size());
        }
    }
    std::string entries;
    for (const auto &p : recipe::kAspect)  // the picture's proportion can be chosen while the game runs (runtime/src/system.cpp, apply_aspect)
        for (int i = 0; i < 4; ++i) elf[file_offset(elf, p.address) + i] = (std::uint8_t)(p.value >> 8 * i);
    for (const unsigned e : recipe::kEntries) {
        char line[16];
        std::snprintf(line, sizeof line, "%x\n", e);
        entries += line;
    }
    const fs::path name = wide(program);
    write_file(work / name, elf.data(), elf.size());
    write_text(work / L"entries.txt", entries);
    must(L"eerecomp", q(tools / L"eerecomp.exe") + L" " + name.wstring() + L" --entries entries.txt --out gen", work);
    must(L"vurecomp", q(tools / L"vurecomp.exe") + L" vu1 gen --vu0-dir vu0 --elf " + name.wstring(), work);

    std::vector<std::pair<std::uintmax_t, fs::path>> units;
    for (const auto &e : fs::directory_iterator(work / L"gen"))
        if (e.path().extension() == L".cpp") units.push_back({e.file_size(), e.path().stem()});
    std::sort(units.rbegin(), units.rend());  // the large ones first
    const unsigned cores = std::max(1u, std::thread::hardware_concurrency());
    MEMORYSTATUSEX memory{sizeof memory};
    GlobalMemoryStatusEx(&memory);
    const unsigned jobs = std::clamp<unsigned>(std::min<unsigned long long>(cores, memory.ullTotalPhys / (600ull << 20)), 1, 64);
    g_stage = 3;
    say(std::wstring(L"3/6  Compiling for the PS5: ") + std::to_wstring(units.size()) + L" files, " + std::to_wstring(jobs) + L" at a time. This is the longest part…");
    std::atomic<std::size_t> next{0}, done{0};
    std::atomic<bool> bad{false};
    std::wstring why;
    std::vector<std::thread> workers;
    for (unsigned t = 0; t < jobs; ++t)
        workers.emplace_back([&] {
            for (std::size_t i; !bad && !g_cancel && (i = next++) < units.size();) {
                const std::wstring n = units[i].second.wstring();
                std::string out;
                try {
                    if (!s.objects.empty() && fs::exists(s.objects / (n + L".o"))) {
                        CopyFileW((s.objects / (n + L".o")).c_str(), (work / L"obj" / (n + L".o")).c_str(), FALSE);
                        ++done;
                        continue;
                    }
                    // the compiler runs in the toolchain folder: the paths in clang.rsp are relative to it
                    if (run(q(tools / L"bin" / L"clang++.exe") + L" @clang.rsp -I" + q(work / L"gen") + L" -c " + q(work / L"gen" / (n + L".cpp")) + L" -o " + q(work / L"obj" / (n + L".o")), tools, out) != 0 && !g_cancel) {
                        std::lock_guard<std::mutex> hold(g_lock);
                        if (!bad.exchange(true)) why = n + L":\r\n" + wide(out.substr(0, 3000));
                    }
                } catch (const Fail &f) {
                    std::lock_guard<std::mutex> hold(g_lock);
                    if (!bad.exchange(true)) why = f.text;
                }
                g_percent = 5 + (int)(70 * ++done / units.size());
            }
        });
    for (std::thread &t : workers) t.join();
    check();
    if (bad) { say(why); throw Fail(L"A file could not be compiled. The log says which."); }

    g_stage = 4;
    say(L"4/6  Linking and signing eboot.bin…");
    g_percent = 76;
    std::string objects;
    for (const auto &u : units) objects += "\"" + utf8((work / L"obj" / (u.second.wstring() + L".o")).generic_wstring()) + "\"\n";
    write_text(work / L"objects.rsp", objects);
    must(L"ld.lld", q(tools / L"bin" / L"ld.lld.exe") + L" @link.rsp @" + q(work / L"objects.rsp") + L" @link-end.rsp -o " + q(work / L"ab.elf"), tools);
    g_percent = 84;
    // the converter only takes paths in plain letters, so it works inside the work folder with short names
    copy_tree(tools / L"stubs", work / L"stubs"), copy_tree(tools / L"agc", work / L"agc");
    must(L"ps5-native-tool", q(tools / L"ps5-native-tool.exe") + L" link --in ab.elf --out eboot.elf --stub-dir stubs --stub agc/libSceAgc.so --stub agc/libSceAgcDriver.so"
         L" --module-sdk 0x02000009 --companion-sdk 0x08050001 --file-name eboot.elf", work);
    must(L"ps5-native-tool", q(tools / L"ps5-native-tool.exe") + L" self --sign --in eboot.elf --out eboot.bin --magic 0x1D3D154F", work);
    fs::create_directories(partial / L"gamedata");
    for (const wchar_t *f : {L"userdata", L"cache", L"logs"}) fs::create_directories(partial / f);
    fs::rename(work / L"eboot.bin", partial / L"eboot.bin");

    g_stage = 5;
    say(L"5/6  Copying the title's files and the disc image…");
    copy_tree(tools / L"title", partial);
    if (!s.cover.empty()) {
        say(L"     Making the icon and the backgrounds from " + s.cover.filename().wstring());
        const Image cover = load_image(s.cover);
        write_png(cover_icon(cover, 512), partial / L"sce_sys" / L"icon0.png");
        const Image picture = cover_wide(cover, 3840, 2160);
        write_dds(picture, partial / L"sce_sys" / L"pic0.dds");
        write_dds(picture, partial / L"sce_sys" / L"pic1.dds");
    }
    if (!s.music.empty()) {  // the console plays it while the game is selected on the home screen
        say(L"     Making the home screen's music from " + s.music.filename().wstring());
        Sound song = load_sound(s.music);
        // The console takes 2 MB: 85 seconds at 192 kbit/s (at lower rates some decoders find faults in what the encoder writes). A longer song
        // ends there, softly, and starts again.
        if (const std::size_t most = (std::size_t)song.rate * 85, soft = (std::size_t)song.rate * 4; song.samples.size() / 2 > most) {
            song.samples.resize(most * 2);
            for (std::size_t i = 0; i < soft * 2; ++i) {
                std::int16_t &v = song.samples[song.samples.size() - 1 - i];
                v = (std::int16_t)(v * (float)(i / 2) / soft);
            }
        }
        write_wav(song, .5f, work / L"music.wav");  // as loud as the console's own sounds
        must(L"wav_to_at9", q(tools / L"wav_to_at9.exe") + L" music.wav snd0.at9", work);
        Bytes at9 = read_file(work / L"snd0.at9");
        // "smpl" follows "fmt " (52 bytes) and "fact" (12). Titles whose music plays on the console say there that 24 bytes about the loop follow;
        // the encoder leaves a 0.
        const std::size_t loop = 12 + 8 + 52 + 8 + 12;
        if (at9.size() < loop + 68 || std::memcmp(at9.data() + loop, "smpl", 4)) throw std::runtime_error("wav_to_at9 made an unknown kind of file");
        at9[loop + 8 + 32] = 24;
        write_file(partial / L"sce_sys" / L"snd0.at9", at9.data(), at9.size());
    }
    write_file(partial / L"gamedata" / name, elf.data(), elf.size());
    static const char *const kLanguages[] = {"", "en", "fr", "es", "de", "it"};
    std::string launch = "{data}/" + program + "\n--disc\n{data}/disc.iso\n--window\n--fullscreen\n--no-record\n--game-dir\n{data}\n--memcard\n{user}/memcard.ps2\n--quick-dir\n{user}\n--language\n" + kLanguages[std::clamp(s.language, 1, 5)] + "\n";
    write_text(partial / L"gamedata" / L"launch.txt", launch);
    write_text(partial / L"gamedata" / L"entries.txt", entries);
    const auto n = [](int v) { return std::to_string(v); };
    std::string pad;
    for (int i = 0; i < 16; ++i) pad += std::string("AB_PAD_") + kPad[i] + "=" + kPad[s.pad[i]] + "\n";
    write_text(partial / L"userdata" / L"settings.ini", "# Altered Beast on PS5. The settings screen on the console changes these; they can be edited by hand too.\n"
        "PS2_SCALE=" + n(s.scale) + "\nAB_VSYNC=" + n(s.present) + "\nAB_FXAA=" + n(s.fxaa) + "\nAB_ANISOTROPY=" + n(s.aniso) + "\nAB_SHARPEN=" + n(s.sharpen) +
        "\nAB_UPSCALER=" + n(s.upscaler) + "\nAB_VIDEO_CLEAN=" + n(s.film_clean) + "\nAB_VIDEO_WIDE=" + n(s.film_wide) + "\nAB_FRAMEGEN=" + n(s.framegen) + "\nAB_OUTPUT_120=" + n(s.output120) + "\nAB_SMOOTH_2D=" + n(s.smooth) + "\nAB_ASPECT=" + n(s.aspect) + "\nAB_ASPECT_FILL=" + n(s.fill) +
        "\nAB_BRIGHTNESS=" + n(s.brightness) + "\nAB_CONTRAST=" + n(s.contrast) + "\nAB_SATURATION=" + n(s.saturation) + "\nAB_VOLUME=" + n(s.volume) +
        "\nAB_CAMERA_SPEED=" + n(s.cam_speed) + "\nAB_CAMERA_INVERT_UP_DOWN=" + n(s.invert_v) + "\nAB_CAMERA_INVERT_LEFT_RIGHT=" + n(s.invert_h) +
        "\nAB_CAMERA_DEAD_ZONE=" + n(s.dead_zone) + "\nAB_VIBRATION=" + n(s.vibration) + "\nAB_SHOW_SETTINGS_AT_START=" + n(s.show) + "\nAB_MENU_LANGUAGE=auto\nAB_MENU_BUTTONS=" + kCombos[s.combo] + "\n" + pad);
    copy_with_progress(s.iso, partial / L"gamedata" / L"disc.iso", 86, 98);

    say(L"6/6  Verifying…");
    if (fs::file_size(partial / L"gamedata" / L"disc.iso") != fs::file_size(s.iso) || fs::file_size(partial / L"eboot.bin") < (20u << 20)) throw Fail(L"The folder is incomplete.");
    check();
    fs::rename(partial, title);
    g_percent = 100;
    say(std::wstring(L"Done: ") + title.wstring());
    say(L"Copy the folder to /data/homebrew/PPSA91988 on the PS5 and mount it with ShadowMountPlus.");
    return title;
}

// ---------------------------------------------------------------- the window: everything is drawn here with Direct2D, sixty times a second while it moves
enum Page { P_files, P_cover, P_graphics, P_picture, P_controls, P_camera, P_general, P_build, P_tutorial, P_count };  // the steps in their order, then the tutorial
struct Rect { float x, y, w, h; bool has(float a, float b) const { return a >= x && a < x + w && b >= y && b < y + h; } };
struct Col { float r, g, b; };
constexpr Col kBack{.063f, .043f, .075f}, kSide{.085f, .057f, .098f}, kCard{.135f, .095f, .145f}, kOver{.19f, .135f, .195f}, kLine{.27f, .19f, .27f}, kText{.95f, .91f, .88f},
    kSoft{.68f, .61f, .65f}, kGold{1.f, .73f, .40f}, kDark{.10f, .05f, .07f}, kRed{.98f, .42f, .36f}, kGreen{.55f, .85f, .52f};
static Col mix(Col a, Col b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
constexpr float kW = 1080, kH = 720, kSideW = 236;

static HWND g_main;
static ID2D1Factory *g_d2d;
static IDWriteFactory *g_dw;
static ID2D1HwndRenderTarget *g_rt;
static ID2D1SolidColorBrush *g_brush;
static float g_dpi = 1;
static Settings g_set;
static Page g_page = P_files;
static int g_reached = P_files;  // the steps are opened one after the other: the folder can only be made after all of them were seen
static float g_page_in = 1;  // 0 to 1: the page slides in
static int g_page_step = 1;
static double g_now = 0;
static float g_dt = 0;
static float g_mx = -1, g_my = -1;
static bool g_down = false, g_click = false, g_release = false, g_hot = false, g_moving = true;
static int g_drag = 0, g_focus = 0, g_next = 0, g_key = 0;
static bool g_enter = false;
static int g_open_list = 0;  // the drop-down that is open
static std::thread g_worker;
static std::atomic<bool> g_busy{false};
static std::atomic<int> g_result{0};  // 1 ready, 2 stopped
static std::wstring g_error, g_note;
static double g_note_until = 0, g_began = 0;
static fs::path g_made;
static std::vector<std::wstring> g_lines;
static float g_shown = 0;  // the percent as it is drawn

template <class I> static void drop(I *&p) { if (p) p->Release(), p = nullptr; }
static D2D1_COLOR_F color(Col c, float a = 1) { return D2D1_COLOR_F{c.r, c.g, c.b, a}; }
static void fill(Rect r, float radius, Col c, float a = 1) {
    g_brush->SetColor(color(c, a));
    const D2D1_ROUNDED_RECT rr{{r.x, r.y, r.x + r.w, r.y + r.h}, radius, radius};
    g_rt->FillRoundedRectangle(&rr, g_brush);
}
static void stroke(Rect r, float radius, Col c, float a = 1, float width = 1.5f) {
    g_brush->SetColor(color(c, a));
    const D2D1_ROUNDED_RECT rr{{r.x, r.y, r.x + r.w, r.y + r.h}, radius, radius};
    g_rt->DrawRoundedRectangle(&rr, g_brush, width);
}
static void circle(float x, float y, float r, Col c, float a = 1) {
    g_brush->SetColor(color(c, a));
    const D2D1_ELLIPSE e{{x, y}, r, r};
    g_rt->FillEllipse(&e, g_brush);
}
static void line(float x0, float y0, float x1, float y1, Col c, float width = 2, float a = 1) {
    g_brush->SetColor(color(c, a));
    g_rt->DrawLine({x0, y0}, {x1, y1}, g_brush, width);
}
// align: 0 the reading side, 1 middle, 2 the other side. Text always stays in its box; a long one gets smaller first, then wraps when `wrap`.
static float words(const std::wstring &s, Rect r, float size, Col c, int align = 0, bool bold = false, bool wrap = false, float a = 1, bool middle = false) {
    IDWriteTextFormat *f = nullptr;
    IDWriteTextLayout *l = nullptr;
    const bool rtl = kLangRtl[g_lang];
    if (FAILED(g_dw->CreateTextFormat(L"Segoe UI", nullptr, bold ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, kLangCodes[g_lang], &f))) return 0;
    f->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
    f->SetReadingDirection(rtl ? DWRITE_READING_DIRECTION_RIGHT_TO_LEFT : DWRITE_READING_DIRECTION_LEFT_TO_RIGHT);
    f->SetTextAlignment(align == 0 ? DWRITE_TEXT_ALIGNMENT_LEADING : align == 1 ? DWRITE_TEXT_ALIGNMENT_CENTER : DWRITE_TEXT_ALIGNMENT_TRAILING);
    f->SetParagraphAlignment(wrap && !middle ? DWRITE_PARAGRAPH_ALIGNMENT_NEAR : DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    float height = 0;
    if (SUCCEEDED(g_dw->CreateTextLayout(s.c_str(), (UINT32)s.size(), f, r.w, r.h, &l))) {
        DWRITE_TEXT_METRICS m{};
        l->GetMetrics(&m);
        if (!wrap && m.widthIncludingTrailingWhitespace > r.w && size > 9) {
            l->SetFontSize(std::max(9.f, size * r.w / m.widthIncludingTrailingWhitespace * .985f), {0, (UINT32)s.size()});
            l->GetMetrics(&m);
        }
        height = m.height;
        g_brush->SetColor(color(c, a));
        g_rt->DrawTextLayout({r.x, r.y}, l, g_brush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
        l->Release();
    }
    f->Release();
    return height;
}

// a value that follows its goal softly, kept by a number of its own
static float ease(int id, float to, float speed = 14) {
    static std::vector<std::pair<int, float>> all;
    for (auto &v : all)
        if (v.first == id) {
            const float d = to - v.second;
            if (std::fabs(d) < .002f) v.second = to;
            else v.second += d * (1 - std::exp(-speed * g_dt)), g_moving = true;
            return v.second;
        }
    all.push_back({id, to});
    return to;
}
struct Act { bool click, hover, focus; float hot; };
// Something that can be pressed: with the mouse, or with Tab and Enter
static Act press(Rect r, bool usable = true) {
    const int id = ++g_next;
    const bool list = g_open_list && g_open_list < 100000;
    const bool over = usable && !list && r.has(g_mx, g_my);
    if (over) g_hot = true;
    const bool focus = usable && g_focus == id;
    if (focus) stroke({r.x - 3, r.y - 3, r.w + 6, r.h + 6}, 13, kGold, .8f, 1.5f);
    return {(over && g_click) || (focus && g_enter), over, focus, ease(100000 + id + g_page * 1000, over ? 1.f : 0.f)};
}
static float mx(float x, float w) { return kLangRtl[g_lang] ? kW - x - w : x; }  // Arabic and Urdu: the whole window is mirrored
static Rect at(float x, float y, float w, float h) { return {mx(x, w), y, w, h}; }

static void toggle(int label, bool &v, float x, float y, float w) {
    const Rect r = at(x, y, w, 40);
    const Act a = press(r);
    if (a.click) v = !v;
    const float k = ease(5000 + g_page * 300 + g_next, v ? 1.f : 0.f, 18);
    fill(r, 10, mix(kCard, kOver, a.hot));
    words(tr(label), at(x + 14, y, w - 84, 40), 14, kText);
    const Rect s = at(x + w - 58, y + 9, 44, 22);
    fill(s, 11, mix(kLine, kGold, k));
    const float from = kLangRtl[g_lang] ? 1 - k : k;
    circle(s.x + 11 + 22 * from, s.y + 11, 8, mix(kSoft, kDark, k));
}
static void slider(int label, int &v, int low, int high, int step, const wchar_t *unit, float x, float y, float w) {
    const Rect r = at(x, y, w, 40);
    const Act a = press(r);
    const int id = g_next;
    const Rect b = at(x + w * .47f, y + 18, w * .53f - 66, 4);
    if (a.hover && g_click && g_mx >= b.x - 10 && g_mx <= b.x + b.w + 10) g_drag = id;
    if (g_drag == id) {
        float t = std::clamp((g_mx - b.x) / b.w, 0.f, 1.f);
        if (kLangRtl[g_lang]) t = 1 - t;
        v = low + (int)std::lround(t * (high - low) / step) * step;
    }
    if (a.focus && g_key) v = std::clamp(v + g_key * step, low, high);
    const float k = ease(5000 + g_page * 300 + id, (float)(v - low) / (high - low), 26), from = kLangRtl[g_lang] ? 1 - k : k;
    fill(r, 10, mix(kCard, kOver, a.hot));
    words(tr(label), at(x + 14, y, w * .47f - 26, 40), 14, kText);
    fill(b, 2, kLine);
    fill(kLangRtl[g_lang] ? Rect{b.x + b.w * from, b.y, b.w * (1 - from), b.h} : Rect{b.x, b.y, b.w * k, b.h}, 2, kGold);
    circle(b.x + b.w * from, b.y + 2, 6 + 2 * a.hot, mix(kGold, kText, a.hot));
    words(std::to_wstring(v) + unit, at(x + w - 56, y, 44, 40), 13, kGold, 2, true);
}
struct List { int id = 0; Rect r{}; std::vector<std::wstring> items; int *value = nullptr; } g_list;  // drawn last, over everything
static void choice(const std::wstring &label, int &v, std::vector<std::wstring> items, float x, float y, float w) {
    const Rect r = at(x, y, w, 40);
    const bool was = g_open_list == g_next + 1 + g_page * 200;
    const Act a = press(r);
    const int id = g_next + g_page * 200;
    if (a.click && !was) g_open_list = id, g_click = false, g_enter = false;
    if (a.focus && g_key) v = std::clamp(v + g_key, 0, (int)items.size() - 1);
    fill(r, 10, mix(kCard, kOver, was ? 1 : a.hot));
    words(label, at(x + 14, y, w * .5f - 14, 40), 14, kText);
    words(items[std::clamp(v, 0, (int)items.size() - 1)], at(x + w * .5f, y, w * .5f - 34, 40), 14, kGold, 2, true);
    const Rect c = at(x + w - 26, y + 18, 10, 6);
    line(c.x, c.y, c.x + 5, c.y + 5, kSoft, 1.6f), line(c.x + 5, c.y + 5, c.x + 10, c.y, kSoft, 1.6f);
    if (g_open_list == id) g_list = {id, r, std::move(items), &v};
}
static bool button(const std::wstring &s, Rect r, bool strong, bool usable = true, float size = 15) {
    const Act a = press(r, usable);
    const float grow = strong ? 2 * a.hot : 0;
    const Rect b{r.x - grow, r.y - grow / 2, r.w + 2 * grow, r.h + grow};
    if (strong && usable) fill({b.x - 5, b.y - 4, b.w + 10, b.h + 10}, b.h / 2 + 5, kGold, .10f + .10f * a.hot + .05f * (float)std::sin(g_now * 3));
    fill(b, strong ? b.h / 2 : 10, strong ? mix(kGold, kText, .25f * a.hot) : mix(kCard, kOver, a.hot), usable ? 1 : .35f);
    words(s, {b.x + 14, b.y, b.w - 28, b.h}, size, strong ? kDark : kText, 1, true, false, usable ? 1 : .5f);
    return a.click;
}
static void note(const std::wstring &s) { g_note = s, g_note_until = g_now + 4; }
static void go(Page p) {
    g_click = g_enter = false, g_key = 0;  // used up
    if (p == g_page) return;
    g_page_step = p > g_page ? 1 : -1, g_page = p, g_page_in = 0, g_open_list = 0, g_focus = 0;
}
// a cover.jpg (or .png and so on) and a music.mp3 (or .wav) beside the builder or beside the disc image are taken by themselves
static void find_cover(const fs::path &folder) {
    if (folder.empty()) return;
    std::error_code e;
    const auto look = [&](fs::path &to, const wchar_t *name, std::initializer_list<const wchar_t *> kinds) {
        if (to.empty()) for (const wchar_t *kind : kinds) if (const fs::path p = folder / (std::wstring(name) + kind); fs::is_regular_file(p, e)) { to = p; return; }
    };
    look(g_set.cover, L"cover", {L".jpg", L".png", L".jpeg", L".bmp"}), look(g_set.music, L"music", {L".mp3", L".wav"});
}
static fs::path pick(int what) {  // 0 the disc image, 1 a folder, 2 a picture, 3 music
    const bool folder = what == 1;
    IFileDialog *d = nullptr;
    fs::path out;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) return out;
    if (folder) d->SetOptions(FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    else {
        const COMDLG_FILTERSPEC types[] = {{L"PS2 (*.iso)", L"*.iso"}, {L"PNG, JPG, BMP", L"*.png;*.jpg;*.jpeg;*.bmp"}, {L"MP3, WAV", L"*.mp3;*.wav"}};
        d->SetFileTypes(1, types + (what == 2 ? 1 : what == 3 ? 2 : 0));
    }
    IShellItem *item = nullptr;
    PWSTR path = nullptr;
    if (SUCCEEDED(d->Show(g_main)) && SUCCEEDED(d->GetResult(&item)) && SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) out = path;
    if (path) CoTaskMemFree(path);
    if (item) item->Release();
    d->Release();
    return out;
}
static bool iso_ok() { std::error_code e; return !g_set.iso.empty() && fs::is_regular_file(g_set.iso, e); }
static bool out_ok() { std::error_code e; return !g_set.out.empty() && fs::is_directory(g_set.out, e); }
static void start_build() {
    if (g_busy) return;
    if (!iso_ok()) { note(tr(T_b_need_iso)); go(P_files); return; }
    if (!out_ok()) { note(tr(T_b_need_out)); go(P_files); return; }
    if (g_reached < P_build) return;
    if (g_worker.joinable()) g_worker.join();
    g_busy = true, g_cancel = false, g_percent = 0, g_stage = 0, g_result = 0, g_shown = 0, g_began = g_now;
    g_lines.clear(), g_error.clear();
    Settings s = g_set;
    static const int kAniso[] = {0, 2, 4, 8, 16};
    s.scale = g_set.scale + 1, s.language = g_set.language + 1, s.aniso = kAniso[std::clamp(g_set.aniso, 0, 4)], s.framegen = 60 * std::clamp(g_set.framegen, 0, 2);
    g_worker = std::thread([s] {
        int result = 2;
        std::wstring error;
        try { const fs::path made = build(s); std::lock_guard<std::mutex> hold(g_lock); g_made = made; result = 1; }
        catch (const Cancelled &) { say(L"Cancelled. Nothing half-made was left."); }
        catch (const Fail &f) { if (!g_cancel) error = f.text, say(L"ERROR: " + f.text); }
        catch (const std::exception &e) { error = wide(e.what()); say(L"ERROR: " + error); }
        { std::lock_guard<std::mutex> hold(g_lock); g_error = error; }
        g_result = result, g_busy = false;
        MessageBeep(result == 1 ? MB_OK : MB_ICONWARNING);
        FLASHWINFO flash{sizeof flash, g_main, FLASHW_ALL | FLASHW_TIMERNOFG, 3, 0};
        FlashWindowEx(&flash);
    });
}

static void moon(float x, float y, float r, float a) {
    for (int i = 6; i > 0; --i) circle(x, y, r + i * r * (.16f + .02f * (float)std::sin(g_now * .9)), {1, .45f, .18f}, a * .045f);
    circle(x, y, r, {1, .74f, .45f}, a);
    circle(x - r * .12f, y - r * .12f, r * .86f, {1, .84f, .60f}, a);
    for (const auto &c : {std::array<float, 3>{-.3f, -.2f, .16f}, {.25f, .3f, .2f}, {.1f, -.45f, .1f}, {-.25f, .4f, .12f}}) circle(x + c[0] * r, y + c[1] * r, c[2] * r, {.93f, .62f, .36f}, a * .6f);
    for (int i = -1; i <= 1; ++i) {  // three claw marks
        const float c = x + i * r * .42f;
        for (int k = 0; k < 14; ++k) {
            const float t = k / 13.f * 2 - 1;
            line(c - t * r * .30f + r * .02f, y + t * r * .9f, c - (t + .16f) * r * .30f + r * .02f, y + (t + .16f) * r * .9f, {.20f, .04f, .07f}, r * .11f * (1.05f - t * t), a);
        }
    }
}
static void scenery() {
    fill({0, 0, kW, kH}, 0, kBack);
    moon(mx(kW - 120, 0), 86, 150, .10f);
    static struct Ember { float x, y, v, s, p; } e[44];
    static bool made = false;
    if (!made) for (auto &i : e) i = {(float)(rand() % 1080), (float)(rand() % 720), 8.f + rand() % 26, 1.f + (rand() % 22) / 10.f, (float)(rand() % 628) / 100};
    made = true;
    for (auto &i : e) {
        i.y -= i.v * g_dt * (g_busy ? 3.f : 1.f);
        if (i.y < -5) i.y = kH + 5, i.x = (float)(rand() % 1080);
        circle(i.x + 14 * (float)std::sin(g_now * .6 + i.p), i.y, i.s, {1, .55f, .25f}, (.16f + .12f * (float)std::sin(g_now * 2 + i.p)) * std::min(1.f, i.y / 200 + .1f));
    }
}
static void icon(int which, float x, float y, Col c) {
    if (which == P_files) { stroke({x - 8, y - 6, 16, 13}, 2.5f, c, 1, 1.7f); line(x - 8, y - 2, x + 8, y - 2, c, 1.7f); }
    if (which == P_cover) { stroke({x - 8, y - 8, 16, 16}, 2.5f, c, 1, 1.7f), circle(x + 3, y - 3, 1.8f, c); line(x - 7, y + 5, x - 2, y - 1, c, 1.7f), line(x - 2, y - 1, x + 3, y + 5, c, 1.7f); }
    if (which == P_graphics) { stroke({x - 9, y - 7, 18, 12}, 2, c, 1, 1.7f); line(x - 4, y + 9, x + 4, y + 9, c, 1.7f); }
    if (which == P_picture) { stroke({x - 10, y - 6, 20, 12}, 2, c, 1, 1.7f); line(x - 6, y, x + 6, y, c, 1.6f), line(x - 6, y, x - 3, y - 3, c, 1.6f), line(x - 6, y, x - 3, y + 3, c, 1.6f), line(x + 6, y, x + 3, y - 3, c, 1.6f), line(x + 6, y, x + 3, y + 3, c, 1.6f); }
    if (which == P_controls) { stroke({x - 10, y - 6, 20, 12}, 6, c, 1, 1.7f); line(x - 7, y, x - 2, y, c, 1.6f), line(x - 4.5f, y - 2.5f, x - 4.5f, y + 2.5f, c, 1.6f); circle(x + 3, y + 1.5f, 1.5f, c), circle(x + 6, y - 1.5f, 1.5f, c); }
    if (which == P_camera) { stroke({x - 9, y - 5, 18, 12}, 3, c, 1, 1.7f), stroke({x - 3.5f, y - 2.5f, 7, 7}, 3.5f, c, 1, 1.5f); line(x - 3, y - 8, x + 3, y - 8, c, 1.7f); }
    if (which == P_general) for (int i = -1; i < 2; ++i) line(x - 8, y + i * 6, x + 8, y + i * 6, c, 1.7f), circle(x + (i == 0 ? 4.f : -4.f), y + i * 6, 3, c);
    if (which == P_build) { line(x - 5, y - 7, x + 7, y, c, 2), line(x + 7, y, x - 5, y + 7, c, 2), line(x - 5, y + 7, x - 5, y - 7, c, 2); }
    if (which == P_tutorial) { stroke({x - 8, y - 8, 16, 16}, 8, c, 1, 1.7f); line(x, y - 1, x, y + 4, c, 2); circle(x, y - 4, 1.4f, c); }
}
// The music plays over and over while the window is open; the switch is in the sidebar
static struct Player {
    fs::path of;
    bool on = true, playing = false;
    struct Load { std::atomic<int> state{0}; Sound sound; };  // read on a thread of its own, as the cover
    std::shared_ptr<Load> load;
    HWAVEOUT out = nullptr;
    WAVEHDR head{};
} g_player;
static void music_stop() {
    if (g_player.out) waveOutReset(g_player.out), waveOutUnprepareHeader(g_player.out, &g_player.head, sizeof g_player.head), waveOutClose(g_player.out);
    g_player.out = nullptr, g_player.playing = false;
}
static void music() {
    Player &m = g_player;
    if (m.of != g_set.music) {
        music_stop();
        m.of = g_set.music, m.load.reset();
        if (!m.of.empty()) {
            m.load = std::make_shared<Player::Load>();
            std::thread([to = m.load, file = m.of] {
                try {
                    to->sound = load_sound(file);
                    for (std::int16_t &v : to->sound.samples) v = (std::int16_t)(v * .35f);  // behind the window, not in front of it
                    to->state = 1;
                } catch (...) { to->state = 2; }
            }).detach();
        }
    }
    if (!m.load) return;
    if (m.load->state == 2) { note(no_sound().text), g_set.music.clear(); return; }
    if (m.load->state != 1) return;
    if (!m.out && m.on) {
        const Sound &s = m.load->sound;
        WAVEFORMATEX f{WAVE_FORMAT_PCM, 2, s.rate, s.rate * 4, 4, 16, 0};
        if (waveOutOpen(&m.out, WAVE_MAPPER, &f, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) { m.out = nullptr, m.on = false; return; }  // no sound device
        m.head = {};
        m.head.lpData = reinterpret_cast<LPSTR>(const_cast<std::int16_t *>(s.samples.data())), m.head.dwBufferLength = (DWORD)(s.samples.size() * 2);
        m.head.dwFlags = WHDR_BEGINLOOP | WHDR_ENDLOOP, m.head.dwLoops = 0xFFFFFFFF;
        waveOutPrepareHeader(m.out, &m.head, sizeof m.head);
        m.head.dwFlags |= WHDR_BEGINLOOP | WHDR_ENDLOOP;
        waveOutWrite(m.out, &m.head, sizeof m.head), m.playing = true;
    }
    if (m.out && m.on != m.playing) m.on ? waveOutRestart(m.out) : waveOutPause(m.out), m.playing = m.on;
}
static void sidebar() {
    const Rect s = at(0, 0, kSideW, kH);
    fill(s, 0, kSide, .93f);
    moon(mx(50, 0), 56, 24, 1);
    words(L"PROJECT", at(88, 34, 140, 18), 11, kSoft, 0, true);
    words(L"Altered Beast", at(88, 50, 142, 26), 18, kGold, 0, true);
    static const int names[] = {T_b_files, T_b_cover_short, T_graphics, T_picture, T_controls, T_camera, T_general, T_b_build, T_b_tutorial};
    const float mark = ease(1, (float)g_page, 16);
    fill(at(14, 118 + mark * 52, kSideW - 28, 44), 11, kGold, .16f);
    fill(at(14, 128 + mark * 52, 4, 24), 2, kGold);
    for (int i = 0; i < P_count; ++i) {
        const bool can = i <= g_reached || i == P_tutorial;
        const Act a = press(at(14, 118 + i * 52.f, kSideW - 28, 44), can);
        if (a.click) go((Page)i);
        const Col c = g_page == i ? kGold : can ? mix(kSoft, kText, a.hot) : kLine;
        icon(i, mx(42, 0), 140 + i * 52.f, c);
        words(tr(names[i]), at(66, 118 + i * 52.f, kSideW - 100, 44), 15, c, 0, g_page == i);
        const bool done = i < g_reached && i < P_build && (i != P_files || (iso_ok() && out_ok()));
        if (done) circle(mx(kSideW - 32, 0), 140 + i * 52.f, 4, kGreen);
        if (i == P_build && g_busy) circle(mx(kSideW - 32, 0), 140 + i * 52.f, 4 + (float)std::sin(g_now * 6), kGold);
    }
    if (!g_set.music.empty()) toggle(T_b_music_short, g_player.on, 14, kH - 108, kSideW - 28);
    std::vector<std::wstring> languages;
    for (int i = 0; i < kLangCount; ++i) languages.push_back(kTexts[i][T_name]);
    int now = g_lang;
    choice(L"", now, languages, 14, kH - 60, kSideW - 28);
    const float gx = mx(36, 0), gy = kH - 40;  // a globe: a language's name says enough
    stroke({gx - 8, gy - 8, 16, 16}, 8, kSoft, 1, 1.4f), stroke({gx - 3.5f, gy - 8, 7, 16}, 3.5f, kSoft, 1, 1.2f), line(gx - 8, gy, gx + 8, gy, kSoft, 1.2f);
    if (now != g_lang) g_lang = now;
    static int chosen = -1;
    if (g_open_list && g_list.value == &now) g_list.value = &(chosen = now);
    if (chosen >= 0 && chosen != g_lang) g_lang = chosen, chosen = -1;
}
static void title(const wchar_t *text, float x) {
    words(text, at(x, 34, 700, 44), 30, kText, 0, true);
    fill(at(x, 80, 54, 4), 2, kGold);
}
// the two buttons under each step
static void steps(float x, float w, bool ready = true) {
    if (g_page > P_files && button(tr(T_b_back), at(x + w - 390, 590, 150, 50), false)) go((Page)(g_page - 1));
    if (button(tr(T_b_next), at(x + w - 230, 590, 230, 50), true)) {
        if (!ready) { note(tr(iso_ok() ? T_b_need_out : T_b_need_iso)); return; }
        g_reached = std::max(g_reached, (int)g_page + 1);
        go((Page)(g_page + 1));
    }
    for (int i = 0; i <= P_build; ++i) fill(at(x + i * 22, 612, i == g_page ? 16.f : 8.f, 6), 3, i <= g_reached ? kGold : kLine, i == g_page ? 1 : .6f);
}
static void page_files(float x, float w) {
    title(tr(T_b_files), x);
    words(tr(T_b_tagline), at(x, 94, w, 26), 14, kSoft);
    const Rect d = at(x, 136, w, 214);
    const Act a = press(d);
    const bool ok = iso_ok();
    fill(d, 20, mix(kCard, kOver, a.hot), .92f);
    // a dashed edge that runs round
    ID2D1StrokeStyle *dash = nullptr;
    D2D1_STROKE_STYLE_PROPERTIES sp{};
    sp.dashStyle = D2D1_DASH_STYLE_DASH, sp.miterLimit = 10, sp.dashOffset = (float)std::fmod(g_now * (a.hover ? 6 : 1.5), 1000);
    if (SUCCEEDED(g_d2d->CreateStrokeStyle(&sp, nullptr, 0, &dash))) {
        g_brush->SetColor(color(ok ? kGreen : mix(kLine, kGold, .4f + .6f * a.hot)));
        const D2D1_ROUNDED_RECT rr{{d.x + 1, d.y + 1, d.x + d.w - 1, d.y + d.h - 1}, 20, 20};
        g_rt->DrawRoundedRectangle(&rr, g_brush, 2, dash);
        dash->Release();
    }
    const float cx = d.x + d.w / 2, cy = d.y + 78 + (ok ? 0 : 4 * (float)std::sin(g_now * 2));
    circle(cx, cy, 44, ok ? kGreen : kGold, .14f), circle(cx, cy, 34, mix(kSide, ok ? kGreen : kGold, .35f)), circle(cx, cy, 10, kSide), circle(cx, cy, 4, ok ? kGreen : kGold);
    const float turn = (float)g_now * (ok ? 1.6f : .5f);
    for (int i = 0; i < 2; ++i) line(cx + 14 * std::cos(turn + i * 3.14159f), cy + 14 * std::sin(turn + i * 3.14159f), cx + 29 * std::cos(turn + i * 3.14159f), cy + 29 * std::sin(turn + i * 3.14159f), kText, 3, .35f);
    words(ok ? g_set.iso.filename().wstring() : tr(T_b_iso), {d.x + 24, d.y + 134, d.w - 48, 30}, 18, ok ? kGreen : kText, 1, true);
    words(ok ? g_set.iso.parent_path().wstring() : tr(T_b_drop), {d.x + 24, d.y + 164, d.w - 48, 24}, 13, kSoft, 1);
    if (a.click) if (const fs::path p = pick(0); !p.empty()) g_set.iso = p, find_cover(p.parent_path());
    words(tr(T_b_output), at(x, 370, w, 24), 15, kText, 0, true);
    const Rect o = at(x, 400, w - 140, 46);
    fill(o, 12, kCard, .95f);
    words(g_set.out.empty() ? L"PPSA91988" : (g_set.out / L"PPSA91988").wstring(), at(x + 16, 400, w - 172, 46), 14, out_ok() ? kText : kSoft);
    if (button(tr(T_b_browse), at(x + w - 128, 400, 128, 46), false)) if (const fs::path p = pick(1); !p.empty()) g_set.out = p;
    words(tr(T_b_legal), at(x, 474, w, 60), 12, kSoft, 0, false, true);
    steps(x, w, iso_ok() && out_ok());
}
struct Pictures {  // made on a thread of its own, so the window never waits for them
    std::atomic<int> state{0};  // 0 working, 1 there, 2 failed
    Image square, wide;
};
static struct Preview {  // the cover as the console will show it
    fs::path of = L"?";
    std::shared_ptr<Pictures> made;
    ID2D1HwndRenderTarget *target = nullptr;
    ID2D1Bitmap *square = nullptr, *wide = nullptr;
} g_preview;
static ID2D1Bitmap *bitmap(const Image &i) {
    ID2D1Bitmap *b = nullptr;
    D2D1_BITMAP_PROPERTIES p{};
    p.pixelFormat = {DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE}, p.dpiX = p.dpiY = 96;
    g_rt->CreateBitmap({i.w, i.h}, i.px.data(), i.w * 4, &p, &b);
    return b;
}
static void preview() {
    if (g_preview.of != g_set.cover) {
        drop(g_preview.square), drop(g_preview.wide);
        g_preview.of = g_set.cover, g_preview.target = nullptr, g_preview.made = std::make_shared<Pictures>();
        const bool own = !g_set.cover.empty();
        std::thread([to = g_preview.made, own, file = own ? g_set.cover : kit() / L"title" / L"sce_sys" / L"icon0.png"] {
            try {
                const Image i = load_image(file);
                to->square = cover_icon(i, 260);
                if (own) to->wide = cover_wide(i, 464, 260);
                to->state = 1;
            } catch (...) { to->state = 2; }
        }).detach();
    }
    const int state = g_preview.made->state;
    if (state == 0) g_moving = true;
    if (state == 2 && !g_set.cover.empty()) note(no_image().text), g_set.cover.clear();
    if (state == 1 && g_preview.target != g_rt) {  // bitmaps belong to the window's target: made again with a new one
        drop(g_preview.square), drop(g_preview.wide);
        g_preview.target = g_rt, g_preview.square = bitmap(g_preview.made->square);
        if (g_preview.made->wide.w) g_preview.wide = bitmap(g_preview.made->wide);
    }
}
static void picture(ID2D1Bitmap *b, Rect r, float a) {
    if (!b) return;
    const D2D1_RECT_F to{r.x, r.y, r.x + r.w, r.y + r.h};
    g_rt->DrawBitmap(b, &to, a, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, nullptr);
}
static void page_cover(float x, float w) {
    title(tr(T_b_cover), x);
    words(tr(T_b_cover_info), at(x, 94, w, 40), 14, kSoft, 0, false, true);
    preview();
    const Rect c = at(x, 146, w, 306);
    const Act a = press(c);
    fill(c, 20, mix(kCard, kOver, a.hot), .92f);
    const float lift = 3 * a.hot;
    const bool own = g_preview.wide;  // the project's own art shows its icon alone
    const Rect icon = at(own ? x + 22 : x + (w - 260) / 2, 169 - lift, 260, 260), back = at(x + w - 22 - 420, 187 - lift, 420, 236);
    fill({icon.x - 4, icon.y + 4, icon.w + 8, icon.h + 6}, 14, {0, 0, 0}, .4f);
    if (own) fill({back.x - 4, back.y + 4, back.w + 8, back.h + 6}, 14, {0, 0, 0}, .4f);
    picture(g_preview.square, icon, 1), picture(g_preview.wide, back, 1);
    stroke(icon, 6, mix(kLine, kGold, a.hot), 1, 2);
    if (own) stroke(back, 6, mix(kLine, kGold, a.hot), 1, 2);
    if (a.click) if (const fs::path p = pick(2); !p.empty()) g_set.cover = p;
    const Rect n = at(x, 468, w - 290, 46);
    fill(n, 12, kCard, .95f);
    words(g_set.cover.empty() ? L"Project Altered Beast" : g_set.cover.filename().wstring(), at(x + 16, 468, w - 322, 46), 14, g_set.cover.empty() ? kSoft : kGreen);
    if (button(tr(T_b_browse), at(x + w - 278, 468, 133, 46), false)) if (const fs::path p = pick(2); !p.empty()) g_set.cover = p;
    if (button(tr(T_defaults), at(x + w - 133, 468, 133, 46), false, !g_set.cover.empty(), 13)) g_set.cover.clear();
    fill(at(x, 526, w - 290, 46), 12, kCard, .95f);
    const float mx0 = mx(x + 26, 0);  // a note
    circle(mx0 - 4, 555, 3.6f, kGold), circle(mx0 + 6, 552, 3.6f, kGold), line(mx0 - 1, 555, mx0 - 1, 541, kGold, 1.8f), line(mx0 + 9, 552, mx0 + 9, 538, kGold, 1.8f), line(mx0 - 1, 541, mx0 + 9, 538, kGold, 2.4f);
    words(g_set.music.empty() ? tr(T_b_music) : g_set.music.filename().wstring(), at(x + 48, 526, w - 354, 46), 14, g_set.music.empty() ? kSoft : kGreen);
    if (button(tr(T_b_browse), at(x + w - 278, 526, 133, 46), false)) if (const fs::path p = pick(3); !p.empty()) g_set.music = p, g_player.on = true;
    if (button(tr(T_defaults), at(x + w - 133, 526, 133, 46), false, !g_set.music.empty(), 13)) g_set.music.clear();
    steps(x, w);
}
struct Preset { int scale, upscaler, sharpen, aniso; bool fxaa, film_clean; };  // ps5/menu_ps5.cpp has the same; here as places in the lists
static constexpr Preset kPresets[] = {{2, 2, 50, 2, false, true}, {3, 2, 40, 3, false, true}, {5, 2, 30, 4, false, true}, {7, 2, 30, 4, true, true}};
static void page_graphics(float x, float w) {
    title(tr(T_graphics), x);
    // the preset fills the others in; when one of them is changed the preset is the player's own mix
    static int shown = -1;
    if (shown >= 0 && g_set.preset != shown && g_set.preset < 4) {
        const Preset &p = kPresets[g_set.preset];
        g_set.scale = p.scale, g_set.upscaler = p.upscaler, g_set.sharpen = p.sharpen, g_set.aniso = p.aniso, g_set.fxaa = p.fxaa, g_set.film_clean = p.film_clean;
    }
    g_set.preset = 4;
    for (int i = 0; i < 4; ++i) {
        const Preset &p = kPresets[i];
        if (g_set.scale == p.scale && g_set.upscaler == p.upscaler && g_set.sharpen == p.sharpen && g_set.aniso == p.aniso && g_set.fxaa == p.fxaa && g_set.film_clean == p.film_clean) g_set.preset = i;
    }
    shown = g_set.preset;
    choice(tr(T_preset), g_set.preset, {tr(T_p_performance), tr(T_p_balanced), tr(T_p_quality), tr(T_p_ultra), tr(T_p_custom)}, x, 108, w);
    float y = 114;  // the preset, then nine rows
    choice(tr(T_resolution), g_set.scale, {L"1x", L"2x", L"3x  ~1080p", L"4x", L"5x", L"6x  ~4K", L"7x", L"8x"}, x, y += 45, w);
    choice(tr(T_upscaler), g_set.upscaler, {tr(T_off), L"CAS", L"FSR 1"}, x, y += 45, w);
    slider(T_sharpen, g_set.sharpen, 0, 100, 5, L"", x, y += 45, w);
    choice(tr(T_aniso), g_set.aniso, {tr(T_off), L"2x", L"4x", L"8x", L"16x"}, x, y += 45, w);
    toggle(T_fxaa, g_set.fxaa, x, y += 45, w);
    toggle(T_film_clean, g_set.film_clean, x, y += 45, w);
    choice(tr(T_framegen), g_set.framegen, {tr(T_off), L"60 fps", L"120 fps"}, x, y += 45, w);
    toggle(T_output120, g_set.output120, x, y += 45, w);
    choice(tr(T_vsync), g_set.present, {tr(T_vsync_on), tr(T_vsync_low), tr(T_vsync_off)}, x, y += 45, w);
    steps(x, w);
}
static void page_picture(float x, float w) {
    title(tr(T_picture), x);
    choice(tr(T_aspect), g_set.aspect, {L"4:3", L"16:9", L"16:10", L"21:9", L"32:9"}, x, 108, w);
    toggle(T_aspect_fill, g_set.fill, x, 156, w);
    toggle(T_film_wide, g_set.film_wide, x, 204, w);
    toggle(T_smooth_2d, g_set.smooth, x, 252, w);
    slider(T_brightness, g_set.brightness, 5, 100, 5, L"", x, 300, w);
    slider(T_contrast, g_set.contrast, 5, 100, 5, L"", x, 348, w);
    slider(T_saturation, g_set.saturation, 5, 100, 5, L"", x, 396, w);
    // the picture on the screen it is for: bars, or the whole of a wider one
    static constexpr float kAspects[] = {4.f / 3, 16.f / 9, 1.6f, 64.f / 27, 32.f / 9};
    const float shape = ease(2, kAspects[g_set.aspect], 9), screen = ease(3, g_set.fill ? kAspects[g_set.aspect] : 16.f / 9, 9);
    const float sh = 96, sw = sh * screen, pw = shape > screen ? sw : sh * shape, ph = shape > screen ? sw / shape : sh;
    const float cx = mx(x + w / 2, 0), cy = 502, k = std::min(1.f, (w - 40) / sw);
    stroke({cx - sw * k / 2 - 5, cy - sh * k / 2 - 5, sw * k + 10, sh * k + 10}, 8, kLine, 1, 2);
    fill({cx - pw * k / 2, cy - ph * k / 2, pw * k, ph * k}, 3, kGold, .16f);
    moon(cx, cy, 22 * k, 1);
    if (g_set.fill) words(tr(T_fill_note), at(x, 566, w, 20), 13, kSoft, 1);
    steps(x, w);
}
static std::wstring pad_name(int i) {
    static const int keys[] = {T_cross, T_circle, T_square, T_triangle};
    static const int ways[] = {T_up, T_down, T_left, T_right};
    static const wchar_t *const names[] = {L"L1", L"R1", L"L2", L"R2", L"L3", L"R3"};
    static const wchar_t *const signs[] = {L"\u2715  ", L"\u25CB  ", L"\u25A1  ", L"\u25B3  "};
    if (i < 4) return signs[i] + std::wstring(tr(keys[i]));
    if (i < 10) return names[i - 4];
    return i < 14 ? tr(ways[i - 10]) : i == 14 ? L"Touchpad" : L"Options";
}
static void page_controls(float x, float w) {
    title(tr(T_controls), x);
    const float g = 16, cw = (w - g) / 2;
    words(L"PS2  \u2192  PS5", at(x + w - 200, 34, 200, 44), 15, kSoft, 2, true);
    std::vector<std::wstring> all;
    for (int i = 0; i < 16; ++i) all.push_back(pad_name(i));
    static int before[16];
    static bool known = false;
    if (known) for (int i = 0; i < 16; ++i)  // a button chosen twice: the other one takes the old one, so none is lost
        if (g_set.pad[i] != before[i]) for (int k = 0; k < 16; ++k) if (k != i && g_set.pad[k] == g_set.pad[i]) { g_set.pad[k] = before[i]; break; }
    std::copy(g_set.pad, g_set.pad + 16, before), known = true;
    for (int i = 0; i < 16; ++i) choice(i == 14 ? L"Select" : i == 15 ? L"Start" : all[i], g_set.pad[i], all, x + (i / 8) * (cw + g), 104 + (i % 8) * 46.f, cw);
    choice(tr(T_menu_combo), g_set.combo, {L"L3 + R3", L"L1 + R1 + L3", L"L1 + R1 + R3", L"L1 + R1 + Touchpad", L"L2 + R2 + Touchpad", L"Touchpad + Options"}, x, 482, w);
    bool same = true;
    for (int i = 0; i < 16; ++i) same &= g_set.pad[i] == i;
    if (button(tr(T_defaults), at(x + 160, 590, 190, 50), false, !same || g_set.combo, 13)) { for (int i = 0; i < 16; ++i) g_set.pad[i] = before[i] = i; g_set.combo = 0; }
    steps(x, w);
}
static void page_camera(float x, float w) {
    title(tr(T_camera), x);
    slider(T_cam_speed, g_set.cam_speed, 25, 200, 5, L"%", x, 108, w);
    toggle(T_invert_v, g_set.invert_v, x, 158, w);
    toggle(T_invert_h, g_set.invert_h, x, 208, w);
    slider(T_dead_zone, g_set.dead_zone, 0, 40, 2, L"%", x, 258, w);
    toggle(T_vibration, g_set.vibration, x, 308, w);
    // a stick that shows what the settings do
    const float cx = x + w / 2, cy = 462, t = (float)g_now * 1.4f, sx = std::sin(t), sy = std::sin(t * 1.7f), gain = std::min(1.f, g_set.cam_speed / 100.f);
    for (const float side : {-1.f, 1.f}) stroke({cx + side * 120 - 66, cy - 66, 132, 132}, 66, kLine, 1, 2);
    line(cx - 26, cy, cx + 26, cy, kSoft, 2), line(cx + 26, cy, cx + 17, cy - 7, kSoft, 2), line(cx + 26, cy, cx + 17, cy + 7, kSoft, 2);
    circle(cx - 120, cy, 66.f * g_set.dead_zone / 100, kRed, .25f);
    circle(cx - 120 + sx * 44, cy + sy * 44, 17, kSoft);
    circle(cx + 120 + sx * 44 * gain * (g_set.invert_h ? -1 : 1), cy + sy * 44 * gain * (g_set.invert_v ? -1 : 1), 17, kGold);
    steps(x, w);
}
static void page_general(float x, float w) {
    title(tr(T_general), x);
    choice(tr(T_b_game_language), g_set.language, {L"English", L"Fran\u00E7ais", L"Espa\u00F1ol", L"Deutsch", L"Italiano"}, x, 108, w);
    slider(T_volume, g_set.volume, 0, 100, 5, L"%", x, 158, w);
    toggle(T_b_start_menu, g_set.show, x, 208, w);
    steps(x, w);
}
static void page_build(float x, float w) {
    title(tr(T_b_build), x);
    const bool busy = g_busy;
    const int result = g_result;
    std::wstring error;
    {
        std::lock_guard<std::mutex> hold(g_lock);
        for (std::size_t end; (end = g_pending.find(L"\r\n")) != std::wstring::npos; g_pending.erase(0, end + 2)) g_lines.push_back(g_pending.substr(0, end));
        error = g_error;
    }
    if (g_lines.size() > 500) g_lines.erase(g_lines.begin(), g_lines.end() - 400);
    g_shown += ((float)g_percent - g_shown) * (1 - std::exp(-5 * g_dt));
    const float cx = mx(x + 150, 0), cy = 250, rad = 104;
    // the ring
    const Col rc = result == 1 ? kGreen : result == 2 ? kRed : kGold;
    const float part = busy || result ? g_shown / 100 : 0;
    for (int i = 0; i < 120; ++i) {
        const float t0 = i / 120.f, a0 = (t0 - .25f) * 6.28319f, a1 = (t0 + .0075f - .25f) * 6.28319f;
        const bool on = t0 < part;
        const float wave = busy && on ? 3 * std::max(0.f, (float)std::sin(g_now * 4 - i * .16f)) : 0;
        line(cx + rad * std::cos(a0), cy + rad * std::sin(a0), cx + rad * std::cos(a1), cy + rad * std::sin(a1), on ? rc : kLine, on ? 9 + wave : 6);
    }
    if (!busy && !result) moon(cx, cy, 62, 1);
    else words(result == 1 ? L"\u2713" : result == 2 ? L"!" : std::to_wstring((int)(g_shown + .5f)) + L"%", {cx - 90, cy - 45, 180, 90}, 46, rc, 1, true);
    // the steps
    static const int stages[] = {T_b_checking, T_b_translating, T_b_compiling, T_b_linking, T_b_copying};
    for (int i = 0; i < 5; ++i) {
        const float y = 136 + i * 46.f;
        const int s = g_stage;
        const bool done = result == 1 || i + 1 < s, now = busy && i + 1 == s;
        if (i < 4) line(mx(x + 330, 0), y + 30, mx(x + 330, 0), y + 56, done ? kGold : kLine, 2);
        if (now) circle(mx(x + 330, 0), y + 20, 13 + 2 * (float)std::sin(g_now * 5), kGold, .25f);
        circle(mx(x + 330, 0), y + 20, 9, done || now ? kGold : kLine);
        words(done ? L"\u2713" : std::to_wstring(i + 1), {mx(x + 330, 0) - 12, y + 8, 24, 24}, 11, done || now ? kDark : kSoft, 1, true);
        words(tr(stages[i]), at(x + 356, y, w - 356, 40), 15, now ? kGold : done ? kText : kSoft, 0, now);
    }
    // the log's end; before the start, what is about to be done
    const Rect l = at(x, 392, w, 176);
    fill(l, 14, kSide, .92f);
    if (!busy && !result) {
        words(tr(T_b_iso), {l.x + 24, l.y + 20, l.w - 48, 22}, 13, kSoft);
        words(iso_ok() ? g_set.iso.wstring() : tr(T_b_need_iso), {l.x + 24, l.y + 44, l.w - 48, 28}, 16, iso_ok() ? kText : kRed, 0, true);
        words(tr(T_b_output), {l.x + 24, l.y + 92, l.w - 48, 22}, 13, kSoft);
        words(out_ok() ? (g_set.out / L"PPSA91988").wstring() : tr(T_b_need_out), {l.x + 24, l.y + 116, l.w - 48, 28}, 16, out_ok() ? kText : kRed, 0, true);
    }
    if (result) words(result == 1 ? tr(T_b_ready) : tr(T_b_failed), {l.x + 18, l.y + 12, l.w - 36, 26}, 17, rc, 0, true);
    else if (busy) {
        const int seconds = (int)(g_now - g_began);
        wchar_t clock[32];
        swprintf(clock, 32, L"   %d:%02d", seconds / 60, seconds % 60);
        words(tr(T_b_working) + std::wstring(clock), {l.x + 18, l.y + 12, l.w - 36, 26}, 15, kGold, 0, true);
    }
    if (result == 2 && !error.empty()) words(error, {l.x + 18, l.y + 44, l.w - 36, 120}, 14, kText, 0, false, true);
    else if (result == 1) words(tr(T_b_step4), {l.x + 18, l.y + 44, l.w - 36, 60}, 14, kText, 0, false, true);
    else if (busy) {
        const std::size_t n = std::min<std::size_t>(g_lines.size(), 6);
        const int was = g_lang;
        g_lang = 0;  // the log is English and reads from the left
        for (std::size_t i = 0; i < n; ++i) words(g_lines[g_lines.size() - n + i], {l.x + 18, l.y + 44 + i * 20.f, l.w - 36, 20}, 12, kSoft);
        g_lang = was;
    }
    if (busy) {
        if (button(tr(T_b_cancel), at(x + w - 200, 590, 200, 50), false)) g_cancel = true, TerminateJobObject(g_job, 1);
    } else {
        if (button(tr(T_b_create), at(x + w - 330, 590, 330, 50), true)) start_build();
        if (!result && button(tr(T_b_back), at(x + w - 500, 590, 150, 50), false)) go(P_general);
        if (result == 1 && button(tr(T_b_open_folder), at(x, 590, 200, 50), false)) ShellExecuteW(g_main, L"open", g_made.parent_path().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        if (result == 1 && button(tr(T_b_tutorial), at(x + 212, 590, 130, 50), false)) go(P_tutorial);
    }
}
static void page_tutorial(float x, float w) {
    title(tr(T_b_tutorial), x);
    static const int steps[] = {T_b_step1, T_b_step2, T_b_step3, T_b_step4, T_b_step5, T_b_step6};
    for (int i = 0; i < 6; ++i) {
        const float in = std::clamp(g_page_in * 2.2f - i * .2f, 0.f, 1.f), y = 104 + i * 79.f + (1 - in) * 26;
        const Rect r = at(x, y, w, 70);
        const bool over = r.has(g_mx, g_my) && !g_open_list;
        const float hot = ease(90000 + i, over ? 1.f : 0.f);
        fill(r, 14, mix(kCard, kOver, hot), .95f * in);
        circle(mx(x + 38, 0), y + 35, 18 + 2 * hot, kGold, in);
        words(std::to_wstring(i + 1), {mx(x + 38, 0) - 18, y + 17, 36, 36}, 17, kDark, 1, true, false, in);
        words(tr(steps[i]), at(x + 76, y + 5, w - 96, 60), 14, kText, 0, false, true, in, true);
    }
    words(tr(T_b_legal), at(x, 590, w - 230, 60), 12, kSoft, 0, false, true);
    if (button(L"ShadowMountPlus", at(x + w - 200, 590, 200, 46), false, true, 14)) ShellExecuteW(g_main, L"open", L"https://github.com/drakmor/shadowMountPlus", nullptr, nullptr, SW_SHOWNORMAL);
}
static void draw_list() {  // an open drop-down, over everything
    if (!g_open_list || !g_list.value) { g_open_list = 0; return; }
    const float row = 32, h = std::min(row * g_list.items.size() + 12, 500.f);
    Rect r{g_list.r.x, g_list.r.y + g_list.r.h + 6, g_list.r.w, h};
    if (r.y + h > kH - 8) r.y = g_list.r.y - h - 6;
    fill({r.x - 2, r.y - 1, r.w + 4, r.h + 6}, 14, {0, 0, 0}, .35f);
    fill(r, 12, kOver), stroke(r, 12, kLine);
    for (std::size_t i = 0; i < g_list.items.size(); ++i) {
        const Rect e{r.x + 6, r.y + 6 + i * row, r.w - 12, row};
        const bool over = e.has(g_mx, g_my), on = (int)i == *g_list.value;
        if (over) g_hot = true, fill(e, 8, kGold, .18f);
        words(g_list.items[i], {e.x + 10, e.y, e.w - 20, row}, 14, on ? kGold : kText, 0, on);
        if (over && g_click) *g_list.value = (int)i, g_open_list = 0;
    }
    if (g_click) g_open_list = 0;
}
static bool target() {
    if (g_rt) return true;
    RECT c;
    GetClientRect(g_main, &c);
    D2D1_RENDER_TARGET_PROPERTIES p{};
    p.dpiX = p.dpiY = 96;
    D2D1_HWND_RENDER_TARGET_PROPERTIES hp{};
    hp.hwnd = g_main, hp.pixelSize = {(UINT32)c.right, (UINT32)c.bottom};
    if (FAILED(g_d2d->CreateHwndRenderTarget(&p, &hp, &g_rt))) return false;
    const D2D1_COLOR_F white{1, 1, 1, 1};
    if (FAILED(g_rt->CreateSolidColorBrush(&white, nullptr, &g_brush))) { drop(g_rt); return false; }
    g_rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    return true;
}
static void frame() {
    static LARGE_INTEGER f, last;
    if (!f.QuadPart) QueryPerformanceFrequency(&f), QueryPerformanceCounter(&last);
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    g_dt = std::min(.05f, (float)(t.QuadPart - last.QuadPart) / f.QuadPart), last = t, g_now += g_dt;
    if (!target()) return;
    g_next = 0, g_hot = false, g_list.value = nullptr;
    if (g_page_in < 1) g_page_in = std::min(1.f, g_page_in + g_dt * 3.2f);
    g_rt->BeginDraw();
    const D2D1_MATRIX_3X2_F scale{{{g_dpi, 0, 0, g_dpi, 0, 0}}};
    g_rt->SetTransform(&scale);
    scenery();
    const float e = 1 - (1 - g_page_in) * (1 - g_page_in) * (1 - g_page_in), slide = (1 - e) * 46 * g_page_step, x = kSideW + 40 + slide, w = kW - kSideW - 80;
    const Page now = g_page;  // one page in one frame: a click that turns the page must not press the next page's button too
    if (now == P_files) page_files(x, w);
    if (now == P_cover) page_cover(x, w);
    if (now == P_graphics) page_graphics(x, w);
    if (now == P_picture) page_picture(x, w);
    if (now == P_controls) page_controls(x, w);
    if (now == P_camera) page_camera(x, w);
    if (now == P_general) page_general(x, w);
    if (now == P_build) page_build(x, w);
    if (now == P_tutorial) page_tutorial(x, w);
    if (e < 1) fill(at(kSideW, 0, kW - kSideW, kH), 0, kBack, 1 - e);
    sidebar();
    if (g_note_until > g_now) {
        const float a = (float)std::min(1., (g_note_until - g_now) * 3);
        const Rect r = at(kSideW + 160, 660, 500, 42);
        fill(r, 21, kGold, a), words(g_note, {r.x + 16, r.y, r.w - 32, r.h}, 14, kDark, 1, true, false, a);
    }
    draw_list();
    if (g_rt->EndDraw() == (HRESULT)D2DERR_RECREATE_TARGET) drop(g_preview.square), drop(g_preview.wide), g_preview.target = nullptr, drop(g_brush), drop(g_rt);
    if (g_release) g_drag = 0;
    if (g_focus > g_next) g_focus = 1;
    if (g_focus < 0) g_focus = g_next;
    g_click = g_release = g_enter = false, g_key = 0;
}
static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM b) {
    switch (m) {
    case WM_MOUSEMOVE: {
        g_mx = GET_X_LPARAM(b) / g_dpi, g_my = GET_Y_LPARAM(b) / g_dpi;
        TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, w, 0};
        TrackMouseEvent(&t);
        return 0;
    }
    case WM_MOUSELEAVE: if (!g_drag) g_mx = g_my = -1; return 0;
    case WM_LBUTTONDOWN: g_mx = GET_X_LPARAM(b) / g_dpi, g_my = GET_Y_LPARAM(b) / g_dpi, g_down = g_click = true, g_focus = 0; SetCapture(w); return 0;
    case WM_LBUTTONUP: g_down = false, g_release = true; ReleaseCapture(); return 0;
    case WM_KEYDOWN:
        if (a == VK_TAB) g_focus += GetKeyState(VK_SHIFT) < 0 ? -1 : 1;
        if (a == VK_RETURN || a == VK_SPACE) g_enter = true;
        if (a == VK_LEFT || a == VK_RIGHT) g_key = (a == VK_RIGHT) != kLangRtl[g_lang] ? 1 : -1;
        if (a == VK_ESCAPE) g_open_list = 0;
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(b) == HTCLIENT) { SetCursor(LoadCursorW(nullptr, g_hot ? IDC_HAND : IDC_ARROW)); return TRUE; }
        break;
    case WM_DROPFILES: {
        wchar_t p[32768];
        std::error_code e;
        if (DragQueryFileW((HDROP)a, 0, p, 32768)) {
            std::wstring kind = fs::path(p).extension().wstring();
            for (wchar_t &c : kind) c = towlower(c);
            const bool picture = kind == L".png" || kind == L".jpg" || kind == L".jpeg" || kind == L".bmp";
            const bool sound = kind == L".mp3" || kind == L".wav";
            (picture ? g_set.cover : sound ? g_set.music : fs::is_directory(p, e) ? g_set.out : g_set.iso) = p;
            if (!picture && !sound) find_cover(g_set.iso.parent_path()), go(P_files);
            else if (g_reached >= P_cover) go(P_cover);
        }
        DragFinish((HDROP)a);
        return 0;
    }
    case WM_DPICHANGED: {
        g_dpi = LOWORD(a) / 96.f;
        const RECT *r = (const RECT *)b;
        SetWindowPos(w, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_SIZE: if (g_rt && a != SIZE_MINIMIZED) { const D2D1_SIZE_U s{LOWORD(b), HIWORD(b)}; g_rt->Resize(&s); } return 0;
    case WM_ERASEBKGND: return 1;
    case WM_CLOSE:
        if (g_busy) {
            if (MessageBoxW(w, (std::wstring(tr(T_b_cancel)) + L"?").c_str(), L"Project Altered Beast", MB_YESNO | MB_ICONQUESTION) != IDYES) return 0;
            g_cancel = true;
            TerminateJobObject(g_job, 1);
        }
        if (g_worker.joinable()) g_worker.join();
        DestroyWindow(w);
        return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(w, m, a, b);
}
static int system_language() {
    ULONG count = 0, size = 0;
    std::wstring names;
    if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, nullptr, &size) && size) {
        names.resize(size);
        GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, names.data(), &size);
    }
    for (const wchar_t *n = names.c_str(); *n; n += std::wcslen(n) + 1)  // the player's list, the first one this program has
        for (int i = 0; i < kLangCount; ++i)
            if (!std::wcsncmp(n, kLangCodes[i], 2)) return i;
    return 0;
}

// If the program itself fails: where, in a file and in a box, so that it can be reported
static LONG WINAPI on_crash(EXCEPTION_POINTERS *e) {
    static wchar_t text[1200], name[MAX_PATH], folder[MAX_PATH];
    HMODULE m = nullptr;
    void *at = e->ExceptionRecord->ExceptionAddress;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)at, &m);
    GetModuleFileNameW(m, name, MAX_PATH);
    int n = swprintf(text, 1200, L"Project Altered Beast - PS5 Builder stopped.\r\ncode %08lx at %ls + %llx, page %d\r\n", e->ExceptionRecord->ExceptionCode, name, (unsigned long long)((char *)at - (char *)m), (int)g_page);
    void *stack[24];
    const char *self = (const char *)GetModuleHandleW(nullptr);
    const USHORT count = CaptureStackBackTrace(0, 24, stack, nullptr);
    for (USHORT i = 0; i < count && n < 1000; ++i) n += swprintf(text + n, 1200 - n, L"%llx ", (unsigned long long)((const char *)stack[i] - self));
    GetEnvironmentVariableW(L"LOCALAPPDATA", folder, MAX_PATH - 60);
    wcscat(folder, L"\\ProjectAlteredBeast-PS5-Builder"), CreateDirectoryW(folder, nullptr), wcscat(folder, L"\\crash.txt");
    const HANDLE f = CreateFileW(folder, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    DWORD written;
    if (f != INVALID_HANDLE_VALUE) WriteFile(f, text, n * 2, &written, nullptr), CloseHandle(f);
    MessageBoxW(nullptr, text, L"Project Altered Beast", MB_ICONERROR);
    TerminateProcess(GetCurrentProcess(), 3);
    return EXCEPTION_EXECUTE_HANDLER;
}
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    SetUnhandledExceptionFilter(on_crash);
    std::set_terminate([] { RaiseException(0xE0AB0001, EXCEPTION_NONCONTINUABLE, 0, nullptr); });
    g_lang = system_language();
    g_job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
    limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(g_job, JobObjectExtendedLimitInformation, &limit, sizeof limit);
    PWSTR local = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) {
        std::error_code error;
        const fs::path folder = fs::path(local) / L"ProjectAlteredBeast-PS5-Builder";
        fs::create_directories(folder, error);
        g_log = _wfopen((folder / L"last-build.log").c_str(), L"wb");
        CoTaskMemFree(local);
    }
    int argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argc >= 4 && !std::wcscmp(argv[1], L"--build")) {  // --build <iso> <folder> [--no-widescreen]: without a window
        g_console = true, g_lang = 0;
        Settings s;
        s.iso = argv[2], s.out = argv[3];
        for (int i = 4; i < argc; ++i) if (!std::wcscmp(argv[i], L"--no-widescreen")) s.aspect = 0; else if (!std::wcscmp(argv[i], L"--objects") && i + 1 < argc) s.objects = argv[i + 1]; else if (!std::wcscmp(argv[i], L"--cover") && i + 1 < argc) s.cover = argv[i + 1]; else if (!std::wcscmp(argv[i], L"--music") && i + 1 < argc) s.music = argv[i + 1];
        try { build(s); return 0; }
        catch (const Fail &f) { say(L"ERROR: " + f.text); }
        catch (const std::exception &e) { say(L"ERROR: " + wide(e.what())); }
        return 1;
    }
    for (int i = 1; i + 1 < argc; ++i) {  // for the pictures in the README: --language xx --page n --iso file --out folder
        if (!std::wcscmp(argv[i], L"--language")) for (int l = 0; l < kLangCount; ++l) if (!std::wcscmp(argv[i + 1], kLangCodes[l])) g_lang = l;
        if (!std::wcscmp(argv[i], L"--page")) g_page = (Page)std::clamp(_wtoi(argv[i + 1]), 0, P_count - 1), g_reached = g_page == P_tutorial ? P_files : g_page;
        if (!std::wcscmp(argv[i], L"--iso")) g_set.iso = argv[i + 1];
        if (!std::wcscmp(argv[i], L"--out")) g_set.out = argv[i + 1];
        if (!std::wcscmp(argv[i], L"--cover")) g_set.cover = argv[i + 1];
        if (!std::wcscmp(argv[i], L"--music")) g_set.music = argv[i + 1];
    }
    find_cover(kit().parent_path());
    find_cover(g_set.iso.parent_path());
    // in the window the lists' places are kept, not the values
    g_set.scale = 3, g_set.aniso = 3, g_set.framegen = 1, g_set.language = 0;
    static const wchar_t *const game[] = {L"en", L"fr", L"es", L"de", L"it"};
    wchar_t locale[LOCALE_NAME_MAX_LENGTH] = {};
    GetUserDefaultLocaleName(locale, LOCALE_NAME_MAX_LENGTH);
    for (int i = 0; i < 5; ++i) if (!std::wcscmp(kLangCodes[g_lang], game[i]) || (i == 4 && !std::wcsncmp(locale, L"it", 2))) g_set.language = i;

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory), nullptr, reinterpret_cast<void **>(&g_d2d))) ||
        FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown **>(&g_dw)))) return 1;
    HDC screen = GetDC(nullptr);
    g_dpi = GetDeviceCaps(screen, LOGPIXELSX) / 96.f;
    ReleaseDC(nullptr, screen);
    RECT area{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
    if (area.bottom - area.top > 200) g_dpi = std::min({g_dpi, (area.bottom - area.top - 50) / kH, (area.right - area.left - 20) / kW});  // small screens: the whole window fits
    WNDCLASSEXW wc{sizeof wc};
    wc.lpfnWndProc = proc, wc.hInstance = instance, wc.lpszClassName = L"ProjectAlteredBeast";
    wc.hIcon = wc.hIconSm = LoadIconW(instance, MAKEINTRESOURCEW(1));
    RegisterClassExW(&wc);
    RECT r{0, 0, (LONG)std::lround(kW * g_dpi), (LONG)std::lround(kH * g_dpi)};
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    AdjustWindowRect(&r, style, FALSE);
    const int ww = r.right - r.left, wh = r.bottom - r.top;
    g_main = CreateWindowExW(WS_EX_ACCEPTFILES, wc.lpszClassName, L"Project Altered Beast - PS5 Builder", style, area.left + std::max(0L, (area.right - area.left - ww) / 2),
                             area.top + std::max(0L, (area.bottom - area.top - wh) / 2), ww, wh, nullptr, nullptr, instance, nullptr);
    BOOL dark = TRUE;
    DwmSetWindowAttribute(g_main, 20, &dark, sizeof dark);
    ShowWindow(g_main, SW_SHOW);
    for (;;) {
        for (MSG msg; PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE);) {
            if (msg.message == WM_QUIT) ExitProcess(0);
            TranslateMessage(&msg), DispatchMessageW(&msg);
        }
        if (IsIconic(g_main)) { MsgWaitForMultipleObjects(0, nullptr, FALSE, 200, QS_ALLINPUT); continue; }
        music();
        frame();  // waits for the screen's refresh by itself
        if (GetForegroundWindow() != g_main) MsgWaitForMultipleObjects(0, nullptr, FALSE, 50, QS_ALLINPUT);  // in the background: twenty a second, the compilers need the processor
    }
}
