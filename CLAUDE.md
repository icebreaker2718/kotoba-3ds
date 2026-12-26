# Kotoba3DS: notes for working on this repo

A Luma3DS / CTRPluginFramework (CTRPF) plugin that reads a game's screen on the console (VOCR OCR), looks words up
in dictionaries on the SD card and saves them; PC tools build the dictionary files and turn saved words into Anki
cards. The README is for users; this file is for whoever works on the code. It holds what is true now: the dated
history (measurements, console results, options chosen or declined) is in `docs/dev-history.md`.

## Standing rules (from the owner)

- **All new work goes to the `alpha` branch**, unless the owner says otherwise for a change. **Never push to `test`
  or `main` without the owner's permission**, docs-only changes included. Work moves from `alpha` to `test` only when
  the owner says so, and from `test` to `main` only after the owner has confirmed it on real hardware and says to merge.
- **Every change to `alpha` goes on the owner's SD card** when it's connected (the `alpha-dev` build, below).
- `alpha` and `test` have separate histories: to bring `alpha` up to `test`, commit `test`'s tree on `alpha`
  (`git rm -r . && git checkout origin/test -- .`), no force push.
- **When unsure about a design decision, stop and ask** before building it.
- **Anonymity:** no personal information (names, home paths, emails) in commits or files.
- **Commits** are authored `Claude <noreply@anthropic.com>` and end with the attribution lines the session gives.
  The owner's own edits made in GitHub's web editor (e.g. 33b1e4b, 8a36095, 01d637b, 590b87a) are theirs: never
  rewrite or re-author them, even if a hook flags them as unverified.
- **OCR changes are backtested** against every saved screenshot before they go to `test` (see Testing), and the
  result is reported: how many screens changed, better or worse. Changes that must not change what is read (speed,
  memory) are checked byte-identical instead.
- Releases: a version bump (plgInfo + PluginMenu in main.cpp), a CHANGELOG entry, UPDATING.md steps when users must do
  more than replace files; the owner reviews them before the merge to main.

## Constraints the code lives under

- **Memory:** the plugin has a 5 MiB block (plgInfo `MemorySize`; Luma takes 2 / 5 / 10 MiB only); the heap is ~3.5 MB
  after code. After the first read ~290-400 KB is free (466 KB on the Old 3DS XL, 2026-12-22), often in pieces. So what every read needs is taken once at the
  first read and kept: the model + the workers' block (564 KB with 3 workers, also lent to the spotter, the text-box
  search and the socket service), the picture pool (`g_picPool`, 337 KB), the grey copies (`g_greyPool`, 169 KB),
  the glyph cache and the font metrics (96 + 8 KB), the dictionary's block cache and recent-answer caches (fixed blocks, 144 KB), the entry layout's
  memory (~42 KB). Big allocations during a session are avoided; files are read in pieces (`ForEachLine`).
- **A failed allocation aborts the plugin:** built with `-fno-exceptions`, no operator new override. Anything sized by
  a file's contents must be capped before it is allocated.
- CTRPF's own tasks have **4 KB stacks**: big buffers only on threads the plugin makes (the screenshot writer has 32 KB).
- 3DS file system: **renaming onto an existing file fails** (remove first); SD writes are slow (the first file made
  in a session took 1-3.5 s with ~650 files in shots/).
- **The plugin is only built by CI** (no devkitPro here): main.cpp can't be compiled locally; everything in core/ is
  built and tested natively. CTRPF is pinned (`CTRPF_COMMIT` in install-ctrpf.sh) and the plugin job fails unless the
  3gx starts with `3GX$0002`: a build whose size jumps without a code change means a different toolchain.
