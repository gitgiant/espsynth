#!/bin/sh
# The e-ink synth as a web page: its own sources, compiled to WebAssembly, with its numpad and knob on the page.
#   sh tools/simulator/build.sh        tools/out/simulator/simulator.html: one file, opens anywhere, no board needed
#   sh tools/simulator/build.sh web    and web/simulator.html.gz, which the firmware serves: after the screens or the sound have changed
#   node tools/simulator/check.js      presses through it without a browser, faster than time and silent
# Needs emcc (EMSDK, its folder, or on the path) and the libraries Adafruit GFX and ArduinoJson (LIBS, or where arduino-cli puts them).
set -e
cd "$(dirname "$0")/../.."
[ -z "$EMSDK" ] || export PATH="$EMSDK/upstream/emscripten:$PATH"
SPEAKER=1 PATCH_ONLY=1 sh tools/one_board/full/build.sh >/dev/null
[ -f eink/src/eink.h ] || git submodule update --init eink
H=tools/simulator O=tools/out/simulator S=tools/out/simulator/src L=${LIBS:-$HOME/Arduino/libraries}
GFX=$(dirname "$(ls "$L"/Adafruit[_-]GFX*/Adafruit_GFX.cpp "$L"/Adafruit[_-]GFX*/src/Adafruit_GFX.cpp 2>/dev/null | head -1)")
mkdir -p $O/o
rm -rf $S && cp -r tools/out/one_board_full $S
for p in PAGE SIMULATOR; do printf '#pragma once\nconst size_t %s_GZ_LEN = 0;\nconst uint8_t %s_GZ[1] = {};\n' $p $p > $S/$(echo $p | tr A-Z a-z)_gz.h; done   # nor the synth's own pages
printf '#pragma once\n#define WIFI_SSID ""\n#define WIFI_PASSWORD ""\n' > $S/secrets.h   # nobody's Wi-Fi goes into a page
FLAGS="-w -DARDUINO=200 -I$H/arduino -Itools/one_board/full/sim -I$S -Ieink/src -I$GFX -I$L/ArduinoJson/src
  -DARDUINOJSON_ENABLE_ARDUINO_STRING=1 -DARDUINOJSON_ENABLE_ARDUINO_STREAM=0 -DARDUINOJSON_ENABLE_ARDUINO_PRINT=0 -DARDUINOJSON_ENABLE_PROGMEM=0"
rm -f $O/o/*.o
emcc -c -Os $FLAGS $S/engine.c -o $O/o/chords_c.o
ls $S/src/espeak/*.c | S=$S O=$O xargs -P "$(nproc)" -I{} sh -c 'emcc -c -Os -w "{}" -o "$O/o/$(basename "{}").o"'
for f in host numpad; do echo $H/$f.cpp; done > $O/files
for f in terminal web web_files store words playlists samples slices card k0 fxpad extras midi midimap padplay spectro wallpaper songview src/display/viz; do echo $S/$f.cpp; done >> $O/files
ls $S/src/engine/*.cpp eink/src/ui/*.cpp eink/src/board/keys.cpp eink/src/link/link.cpp eink/src/files/direct.cpp "$GFX/Adafruit_GFX.cpp" >> $O/files
FLAGS="$FLAGS -std=c++17" O=$O xargs -P "$(nproc)" -I{} sh -c 'case "{}" in */src/engine/*) X="-O3 -include stddef.h" ;; *) X="-Os -include esp_all.h" ;; esac; emcc -c $FLAGS $X "{}" -o "$O/o/$(basename "{}").o"' < $O/files
em++ -O3 $O/o/*.o -o $O/synth.js -sMODULARIZE -sEXPORT_NAME=SynthModule -sENVIRONMENT=web,node -sINITIAL_MEMORY=64MB -sALLOW_MEMORY_GROWTH \
  -sEXPORTED_FUNCTIONS=_malloc,_free -sEXPORTED_RUNTIME_METHODS=FS,HEAPU8,HEAP16,UTF8ToString,stringToNewUTF8 -sFORCE_FILESYSTEM
python3 $H/page.py $1
