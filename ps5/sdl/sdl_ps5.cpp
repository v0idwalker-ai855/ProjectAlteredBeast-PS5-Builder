// The part of SDL2's interface that host/window.cpp uses, on the PS5's own controller and sound calls.
// GPL-3.0-or-later. The picture does not come through here: PCSX2's Vulkan renderer owns the screen.
// ABI of scePad/sceAudioOut/sceUserService as published by ps5-payload-dev/SDL (zlib) and TheSimpsonsGame-PS5-Builder.
#include <SDL2/SDL.h>
#include <SDL2/SDL_syswm.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {
struct Touch { std::uint16_t x, y; std::uint8_t finger, pad[3]; };
struct PadData {
    std::uint32_t buttons;
    std::uint8_t lx, ly, rx, ry, l2, r2;
    std::uint16_t padding;
    float orientation[4], angular[3], accel[3];
    struct { std::uint8_t fingers, pad[3]; std::uint32_t reserved; Touch touch[2]; } touch;
    std::uint8_t connected;
    std::uint64_t timestamp;
    std::uint8_t extension[16], count, unknown[15];
};
static_assert(offsetof(PadData, connected) == 76 && sizeof(PadData) == 120);
struct Vibration { std::uint8_t large, small; };
}
extern "C" {
int scePadInit(void);
int scePadOpen(int user, int type, int index, void *parameter);
int scePadGetHandle(int user, int type, int index);
int scePadReadState(int handle, PadData *state);
int scePadSetVibrationMode(int handle, int mode);
int scePadSetVibration(int handle, const Vibration *v);
int scePadClose(int handle);
int sceUserServiceInitialize(void *parameter);
int sceUserServiceGetLoginUserIdList(int ids[4]);
int sceUserServiceGetInitialUser(int *id);
std::int32_t sceAudioOutInit(void);
std::int32_t sceAudioOutOpen(std::int32_t user, std::int32_t type, std::int32_t index, std::uint32_t samples, std::uint32_t rate, std::uint32_t format);
std::int32_t sceAudioOutOutput(std::int32_t handle, const void *samples);
std::int32_t sceAudioOutClose(std::int32_t handle);
}

struct _SDL_Joystick { int slot; };
struct _SDL_GameController { _SDL_Joystick joystick; };
struct SDL_Window { int unused; };