- When the game closes, the plugin's memory may already be going away: nothing is freed then (`Leaky()`), and
  `OnGameExit` only waits for the screenshot writer (up to 8 s, raised to the game's priority) and puts the commit
  limit back. It runs from CTRPF's process event callback (`OnProcessEvent`): the pinned CTRPF never calls
  `OnProcessExit()`, so before 2026-12-16 neither ever happened. That callback is on CTRPF's event thread: what it
  shares with the plugin's own (`g_shotThread`, `g_shotDeferred`) is guarded by `g_shotLock`, never held while waiting.
- **Core 1 belongs to the game:** CTRPF's scheduler starts an idle worker there before the game runs, and early games
  (Ocarina of Time 3D, Ridge Racer 3D, Pac-Man & Galaga Dimensions) then fail to start their sound thread (ErrDisp
  0xE0A01839). `framework_fixes.cpp` moves that worker to core 0 through linker wraps (Makefile; CI checks they are
  linked). Never put a thread or a `Task::SysCore` task on core 1 before the game has started.
- **The link to Luma's plugin loader** (port `plg:ldr`) takes one connection at a time and can still be busy with Luma's
  own when CTRPF asks, once, before the game: `framework_fixes.cpp` retries for up to 2 s, and answers "no event" if it
  never came (CTRPF read address 0 in `PLGLDR__FetchEvent` ~5 s into the game). The log says when it took more than one try.
- **Old 3DS** (one plugin file for every model; differences are decided at run time):
  - Luma takes the block from the SYSTEM region, but mapped into the game it still counts against the game's commit
    limit, so the game needs `GiveGameItsMemory` there too. `blockOutsideAppRegion` (mem_share.cpp) tells the two apart
    by measuring, not by model. Luma resets the limit between games on a New 3DS only.
  - The plugin stays in memory while the HOME Menu is open (`SwapNotNeeded: true` in plgInfo, 2026-12-17; CI checks the
    flag), as on a New 3DS. Luma's swap to the SD card can't work with `UsePrivateMemory: true`, which the sockets need:
    the kernel's unmap skips private memory and reports success, and mapping the block again then fails (0xE0A01BF5).
    Events 5 / 6 (memory patches out / in) are for the swap version below. Cost: 5 MiB less for
    what opens over the HOME Menu (the web browser).
  - Extended-memory games (APPMEMALLOC above 64 MB) need those 5 MiB for the HOME Menu itself. Luma reads the memory type from
    the file before our code runs, so there the normal version makes `luma/plugins/<title ID>/Kotoba3DS-swap.3gx`, a
    copy of default.3gx with `UsePrivateMemory` / `SwapNotNeeded` cleared (`core/swap_version`), and restarts the console,
    once per game. The copy compares itself with default.3gx at each start and rewrites itself when they differ (used from the
    next start). No networking in it (`NetStart` says so). A one-game install (any .3gx name in the game's folder; Luma says
    which it loaded: `LoadedPlugin`) has its own file changed in place instead, and refreshed the same way.
  - One core for reading (268 MHz, no L2): `OcrWorkers` = 1, no `RunOnCores` (its first worker is core 2, which an Old
    3DS doesn't have: never call it there with 1).

## Branches, CI and releases

- `.github/workflows/build.yml`: `plugin` (devkitPro + pinned CTRPF), `dictionary` (dict.bin and `dicts/jitendex.ktd`
  from one read of Jitendex, `dicts/jmnedict.ktd`, `dicts/jpdb.ktm`, the OCR model zip (VOCR6 Normal + textspot8 from
  vita-vn-ocr v0.5.0, SHA-256 checked), the native tests on them), `release` (on `main`: the **latest** release, titled
  with plgInfo's version: `Kotoba3DS.3gx`, `jitendex.ktd`, `jpdb.ktm`, `Kotoba3DS-ocr-model.zip`, `Kotoba3DS-SD.zip`; notes link
  CHANGELOG.md and UPDATING.md), `test-release` (on `test`: the **test-build** prerelease, the same files, notes = CHANGELOG.md's newest
  entry; like `release`, one at a time, never over a newer commit's, and only when Jitendex, JPDB and JMnedict all
  downloaded: in force on a branch once it has this build.yml), `alpha-release` (on `alpha`: the `alpha-dev` prerelease "DEVELOPMENT ONLY - do not use", with the plugin,
  the .ktd and .ktm files). `test-release` waits for the dictionary job and its tests (~12 min after a push).
- **Fast alpha builds** (owner's OK, 2026-12-17; alpha only): `alpha-release` publishes the plugin as soon as it is
  built, **before the tests have run**: put it on the card, then still check that the run's `dictionary` job passed and
  tell the owner if it didn't. The compiled CTRPF + 3gxtool and the dictionaries are kept between builds (actions/cache;
  made again when install-ctrpf.sh, the container's compiler / libctru, or build_dict.py / yomitan.py change; bump the
  `v1` in the key when the downloads or build commands in build.yml change). `alpha-dictionaries` replaces the .ktd /
  .ktm files on alpha-dev only when they were built again. The release's notes hold the full commit hash.
- **`test`'s README.md and UPDATING.md point at the test build** (owner, 2026-12-16): the `releases/tag/test-build`
  and `releases/download/test-build/` links, `docs/qr-sd-zip-test.png`, the `kotoba-3ds-test` folder name (what Code →
  Download ZIP gives on that branch), "This is the test version of ...". `alpha` keeps the release's wording. So: moving
  `alpha` to `test`, keep or redo these; merging `test` to `main`, take these two files from `alpha`
  (`grep -n "test-build\|kotoba-3ds-test\|qr-sd-zip-test\|test version" README.md UPDATING.md` must find nothing on `main`).
  The owner edits CHANGELOG.md on `test` on GitHub: bring that back to `alpha` before the next move.
- `Kotoba3DS-SD.zip` (`.github/workflows/sd-zip.sh`): the plugin as `luma/plugins/default.3gx`,
  `3ds/kotoba3ds/dicts/jitendex.ktd` and `jpdb.ktm` (from 1.3.0, instead of `dict.bin`; no pitch accent file: owner,
  2026-12-16) and the OCR zip's `3ds/kotoba3ds/ocr/`, for installing over Wi-Fi with 3dsDL (Files → the zip → Extract → Here at
  `sdmc:/`; it asks Overwrite / Skip for existing files, Skip preselected). The QR codes in `docs/` are fixed URLs
  (`releases/latest/download/…`, `releases/download/test-build/…`): regenerate them only if asset names or tags change.
- Run artifacts can't be downloaded from this environment (their storage host is blocked); release assets can, through
  the REST API (`gh api repos/icebreaker2718/kotoba-3ds/releases/tags/alpha-dev` → asset id → `gh api -H "Accept:
  application/octet-stream" .../releases/assets/<id>`), or `curl -L https://github.com/icebreaker2718/kotoba-3ds/
  releases/download/alpha-dev/<file>`. GraphQL (`gh release download`, `gh run watch`) can be blocked.

## The owner's SD cards and laptop (when linked)

- The owner has two cards, a New 3DS card and an Old 3DS XL card, and both show up as drive `E:`: only one is in the
  laptop at a time, so check which one before writing: only the New 3DS card has a `dict.bin` (and `marked.txt`), only the Old
  3DS card has a game's folder in `/luma/plugins/` (Ultra Moon's, `00040000001B5100`, when that has been started). Alpha builds go on whichever card is connected; say which.
