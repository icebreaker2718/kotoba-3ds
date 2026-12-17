#!/bin/sh
# Builds Kotoba3DS-SD.zip: the plugin, the dictionaries and the OCR models laid out as on the SD card,
#   luma/plugins/default.3gx
#   3ds/kotoba3ds/dicts/jitendex.ktd (Jitendex, full entries)
#   3ds/kotoba3ds/dicts/jpdb.ktm     (JPDB's frequency list)
#   3ds/kotoba3ds/ocr/...            (everything in Kotoba3DS-ocr-model.zip)
# so one download, extracted at the card's root (3dsDL: Files -> the zip -> Extract -> Here), puts
# every file in place with no SD card reader.
# No pitch accent file (the owner's choice, 2026-12-16): users add their own.
# Usage: sd-zip.sh Kotoba3DS.3gx jitendex.ktd jpdb.ktm Kotoba3DS-ocr-model.zip Kotoba3DS-SD.zip
set -eu
[ $# -eq 5 ] || { echo "usage: $0 plugin.3gx jitendex.ktd jpdb.ktm ocr-model.zip out.zip" >&2; exit 2; }
out=$(realpath -m "$5")
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT

mkdir -p "$d/luma/plugins" "$d/3ds/kotoba3ds/dicts"
cp "$1" "$d/luma/plugins/default.3gx"
cp "$2" "$d/3ds/kotoba3ds/dicts/jitendex.ktd"
cp "$3" "$d/3ds/kotoba3ds/dicts/jpdb.ktm"
unzip -q "$4" -d "$d"
# the model zip must hold 3ds/kotoba3ds/ocr/ and nothing outside it, or the layout is wrong
test -f "$d/3ds/kotoba3ds/ocr/VOCR6.2_N_w8g2.vocr"
test -f "$d/3ds/kotoba3ds/ocr/textspot8_t64n8c16_w8.vtsp"
[ "$(ls -A "$d" | sort | tr '\n' ' ')" = "3ds luma " ]

rm -f "$out"
mkdir -p "$(dirname "$out")"
(cd "$d" && zip -qr -X "$out" luma 3ds)
unzip -l "$out"
