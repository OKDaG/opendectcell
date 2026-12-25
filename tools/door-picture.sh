#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
#
# door-picture.sh OUT: the door station's picture for a FRITZ!Fon, a JPEG of 240 x 253 pixels and less than
# 15360 octets, written to OUT in one step. dect-stubd runs it for a door call (-a doorget=, -a doorpic=OUT).
#
# The address comes from uci: opendectcell.door.url, or from the environment (DOOR_URL). Needs djpeg, cjpeg
# and rdjpgcom (OpenWrt: libjpeg-turbo-utils), and uclient-fetch.
W=240 H=253 MAX=15359

out=$1
url=${DOOR_URL:-$(uci -q get opendectcell.door.url)}
[ -n "$out" ] && [ -n "$url" ] || { echo "door-picture: no file or no address" >&2; exit 2; }

umask 077
t=$(mktemp -d /tmp/door-picture.XXXXXX) || exit 1
trap 'rm -rf "$t"' EXIT
trap 'exit 1' HUP INT TERM

uclient-fetch -q -T 4 -O "$t/in" "$url" || { echo "door-picture: no picture from the door" >&2; exit 1; }

# "JPEG image is 704w * 576h, 3 color components, 8 bits per sample"
set -- $(rdjpgcom -verbose "$t/in" 2>/dev/null | sed -n 's/^JPEG image is \([0-9]*\)w \* \([0-9]*\)h.*/\1 \2/p')
[ $# = 2 ] || { echo "door-picture: not a JPEG" >&2; exit 1; }
w=$1 h=$2

# the smallest eighth that covers the display, then its middle; djpeg cuts at whole blocks only
n=1
while [ $n -le 8 ] && { [ $((w * n / 8)) -lt $W ] || [ $((h * n / 8)) -lt $H ]; }; do n=$((n + 1)); done
[ $n -le 8 ] || { echo "door-picture: ${w}x$h is too small" >&2; exit 1; }
x=$(((w * n / 8 - W) / 2 / 16 * 16)) y=$(((h * n / 8 - H) / 2))
djpeg -scale $n/8 -crop ${W}x$H+$x+$y "$t/in" > "$t/ppm" || exit 1
[ "$(sed -n 2p "$t/ppm" | head -c 7)" = "$W $H" ] || { echo "door-picture: the cut failed" >&2; exit 1; }

for q in 75 50 25; do
	cjpeg -quality $q "$t/ppm" > "$t/out" || exit 1
	[ "$(wc -c < "$t/out")" -le $MAX ] && { cp "$t/out" "$out.new" && mv "$out.new" "$out"; exit; }
done
echo "door-picture: too large" >&2
exit 1
