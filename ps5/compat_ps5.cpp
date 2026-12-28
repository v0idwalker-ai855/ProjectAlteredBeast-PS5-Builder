// What the native runtime files taken from TheSimpsonsGame-PS5-Builder call in its diagnostics, which are not part of this port.
#include "rex/platform/trace_phases_prospero.h"
#include "rex/platform/fault_prospero.h"
#include "rex/platform/metrics_prospero.h"
extern "C" {
void prospero_trace_event(unsigned, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t) noexcept {}
void prospero_trace_set_image_anchors(uintptr_t, uintptr_t) noexcept {}
void prospero_trace_register_stack(uintptr_t, size_t) noexcept {}
void prospero_trace_unregister_stack(void) noexcept {}
void prospero_trace_checkpoint(uintptr_t, uintptr_t, uintptr_t, uintptr_t) noexcept {}
void prospero_metrics_stop(void) {}
}
namespace rex::platform { bool OpenProsperoFaultLog(const char *) noexcept { return true; } }  // host/crash.cpp writes crashes to the game's log

#include <cerrno>
#include <sys/types.h>
#include <cstdio>
#include <cstdlib>
extern "C" void prospero_startup_log(const char *);
extern "C" void ab_notify_log();
extern "C" [[noreturn]] void __real_abort(void);
extern "C" void prospero_signal_thread_clear(void) noexcept {}
extern "C" [[noreturn]] void __wrap_abort(void) {
    prospero_startup_log("the program called abort()");
    ab_notify_log();
    __real_abort();
}
extern "C" int lockf(int, int, off_t) { return 0; }  // one title, one process: nobody to lock out
extern "C" [[noreturn]] void prospero_heap_failure(const char *kind, const char *operation, unsigned line, void *, void *) {
    char text[200];
    std::snprintf(text, sizeof text, "heap %s in %s, line %u", kind, operation, line);
    prospero_startup_log(text);
    __wrap_abort();
}

// --- how the title ends, and how it says why ---
// On the console a return from main, exit() and _exit() are all reported as a crash (PS5SX2's OrbisExit.h; seen here too): the system has
// to be asked to close the title.
#include <cstring>
#include <string>
#include <unistd.h>
extern "C" int sceSystemServiceLoadExec(const char *path, char *const argv[]);
extern "C" int sceKernelSendNotificationRequest(int device, void *request, std::size_t size, int blocking);
extern "C" const char *prospero_state_root();

extern "C" void ab_notify(const char *text) {
    static struct { char head[45], text[3075]; } request;
    static_assert(sizeof request == 0xC30);
    std::memset(&request, 0, sizeof request);
    std::snprintf(request.text, sizeof request.text, "%s", text);
    sceKernelSendNotificationRequest(0, &request, sizeof request, 0);
}

// The last lines of the game's log on the screen: a photo of it says what went wrong
extern "C" void ab_notify_log() {
    std::fflush(stderr);
    std::string all;
    if (std::FILE *f = std::fopen((std::string(prospero_state_root()) + "/logs/game.log").c_str(), "rb")) {
        std::fseek(f, 0, SEEK_END);
        const long size = std::ftell(f), from = size > 420 ? size - 420 : 0;
        std::fseek(f, from, SEEK_SET);
        all.resize(static_cast<std::size_t>(size - from));
        all.resize(std::fread(all.data(), 1, all.size(), f));
        std::fclose(f);
        if (from) all.erase(0, std::min(all.find('\n') + 1, all.size()));
    }
    ab_notify(("Altered Beast stopped (logs/game.log)\n" + all).c_str());
}

extern "C" [[noreturn]] void ab_end_title(int status) {
    if (status) ab_notify_log();
    std::fflush(nullptr);
    const int answer = sceSystemServiceLoadExec("exit", nullptr);
    char text[96];
    std::snprintf(text, sizeof text, "the end: status %d, the system answered %08x", status, static_cast<unsigned>(answer));
    prospero_startup_log(text);
    if (answer == 0) for (int i = 0; i < 100; ++i) usleep(100000);  // it closes the title while this waits
    _exit(status);
}
