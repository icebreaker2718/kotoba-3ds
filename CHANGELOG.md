# Changelog

## 1.3.0

Kotoba3DS now works on the original 3DS, shows full dictionary entries, and lets you add your
own dictionaries. To update, extract Kotoba3DS-SD.zip onto your SD card: see
[UPDATING.md](UPDATING.md).

### Works on the original 3DS

The plugin now also runs on the original 3DS, 3DS XL and 2DS. The download is the same for every
model. Two things are different on these consoles:

- **Reading takes longer,** because the console is slower: about 2 seconds for one screen and 3
  for both, or more when there's a lot of text. A New 3DS still takes about a quarter of a second.
- **You need to pick a hotkey first.** These consoles don't have the ZL and ZR buttons. Press
  **Select** in a game, choose *Read the top screen*, and hold the buttons you want to use.

This is new, and I've only tried it on a 3DS XL so far. If a game doesn't start or something
looks wrong, please let me know which game it was.

### Full dictionary entries

Lookups now show the whole Jitendex entry: every meaning, the notes, and example sentences with
furigana. Scroll with D-Pad up and down.

### Add your own dictionaries

You can now use other Yomitan dictionaries on the 3DS, such as a dictionary of names or grammar.
Press **Select** during a lookup to switch to the next one. Your next lookup starts with your
main dictionary again.