- New 3DS card (as of 2026-12-22): plugin at `/luma/plugins/default.3gx`; data in `/3ds/kotoba3ds/`: `dict.bin`,
  `dicts/` (`jitendex.ktd`, `jmnedict.ktd`; `jpdb.ktm`, `kanjium.ktm`; the owner's DOJG, BCCWJ and NHK files are no longer
  there), `ocr/` (VOCR6.2 + textspot8 and the zip's model cards), `areas.txt`, `mined.tsv`, `shots/` (585 screenshots),
  `known.txt` (+ `known_backup.txt`), `marked.txt`, `settings.txt`, `ocr_log.txt` (+ `ocr_log.old.txt`); crash dumps
  in `/luma/dumps/arm11/` (not a connected folder: ask for it when needed).
- Old 3DS XL card (set up 2026-12-16 for testing Old 3DS support; Luma with config version 3.16): the alpha plugin at
  `/luma/plugins/default.3gx`; in `/3ds/kotoba3ds/`: `ocr/` (VOCR6.2 + textspot8 and the release zip's model cards /
  attribution files), `dicts/jitendex.ktd` (from alpha-dev; it went on as three pieces joined on the laptop by
  `Join dictionary pieces.bat`), `dicts/jpdb.ktm`, `settings.txt`, `known.txt`, `mined.tsv`, `ocr_log.txt`, `shots/` (40);
  `/luma/plugins/00040000001B5100/` holds Ultra Moon's swap version, named `default.3gx` since the file-name test of 2026-12-22
  (it refreshes itself, leave it; if the owner deletes the folder, the plugin makes a copy again: message, restart). Its
  `luma/config.ini` had the plugin loader off: `plugin_loader_enabled` was set to 1 (the only change). Bowser's
  Inside Story DX crashed at start with 131ef74's build, starts and reads since 2b5bbe4; folders asked for:
  `E:\luma` and `E:\3ds\kotoba3ds`.
- The owner's own files, not built by CI: `jk-dojg.ktd` (DOJG v2, book content), `nhk2016.ktm`, `kanjium.ktm`,
  `bccwj.ktm`. Rebuild them from the owner's zips with `tools/build_dict.py` when the converter changes in a way that
  matters to them (older files keep working).
- Writing to the card: stage each file under a **new, unique name** (a reused staged path can write stale content),
  pass the card file's mtime as the guard, and check the size on the card afterwards. A staged file can be at most
  25 MB: a bigger one (jitendex.ktd) is sent with SendUserFile and written by the `file_uuid` that gives (57 MB in one
  piece, 2026-12-16).
- `ocr_log.txt`: a line per read (timings, boxes, heap, text), `boot:` lines (title ID, what the memory fix did),
  `known.txt:`, `meta:`, `dictionary:`, `net:`, `screenshot written/FAILED`, `exit:` lines. Read it first when something
  misbehaves. Past 512 KB it becomes `ocr_log.old.txt` at the next game start.
- The laptop's copy of `tools/` that is used is in `kotoba-3ds-main` in the home folder (the desktop's "OCR server"
  shortcut starts it): keep it in step with the repo when the PC tools change, and leave its `config.json`,
  `imported.json` and `waiting_cards/` alone. `kotoba-3ds-alpha` on the desktop is another copy, for make_dicts.py.

