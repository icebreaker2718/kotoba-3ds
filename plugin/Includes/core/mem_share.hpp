// mem_share.hpp - the game's view of its memory with the plugin's share left out.
//
// Luma maps the plugin's memory (5 MiB) into the game, and the system counts it against the game's
// budget (64 MB for most games), whichever region the block is from: the game's own on a New 3DS,
// the system's on an Old 3DS. At boot the plugin raises the game's commit limit by that much; these functions then keep what the game
// is told consistent with it: whenever the game asks the system how much memory it uses (or what
// its limit is), the plugin's share is taken off the answer. The game then sees a normal 64 MB
// console, whichever way its start-up code sizes its memory.
//
// The 3DS side patches four system calls in the game's code (through the trampolines built here);
// each patched call runs the real call and then passes its registers here. Platform independent,
// so it is tested on a PC.
#pragma once
#include <cstdint>

namespace kt {
namespace memshare {

// the system calls the game may use to ask about its memory
enum : uint32_t {
    kGetSystemInfo = 0x2A,      // (type 0, param 1): memory used in the application region
    kGetProcessInfo = 0x2B,     // types 0..3: memory used by the process
    kLimitValues = 0x39,        // GetResourceLimitLimitValues: the commit limit
    kCurrentValues = 0x3A,      // GetResourceLimitCurrentValues: memory committed
};
constexpr uint32_t kResLimitCommit = 1;  // ResourceLimitType: the commit (memory) limit
constexpr int kProcessInfoTypes = 4;     // GetProcessInfo types that may be memory amounts

// What to take off, decided once at boot (see countsPlugin).
struct Plan {
    uint32_t plugin = 0;                              // bytes: the plugin's share
    bool processInfo[kProcessInfoTypes] = {};         // GetProcessInfo types whose answer holds it
    bool appUsed = false;                             // GetSystemInfo(0, 1) holds it
    bool limits = false;                              // the commit limit and current values hold it
};

// What the boot code measured, to decide whether the game can get the plugin's share back.
struct Budget {
    uint32_t plugin = 0;       // bytes: the plugin's block
    uint32_t appMemAlloc = 0;  // what the game is told it may use (APPMEMALLOC)
    uint32_t codeSize = 0;     // the game's code and data
    int64_t limit = -1;        // the game's commit limit
    int64_t committed = -1;    // the game's committed memory
    int64_t appRegion = 0;     // the application region's size
    int64_t appUsed = -1;      // and how much of it is in use (-1: not known)
};

// Is the plugin's block outside the application region? So on an Old 3DS, where Luma takes it from
// the SYSTEM region: the game's committed memory holds it, the region's use doesn't. The region
// then has all the room the game would have without the plugin. Not known: false (a New 3DS).
bool blockOutsideAppRegion(const Budget &b);

// nullptr when the commit limit can be raised to `want` (APPMEMALLOC + the plugin's share), else why not.
const char *whyNotRaise(const Budget &b, int64_t &want);

// Address arbiters (kernel objects that locks wait on): the system lets a game have two, and the plugin's own (libctru's)
// counts as one of them. `inUse`: how many there are before the game's first instruction, so the plugin's. The limit
// that leaves the game its two, or -1 when it needn't or can't be changed.
constexpr int64_t kGameArbiters = 2;
int64_t arbiterLimit(int64_t limit, int64_t inUse);

// How many answers were changed, per call (the tests check them).
struct Counts {
    uint32_t systemInfo = 0, processInfo = 0, limitValues = 0, currentValues = 0;
};

// Does an answer measured at boot include the plugin's share? `committed` is the game's committed
// memory, which does (checked at boot). An answer without the share is about `plugin` below it;
// one with it is within a few hundred KB of it. Counts (handles, threads) are far below both.
bool countsPlugin(int64_t value, int64_t committed, uint32_t plugin);

// After GetSystemInfo / GetProcessInfo: regs[0..2] are the call's outputs (result, value low,
// value high), regs[4..7] its inputs (r0..r3). Changes regs[1..2] when the plan says so.
void adjustRegisters(const Plan &plan, Counts &counts, uint32_t svc, uint32_t *regs);

// After GetResourceLimitLimitValues / CurrentValues: `values` and `names` are the call's arrays.
void adjustLimits(const Plan &plan, Counts &counts, uint32_t svc, int32_t result, int64_t *values,
                  const uint32_t *names, int32_t count);

// May the system call at text[i] be patched? It must be the call itself (svc #n), and the next
// instruction (which the patch moves into the trampoline) must run the same from anywhere.
bool isPatchableCall(const uint32_t *text, uint32_t words, uint32_t i, uint32_t svc);

// Does this instruction do the same at another address? Unconditional, no branch, no system
// call, and pc in none of its register fields (conservative: some harmless ones are refused).
bool isRelocatable(uint32_t instruction);

// The patch: the svc and the instruction after it become `ldr pc, [pc, #-4]` + the trampoline's
// address. The trampoline (kTrampolineWords, at tAddr) puts the game's r12 and where to carry on
// on the game's stack, jumps to the stand-in, then runs the moved instruction and jumps back to
// the instruction after it (resume = svc address + 8). Nothing shared, so any thread can use it.
constexpr int kTrampolineWords = 10;
void buildTrampoline(uint32_t *t, uint32_t tAddr, uint32_t standIn, uint32_t moved, uint32_t resume);
void buildSitePatch(uint32_t site[2], uint32_t tAddr);

// The svc instruction for system call n.
constexpr uint32_t svcInstruction(uint32_t n) { return 0xEF000000u | n; }

}  // namespace memshare
}  // namespace kt
