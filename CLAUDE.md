# Kotoba3DS: notes for working on this repo

A Luma3DS / CTRPluginFramework (CTRPF) plugin that reads a game's screen on the console (VOCR OCR), looks words up
in dictionaries on the SD card and saves them; PC tools build the dictionary files and turn saved words into Anki
cards. The README is for users; this file is for whoever works on the code.

**Keep this file short** (owner, 2026-12-26): only what is true now and needed to work. Measurements, console results, how a
bug was found and options not taken go to `docs/dev-history.md` (search it before looking into an old problem). When something under
"Open" is finished, move it there; when the state changes, replace the line, don't add one.

## Standing rules (from the owner)

- **All new work goes to the `alpha` branch**, unless the owner says otherwise for a change. **Never push to `test`
  or `main` without the owner's permission**, docs-only changes included. Work moves from `alpha` to `test` only when
  the owner says so, and from `test` to `main` only after the owner has confirmed it on real hardware and says to merge.
- **Every change to `alpha` goes on the owner's SD card** when it's connected (the `alpha-dev` build, below).
- `alpha` and `test` have separate histories: to bring `alpha` up to `test`, commit `test`'s tree on `alpha`
  (`git rm -r . && git checkout origin/test -- .`), no force push.
- **When unsure about a design decision, stop and ask** before building it.
- **Anonymity:** no personal information (names, home paths, emails) in commits or files.
- **Commits** are authored `Claude <noreply@anthropic.com>` and end with the attribution lines the session gives, if any.
  The owner's own edits made in GitHub's web editor are theirs: never rewrite or re-author them, even if a hook flags them
  as unverified.
- **OCR changes are backtested** against every saved screenshot before they go to `test` (see Testing), and the
  result is reported: how many screens changed, better or worse. Changes that must not change what is read (speed,
  memory) are checked byte-identical instead. The OCR model files are off limits; the engine's code isn't.
- **CHANGELOG.md is the owner's to write**, on `test`. No speed numbers in it.
- Releases: a version bump (plgInfo + PluginMenu in main.cpp), a CHANGELOG entry, UPDATING.md steps when users must do
  more than replace files; the owner reviews them before the merge to main.

## Constraints the code lives under

- **The plugin's kernel objects count as the game's.** A game may have 32 threads; `GiveGameItsThreads` sets the limit to 48 at boot, so the
  plugin and CTRPF may have 16 between them (11 or so in use). A game that runs into it fails later, somewhere else.
- **Memory:** the plugin has a 5 MiB block (plgInfo `MemorySize`; Luma takes 2 / 5 / 10 MiB only); the heap is ~3.5 MB
  after code, and ~290-400 KB of it is free after the first read, often in pieces. So what every read needs is taken once at the
  first read and kept: the model + the workers' block (564 KB with 3 workers, also lent to the spotter, the text-box
  search and the socket service), the picture pool (`g_picPool`), the grey copies (`g_greyPool`), the glyph cache and font
  metrics, the dictionary's caches, the entry layout's memory. No big allocations during a session; files are read in
  pieces (`ForEachLine`).
- **A failed allocation aborts the plugin** (`-fno-exceptions`, no operator new override). Anything sized by a file's contents
  must be capped before it is allocated.
- CTRPF's own tasks have **4 KB stacks**: big buffers only on threads the plugin makes (the screenshot writer has 32 KB).
- 3DS file system: **renaming onto an existing file fails** (remove first); SD writes are slow (a session's first file can take
  1-4 s). Even a small read costs 2.5-4 ms: read in big pieces, and count reads, not bytes. What nobody has to wait for
  (log lines, changed settings) is written after the game goes on (`ResumeGame`).
- **Showing a frame** waits for the screens' next refresh (`Present`, up to 17 ms). `Present(false)` doesn't: nothing may be drawn for
  that long after it.
- **The plugin is only built by CI** (no devkitPro here): main.cpp can't be compiled locally; everything in core/ is
  built and tested natively. CTRPF is pinned (`CTRPF_COMMIT` in install-ctrpf.sh): a build whose size jumps without a code
  change means a different toolchain.
- **When the game closes**, the plugin's memory may already be going away: nothing is freed then (`Leaky()`), and
  `OnGameExit` only waits for the screenshot writer (up to 8 s) and puts the commit limit back. It runs from
  `OnProcessEvent`, because the pinned CTRPF never calls `OnProcessExit()`. That is CTRPF's event thread: what it shares with the
  plugin's own (`g_shotThread`, `g_shotDeferred`) is guarded by `g_shotLock`, never held while waiting.
