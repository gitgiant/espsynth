#!/bin/sh
# The whole synth, web page and all, on the CrowPanel's own chip, its screen as the e-ink terminal.
#   tools/one_board/full/build.sh [/dev/ttyUSB0]      build, and with a port flash
# The synth's own files are used as they are, from a copy with these changes: pins.h and
# partitions.csv, panel_here.cpp for led.cpp and display.cpp, and the edits below.
# Without a secrets.h the synth makes its own network (ESP32-Synth) and looks for no other.
set -e
cd "$(dirname "$0")/../../.."
S=tools/out/one_board_full B=tools/out/one_board_full_build H=tools/one_board/full
F=esp32:esp32:esp32s3:USBMode=default,PSRAM=opi,FlashSize=8M,PartitionScheme=default_8MB,UploadSpeed=460800
python3 tools/build.py page
rm -rf $S && mkdir -p $S
cp *.cpp *.h $S/
cp esp32synth.ino $S/one_board_full.ino
cp -r src $S/
rm $S/led.cpp $S/display.cpp
cp $H/pins.h $H/panel_here.h $H/panel_here.cpp tools/one_board/partitions.csv $S/
# edit FILE 'sed command' 'text that must be there afterwards'
edit() { sed -i "$2" $S/$1; grep -qF "$3" $S/$1 || { echo "$1 has changed: '$3' not put in" >&2; exit 1; }; }
edit terminal.cpp '/Serial1.setRxBufferSize/d; /Serial1.begin(/d; /gpio_pullup_en((gpio_num_t)PIN_TERM_RX)/d; s/cable\.s = &Serial1;/cable.s = \&panelHereStart();/; s/#include "terminal.h"/&\n#include "panel_here.h"/' 'cable.s = &panelHereStart();'
edit web.cpp 's/^static void sendMeter() {/void panelMeter(const Meter \&m);\n&/; s/^  if (!audioMeter(m) || !(ws/  if (!audioMeter(m)) return;\n  panelMeter(m);\n  if (!(ws/' 'panelMeter(m);'
edit midi.cpp 's/^static void readSerialMidi() {/void panelTest(uint8_t b);\n&/; s/^    if (b >= 0xF8) {/    if (b == 0xF9 || b == 0xFD) panelTest(b);\n&/' 'panelTest(b);'
if [ ! -f secrets.h ]; then
  printf '#pragma once\n#define WIFI_SSID ""\n#define WIFI_PASSWORD ""\n' > $S/secrets.h
  edit one_board_full.ino 's/attempt < 2 \&\&/attempt < 0 \&\&/; s/if (millis() - lastTry > every)/if (WIFI_SSID[0] \&\& millis() - lastTry > every)/' 'WIFI_SSID[0] &&'
fi
arduino-cli compile --fqbn $F --library eink --build-path $B $S
[ -z "$1" ] || arduino-cli upload --fqbn $F --input-dir $B -p "$1" $S
