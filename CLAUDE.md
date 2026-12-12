# Kotoba3DS: notes for working on this repo

A Luma3DS / CTRPluginFramework plugin that reads a game's screen on the console (VOCR OCR),
looks words up in an on-SD dictionary and saves them; PC tools turn saved words into Anki
(Lapis) cards. The README describes the features and setup for users; this file is for whoever
works on the code.

## Standing rules (from the owner)

- **All new work goes to the `alpha` branch** (owner, 2026-11-03), unless the owner explicitly says
  otherwise for a change. **Never push to `test` or `main` without the owner's permission**: that
  includes docs-only changes. Work moves from `alpha` to `test` only when the owner says so, and
  from `test` to `main` only after the owner has confirmed it on real hardware and says to merge.
- **Every change to `alpha` goes on the owner's SD card** when it's connected (the `alpha-dev`
  build, below).
- `alpha` and `test` have separate histories: to bring `alpha` up to `test`, commit `test`'s tree
  on `alpha` (`git rm -r . && git checkout origin/test -- .`), no force push. CI publishes each alpha build as the `alpha-dev`
  pre-release, titled "DEVELOPMENT ONLY - do not use" (the owner's OK, 2026-10-28): run artifacts
  can't be downloaded from this environment (their storage host is blocked), release assets can.
  Fetch it through the REST API (as below, tag `alpha-dev`).
- **When unsure about a design decision, stop and ask** before building it.
- **Anonymity:** no personal information (names, home paths, emails) in commits or files.
- **Commits** are authored `Claude <noreply@anthropic.com>` and end with the attribution lines the
  session gives. The owner's own README edits made in GitHub's web editor (e.g. 33b1e4b,
  8a36095) are theirs: never rewrite or re-author them, even if a hook flags them as unverified.
- **OCR changes are backtested** against every saved screenshot before they go to `test`
  (see below), and the result is reported: how many screens changed, better or worse.
- After a change is on `alpha` (or, with permission, `test`), put that build on the owner's SD card
  when it's connected.

## Branches, CI and releases

- `.github/workflows/build.yml`: jobs `plugin` (devkitPro + CTRPF), `dictionary` (builds
  `dict.bin`, ~7 min; also zips the OCR models: VOCR6 Normal + textspot8 from vita-vn-ocr v0.5.0, SHA-256
  checked), `release` (on `main`: the **latest** release, titled with the version from
  `plugin/Kotoba3DS.plgInfo`, with `Kotoba3DS.3gx`, `dict.bin`, `Kotoba3DS-ocr-model.zip`, `Kotoba3DS-SD.zip`; its
  notes link CHANGELOG.md and UPDATING.md), `test-release` (on `test`: the **test-build** prerelease with the
  plugin, `Kotoba3DS-ocr-model.zip` and `Kotoba3DS-SD.zip`; its notes are CHANGELOG.md's newest entry, links made
  absolute), `alpha-release` (on `alpha`: `alpha-dev`).
- `Kotoba3DS-SD.zip` (`.github/workflows/sd-zip.sh`): plugin as `luma/plugins/default.3gx`, `3ds/kotoba3ds/dict.bin`
  (the same run's build) and the OCR zip's `3ds/kotoba3ds/ocr/`, for installing over Wi-Fi with 3dsDL (owner's
  choice, 2026-10-30): Files → the zip → Extract → Here at `sdmc:/`. 3dsDL (checked in its source at 04f3c98): a zip
  with several top-level folders offers Here / New Folder, makes missing folders, reads deflate, asks Overwrite /
  Skip Them (Skip preselected) for existing files; its "Ask to Extract" after a download is off by default. The
  QR codes in `docs/` (README, release notes) are fixed URLs: `releases/latest/download/…` and
  `releases/download/test-build/…`; regenerate them only if the asset name or tags change.
- The plugin is only built by CI (no devkitPro locally). Download assets through the REST API;
  GraphQL (`gh release download`, `gh run watch` output) can be blocked:
  `gh api repos/icebreaker2718/kotoba-3ds/releases/tags/test-build` → asset id →
  `gh api -H "Accept: application/octet-stream" repos/icebreaker2718/kotoba-3ds/releases/assets/<id> > file`.
- `test-release` waits for the `dictionary` job, so a test build appears ~10 min after a push.

## The owner's SD card and laptop (when linked)

- SD card (drive `E:` on the laptop): plugin at `/luma/plugins/default.3gx`; data in
  `/3ds/kotoba3ds/` (`dict.bin`, `ocr/` (`VOCR6.2_N_w8g2.vocr`, `textspot8_t64n8c16_w8.vtsp`, `VOCR5_N_w8.vocr`), `areas.txt`, `mined.tsv`, `shots/`, `known.txt`,
  `marked.txt`, `settings.txt`, `ocr_log.txt`); crash dumps in `/luma/dumps/arm11/`.
- Writing to the card: stage the file under a **new, unique name** each time (reusing a staged
  path can write stale content) and check the size on the card afterwards.
- `ocr_log.txt` has a line per read (timings, boxes found, heap, text) and `boot:` lines with the
  game's title ID and what the memory fix did. Read it first when a game misbehaves.
- The laptop has a copy of `tools/` (ask the owner where); keep it in step with the repo when the
  PC tools change, and leave its `config.json` and `imported.json` alone.

## Code map

- `plugin/Sources/main.cpp`: menus, hotkeys, `ReadScreens`, saving, screenshots (QOI, written on
  their own thread), lid-close handling, known words, network to the PC, and at boot
  `GiveGameItsMemory` (raises the game's commit limit by the plugin's 5 MiB, then patches the
  game's memory system calls so the plugin's share is left out of their answers: `mem_hooks.s`
  stand-ins reached through their own trampolines (not CTRPF hooks) + `core/mem_share.cpp`,
  tested by `tests/test_memshare.cpp` and `tests/build_memhooks_arm.sh` under qemu).
- `plugin/Sources/core/` (platform independent, also built natively for tests):
  `textbox.cpp` (finds flat-colour text boxes; grows shaded ones), `local_ocr.cpp`
  (`localReadScreen`: reads each box, dedupes overlapping boxes, whole-screen fallback),
  `textlines.cpp` (lines → paragraphs, furigana and scraps dropped), `correct.cpp` (dictionary
  picks among uncertain kanji), `search.cpp`/`deinflect.cpp`/`dict.cpp` (lookup),
  `lookup_view.cpp` (the lookup screens), `known_words.cpp`, `bmp.cpp` (BMP/QOI).
- `plugin/Sources/vocr/`: the VOCR runtime from bee-san/vita-vn-ocr (GPL; model weights
  non-commercial).
- `tools/`: `ocr_server.py` (the 3DS sends saved words; makes cards, serves known words),
  `mine.py` (same over ftpd/SD; `setup`, `known`), `enrich.py`, `yomitan.py`, `build_dict.py`.

## Testing

- Native tests: `make -C tests test_core test_ocr_core test_ui test_wrap`, then run each;
  `test_core` and `test_ui` take the path of a real `dict.bin` (download it from the latest
  release). Python: `tests/test_mine.py`, `tests/test_ocr.py`, `tests/test_builder.py`, ...
- `tests/ocr_cli.cpp`: runs the whole screen reader on a BMP:
  `ocr_cli <model.vocr> <screenshot.bmp> <dict.bin>`; prints `PARAGRAPH:` and `LINES:` lines.
  Build it natively for backtests (-O2, no sanitizers, all of `plugin/Sources/core/*.cpp` plus the
  `vocr/*.c` files); printing the boxes from `findTextBoxes` helps.
- `tests/build_arm_cli.sh`: the same CLI for the 3DS's CPU, run with `qemu-arm`. Check OCR changes
  give the same result there.
- **Backtest:** stage every screenshot from the SD card's `/3ds/kotoba3ds/shots/` (BMPs, and QOI
  files decoded with `tools/mine.py`'s `open_screenshot`), run the old and new CLI over all of
  them, and diff the `PARAGRAPH`/`FAILED` lines. About 320 screens so far, mostly Mario & Luigi:
  Dream Team, plus Pokémon Sun/Moon and Ace Attorney.

## Open items (checked against the code and the owner's ocr_log.txt, 2026-12-12)

This list is the current one; the dated history under "Status" below keeps notes as they were written, and some
items it calls open or untried were settled later (see the end of this section). `main` = `test` = **1.2.0**
(plgInfo and PluginMenu both 1.2.0); `alpha` = 1.2.0 + full dictionaries, pitch / frequency files and the audit
fixes, last on the owner's console 85a4ed7 (2026-12-05 to 12-12, Bowser's Inside Story DX only, no errors).

Bugs and gaps (confirmed in the code):
- **Make Anki cards on the console can get stuck on a word whose screenshot is gone.** `SendWordToPc` fails the
  word ("screenshot ... is missing") when the PC asks NEED_SHOT and shots/<name> can't be opened, so it stays in
  mined.tsv and fails every time; and `MakeCards` stops after 3 failures with nothing sent (`failed >= 3 && sent +
  already == 0`), so three such words at the front block every later word. A screenshot goes missing when the game
  closes before the background write ends, or a failed write is removed (`ShotDone`). mine.py (ftpd / SD) only
  prints "not found" and makes the card without it.
- **The wait for a screenshot at game exit is 3 s** (`OnProcessExit`); the first screenshot of a session took
  1.1-3.5 s on the owner's console (log, Nov-Dec), later ones ~0.4 s (shots/ holds ~650 files).
- **`mine.py setup` with note_type "Kotoba3DS"** creates the note type and sets `a["fields"] = KOTOBA_FIELDS` in
  memory only: main() never writes config.json back, so imports keep the default (Lapis) field names, which the
  Kotoba3DS note type doesn't have (AnkiConnect then has an empty first field), and a second `setup` exits with
  "has no field(s)". Only the undocumented path: README's setup uses Lapis.
- **ocr_log.txt has no size limit** (`WriteLog` appends, nothing trims it): 1.15 MB on the owner's card. Costs SD
  space only.
- **One screen of a both-screens read can fail silently**: `ReadScreens` skips a screen whose grey copy is missing
  ("not enough memory for the picture") when the other screen read; firstError is only shown when neither did. Rare
  since the grey copies are kept (`g_greyPool`).
- **A failed allocation aborts the plugin** anywhere, not only in the upload: `-fno-exceptions`, no operator new
  override, so bad_alloc -> terminate. The upload path's own allocations are small (16 KB send chunk; replies a few
  bytes, reserve capped at 256 KB), so it is a low risk there now that the socket buffer lives in the recognizer's
  block.
