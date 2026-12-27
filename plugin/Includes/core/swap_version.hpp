// swap_version.hpp - the plugin's second version, for extended-memory games on an Old 3DS.
//
// These games (Pokemon Ultra Moon, Dragon Quest XI: more than 64 MB for the game) leave the system so little memory
// that the HOME Menu can't open while the plugin holds its 5 MiB: the console stops with an error. Luma can move a
// plugin to the SD card while the HOME Menu is open, but only one in shared memory, and networking needs private
// memory. Luma reads which it is from the plugin file, before any of our code runs. So the plugin puts a copy of
// itself, with the two flags changed, in the game's own folder (luma/plugins/<title ID>/), which Luma looks in first.
//
// Platform independent (tested on a PC); main.cpp does the files.
#pragma once
#include <cstddef>
#include <cstdint>

namespace kt {
namespace swapver {

enum class Action {
    kNothing,  // a normal game, or a New 3DS
    kSetUp,    // the normal version in an extended-memory game: it needs the copy
    kRefresh,  // the copy itself (or a Luma that can't give private memory): only keep an existing copy up to date
};
Action whatToDo(bool new3DS, uint32_t appMemAlloc, bool privateMemory);

// `chunk`: the first n bytes of the plugin's normal file. True when it is Kotoba3DS's normal version; its two flags
// are then changed to the swap version's. Else false, and nothing is changed.
bool makeSwapVersion(uint8_t *chunk, size_t n);
constexpr uint32_t kFlagsAt = 48;  // where they are in the file: 4 bytes, the only ones that change

}  // namespace swapver
}  // namespace kt
