# Updating Kotoba3DS

This guide is for existing installs. If you're setting up Kotoba3DS for the first time, follow the [README](README.md) instead. See [CHANGELOG.md](CHANGELOG.md) for what changed.

## How to update

Download **Kotoba3DS-SD.zip** from the [test build](https://github.com/icebreaker2718/kotoba-3ds/releases/tag/test-build) and extract it to the **root** of your SD card, overwriting existing files.

You can do this either with an SD card reader on your PC, or directly on the 3DS with 3dsDL (see [Install over Wi-Fi](README.md#option-a-over-wi-fi-with-3dsdl-recommended) and choose **Overwrite** when prompted).

This works from any previous version. Your saved words, screenshots, known-word lists, and settings are untouched.

## Things to note

- **Upgrading from before 1.3.0 (`dict.bin`):** Dictionaries now live in `SD:/3ds/kotoba3ds/dicts/`. The old `SD:/3ds/kotoba3ds/dict.bin` is no longer used—delete it to free ~55 MB.
- **Custom dictionaries:**
  - If you previously built a custom `dict.bin`, reconvert it using the new tool (see [Adding custom dictionaries](README.md#adding-custom-dictionaries)).
  - If you customized `jitendex.ktd` or `jpdb.ktm`, back them up before extracting—the zip overwrites them with the default files.
- **Per-game installs:** If you installed the plugin for a single game at `SD:/luma/plugins/<TitleID>/Kotoba3DS.3gx`, delete that file. The zip installs to `SD:/luma/plugins/default.3gx`.
- **Extended-memory games (Old 3DS / 2DS):** Per-game swap copies update automatically the next time you launch the game; the updated plugin takes effect on the launch after that.
