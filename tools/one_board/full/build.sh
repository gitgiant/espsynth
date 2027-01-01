#!/bin/sh
# The whole synth, web page and all, on the CrowPanel's own chip, its screen as the e-ink terminal.
#   SPEAKER=1 sh tools/one_board/full/build.sh [/dev/ttyUSB0]   build, and with a port flash
#   SPEAKER=1 sh tools/one_board/full/build.sh 192.168.0.61     build and send over Wi-Fi (ota.py)
#   SPEAKER=1 sh tools/one_board/full/build.sh publish          build without secrets.h, for the synth to fetch itself (tools/publish.py)
# is the one in daily use. After a load the same is published, if it is committed. SPEAKER: the NS4168 amp plays the left side only (at 3.3 V), so it gets both sides mixed.
#   tools/one_board/full/screens.sh                   its screens, pressed through and drawn on this computer
# The synth's own files are used as they are, from a copy in which this board's own stand in for some: board.h, pins.h,
# partitions.csv, panel_here.cpp (for led.cpp and display.cpp) and k0_ble.cpp (for k0.cpp).
# The synth keeps what secrets.h says (newbuild.h). One that never ran a build with it makes its own network, ESP32-Synth.
set -e
cd "$(dirname "$0")/../../.."
S=tools/out/one_board_full B=tools/out/one_board_full_build H=tools/one_board/full
F=esp32:esp32:esp32s3:USBMode=default,PSRAM=opi,FlashSize=8M,PartitionScheme=default_8MB,UploadSpeed=460800
echo "speaker: ${SPEAKER:-no}"
python3 tools/build.py page
rm -rf $S && mkdir -p $S
cp *.cpp *.h $S/
cp esp32synth.ino $S/one_board_full.ino
cp -r src $S/
rm $S/led.cpp $S/display.cpp
cp $H/pins.h $H/panel_here.h $H/panel_here.cpp $H/spectro.h $H/spectro.cpp $H/wallpaper.h $H/wallpaper.cpp $H/wallpaper_tall.inc $H/songview.h $H/songview.cpp $H/songview_tall.inc $H/wallpapers_gen.h tools/one_board/partitions.csv $S/
# board.h: the switches in the shared sources (see the one in the root), set for this board.
cat > $S/board.h <<EOF
#pragma once
#define BOARD_NAME "eink-synth"
#define BOARD_PANEL 1
#define BACKUP_NETWORK "ESP32-Synth"
#define BOARD_MONO $([ -n "$SPEAKER" ] && echo 1 || echo 0)
#define BUILD_ID "$(git describe --always --dirty --exclude '*') $(date +%m-%d\ %H:%M:%S)"
EOF
if [ ! -f secrets.h ] || [ "$1" = publish ]; then
  printf '#pragma once\n#define WIFI_SSID ""\n#define WIFI_PASSWORD ""\n' > $S/secrets.h
fi
# The numpad over Bluetooth (blepad.cpp), its stack's own memory in PSRAM.
cp $H/blepad.cpp $H/blepad.h $H/mkeys.h $H/padplay.cpp $H/padplay.h $S/
cp $H/k0_ble.cpp $S/k0.cpp   # its settings: this board's, not the USB numpad's
K=keychron/keyboards/keychron/k0_max/keymaps/midi   # the numpad's own chords, by its firmware's engine
[ -f $K/engine.c ] || git submodule update --init keychron
cp $K/engine.c $K/engine.h $S/
cp $H/tabs.inc $H/entry.inc $H/mixer.inc $H/songs.inc $H/slicer.inc $H/kit.inc $H/fx.inc $H/help.inc $S/
[ -z "$PATCH_ONLY" ] || exit 0   # only the copies, for screens.sh
# The core's sdkconfig.h wins over -D flags, so NimBLE is built from a copy with its limits set after it:
# one connection, central only, the host's memory in PSRAM.
N=tools/out/NimBLE-Arduino
O=tools/out/numpad_only.h
cat > $O <<'EOF'
#undef CONFIG_BT_NIMBLE_MEM_ALLOC_MODE_INTERNAL
#define CONFIG_BT_NIMBLE_MEM_ALLOC_MODE_EXTERNAL 1
#undef CONFIG_BT_NIMBLE_MAX_CONNECTIONS
#undef CONFIG_NIMBLE_MAX_CONNECTIONS
#define CONFIG_BT_NIMBLE_MAX_CONNECTIONS 1
#undef CONFIG_BT_NIMBLE_ROLE_PERIPHERAL
#undef CONFIG_NIMBLE_ROLE_PERIPHERAL
#undef CONFIG_BT_NIMBLE_ROLE_BROADCASTER
#undef CONFIG_NIMBLE_ROLE_BROADCASTER
#define CONFIG_BT_NIMBLE_ROLE_PERIPHERAL 0
#define CONFIG_BT_NIMBLE_ROLE_BROADCASTER 0
#undef CONFIG_BT_NIMBLE_TRANSPORT_ACL_FROM_LL_COUNT
#define CONFIG_BT_NIMBLE_TRANSPORT_ACL_FROM_LL_COUNT 8
EOF
# Made again (it takes 2 minutes to compile) only when these limits or the library's version have changed.
if ! cmp -s $O $N/src/numpad_only.h || ! cmp -s ~/Arduino/libraries/NimBLE-Arduino/library.properties $N/library.properties; then
  rm -rf $N && cp -r ~/Arduino/libraries/NimBLE-Arduino $N
  sed -i '0,/#include "sdkconfig.h"/s||&\n#include "numpad_only.h"|' $N/src/nimconfig.h
  grep -q numpad_only $N/src/nimconfig.h || { echo "nimconfig.h changed"; exit 1; }
  cp $O $N/src/
fi
arduino-cli compile -j 0 --fqbn $F --library eink --library $N --build-path $B $S
case "$1" in
  "") ;;
  publish) python3 tools/publish.py; exit ;;
  /dev/*) arduino-cli upload --fqbn $F --input-dir $B -p "$1" $S ;;
  *) tools/out/venv/bin/python tools/one_board/full/ota.py "$1" ;;
esac
# So that Update on the synth does not bring back an older one.
case "$(git describe --always --dirty --exclude '*')" in *dirty) exit 0 ;; esac
[ -z "$1" ] || sh $H/build.sh publish || echo "The load went well; only the publishing did not."
