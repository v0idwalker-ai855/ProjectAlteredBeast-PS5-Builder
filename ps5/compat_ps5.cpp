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
extern "C" [[noreturn]] void __real_abort(void);
extern "C" void prospero_signal_thread_clear(void) noexcept {}
extern "C" [[noreturn]] void __wrap_abort(void) {
    prospero_startup_log("the program called abort()");
    std::fflush(stderr);
    __real_abort();
}
extern "C" int lockf(int, int, off_t) { return 0; }  // one title, one process: nobody to lock out
extern "C" [[noreturn]] void prospero_heap_failure(const char *kind, const char *operation, unsigned line, void *, void *) {
    char text[200];
    std::snprintf(text, sizeof text, "heap %s in %s, line %u", kind, operation, line);
    prospero_startup_log(text);
    __wrap_abort();
}