## Code map

- `plugin/Sources/main.cpp`: settings, the Select menu, hotkeys, `ReadScreens` (the reader modes), the lookup loop,
  saving (`SaveWord`, `UndoSave`), screenshots (QOI, written as `.part` on their own thread and renamed when whole),
  lid-close handling, known / marked words, Saved words, Make Anki cards and the PC connection, dictionary files
  (`OpenDict`, `NextDictionary` for Select, `OpenMeta`), file helpers (`ReplaceFile` keeps the old file as `.bak` until
  the new one is in place, `RecoverFile` at start, `ForEachLine`, `RewriteMined`, `AppendLines`), and at boot
  `GiveGameItsMemory`: raises the game's commit limit by the plugin's share, then patches every memory-question
  system call in the game's code (`mem_hooks.s` stand-ins through their own trampolines + `core/mem_share.cpp`; all
  calls or none; refused when a branch lands inside a patched call). Large-memory-mode games (APPMEMALLOC above
  64 MB) are left as they are on a New 3DS.
- `plugin/Sources/core/` (platform independent, built natively for the tests):
  - reading: `textbox.cpp` (flat-colour and shaded text boxes), `text_spot.cpp` (the spotter), `local_ocr.cpp`
    (`localReadScreen` box reader, `readScreenSpot`, `keepLine`), `textlines.cpp` (lines → paragraphs, furigana
    dropped), `correct.cpp` (dictionary picks among uncertain kanji), `team.hpp` (cores sharing one job);
  - dictionaries: `dict.cpp` (dict.bin v1-v2 and `.ktd` v3: keys, fences, display runs, tag table; `sensesFromRuns`
    gives mined.tsv's definition), `search.cpp` / `deinflect.cpp`, `meta_dict.cpp` (`.ktm` pitch / frequency files),
    `entry_layout.cpp` (display runs laid out at the panel's width, no allocation per layout);
  - screens: `lookup_view.cpp` (the lookup: word stops, known-word marks, saves per match and dictionary),
    `menu_view.cpp`, `ui_text.cpp`, `hotkeys.cpp`; `known_words.cpp` (known.txt searched on the SD card by block);
    `net.cpp` (sockets, discovery, streamed replies); `bmp.cpp` (BMP / QOI).
- `plugin/Sources/vocr/`: the VOCR runtime from bee-san/vita-vn-ocr (GPL; model weights non-commercial; credit
  vita-vn-ocr wherever its components are mentioned in user-facing docs), with our ARM11 kernels.
- `tools/`: `make_dicts.py` (the simple builder: every Yomitan zip in `tools/dictionaries/`, mine.py's folder, made
  into `.ktd` / `.ktm` in `for-3ds/` by what it is, only when new or changed (`made.json`: zip size + mtime, a hash of
  build_dict.py + yomitan.py, the ranking frequency zip); it never touches the SD card (owner's choice, 2026-12-16:
  the copying, `--sd` / `--no-copy` and the `z-` naming were taken out), the owner copies the files; `Make 3DS
  dictionaries.bat` at the top runs it), `build_dict.py` (dict.bin, `.ktd` with `--dicts-out`, `.ktm` with `--meta`), `yomitan.py` (Yomitan zips:
  Jitendex's markup, other dictionaries' structured content with their stylesheet, tags), `ocr_server.py` (the PC
  side of Make Anki cards and "Get them from my PC"; it says "OK" to a word, which the 3DS may then forget, only once
  the word is on disk in `tools/waiting_cards/`, where it stays until it has its card: owner's choice, 2026-12-17), `mine.py` (the same over ftpd / SD; `setup`, `known`),
  `enrich.py`, `picture.py` (screenshots without Pillow, which is optional since 2026-12-26: the cards' pictures are PNG
  then instead of WebP). The PC no longer reads screens (2026-12-26: `pick_crop.py`, `ocrprep.py`, `/ocr` and the
  manga-ocr option taken out).
- Formats: `.ktd` = dict.bin v2's layout + a tag table and title; each entry is the machine line (forms, POS mask,
  rank) + display runs. `.ktm` = sorted "expression TAB reading" → value records in 4 KB blocks, readings in
  hiragana (the plugin also asks with the entry's own spelling, for older files). The plugin opens the first `.ktd` in
  `dicts/` by name that opens (else dict.bin); Select opens the next for that lookup only; files that fail to open are
  dropped from the list.

## Testing

- Native: `make -C tests test_core test_ui test_wrap test_ocr_core test_memshare test_display test_meta test_switch`
  (ASan / UBSan). `test_core` / `test_ui` / `test_wrap` take a dict.bin or .ktd; `test_display` a dict.bin and the
  .ktd built with it (`build_dict.py ... -o dict.bin --dicts-out jitendex.ktd`); `test_meta` a .ktd and .ktm;
  `test_switch` two .ktd. Locally `test_meta` / `test_switch` need `ASAN_OPTIONS=alloc_dealloc_mismatch=0` (as in CI).
  The release / alpha-dev assets serve as inputs (`curl -L .../releases/download/alpha-dev/jitendex.ktd`).
- `tests/build_memhooks_arm.sh`: the memory-hook stand-ins under qemu-arm (`apt-get install gcc-arm-linux-gnueabihf
  g++-arm-linux-gnueabihf qemu-user` works here).
- Python: `tests/test_display_runs.py` (converter), `tests/test_mine.py` (needs `pyftpdlib`), `tests/test_server.py` (the plugin's network code
  against ocr_server.py),
  `tests/test_make_dicts.py` (made-up zips), `tests/test_card_queue.py` (ocr_server.py killed with words waiting; with and
  without Pillow), `tests/test_picture.py` (picture.py against Pillow).
- Converter changes: rebuild Jitendex and JMnedict with the old and new `tools/` (sources: the URLs in build.yml) and
  compare; changes to Jitendex's output are reported entry by entry.
- `tests/build_kernels_arm.sh` (`test_vocr_kernels.c`): every ARM11 assembly routine in `vocr/` against plain C on random
  numbers, under qemu-arm (CI runs it too). Run it after any change there; then the backtest below, on the ARM build.
- `tests/ocr_cli.cpp` / `bench_cli.cpp`: the whole screen reader on screenshots, natively (-O2, no sanitizers, all of
  core/ + vocr/); `tests/build_arm_cli.sh`: the same for the 3DS's CPU under qemu-arm.
- `tests/bench_lookup.cpp` (built as bench_cli): lookups opened on texts read (bench_cli's spotter output), moved
  through word by word: SD card reads per open / move / idle by file (dictionary, known.txt, .ktm), font lookups, and a
  trace of everything shown (entry spans, known marks, pixel hashes) to diff old against new. ARM11 instruction counts
  of small routines: `qemu-arm -one-insn-per-tb -d exec -D /dev/stdout prog | grep -c ^Trace`.
- **Backtest:** every screenshot in both cards' `shots/` (QOI decoded with `mine.py`'s `open_screenshot`; 668 screens in
  625 files on 2026-12-22, mostly Mario & Luigi: Dream Team), old vs new CLI, diff the `PARAGRAPH` / `FAILED` lines. The
  quickest way to get them here is one zip the owner makes of `shots/` on the card.

## Current state (2026-12-26)

- `alpha` since that move: Pillow optional, the PC's screen reading gone, and the dead code taken out (kanji parts, typed search,
  known.txt in memory, speed-test hooks; `docs/dev-history.md`). Its plugin (adb7881) is on the New 3DS card since 2026-12-26,
  not started yet; the Old 3DS card still has 9def7a8's. The laptop's `kotoba-3ds-main/tools` is in step with `alpha`.
- `test` was brought up to `alpha` on 2026-12-22 (the owner's OK): the swap version for the Old 3DS's extended-memory games
  (`core/swap_version`), the speed pass of 2026-12-22 and the second Gemini review's fixes (`docs/dev-history.md`). The plugin's
  code is 9def7a8's, on both cards on 2026-12-22, run in Ultra Moon on the Old 3DS XL and in several games on the New 3DS
  (2026-12-26: reads, a saved word, Make Anki cards). CHANGELOG.md for this move is the owner's to write, on `test`
  (`alpha`'s "Test fix 2" entry is only a draft).
- `main` = **1.2.0**. `test` = **1.3.0** (moved 2026-12-16, then alpha 31c968e as a1805b1 on 2026-12-17, the
  owner's OK both times; then the owner's own CHANGELOG.md edits, up to 3a13336): 1.2.0 + full dictionary entries (`.ktd`), several dictionaries (Select), pitch
  accent and frequency files (`.ktm`), stylesheet-aware conversion, the box search in the recognizer's memory, and two
  rounds of review fixes (outside audits checked claim by claim). On the console up to 85a4ed7 (2026-12-05 to 12-12,
  Bowser's Inside Story DX only): no errors, free before a read ~294 KB, flat; Select switches 11-113 ms.
- Since then (these builds have run on both consoles, see Still to do for what hasn't been seen): saves tracked per match and dictionary; Saved words / Make Anki cards
  never hold mined.tsv whole (the menu lists the newest 64 KB of words); screenshots written as `.part` then renamed;
  a word whose screenshot is gone becomes a card without it; 8 s exit wait (also for a screenshot put off by a lid
  close); limits on header-driven sizes in `.ktd` / `.ktm` / known.txt; long entries cut instead of refused; the
  `ocr_log.txt` rotation; converter fallbacks (Jitendex adds 19 explanation-only words such as 々 and こじらせ女子;
  every other Jitendex and all JMnedict entries unchanged); `mine.py setup` saves the Kotoba3DS note type's fields;
  the *Known words in green* setting (`known_green`, on by default; off skips the known-word checks and the green,
  saves still go to known.txt); *Text boxes only* removed (an old `fast=` in settings.txt is ignored; the box reader
  is left only for when the spotter can't load); the Select menu's help texts and How to use cut down.
- Speed pass (2026-12-14, nothing shown or read differently; `docs/dev-history.md`): pitch / frequency answers of
  the next words fetched while the player reads and remembered per lookup, repeated .ktm reads skipped; the first
  entry laid out once instead of three times; one font lookup per character measured instead of two; the kept
  picture painted through per-channel tables, 16-bit fills a halfword at a time; the spotter's grey copy straight
  from the screen. Then (owner's choices): no second "Reading the screen..." box when every core reads the lines;
  a lookup that starts with a number also looks it up with the number in kanji (`scanWordAt` / `kanjiNumberAt` in
  search.cpp: 2人 as 二人, 20歳 as 二十歳, 1,000円 as 千円; those matches first, then the plain ones; the
  surface stays as written, so the highlight, the sentence and mined.tsv's query show 2人; the word stops follow it,
  so 2人 is one word; the OCR's own dictionary checks and chunkText are unchanged).
- Speed pass for the Old 3DS (2026-12-22, nothing read or shown differently; `docs/dev-history.md`): the OCR runtime's
  loops rewritten for the ARM11's pipeline (the owner: the model files are off limits, the engine's code isn't), text
  drawing (font metrics remembered, glyphs scaled twice as fast), painting, deinflection by last character, line checks that stop
  once settled, "line k of n" at most twice a second. Measured on the Old 3DS XL: the same screens read 30-35% quicker, the spotter 39%.
  Five further speed-ups that would change how the plugin works were offered and **all declined** (owner, 2026-12-22; listed
  at the end of that day's notes): don't build them.
- `tools/make_dicts.py` (2026-12-16, option 1 of four the owner was offered: a folder + one command / a .bat; not
  chosen: part of mine.py, a window app / packaged .exe, a web page): on the real Jitendex + JPDB zips its
  jitendex.ktd is byte-identical to CI's alpha-dev file (~100 s for Jitendex, JMnedict and JPDB here).

## Still to do

- Pillow optional in the PC tools (alpha, 2026-12-26; not on `test`): a card made without Pillow with the real 3DS and Anki.
- Old 3DS: Bowser's Inside Story DX starts and reads (Old 3DS XL, 2026-12-16: one screen 1.4-2.1 s, both 3.1-3.3 s;
  the spotter 613 / 811 ms of it); Ocarina of Time 3D and Mario & Luigi RPG 3 DX one after the other, known words from
  the PC, a saved word and its Anki card (2026-12-17, 20689dc). Not seen yet: reads after HOME and back into the same
  game. No default hotkey there (no ZL / ZR; owner's choice, 2026-12-16): the README says to set one.
- The speed pass of 2026-12-22 (02ee926) on the Old 3DS XL (10 reads with text, 2 games, `docs/dev-history.md`): reads 30-35% quicker,
  nothing failed. Still to see: drawing after a move (29 ms over the only 29 moves; estimated 24), a longer session, Ultra Moon
  (its copy updated itself, used from the next start). On the New 3DS (5 reads with text, 3 games): spotter 101 -> 63 ms top, 79 -> 50
  touchscreen, nothing failed. No speed numbers in CHANGELOG.md
  (owner, 2026-12-22: 1.3.0 is the first version for the Old 3DS).
- To confirm on the console: System Settings on an Old 3DS with the two fixes of 2026-12-17 in `framework_fixes.cpp`
  (Ocarina of Time 3D starts and reads there: ocr_log.txt, 20689dc).
- To confirm, Old 3DS: no "Couldn't map exe memory block" (0xE0A01BF5) any more after switching from one game to another
  (the owner's steps: Ocarina of Time 3D, HOME, Mario & Luigi RPG 3 DX), and HOME and back into the same game.
- Open (seen on the Old 3DS, 2026-12-17 and 12-18): Luma's loader stops (process `loader`, 0xD86007F3) starting a game
  because the one before was never released. Second time (crash_dump_00000004, 8cf805a): 大逆転裁判 (000400000014AD00)
  loaded again ~50 s after a read, with no "exit:" line: the plugin was never told the game closed. Likely Luma 13.5's
  `ExitProcessHook`, which signals the exit only when its plugin status is RUNNING (the `svcTerminateProcess` hook also
  takes INHOME): Rosalina then keeps its handle to the game and the plugin block. Not model-specific; a New 3DS has room
  for the next game's code, so it would fail later or not at all. The owner's steps: close it from the HOME Menu, open it again at once;
  it happens only sometimes (reproducible). Waiting
  ~10 s before opening it again doesn't help (2026-12-18): the closed game is never released, until a restart. Fix
  options (owner to choose) in `docs/dev-history.md`, 2026-12-18.
- Tester, 大逆転裁判 (000400000014AD00) stops at every start with 1.3.0 (since 2026-12-18, ErrDisp 0xD900458B: FS hash
  check failed): not ours; the cartridge's data doesn't read correctly. The same with the plugin loader off (starts with no
  "boot:" line) and with the update (Ver. 1.2) downloaded again. Without the update, Luma's loader stops with
  0xD9004587 (hash check failed) reading the game's code from the cartridge, before it gets to plugins. GodMode9's
  verify fails on the cartridge too (Content0, the game itself), with neither Luma nor the plugin running. Nothing to do
  here; left for the tester: clean the contacts, another console, a cartridge refresh tool (`docs/dev-history.md`, 2026-12-21).
  The panic address is the same as the loader stop above, the error code is not: a separate problem.
- Old 3DS, extended-memory games (the 80 MB mode): **HOME stopped the HOME Menu** there (ErrDisp 0xD8C3FBF3, out of memory;
  Dragon Quest XI for a tester, Pokémon Ultra Moon on the owner's Old 3DS XL, 2026-12-21; not with the loader off). Fixed with
  the swap version (core/swap_version, `SetUpSwapVersion`; the owner's choice of two, 2026-12-21; not chosen: a
  separate plugin for every Old 3DS game). Seen in Ultra Moon on the Old 3DS XL (d4c01d6, b971ef8;
  2026-12-21 and 12-22): the self-made copy, the message, the restart, HOME and back, a normal game next, the copy's refresh
  after an update, *Make Anki cards* refusing there; a one-game install (1cbe102: `Kotoba3DS.3gx` in the game's folder, no
  default.3gx, its flags changed in place by `FlagSwapVersion`), also under another file name (9def7a8, `LoadedPlugin`). Still to
  see: Dragon Quest XI (the tester), this build on a New 3DS (nothing of it should run there). On `test` since
  2026-12-22. Closing such a game from HOME shows
  Luma's own "A console reboot is needed to close extended memory games" (0xD86007F3) and restarts: not ours to change.
- Old 3DS, Ocarina of Time 3D: *Known words → Get them from my PC* failed twice with "could not open a socket (socket,
  error -115)" (2026-12-17): newlib's 115 is ENETDOWN, so likely no Wi-Fi connection in that game; it worked in Mario &
  Luigi RPG 3 DX a minute later. Not looked into; the message should at least say it.
- Known, won't fix (owner, 2026-12-17): on an Old 3DS, opening the web browser over a game freezes the console (restart
  needed). Likely the 5 MiB that stays with the plugin since `SwapNotNeeded`; not checked, nor whether it froze before.
- On a New 3DS: the exit wait for a screenshot and the limit put back run for the first time with this build.
- New 3DS, 1.3.0 test build (ocr_log.txt, 2026-12-17): four normal-memory games start with the memory fix (0004000000060600,
  ...108800, ...1AE200, ...0EC200), the first three read, one word saved; no new crash dump. Then 458d236 (2026-12-17): seven games
  started and read, every one linked to Luma's loader at the first try, known words from the PC, a saved word, free
  memory flat at ~300 KB, nothing failed; the owner says everything works well there.
- The Gemini review's fixes: both cards had 8cf805a (2026-12-17). Old 3DS XL: 9 game starts with it (reads, screenshots, a
  saved word, known words from the PC, the limit put back at every exit). New 3DS: run with 8c12aa5, the same but for the
  "exit:" line: two words saved, the game closed right after the first and its screenshot whole on the card all the same,
  and Make Anki cards with the real Anki and the queue on disk (every word has its card, `waiting_cards/` empty). To
  see: a screenshot after a lid close; Make Anki cards with Anki closed (done with a stand-in only).
- On the console: Y / A after L/R; saving the same word from a second dictionary; Select
  early in a lookup; saving from DOJG (definition in mined.tsv); Saved words and Make Anki cards on this build.
- 1.3.0 to `main`: after the owner confirms it on hardware and says to merge (README.md and UPDATING.md from `alpha`,
  CHANGELOG.md from `test`).
- Known, not fixed: game audio is sometimes silent for a few seconds after a lookup closes (likely the game's sound
  engine after CTRPF's pause; the screenshot write is a smaller suspect). One screen of a both-screens read can fail
  without a message when the other one read (rare since the grey copies are kept).

## Owner decisions pending

Declined 2026-12-22: checking free memory before a dictionary is opened (one of ~1.6 million keys, estimated, would abort the
plugin on a New 3DS; Jitendex has 0.6, JMnedict 0.7).

One release tag per version (all releases use
`latest` now); saying so when one screen of a both-screens read fails; splitting NHK's combined terms such as
「聞く，聴く」 (~60 more common words with pitch); every core on each line; an easier dictionary builder or prebuilt
dictionaries in releases (the simple builder is done: `make_dicts.py`); a workflow diagram in the README; from the 2026-12-14 speed pass: drawing the entry
before its pitch / frequency lines (the first frame sooner by the .ktm reads).
