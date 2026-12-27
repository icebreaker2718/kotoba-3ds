// framework_fixes.cpp - two faults in how CTRPF starts, put right from our side (it is pinned and not ours), and a
// choice it doesn't give.
//
// 1. Core 1 belongs to the game. Before the game's first instruction, CTRPF's Scheduler::Initialize() starts idle
//    workers for its tasks: two on core 0, one on core 1 and, on a New 3DS, one on core 2. The one on core 1 is a
//    problem:
//    - Early games (Ocarina of Time 3D, Ridge Racer 3D, Pac-Man & Galaga Dimensions) run in a mode where an
//      application may have only one thread there. They start their sound thread on it a moment later, the system
//      refuses (0xE0A01839) and the game closes with an error screen.
//    - On an Old 3DS a thread on core 1 may not have run yet when the HOME Menu opens. Luma only stops threads that
//      have, so this one could start while the plugin's memory is away on the SD card.
//    Nothing here uses that worker (RunOnCores asks for cores 0 and 2), so it goes to core 0, in every game on every
//    model. Only the threads made inside Scheduler::Initialize() are moved.
//
// 2. The link to Luma's plugin loader (the port plg:ldr) is tried again until it is there. The port takes one
//    connection at a time, and Luma's own, made to load the plugin, may not be gone yet when CTRPF asks. CTRPF tries
//    once, ignores the failure and reads address 0 when it first looks for an event, ~5 s into the game (data abort
//    in PLGLDR__FetchEvent: System Settings and Ocarina of Time 3D on an Old 3DS XL).
//
// 3. OSD::SwapBuffers() tells the system to show what was drawn, then waits until it has, at the screens' next refresh.
//    With g_showWithoutWaiting set (main.cpp, "Reading the screen..."), it doesn't wait.
//
// The linker sends the calls here (--wrap in the Makefile); CI fails if CTRPF no longer has one of the functions.
// The causes of 1 and 2 were first found by the 3DS Link project (github.com/gionko/3DS-Link).
#include <3ds.h>

static bool g_frameworkStarting = false;  // set and read on CTRPF's own thread, before the game and the plugin run

extern "C" {

Result __real_svcCreateThread(Handle *thread, ThreadFunc entry, u32 arg, u32 *stackTop, s32 priority, s32 core);
Result __wrap_svcCreateThread(Handle *thread, ThreadFunc entry, u32 arg, u32 *stackTop, s32 priority, s32 core) {
    constexpr s32 kSystemCore = 1, kAppCore = 0;
    if (g_frameworkStarting && core == kSystemCore) core = kAppCore;
    return __real_svcCreateThread(thread, entry, arg, stackTop, priority, core);
}

// CTRPluginFramework::Scheduler::Initialize()
void __real__ZN18CTRPluginFramework9Scheduler10InitializeEv(void);
void __wrap__ZN18CTRPluginFramework9Scheduler10InitializeEv(void) {
    g_frameworkStarting = true;
    __real__ZN18CTRPluginFramework9Scheduler10InitializeEv();
    g_frameworkStarting = false;
}

// Both on CTRPF's own thread: the link before the game's first instruction, the events from then on.
int g_loaderTries = 0;       // how many it took, for the log (main.cpp); negative: never linked
static bool g_linked = false;

Result __real_plgLdrInit(void);
Result __wrap_plgLdrInit(void) {
    constexpr int kTries = 400;                // 2 s in all; the game waits meanwhile
    constexpr s64 kPause = 5 * 1000 * 1000LL;  // 5 ms
    Result r = 0;
    for (int i = 1; i <= kTries; i++) {
        r = __real_plgLdrInit();  // a failed try undoes itself
        if (R_SUCCEEDED(r)) {
            g_linked = true;
            g_loaderTries = i;
            return r;
        }
        svcSleepThread(kPause);
    }
    g_loaderTries = -kTries;
    return r;
}

s32 __real_PLGLDR__FetchEvent(void);
s32 __wrap_PLGLDR__FetchEvent(void) {
    return g_linked ? __real_PLGLDR__FetchEvent() : 0;  // 0: no event
}

// CTRPluginFrameworkImpl::Services::GSP::WaitBufferSwapped(int). Only the plugin's own thread sets it, around its call of
// OSD::SwapBuffers(), with the game paused.
bool g_showWithoutWaiting = false;

u32 __real__ZN22CTRPluginFrameworkImpl8Services3GSP17WaitBufferSwappedEi(int screens);
u32 __wrap__ZN22CTRPluginFrameworkImpl8Services3GSP17WaitBufferSwappedEi(int screens) {
    return g_showWithoutWaiting ? 0 : __real__ZN22CTRPluginFrameworkImpl8Services3GSP17WaitBufferSwappedEi(screens);
}

}  // extern "C"