namespace {
constexpr int kPads = 4;
struct Slot {
    int user = -1, handle = -1;
    bool connected = false;
    SDL_JoystickID instance = -1;
    PadData state{};  // as the events told it
    PadData live{};   // as last read, by either thread (g_live_lock)
    SDL_GameController controller{};
};
Slot g_slots[kPads];
std::deque<SDL_Event> g_events;
SDL_Window g_the_window;
SDL_JoystickID g_next_instance = 1;
Uint32 g_next_look = 0;
std::string g_error;
Uint8 g_keyboard[SDL_NUM_SCANCODES];
const auto g_start = std::chrono::steady_clock::now();

int fail(const char *text) { g_error = text; return -1; }

const std::uint32_t kButtons[SDL_CONTROLLER_BUTTON_MAX] = {
    0x4000,    // A: cross
    0x2000,    // B: circle
    0x8000,    // X: square
    0x1000,    // Y: triangle
    0x100000,  // back: touchpad (the console keeps Create for itself)
    0,         // guide: the system's
    0x0008,    // start: Options
    0x0002, 0x0004, 0x0400, 0x0800,  // L3 R3 L1 R1
    0x0010, 0x0040, 0x0080, 0x0020,  // up down left right
};

void forget(Slot &s) {
    if (s.handle >= 0) scePadClose(s.handle);
    if (s.connected) {
        SDL_Event e{};
        e.type = SDL_CONTROLLERDEVICEREMOVED;
        e.cdevice.which = s.instance;
        g_events.push_back(e);
    }
    s = Slot{};
}

void look_for_pads() {
    int ids[4] = {-1, -1, -1, -1};
    if (sceUserServiceGetLoginUserIdList(ids) != 0) return;
    bool any = false;
    for (int id : ids) any = any || id >= 0;
    if (!any) sceUserServiceGetInitialUser(&ids[0]);
    for (Slot &s : g_slots)
        if (s.user >= 0 && std::find(std::begin(ids), std::end(ids), s.user) == std::end(ids)) forget(s);
    for (int id : ids) {
        if (id < 0) continue;
        Slot *mine = nullptr;
        for (Slot &s : g_slots) if (s.user == id) mine = &s;
        for (Slot &s : g_slots) if (!mine && s.user < 0) { mine = &s; s.user = id; }
        if (!mine || mine->handle >= 0) continue;
        int h = scePadOpen(id, 0, 0, nullptr);
        if (static_cast<std::uint32_t>(h) == 0x80920004u) h = scePadGetHandle(id, 0, 0);
        if (h >= 0) mine->handle = h;
    }
}

std::mutex g_live_lock;

void read_pads() {
    const Uint32 now = SDL_GetTicks();
    if (static_cast<Sint32>(now - g_next_look) >= 0) {
        g_next_look = now + 1000;
        look_for_pads();
    }
    for (int i = 0; i < kPads; ++i) {
        Slot &s = g_slots[i];
        if (s.handle < 0) continue;
        PadData d{};
        const bool ok = scePadReadState(s.handle, &d) == 0 && d.connected;
        if (!ok) {
            if (s.connected) {
                const int user = s.user, handle = s.handle;
                s.handle = -1;  // stays open: the pad may only be asleep
                forget(s);
                s.user = user, s.handle = handle;
            }
            continue;
        }
        if (!s.connected) {
            s.connected = true;
            s.instance = g_next_instance++;
            s.controller.joystick.slot = i;
            scePadSetVibrationMode(s.handle, 2);  // the two ordinary motors
            s.state = PadData{};
            s.state.lx = s.state.ly = s.state.rx = s.state.ry = 128;
            s.live = s.state;
            SDL_Event e{};
            e.type = SDL_CONTROLLERDEVICEADDED;
            e.cdevice.which = i;
            g_events.push_back(e);
        }
        if (d.buttons & 0x80000000u) d.buttons = 0, d.lx = d.ly = d.rx = d.ry = 128, d.l2 = d.r2 = 0;  // the system has the pad (its menu is open)
        for (int b = 0; b < SDL_CONTROLLER_BUTTON_MAX; ++b) {
            if (!kButtons[b] || !((d.buttons ^ s.state.buttons) & kButtons[b])) continue;
            const bool down = d.buttons & kButtons[b];
            SDL_Event e{};
            e.type = down ? SDL_CONTROLLERBUTTONDOWN : SDL_CONTROLLERBUTTONUP;
            e.cbutton.which = s.instance;
            e.cbutton.button = static_cast<Uint8>(b);
            e.cbutton.state = down ? SDL_PRESSED : SDL_RELEASED;
            g_events.push_back(e);
        }
        const PadData before = s.state;
        s.state = d;
        {
            const std::lock_guard<std::mutex> lock(g_live_lock);
            s.live = d;
        }
        const auto moved = [&](Uint8 was, Uint8 is, int axis) {
            if (was == is) return;
            SDL_Event e{};
            e.type = SDL_CONTROLLERAXISMOTION;
            e.caxis.which = s.instance;
            e.caxis.axis = static_cast<Uint8>(axis);
            e.caxis.value = SDL_GameControllerGetAxis(&s.controller, static_cast<SDL_GameControllerAxis>(axis));
            g_events.push_back(e);
        };
        moved(before.lx, d.lx, SDL_CONTROLLER_AXIS_LEFTX);
        moved(before.ly, d.ly, SDL_CONTROLLER_AXIS_LEFTY);
        moved(before.rx, d.rx, SDL_CONTROLLER_AXIS_RIGHTX);
        moved(before.ry, d.ry, SDL_CONTROLLER_AXIS_RIGHTY);
        moved(before.l2, d.l2, SDL_CONTROLLER_AXIS_TRIGGERLEFT);
        moved(before.r2, d.r2, SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
    }
}

Slot *nth(int device) { return device >= 0 && device < kPads && g_slots[device].connected ? &g_slots[device] : nullptr; }

// Sound: one stereo 48 kHz port. sceAudioOutOutput waits until the last block is taken, which sets the thread's pace.
constexpr int kBlock = 256;
struct Sound {
    std::int32_t port = -1;
    SDL_AudioSpec spec{};
    std::thread thread;
    std::atomic<bool> stop{false}, paused{true};
    std::mutex lock;
} g_sound;

void sound_thread() {
    std::vector<std::int16_t> buffer(static_cast<std::size_t>(g_sound.spec.samples) * 2);
    alignas(16) std::int16_t blocks[2][kBlock * 2] = {};
    int turn = 0;
    while (!g_sound.stop) {
        if (g_sound.paused) std::fill(buffer.begin(), buffer.end(), std::int16_t{0});
        else {
            std::lock_guard<std::mutex> hold(g_sound.lock);
            g_sound.spec.callback(g_sound.spec.userdata, reinterpret_cast<Uint8 *>(buffer.data()), static_cast<int>(buffer.size() * 2));
        }
        for (std::size_t at = 0; at < buffer.size() && !g_sound.stop; at += kBlock * 2) {
            std::memcpy(blocks[turn], buffer.data() + at, sizeof blocks[turn]);
            if (sceAudioOutOutput(g_sound.port, blocks[turn]) < 0) std::this_thread::sleep_for(std::chrono::microseconds(5333));
            turn ^= 1;
        }
    }
}
}  // namespace

extern "C" {
int SDL_Init(Uint32) {
    const int user = sceUserServiceInitialize(nullptr);
    if (user != 0 && static_cast<std::uint32_t>(user) != 0x80960003u) std::fprintf(stderr, "[pad] sceUserServiceInitialize: %08x\n", user);
    if (const int pad = scePadInit(); pad != 0) std::fprintf(stderr, "[pad] scePadInit: %08x\n", pad);
    read_pads();
    g_events.clear();  // the start opens what SDL_NumJoysticks counts
    return 0;
}
void SDL_Quit(void) { for (Slot &s : g_slots) forget(s); }
const char *SDL_GetError(void) { return g_error.c_str(); }
Uint32 SDL_GetTicks(void) { return static_cast<Uint32>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - g_start).count()); }
Uint64 SDL_GetPerformanceCounter(void) { return static_cast<Uint64>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()); }
Uint64 SDL_GetPerformanceFrequency(void) { return 1000000000u; }
void SDL_Delay(Uint32 ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
SDL_bool SDL_SetHint(const char *, const char *) { return SDL_TRUE; }
char *SDL_GetBasePath(void) { return strdup("/app0/"); }
void SDL_free(void *p) { std::free(p); }
void *SDL_memset(void *p, int c, size_t n) { return std::memset(p, c, n); }
char *SDL_getenv(const char *name) { return std::getenv(name); }
SDL_RWops *SDL_RWFromFile(const char *, const char *) { return nullptr; }
int SDL_GameControllerAddMappingsFromRW(SDL_RWops *, int) { return 0; }

// The window: the whole screen, always in front. Nobody has a keyboard or a mouse here.
SDL_Window *SDL_CreateWindow(const char *, int, int, int, int, Uint32) { return &g_the_window; }
void SDL_ShowWindow(SDL_Window *) {}
void SDL_RaiseWindow(SDL_Window *) {}
void SDL_SetWindowTitle(SDL_Window *, const char *) {}
int SDL_SetWindowFullscreen(SDL_Window *, Uint32) { return 0; }
Uint32 SDL_GetWindowFlags(SDL_Window *) { return SDL_WINDOW_SHOWN | SDL_WINDOW_INPUT_FOCUS | SDL_WINDOW_MOUSE_FOCUS | SDL_WINDOW_FULLSCREEN_DESKTOP; }
void SDL_GetWindowSize(SDL_Window *, int *w, int *h) { if (w) *w = 3840; if (h) *h = 2160; }
void SDL_GetWindowSizeInPixels(SDL_Window *window, int *w, int *h) { SDL_GetWindowSize(window, w, h); }
int SDL_GetWindowDisplayIndex(SDL_Window *) { return 0; }
int SDL_GetCurrentDisplayMode(int, SDL_DisplayMode *m) { *m = {SDL_PIXELFORMAT_ARGB8888, 3840, 2160, 60, nullptr}; return 0; }
SDL_bool SDL_GetWindowWMInfo(SDL_Window *, SDL_SysWMinfo *) { return SDL_TRUE; }  // attach_gpu has a branch of its own for the PS5
int SDL_ShowCursor(int) { return SDL_DISABLE; }
int SDL_SetRelativeMouseMode(SDL_bool) { return 0; }
SDL_bool SDL_GetRelativeMouseMode(void) { return SDL_FALSE; }
Uint32 SDL_GetMouseState(int *x, int *y) { if (x) *x = 0; if (y) *y = 0; return 0; }
const Uint8 *SDL_GetKeyboardState(int *n) { if (n) *n = SDL_NUM_SCANCODES; return g_keyboard; }
// names only so that keys.ini reads back what it wrote
const char *SDL_GetScancodeName(SDL_Scancode code) {
    static char names[SDL_NUM_SCANCODES][8];
    if (code <= 0 || code >= SDL_NUM_SCANCODES) return "";
    if (!names[code][0]) std::snprintf(names[code], sizeof names[code], "Key%d", static_cast<int>(code));
    return names[code];
}
SDL_Scancode SDL_GetScancodeFromName(const char *name) {
    const int code = std::strncmp(name, "Key", 3) ? 0 : std::atoi(name + 3);
    return static_cast<SDL_Scancode>(code > 0 && code < SDL_NUM_SCANCODES ? code : 0);
}
int SDL_ShowMessageBox(const SDL_MessageBoxData *data, int *button) {
    std::fprintf(stderr, "[window] %s: %s\n", data && data->title ? data->title : "", data && data->message ? data->message : "");
    if (button) *button = -1;
    return fail("no message boxes here");
}
// SDL's own renderer: not here, so a failure of Vulkan ends the program with a line in the log
SDL_Renderer *SDL_CreateRenderer(SDL_Window *, int, Uint32) { fail("the PS5 build draws with Vulkan only"); return nullptr; }
SDL_Texture *SDL_CreateTexture(SDL_Renderer *, Uint32, int, int, int) { return nullptr; }
void SDL_DestroyTexture(SDL_Texture *) {}
int SDL_UpdateTexture(SDL_Texture *, const SDL_Rect *, const void *, int) { return -1; }
int SDL_SetTextureBlendMode(SDL_Texture *, SDL_BlendMode) { return -1; }
int SDL_RenderClear(SDL_Renderer *) { return -1; }
int SDL_RenderCopy(SDL_Renderer *, SDL_Texture *, const SDL_Rect *, const SDL_Rect *) { return -1; }
void SDL_RenderPresent(SDL_Renderer *) {}
int SDL_RenderSetLogicalSize(SDL_Renderer *, int, int) { return -1; }
void SDL_RenderGetLogicalSize(SDL_Renderer *, int *w, int *h) { if (w) *w = 0; if (h) *h = 0; }
int SDL_GetRendererOutputSize(SDL_Renderer *, int *w, int *h) { SDL_GetWindowSize(nullptr, w, h); return 0; }

void SDL_PumpEvents(void) { read_pads(); }
int SDL_PollEvent(SDL_Event *e) {
    if (g_events.empty()) {
        static Uint32 last = 0;
        const Uint32 now = SDL_GetTicks();
        if (now == last) return 0;  // the caller asks until there is nothing left
        last = now;
        read_pads();
        if (g_events.empty()) return 0;
    }
    if (e) *e = g_events.front(), g_events.pop_front();
    return 1;
}

int SDL_NumJoysticks(void) { return kPads; }  // a device's number is its slot; empty ones are no game controllers
SDL_bool SDL_IsGameController(int device) { return nth(device) ? SDL_TRUE : SDL_FALSE; }
SDL_JoystickID SDL_JoystickGetDeviceInstanceID(int device) { Slot *s = nth(device); return s ? s->instance : -1; }
const char *SDL_JoystickNameForIndex(int device) { return nth(device) ? "DualSense" : nullptr; }
const char *SDL_GameControllerNameForIndex(int device) { return SDL_JoystickNameForIndex(device); }
SDL_bool SDL_JoystickIsVirtual(int) { return SDL_FALSE; }
SDL_JoystickGUID SDL_JoystickGetDeviceGUID(int device) { SDL_JoystickGUID g{}; g.data[0] = 0x4c, g.data[1] = 0x05, g.data[2] = 0xe6, g.data[3] = 0x0c, g.data[15] = static_cast<Uint8>(device); return g; }
void SDL_JoystickGetGUIDString(SDL_JoystickGUID g, char *out, int size) {
    if (size < 33) { if (size > 0) *out = 0; return; }
    for (int i = 0; i < 16; ++i) std::snprintf(out + i * 2, 3, "%02x", g.data[i]);
}
SDL_GameController *SDL_GameControllerOpen(int device) { Slot *s = nth(device); return s ? &s->controller : (fail("no such controller"), nullptr); }
void SDL_GameControllerClose(SDL_GameController *) {}
SDL_Joystick *SDL_GameControllerGetJoystick(SDL_GameController *c) { return c ? &c->joystick : nullptr; }
SDL_JoystickID SDL_JoystickInstanceID(SDL_Joystick *j) { return j ? g_slots[j->slot].instance : -1; }
SDL_GameController *SDL_GameControllerFromInstanceID(SDL_JoystickID id) {
    for (Slot &s : g_slots) if (s.connected && s.instance == id) return &s.controller;
    return nullptr;
}
const char *SDL_GameControllerName(SDL_GameController *) { return "DualSense"; }
SDL_GameControllerType SDL_GameControllerGetType(SDL_GameController *) { return SDL_CONTROLLER_TYPE_PS5; }
namespace {
PadData live(SDL_GameController *c) {
    const std::lock_guard<std::mutex> lock(g_live_lock);
    return g_slots[c->joystick.slot].live;
}
}  // namespace
// The buttons and sticks as they are at this moment, for the thread that runs the game: no events, those stay with the window's thread.
void ab_read_pads() {
    for (Slot &s : g_slots) {
        if (!s.connected || s.handle < 0) continue;
        PadData d{};
        if (scePadReadState(s.handle, &d) != 0 || !d.connected) continue;
        if (d.buttons & 0x80000000u) d.buttons = 0, d.lx = d.ly = d.rx = d.ry = 128, d.l2 = d.r2 = 0;
        const std::lock_guard<std::mutex> lock(g_live_lock);
        s.live = d;
    }
}
Uint8 SDL_GameControllerGetButton(SDL_GameController *c, SDL_GameControllerButton b) {
    return c && b >= 0 && b < SDL_CONTROLLER_BUTTON_MAX && (live(c).buttons & kButtons[b]) ? 1 : 0;
}
Sint16 SDL_GameControllerGetAxis(SDL_GameController *c, SDL_GameControllerAxis a) {
    if (!c) return 0;
    const PadData d = live(c);
    const auto stick = [](Uint8 v) { return static_cast<Sint16>(v < 128 ? (v - 128) * 256 : (v - 128) * 32767 / 127); };
    switch (a) {
    case SDL_CONTROLLER_AXIS_LEFTX: return stick(d.lx);
    case SDL_CONTROLLER_AXIS_LEFTY: return stick(d.ly);
    case SDL_CONTROLLER_AXIS_RIGHTX: return stick(d.rx);
    case SDL_CONTROLLER_AXIS_RIGHTY: return stick(d.ry);
    case SDL_CONTROLLER_AXIS_TRIGGERLEFT: return static_cast<Sint16>(d.l2 * 32767 / 255);
    case SDL_CONTROLLER_AXIS_TRIGGERRIGHT: return static_cast<Sint16>(d.r2 * 32767 / 255);
    default: return 0;
    }
}
int SDL_GameControllerRumble(SDL_GameController *c, Uint16 low, Uint16 high, Uint32) {
    if (!c || g_slots[c->joystick.slot].handle < 0) return -1;
    const Vibration v{static_cast<std::uint8_t>(low >> 8), static_cast<std::uint8_t>(high >> 8)};
    return scePadSetVibration(g_slots[c->joystick.slot].handle, &v) == 0 ? 0 : -1;
}
namespace {
const char *const kButtonNames[] = {"a", "b", "x", "y", "back", "guide", "start", "leftstick", "rightstick", "leftshoulder", "rightshoulder", "dpup", "dpdown", "dpleft", "dpright"};
const char *const kAxisNames[] = {"leftx", "lefty", "rightx", "righty", "lefttrigger", "righttrigger"};
}
const char *SDL_GameControllerGetStringForButton(SDL_GameControllerButton b) { return b >= 0 && b < 15 ? kButtonNames[b] : nullptr; }
const char *SDL_GameControllerGetStringForAxis(SDL_GameControllerAxis a) { return a >= 0 && a < 6 ? kAxisNames[a] : nullptr; }
SDL_GameControllerButton SDL_GameControllerGetButtonFromString(const char *text) {
    for (int i = 0; text && i < 15; ++i) if (!strcasecmp(text, kButtonNames[i])) return static_cast<SDL_GameControllerButton>(i);
    return SDL_CONTROLLER_BUTTON_INVALID;
}
SDL_GameControllerAxis SDL_GameControllerGetAxisFromString(const char *text) {
    for (int i = 0; text && i < 6; ++i) if (!strcasecmp(text, kAxisNames[i])) return static_cast<SDL_GameControllerAxis>(i);
    return SDL_CONTROLLER_AXIS_INVALID;
}
SDL_Joystick *SDL_JoystickOpen(int) { return nullptr; }
void SDL_JoystickClose(SDL_Joystick *) {}
int SDL_JoystickAttachVirtualEx(const SDL_VirtualJoystickDesc *) { return fail("no virtual controllers here"); }
int SDL_JoystickDetachVirtual(int) { return -1; }
int SDL_JoystickSetVirtualAxis(SDL_Joystick *, int, Sint16) { return -1; }
int SDL_JoystickSetVirtualButton(SDL_Joystick *, int, Uint8) { return -1; }

int SDL_GetNumAudioDevices(int capture) { return capture ? 0 : 1; }
const char *SDL_GetAudioDeviceName(int, int) { return "PS5"; }
const char *SDL_GetCurrentAudioDriver(void) { return "sceAudioOut"; }
int SDL_GetDefaultAudioInfo(char **name, SDL_AudioSpec *spec, int capture) {
    if (capture) return -1;
    if (name) *name = strdup("PS5");
    spec->freq = 48000, spec->channels = 2, spec->format = AUDIO_S16SYS;
    return 0;
}
SDL_AudioDeviceID SDL_OpenAudioDevice(const char *, int capture, const SDL_AudioSpec *want, SDL_AudioSpec *got, int) {
    if (capture) return fail("no microphone here"), 0;
    if (g_sound.port >= 0) return fail("the sound is open already"), 0;
    if (want->freq != 48000 || want->channels != 2 || want->format != AUDIO_S16SYS || !want->callback) return fail("48 kHz stereo only"), 0;
    const std::int32_t init = sceAudioOutInit();
    if (init < 0 && static_cast<std::uint32_t>(init) != 0x8026000eu) return fail("sceAudioOutInit failed"), 0;
    g_sound.port = sceAudioOutOpen(0xff, 0, 0, kBlock, 48000, 1);
    if (g_sound.port < 0) return fail("sceAudioOutOpen failed"), 0;
    g_sound.spec = *want;
    g_sound.spec.samples = static_cast<Uint16>(std::max(kBlock, (want->samples + kBlock - 1) / kBlock * kBlock));
    g_sound.spec.size = g_sound.spec.samples * 4u;
    if (got) *got = g_sound.spec;
    g_sound.stop = false, g_sound.paused = true;
    g_sound.thread = std::thread(sound_thread);
    return 2;
}
void SDL_PauseAudioDevice(SDL_AudioDeviceID, int pause) { g_sound.paused = pause != 0; }
void SDL_LockAudioDevice(SDL_AudioDeviceID) { g_sound.lock.lock(); }
void SDL_UnlockAudioDevice(SDL_AudioDeviceID) { g_sound.lock.unlock(); }
void SDL_CloseAudioDevice(SDL_AudioDeviceID) {
    if (g_sound.port < 0) return;
    g_sound.stop = true;
    if (g_sound.thread.joinable()) g_sound.thread.join();
    sceAudioOutClose(g_sound.port);
    g_sound.port = -1;
}
}
