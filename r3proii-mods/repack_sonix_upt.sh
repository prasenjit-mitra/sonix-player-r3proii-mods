#!/usr/bin/env bash
# Puts a newly built sonix_player into an existing, known-good Sonix r3proii.upt
# and changes nothing else: same kernel, same files, same permissions, same OTA
# layout. Then takes the result apart again and proves it.
#
#   repack_sonix_upt.sh BASE.upt NEW_sonix_player OUT.upt [/rootfs/path=LOCAL_FILE ...] [+/rootfs/path=LOCAL_FILE ...]
#
# Each extra argument replaces one file that already exists in the rootfs (for
# example the sealed streaming keys that go with this build of the player).
# With a leading +, it adds a file that is not there yet instead (folders made
# as needed, mode 0755 for an executable source, 0644 otherwise).
#
# A replacement can end in @MD5: the md5 the file in the base image must have.
# Anything else stops the build before a byte is written. For files edited
# from the base's own copy (the boot-logo script): a newer Sonix that changed
# its copy must not get ours over it unseen, since a broken init script can
# stop the player from starting.
#
# BASE.upt must be a Sonix Player image that already boots on the device (here:
# Tartarus6 v1.3.2, the release the source branch is based on).
#
# The OTA layout (worked out from the image and from sonix-packer's
# sonix_firmware_packer.sh, which writes it the same way):
#   ota_v0/ota_update.in                    kernel + rootfs entries: img_size, img_md5
#   ota_v0/NAME.NNNN.<md5>                  512 KiB chunks; chunk 0 is named after the
#                                           md5 of the whole image, chunk N after the
#                                           md5 of chunk N-1
#   ota_v0/ota_md5_NAME.<md5 of image>      the md5 of every chunk, in order
#   the .upt                                an ISO9660 image with Joliet + Rock Ridge
set -euo pipefail
# unsquashfs as a normal user applies the umask to every mode it restores; with
# the default 022 the image's group-writable files would silently lose that bit.
umask 000

die() { echo "ERROR: $*" >&2; exit 1; }
say() { echo "==> $*"; }

