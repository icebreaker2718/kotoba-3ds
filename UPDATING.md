# Updating Kotoba3DS

This page is for people who already have Kotoba3DS on their SD card. If you're installing it for
the first time, follow the [README](README.md) instead. To see what's new, read the
[changelog](CHANGELOG.md).

## How to update

Download **Kotoba3DS-SD.zip** from the
[test build](https://github.com/icebreaker2718/kotoba-3ds/releases/tag/test-build) and extract it to
the **root** of your SD card, replacing the files that are already there. You can do this with a
card reader on your computer, or on the 3DS itself with 3dsDL (see
[Install over Wi-Fi](README.md#install-over-wi-fi-with-3dsdl); choose **Overwrite** when it asks
about existing files).

This works from any earlier version. Your saved words, screenshots, known words and settings are
kept.

- **You can delete the old dictionary.** From 1.3.0 the dictionary is a new file, in
  `SD:/3ds/kotoba3ds/dicts/`. The old one, `SD:/3ds/kotoba3ds/dict.bin`, isn't used any more, and
  deleting it frees about 55 MB.
- **If you built your own `dict.bin`,** make it again as a new file: see
  [Add more dictionaries](README.md#add-more-dictionaries).
- **If you made your own `jitendex.ktd` or `jpdb.ktm`,** copy them somewhere safe first: the zip
  replaces them with the standard ones.
- **If you installed the plugin for one game only** (`SD:/luma/plugins/<TitleID>/Kotoba3DS.3gx`),
  delete that copy: the zip puts the new plugin at `SD:/luma/plugins/default.3gx`.
- **On an original 3DS, 3DS XL or 2DS,** games that use extra memory have their own copy of the
  plugin. It updates itself the next time you start the game, and the new version is used from the
  start after that.
