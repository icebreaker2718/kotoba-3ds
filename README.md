# Kotoba3DS: Japanese OCR and dictionary plugin for Nintendo 3DS

An on-device Japanese OCR and dictionary plugin for modded Nintendo 3DS and 2DS consoles running Luma3DS. Press a hotkey mid-game to pause, read the text on screen, tap words for full dictionary lookups, and save them with their sentence and screenshot. Later, sync your saved words to a PC to generate Anki cards automatically.

[Demo Video](https://www.youtube.com/watch?v=9XYxbCiFU0c)

No PC or internet connection is needed while playing.

> **This is the test version of Kotoba3DS.** There are currently no new features to test: it matches the full release, 1.3.1. The links below download the test build.

> **Updating from an older version?** Check [UPDATING.md](UPDATING.md). See [CHANGELOG.md](CHANGELOG.md) for what's new.

Massive thanks to bee-san for creating the OCR model this project uses [vita-vn-ocr](https://github.com/bee-san/vita-vn-ocr). The plugin would not be possible without her work!

## Features

- **Fast on-device OCR:** Reads dialogue boxes, speech bubbles, menus, and subtitles in ~0.25s on a New 3DS (~2s on an Old 3DS/2DS). Strips furigana and "next" arrows, and uses the dictionary to fix uncertain kanji (`造跡 → 遺跡`).
- **Full dictionary lookups:** Ships with [Jitendex](https://jitendex.org) and [JPDB](https://jpdb.io) frequency ranks, with automatic deinflection (`食べられなかった → 食べる`). Add your own Yomitan dictionaries (definitions, pitch accent, frequency) and cycle through them with **Select**.
- **One-button mining:** Press **A** to save a word along with its sentence and screenshot directly to the SD card. Press **Y** to mark words as known.
- **Known-word highlighting (optional):** Saved words, marked words, and your existing Anki vocabulary appear in green during lookups.
- **Anki integration (optional):** Send saved words over Wi-Fi (or via ftpd / SD card) to turn them into [Lapis](https://github.com/donkuri/lapis) Anki cards with screenshots, sentences, definitions, pitch accent, frequency, and audio.

## Install

Requires any modded 3DS or 2DS with [Luma3DS](https://github.com/LumaTeam/Luma3DS) v13.0+ (v13.2+ for Wi-Fi Anki sync) and ~85 MB of free SD card space (~60 MB once installed).

### Option A: Over Wi-Fi with 3dsDL (recommended)

If you don't have [3dsDL](https://ankush.one/3dsDL/), install it first via FBI (**Remote Install → Scan QR Code**).

1. Open 3dsDL and scan the QR code below (or enter the URL) with the download folder left at `sdmc:/`:

   <img src="docs/qr-sd-zip-test.png" alt="QR code for the test build's Kotoba3DS-SD.zip" width="180">

   `https://github.com/icebreaker2718/kotoba-3ds/releases/download/test-build/Kotoba3DS-SD.zip`

2. Go to **Files → Kotoba3DS-SD.zip → Extract → Here** (choose **Overwrite** if prompted—your saved words, screenshots, and settings won't be touched, though any existing `default.3gx` plugin will be replaced).
3. Select **Delete Archive** to reclaim the space.

### Option B: With an SD card reader

Download **Kotoba3DS-SD.zip** from the [test build](../../releases/tag/test-build) and extract it to the root of your SD card.

<details>
<summary>Manual file-by-file install</summary>

| Release file | Destination |
|---|---|
| `Kotoba3DS.3gx` | `SD:/luma/plugins/default.3gx` (all games) **or** `SD:/luma/plugins/<TitleID>/Kotoba3DS.3gx` (single game) |
| `jitendex.ktd` | `SD:/3ds/kotoba3ds/dicts/jitendex.ktd` |
| `jpdb.ktm` | `SD:/3ds/kotoba3ds/dicts/jpdb.ktm` |
| `Kotoba3DS-ocr-model.zip` | Extract to SD root (creates `SD:/3ds/kotoba3ds/ocr/`) |

</details>

### Enable the plugin

1. Open the Rosalina menu (**L + D-Pad Down + Select**) and set **Plugin loader: [Enabled]**.
2. Launch a game and wait a few seconds for the plugin to initialize.
3. Press **ZL + ZR** when text is on the top screen to run a lookup.
   - **Old 3DS / 3DS XL / 2DS:** Since these models don't have ZL/ZR, press **Select** first to open the menu, pick *Read the top screen*, and bind your own hotkey.

> Luma only loads one `.3gx` plugin at a time, so Kotoba3DS can't run alongside cheat plugins.

## Usage

### Lookup screen

Press your lookup hotkey to pause the game and scan the screen. Detected text appears on the touchscreen—tap any character to look up the word starting there. The entry renders over the dimmed top screen (layout inspired by [Rubi for Vita](https://github.com/bee-san/Rubi_for_vita)).

| Input | Action |
|---|---|
| **Tap character** | Look up word at that position |
| **Circle Pad ◀ ▶** | Previous / next word (hold to repeat) |
| **Circle Pad ▲ ▼** | Previous / next line |
| **D-Pad ▲ ▼** / **C-Stick** | Scroll definition |
| **D-Pad ◀ ▶** / **L / R** | Cycle alternative matches at the same position (`1/3`) |
| **A** | Save word (press again to undo) |
| **Y** | Mark word as known (press again to undo) |
| **Select** | Switch dictionary for this lookup |
| **X** | Peek at the game behind the overlay (press again to return) |
| **Start** | Save screenshot only, e.g. for bug reports (press again to undo) |
| **B** | Close and resume the game |

### Reading modes

By default, Kotoba3DS scans the entire screen. For games with a fixed dialogue box or subtitles, setting a per-game **Reading area** (**Select → Reading area**) is faster and avoids picking up stray UI text—especially helpful on Old 3DS models.

<details>
<summary>Reading area controls &amp; menu reference</summary>

**Reading area controls:**
- **D-Pad:** Move box (`L + D-Pad` to resize, hold `R` for larger steps)
- **Stylus:** Draw box directly (touchscreen)
- **X:** Switch screens | **A:** Save | **Y:** Clear | **B:** Cancel

Leave a small margin around the text so longer lines don't get clipped.

**Menu** (opens with **Select** by default; wherever this page says **Select → ...**, use your own hotkey if you changed it):

| Option | Description |
|---|---|
| *Read the top screen / touchscreen / both* | Bind or disable hotkeys |
| *Open this menu* | Change the menu's hotkey. To read with **Select**, change this one first |
| *Touchscreen text shows on* | Show touchscreen OCR results on the touchscreen (tap) or top screen |
| *Hide (X)* | Configure **X**: transparent, hidden, or cycle both |
| *Known words in green* | Toggle green highlighting for known/saved/Anki words |
| *Saved words are written* | Save using standard kanji spelling (`ちょっと → 一寸`) or as shown in-game (`たべた → たべる`) |
| *Reading area* | Set or clear the scan region for the current game |
| *Last lookup* | Reopen your previous scan |
| *Saved words* | Browse mined words (**Y** deletes an entry) |
| *Make Anki cards* | Push saved words to your PC over Wi-Fi |
| *Known words* | Sync your Anki vocabulary from PC, or clear synced / **Y**-marked lists |
| *PC* | Auto-discover your PC or enter its IP manually |
| *How to use* | Quick in-game control reference |

</details>

### Extended-memory games (Old 3DS / 2DS)

Large titles like *Dragon Quest XI* and *Pokémon Ultra Moon* run in extended memory mode on Old 3DS/2DS models. The first time you launch one, Kotoba3DS configures a swap copy and reboots the console once for that game. Afterward:
- Opening the HOME menu takes slightly longer while the plugin swaps to the SD card.
- Wi-Fi features (*Make Anki cards* / *Known words*) are unavailable inside these games—use them from any standard game instead (your saved words are shared).
- Save before pressing **HOME**. On rare occasions the HOME menu crashes there and the console has to restart.
- If Luma prompts that a reboot is needed to close the game, press **B**.

## Adding custom dictionaries

You can add Yomitan dictionaries of most kinds (monolingual, names, grammar, pitch accent, frequency), but not single-kanji dictionaries. Requires [Python 3.9+](https://www.python.org/downloads/) on a PC (on Windows, check **"Add python.exe to PATH"** during install).

1. Download this repo (**Code → Download ZIP**) and extract it.
2. Create `tools/dictionaries/` and drop your Yomitan `.zip` files inside (leave them zipped).
3. Run **Make 3DS dictionaries.bat** (Windows) or `python3 tools/make_dicts.py` (macOS/Linux).
4. Copy the generated files from `tools/dictionaries/for-3ds/` to `SD:/3ds/kotoba3ds/dicts/`.

Pitch accent and frequency dictionaries display automatically alongside any active definition dictionary.

> **Keep a full dictionary first alphabetically.** Kotoba3DS uses the first dictionary to segment words. If a smaller dictionary sorts ahead of `jitendex.ktd`, rename it (e.g., `dojg.ktd` → `z-dojg.ktd`).

## Making Anki cards

Saved words live in `SD:/3ds/kotoba3ds/mined.tsv` until you're ready to export them.

### Prerequisites

- Windows, macOS, or Linux PC on the same network as the 3DS (the 3DS itself only supports 2.4 GHz Wi-Fi)
- [Anki](https://apps.ankiweb.net) desktop + [Python 3.9+](https://www.python.org/downloads/)
- Internet access on the PC (for word audio)

### One-time setup

1. Download this repo (**Code → Download ZIP**) and extract it somewhere permanent.
2. Open a terminal in the extracted folder (`kotoba-3ds-test`).
   - *(Optional)* Install Pillow for smaller card screenshots: `python -m pip install pillow` (use `py` on Windows or `python3` on macOS/Linux if `python` isn't found).
3. In Anki:
   - Install **AnkiConnect** (**Tools → Add-ons → Get Add-ons**, code `2055492159`) and restart Anki.
   - Import the **Lapis** note type from [Lapis releases](https://github.com/donkuri/lapis/releases) (**File → Import**), if you don't already have it.
4. Put your Yomitan `.zip` dictionaries in `tools/dictionaries/` (leave them zipped):
   - **Definition (recommended):** `jitendex-yomitan.zip` from [jitendex.org](https://jitendex.org)
   - **Pitch accent (optional):** e.g. *[Pitch] NHK2016* from [MarvNC's collection](https://github.com/MarvNC/yomitan-dictionaries)
   - **Frequency (optional):** e.g. JPDB from [jpdb-freq-list](https://github.com/MarvNC/jpdb-freq-list/releases)
5. With Anki open, run:
   ```sh
   python tools/mine.py setup
   ```
   This generates `tools/config.json`, verifies Lapis, creates `Mining Deck` if needed, and indexes your dictionaries (takes 1–2 minutes the first time). Change the target deck anytime in `tools/config.json`.

### Exporting cards & syncing known words

1. Open Anki and start the local server:
   ```sh
   python tools/ocr_server.py
   ```
   Allow Python through your firewall on private networks if prompted.
2. On the 3DS, open **Select → Make Anki cards**. Duplicate words are skipped automatically, and you'll be prompted to clear exported entries from *Saved words* when finished (screenshots remain on the SD card).
3. To highlight your existing Anki vocabulary in green on the 3DS, run **Select → Known words → Get them from my PC** while `ocr_server.py` is running.

If the 3DS doesn't auto-discover your PC, enter the IP/port printed by `ocr_server.py` under **Select → PC**.

### Exporting without Wi-Fi (SD card or ftpd)

Once setup is done, you can bypass `ocr_server.py` and pull directly from the SD card or ftpd:

```sh
# SD card reader (replace E:/ with your drive/mount point)
python tools/mine.py --sd E:/

# ftpd running on the 3DS
python tools/mine.py --ftp 192.168.1.50:5000

# Sync Anki known words back to the 3DS (--ftp works here too)
python tools/mine.py known --sd E:/
```

Useful flags: `--dry-run` (preview without creating cards) and `--clear` (remove imported words from the 3DS). You can save `source.sd_root` or `source.ftp_host` in `tools/config.json` to run `python tools/mine.py` with no arguments. `tools/imported.json` tracks already-imported entries to prevent duplicates.

<details>
<summary>Customizing cards, fields, tags, and audio (<code>tools/config.json</code>)</summary>

- **Game names:** Map Title IDs to game names under `games` in `config.json`. Names populate `MiscInfo` and card tags (check your first card's `MiscInfo` to grab a game's Title ID).
- **Known words filter:** By default, known words are pulled from the first matching field (`Expression`, `Word`, `Vocab`, `Vocabulary`, `Term`, `Kanji`, `Japanese`, `Front`) across all notes. Restrict this with `known.query` (e.g. `"deck:Mining Deck"`) and `known.fields`.
- **Missing data flags:** Cards missing a dictionary definition or audio are tagged `no_definition` / `no_audio` and given **flag 1 (red)** for easy cleanup in the Anki browser. Configure via `anki.missing_definition_tag`, `anki.missing_audio_tag`, and `anki.flag_missing` (`0` to disable).
- **Lapis field mapping (`anki.fields`):**

  | Field | Default content |
  |---|---|
  | `Expression` / `ExpressionReading` | Word and reading |
  | `ExpressionFurigana` | `食[た]べる` |
  | `ExpressionAudio` | Word audio |
  | `MainDefinition`, `Glossary` | Full Yomitan-styled definition HTML |
  | `Sentence` | Game sentence with the target word bolded |
  | `Picture` | 2× screenshot of the scanned screen(s) |
  | `PitchPosition` / `PitchCategories` | e.g. `[2]` / `kifuku` |
  | `Frequency` / `FreqSort` | Harmonic rank from frequency dicts |
  | `MiscInfo` | Game name and timestamp |

  Available template placeholders: `{expression}`, `{reading}`, `{furigana}`, `{audio}`, `{definition_html}`, `{definition}`, `{sentence}`, `{picture}`, `{pitch_position}`, `{pitch_categories}`, `{frequency}`, `{freq_sort}`, `{game}`, `{game_tag}`, `{time}`, `{inflection}`, `{query}`, `{title_id}`. (e.g., set `"IsWordAndSentenceCard": "x"` for word + sentence cards.)

- **Audio sources (`audio.sources`):** Tried in order until a match is found:
  ```json
  "sources": ["local", "jpod101", "jpod101-alt", "lingualibre", "forvo"],
  "forvo_key": ""
  ```
  - `"local"`: Local Audio Server for Yomitan (`http://127.0.0.1:5050`), skipped if not running.
  - `"jpod101"` / `"jpod101-alt"`: JapanesePod101 recordings.
  - `"lingualibre"`: [Lingua Libre](https://lingualibre.org) native recordings.
  - `"forvo"`: Official [Forvo API](https://api.forvo.com) (requires a paid API key in `forvo_key`).
  - Custom sources are supported via `{"name": "custom", "url": "http://example.com/audio?term={term}&reading={reading}"}` returning audio or a Yomitan JSON audio list.

</details>

## SD card layout & troubleshooting

<details>
<summary>Files on the SD card</summary>

```text
/luma/plugins/default.3gx                     The plugin
/luma/plugins/<TitleID>/Kotoba3DS-swap.3gx    Swap copy for extended-memory games (Old 3DS/2DS)
/3ds/kotoba3ds/dicts/                         Dictionaries (.ktd / .ktm)
/3ds/kotoba3ds/ocr/                           OCR model files
/3ds/kotoba3ds/mined.tsv                      Saved words
/3ds/kotoba3ds/shots/                         Screenshots (failed reads saved as failed_*.qoi)
/3ds/kotoba3ds/known.txt                      Synced Anki vocabulary
/3ds/kotoba3ds/marked.txt                     Words marked known with Y
/3ds/kotoba3ds/areas.txt                      Per-game reading areas
/3ds/kotoba3ds/settings.txt                   Hotkeys and menu preferences
/3ds/kotoba3ds/ocr_log.txt                    Scan log (helpful for bug reports)
```

</details>

<details>
<summary>Troubleshooting</summary>

When reporting a bug, please attach `SD:/3ds/kotoba3ds/ocr_log.txt`—and for bad OCR reads, press **Start** on the lookup screen and include the screenshot from `SD:/3ds/kotoba3ds/shots/`.

**On the 3DS**
- **ZL + ZR does nothing on Old 3DS/2DS:** Those consoles lack ZL/ZR. Open **Select → Read the top screen** to set a hotkey.
- **Select menu won't open:** Verify Luma's plugin loader is enabled, the plugin is at `SD:/luma/plugins/default.3gx` (or the game's Title ID folder), and wait ~5 seconds after launching the game.
- **Game crashes on boot / "Not enough memory":** Update to the newest test build. If it persists, disable the plugin loader in Rosalina to play and open an issue with the game name and `ocr_log.txt`.
- **Error pressing HOME (Old 3DS/2DS):** Update to the newest test build. If swap setup failed, free up SD card space and relaunch the game.
- **Missing dictionary / OCR model / corrupt format:** Re-download and re-extract `Kotoba3DS-SD.zip` to the SD root (`jitendex.ktd` belongs in `SD:/3ds/kotoba3ds/dicts/`).
- **Japanese text renders as boxes:** Kotoba3DS uses the system font; please report this along with your console's region.

**Anki sync**
- **Can't connect to PC:** Make sure `ocr_server.py` is running, Python is allowed through Windows Firewall on private networks, and the 3DS is on 2.4 GHz Wi-Fi. Try entering the IP manually in **Select → PC**.
- **"Networking needs Luma3DS v13.2 or newer":** Update Luma3DS (version is shown at the top of the Rosalina menu).
- **"Network unavailable in this game" / extended memory:** Some titles block plugin networking. Your saved words are safe—export from another game, or use `mine.py` with ftpd or an SD card reader.

</details>

## Building from source

<details>
<summary>GitHub Actions, local devkitPro build, and codebase layout</summary>

### GitHub Actions (no local toolchain)
1. Fork this repository and enable workflows in the **Actions** tab.
2. Run the `build` workflow manually (it also triggers on every push).
3. Download the **Kotoba3DS-plugin**, **Kotoba3DS-dicts**, and **Kotoba3DS-ocr-model** artifacts.

### Local build
Install [devkitPro](https://devkitpro.org/wiki/Getting_Started) with 3DS tools, add the CTRPluginFramework repo for `3gxtool`, and build (keep the repo path free of spaces):

```sh
# Windows: run in C:/devkitPro/msys2/msys2_shell.bat using pacman
# Linux/macOS: use dkp-pacman (/opt/devkitpro/pacman/etc/pacman.conf)
cat >> /opt/devkitpro/pacman/etc/pacman.conf <<'EOF'

[thepixellizeross-lib]
Server = https://thepixellizeross.gitlab.io/packages/any
SigLevel = Optional

[thepixellizeross-linux]
Server = https://thepixellizeross.gitlab.io/packages/x86_64/linux
SigLevel = Optional
EOF
# On Windows, use [thepixellizeross-win] and .../packages/x86_64/win
dkp-pacman -Sy 3gxtool
```

Then build CTRPluginFramework itself from the version the releases use. The packaged `libctrpf` may be a different version, and the plugin may not work with it:

```sh
git clone https://gitlab.com/thepixellizeross/ctrpluginframework.git ../ctrpf
git -C ../ctrpf checkout 96fd3d940be85f014fad21dc16c4fd305fa798ce
git -C ../ctrpf submodule update --init --recursive
# Newer compilers warn about CTRPF's code: don't let that stop the build
find ../ctrpf/Library -name Makefile -exec sed -i.bak 's/-Werror[^ ]*//g' {} +
# Shrink its startup heap from 1 MB to 128 KB, which leaves the rest for OCR
sed -i.bak '/Mostly used for Search/s/0x100000/0x20000/' $(grep -rl "Mostly used for Search" ../ctrpf/Library/source)
make -C ../ctrpf/Library install
make -C plugin            # outputs plugin/Kotoba3DS.3gx
```

### Project layout
- `plugin/Sources/core/` — Platform-independent C++ (compiled for both 3DS and host tests).
- `plugin/Sources/main.cpp` — CTRPF menus, hotkeys, and lookup UI.
- `tests/` — Native core tests (`make -C tests run DICT=../dict.bin`) and Python tests (`python tests/test_builder.py <jamdict.db>`, `python tests/test_mine.py [jitendex-yomitan.zip]`; requires `pyftpdlib` and `pillow`).
- `tools/yomitan.py` & `tools/enrich.py` — Yomitan parser/renderer and card enrichment pipeline.

</details>

## AI use disclosure:

I have used AI extensively in creating this project. Most of the code has been written by Opus 5.5/5.6. With code review done by Gemini Neon. All main releases of the plugin have been extensively tested on my own devices before release, and should be free of issues, though I can make no guarantee that there are not bugs. If you find a bug let me know on discord @icebreaker420 and I will look into it.

## Credits & License

- **OCR:** VOCR runtime, VOCR6/VOCR5 models, and textspot8 line detector from [bee-san/vita-vn-ocr](https://github.com/bee-san/vita-vn-ocr) (GPL-3.0-or-later; model weights are **non-commercial use only**—see bundled attribution files). Lookup layout inspired by [Rubi](https://github.com/bee-san/Rubi_for_vita).
- **Dictionaries & Cards:** [JMdict](https://www.edrdg.org/jmdict/j_jmdict.html) (EDRDG, CC BY-SA 4.0), [Jitendex](https://jitendex.org) by Stephen Kraus (CC BY-SA 4.0, includes Tatoeba examples under CC BY 2.0 FR), and [Lapis](https://github.com/donkuri/lapis).
- **3DS & Parsing:** [CTRPluginFramework](https://gitlab.com/thepixellizeross/ctrpluginframework) (The Pixellizer Group license), [Luma3DS](https://github.com/LumaTeam/Luma3DS), and deinflection that follows the approach of [Yomitan](https://github.com/yomidevs/yomitan).

Kotoba3DS is licensed under the **GNU General Public License v3.0 or later** ([LICENSE](LICENSE)). Bundled dictionaries, OCR models, and third-party components retain their respective licenses.