[ $# -ge 3 ] || die "usage: $0 BASE.upt NEW_sonix_player OUT.upt [/rootfs/path=LOCAL_FILE ...]"
BASE_UPT=$(readlink -f "$1")
NEW_BIN=$(readlink -f "$2")
OUT_UPT=$(readlink -m "$3")
shift 3
EXTRA_DST=()
EXTRA_SRC=()
EXTRA_WANT=()
ADD_DST=()
ADD_SRC=()
for pair in "$@"; do
	add=0
	case "$pair" in +*) add=1; pair="${pair#+}" ;; esac
	dst="${pair%%=*}"
	src="${pair#*=}"
	want=""
	case "$src" in *@[0-9a-f]*)
		if [[ "$src" =~ ^(.*)@([0-9a-f]{32})$ ]]; then src="${BASH_REMATCH[1]}"; want="${BASH_REMATCH[2]}"; fi ;;
	esac
	case "$dst" in /*) ;; *) die "rootfs path must be absolute: $dst" ;; esac
	case "$dst" in *..*) die "no .. in rootfs paths: $dst" ;; esac
	[ -f "$src" ] || die "no $src"
	if [ $add -eq 1 ]; then
		ADD_DST+=("$dst")
		ADD_SRC+=("$(readlink -f "$src")")
	else
		EXTRA_DST+=("$dst")
		EXTRA_SRC+=("$(readlink -f "$src")")
		EXTRA_WANT+=("$want")
	fi
done
[ -f "$BASE_UPT" ] || die "no $BASE_UPT"
[ -f "$NEW_BIN" ] || die "no $NEW_BIN"
[ "$OUT_UPT" != "$BASE_UPT" ] || die "refusing to overwrite the base image"

ROOTFS_MAX=$((0x2d00000)) # the rootfs partition, as sonix_firmware_packer.sh has it
CHUNK=524288

for t in 7z unsquashfs mksquashfs genisoimage md5sum split readelf file cmp; do
	command -v "$t" >/dev/null || die "missing tool: $t"
done

WORK=$(mktemp -d "${TMPDIR:-/tmp}/sonix-repack.XXXXXX")
trap 'rm -rf "$WORK"' EXIT

md5() { md5sum "$1" | cut -c1-32; }

# Checks one image's chunk chain in an extracted ota_v0 and reassembles it.
# $1 ota_v0 dir, $2 name (xImage / rootfs.squashfs), $3 output file
verify_chain() {
	local dir="$1" name="$2" out="$3"
	local want_size want_md5 list prev n=0 f sum
	want_size=$(awk -v n="$name" '$0=="img_name="n{f=1;next} f&&/^img_size=/{sub(/^img_size=/,"");print;exit}' "$dir/ota_update.in" | tr -d '\r ')
	want_md5=$(awk -v n="$name" '$0=="img_name="n{f=1;next} f&&/^img_md5=/{sub(/^img_md5=/,"");print;exit}' "$dir/ota_update.in" | tr -d '\r ')
	[ -n "$want_size" ] && [ -n "$want_md5" ] || die "$name: no entry in ota_update.in"
	list="$dir/ota_md5_$name.$want_md5"
	[ -f "$list" ] || die "$name: no md5 list $list"
	: >"$out"
	prev="$want_md5"
	while read -r sum; do
		f=$(printf "%s/%s.%04d.%s" "$dir" "$name" "$n" "$prev")
		[ -f "$f" ] || die "$name: chunk $n missing ($f)"
		[ "$(md5 "$f")" = "$sum" ] || die "$name: chunk $n md5 mismatch"
		cat "$f" >>"$out"
		prev="$sum"
		n=$((n + 1))
	done <"$list"
	[ "$(ls "$dir" | grep -c "^$name\.[0-9]\{4\}\.")" -eq "$n" ] || die "$name: stray chunks"
	[ "$(stat -c %s "$out")" -eq "$want_size" ] || die "$name: size $(stat -c %s "$out") != $want_size"
	[ "$(md5 "$out")" = "$want_md5" ] || die "$name: md5 of the whole image does not match"
	echo "    $name: $n chunks, $want_size bytes, md5 $want_md5 -- chain OK"
}

say "checking the new binary"
file -b "$NEW_BIN" | grep -q 'ELF 32-bit LSB executable, MIPS, MIPS32 rel2' ||
	die "$NEW_BIN is not a MIPS32r2 little-endian executable: $(file -b "$NEW_BIN")"
file -b "$NEW_BIN" | grep -q 'interpreter /lib/ld.so.1' || die "$NEW_BIN does not use /lib/ld.so.1"
# The device has glibc 2.22: a newer versioned symbol means the player never
# starts and the launcher reboots in a loop.
bad=$(readelf --dyn-syms -W "$NEW_BIN" | grep -o '@GLIBC_[0-9.]*' | sort -u |
	awk -F_ '{split($2,v,"."); if (v[1]>2 || (v[1]==2 && v[2]>22)) print}')
[ -z "$bad" ] || die "binary wants glibc symbols the device does not have: $bad"
echo "    glibc symbols: none newer than 2.22"

say "taking the base image apart"
mkdir -p "$WORK/base"
7z x "$BASE_UPT" -o"$WORK/base" -y >/dev/null
OTA="$WORK/base/ota_v0"
[ -f "$OTA/ota_update.in" ] || die "base image has no ota_v0/ota_update.in"
verify_chain "$OTA" xImage "$WORK/xImage.base"
verify_chain "$OTA" rootfs.squashfs "$WORK/rootfs.base"

say "unpacking the rootfs"
unsquashfs -no-xattrs -d "$WORK/root" "$WORK/rootfs.base" >/dev/null
OLD_BIN="$WORK/root/usr/bin/sonix_player"
[ -f "$OLD_BIN" ] || die "base rootfs has no /usr/bin/sonix_player"

# Every library the new binary asks for must be in the image already.
needed() { readelf -d "$1" | sed -n 's/.*Shared library: \[\(.*\)\]/\1/p' | sort -u; }
for lib in $(needed "$NEW_BIN"); do
	found=$(find "$WORK/root/lib" "$WORK/root/usr/lib" -name "$lib" 2>/dev/null | head -1)
	[ -n "$found" ] || die "the new binary needs $lib, which the image does not have"
done
echo "    shared libraries: all present ($(needed "$NEW_BIN" | tr '\n' ' '))"
echo "    old: $(stat -c %s "$OLD_BIN") bytes, mode $(stat -c %a "$OLD_BIN")"

# The new player keeps the old one's mode (0777 in the Sonix image).
OLD_MODE=$(stat -c %a "$OLD_BIN")
cp "$NEW_BIN" "$OLD_BIN"
chmod "$OLD_MODE" "$OLD_BIN"
echo "    new: $(stat -c %s "$OLD_BIN") bytes, mode $(stat -c %a "$OLD_BIN")"

for i in "${!EXTRA_DST[@]}"; do
	t="$WORK/root${EXTRA_DST[$i]}"
	[ -f "$t" ] && [ ! -L "$t" ] || die "${EXTRA_DST[$i]} is not an existing regular file in the rootfs"
	if [ -n "${EXTRA_WANT[$i]}" ]; then
		have=$(md5sum "$t" | cut -d' ' -f1)
		[ "$have" = "${EXTRA_WANT[$i]}" ] || die "${EXTRA_DST[$i]} in the base is not the copy ours was made from (md5 $have, expected ${EXTRA_WANT[$i]}): redo the change on this base's copy"
		echo "    ${EXTRA_DST[$i]}: the base's copy is the expected one"
	fi
	mode=$(stat -c %a "$t")
	cp "${EXTRA_SRC[$i]}" "$t"
	chmod "$mode" "$t"
	echo "    replaced ${EXTRA_DST[$i]} ($(stat -c %s "$t") bytes, mode $mode)"
done

# Added files, and the folders made for them (the topmost new one of each).
NEW_DIRS=()
for i in "${!ADD_DST[@]}"; do
	t="$WORK/root${ADD_DST[$i]}"
	[ ! -e "$t" ] && [ ! -L "$t" ] || die "${ADD_DST[$i]} already exists in the rootfs: replace it instead"
	d=$(dirname "${ADD_DST[$i]}")
	top=""
	while [ ! -d "$WORK/root$d" ]; do top="$d"; d=$(dirname "$d"); done
	if [ -n "$top" ]; then
		NEW_DIRS+=("$top")
		mkdir -p "$WORK/root$(dirname "${ADD_DST[$i]}")"
		chmod -R 755 "$WORK/root$top"
	fi
	cp "${ADD_SRC[$i]}" "$t"
	if [ -x "${ADD_SRC[$i]}" ]; then chmod 755 "$t"; else chmod 644 "$t"; fi
	echo "    added ${ADD_DST[$i]} ($(stat -c %s "$t") bytes, mode $(stat -c %a "$t"))"
done

say "building the rootfs (lzo, all-root, as sonix-packer does)"
mksquashfs "$WORK/root" "$WORK/rootfs.squashfs" -comp lzo -all-root -no-xattrs -noappend >/dev/null
SIZE=$(stat -c %s "$WORK/rootfs.squashfs")
SUM=$(md5 "$WORK/rootfs.squashfs")
[ "$SIZE" -le "$ROOTFS_MAX" ] || die "rootfs is $SIZE bytes, over the $ROOTFS_MAX-byte partition"
echo "    rootfs.squashfs: $SIZE bytes (max $ROOTFS_MAX), md5 $SUM"

say "writing the OTA folder"
rm -f "$OTA"/rootfs.squashfs.* "$OTA"/ota_md5_rootfs.squashfs.*
split -b $CHUNK -a 4 -d "$WORK/rootfs.squashfs" "$WORK/chunk_"
: >"$OTA/ota_md5_rootfs.squashfs.$SUM"
prev="$SUM"
n=0
for f in "$WORK"/chunk_*; do
	c=$(md5 "$f")
	mv "$f" "$(printf "%s/rootfs.squashfs.%04d.%s" "$OTA" "$n" "$prev")"
	echo "$c" >>"$OTA/ota_md5_rootfs.squashfs.$SUM"
	prev="$c"
	n=$((n + 1))
done
# Only the rootfs entry's two numbers change; the kernel's lines stay verbatim.
awk -v s="$SIZE" -v m="$SUM" '
	$0=="img_name=rootfs.squashfs"{f=1}
	f&&/^img_size=/{print "img_size=" s; next}
	f&&/^img_md5=/{print "img_md5=" m; f=0; next}
	{print}' "$OTA/ota_update.in" >"$OTA/ota_update.in.new"
mv "$OTA/ota_update.in.new" "$OTA/ota_update.in"
echo "    rootfs.squashfs: $n chunks"

say "writing $OUT_UPT"
# The output itself is made with an ordinary umask, not the 000 the unpacking needs.
(umask 022 && mkdir -p "$(dirname "$OUT_UPT")" && rm -f "$OUT_UPT" && genisoimage -quiet -o "$OUT_UPT" -J -r "$WORK/base")

say "verifying the result from scratch"
mkdir -p "$WORK/out"
7z x "$OUT_UPT" -o"$WORK/out" -y >/dev/null
verify_chain "$WORK/out/ota_v0" xImage "$WORK/xImage.out"
verify_chain "$WORK/out/ota_v0" rootfs.squashfs "$WORK/rootfs.out"
cmp -s "$WORK/xImage.base" "$WORK/xImage.out" || die "kernel changed"
echo "    kernel: byte-identical to the base image"
diff <(cd "$WORK/base" && find . -maxdepth 1 -type f | sort) <(cd "$WORK/out" && find . -maxdepth 1 -type f | sort) ||
	die "top-level files differ"
cmp -s "$WORK/base/ota_config.in" "$WORK/out/ota_config.in" || die "ota_config.in changed"
unsquashfs -no-xattrs -d "$WORK/check" "$WORK/rootfs.out" >/dev/null
# The replaced files keep their mode and owner; only their size may differ.
replaced_re=' squashfs-root(/usr/bin/sonix_player'
for d in "${EXTRA_DST[@]}" "${ADD_DST[@]}"; do replaced_re="$replaced_re|$(printf '%s' "$d" | sed 's/[.[\*^$+?(){}|]/\\&/g')"; done
# a folder made for an added file, and everything under it
for d in "${NEW_DIRS[@]}"; do replaced_re="$replaced_re|$(printf '%s' "$d" | sed 's/[.[\*^$+?(){}|]/\\&/g')(/.*)?"; done
replaced_re="$replaced_re)\$"
# A folder's size in the listing is the size of its directory table, which
# depends on where its entries' inodes fall in the image: a replaced file of
# another size can move them across a metadata block and add a header (12
# bytes) to a folder nobody touched. So for folders the size is left out; every
# file's bytes are still compared below.
dirsize=1
unsquashfs -lls "$WORK/rootfs.base" | awk -v d=$dirsize 'NR>3{$4="";$5="";if(d&&$1~/^d/)$3="";print}' | grep -Ev "$replaced_re" >"$WORK/ls.base"
unsquashfs -lls "$WORK/rootfs.out" | awk -v d=$dirsize 'NR>3{$4="";$5="";if(d&&$1~/^d/)$3="";print}' | grep -Ev "$replaced_re" >"$WORK/ls.out"
# Modes, owners, sizes, link targets of every other entry (timestamps aside).
diff "$WORK/ls.base" "$WORK/ls.out" >/dev/null || { diff "$WORK/ls.base" "$WORK/ls.out" | head -20 || true; die "rootfs listing differs"; }
# And every byte of every other file.
unsquashfs -no-xattrs -d "$WORK/base_root" "$WORK/rootfs.base" >/dev/null
changed=$(diff -rq --no-dereference "$WORK/base_root" "$WORK/check" || true)
# An array, not a string: a replaced file's name can have a space in it
# ("Português BR.ini").
expected=("/usr/bin/sonix_player" "${EXTRA_DST[@]}")
unexpected=""
while IFS= read -r line; do
	[ -n "$line" ] || continue
	ok=0
	for d in "${expected[@]}"; do
		[ "$line" = "Files $WORK/base_root$d and $WORK/check$d differ" ] && ok=1
		# diff quotes a name with a space in it
		[ "$line" = "Files '$WORK/base_root$d' and '$WORK/check$d' differ" ] && ok=1
	done
	# an added file, or a folder made for one
	for d in "${ADD_DST[@]}" "${NEW_DIRS[@]}"; do
		[ "$line" = "Only in $WORK/check$(dirname "$d"): $(basename "$d")" ] && ok=1
	done
	[ $ok -eq 1 ] || unexpected="$unexpected$line"$'\n'
done <<<"$changed"
[ -z "$unexpected" ] || { printf '%s' "$unexpected" | head || true; die "files other than the replaced ones changed"; }
cmp -s "$NEW_BIN" "$WORK/check/usr/bin/sonix_player" || die "the player in the image is not the new binary"
for i in "${!EXTRA_DST[@]}"; do
	cmp -s "${EXTRA_SRC[$i]}" "$WORK/check${EXTRA_DST[$i]}" || die "${EXTRA_DST[$i]} in the image is not the new file"
done
for i in "${!ADD_DST[@]}"; do
	cmp -s "${ADD_SRC[$i]}" "$WORK/check${ADD_DST[$i]}" || die "${ADD_DST[$i]} in the image is not the added file"
	echo "    added: ${ADD_DST[$i]} (mode $(stat -c %a "$WORK/check${ADD_DST[$i]}"))"
done
echo "    rootfs: identical to the base apart from: /usr/bin/sonix_player and ${#EXTRA_DST[@]} replaced file(s), each checked byte for byte"
echo "    image: $(stat -c %s "$OUT_UPT") bytes, md5 $(md5 "$OUT_UPT")"
say "done"
