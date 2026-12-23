#!/bin/sh
# Builds the one-board test into tools/out/one_board_build; with a port, flashes it too:
#   tools/one_board/build.sh [/dev/ttyUSB0]
# Needs the eink submodule and the libraries GxEPD2 and ArduinoJson.
set -e
cd "$(dirname "$0")/../.."
S=tools/out/one_board B=tools/out/one_board_build
F=esp32:esp32:esp32s3:PSRAM=opi,FlashSize=8M,PartitionScheme=default_8MB,UploadSpeed=460800
rm -rf $S && mkdir -p $S/src
cp tools/one_board/one_board.ino tools/one_board/pins.h tools/one_board/types.h tools/one_board/partitions.csv audio.cpp audio.h $S/
cp -r src/engine $S/src/
# The one addition to the synth's audio.cpp: switching the second core's help on and off.
echo 'void audioHelper(bool on) { engine.setHelper(on ? wakeHelper : nullptr, nullptr); }' >> $S/audio.cpp
arduino-cli compile --fqbn $F --library eink --build-path $B $S
[ -z "$1" ] || arduino-cli upload --fqbn $F --input-dir $B -p "$1" $S
