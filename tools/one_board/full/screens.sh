#!/bin/sh
# Presses through the panel's screens on this computer and draws them: tools/out/screens/*.pbm (and .png with
# Python's Pillow). Needs g++, and the libraries Adafruit GFX and ArduinoJson (LIBS, or where arduino-cli puts them).
set -e
cd "$(dirname "$0")/../../.."
SPEAKER=1 PATCH_ONLY=1 sh tools/one_board/full/build.sh
S=tools/out/one_board_full O=tools/out/screens SIM=tools/one_board/full/sim L=${LIBS:-$HOME/Arduino/libraries}
GFX=$(dirname "$(ls "$L"/Adafruit[_-]GFX*/Adafruit_GFX.cpp "$L"/Adafruit[_-]GFX*/src/Adafruit_GFX.cpp 2>/dev/null | head -1)")
rm -rf $O && mkdir -p $O/beach
gcc -c -w -I$S $S/engine.c -o $O/engine_c.o
CXX="g++ -std=c++17 -g -O2 -w -fsanitize=address,undefined -fno-sanitize=alignment -DARDUINO=200 -I$SIM -I$S -Ieink/src -I$GFX -I$L/ArduinoJson/src
  -DARDUINOJSON_ENABLE_ARDUINO_STRING=1 -DARDUINOJSON_ENABLE_ARDUINO_STREAM=0 -DARDUINOJSON_ENABLE_ARDUINO_PRINT=0 -DARDUINOJSON_ENABLE_PROGMEM=0"
ls $SIM/screens.cpp $S/terminal.cpp $S/playlists.cpp $S/k0.cpp $S/fxpad.cpp $S/extras.cpp $S/padplay.cpp $S/spectro.cpp $S/wallpaper.cpp $S/songview.cpp $S/slices.cpp $S/hits.cpp $S/midimap.cpp $S/src/display/viz.cpp $S/src/engine/*.cpp eink/src/ui/*.cpp eink/src/board/keys.cpp \
  eink/src/link/link.cpp "$GFX/Adafruit_GFX.cpp" | CXX="$CXX" O=$O xargs -P "$(nproc)" -I{} sh -c '$CXX -c "{}" -o "$O/$(basename "{}").o"'
g++ -fsanitize=address,undefined $O/*.o -lz -o $O/screens
FAILED=0
(cd $O && ./screens) || FAILED=$?
python3 -c "
import glob
from PIL import Image
for f in glob.glob('$O/*.pbm'): Image.open(f).save(f[:-3] + 'png')" 2>/dev/null || true
exit $FAILED
