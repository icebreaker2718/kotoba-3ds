// framework_threads.cpp - keeps the console's second CPU core (core 1) free for the game.
//
// Before the game's first instruction, CTRPF's Scheduler::Initialize() starts idle workers for its tasks: two on
// core 0, one on core 1 and, on a New 3DS, one on core 2. The one on core 1 is a problem:
//   - Early games (Ocarina of Time 3D, Ridge Racer 3D, Pac-Man & Galaga Dimensions) run in a mode where an
//     application may have only one thread there. They start their sound thread on it a moment later, the system
//     refuses (0xE0A01839) and the game closes with an error screen.
//   - On an Old 3DS a thread on core 1 may not have run yet when the HOME Menu opens. Luma only stops threads that
//     have, so this one could start while the plugin's memory is away on the SD card.
// Nothing here uses that worker (RunOnCores asks for cores 0 and 2), so it goes to core 0, in every game on every
// model. Only the threads made inside Scheduler::Initialize() are moved.
//
// The linker sends both calls here (--wrap in the Makefile); CI fails if CTRPF no longer has that function.
// The cause was first found by the 3DS Link project (github.com/gionko/3DS-Link).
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

}  // extern "C"
