# Kotoba3DS development history

The dated notes kept in CLAUDE.md from 2026-10-29 to 2026-12-05, moved here on 2026-12-12 so CLAUDE.md holds only
what is true now. Kept as written at the time: items called open, untried or "remove before test" here may have been
settled later (CLAUDE.md says what is still open). Useful for why something is the way it is: measurements, console
results, options the owner chose or declined.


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
- On `alpha` (2026-12-14, owner's request: "a speed pass on alpha before it goes to test", nothing may read or show
  differently; the OCR runtime and model files (`vocr/`, `ocr/`) not to be touched, only the plugin and its side of the
  OCR). **Where the time goes, from the card's ocr_log.txt** (the .ktd era, 533 spotter reads, Bowser's Inside Story
  DX): a top-screen read median 230 ms = spotter 102 ms (constant) + recognition 136 ms (2 lines 119, 3 lines 152,
  4+ more); around it ~8 ms of screen copies ("boxes 6, pictures 2") and ~9 ms for "Reading the screen..." drawn and
  shown. The lookup opened in a median 145 ms (90-95 ms in the sessions before .ktm files, 155 with four of them:
  ~15 ms a file), a move redrew in 25 ms (draw avg). On the PC, `tests/bench_lookup.cpp` over the 524 texts the
  spotter reads from the 604 screens of shots/ (jitendex.ktd, the card's jpdb.ktm + kanjium.ktm, known.txt): opening a
  lookup read the SD card 13.2 times (dictionary 7.0, .ktm 6.2), a move 6.7 times (.ktm 5.8): on the console a read
  is ~3-4 ms (known.txt indexing, .ktm opening in the log), so the .ktm reads were most of a move and the reason
  lookups got slower. The CPU side was small (the entry built 3 times at each open, ~2,400 font lookups).
  - Recognition's scheduling (a worker per line, or every core on each line in turn when lines < workers) checked
    against the console: 452 logged reads matched to their screenshots by the text read, each line's scaled width
    from the spotter: one line on one core ~0.44 ms per scaled pixel + 12 ms, every core on it 2.4x faster + 6 ms; mean
    error 12.6 ms. The best split of each read's lines between the two ways would gain ~1 ms on average: left as it is.
    The rest of a read is the spotter and the recognizer themselves (vocr/, off limits).
  - Done, each checked to read and show the same:
    1. `.ktm`: `MetaSet` remembers what its shared buffers hold (`MetaFile::Held`): MetaSet::find's tries and the
       entry's second spelling no longer read the same group keys / block again (-33% of .ktm reads, no memory).
    2. `LookupView`: the .ktm answers remembered for the lookup (`metaFind`, 64 answers, freed with the view) and
       those of the 4 words the next press can go to asked while the player reads (`warmMeta`, a prefetch step per
       word after their lookups, before known-word checks): a move to them reads no .ktm file.
    3. main.cpp `OpenLookup`: the dictionary's place and the .ktm files given before the text: the first word's entry
       is laid out once (setDictionaryPlace and setMeta after it each laid it out again).
    4. `TextRenderer::advance`: the font lookup `fallback()` made is the answer (it asked the font twice per
       character).
    5. `pictureColumnToFramebuffer`: each channel through a table made once per tone / band shade / format (a pixel's
       channels don't depend on each other): ARM11 instructions for the top screen 3.76 M -> 1.54 M (2-byte picture),
       2.99 M -> 1.55 M (3-byte).
    6. `ScreenCanvas::fill` on 16-bit screens a halfword per pixel: the touchscreen's background 0.54 M -> 0.10 M.
    7. `framebufferColumnsToGrey` (bmp.cpp), used by ScreenGrey when no text boxes are looked for (the spotter, an
       area): no colour copy in between, 2.50 M -> 1.64 M a top screen.
    Lookups (bench_lookup): open 13.2 -> 10.8 reads (.ktm 6.2 -> 3.8), moves 6.7 -> 0.4 (.ktm 0), idle 138 -> 185 (the
    warming); font lookups open 2,443 -> 809, move 1,559 -> 933. Expected on the console: a lookup opening ~10-15 ms
    quicker with 2 .ktm files (~25 with 4), a move ~20 ms (reads) + ~4 ms (drawing) quicker, a read ~2 ms.
    Not worth it: a bigger dictionary block cache (96 / 192 blocks: open 10.6 / 10.2 reads, for 96 / 288 KB).
  - Checks: bench_cli over all 604 screens, modes s / b / w, byte-identical to before (also with KT_POISON=1, and the
    spotter with 1 worker); every screen made into a framebuffer of each of the 5 formats: grey copies and 54,360
    paintings (3 tones, 3 bands, both picture sizes) identical to the old code (bmp.cpp compiled as another
    namespace); the ARM build's outputs hashed the same under qemu; bench_lookup's trace over 524 lookups and 3,834
    moves identical (also the old call order on the new code); test_ui (every channel value of the paint tables,
    the grey copy per format), test_meta (a prefetched move reads no .ktm, the same key twice reads once; both fail on
    the old code), test_core / test_wrap / test_ocr_core / test_memshare / test_switch pass. (test_meta's "files given
    after the word was shown" check fails when the first .ktm given is a single pitch file, on the old code too: its
    name isn't shown then; CI gives jpdb.ktm first.)
  - Offered, not done (the owner's call): skip the second "Reading the screen..." box ("line 1 of 1", drawn and shown
    once per read on a New 3DS: ~9 ms); draw the entry first and add pitch / frequency after it (the first frame
    ~3.8 .ktm reads sooner with 2 files).
- On `alpha` (2026-12-14, owner's choices the same day): **the second busy box skipped**: `recognize()` no longer calls
  progress(0, 1) when every core works on the lines (team, or a worker per line); one worker still shows "line k of
  n". And a new feature, **numbers looked up as kanji**: a lookup that starts at a number written in digits (ASCII or
  full width; thousands commas; not inside a number, not a decimal, up to 12 digits) also looks it up with the number
  in kanji (`kanjiNumberAt`: 2 二, 20 二十, 100 百, 1000 千, 10000 一万, 0 零; `scanWordAt`): the matches that
  cover the whole number come first, surfaces as written (2人), matchedKey the kanji (二人, the headword shown), then
  the plain matches not already there. Known-word checks use it too, and a number-led match counts as written in
  kanji (3つ known as 三つ, no 三ツ made of it); the word stops join a number to the word it starts (2|人 -> 2人)
  when the match ends where a piece ends. Over the 524 texts read from shots/: the 36 lookups with digits changed,
  no other (1度 一度, 1回 一回, 3人組 三人組, 2人 二人, 5つ 五つ, 1人で 一人で, 2階 二階, 1番 一番, 1000000 百万,
  2倍 二倍...). OCR output unchanged (bench_cli, 604 screens x 3 modes); test_ui checks the conversion, commas,
  decimals, 2人で行く, moving over 2人 / 20歳 and 3つ's spellings.
- Known issue (owner, 2026-11-01; not new): game audio is sometimes silent after a lookup closes, for a few seconds or
  until the game gets input. Likely the game's sound engine after CTRPF's pause froze all its threads (the DSP plays out
  its queued buffers meanwhile); the screenshot write right after resume (75-400 ms of SD writes) is a smaller suspect.
  Not fixed.
- Releases: a version bump (plgInfo + PluginMenu) and a CHANGELOG entry, plus UPDATING.md steps when users
  must do more than replace the plugin; the owner reviews them before the merge to main. The old
  `release-1.1.0` branch (drafted on items 1-2 only) is superseded and can be deleted.
- Ideas the owner was offered but hasn't decided on: an easier dictionary builder or prebuilt
  dictionaries in releases; a workflow diagram in the README. (Switching dictionaries on the console: built.)

## 2026-12-16: Old 3DS, first run (crash at start)

- Console: Old 3DS XL, Bowser's Inside Story DX (00040000001CA900), alpha 131ef74. The game died at start: data abort,
  write to address 0 at 0x00285498 (`str r3, [r1]`, r1 = 0) in the game's own code, before the plugin's main ran.
- Its boot line: APPMEMALLOC 65536 KB, commit limit 65536, committed 8436, app region 65536 (used 3316). 8436 - 3316 =
  5120 KB: the plugin's block is not in the app region (Luma: SYSTEM region on an Old 3DS) but is in the game's
  committed memory. The game was 5 MB short, as on a New 3DS, and `GiveGameItsMemory` had refused ("no room in the app
  region": it wanted 69 MB there, which only holds when the block is in that region).
- Fix: where the block is gets measured; outside the region, the limit is raised by the share whatever the game's
  memory mode. The inference (a failed allocation, then the null write) fits the numbers; the console has to confirm it.
- Found on the way, from the compiled plugin's symbols and code: the pinned CTRPF doesn't call `OnProcessExit()` (it
  was not even linked), it calls a callback set with `Process::SetProcessEventCallback`. So the exit wait for the
  screenshot writer and the limit's restoration had never run. Its swap events (5, 6) are used to take the memory
  patches out while Luma has the plugin's memory on the SD card.
- Console result (2026-12-16, Old 3DS XL, 2b5bbe4, Bowser's Inside Story DX): starts ("gave the game back 5120 KB, taken
  from the system's memory (commit limit 65536 -> 70656 KB)", "patched ... process info 1 ... in use 1": the first run of
  the memory patches on hardware), 10 reads: top 1.4-2.1 s, touchscreen 1.5-2.0 s, both 3.1-3.3 s (spotter 811 / 613 ms,
  one worker), lookups open in 79-246 ms, heap free 503 KB, flat. Two reads found no text: screens without any. The HOME
  Menu swap file was written; no read is logged after it, and no word was saved. No new crash dump.

## 2026-12-16: 1.3.0 to test

- Owner's choices: the download carries `dicts/jitendex.ktd` and `dicts/jpdb.ktm` instead of `dict.bin`, no pitch accent
  file; no default hotkey on the Old 3DS; the changelog and README as drafted.

## 2026-12-17: the last of Google Lens removed

- Lens OCR (71e087a, 2026-10-22) went on 2026-10-24 (a86ff43); what was left is out now: net.cpp's host name lookup
  (every address is a number, from parseHostPort or netDiscover), bmp.cpp's BMP -> RGB reader (only the tests used it:
  now `tests/bmp_rgb.hpp`, same output on 672 made-up pictures) and a .gitignore line. `chunkText` came with Lens too
  but every lookup uses it. The PC reading path (`/ocr`, ocrprep.py, pick_crop.py, `parseOcrReply`) is older than Lens
  and stays, for old plugin versions and words saved by them.
- GitHub's secret scanning alert 1: most likely Chrome's public Lens key in the old `lens.hpp` (in the history only,
  not the owner's key). The history isn't rewritten for it.

## 2026-12-17: Ocarina of Time 3D closes at start (0xE0A01839)

- A tester's Old 3DS, then the owner's Old 3DS XL (JPN, 0004000000033400, 1.3.0): ErrDisp "generic" 0xE0A01839 at
  0x004660AC, ~3 s after the plugin's boot lines, before its "start:" line. No crash dump (the game stops itself). The
  memory fix had worked (commit limit raised, "in use 1" patched) and isn't the cause.
- Cause: CTRPF's `Scheduler::Initialize` (called from KeepThreadMain, before the game's first instruction) starts four
  workers; in our compiled plugin their cores are 0, 0, 1 and (New 3DS) 2. Early titles run in the kernel's "single"
  mode, one application thread on core 1; their sound thread is refused there. Found first by gionko's 3DS Link (Ridge
  Racer 3D, Pac-Man & Galaga Dimensions, Ocarina) and fixed the same way in skrimby1's ControlMole 1.3.0, which says
  Ocarina then starts. A Nintendogs + Cats report with another plugin has the same code. Any CTRPF plugin has it.
- Fix: the worker goes to core 0 (`framework_fixes.cpp`), every game, every model. Ours uses cores 0 and 2 only.
  3DS Link also found that on an Old 3DS that worker may not have begun when HOME opens, so Luma doesn't stop it and it
  starts in unmapped memory; the move covers that too.
- Console (98491a6, Old 3DS XL): Ocarina now starts its sound and reaches its first notice screen ("start:" logged), then
  crashes: data abort, read of address 0 in CTRPF's `PLGLDR__FetchEvent` (its `plgEvent` is null), crash_dump_00000002.
  The same as System Settings on 2026-12-16 (crash_dump_00000001): `plgLdrInit`'s one `svcConnectToPort("plg:ldr")` failed,
  KeepThreadMain ignores it, and the first look for an event, ~5 s later, reads through the null pointer. Luma gives the
  port one session (rosalina main.c) and its loader's, closed just before the game starts, may not be gone yet; Luma's own
  code retries, CTRPF doesn't. 3DS Link met it on a New 2DS XL (Super Street Fighter IV) and retries too.
- Fix: `plgLdrInit` retried every 5 ms for up to 2 s; `PLGLDR__FetchEvent` answers "no event" without a link.

## 2026-12-17: "Couldn't map exe memory block" (0xE0A01BF5) at the start of a game, Old 3DS

- A tester (Majora's Mask 3D, Dragon Quest VIII), then the owner on the Old 3DS XL: Ocarina of Time 3D, then switch to
  Mario & Luigi RPG 3 DX; the message comes on that game's startup screen, B closes it and everything works (reading,
  known words from the PC, a saved word and its Anki card).
- Luma (78d2a27, rosalina plgloader.c / memoryblock.c): on an Old 3DS the block is unmapped, written to
  `/luma/plugins/.swap` and freed when HOME opens, and mapped again on the way back or when the game is closed. A failed
  mapping is only stored; it is shown at the next game's start, so the message is about the game before.
- 0xE0A01BF5 = the address is still in use: the plugin was never unmapped. The kernel's UnmapProcessMemory only takes
  out shared memory; for private memory it does nothing and reports success (3DS Link's notes on the kernel's code, and
  it fits the code here; not seen directly), and Luma doesn't look at the result. So any plugin with
  `UsePrivateMemory: true` gets this, with every game left through HOME, and the swap never did what it was for.
- Fix: `SwapNotNeeded: true`. No swap, no 5 MB written at each HOME press, and the plugin is told when a game is closed
  from HOME (Luma only tells it when it isn't swapped out), as on a New 3DS. Not chosen: shared memory (the swap would
  work and the game's budget wouldn't be charged, but the socket service refuses it: its buffer would have to come out
  of the game's memory before the game starts, and the memory fix would have to change).
- Seen on the card from that session (20689dc): the swap file holds that build's memory (so Luma did swap), Ocarina and
  RPG 3 DX both read, every game began with the usual limit (65536 KB) and the same system memory in use (32028 KB):
  nothing leaked from one game to the next. The fix itself is not on the console yet.

## 2026-12-17: a review of 458d236 by Gemini, checked claim by claim

Eleven findings, each reproduced or followed in the code before anything changed. All pointed at something real; several
were milder than said.

- F1 (a word counted as a card before it is one): real. Fixed: `/mine` takes a word only when Anki answers and has the
  note type (its first field filled) and the deck (`mine.check_anki`), else 503 and the 3DS keeps it; a word sent twice
  while waiting is made once; the log no longer says a lost word "stays saved on the 3DS". Left to the owner then:
  words still in the queue when the server is closed. Gemini's way (the 3DS waits for each card, 30 s) isn't enough by
  itself: up to five audio sources are tried at 12 s each. Options: (a) the PC keeps the queue on disk and finishes it at
  the next start, no change on the 3DS; (b) the 3DS waits for every card; (c) leave it. The owner chose (a): `tools/waiting_cards/`, a .json and a .png a
  word, written before the "OK" and removed once the card exists; Anki closed partway: the queue waits and goes on when
  it is back; a word Anki refuses stays on disk and is tried again at each start.
- F2 (the screenshot writer shared by two threads without a lock): real, a window of a few instructions, never seen. The
  code taken out of main.cpp and run natively under ASan / TSan: the old one crashes, the new one 20,000 hand-overs clean.
- F3 (an image's made-up size): real but passing, the request fails and the memory comes back (14 bytes took 0.9 GB for
  18000x18000). Found with it: `K3RGB565` uploads had the same. Both capped at 1024 a side.
- F4 (imported.json read while it is written): real (4,778 of 6,811 reads failed in a stress run; marks lost).
- F5: right for Jitendex. Without JPDB nothing was published already (sd-zip.sh stops). F6: right; test had two pushes 3
  minutes apart on 2026-12-17.
- F7 (areas.txt numbers wrapping): real for a damaged file; Gemini's example reads 10 bytes beside the picture, it doesn't
  crash, other numbers do. F8 (damaged .bmp), F9 (cut-off request), F10 (radicals: nothing in the plugin calls it): real,
  unlikely. F8's and F10's limits are in the reader, so a dictionary that opened before still opens.
- F11: only for an entry in Jitendex's markup with no reading, which Jitendex doesn't have; other dictionaries never get
  there. Jitendex (without ranks) and JMnedict come out byte-identical.
- From "worth checking", fixed: a line in mined.tsv / marked.txt past 60 KB stops the read instead of filling the heap;
  a cut-off answer from the PC is an error in `readReply` too; make_dicts.py writes made.json after each dictionary.
  Left: `str pc` / `stm` with pc right after an svc (compilers don't write it); `sendAll` without a timeout (needs the
  console to try); all of mined.tsv's words in memory (only matters with thousands saved); what else CTRPF does without
  its link to Luma after 2 s of tries (not looked at: its source can't be reached from here).

## 2026-12-17: Luma's loader stops (0xD86007F3) when changing games, Old 3DS XL

- 8c12aa5, Luma 13.5: Ocarina of Time 3D (two reads, no word saved), then Mario & Luigi RPG 3 DX: crash_dump_00000003, 20 s
  after the last line in the log. The process is Luma's `loader`, not the game or the plugin: undefined instruction at
  0x14001900 is its panic (`assertSuccess(LoadProcessImpl(...))`), r0 = 0xD86007F3 = kernel, out of memory.
- Which allocation: the stack still has Ocarina's CodeSetHeader (0004000000033400) where RPG 3 DX's would be written after
  its code is loaded, so it was the first one, `allocateProgramMemory`: 0x581 pages (5.5 MB) in the application region. An
  Old 3DS has 64 MB there and Ocarina's had not been given back. A New 3DS has 124 MB: both fit, so it can't show there.
- PM only starts a game once the one before has ended, so what was left is a handle to it. Rosalina has one
  (`ctx->target`), closed by `WaitForProcessTerminated`, which looks every 50 ms on a low-priority thread. Two cases:
  (a) the next game was quicker than that; (b) Rosalina wasn't told of the end, or was still waiting for the plugin's
  answer (up to 10 s) when PM ended the game. Both are in Luma; (b) could have a cause on our side. Not settled.
- Not the cause: `svcGetThreadList`, which leaves a closed game in memory for good (3DS Link's finding, 1.1.2): our
  binary has no such call. 3DS Link has the same stop open (Old 3DS, power button, then the game again). The exit path
  is the same in 458d236, with which the same two games followed each other without a crash, except for the lock.
- Added: the "exit:" line. Dump within a second or so of it: (a). No line, or a dump long after it: (b).
- To keep in mind: 3DS Link says the system gives a closing game ~3 s before ending it. If so, our wait for a screenshot
  (up to 8 s; 0.15-0.6 s seen here) could run into (b).
- The owner couldn't make it happen again (8cf805a, the same evening): 9 game starts, 8 changes of game without a restart
  (Ocarina -> RPG 3 DX three times among them), 9 "exit:" lines, all "held up 0 ms", no new dump. So the plugin hears of every end and
  answers at once; (a) is the likelier case, though the session that crashed had no such line to prove it.

## 2026-12-18: the loader stop again, 大逆転裁判 on the Old 3DS XL

- crash_dump_00000004 (8cf805a, Luma 13.5): the same panic as 00000003 (pc 0x14001900, r0 = 0xD86007F3). What failed was
  `allocateProgramMemory` (paslr.c) for 0x48d000 bytes in the APPLICATION region: 大逆転裁判's code exactly (0x42d + 0x41 +
  0x1f pages; its boot line: app region used 5228 KB). So 大逆転裁判 was being loaded again, ~50 s after the last log line
  (a read), while the previous one still filled the region. No "exit:" line in between: in all 9 good changes of game the
  day before there was one, each "held up 0 ms". So the end of the game never reached the plugin.
- Luma 13.5's source: `ExitProcessHook` (k11_extension/source/svc/ExitProcess.c) signals the exit only when the plugin
  status is PLG_CFG_RUNNING; `TerminateProcessHook` takes RUNNING or INHOME. A game that ends itself while Rosalina thinks
  it is at the HOME Menu: no event, so `WaitForProcessTerminated` never runs: Rosalina keeps `ctx->target` (the game
  stays in memory for good, until a restart) and the plugin block. The status is a toggle (`pluginIsHome`), flipped by
  APT:ReceiveParameter answers in SendSyncRequest.c: RUNNING + command 3, or INHOME + any command (`command >= 10 ||
  command <= 12` is always true). An odd number of flips that weren't HOME visits leaves it the wrong way round.
  Events are handled synchronously (the game's thread waits for 0x1002), so it isn't a race there.
- Not model-specific: the same hooks on both, and since SwapNotNeeded the Old 3DS takes the New 3DS's HOME path. What
  differs is room: 64 MB on an Old 3DS, so the loader can't place the next game's code at all; 124 MB on a New 3DS, so the
  code fits and the next game would run short when it takes its own memory (a large-memory game: the same loader stop).
  Predicted from the source, never seen on the New 3DS.
- Our side, on a missed exit: OnGameExit doesn't run, so on an Old 3DS the commit limit stays raised by 5120 KB.
- Plan offered to the owner (nothing built): 1. the owner's steps in those 50 s, and a log line of Luma's plugin status
  (config memory 0x1FF800F0) on HOME events and reads, to confirm; 2. a plugin-side guard on Luma 13.5+: patch the game's
  svcExitProcess calls (as for the memory calls) so that when the status is INHOME it ends with
  svcTerminateProcess(CUR_PROCESS_HANDLE), which Luma handles in that state; 3. the two-line fix for Luma itself,
  for the owner to send upstream.
- The owner's steps (same day): 大逆転裁判 closed from the HOME Menu and opened again at once; it happens only sometimes.
  The plugin doesn't take part in HOME events (OnProcessEvent: exit and the swap events 5 / 6 only). Two readings left:
  (A) the game ended while Luma's status still said INHOME (no exit event: the game stays in memory until a restart);
  (a) the exit went through but the game was opened again before Rosalina's 50 ms poll let go of it (memory back a moment
  later). The missing "exit:" line points to (A). Telling them apart without new code: close, wait ~10 s, open again,
  many times; under (A) it still fails sometimes, under (a) never. Then the status-change log line, and the fix.
- The owner's test (same day): close, wait ~10 s, open again: the loader stopped at the first try (crash_dump_00000006
  is 0 bytes: Luma couldn't write it; 00000005, from the reproductions before, is the same panic, 大逆転裁判's 0x48d000).
  That session also ended without an "exit:" line. So (A): the exit is missed and the game stays in memory; not timing.
  ~13 closes of 大逆転裁判 that day, 2 missed (+1 in the morning), Ocarina's all fine.
- CTRPF's side, from the plugin's own symbols (8c12aa5's 3gx has a symbol table): Luma's events are fetched by
  `KeepThreadMain` (its own thread, polling `PLGLDR__FetchEvent`), and on ABOUT_TO_EXIT it calls the plugin's callback
  first (our "exit:" line), then joins the main thread for up to 1 s and replies. So a box or lookup left open on the
  main thread can't hold the exit up, and a missing line means the event never came. Boxes open at the close: in good
  closes too, so not the trigger.

## 2026-12-21: 大逆転裁判 stops at start for a tester (1.3.0 test build); the HOME Menu out of memory after an 80 MB game

- The tester's zip: errdisp.txt, ocr_log.txt, a photo of the ErrDisp, an arm11 crash dump of 12-13 and their
  default.3gx (byte-identical to the test-build release's Kotoba3DS.3gx). Their console: Old 3DS family (64 MB app
  region, the plugin's block in the SYSTEM region, one game in the 80 MB mode), likely a Japanese 3DS LL.
- 大逆転裁判 (000400000014AD00, process "GO"): ErrDisp "generic" 0xD900458B at 0x003d2160 at every start. 0xD900458B =
  FS (module 17), description 395: "RomFS/savedata hash-check failed" (3dbrew). So one of the game's files, its update's
  or DLC's, or its save does not match its hashes, and the game stops itself on that result (the address is in its code).
- ocr_log.txt: 9 boot lines for this game (not 11), one for each of the 9 "GO" ErrDisps, in the same order. The
  memory fix works as on ours ("gave the game back 5120 KB", "process info 1"), and there is never a "start:" line.
  大逆転裁判2 (00040000001AE200) started and read in between, and so did seven other games.
- Their copy: 10352 KB committed at boot vs 10348 KB on the owner's Old 3DS XL (app region used 5232 vs 5228 KB), so
  one more 4 KB page of code. The game has a free update, ver. 1.1.0, which its paid DLC (ランドストマガジン 第1-8号)
  needs. The tester says they may have the update or DLC. So it is likely a different version. Which one the owner has
  is not checked.
- The tester's answers: (1) it still doesn't start with Luma's plugin loader off (Rosalina menu); (2) no mod, though
  they may have the update or DLC; (3) it started before Kotoba3DS was installed (Luma was already there).
- Conclusion: the plugin's code is not the cause. With the loader off no 3gx is loaded, and nothing of the plugin's
  survives a restart. The plugin writes only under `/3ds/kotoba3ds/` (checked: every path in plugin/Sources goes
  through `kRootDir` and its neighbours on CTRPF's SD archive; no save, extdata or other archive). The SD zip holds only
  `luma/plugins/default.3gx` and `3ds/kotoba3ds/`. What changed since the game last started is on their card: most
  likely damaged update, DLC or save data, or the SD card itself. One possible way a file got damaged: the forced
  restarts on that console before this, while files were being written (Ocarina of Time 3D's 0xE0A01839, 5 times on
  12-13 and 12-17, with builds from before the core-1 fix). Nothing shows that it happened.
- Asked of the tester: a fresh ocr_log.txt after a start with the loader off (no new boot line proves the loader was
  off); cartridge or download; what FBI lists for 0004000E0014AD00 (update) and 0004008C0014AD00 (DLC); back up the
  save with Checkpoint, then delete the update (and DLC) and start the game without them, then download them again
  (redownloads still work); check the SD card on a PC. No debug build is needed for this one.
- The same zip also shows the core-1 fix working on the tester's console: Ocarina of Time 3D (JPN) stopped with 0xE0A01839
  5 times on the older builds, and with 1.3.0 it starts and closes normally (an "exit:" line, 12-18 18:45). The 12-13
  crash dump (process "vs1", 0004000000078B00, prefetch abort) is from before that; the same game starts and reads now.
- New, likely ours: the 5 HOME Menu ErrDisps (process "menu", 0004003000008202, 0x00230e34, 0xD8C3FBF3 = module
  Application, description 1011 = out of memory) each match a session of 0004000000199200, a Dragon Quest game
  (its title screen read 冒険をする / ふっかつのじゅもん / プレゼントコード入力) that runs in the 80 MB mode
  (APPMEMALLOC 81920 KB): its 5 sessions and the 5 errors, paired in order. None of those sessions has an "exit:"
  line. So these errors are not connected to 大逆転裁判. The game itself starts and reads.
  On an Old 3DS the plugin's 5 MiB comes out of the SYSTEM region and stays there (SwapNotNeeded). In the 80 MB mode
  that region is 28 MB (44 MB in the 64 MB mode). The boot lines say 25884 KB used there, so ~2.7 MB was free, against
  ~12.7 MB in the 64 MB mode (32028 KB used). That is the same cause as the web browser freeze already known.
  To confirm: the same game with the loader off, and whether the HOME Menu stops when HOME is pressed, when the game is
  closed, or by itself. Options are for the owner once confirmed, since the block's size and place are Luma's.
- Later the same day (owner): the tester's copy is a physical cartridge bought in Japan. The game's RomFS and its
  save are on the cartridge, and the extra code page means the update's code is running, so the update is on the SD
  card. Suspects left: the update or DLC on the SD card (the likeliest; delete both with FBI, start the cartridge, and
  if it starts, download them again), or a bad read from the cartridge or its save (clean the contacts; back up the
  save with Checkpoint first, which also shows whether it still reads).
- The tester's second zip (same evening; no DLC was installed; the update was "Ver. 1.2", title version 2080, not
  1.1.0 as guessed above; the one more code page on their console is this update):
  - Update deleted, plugin loader off: two arm11 dumps (20:12, 20:17), process `loader`, the panic of the "loader stop"
    items (pc 0x14001900) but r0 = 0xD9004587 = FS, description 391, "NCCH hash-check failed?" (3dbrew). The stack has the
    game's title ID with media type 2 (game card) and 0x48d code pages, the size of the owner's copy. In Luma's loader.c
    the FS calls that stop this way are `loadCode`'s (open / size / read of the game's code), which run before
    `PLGLDR_LoadPlugin`. So the game's code on the cartridge fails its hash check, with nothing of ours involved.
  - Update downloaded again: 0xD900458B at 0x003d2160 as before, loader off or on. The update holds only 3.16 MiB, so
    most of the game's data still comes from the cartridge.
  - The loader really was off: 5 "GO" ErrDisps from 20:02 on, 2 boot lines in ocr_log.txt over the same time.
  - Conclusion: two separate parts of the cartridge (code, and RomFS or save) fail their checks, so a bad cartridge or
    bad contact. The SD card and forced restarts, suspected above, can't explain the first: the code is read from the
    cartridge, which the plugin never writes to. Ocarina of Time 3D ran at 20:01 on the same console; it isn't in the
    part of FBI's list in the photo, so likely a cartridge too, which would clear the slot (not confirmed).
  - Asked next: clean the contacts and seat it again; GodMode9, drive C:, A on the .3ds file, verify; another console.
- GodMode9's verify on the tester's cartridge (photo, 21:23): "C:/000400000014AD00_v00.3ds, Content0
  (28FE9000@00004000): Verification failed". Content0 is the game itself. GodMode9 runs without the 3DS's system, Luma or
  any plugin, so this settles it: the cartridge's data doesn't read correctly on that console. Not known: whether the
  contacts were cleaned first, and whether it is the cartridge or the slot (another console, another cartridge).
- Could the plugin have damaged the cartridge (owner's question)? No way to found: our code opens no cartridge, save or
  raw storage service and writes files only under `/3ds/kotoba3ds/`; its patches to the game are in memory. In the log we
  have, this game never got past its start with the plugin loaded, so it never ran with it. Not checked again: CTRPF's own
  source (its host is blocked here). A known cause that fits: later 3DS cartridges are thought to use flash memory that
  loses data when unused for long (Hackaday, 2025-12-18; GBAtemp thread 628539, whose modified GodMode9 refreshes such
  cartridges: its author's count was 72 fixed, 35 improved, 34 not).

## 2026-12-21: Dragon Quest XI and the HOME Menu's 0xD8C3FBF3 (Old 3DS family), what is known

- 0004000000199200 is Dragon Quest XI (the title ID GameBrew's page on its English patch gives). 5 sessions on 2026-12-18
  with the 1.3.0 test build, 5 errors: 2 min after the console's restart for the game in the first, 23-39 s in the
  others. (An Old 3DS restarts to change to the 80 MB mode, so that time starts about when the game does.)
- The game and the plugin work: "start:" every time; in the first session both screens read in 3.1 s and a lookup of 8 moves.
  The other four end at the "start:" line. No "exit:" line in any, so the HOME Menu stopped before the game was closed.
  Not in the log: whether HOME was pressed.
- Memory at the start: SYSTEM 25884 KB used of 28 MB (128 - 80 - 20 for BASE; not checked against 3dbrew, whose page
  didn't load), the plugin's 5120 KB included: 2788 KB free, 7908 KB without it. In the 64 MB mode 13028 KB.
  Luma 78d2a27 (memoryblock.c) takes the block from SYSTEM on an Old 3DS whatever the mode. `SwapNotNeeded` (2026-12-17)
  keeps it there while the HOME Menu is open; before that Luma tried to free it, which didn't work with private memory.
- The same error without this plugin: Luma issue 1218 (o2DS, Luma 9.1, Smash Bros., on going to the HOME Menu) and GBAtemp
  threads 542910 (leaving Pokémon Ultra Moon), 529441 and 569218 (on pressing HOME, plugin loader disabled too).
  Same process, same code, address 0x00230c80 / 0x002310ec on other regions' menus. Mostly extended-memory games. So
  the HOME Menu is short of memory there already; how much of this is ours only the loader-off test can say.
- The code's description (1011) is out of memory, its summary (6) is not: the reading fits but isn't proven.
- To reproduce here: any extended-memory game on the owner's Old 3DS XL.
- Reproduced (owner, Old 3DS XL, 2026-12-21): Pokémon Ultra Moon, HOME pressed: the same error at once (process "menu",
  0004003000008f02, 0x00230e00, 0xD8C3FBF3), before the HOME Menu shows. The tester's also came on going to the HOME Menu.
  Not done yet: the same with the loader off.
- A guess at how much it wants: SYSTEM use at a game's start is 32028 KB in the 64 MB mode and 25884 KB in the 80 MB mode, in
  every boot line: exactly 6144 KB apart. If that is memory the HOME Menu gives up in the 80 MB mode and takes back on HOME,
  it needs 6144 KB: 2788 KB free with the plugin (fails), 7908 KB without (works), 5860 KB with Luma's 2 MiB block (fails
  too, by 284 KB). So a smaller plugin wouldn't do; the whole block has to go while the HOME Menu is open.
- Ways, none built (Luma 78d2a27's source):
  1. Shared memory + Luma's swap (`UsePrivateMemory: false`, `SwapNotNeeded: false`): 5 MB to the SD card at each HOME press
     and back. No sockets then (known words from the PC, Make Anki cards) unless their buffer comes from elsewhere. Could be
     a second plugin file, only in `luma/plugins/<title ID>/` of these games (Luma takes that before default.3gx), so
     every other game stays as tested. Risk: Luma swaps when the game gets APT's answer (command 3) in ReceiveParameter; if
     the HOME Menu takes its memory before that, it is too late. Only a console can say.
  2. A warning when such a game starts on an Old 3DS (save first, don't press HOME): easy, fixes nothing.
  3. README: turn the loader off for these games. Luma has no list of games to skip: a folder for the game without a
     plugin in it falls back to default.3gx.
- Loader off, same console and game (owner, 2026-12-21): HOME opens, "although it takes a while for icons to load in". So the
  plugin is the trigger. The slow icons fit the guess above: the HOME Menu gave its memory up and loads its contents again.
- Trial built (owner's OK, bdf4683): `Kotoba3DS-swap.3gx`, way 1 above, for Ultra Moon only; it and default.3gx differ in the two
  bytes of the header's flags. New log lines: the kind of memory the plugin has, `swap: out` and `swap: back` with the
  time away. If HOME still stops the HOME Menu: no `swap: out` line for that session means Luma asked too late.
- Ultra Moon's boot line on the owner's card: APPMEMALLOC 81920 KB, SYSTEM 25884 KB used, as Dragon Quest XI's.
- To choose after the trial: the swap version only in extended-memory games' folders, or for every game on an Old 3DS (then
  the sockets' buffer, 128 KB of private memory, would have to come from outside the plugin's block; not looked into).
- The trial on the owner's Old 3DS XL (bdf4683, Ultra Moon, 2026-12-21): HOME opens, the game goes on afterwards and the plugin
  with it, repeated without trouble. In ocr_log.txt: 3 `swap: out`, 2 `swap: back` (away 24.5 s and 8.0 s, the visits
  included), the plugin used after each return, free memory the same before and after (573-574 KB). So Luma asks in time.
  How long the writing and reading of the 5 MB takes isn't in the log.
- As expected in shared memory: 6224 KB committed at the start instead of 11344 KB, so the plugin isn't counted in the game's
  memory, and the memory fix leaves the game as it is.
- Closing the game from HOME: "A console reboot is needed to close extended memory games", 0xD86007F3 (kernel, out of
  memory), B restarts, all well after. From Luma's source (memoryblock.c, plgloader.c): it brings the plugin back first
  when the game is woken up to end, the 5 MB aren't there any more because the HOME Menu has them, and it restarts the
  console, a case its authors planned for. An Old 3DS changes memory mode by restarting anyway. Not tried: a game that
  saves something while it is being closed, which this restart may cut off.
- One session ended with an "exit:" line and no swap before it, and the game was started again within seconds: likely a
  soft reset; to ask the owner.
- Owner's choice (2026-12-21): extended-memory games only (A), with no list of games: the plugin sees the mode (APPMEMALLOC) and
  sets itself up (d4c01d6). The copy it makes is byte-identical to the trial's CI file (`tests/test_swapver` with both
  files), so the second build in CI is gone. The copy is read back before it gets its name; when it can't be made the
  player is told not to press HOME. Not on the console yet.
- The self-setup on the owner's Old 3DS XL (d4c01d6, Ultra Moon, 2026-12-21, ocr_log.txt): the copy made in 2.7 s (read back;
  on the card it differs from default.3gx in the two flag bytes only), the message, the restart, then "up to date" in 0.7 s at
  the next start, HOME and back twice (11.2 s and 6.5 s away) with the plugin used after each, the game closed from HOME; then
  大逆転裁判 and Ocarina of Time 3D as usual, both with an "exit:" line. No new ErrDisp or crash dump.
- b971ef8: the README's other install, `luma/plugins/<title ID>/Kotoba3DS.3gx` for one game, was missed: there the setup
  would have failed (no default.3gx) or made a second file next to it, and Luma loads only one of them. Now that file itself
  is changed.
- b971ef8 on the same console (2026-12-21 and 12-22, ocr_log.txt): Ultra Moon's older copy updated itself at the first start
  (2.8 s, no message), "up to date" at the three after it; on the card it is b971ef8 but for the two flag bytes. *Make Anki
  cards* there: "not started: the swap version", and the owner says the message is right. No new ErrDisp.

## 2026-12-22: speed pass for the Old 3DS

- Owner's request: find what can be faster, above all on the Old 3DS; the OCR model not to be touched (asked: the model
  files only, the engine's code in `vocr/` may be changed); the same results on every saved screenshot; anything that
  changes how the plugin works to be offered, not built.
- **Where the time went** (Old 3DS XL's ocr_log.txt, 2026-12-16 to 12-21): a read is the spotter (809-816 ms top, 611-619
  ms touchscreen) + 210-600 ms a line; ~20 ms of screen copies; the plugin's own part is small. Lookups opened in 77-294
  ms, a move drew in 26-45 ms. First read: the model 251-265 ms.
- **How it was estimated**: no console here, so the reader built for the ARM11 (newlib, the plugin's flags) ran in Unicorn
  with each instruction charged by the ARM11's published latencies, 16 KB L1 caches, no L2, 45 cycles a miss. The old
  code came out at 805 / 608 ms for the spotter where the console logged 809 / 612, and at 350-1690 ms for lines
  logged at 388-1940 (the rest: "line k of n" drawn for every line, dictionary reads). The new numbers are this
  estimate's: **the console has to confirm them**.
- Done in `vocr/` (each routine: the same bits as before):
  1. `vocr__k2x8`, half of all the time: instructions reordered (found with a constraint solver) so none waits for a
     load or an SXTB16: 21.7 -> 17.4 cycles a pair of inputs, a PLD in the slot left over.
  2. The spotter's 3x3 layers: SMLAD on pairs of taps, bias and requantisation in one routine per stride / dilation
     (`vocr__k3_*`), SMMLA + SSAT; the 1x1 layers' input and requantisation in assembly. Spotter 805 -> 470 ms (top),
     608 -> 358 (touchscreen).
  3. The recognizer's float parts 8 values at a time (quantisation, a layer's outputs, depthwise layers), the single-
     position kernel, the head's compares by the floats' bits. Lines 27% quicker (1687 -> 1226 ms for 8).
  4. CRC-32 four bytes at a time (first read ~35 ms sooner).
- Done in the plugin: font metrics remembered (787 -> 46 font lookups to open a lookup, 870 -> 32 a move: each walked
  the system font's map); glyph scaling with the shares worked out once; the kept picture painted four pixels a round,
  screens copied a cache line at a time; red and blue blended in one multiply; deinflection rules by last character (10x);
  a line's dictionary check stops once 30% is reached or can't be; dictionary blocks 48 x 2 KB -> 24 x 4 KB (22%
  fewer SD reads in OCR checks, 43 -> 22 to open the file); "line k of n" at most every 500 ms (each frame shown costs 15-30
  ms there). Estimated: a move's drawing 37 -> 24 ms, opening a lookup 67 -> 38 ms of CPU + 1 read fewer, looking words
  up ahead a third of the CPU time. ~20 KB more memory.
- Checks: all 668 screens of both cards' shots/ (585 + 40 files), old vs new: natively and as ARM code (qemu-arm), modes
  s / b / w the same text; every box, line and confidence bit the same in the ARM build; 3 threads the same (111 screens);
  the older VOCR5 model too. `tests/test_vocr_kernels.c`: 26,700 random checks (deliberate mistakes are caught). Lookups: 107
  opened, 547 moves, every pixel of both screens the same; deinflection the same for 94,564 strings.
- The built plugin file too (02ee926, alpha-dev): its own code, taken from the 3gx (loaded at 0x07000100 by its symbol table,
  malloc and new redirected to a test program's), read all 668 screens under qemu-arm as an ARM11 MPCore: boxes, text and
  confidence bits identical. The same estimate on the two files, an 8-line screen with loading: 2.66 -> 1.80 s.
- On both cards since 2026-12-22 (New 3DS and Old 3DS XL); to compare: ocr_log.txt's "spotter
  N ms", "read N in M ms", "view: opened in", "draw avg".
- **Measured on the Old 3DS XL** (02ee926, 2026-12-22, a short session: 大逆転裁判 and Ocarina of Time 3D, 11 reads, 10 with text):
  spotter 811 -> 491 ms top, 613 -> 373 touchscreen (estimated 470 / 358). The same screens, spotter + lines: 17 lines 6513 -> 4533 ms;
  one line 1245 -> 819 and 1066 -> 697; two lines 1699 -> 1162 (30-35% less), the same text. First read's model 256 -> 221
  ms. Opening a lookup, median 192 -> 144 ms (not the same words). Drawing: 29 ms on average over 29 moves, above the 24
  estimated; the old log has only one lookup with moves (4, 45 ms), so not settled. Heap free before the first read 567 ->
  531 KB (36 KB less, not ~20), after it 466, flat. The limit was put back at every exit, no failure in the log.
- Ultra Moon ran its older copy in that session (809 ms spotter), which updated itself (3.1 s) for the next start; its two
  reads that found nothing, and one in Ocarina of Time 3D, had no Japanese on the screen.
- Tried and dropped: bigger recognizer batches (tiles of 8 / 12 frames, head of 32 / 48: no quicker on one core either);
  weights expanded to 16 bits first (4% at best); skipping zero inputs (only 1-8% of the pairs are zero); PLD in the
  depthwise layers (slower).
- Offered, **all five declined by the owner (2026-12-22)**, nothing of them built:
  (a) a second reading thread on core 1 (the system's core, which an Old 3DS game may use up to a limit): ~1.3x quicker reads
      at best (first told the owner 1.5-1.8x, which was wrong: 3dbrew says a share above 30% of that core doesn't seem to help
      on an Old 3DS), ~190 KB more memory of the ~500 KB free. Risks: the game's sound thread lives there, the CPU time limit
      is the game's own setting and can't be put back to 0% once set, and early games already broke on a thread there once.
  (b) the model and the dictionary loaded a while after the game starts instead of at the first read: that read
      ~0.3 s sooner; a hitch in the game while the card is read, and 2.6 MB taken even when nothing is ever read.
  (c) the lookup opened as soon as the first text block is read, the rest added while the player reads.
  (d) a plain background behind the entry on an Old 3DS instead of the dimmed game: a move ~7 ms quicker (24 -> 17).
  (e) the swap version compared with default.3gx by a build number instead of byte by byte: ~0.65 s less SD card work at the
      start of extended-memory games; a damaged copy would no longer be noticed.

## 2026-12-22: a second outside review (Gemini, of fc17272), checked claim by claim

- 14 findings. Each checked in the code; main.cpp's own functions, cut out and built against a stand-in SD card, ran old and
  new (a power cut at every write of the swap version's set-up; no memory for the screenshot's thread; mined.tsv cut short).
- **Real, fixed:**
  - F1: no memory for the screenshot writer's thread when the game exits or is swapped out (only for a picture put off by a
    lid close): the picture was written on CTRPF's event thread (4 KB stack), and nothing kept the plugin's own thread from
    starting on the next one meanwhile. Now it stays put off, and the plugin's thread writes it if there is still time.
    Never seen on the console. The review adds that a crash there would leave no "exit:" line either; it needs a lid close with a
    picture waiting and no 32 KB free, so it doesn't explain the loader stop (0xD86007F3), only one way to misread its log.
  - F2: a one-game install turned into the swap version: a power cut between ReplaceFile's two renames left no .3gx, and no
    plugin to run RecoverFile (so the review's own fix wouldn't have helped). Now only the four bytes of the flags are written, in
    place (`FlagSwapVersion`). The usual install needed nothing: the copy is made again at the next start, at any cut.
  - F3: `row_key` (mine.py): two readings of a word, or its entries in two dictionaries, saved within the same second
    counted as one; with `allow_duplicates` on, the second got no card (with it off, Anki refuses it anyway). The key now has the
    reading and the entry; imported.json's old lines still count (`is_done`).
  - F4: `.ktm`: the number of groups wasn't capped before it was allocated (a hand-made header only; a real file has
    ~40). Now 1024 groups (a 256 MB file) and 64 KB of keys.
  - F5: `mine.py --clear`: stopped on a line cut off inside a character (after its cards were made); wrote back the list as
    it was before the cards, so a word saved meanwhile was lost; wrote in place on an SD card in the PC.
  - F6: a one-game install without default.3gx made and removed a `.part` file at every start and logged "not updated".
  - F7, two of its three parts: a word saved after a last line without its end went onto that line (`SaveWord` now uses
    `AppendLines`); *Make Anki cards* said nothing when known.txt couldn't be written.
  - F9: `scope_css` (Anki cards): braces and commas in quotes or brackets, rules in @media or after an @import, a dictionary title
    with quotes. Jitendex's cards were never affected (its scoped stylesheet is byte-identical to before).
  - F10: `alpha-dictionaries` could put an older push's dictionaries over a newer one's. Skipped now, but only when the newer
    commit has another converter: the check the review proposed (skip whenever alpha-dev is ahead) would have
    lost the new files when the newer push took them from the cache. `release` / `test-release`: three tries at making the
    release once the old one is deleted. Updating it in place instead was left alone (see "one release tag per version").
- **Not real, or nothing that can happen, left as it is:**
  - F7's third part (WriteShot's Remove then Rename): there is no older file under that name to lose.
  - F8 (screenshot names by the second): two words saved within a second come from the same lookup, so from the same picture.
    A second picture would need a lookup closed, another screen read and a word saved, all in one second.
  - F11 (net.cpp): only ocr_server.py answers, with valid ports and "Content-Length" as written. A wrong port just fails
    to connect; newlib's atoi is strtol, which stops at the limit; without the header the reply is read to the connection's end.
  - F12: wrong. `GlyphInfo`'s fields have initialisers (ui_text.hpp), nothing uninitialised is read.
  - F13: a 0 byte in a tag id is never written by the converter, `tag()` checks the range, and a damaged file shows wrong text
    anyway.
  - F14: wrong. `ForEachLine` takes off a line's '\r'; libctru's LightEvent has a barrier (dmb) before the signal's store and after the
    wait's (synchronization.c).
  - Its "suspicions": nothing found. Its doc list: `vocr__k2x8`'s comment was wrong (12 bytes read past the weights, not 4; the
    32 spare bytes cover them), fixed; the function names it says CLAUDE.md has wrong aren't in CLAUDE.md.
- yomitan.py changed, so CI and `make_dicts.py` build their dictionaries again once (same output).
- **On the Old 3DS XL** (1cbe102, 2026-12-22, Ultra Moon as a one-game install, no default.3gx on the card):
  - First try, the file in the game's folder under another name: "swap version: couldn't be made (15 ms)", as
    `SetUpSwapVersion` only knows `Kotoba3DS.3gx` there and had no default.3gx to copy. Same in the builds before.
  - Named `Kotoba3DS.3gx`: changed in place in 27 ms (exactly two bytes differ from the build), restart, then shared memory and the
    swap version from the next start on; "not updated (no default.3gx ...)" there, no file made; a screenshot written, HOME
    pressed ("swap: out"). No "swap: back" line after it, so coming back from HOME wasn't logged this time (seen with
    d4c01d6 / b971ef8). No crash dump, errdisp.txt unchanged.
  - default.3gx put back afterwards.
- **Any file name for a one-game install** (owner's OK, 2026-12-22): `SetUpSwapVersion` asks Luma which file it loaded
  (`PLGLDR__GetPluginPath`, plg:ldr command 10; the same in Luma 13.0, 13.2.1 and master) instead of looking for
  `Kotoba3DS.3gx`. A file in the game's own folder is changed in place / refreshed under its own name; default.3gx makes the
  copy as before; a file loaded from anywhere else (Luma's load parameters) isn't touched. If Luma doesn't answer:
  the old way, by name. The call is already in the plugin (CTRPF makes it itself in `KeepThreadMain`), and
  `PLGLDR__FetchEvent` only reads memory, so the event thread is never in the middle of a request on that link (both read in
  1cbe102's code). Only extended-memory games on an Old 3DS get there. The log line now ends with the file's path.
  Checked with main.cpp's own functions on a stand-in SD card: five names, with and without default.3gx, updates, a power cut at
  every write.
  **On the Old 3DS XL** (9def7a8, 2026-12-22): default.3gx moved into Ultra Moon's folder as it was, none in `/luma/plugins/`:
  Luma's answer was that file, changed in place in 24 ms, one restart, the swap version from then on. HOME pressed ("swap:
  out"), again no "swap: back" after it in the log. default.3gx put back afterwards.
- **The speed pass on the New 3DS** (02ee926, 2026-12-22, 3 games, 5 reads, all with text): spotter 101-102 -> 62-63 ms top, 79 -> 49-50
  touchscreen; heap free after a read 258-262 KB at the lowest (304-305 before the speed pass); nothing failed, "exit:" at
  each close but the last session's (its log ends after a lookup). The card has 9def7a8 since.

## 2026-12-26: Pillow is optional

- A tester's OCR server answered "not an image: No module named 'PIL'" with Pillow installed (in another Python, most likely).
  The owner's choice: the tools work without it, it isn't removed (a card's WebP picture is smaller than a PNG).
- `tools/picture.py`: QOI, BMP, RGB565 and PNG in, PNG out, standard library only. Used only when `import PIL` fails; with
  Pillow nothing changed. The server and mine.py say so once at start, with the pip command for the Python that runs them. The
  error for an unreadable screenshot is "the PC couldn't read the screenshot: ..." now.
- Checked: the same pixels as Pillow from every kind of file (random QOI streams too), damaged files refused, the card-queue
  test with a server that has no Pillow.
- The PC's own screen reading taken out (owner, same day): `pick_crop.py`, `ocrprep.py`, `/ocr` (an old plugin is told to
  update), manga-ocr for words without a sentence (they get their card, the sentence empty), `mine.py --no-ocr`, and
  `parseOcrReply` in net.cpp, which nothing called. An old "ocr" section in config.json is ignored. The RGB565 upload stays:
  the plugin sends old BMP screenshots that way. `tests/test_ocr.py` is `tests/test_server.py` now.
- Dead code taken out (owner, same day), nothing read or shown differently:
  - the search by kanji parts, which never got a screen: `radicals()` / `kanjiWithRadicals()` in dict.cpp, RADKFILE in
    build_dict.py, make_dicts.py's note about `jamdict`. Header bytes 24-39 are 0 in new files; older files open as before, and older
    plugins open new ones. Jitendex and JMnedict built with the old and the new converter: every entry, key and fence the same.
  - in core/: `ocrProfile` and `kt_vocr_prof` (the speed-test hooks), `findLines`, `setOptions`, `setSpeedSections`,
    `modelInfo` and its text, `headGate()` / `twoLevel()`, `memoryLent`, `utf8PopBack`; `definition_html` in mine.py; `decode_runs` and `file_title`
    moved into the tests that use them.
  - kept: the fallbacks (box reader, VOCR5, dict.bin, BMP screenshots); then, also the owner's OK:
  - the typed search (`kt::search`, `Dictionary::prefix`, `romajiToKana`, `summaryLine`, `detailText`, `Result::prefixOnly`, which
    only that search set) and known.txt held whole in memory (`KnownWords::load` / `adopt`): only tests called them. The tests
    look their words up with `scanAt` and give known.txt through `openFile`, as the plugin does.
  - old branches the owner is deleting on GitHub (a session here may not), with their last commits: bootlog 4452e7ca25, freq b421a843d4, heap cf964ba72f, mem-fix 6a71c1f437, release-1.1.0 1ae03f6045, speed2 314686e13d, symbolize 4db9b2938b, ui-overhaul 00b22c1177, ui-speed 2783604cdd.

## 2026-12-26: CLAUDE.md cut to half

The owner asked what in it is needed for the work: about half; the rest was a diary, some of it out of date. What was cut from the other
sections (file inventories, function lists, background of the constraints) is in the version before this one, in git at 9503879.
Its two status sections, as they stood, are below; what is still open is in CLAUDE.md. Out of date in them:
- "this build on a New 3DS (nothing of it should run there)": seen 2026-12-26 (ocr_log.txt, 9def7a8): an extended-memory game
  (00040000001CA900) starts there with "memory left as it is", nothing of the swap version runs, reads and Make Anki cards work.
- "On a New 3DS: the exit wait ... for the first time with this build": it has run there since 2026-12-17 ("exit:" lines).

### Current state (2026-12-26)

- `test` was brought up to `alpha` on 2026-12-26 (the owner's OK): Pillow optional, the PC's screen reading gone, and the dead code taken out (kanji parts, typed search,
  known.txt in memory, speed-test hooks; `docs/dev-history.md`). Its plugin (adb7881) is on the New 3DS card since 2026-12-26,
  not started yet; the Old 3DS card still has 9def7a8's. The laptop's `kotoba-3ds-main/tools` is in step with `alpha`.
- The move before it, 2026-12-22 (the owner's OK): the swap version for the Old 3DS's extended-memory games
  (`core/swap_version`), the speed pass of 2026-12-22 and the second Gemini review's fixes (`docs/dev-history.md`). The plugin's
  code is 9def7a8's, on both cards on 2026-12-22, run in Ultra Moon on the Old 3DS XL and in several games on the New 3DS
  (2026-12-26: reads, a saved word, Make Anki cards). CHANGELOG.md is the owner's to write, on `test`.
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

### Still to do

- Pillow optional in the PC tools (on `test` since 2026-12-26): a card made without Pillow with the real 3DS and Anki.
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

## 2026-12-27: speed pass over the whole plugin

The owner asked for a list first (20 proposals, a Claude Doc), then for the recommended ones (1-11) and 12, the new dictionary layout. Not
chosen: remembering what the last read found (13), drawing only what changed on a move (14), loading at the first read on a second
thread (15), fewer connections for Make Anki cards (16), a stored dimmed picture (17), the screenshot writer's buffer (18), a prefetch in
the boot scan (19), asking for the lid less often (20).

What changed, and what it was before:
- **First read of a session:** `KnownWords::add` asked the file whether it had the word, a read of known.txt for each saved and marked word
  (200 words: 187 reads, ~0.5 s; nothing in the log showed it). The words are kept in memory whatever the file has.
- **Frames:** CTRPF's `OSD::SwapBuffers` always waits for the next refresh of both screens (read in the build's code: `GSP::WaitBufferSwapped`).
  "Reading the screen..." doesn't wait any more (a linker wrap, `g_showWithoutWaiting`), and later boxes of a read copy only the box. One
  frame less at a lookup's opening (an extra swap "to let CTRPF finish") and one at its close (the game's picture was drawn twice).
- **Log and settings:** a read's lines are written when the lookup's idle work is done, the close's lines and changed settings once the
  game runs again. The saved-word count is kept (it was a pass over mined.tsv for every save and menu step), Saved words' list is made
  again only after a deletion.
- **The OCR's inner loop** (`vocr__k2x8`): LDRD for the inputs and the weights, 15 cycles a pair of k, was 17. The depthwise layers go 32
  channels at a time, so their weights stay in the L1 cache.
- **Kanji check** (`wordCover`): the longest match only, none that ends before the kanji, and no more places once one word of two characters
  covers it.
- **24-bit screens** (BGR8): filled, painted and written on in words, as the other formats were.
- **Opening a dictionary:** the fences and the tag table in one read each: 4 reads, was 23. In one malloc'd block, so a file whose index doesn't fit
  in memory is refused with a message (it aborted the plugin).
- **Idle work** (`splitWord`): the text is split into words one at a time, and only as far as the next press needs. The longest step between two
  looks at the buttons: 7-13 reads, was 99 (~0.3 s, in which a quick tap was missed). The masks' cache and the answers' cache are emptied
  together: an answer remembered without its masks cost a read for each entry (し: 147 in one step).
- **.ktd version 4:** the keys in sorted 4 KB blocks, each key written as what it adds to the one before (`build_dict.py`, KEY BLOCK). Jitendex:
  1,759 blocks for 594,424 keys, 22 KB of fences read (was 73), 48.1 MB (was 56.7), 71 KB less of the heap. JMnedict 56.4 MB (was 65.7). Plain
  blocks (no shared starts) were 2,943 and 60 KB. dict.bin unchanged, byte for byte. Plugins before this one say the file is newer than the plugin.

Checked, old code and files against new:
- 800 made-up screens (half of them blurred, scaled, JPEG or low contrast) on the ARM build under qemu: 3,578 boxes, 3,557 lines, 5,343 second
  guesses, every confidence's bits and every paragraph the same. The same screens natively in all three reading modes: the same text.
- The owner's 585 screenshots (615 screens), the same two ways: nothing changed (1,940 boxes, 1,546 lines, 2,594 second guesses). Dictionary
  reads per screen there 2.0 -> 0.7 on average, at most 43 -> 17. The Old 3DS XL card's 45 more: nothing changed either.
- 319 lookups moved through word by word (4,515 moves): everything shown and every pixel the same; 2,233 more with random presses in the middle of
  the idle work: the same selections and entries.
- Every key of dict.bin (594,424), 2.7 million starts of keys and 1.1 million near misses in the new file (in `test_display` now); every entry, tag and
  key of Jitendex and JMnedict, version 3 against 4; 30,000 damaged files opened under ASan.
- Drawing: the same pixels in all five screen formats.

Estimated (an ARM11 simulator written for this, ~4% under the Old 3DS XL's log for the spotter; card reads counted): a top-screen read on an
Old 3DS 1,329 -> 1,246 ms of CPU; dictionary reads during a read 11.2 -> 4.0 on average (90th percentile 37 -> 14); a lookup's idle work 420 ->
304 reads, its opening 9.6 -> 7.4 (4 of them the frequency files'). The console's:

New 3DS, 3d5f156, the same day (ocr_log.txt: 25 reads in 4 sessions, 3 games, no error, clean exits), against the 11 reads since the 22 December
pass (before that the spotter took 102 ms: don't compare with those):
- spotter 62.8 -> 60.9 ms top, 49.3 -> 47.9 touchscreen (~3%, less than the single core's estimate). The same 17-line screen, whole read:
  520, 521, 460 -> 474, 444, 474 ms.
- a read's time outside the reader (the box's frame): ~11 -> 2-4 ms.
- "opened in", later reads of a session: median 88 -> 50 ms; first reads 98-129 (one 1,568) -> 72-85. Part of it is only moved: the log's write
  counted in it before, and comes after the idle work now.
- Select between dictionaries 101-113 -> 27-41 ms. Heap free after a read 257-262 -> 324 KB.
- Not in the log: the saved / marked words' part of a session's first read. Not tried yet: saving a word, a changed setting.

Old 3DS XL, 3d5f156, the same day (20 reads, 4 sessions, no error), against the 13 reads since the 22 December pass, the same screens:
- the lines' reading 7-12% faster (17 lines 4,039 -> 3,511-3,653 ms; 2 lines 743 -> 657, 789 -> 725). **The spotter is no faster** (491 ms top before
  and after, touchscreen 373 -> 372), where the simulator said 4%: its figures for the spotter's gains aren't to be trusted.
- whole reads: 4,540 -> 4,013, 1,175 -> 1,101, 838 -> 791, 710 -> 680 ms; outside the reader 4-20 -> 2-7 ms.
- "opened in": first reads 176-239 -> 118-135 ms, later ones' median 134 -> 76 (part of it the log's write, moved). Heap free 466 -> 533 KB.
- Ultra Moon: its copy updated itself at the first start and ran from the second; HOME and back into the game works. 4 screens without
  Japanese text (two blank, two English) gave "no text found", in the old code too.

## 2026-12-28: Bowser's Inside Story DX at its first giant battle (New 3DS), taken up again

- The crash: 00040000001CA900, New 3DS, the cutscene before the first giant battle, only with a plugin loaded. ErrDisp generic, 0xD8E007F7
  (kernel: invalid handle), always at 0x0050409C, no dump. Eight times in errdisp.txt (2026-11-27, 2026-12-28 with 3d5f156).
- What November found (commits 9b79a78, acdf33f, 575bcaf; the notes were taken out of CLAUDE.md in 74efc00): the game runs in the 124 MB
  mode and commits all of it at the start (126976 of 126976 KB); Luma takes the plugin's block from the game's region there. The patched
  memory answers didn't help. A stub plugin (CTRPF only, nothing of ours) stopped at the same place with a 5 MiB block, and also with 2 MiB.
  The address is outside the exe (00100000-00389000): code loaded later. "Too little memory" was a theory, never shown.
- What was missed: DiagWatch's line said **address arbiters 2/2 [NEAR A LIMIT]**. Luma's pm (as Nintendo's) gives an application 2. libctru
  makes one for its locks (`__sync_init`, called by CTRPF's KeepThreadMain), counted as the game's; the SDK makes the game's first. A
  third fails, and using the handle that wasn't made is "invalid handle". Fits both stubs (both have CTRPF) and the error code; the memory
  theory fits neither well. CTRPF raises the thread limit for itself (`PatchMaxThreads`, +4), not this one.
- Tried on the console (fcef617, limit raised to 3 before the game's first instruction): **not it**. The same crash, and the game never had more
  than 2 arbiters in use (17-18 of 36 threads, 5 of 32 events, 3 of 16 shared memory: nothing near a limit). Taken out again.
- The same run looked at 0x0050409C every frame for ~240 s and never found code there: the module is loaded and fails between two frames.
- Against "too little memory" as well: the game runs on an Old 3DS with 64 MB in all; with the 2 MiB stub a New 3DS gave it 122.
- **The cause**, from the game's own code (copied from the console once by an alpha build, aaa1e43; not kept in the repo). 0x0050409C is in the module
  HugeBattle.cro, at 0x8A09C of the file (the only one of its 13 error reports at a ...09C): `CtrThread` waiting for its thread to
  end, with a handle of 0. The module starts a thread of its own for every file it loads or unpacks (functions at 0xD17B0 and 0x129CB4,
  used all over). Making one fails with a "status" level error when the limit of threads is reached (0xC860180C), and the SDK's
  HandleInternalError lets that level pass; waiting for handle 0 is a "permanent" one, and stops the game.
- The limit is 32 for a game. The plugin's threads count as the game's (17 in use in all at the first frame); CTRPF's
  `PatchMaxThreads` adds 4, fewer than it makes. A log line per frame showed 18 of 36 at most: the burst and the stop come between two
  frames. It also explains both stubs, and that the loader off is fine (owner, 2026-12-28: it gets past the cutscene).
- Fix: `GiveGameItsThreads`, limit 48 before the game's first instruction. CTRPF's 4 pile up from game to game until a restart, so the
  crash may not have come after several games in a row.
- **Confirmed on the console** (2026-12-28, New 3DS, 281da2f, the first game after a restart: "threads: 6 in use, limit 36 -> 48"): past the
  cutscene and into the battle, after nine stops at that address (errdisp.txt). The most threads at the end of a frame: 19 before it, 34 at the
  battle's start; the peak inside the frame isn't known (the old limit was 36). The next start said "limit 52 -> 48": CTRPF's 4 do pile up.
- In giant battles the picture is turned by 90 degrees (the console is held sideways): nothing is read there ("3 vertical" lines). The
  owner: not to be worried about.
- The alpha-only diagnostics are out again (KT_ALPHA_DIAG in build.yml and the Makefile, fcef617 .. 281da2f).
- To read a game's code again: git show aaa1e43 has `CopyGameCode` and core/game_code.hpp.

## 2026-12-28: b0ecc4f (1.3.1 with the thread limit) on the Old 3DS XL

- Ultra Moon, Ocarina of Time 3D and 大逆転裁判, the last two without a restart between them: all start and read, no new crash dump. Threads: 5
  in use at the start, limit 36 -> 48 in the first two, 52 -> 48 in the third. HOME and back in Ultra Moon with the new copy (11 s
  away). The menu on L + R was kept. "Get them from my PC" worked in 大逆転裁判 (3591 words) and not in Ocarina (error -115, four times: known).
- **The HOME Menu stopped once** (12:49:58, ErrDisp 0xD8C3FBF3, process "menu"), in Ultra Moon's first start of the day. That start ran the
  copy of 3d5f156 (no "boot: threads" line; it had just updated itself for the next start), so 1.3.1's changes weren't in it. The
  session's last line is "screenshot written", ~40 s after the console's restart for the game; no "swap: out". The owner: it stopped
  right as HOME was pressed; the next start had the updated copy.
- With the swap version the log has 13 Ultra Moon starts and 17 "swap: out": this is the first failure. Six of the starts that worked had
  also just updated the copy, so that isn't it by itself.
- From Luma's source (78d2a27): the kernel part tells the loader when the game gets APT's answer to going HOME (SendSyncRequest.c,
  command 3), and only if the loader's state is "running"; the loader then asks the plugin and writes the 5 MB. If the HOME Menu wants its
  memory first, or the notice doesn't come, it stops like this. Which of the two isn't known. Both are in Luma, not in the plugin.

## 2026-12-28: b0ecc4f on the New 3DS

- Nine starts one after another without restarting the console: 大逆転裁判, Bowser's Inside Story DX, Resident Evil Revelations, 逆転裁判123, Mario &
  Luigi RPG 4, nintendogs + cats, Ultra Moon, A Link Between Worlds, Bowser's Inside Story DX. All closed with an "exit:" line; no new ErrDisp or crash
  dump. Threads: 6 in use at every start, limit 36 -> 48 at the first and 52 -> 48 at the eight after it: CTRPF's 4 more are taken
  back each time.
- A read in each of the 8 games, lookups in 6. The failed reads looked at have no Japanese on them (Ultra Moon and nintendogs are in English, a film
  scene without text).
- A word saved and taken back (mined.tsv is its header only, no screenshot). "Get them from my PC" with Anki closed gives the PC's message.
- The giant battle wasn't played again with this build as far as the log shows; `GiveGameItsThreads` is the same as in 281da2f, which was.
- One screenshot took 16.4 s to write (3 KB, 大逆転裁判, during its opening; the next longest of 23 is 4.0 s). Nothing was lost: the writer has the
  lowest priority on the game's core. `OnGameExit` waits 8 s for it at most.