- **`readScreenScored` (option 1) is unused**: declared and defined in core/local_ocr, called nowhere (tests
  included).
- **Not built by CI** (build.yml makes jitendex.ktd, jmnedict.ktd, jpdb.ktm only): the owner's NHK 2016, Kanjium,
  BCCWJ .ktm and DOJG .ktd are built by hand from their zips; after converter changes (e.g. 85a4ed7: hiragana
  readings, "HLL" pitch, every row's rules, @media) they need rebuilding to pick them up (old files still work).
- **Release prep not done for the dictionary work**: README and CHANGELOG don't mention dicts/, .ktd / .ktm, Select
  switching or pitch / frequency; the version is still 1.2.0; the SD zip and test build carry dict.bin only.

Not checkable in the code:
- Game audio sometimes silent after a lookup closes (owner, 2026-11-01): see the Status note; not fixed.
- The laptop's copy of `tools/` may be behind (build_dict.py, yomitan.py changed in 85a4ed7): ask where it is.
- On the console still to try on 85a4ed7: a normal-memory game (the memory patch with the VFP save and the new
  branch check never ran: BIS DX is a large-memory game, "memory left as it is"), Y / A after L/R, Select early in a
  lookup, saving from DOJG (definition), a long entry cut short.

No longer an issue (the notes below say otherwise):
- RE Revelations' slow box search (148-158 ms median, 2026-10-27): probably gone (box search sped up since), but the
  log has only two fast-mode RE reads after that (21 and 14 ms, no box found): too few to be sure; recheck if it's played.
- socInit with 128 KB / in the lent block, and a card upload with little free memory: confirmed on the console
  (2026-11-07 / 11-08; Make Anki cards worked with 86 KB free).
- Every "alpha-only diagnostic, remove before `test`": removed 2026-11-09; none of DiagWatch, KT_ALPHA_DIAG,
  HeapReport, heap_walk, SpotterMemFail, KT_STUB is in the code.
- "Get them from my PC" holding the whole list in memory: streamed since 2026-11-08 (`netPostToSink`).
- Fixed storage for the dictionary caches: done (`MemoArena`). Whether Select changes the searched dictionary: yes
  (owner). How long a switch takes: ~100 ms. A long session and saving words on the .ktd build: done many times.
  "Switching dictionaries on the console" (ideas list): built.
- Branches: `alpha-10mib` and `alpha-bisdx-crash` (and memshare, speed3, symb12) have been deleted by the owner, so
  the notes that point to them are history only. Still on GitHub: bootlog, freq, heap, mem-fix, release-1.1.0
  (superseded), speed2, symbolize, ui-overhaul, ui-speed.

Owner decisions pending: what the release ships (dict.bin, .ktd, both: +57 MB); one release tag per version;
saying so when one screen of a both-screens read fails; splitting NHK's "聞く，聴く" terms; every core on each line;
the default reading mode for games with no area (the code's default is the spotter); an easier dictionary builder or
prebuilt dictionaries; a workflow diagram in the README.

## Status (history, newest last; started 2026-10-29)

- `main` = **1.1.0**, released 2026-10-29 (merge of `test`, confirmed by the owner on hardware). `test` is
  the same; new work starts there again. CHANGELOG.md / UPDATING.md are the user-facing record; what went
  into 1.1.0, for whoever works on the code:
  1. Shaded text boxes (Pokémon Sun/Moon bubbles fade top to bottom; only the first row was
     read). Backtest: 4 other screens changed, all better.
  2. The general memory fix (confirmed by the owner on `alpha`, 2026-10-26): the commit limit is
     raised by the plugin's share, and every GetSystemInfo / GetProcessInfo / resource-limit call
     in the game's code is patched to leave the share out of the answer (only answers measured
     at boot to include it; all calls or none). Replaces the old SDK-formula patch. 大逆転裁判2
     (00040000001AE200), Corpse Party BR (000400000015D500) and Mario & Luigi (0004000000060600)
     each asked "in use" (resource-limit current value) once at start; 逆転裁判123
     (0004000000108800) asks nothing and is covered by the raised limit alone. All four start.
  3. Start on the lookup screen keeps the screenshot without saving a word (Start again takes it
     back; undoing a word save keeps it), for collecting screens where reading goes wrong.
  4. A speed pass over what changed since the last one (04d3b1e), tried on the console
     (2026-10-27). The shaded-box growth (aeb83e1) had made the box search much slower; it now
     grows as a flood fill from the box's edge (same boxes on all 661 saved screens: the plugin's
     shots/ and luma/screenshots/). Console, median box search: Mii Plaza top 313 -> 116 ms,
     Corpse Party 80 -> 42 ms, RE Revelations (0004000000053B00) 148 -> 158 ms, unchanged: its
     screens mostly find no box, so the cost is elsewhere in findTextBoxes (next to look at; needs
     its screenshots). Mario & Luigi not measured yet. Pictures painted/taken and glyphs on 16-bit
     screens with the format chosen once per column (byte-identical, test_ocr_core): redraws
     26 -> 22 ms (RGB565 screens). The read log line splits "box" into memory check / boxes /
     pictures (the box search is nearly all of it) and keeps its end; the view line names the
     screens' formats. The memory fix scans the game's code once.
  5. From `alpha` (merged 2026-10-28, owner's request): **VOCR6 and the text spotter**, **fast mode**, **reading
     areas**; the benchmark reads (`KT_READER_BENCH`, `BenchAllReaders`) and the "OCR model" setting removed (VOCR6
     when on the SD card, else VOCR5; an old `ocr_model=` line is ignored); the 2 MiB test copy no longer built.
     - VOCR6 (vita-vn-ocr v0.5.0, runtime at 205f47e): `VOCR6.2_N_w8g2.vocr`, head gate + two-level head. The
       spotter `textspot8_t64n8c16_w8.vtsp` (core/text_spot.cpp, `readScreenSpot` in core/local_ocr.cpp) finds
       every line with its kind; furigana lines dropped, boxes widened by 35% of their height, lines kept by
       `keepLine`. Without the .vtsp: shaded box search + box reader, as before. Our ARM11 kernels carried into
       vocr.c; the spotter's 1x1 layers through `vocr__k2x8` (242 -> 151 M ARM instructions per top screen).
     - Fast mode (`fast=`): `findTextBoxes(..., shaded=false)` + box reader / whole-screen fallback, no spotter.
     - Reading area: per game and screen in `/3ds/kotoba3ds/areas.txt`; editor on the paused game (D-Pad move,
       L + D-Pad size, R bigger steps, stylus, X other screen, A save, Y clear). Read with the line finder (fast mode
       or not), no box search. It was the spotter with fast mode off until 2026-10-28: on 38 saved screens of the
       three games with areas, the same text on 35 (5 of them layout or ？/? only), 1 character worse (… -> べ), 1
       better, 1 tie; 25% less PC time, ~70 ms a read less on the console (158 vs 228 ms median).
     - Furigana rule in `textParagraphs` (textlines.cpp): a kana line over a line with kanji is dropped as its
       reading only if it has no katakana (「クリスとジェシカが」 over RE's next subtitle row was dropped). Box
       reader backtest, 405 saved screens: 4 changed, all better (RE x2, Mii Plaza ゴーストが, a ゴースト tag).
     - PC backtest (171 hand-labelled screens; labels partly seeded from VOCR5): test build P 0.991 R 0.985, 154
       fully right; spotter + VOCR6 0.987 / 0.995 / 156, 0 missed; VOCR6 + old finder 0.981 / 0.984 / 151; fast
       mode 0.991 / 0.959 (VOCR5), 0.989 / 0.958 (VOCR6). ARM instructions over 8 screens: test build 3.2 G,
       spotter + VOCR6 3.3 G, fast mode 2.8 G (VOCR5) / 2.2 G (VOCR6).
     - Console benchmark (alpha bb3e00a, 2026-10-28; 38 reads over 大逆転裁判2, Corpse Party, Mario & Luigi,
       Mii Plaza, RE Revelations; graded against the screenshots): VOCR6 ~21% faster than VOCR5 in recognition
       (~45 ms a read, faster on every box/area read), accuracy about equal (slightly better on hard text).
       Exact dialogue, VOCR6: area + line finder 20/22 (158 ms median), area + spotter 20/22 (228 ms), spotter
       29/36 (434 ms, but extra UI text on half the reads), box readers 28/36 (fast 260 ms / shaded 317 ms; same
       boxes and text either way on these games; weak on RE subtitles). Model swaps in place held up; heap before
       a read settles ~1,000 KB. Open question (owner's call): the default for games with no area.
     - Option 1 (`readScreenScored`) is still in core/, unused.
  6. Pictures kept in one block for the session (`g_picPool`, 337 KB, `ReservePictures` after the model at the first
     read): the game's picture behind the lookup / for X / for the screenshot, and first each read's colour copy for
     the box search. Before, ~280 KB was malloc'd per read; after a long session that malloc failed every time (owner,
     Mario & Luigi 2026-10-28, also 2 reads in the bench session: `pictures 0` ms in the read line, ~900 KB free),
     so no game behind the lookup, X did nothing, words saved without a screenshot. Now: a failed picture logs
     "picture: ... not kept" (falls back to malloc, 16-bit if 24 doesn't fit), X says why it can't hide, a save says
     "no screenshot: out of memory". Peak per read (fast mode, all 405 screens, beyond the model): 672 -> 728 KB.
- On `test` after 1.1.0 (not yet on hardware): `Kotoba3DS-SD.zip` (above); and the networking memory fix. A user
  got "not enough memory for networking" after a long session: `netStart` (core/net.cpp) memaligned one 512 KB
  page-aligned block for socInit from the plugin heap, which after a long session has ~1 MB free but in pieces (as
  with the pictures, item 6 below). Now tries 512 / 256 / 128 KB; main.cpp's `NetStart` logs the size used and the
  heap's free and largest block (`net:` lines in ocr_log.txt); Make Anki cards tells a memory failure apart from
  "couldn't reach your PC". Leak check, 2026-11-01: the reader (box and spotter + dict paths) under ASan/LSan on 8
  real screens: no reports, so fragmentation, not a leak. Unverified: that socInit and a card upload work with 128
  KB (check on the console); if not, the fallback sizes need raising.
- On `test` since 2026-11-01 (moved from `alpha` at the owner's request; not yet on hardware as a test build). The
  speed pass (owner's request: "optimize as much as possible", nothing may read differently): a speed
  pass, every change byte-identical on 94 saved screens x 4 modes (fast, shaded, spotter, whole screen) natively,
  with VOCR_SIMD32_EMULATE on x86, and the ARM build under qemu-arm (3 workers and 1). Tooling: `tests/bench_cli.cpp`
  (all modes, many screens, one process; KT_WORKERS, KT_READS); ARM instruction profiles from qemu-arm's
  `-d in_asm,exec,nochain` log (no TCG plugins in Ubuntu's qemu; building qemu was refused) counted per address by
  a small C program and mapped with nm/addr2line. Kept:
  1. Box reader: all boxes' lines recognized in one parallel batch (`LocalOcr::readRegions`; `readBoxLines` decides
     boxes in rounds: a box overlapping an earlier one waits for it). Before, one box after another: 43% of the
     owner's fast-mode reads had 2+ boxes.
  2. Box search: a filled pixel loses its colour bit (the start scan and the fill's row scans skip 4 at a time):
     -23% instructions in findTextBoxes.
  3. Table CRC-32 (`vocr__crc32_ieee`, shared with the spotter): the first read's model check 63 M -> 10 M.
  4. Spotter: ARM routine `vocr__k3x8_s1/_s2` for the 3x3 layers with one input plane (8 sums in r4-r11);
     requantization in 32-bit steps (`TS_RQ32`, every shipped channel: shift >= 33 and bias + sum in int32, USAT
     for ReLU), 1x1 inputs packed with PKHBT/SXTB16. ~126 M -> ~107 M instructions per screen.
  5. The two-level head runs both levels through `mm_i16_pairs` (quantised again in the plain layout for the escape).
  6. main.cpp: the read's log lines held in a 2 KB static buffer and written after the lookup's first frame; no model
     file check per read; the core-3 worker thread made once (LightEvent go/done) instead of per read.
  7. Option A (owner's choice, 2026-11-01): the spotter on every core. Each 3x3 layer's output row is computed in
     8-pixel blocks that are independent (they read the layer's input rows, write their own columns; scratch per
     worker), so `produce()` hands them to a team (`vocr_textspot6_find_par`, `TextSpotter::setParallel`): the runner's
     threads stay for the whole find(), member 0 runs the spotter, the rest spin on atomics and claim blocks by a CAS on
     ticket = (job << 16) | block (a row's block is ~50 us: a LightEvent wake-up would cost as much). Same boxes on all
     screens (3 workers, 1, 4 on 2 cores x3, qemu-arm); ThreadSanitizer clean. Console before: spotter 249-251 ms.
  8. Option B (owner's choice, 2026-11-01): with fewer lines than workers, each line by the whole team in turn
     (`lineTeamMember`, `vocr_set_par`): run_pw's quantisation (even position chunks) and output blocks, k_conv1/k_dw by
     column, the two-level head's level 1, escape and level 2 by 4-frame chunks (each frame's updates in block order);
     jobs under ~6000 multiply-accumulates stay on one thread (`par_on`). Shared spinning team in `core/team.hpp`
     (the spotter uses it too). 3+ lines: a worker per line as before. Same text (2, 3, 4 workers, oversubscribed;
     qemu-arm); ThreadSanitizer clean.
  Tried and dropped: an SXTB16/SMLABB 3x3 kernel in C (no fewer instructions than LDRSB+SMLABB), bigger VOCR tiles
  (weights reused more, but tile 8 = +130 KB per worker arena), a cheaper ReLU (results depend on the VFP's
  flush-to-zero). The alpha-only per-worker timing in the read line
  (`setWorkerClock`, `WorkerSummary`) was removed when it moved to `test`. Open question for the owner: all cores on each line (a team per
  step_op / run_pw, ~96% of a line is parallel per column or position), worth it only if core 3 pulls its weight.
- On `test` (2026-11-02, owner's request: the spotter's grouping too strict): `readScreenSpot` joins two blocks
  next in reading order whatever their kinds (the spotter's `joins()` needs one tag, and a bubble's first row was often
  tagged scene/name over dialogue): the next block's first line below the last line (gap <= the taller height, the
  spotter's rule), heights within 3:2, left edges within 30% of the taller height (`g_spotJoinGapPct` /
  `g_spotJoinLeftPct`; bench_cli takes KT_JOIN_GAP / KT_JOIN_LEFT, -1 off), both blocks with 3+ Japanese characters.
  Backtest, 125 screens (shots/ + luma/screenshots/): 25 changed, 24 better; left 40-75% also joined M&L's "あらすじ"
  heading (8 px off), 150% Pokémon's speaker names (24-33 px); gap 150-300% changed nothing. Log: "joined N".
- On `alpha` (2026-11-03, owner's choice): **a 128 KB networking block reserved at game start** (`kt::netReserve`
  in core/net.cpp, called in main() after the "start:" line; kept for the session; netStop no longer frees it; the
  512/256/128 KB fallback only when the reservation failed). Why: after the first read the heap has ~620 KB free
  (model ~1,160 KB, 3 worker contexts ~540 KB, picture pool 337 KB, glyph slab 96 KB, dict cache 96 KB, spotter
  52 KB); a 512 KB socket block taken then left ~100 KB, and the card upload's `new char[16384]` (reply buffer in the
  POST code) threw bad_alloc -> abort() (crash_dump_00000019, Mario & Luigi: Make Anki cards run twice; the first
  got 256 KB and sent 16 of 17). Reads lose 128 KB of headroom. Log: "net: 128 KB reserved ...", "started with a
  reserved 128 KB block". Unverified: socInit with 128 KB and a card upload (check on the console). Not done (owner
  declined for now): a larger plugin memory block (plgInfo MemorySize 10MiB / extra block at runtime); allocations in
  the upload path still abort on failure instead of reporting it.
- On `alpha` (2026-11-04, owner's choice): **smaller dictionary caches** + an alpha diagnostic. A top-screen spotter
  read failed ("not enough memory to look for text") after 36 reads in one M&L session: free before a read fell
  564 -> 476 KB (no fragmentation: largest == free); the touchscreen still read (spotter arena 178 KB vs 208 KB top,
  plus the grey copy 75 / 94 KB). Dictionary's recent-answer maps capped 512/512/4096 -> 128/128/1024
  (`kExactMemoMax` etc. in dict.hpp) and emptied with swap (clear() kept the bucket arrays). Same output on 219
  screens x 4 modes; dictionary SD reads +14% (0.3 a read). **Alpha-only diagnostic, remove before `test`:**
  "memory before the spotter: ... heap free, largest; dictionary caches ..." (ReadOneScreen). On paper ~480 KB
  should still have fitted the top screen's ~300 KB, so ~tens of KB used during a read are unaccounted for: that
  line tells. Owner declined a fallback to the box reader when the spotter can't get its memory.
  Console result (2026-11-07, two M&L sessions of 59 and 33 reads): no drift (before a read 543-576 KB, up when the
  caches empty), no failure; that line showed 450-480 KB. But the arena is exactly 212,855 bytes top / 182,047
  touchscreen (+ 1,684 for the result set; same on x86-64 and ARM), and the old build's log had top reads work at 404
  KB free at that point and fail at 388 KB while 388 KB in one piece was mallocable right after: the spotter step
  needs ~390-400 KB, ~190 KB more than it asks for. Nothing found in the read path (pictures in the pool, screenshot
  thread joined first, core-3 thread made once). Margin now ~50 KB.
- On `alpha` (2026-11-07, owner's OK): **more alpha-only diagnostics, remove before `test`**: `TextSpotter::setMemFail`
  (core/text_spot.cpp) calls main.cpp's `SpotterMemFail` at the failure itself: "spotter memory: no block of N KB
  (working memory got/FAILED, results ...); the same again now: ...; heap free, largest; malloc: from the system,
  free in it, top piece, not taken yet" (mallinfo arena / fordblks / keepcost, fake_heap_end - sbrk(0)). MakeCards logs
  "cards: N saved words, N new cards, N already in Anki, N failed[: error]; heap ..." and "cards: PC not reached: ...".
  Both settled 2026-11-07: socInit with the reserved 128 KB block worked (3 uploads, no crash); whether the cards
  arrived is what the new "cards:" line shows.
  Console result (same evening, M&L, mostly both-screens reads): 16 reads failed, each time the 207 KB arena malloc
  FAILED and the same malloc right after got it (heap free 380-386 KB in one piece; malloc: 224-230 KB free inside,
  top piece 4-79 KB, 156 KB beyond sbrk). Not a shortage: a read failed at 548 KB before and the next one at 548
  worked; reads worked with 374 KB left and failed with 386. The console's newlib malloc misses a big-enough free
  chunk on the first large request (the results' small malloc/free in between seems to put it where the retry
  finds it; newlib's source couldn't be fetched to confirm).
- On `alpha` (2026-11-07, owner's choice of 3 options): **the spotter's working memory kept for the session**.
  `TextSpotter::keepMemory(400, 240)` / `releaseMemory()` (core/text_spot.cpp): one 212,855-byte arena + the result set,
  used by every find() on a screen that size or smaller (both screens of a read in turn), else find() mallocs as before.
  main.cpp `KeepSpotterMemory(wanted)` in ReadScreens after LoadAreas: kept while the spotter is on and the game lacks a
  reading area on at least one screen; given back in "Text boxes only" or with areas on both screens. Log once per
  change: "spotter: N KB kept for its working memory ..." / "spotter: no N KB block to keep ... taken each read
  instead" / "spotter: working memory given back". Heap free drops ~208 KB for the session (the large-known-list and
  large-mined.tsv audit risks get closer). Check: 43 saved screens (39 top, 4 touchscreen) x 4 orders x 1 and 3
  workers, kept vs fresh memory: same boxes, ASan/UBSan clean. The alpha diagnostics stay until the owner confirms.
  Console result (2026-11-07, M&L, many both-screens reads): the kept arena worked ("207 KB kept", no spotter
  failure), but after ~30 reads the top screen's grey copy (greyFromRGB, 96,000 bytes) was refused 17 reads in a row
  with LargestFreeKB = 340 KB measured just before (nothing allocated in between) while the touchscreen's 76,800 worked;
  "Read both screens" then silently showed the touchscreen alone. A consistent dlmalloc can't refuse 94 KB right after
  granting 340 KB, and Ubuntu's arm-none-eabi newlib (same mallocr.c) under qemu-arm with a plugin-shaped heap refused
  nothing in 400 random states: so the console's heap is probably inconsistent (a chunk header overwritten, or sbrk
  moved by something other than malloc), not short. Recognition workers don't malloc (runLine writes preallocated
  buffers). Owner declined, for now, reserving the grey copies too; offered: say so when one screen of a both-screens
  read fails (not decided).
- On `alpha` (2026-11-07, owner's choice): **heap diagnostic, alpha only, remove before `test`**. `heap_walk.c` /
  `Includes/heap_walk.h` read newlib's malloc (dlmalloc 2.6.4 layout, 32-bit) through weak symbols (`__malloc_av_`,
  `__malloc_sbrk_base`, `__malloc_top_pad`, ...; missing -> "malloc's variables not found"), under `__malloc_lock`:
  malloc's top vs sbrk(0), a walk of every chunk from sbrk's base to top (stops at a fencepost, size 4 = a foreign sbrk,
  or at a bad size = a header overwritten), free pieces, how many are big enough and whether they're on the bins, the
  bins' totals, last remainder, bitmap, top pad / trim threshold / most sbrk'd. main.cpp `HeapReport(what, size)`: full
  report ("heap: ...", "heap walk: ...", "heap bins: ...") for the session's first 4 refusals, one line after; called
  for the grey copies (then greyFromRGB once more: "heap: the same again now: got/FAILED"), the spotter's fallback
  memory (`SpotterMemFail`), the pictures' fallback and the reading area's crop. Tested under qemu-arm with Ubuntu's
  newlib (scratch harness, not in the repo): totals equal mallinfo's; a foreign sbrk -> fencepost; an overwritten header
  -> BROKEN at it; a fitting free chunk found on the bins.
  Console result (2026-11-07, 68 reads, M&L, mostly both screens): the heap is consistent (walk start to top ok, sbrk at
  top's end, no fencepost) but full: 3,276 of 3,520 KB in use, ~214 KB free inside in 470-540 pieces + 20 KB beyond
  sbrk. From read 26 the touchscreen's grey copy (76,800) was refused on every both-screens read (the top's 96,000 had
  taken the biggest area), retry too; single-screen reads worked. The largest free piece (~75 KB, same address each
  time) counted as big enough by the walk (>= request + 8) yet malloc never used it: a few bytes short or misfiled, not
  settled. So: tight and fragmented, not corrupt; the earlier "allocator quirk" reading was wrong.
- On `alpha` (2026-11-07, owner's choice): **the grey copies kept for the session**. `g_greyPool` (172,800 bytes: top
  400x240 then touchscreen 320x240), `ReserveGreys()` after `ReservePictures()` in ReadScreens (once; logs "grey copies:
  N KB kept for them ..." or "no N KB block ... taken each read instead"); `ScreenGrey(i, boxes, owned, ...)` writes into
  it with `kt::greyFromRGBInto` (core/local_ocr.cpp; greyFromRGB now uses it), malloc only without the pool, and
  ReadScreens frees only owned copies. Peak during a read unchanged; free between reads ~340 -> ~170 KB. Offered next if
  still tight: fixed storage for the dictionary caches (fewer small pieces); a larger plugin memory block (declined).
  Console result (2026-11-08, owner: "can no longer get the plugin to run out of memory"): 48 reads in one M&L session
  (39 both screens, 5 top, 4 touchscreen), all read, no heap reports, no memory errors, no crash dump; "grey copies: 168
  KB kept" then "spotter: 207 KB kept" at the first read (heap free 258 KB); free before a read 158-186 KB the whole
  session, no drift. Make Anki cards' networking started with 148-161 KB free, but the PC wasn't on, so an upload with
  this little free memory is still untried on this build. The alpha diagnostics (memory before the spotter, spotter
  memory, cards:, heap_walk/HeapReport) are still in: remove before `test`.
  Console (2026-11-08, later): after switching to a reading area and Text boxes only and back, "spotter: working memory
  given back", then "no 207 KB block to keep" (254 KB free in 727 pieces, largest 62 KB; top 89 + 32 beyond) and every
  spotter read failed. (Oddity: LargestFreeKB said 376 KB and SpotterMemFail's retry of 207 KB succeeded although malloc's
  own chunks/top/sbrk show no room; LargestFreeKB has always equalled HeapFree. Not explained; how sbrk grows on the
  console may not match fake_heap_end.) The Anki send in that session ran at game start (2.6 MB free): an upload with
  ~160 KB free is still untried.
- On `alpha` (2026-11-08, owner's OK): **the spotter loaded and its memory kept from the first read in every mode**:
  ReadScreens loads the spotter (`spotterHere = LoadSpotter()`) whatever the mode, `spot = !g_fastMode && spotterHere`,
  `KeepSpotterMemory(spotterHere)`, never given back (the release branch removed). Areas and Text boxes only need ~10-20
  KB of their own (line finder arena 400x240: 20,091 bytes; 304x112: 9,803).
  Test list for the owner's SD (not in the repo): known.txt with their 2,494 words + JPDB v2.2 kana frequency's most
  common terms, 40,000 words, 406 KB (their own list backed up as known_backup.txt on the card). LoadKnown takes it at
  game start (file + 4 bytes a word), so expect less room for the model, pictures, grey copies and spotter.
  Console result (2026-11-08): with the 40,000-word list loaded at start, the first read had 158 KB free: no room to
  keep the grey copies or the spotter, every read "not enough memory for the picture" (52 KB free in 44 pieces), no
  crash. Make Anki cards worked with 86 KB free (the low-memory upload is settled). With the owner's normal list 522 KB
  was free at that point: room for only ~50 KB more of list (~7,000 words in all) before reads fail.
- On `alpha` (2026-11-08, owner's choice): **known.txt searched on the SD card**, not loaded. `KnownWords::openFile(Reader*,
  blockBytes = 2048)` (core/known_words.cpp) reads the file once in 4 KB chunks: words in UTF-8 byte order (as mine.py /
  ocr_server.py write them) are indexed by block (the first word of each ~2 KB block: offsets + keys), a word out of
  order (Make Anki cards appends its cards' words) goes to `spill_` in memory (at most kMaxSpill 4096; the rest
  `spillDropped()`), duplicates skipped, '#' / blank lines and '\r' / spaces trimmed as before. has(): in-memory list (load/
  adopt, still there for tests), extra_ (saved / marked), spill_, then one block read (the last block kept). main.cpp:
  `g_knownFile` (SdReader, now with close()) kept open; `CloseKnown()` before known.txt is appended (MakeCards), removed
  or rewritten (Known words menu); LoadKnown logs "known.txt: N words (K KB), searched on the SD card: B blocks indexed in
  T ms, M out of order kept in memory ...". 40,000 words: 203 blocks, ~5 KB in memory (was ~570 KB). Checked: every word
  of the 40k list (+3 appended) and twice as many near-misses give the in-memory list's answers (ASan/UBSan); 1,000
  scattered checks = 1,000 block reads; test_ui gains an on-card case, test_ui / test_core pass. Still open (audit 1):
  "Get them from my PC" holds the whole reply in memory (up to kKnownMax + 64) before writing known.txt.
  Console result (2026-11-08, 40k list): "known.txt: 40000 words (406 KB), searched on the SD card: 203 blocks indexed in
  250 ms", ~25 reads in every mode, no memory failure, Make Anki cards fine (the failed_ shots of that session are "no
  text found" reads).
- **Shelved on branch `alpha-10mib`** (bb7d6d9; owner, 2026-11-08: "shelve this for now on a 2nd alpha branch ... continue
  trying to make the plugin work on 5MiB"); reverted on `alpha`, so alpha is 5 MiB again with the small dictionary caches,
  tiles of 4 and known.txt on the SD card. CI publishes alpha-dev from `alpha` only: the shelved build is that branch's
  plugin. Console result before shelving (2026-11-08, M&L, RE Revelations, Corpse Party): "gave the game back 10240 KB",
  all three started, 35 reads, free before a read >= 4,315 KB, no memory errors, no crash dump, Make Anki cards fine;
  mean read: top 469 ms, both 537 ms, touchscreen 348 ms. What it was:
  (2026-11-08, owner's request: "try making the change for more memory" and "revert any changes we had to make
  for memory constraints to their faster variants"): **plugin memory 10 MiB** (plgInfo `MemorySize: 10MiB`; Luma's
  loader takes 2 / 5 / 10 MiB only, file_loader.c memRegionSizes; the heap is that minus the 3gx's code, ~8.6 MB).
  GiveGameItsMemory reads the block's size from Luma's header (heapSize + exeSize), so the commit-limit raise and the
  hidden share follow it: the boot line should say "gave the game back 10240 KB". Untried on the console: games that use
  the New 3DS's bigger memory modes (less slack in the 124 MB app region). Reverted / made faster with the room:
  1. VOCR tiles of 8 CTC frames (`g_localOcr.setOptions(8, 0)` before the model loads; VOCR's default 4): worker arena
     180 -> 307 KB (x3), same text on all 180 saved screens (163 top, 17 touchscreen, from shots/) x 4 modes natively and
     on 30 of them under qemu-arm (which also matches the native text); ~4% less time natively, ~6% under qemu (no cache
     model: the gain on the ARM11's small L1 should be larger; tile 16 = 560 KB/worker, same text, ~6% native). bench_cli
     takes KT_TILE.
  2. Dictionary recent-answer caches back to 512 / 512 / 4096: same output, dictionary reads over the 180 screens x 4
     modes 2108 -> 1875.
  3. known.txt in memory when it is up to kKnownMax (1 MB) and the memory is there ("known.txt: N words (K KB), in
     memory"), else searched on the SD card as above.
  Kept as they are (faster or not a speed trade): the picture pool, kept grey copies and spotter arena, the 128 KB
  networking block, the dictionary's 48-block cache (unchanged since the first version). The alpha diagnostics stay.
- On `alpha` (2026-11-08, owner's choice of the 5 MiB options 1, 2, 6, 7): **memory shared and steadied, nothing reads
  differently**.
  1. `LocalOcr` takes the workers' arenas as one block at the first load (`workBlock_`, `workSlots_` arenas of
     `arenaBytes_`, now rounded to 16; one by one as before if it can't be had) and offers it as `scratch(p, bytes)`:
     vocr_init only plans, nothing stays in an arena between recognitions. `TextSpotter::lendMemory(p, bytes, w, h)` runs
     find() in it (`memoryLent()`; releaseMemory doesn't free it); main.cpp `KeepSpotterMemory` lends first ("spotter:
     works in the recognizer's memory (N KB, needs N KB)"), else keeps its own block as before. Saves the 207 KB kept
     arena. 3 workers: ~564 KB block; 2: ~376; 1 worker (188 KB) is too small: own block.
  2. `kt::netLend(p, bytes)` (core/net.cpp): the largest page-aligned 512 / 256 / 128 KB inside the same block is the
     socket service's buffer from then on (`netInLentMemory()`); main.cpp `LendReaderMemory()` after the model loads
     ("net: will use N KB of the recognizer's memory"); the 128 KB block reserved at game start is gone (before the first
     read netStart takes a block of the moment and frees it). The service owns that memory between netStart and netStop,
     so ReadScreens stops it first if it were ever up (`kt::netUp()`); every netStart path calls netStop before returning.
  6. Dictionary recent-answer caches in fixed blocks (`MemoArena` + `MemoAlloc` in dict.hpp): the same unordered_maps
     and the same emptying (what is remembered changes posMask's answers, so semantics kept exactly), keys as
     string_views of bytes copied into the block, tables reserved at full size after each emptying, a bump block reset
     when the cache is emptied, overflow from malloc (listed, freed at reset). 12 / 8 / 22 KB (ARM peaks over the 180
     screens' lookups: 7.9 / 5.1 / 20.5 KB, mask full at 1024). Dictionary is now non-copyable. `memoArenaStats()`.
  7. "Get them from my PC" streamed: `kt::netPostToSink(..., ReplySink&, ..., maxReply)` (readReplyTo: header in memory,
     body to the sink; non-200 read into the error); main.cpp `KnownFileSink` checks "KNOWN1\n", writes known.tmp through
     a 16 KB buffer, then known.txt is removed and known.tmp renamed (File::Rename); a failed or cut-short download
     removes known.tmp and the old list stays. Log "known: from the PC done/failed, N KB written to the card".
  Checks: OCR output identical on all 180 saved screens x 4 modes (lent spotter memory, junk written into the block
  before every mode, 2 and 3 workers; 1 worker falls back), ASan/UBSan and ThreadSanitizer clean; every lookup
  (1,204 words, 33,228 results with all pages) identical to the old caches under qemu-arm and natively (where 2,227
  pieces overflowed to malloc; ASan/LSan clean); netPostToSink against a local server (720 KB list byte-exact, error
  reply, cut short, no Content-Length); test_ui / test_core / test_ocr_core / test_wrap pass. bench_cli: KT_LEND
  (default 1), KT_POISON. Expected on the console: free between reads ~190 KB -> ~500 KB (207 + 128 back, ~42 KB fixed
  for the caches instead of ~25 KB that came and went). Untried: socInit in the lent block (page-aligned, inside the
  workers' block) and the streamed download on the console.
  Console result (2026-11-08, 8f424f4, M&L with the 40k known list on the SD card): "net: will use 512 KB of the
  recognizer's memory", "spotter: works in the recognizer's memory (564 KB, needs 207 KB)"; 45 reads (26 both screens,
  10 top, 9 touchscreen; 14 of them Text boxes only / reading area), no failure, no heap report, no crash dump; free
  before a read 567 KB at the first, then 502 KB on every read after (flat: no drift at all); Make Anki cards 3 times
  "started with a 512 KB block in the recognizer's memory", all fine. Mean read: top 275 ms, both 565 ms, touchscreen
  362 ms. Streamed "Get them from my PC" confirmed the same day: "known: from the PC done, 19 KB written to the card",
  then "known.txt: 2510 words (19 KB), searched on the SD card: 10 blocks indexed in 21 ms" (the 40k test list replaced
  by the owner's real one; known_backup.txt still on the card), no crash; Make Anki cards fine after it.
- On `alpha` (2026-11-08, owner's choice of 1 and 2 after the 5 MiB result): **some speed back from the headroom**,
  nothing reads differently.
  1. Dictionary recent-answer caches back to 512 / 512 / 4096 in fixed blocks of 36 / 24 / 84 KB (144 KB, was 42 KB).
     ARM peaks (qemu) over 705 reads' lookups of every mode: 29.8 / 20.5 / 81.0 KB, nothing overflowed; every lookup
     (6,954 steps, all pages) identical to alpha-10mib's malloc'd caches under qemu-arm and natively (ASan/UBSan).
  2. VOCR tiles of 6 CTC frames (`g_localOcr.setOptions(6, 0)`): the workers' block 577,920 -> 772,464 bytes (3
     workers; tiles of 8 would be 966,768). Same text on all 180 saved screens x 4 modes natively (junk written into the
     block first) and on 30 under qemu-arm, which match the native text. ~2% less time natively (tiles of 8: ~7%).
  Expected on the console: free before a read ~502 -> ~210 KB. bench_cli takes KT_TILE again and prints the block's size.
  Test list on the owner's SD (not in the repo): known.txt = their 2,510 words + JPDB v2.2, wordfreq 3.1 (ja) and
  OpenSubtitles 2018 (hermitdave/FrequencyWords) taken in turn by rank, Japanese-script only, 30,000 words, 282 KB;
  their real list backed up as known_backup.txt on the card.
  Console result (2026-11-08, 916d3f0, M&L, two sessions: 19 reads with the 30k list, 36 after "Get them from my PC"
  put the owner's 2,510 words back): no failure, no heap report, no crash dump; "spotter: works in the recognizer's
  memory (754 KB ...)"; free before a read 276-278 KB at the first, then 210-214 KB flat (as expected). Make Anki
  cards started in the lent 512 KB block with 194 KB free; one card timed out on the PC side (network, not memory).
  Speed: no clear gain from tiles of 6 in the log (recognition ms per line 34 on 8f424f4 vs 42 here, but different
  screens and line counts, and lines share 3 workers): a same-screen comparison would settle it.
  Owner's choice (2026-11-08): tiles back to VOCR's default 4 (no setOptions call; the workers' block 564 KB again), the
  full caches kept: free before a read expected ~400 KB.
  Console result (2026-11-09, bf4db3e, M&L, one long session: 104 reads, 102 top + 2 both screens, all spotter): no
  failure, no heap report, no crash dump; free before a read 468 KB at the first, 404 for 22 reads, then 401-402 to the
  end (settled, no drift); 63 words saved, 50 screenshots; top read mean 247 ms (median 244). Make Anki cards in the lent
  512 KB block with 377 KB free: 57 saved words, 18 new cards, 0 failed; next session at game start: 42 new cards, 0
  failed. known.txt now 2,607 words with 97 out of order (cards' words appended) kept in memory.
- **Moved to `test` (2026-11-09, owner's request)** with the alpha-only diagnostics removed: "memory before the spotter",
  `TextSpotter::setMemFail` / `SpotterMemFail`, the "cards:" lines, `heap_walk.c` / `heap_walk.h` / `HeapReport` (and the
  grey copy's retry that went with it). Kept: the "net:", "known.txt:", "known: from the PC", "grey copies:", "spotter:"
  lines. OCR output identical on the 180 saved screens x 4 modes after the removal; test_ui / test_core / test_ocr_core /
  test_wrap pass. CHANGELOG's next-release entry gained the memory fixes (long sessions, Make Anki cards, long known
  lists). So everything listed above as on `alpha` up to here is on `test` too.
- **1.2.0** (2026-11-14, owner's request): version set (plgInfo 1.2.0 + PluginMenu), plgInfo description brought up to
  date; README rewritten (quick start, SD zip install, reading modes, step-by-step Anki setup, New 3DS models only),
  UPDATING.md reduced to "extract Kotoba3DS-SD.zip from any version", CHANGELOG 1.2.0 entry (owner's edits in
  01d637b / 590b87a are theirs) and 1.1.0 marked as superseded. alpha -> test -> main (merge). Releases still all go
  out under the one tag `latest`, so 1.1.0's files are replaced (offered: a tag per version, not decided). Found while
  rewriting the README, not fixed: `mine.py setup` with note_type "Kotoba3DS" creates the note type but doesn't save
  KOTOBA_FIELDS to config.json, so cards would then fail (offered a fix); ocr_log.txt has no size cap (offered).
- **1.2.0 as released (f7bcd2a) is broken; fixed build on `alpha` (2026-11-14).** Owner installed it by QR code: the
  plugin logs "start:" and then nothing (no known.txt line, no menu, no reads; no crash dump). Cause: not the code.
  `install-ctrpf.sh` cloned CTRPF's newest commit; upstream (gitlab thepixellizeross, develop) got commits on 2026-11-10
  (packed icons / event fixes / compile-time toggles) that removed the "size = 0x100000; ///< Mostly used for Search"
  line the script shrinks, so the script fell through, with only a warning, to the Tekito-256 fork, and every build of
  2026-11-14 (alpha, test, main: 1,147,093 bytes instead of ~1,161,000) was linked against that fork. Fix: one source
  only, pinned: `CTRPF_COMMIT=96fd3d940be85f014fad21dc16c4fd305fa798ce` (2026-10-26, what 1.1.0 and the 2026-11-09 test
  build were built on); any failure there is an error, no other forks. The owner's card was put back on the 2026-11-09
  test build (09b465e, 1,161,027 bytes) meanwhile. Lesson: a build whose size jumps without a code change is a
  different toolchain: check "libctrpf built from" in the plugin job's log before it goes anywhere. Moving to newer
  CTRPF is its own piece of work (needs the heap shrink redone and a console test).
  Console result (2026-11-14, alpha ba8f567 = 1.2.0 on the pinned CTRPF, 1,161,027 bytes, M&L): starts as before
  (known.txt line, heap 3512 KB), 9 reads (top and touchscreen) with 404 KB free before each, Make Anki cards in the
  lent 512 KB block (7 words became cards), no crash dump. Moved to `test` and merged to `main` the same day at the
  owner's request: the release's files are replaced by this build.
- On `alpha` (2026-11-25, owner's choices): **full dictionary entries, stage 1 of 5** (format option C: the PC styles the
  entry, the console only wraps it). Next stages, in the owner's order: extra definition dictionaries (a button to switch
  between them; whether the button also changes which dictionary is searched is not settled), pitch accent files,
  frequency files, tag descriptions. Each dictionary is to be swappable on its own (the owner's requirement), so:
  - `SD:/3ds/kotoba3ds/dicts/*.ktd`: one file per dictionary, **version 3** (build_dict.py `--dicts-out`; with `-o` too,
    dict.bin and the .ktd come from one read of the sources). Same layout as dict.bin v2 (keys, fences, radicals) plus a
    tag table and the dictionary's name in the header's reserved bytes; each entry is the v2 machine line + DISPLAY RUNS
    (build_dict.py's docstring): paragraphs, styles, tag chips, a hanging indent, furigana. No headline or sense lines:
    `Dictionary::entry` makes the headline from the forms and `sensesFromRuns` the plain senses (for mined.tsv) from the
    runs. ①..⑳ are written as "1." (the 3DS font may lack them). Jitendex: 56.8 MB, the same as dict.bin.
  - The plugin opens the first .ktd in dicts/ by name that opens (log "dictionary: dicts/..."), else dict.bin (v1-v3 all
    read; dict.bin's sense lines go through the same renderer as runs made on the fly). Old plugins never look in dicts/.
  - `core/entry_layout.cpp`: lays the runs out at the panel's width into memory taken once with the lookup view (24 KB
    text, 1,024 spans, 384 rows, ~42 KB); 0 mallocs per layout (counted under qemu-arm, `tests/bench_entry.cpp`). Jitendex's
    biggest entry: 178 rows, 409 spans, 7 KB. Closing punctuation that doesn't fit at a row's end takes the word before it
    down with it (`breakAtLast`: back to the row's last break point, a text span split there if needed; owner's screenshot
    2026-11-25, 「祝詞？」 ran over the edge; before the fix 6 spans in Jitendex did, now 0). `Dictionary::entry(id, e, false)` skips the senses in the lookup path (still small
    transient strings, as before).
  - Checks: `tests/test_display.cpp` (dict.bin vs .ktd from the same Jitendex 2026-11-23: same entries, forms, ranks, masks,
    search answers; every dict.bin sense found, in order, in 211,835 of 211,881 entries: the 46 others differ by the
    rules field's part of speech or a sense dict.bin lost; .ktd also keeps the "explanation" / "language of origin" notes and
    note-only senses dict.bin dropped; every entry laid out at 376 and 296 px), `tests/test_display_runs.py`, test_ui's
    entry checks; test_core / test_ui / test_wrap / test_ocr_core pass on the release dict.bin, a fresh one and the .ktd.
  - CI: the dictionary job writes both, tests the .ktd, and alpha-dev now carries `jitendex.ktd` (alpha-release waits for
    the dictionary job). Not decided: whether release / SD zips ship the .ktd, dict.bin or both (both = +57 MB on the card).
  - Console result (2026-11-25, 779053b, M&L, a short session: 8 reads, top and touchscreen; owner: "looks good so far"):
    "dictionary: dicts/jitendex.ktd (Jitendex.org, version 3, 211881 entries, 226 tags)"; lookup screen opened in 61-110
    ms (mean 90; the previous 1.2.0 session 92), draw avg 19-23 ms (21.6 before); free before a read 380 KB, flat (1.2.0:
    400 KB, the ~20 KB difference is the layout's memory taken once); no errors in the log. A long session and saving
    words on this build are still to be seen.
- On `alpha` (2026-11-25, owner's choices): **stage 2, several definition dictionaries**: (b) the switch changes which
  dictionary is searched; **Select** on the lookup screen; the choice lasts **for that lookup only** (closing it goes back
  to the first .ktd by name, which reads, OCR corrections and known-word splits use); test dictionary **JMnedict**
  (yomidevs/jmdict-yomitan `JMnedict.zip`; CI builds `dicts/jmnedict.ktd` (65.8 MB) and alpha-dev carries it).
  - One dictionary open at a time: `NextDictionary` (main.cpp) reopens `g_dict` on the next file that opens, wrapping
    round (a second one kept open would cost its 96 KB block cache + 144 KB recent answers). `Dictionary::open` no longer
    frees on reopen: fences, tag table and radicals are emptied and refilled in the same storage (first open reserves
    +25%), the fences are read through the block cache (no temporary copy). `tests/test_switch.cpp`: 198 reopens
    Jitendex <-> JMnedict with lookups in between: same answers as fresh opens, 0 allocations.
  - `LookupView::dictionaryChanged()` looks the selected character up again (lookup cache emptied); word starts and
    known-word marks stay as the first dictionary split them. The name line shows "N/M · SELECT"; "Nothing in <name>
    starts at ..." when the other dictionary has nothing there. Log: "dictionary: Select -> dicts/... in N ms, heap free".
  - Other dictionaries than Jitendex (yomitan.rows_paragraphs): every definition row of the entry, its definition tags
    as chips described by the zip's tag bank (`read_tags`), plain-text definitions numbered as Yomitan lists them.
  - Stage 3 (pitch accent) will be built with **NHK 2016** (owner, 2026-11-25).
  - Unknown until the console: how long a switch takes (fences ~85 KB read from the SD card).
  - The .ktd writes vowels with a macron plain (Shintō -> Shinto, `yomitan._clean`): the 3DS system font has no glyph
    for them (drawn as "?"). dict.bin keeps them. Rare kanji missing from the font (a "?詞" form of 祝詞) still show "?".
  - **c11c624's plugin didn't load** ("update the Luma plugin loader", owner, 2026-11-25): devkitPro's pacman server
    failed in that run, install-ctrpf.sh built 3gxtool from GitLab's newest source, which writes plugin format
    `3GX$0003` (779053b, from pacman's 3gxtool: `3GX$0002`). The card was put back on 779053b. Fix: the source build
    checks out the parent of the first commit that mentions 0003, and the plugin job fails unless the 3gx starts with
    `3GX$0002` ("plugin format:" in its log). Same lesson as CTRPF: check the toolchain lines before a build goes out.
- On `alpha` (2026-11-26, owner's choices): **stages 3 and 4, pitch accent and frequency files**; stage 5 (tag
  descriptions) dropped by the owner: tags stay chips with their label only.
  - Console check first (2026-11-26, dbbfcde): 15 Select switches Jitendex <-> JMnedict at ~100 ms each (one took 7.4 s,
    likely the SD card), 16 words saved, Make Anki cards twice, no errors; free before a read 380 KB, after the first
    switch 340 KB, then flat (a one-time high-water mark, not a leak).
  - `dicts/*.ktm` (KTM1, `build_dict.py --meta ZIP --meta-out FILE`; layout in `build_meta`): any Yomitan pitch or
    frequency zip, records "expression TAB reading" (reading empty: any reading) -> value, sorted, in 4 KB blocks; one key
    per 64 blocks in memory (BCCWJ 901k records: 8 KB; JPDB: 1.2 KB), a lookup reads the group's block keys then one
    block. Values: pitch "2,0" (Yomitan positions), frequency what Yomitan shows (displayValue), several joined with ", ";
    JPDB's ㋕ written " (kana)" (font). Keys over 240 bytes dropped (BCCWJ long-unit phrases).
  - Plugin: `core/meta_dict.cpp` (`MetaFile`, `MetaSet`: up to 8 files, shared 4 KB block buffer + group buffer taken
    once; 0 allocations per lookup, `tests/test_meta.cpp`: every record of BCCWJ / JPDB / Kanjium found through the index,
    keys past each not found). main.cpp `OpenMeta()` with the dictionary: every .ktm in dicts/ by name, its own SdReader
    kept open; log "meta: dicts/... (title, kind, N records, K KB in memory) in N ms".
  - Shown under the headword (owner's choices): pitch "overline + number" (`pitchPieces`: morae, small kana join the one
    before; high morae get a line over them, the drop a tick, then "[n]"; several patterns side by side; the file's name
    first when there are several pitch files); frequency "one line, all lists": "BCCWJ 199, 266 · JPDBv2 184, 13,390
    (kana)"; the built-in "#rank" only when there is no frequency file. EntryLayout spans gained `deco` (D_OVER, D_DROP).
  - NHK 2016 (the owner's pitch choice) isn't on GitHub and is NHK's data: not built or published by CI; build it from the
    owner's copy and put it on the card. Done 2026-11-26 from the owner's `Pitch_NHK2016.zip` (title "NHK", kotu.io,
    revision pitch_1.0.1.1): every bank's stored CRC is wrong but sizes and JSON are intact (yomitan._read ignores CRCs,
    as Yomitan does); 73,100 rows -> 72,053 records (124 rows with an empty term dropped), `dicts/nhk2016.ktm` 2.0 MB;
    every record found by test_meta. Owner's choice (2026-11-26): **show both** pitch files (Kanjium and NHK, each
    labelled, name order), not Kanjium as a fallback. Measured over Jitendex's words in JPDB's top 20,000 (17,395):
    NHK 72%, Kanjium 76%, NHK + Kanjium 82%; where both have a word they agree fully 92%, share a pattern 99%. NHK lists
    some words as "聞く，聴く" (313 terms): splitting them would add ~60 common words (offered, not done). Tested with Kanjium (mifunetoshiro/kanjium accents.txt made into a pitch zip,
    not in the repo). CI builds `dicts/jpdb.ktm` from the JPDB zip it already downloads, runs test_meta, alpha-dev has it.
  - Bug found on the console (owner, 2026-11-26, b3ad513): no pitch / frequency on any lookup until Select was pressed
    once in the session (screenshots: 前 with the built-in "#73"). `v.setMeta(&g_meta)` had gone into NextDictionary
    instead of RunLookupView (the edit matched the first `setDictionaryPlace` line). Fixed; test_meta now also gives the
    files after the word is shown, as the plugin does. A Select switch took 8.2 s once more in that session (SD card).
- On `alpha` (2026-11-26, owner's choices): **pitch and frequency lines tidied**. All pitch files on one line; files
  that give the same patterns (in any order) share one label, names joined in file order ("Kanjium, NHK たべる [2]"),
  others follow after " · " (fitOrWrap between patterns, a file's names kept with its first). Frequency line 2 px smaller
  (13) and closer under the pitch line, "Name: values" ("BCCWJ: 199, 266 · JPDBv2: 184, 13,390 (kana)").
- Luma's plugin loader, read 2026-11-27 (LumaTeam/Luma3DS c7790ee, sysmodules/rosalina/source/plugin): on a New 3DS the
  block always comes from the APPLICATION region (memoryblock.c `if (isN3DS || MODE3)`; SYSTEM only on an Old 3DS), at
  the top of the free app memory; APPMEMALLOC is lowered by the block only when it equals the region (lines 55-56: why
  large-memory games show 121856 KB) and never put back, even when a later check refuses the plugin and frees the block
  (CheckPluginCompatibility / Targets runs after the block is taken). Size from the 3gx header only (2 / 5 / 10 MiB). The
  load-parameter strategies (SWAP / MODE3 / NONE) matter on an Old 3DS only. The "emulator only" compatibility check runs
  before the block is taken (it shows an error, the game runs without the plugin). `svcControlMemoryUnsafe` (0xA3)
  takes any region flag and isn't charged to the resource limit (unchecked: whether a game process may call it, and the
  SYSTEM region's headroom). Loader command 0x101 can force an app's Old 3DS memory mode (pm launch.c then sets 64/80/96
  MB), but only before launch and globally.
- On `alpha` (2026-11-29, owner's choice): **the box search works in the recognizer's memory**. Owner: bottom-screen
  reads in Text boxes only ("fast", `fast=1` in their settings.txt) found nothing where a bubble clearly had text
  (Bowser's Inside Story DX). Cause: findTextBoxes takes ~263 KB (touchscreen) / ~321 KB (top) per read from the heap
  (label map 2 B/pixel, colour bits, fill stack, inside-the-box map) and, by design, gives "no box" when malloc fails;
  since the dictionary features ~299 KB was free before a read, so every fast read in that session logged "box search
  3-4 ms (0 boxes, read whole)" (normally 20-40 ms), and the whole-screen line finder missed text in these bubbles (on
  the PC too). Over the whole log: every box/fast read under ~350 KB free found no box (31), above it boxes (65). On the
  PC the same screenshots gave the right boxes and text. Fix: `findTextBoxes(..., BoxSearchMemory *mem)` hands its
  pieces out of a caller's block last-in-first-out (`Arena` / `Buf`, 16-byte aligned; malloc when it doesn't fit),
  `textBoxMemoryBytes(w, h)` = the most it takes at once (top 400x240: ~417 KB); main.cpp `ScreenGrey` passes the
  recognizer's block (`g_localOcr.scratch`, 564 KB with 3 workers: idle until the lines are read; the socket service is
  stopped before the read and the spotter only uses it inside find()). Log: the reader line ends ", in the recognizer's
  memory"; "box search: top/touchscreen: no N KB of working memory (heap free, largest): no box looked for, the whole
  screen read instead" when a piece couldn't be had either way (`mem.shortBytes`). Backtest: all 502 screenshots in
  shots/, fast and shaded, boxes and text byte-identical to before (junk written into the block before each read,
  bench_cli KT_POISON=1; bench_cli now lends the block to the box search too, KT_LEND=0 for malloc); ASan/UBSan clean;
  test_core / test_ui / test_ocr_core / test_wrap pass. Default mode: the code's default was already the spotter
  (`g_fastMode = false`); the owner's card had `fast=1` saved by the menu (Left/Right on that row also flips it), set
  back to `fast=0` on the card.
- On `alpha` (2026-12-01, owner's choice of the general fix): **a dictionary's stylesheet read for layout**
  (tools/yomitan.py `Styler` / `styler(css)`, build_dict.py passes the zip's styles.css to `rows_paragraphs`). Found
  with the owner's **DOJG v2** (日本語文法辞典, Makino & Tsutsui; a Yomitan term dictionary, 738 rows -> 634 entries, 3.2
  MB .ktd): its labels, romaji, page numbers and counts are separate spans spaced only by CSS, so the 3DS showed
  "MeaningSomeone gives", "あげる1ageruv. (Gr. 2)Basic pp. 73-74". Now, in the generic converter only (not Jitendex's
  path; Jitendex and JMnedict give byte-identical `jitendex.ktd`, `jmnedict.ktd` and `dict.bin`, checked by rebuilding
  both ways): rules keyed on structured content's own attributes (`[data-sc-x~=...]`, tag names, descendant and `>`;
  classes, ids, pseudo-classes and sibling selectors ignored), cascade by specificity then order (a later `margin: 0`
  beats an earlier `margin-right`), and the element's own style last. Margin or padding at an element's left / right
  -> a space before / after it (`Para.pend`, paid by the next text, never at a paragraph's start or end); a flex /
  grid row's gap -> a space between its items; `flex-direction: column` -> each item on its own line; `display: none`
  hidden; `display: block` etc. a paragraph of its own, `inline` etc. inline. Also (pre-existing, same symptom):
  `thead` / `tbody` / `tfoot` are blocks now, so a table with them is a row per line instead of one run (DOJG's
  conjugation tables). Not supported: text added by CSS (`::before` / `content:`), images (DOJG has 14). Checks:
  test_display_runs.py's new stylesheet case; test_mine.py and test_ocr.py pass; DOJG: 7,199 of 56,998 paragraphs
  changed, every entry laid out (most rows 372 of 384, box-font estimate). DOJG is the owner's copy (book content):
  not in the repo, not built by CI. On the card as `dicts/jk-dojg.ktd` (owner: after Jitendex, before JMnedict; the
  plugin orders dicts/ by file name, and the first is the one reads use).
- On `alpha` (2026-12-05, owner's request: fix what an outside audit of alpha found real; the audit was checked
  claim by claim first). Fixed:
  - Lookup: Select on a read with no word in it (punctuation only) read `blocks_[-1]` (buildEntry now returns with no
    selection). Select before the idle prefetch had split the text: the rest was split and known-checked in the other
    dictionary; now `splitAll()` before leaving the first dictionary and `setOnHomeDictionary()` pauses known checks
    while another is open. Y / A / undo used match 1 whatever L/R showed: `formsOf(..., pick)` takes the match on
    screen (and reads the entry without senses).
  - Saving from other dictionaries than Jitendex wrote an empty definition: `sensesFromRuns` falls back to P_PLAIN
    paragraphs (at most 14 lines, as dict.bin's plain_lines) when an entry has no P_SENSE. `.ktm` files now open with
    dict.bin too. An entry bigger than the layout's room showed nothing: `Dictionary::display(..., &cut)` reads it as
    far as it fits, ends at its last whole paragraph, and the view says the rest doesn't fit. A ruby run with no end
    could underflow the reading's length (entry_layout, runsAsText). `keyAt` checks its read. Meta lookups: no
    temporary string; a second try with the reading in hiragana (old .ktm files still found as before).
  - SD card: `WriteWholeFile` writes path.tmp then `ReplaceFile` (old kept as .bak until the new one is in place;
    `RecoverFile` at start for mined.tsv, known.txt, marked.txt, settings.txt, areas.txt). mined.tsv is never read whole
    any more: `ForEachLine` (4 KB at a time), `RewriteMined(keep(index, line))` for undo, Saved words' delete and Make
    Anki cards' removal (by line index, everything else kept); `SavedLines(&first)` holds the newest 256 KB only (the
    old 1 MiB read could both abort the plugin and, rewritten, drop everything past 1 MiB). known.tmp is only created
    when the download succeeded, and goes in through ReplaceFile. Unmarking Y keeps a saved word known (`SavedAny`).
    known.txt: a run of out-of-order words ends blocks too (key = the last word in order + "\x01"), so no block grows
    with appended / unsorted words; a list with blocks over 64 KB is refused instead of an abort. Screenshot: the
    write's end (`ShotDone`) also after the no-thread fallback; `OnProcessExit` raises a writing thread to the game's
    priority and waits up to 3 s. (The audit's "deferred screenshot never written": Watcher already starts it on wake.)
  - Converter: every row's rules for non-Jitendex entries (deinflection); `_css_rules` keeps only top-level and
    @media screen/all rules (other at-rules dropped whole); .ktm readings in hiragana, "HLL" pitch patterns kept.
  - mem_hooks.s saves d0-d7 and FPSCR around KotobaMemHookAdjust; HookMemoryQuestions refuses (all or nothing, as
    before) when a direct b/bl lands on the instruction after a patched svc. Not covered: indirect jumps there, a
    literal-pool word that looks like a patchable svc.
  - Tests: test_ui (punctuation + Select, L/R forms, other dictionary pauses known checks, unsorted known.txt, plain
    senses, broken ruby), test_display (cut long entries: 1,260 Jitendex entries at 400 bytes), test_display_runs.py
    (HLL / hiragana readings, @media, rows' rules), test_memhooks_arm under qemu. Locally test_meta needs
    ASAN_OPTIONS=alloc_dealloc_mismatch=0 (pre-existing: stable_sort's buffer vs the test's malloc counting).
  - Not changed (audit items judged not bugs): MemoArena's abort on malloc failure (same as the default allocator).
- Known issue (owner, 2026-11-01; not new): game audio is sometimes silent after a lookup closes, for a few seconds or
  until the game gets input. Likely the game's sound engine after CTRPF's pause froze all its threads (the DSP plays out
  its queued buffers meanwhile); the screenshot write right after resume (75-400 ms of SD writes) is a smaller suspect.
  Not fixed.
- Releases: a version bump (plgInfo + PluginMenu) and a CHANGELOG entry, plus UPDATING.md steps when users
  must do more than replace the plugin; the owner reviews them before the merge to main. The old
  `release-1.1.0` branch (drafted on items 1-2 only) is superseded and can be deleted.
- Ideas the owner was offered but hasn't decided on: an easier dictionary builder or prebuilt
  dictionaries in releases; a workflow diagram in the README. (Switching dictionaries on the console: built.)
