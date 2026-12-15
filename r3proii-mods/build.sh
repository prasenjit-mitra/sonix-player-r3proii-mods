#!/usr/bin/env bash
# Builds sonix_player for the R3 Pro II and packs it, with this branch's extra
# files, into Sonix's own release image. Only the player, the language files,
# the red boot logos, the boot-logo script and the Devanagari fonts change
# (and Roboto is added, when the HiBy asset pack is present);
# the kernel and every other file stay exactly as in the release.
#
#   r3proii-mods/build.sh <r3proii-1.3.4.upt> [out.upt]
#
# <r3proii-1.3.4.upt> is the R3 Pro II image from Sonix's v1.3.4 release:
# https://github.com/Tartarus6/sonix-player/releases/tag/v1.3.4
#
# Streaming keys (Qobuz, Tidal, Podcast Index, Last.fm) are not in git. To build
# with your own, fill in sonix-player/streaming-keys.ini from the .example and
# run `python3 sonix-player/tools/seal_streamkeys.py seal` before this script.
# Without them the player builds and runs; those services are just off.
#
# The first `make target` builds the MIPS cross toolchain (about an hour). The
# checkout path must have no spaces or brackets: Sonix's Makefile breaks on them.
set -euo pipefail

BASE_MD5=7f39ee474c049b4d89a77d7cb7fb9414        # r3proii-1.3.4.upt
S11_BASE_MD5=fd8e5af960c7cf89b3db1505f6deb1da    # its own S11jpeg_display_shell

[ $# -ge 1 ] || { sed -n '2,20p' "$0" | sed 's/^# \{0,1\}//'; exit 1; }
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(dirname "$HERE")
SRC=$ROOT/sonix-player
A=$ROOT/sonix-packer/assets/R3PII
BASE=$1
OUT=${2:-$ROOT/out/r3proii.upt}

case "$ROOT" in *[\ \(\)]*) echo "checkout path has spaces or brackets: $ROOT" >&2; exit 1 ;; esac
[ -f "$BASE" ] || { echo "no such file: $BASE" >&2; exit 1; }
if [ "$(md5sum < "$BASE" | cut -d' ' -f1)" != "$BASE_MD5" ]; then
	echo "$BASE is not Sonix's r3proii-1.3.4.upt (md5 $BASE_MD5)" >&2
	exit 1
fi

(cd "$SRC" && make target -j"$(nproc)")

args=()
for f in "$A"/usr/resource/sonix/language/*.ini; do
	args+=("/usr/resource/sonix/language/$(basename "$f")=$f")
done
args+=(
	"/etc/init.d/S11jpeg_display_shell=$A/etc/init.d/S11jpeg_display_shell@$S11_BASE_MD5"
	"+/etc/boot-logo/dark-theme-red.jpeg=$A/etc/boot-logo/dark-theme-red.jpeg"
	"+/etc/boot-logo/light-theme-red.jpeg=$A/etc/boot-logo/light-theme-red.jpeg"
	"+/usr/resource/sonix/fonts/devanagari.ttf=$A/usr/resource/sonix/fonts/devanagari.ttf"
	"+/usr/resource/sonix/fonts/devanagari-bold.ttf=$A/usr/resource/sonix/fonts/devanagari-bold.ttf"
)
# The player's HiBy layout is set in Roboto when the owner has HiBy's asset pack
# (sonix-player/assets/hiby-r6proii, not part of this repository); without it
# the layout uses the main face and nothing is added here.
for weight in regular medium semibold statusbar bold; do
	case $weight in semibold) file=SemiBold ;; statusbar) file=StatusBar ;; *) file=${weight^} ;; esac
	ROBOTO=$SRC/assets/hiby-r6proii/fonts/Roboto-$file.ttf
	if [ -f "$ROBOTO" ]; then
		args+=("+/usr/resource/sonix/fonts/roboto-$weight.ttf=$ROBOTO")
	fi
done
KEYS=$A/usr/resource/sonix/components/streaming-keys.bin
if [ -f "$KEYS" ]; then
	args+=("/usr/resource/sonix/components/streaming-keys.bin=$KEYS")
else
	echo "no sealed streaming keys: streaming services will be off in this build" >&2
fi

mkdir -p "$(dirname "$OUT")"
"$HERE/repack_sonix_upt.sh" "$BASE" "$SRC/sonix_player" "$OUT" "${args[@]}"
echo
echo "Firmware: $OUT"