To add one, put its `.zip` file in a folder on your PC and double-click **Make 3DS
dictionaries.bat**, then copy the new file to your SD card. The steps are in the
[README](README.md#add-more-dictionaries).

### Pitch accent and word frequency

Lookups can now show a word's pitch accent and how common it is, right under the word. The JPDB
frequency list is included. For pitch accent, add a pitch accent dictionary the same way as any
other dictionary.

### Numbers

Words that start with a number are now found even when the game writes the number in digits:
2人 is looked up as 二人, and 20歳 as 二十歳.

### Smaller changes

- **Known words in green** can now be turned off in the Select menu.
- **Text boxes only** is gone. Normal reading is now about as fast and finds more text. If other
  text on the screen gets in the way, set a *Reading area*.
- The help in the Select menu is shorter.

### Fixes

- The screenshot for a word you saved could be lost if you closed the game right away. The
  plugin now finishes saving it first.
- If a saved word's screenshot is missing, *Make Anki cards* now makes the card without a
  picture.
- Your saved words and settings are better protected if the console turns off while they're being
  saved.

## 1.2.0

This release makes reading faster and fixes running out of memory in long sessions. You can
download it from the [Releases page](https://github.com/icebreaker2718/kotoba-3ds/releases/latest);
the version shows in Luma's plugin loader. To update, extract Kotoba3DS-SD.zip onto your SD card:
see [UPDATING.md](UPDATING.md).

### Install over Wi-Fi

Each release now has **Kotoba3DS-SD.zip**: the plugin, the dictionary and the OCR models,
already in their SD card folders. With [3dsDL](https://ankush.one/3dsDL/), scan its QR code,
then extract the zip at the root of the card, and everything is in place. No SD card reader
needed. The steps are in the [README](README.md#install-over-wi-fi-with-3dsdl).

### Faster reading

Reading the screen is faster, with the same text as before. On a New 3DS, a normal read
(no reading area) went from about 425 ms to about 245 ms. Finding the lines of text now takes
about 100 ms instead of 250 ms (in my testing, exact values may vary). Up to three of the console's cores now share the work: when a screen
has only one or two lines, each line is split between them, and when it has several text
boxes, they're read together instead of one after another.

### "Fast mode" is now "Text boxes only"

Normal reading is now nearly as fast as fast mode was, so the setting has a new name that says
what it does: it reads only flat-colour text boxes (most dialogue boxes), so nothing else on the
screen gets in. Your setting is kept. For the quickest reads, set a *Reading area*.

### Fixes

- **Running out of memory in a long session.** After many reads, especially *Read both screens*
  over and over, reading could start failing with "not enough memory to look for text" or "not
  enough memory for the picture", or show only one of the two screens. The plugin now sets aside
  the memory it reads with once, at the first read, and reuses it for the rest of the session, so
  the free memory no longer shrinks as you play.
- **"Not enough memory for networking", or a crash, in *Make Anki cards* after a long
  session.** *Make Anki cards* and *Get them from my PC* now use memory the plugin has already
  set aside, so they work however long you've been playing.
- **Long known-word lists.** A big `known.txt` used to take memory away from reading (a list of
  about 40,000 words left none). The list is now looked up on the SD card instead of being
  loaded, so it can be as long as you like. *Get them from my PC* writes the list straight to
  the card as it arrives, and if the download is cut short, your old list is kept.
- **A speech bubble's first line read as separate text.** A bubble's first row was sometimes
  treated as its own piece of text, so a sentence came out split in two. Lines right under each other, lined up on the
  left and about the same size, are now kept together.

## 1.1.0

Released October 29, 2026. This version has been replaced by 1.2.0 (above), which is the one on
the [Releases page](https://github.com/icebreaker2718/kotoba-3ds/releases/latest) now. To update
from 1.1.0 or 1.0.0, see [UPDATING.md](UPDATING.md).

This release makes use of the new OCR models from bee-san's vita-ocr project. Many thanks!! Check out the [Rubi for Vita](https://github.com/bee-san/Rubi_for_vita) project if you haven't already!

### A newer, faster OCR model (VOCR6)

The text is now read by VOCR6, the newest model from bee-san's
[vita-vn-ocr](https://github.com/bee-san/vita-vn-ocr). It reads about as accurately as VOCR5,
a little better on hard text (small print, text with furigana), and recognizes each line about
20% faster.

### Text is found anywhere on the screen

Earlier versions only found text inside solid-coloured text boxes. Subtitles over the game
scene and text without a box could be missed or cut off. The plugin 
now uses **textspot8**, the line spotter from bee-san's
[vita-vn-ocr](https://github.com/bee-san/vita-vn-ocr) (the same project as the OCR model). It
looks at the whole screen and finds every line of text: dialogue boxes, speech bubbles, menus,
names and subtitles.

Because it finds *all* the text, a lookup may also show menu labels or other words around the
dialogue. If that gets in the way, use a *Reading area* (below).

### Fast mode

(Renamed *Text boxes only* in 1.2.0.) **Select → Fast mode** switches between two ways of
finding text:

- **Off (default):** vita-vn-ocr's line spotter finds every line on the screen.
- **On:** only solid-coloured text boxes are read, as in earlier versions. This is quicker in
  games with plain dialogue boxes. Text over the game scene,
  menus, and shaded speech bubbles may be missed or only partly read.

### Reading area

For games where the text always appears in the same place (a fixed dialogue box, subtitles),
you can tell the plugin to read only that part of the screen. This is the quickest and
cleanest way to read: nothing else on the screen gets in, and it's about 70 ms faster per read
than reading with the line spotter.

To set one, pause a game with the text showing, open **Select → Reading area**, and press A.

| Button | Does |
|---|---|
| D-Pad | move the area |
| L + D-Pad | resize it |
| Hold R | bigger steps |
| Stylus | draw the area (touchscreen) |
| X | switch to the other screen |
| A | save |
| Y | clear it (read the whole screen again) |
| B | back without saving |

The area is saved **for this game only** and **for each screen** separately, in
`/3ds/kotoba3ds/areas.txt`. Leave a little room around the text, because longer lines in
later scenes may be wider than the one you set it on. Anything outside the area is ignored, so
if a lookup comes up empty or cut off, the text was probably outside it.

### Games that crashed at start now work

Some games crashed when they started with the plugin installed (逆転裁判123 /
Ace Attorney Trilogy, for example), because the plugin's memory left them short. The plugin
now makes room for both. 大逆転裁判2, Corpse Party BR, Mario & Luigi: Dream Team and
逆転裁判123 have all been tested and start normally.

### Keep a screenshot without saving a word

On the lookup screen, **Start** keeps the screenshot of what was read, without saving a word.
Press Start again to take it back. This is useful for reporting screens that were read wrong.

### Faster overall

- **Reading the text:** VOCR6 recognizes each line about 20% faster than VOCR5, saving about
  45 ms per read.
- **Redrawing:** the lookup screens redraw about 15% faster.
- **Reading area:** about 30% faster per read than finding the text with the line spotter.

The line spotter (fast mode off) costs a fixed amount of time per screen, so on a plain dialogue
box it can be a little slower than fast mode. (1.2.0 made the line spotter much faster, so the
difference is now very small.)

### Fixes

- After a long play session, the game could disappear from behind the lookup, X (Hide) stopped
  working, and saved words got no screenshot, until the game was restarted. Fixed.
- A line of katakana above a line with kanji (a subtitle starting with names, for example) was
  sometimes dropped as if it were furigana. It's read now.
- The `Kotoba3DS-2MiB-test.3gx` test copy is no longer included in releases: the games it was
  for now start with the normal plugin.

## 1.0.0

The first release: on-device OCR of the top screen, the touchscreen or both; tap-to-look-up
with the full Jitendex entry; saving words with the sentence and a screenshot; known words in
green; and Anki (Lapis) cards made on the PC by `tools/ocr_server.py` or `tools/mine.py`. See
the [README](README.md) for the full feature list.