- **Core 1 belongs to the game:** never put a thread or a `Task::SysCore` task there before the game has started (early games
  then fail to start their sound thread, 0xE0A01839). `framework_fixes.cpp` moves CTRPF's idle worker to core 0 through linker
  wraps (Makefile; CI checks they are linked).
- **The link to Luma's plugin loader** (port `plg:ldr`) takes one connection at a time: `framework_fixes.cpp` retries for up to
  2 s, and answers "no event" if it never came.
- **Old 3DS** (one plugin file for every model; differences are decided at run time):
  - Luma takes the block from the SYSTEM region there, but it still counts against the game's commit limit, so the game needs
    `GiveGameItsMemory` too. `blockOutsideAppRegion` (mem_share.cpp) tells the two apart by measuring, not by model.
  - The plugin stays in memory while the HOME Menu is open (`SwapNotNeeded: true` in plgInfo; CI checks it). Luma's swap to the SD
    card can't work with `UsePrivateMemory: true`, which the sockets need (0xE0A01BF5). Cost: 5 MiB less for what opens over the
    HOME Menu.
  - Extended-memory games (APPMEMALLOC above 64 MB) need those 5 MiB for the HOME Menu itself (else 0xD8C3FBF3). There the plugin makes
    `luma/plugins/<title ID>/Kotoba3DS-swap.3gx`, a copy of default.3gx with both flags cleared (`core/swap_version`,
    `SetUpSwapVersion`), and restarts the console once per game. The copy refreshes itself when default.3gx differs (used from
    the next start) and has no networking. A one-game install (any .3gx name: `LoadedPlugin`) has its own file changed in
    place instead (`FlagSwapVersion`). On a New 3DS such games are left as they are.
  - One core for reading: `OcrWorkers` = 1, and never call `RunOnCores` there (its first worker is core 2, which doesn't exist).
  - No default hotkey (no ZL / ZR): the README says to set one.

## Branches, CI and releases

- `.github/workflows/build.yml`: `plugin`, `dictionary` (dictionary files, OCR model zip, all tests), then one of `release` (`main`: the
  **latest** release), `test-release` (`test`: the **test-build** prerelease, its notes = CHANGELOG.md's newest entry, ~12 min
  after a push) or `alpha-release` (`alpha`: the `alpha-dev` prerelease).
- **Fast alpha builds** (alpha only): `alpha-release` publishes the plugin **before the tests have run**: put it on the card, then
  still check that the run's `dictionary` job passed and tell the owner if it didn't. The release's notes hold the full commit
  hash. The toolchain and the dictionaries are cached between builds; bump the `v1` in the key when the downloads or build commands in
  build.yml change.
- **`test`'s README.md and UPDATING.md point at the test build**: the `test-build` links, `docs/qr-sd-zip-test.png`, the
  `kotoba-3ds-test` folder name, "This is the test version of ...". `alpha` keeps the release's wording. Moving `alpha` to `test`: first
  bring `test`'s CHANGELOG.md back to `alpha`, then take `alpha`'s tree and keep or redo these links. Merging `test` to `main`:
  take these two files from `alpha`, CHANGELOG.md from `test`
  (`grep -n "test-build\|kotoba-3ds-test\|qr-sd-zip-test\|test version" README.md UPDATING.md` must find nothing on `main`).
- `Kotoba3DS-SD.zip` is made by `.github/workflows/sd-zip.sh`. The QR codes in `docs/` are fixed URLs: regenerate them only if asset
  names or tags change.
- Notes-only commits: `[skip ci]`.
- Run artifacts can't be downloaded from this environment; release assets can: `gh api repos/icebreaker2718/kotoba-3ds/releases/tags/alpha-dev`
  → asset id → `gh api -H "Accept: application/octet-stream" .../releases/assets/<id>`, or `curl -L .../releases/download/alpha-dev/<file>`.
  GraphQL (`gh release download`, `gh run watch`) can be blocked, and so is deleting branches (403).

## The owner's SD cards and laptop (when linked)

- Two cards, both drive `E:`, one in the laptop at a time: **check which one before writing**, and say which. Only the New 3DS card has
  `dict.bin` and `marked.txt` in `/3ds/kotoba3ds/`; only the Old 3DS XL card has Ultra Moon's folder `00040000001B5100` in `/luma/plugins/`
  (its swap version, which refreshes itself: leave it).
- The plugin goes to `/luma/plugins/default.3gx`; the data is in `/3ds/kotoba3ds/`. Crash dumps are in `/luma/dumps/arm11/` (ask for
  the folder when needed).
- Writing to the card: stage each file under a **new, unique name** (a reused staged path can write stale content),
  pass the card file's mtime as the guard, and check the size on the card afterwards. A staged file can be at most
  25 MB: a bigger one (jitendex.ktd) is sent with SendUserFile and written by the `file_uuid` that gives.
- `ocr_log.txt`: a line per read, plus `boot:`, `known.txt:`, `meta:`, `dictionary:`, `net:`, `screenshot written/FAILED` and `exit:` lines.
  Read it first when something misbehaves. Past 512 KB it becomes `ocr_log.old.txt` at the next game start.
- The laptop's `tools/` that is used is in `kotoba-3ds-main` in the home folder: keep it in step with the repo when the PC tools change,
  and leave its `config.json`, `imported.json`, `dictionaries/` and `waiting_cards/` alone.
- The owner has dictionaries of their own, not built by CI (DOJG, NHK, Kanjium, BCCWJ): rebuild them from the owner's zips only when
  a converter change matters to them (older files keep working).

## Code map

- `plugin/Sources/main.cpp`: settings, menus, hotkeys, `ReadScreens`, the lookup loop, saving, screenshots, known / marked words, Make
  Anki cards and the PC connection, opening dictionary files, safe file replacing (`ReplaceFile`, `RecoverFile`), and at boot
  `GiveGameItsMemory`: raises the game's commit limit by the plugin's share and patches every memory-question system call in the
  game's code (`mem_hooks.s` + `core/mem_share.cpp`; all calls or none).
- `plugin/Sources/screen_ui.cpp`: drawing on the console's screens. `framework_fixes.cpp`: linker wraps around CTRPF.
- `plugin/Sources/core/` (platform independent, built natively for the tests):
  - reading: `text_spot.cpp` (the spotter), `local_ocr.cpp` (the recognizer), `textlines.cpp` (lines → paragraphs, furigana dropped),
    `correct.cpp` (dictionary picks among uncertain kanji), `team.hpp` (cores sharing one job), `textbox.cpp` (the box reader, only for
    when the spotter can't load);
  - dictionaries: `dict.cpp` (dict.bin and `.ktd`), `search.cpp` (`scanWordAt`: the words at a place in the text), `deinflect.cpp`,
    `meta_dict.cpp` (`.ktm` pitch / frequency files), `entry_layout.cpp`;
  - screens: `lookup_view.cpp`, `menu_view.cpp`, `ui_text.cpp`, `hotkeys.cpp`; also `known_words.cpp` (known.txt searched on the SD
    card), `net.cpp`, `bmp.cpp` (BMP / QOI).
- `plugin/Sources/vocr/`: the VOCR runtime from bee-san/vita-vn-ocr (GPL; model weights non-commercial; credit
  vita-vn-ocr wherever its components are mentioned in user-facing docs), with our ARM11 kernels.
- `tools/`: `make_dicts.py` (the simple dictionary builder; never touches the SD card: owner's choice), `build_dict.py` + `yomitan.py`
  (the converter), `ocr_server.py` (the PC side of Make Anki cards and "Get them from my PC"; it says "OK" to a word only once that word
  is on disk in `waiting_cards/`, since the 3DS may then forget it), `mine.py` (the same over ftpd / SD), `enrich.py`, `picture.py`
  (screenshots without Pillow, which is optional).
- Formats (`tools/build_dict.py`'s header): `.ktd` version 4 = the keys in sorted 4 KB blocks (finding a word is one read), the entries (each a
  machine line: forms, POS mask, rank; + display runs), a tag table and title. Version 3 files (dict.bin v2's layout for the keys) still open.
  `.ktm` = sorted "expression TAB reading" → value records in 4 KB blocks, readings in hiragana. The plugin opens the first `.ktd` in
  `dicts/` by name (else dict.bin); Select opens the next for that lookup only.

## Testing

- Native: `make -C tests test_core test_ui test_wrap test_ocr_core test_memshare test_display test_meta test_switch test_swapver`
  (ASan / UBSan; `make clean` first after a change in `vocr/` or to the Makefile). `test_core` / `test_ui` / `test_wrap` take a dict.bin or .ktd;
  `test_display` a dict.bin and the .ktd built with it (`build_dict.py ... -o dict.bin --dicts-out jitendex.ktd`); `test_meta` a .ktd and .ktm;
  `test_switch` two .ktd. Locally `test_meta` / `test_switch` need `ASAN_OPTIONS=alloc_dealloc_mismatch=0` (as in CI).
  The release / alpha-dev assets serve as inputs.
- Python: `tests/test_*.py`, as build.yml runs them; **run them all before a push that touches `tools/`** (`test_mine.py` needs `pyftpdlib`).
- `tests/build_memhooks_arm.sh`: the memory-hook stand-ins under qemu-arm (`apt-get install gcc-arm-linux-gnueabihf
  g++-arm-linux-gnueabihf qemu-user` works here).
- `tests/build_kernels_arm.sh`: every ARM11 assembly routine in `vocr/` against plain C, under qemu-arm. Run it after any change there;
  then the backtest below, on the ARM build.
- Converter changes: rebuild Jitendex and JMnedict with the old and new `tools/` (sources: the URLs in build.yml), one at a time
  (memory), and compare; changes to Jitendex's output are reported entry by entry.
- `tests/ocr_cli.cpp` / `bench_cli.cpp`: the whole screen reader on screenshots, natively; `tests/build_arm_cli.sh`: the same for
  the 3DS's CPU under qemu-arm. `tests/bench_lookup.cpp`: lookups moved through word by word: SD card reads, and a trace of everything
  shown to diff old against new.
- **Backtest:** every screenshot in both cards' `shots/` (QOI decoded with `mine.py`'s `open_screenshot`; ~670 screens), old vs new CLI,
  diff the `PARAGRAPH` / `FAILED` lines. The quickest way to get them here is one zip the owner makes of `shots/` on the card.

## Current state (2026-12-28)

- `main` = **1.3.0** (released 2026-12-27; the plugin's code is 3d5f156's: the speed pass and `.ktd` version 4). `alpha` and `test` have
  on top of it: the menu's own hotkey (`key_menu` in settings.txt; Select by default, never off) and Select
  allowed for reads. `test` also has `ReleaseWait` (80 ms with nothing held at all), which `alpha` has taken out again: the owner found the
  game hung while any button was held; `WaitForRelease` now waits for A, B and touches only. Only `alpha` has `GiveGameItsThreads` (Bowser's
  Inside Story DX no longer stops at its first giant battle).
- The next version is **1.3.1** (owner, 2026-12-28); its CHANGELOG entry is still to be written by the owner.
- Both cards have b0ecc4f (`alpha`), run on both consoles on 2026-12-28 (8 games on the New 3DS, 3 on the Old 3DS XL, no crash with it): it waits for the owner's word to go to `test`. Both have alpha-dev's version 4 .ktd files. The laptop's `tools/build_dict.py` is in step with it.

## Open

- **B that closes the menu reached the game**: a tester's report on 1.3.0 (2026-12-28); the owner couldn't reproduce it, and the menu and a lookup
  close through the same `WaitForRelease`. Suspects: a second B tapped while backing out of a submenu (nothing looks again in the wait's
  last 80 ms), the game acting on Select (it sees the press that opens the menu), a button that bounces. Any fix must not make the game
  hang while other buttons are held. To ask: game, console, what the game did.
- **HOME can still stop the HOME Menu in an extended-memory game on an Old 3DS** (0xD8C3FBF3), rarely: once (Ultra Moon, 2026-12-28, 1.3.0's code),
  right as HOME was pressed, against 17 times it worked. No `swap: out` line: Luma never asked for the memory, or too late. Not from 1.3.1's changes.
  `docs/dev-history.md`, 2026-12-28, Old 3DS.
- **Luma's loader stops (0xD86007F3) starting a game**, sometimes, after closing one and opening it again at once: the plugin was
  never told the first one closed (no "exit:" line). Fix options, for the owner to choose: `docs/dev-history.md`, 2026-12-18.
- "Get them from my PC" in a game without a Wi-Fi connection says "could not open a socket (error -115)": it should say so plainly.
- Game audio is sometimes silent for a few seconds after a lookup closes (likely the game's sound engine after CTRPF's pause).
- One screen of a both-screens read can fail without a message when the other one read (rare).
- To see on the console: with 3d5f156, saving a word and settings kept after the game is closed; a card made without Pillow, with the real 3DS; Make Anki cards with
  Anki closed; a screenshot after a lid close; Y / A after L/R; saving the same word from a second dictionary; Select early in a
  lookup; saving from DOJG. Old 3DS only: HOME and back into the same game, and from one game to another (no 0xE0A01BF5); System
  Settings; Dragon Quest XI (a tester).

## Decided against (don't offer again)

- On an Old 3DS, opening the web browser over a game freezes the console: won't fix. Closing an extended-memory game shows Luma's own
  error and restarts: not ours.
- Checking free memory before a dictionary is opened; the five further speed-ups at the end of `docs/dev-history.md`'s notes for
  2026-12-22.

## Owner decisions pending

One release tag per version (all releases use `latest` now); saying so when one screen of a both-screens read fails; splitting NHK's
combined terms such as 「聞く，聴く」 (~60 more common words with pitch); every core on each line; prebuilt dictionaries in releases; a
workflow diagram in the README; drawing the entry before its pitch / frequency lines (the first frame sooner).
