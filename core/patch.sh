#!/bin/sh
# Adds the read-only view for the 3D mod to a Snes9x checkout: core/patch.sh <snes9x folder>
set -e
here=$(cd "$(dirname "$0")" && pwd)
cp "$here/view.h" "$1/view.h"
cat "$here/view.inc" >> "$1/gfx.cpp"
sed -i 's|^void S9xUpdateScreen (void)$|static void WaymarkLines (void);\n&|; s|^		GFX.EndY = PPU.ScreenHeight - 1;$|&\n	WaymarkLines();|' "$1/gfx.cpp"
[ "$(grep -c 'WaymarkLines();' "$1/gfx.cpp")" = 1 ] || { echo "The Snes9x source has changed; core/patch.sh needs an update."; exit 1; }
