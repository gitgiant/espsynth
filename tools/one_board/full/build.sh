#!/bin/sh
# The whole synth, web page and all, on the CrowPanel's own chip, its screen as the e-ink terminal.
#   tools/one_board/full/build.sh [/dev/ttyUSB0]      build, and with a port flash
#   tools/one_board/full/screens.sh                   its screens, pressed through and drawn on this computer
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
# "Flip screen", first in the Display menu.
edit terminal.cpp 's/^int nK0Menu,/int nFlip, nK0Menu,/; s/^  groupMenus(menuNode(menu, "Display"), 0,/  const int display = menuNode(menu, "Display");\n  nFlip = node(display, String(",\\"k\\":\\"v\\",\\"n\\":\\"Flip screen\\",\\"max\\":1,") + (panelFlipped() ? "\\"v\\":1,\\"x\\":\\"On\\"" : "\\"v\\":0,\\"x\\":\\"Off\\""));\n  groupMenus(display, 0,/' 'nFlip = node(display'
edit terminal.cpp 's/^    } else if (id == nPlays) {/    } else if (id == nFlip) {\n      panelFlip(v != 0);\n      Batch b;\n      b.line(id, v ? "On" : "Off");\n&/' 'panelFlip(v != 0);'
edit web.cpp 's/^static void sendMeter() {/void panelMeter(const Meter \&m);\n&/; s/^  if (!audioMeter(m) || !(ws/  if (!audioMeter(m)) return;\n  panelMeter(m);\n  if (!(ws/' 'panelMeter(m);'
edit midi.cpp 's/^static void readSerialMidi() {/void panelTest(uint8_t b);\n&/; s/^    if (b >= 0xF8) {/    if (b == 0xF9 || b == 0xFD) panelTest(b);\n&/' 'panelTest(b);'
# Its own name on the network: synth.local is the other board.
edit one_board_full.ino 's/synth\.local/eink-synth.local/g; s/WiFi.setHostname("synth")/WiFi.setHostname("eink-synth")/; s/MDNS.begin("synth")/MDNS.begin("eink-synth")/' 'MDNS.begin("eink-synth")'
# After a restart the router refuses this board for a while (reason 2). The driver answers each refusal with a new
# try at once, 25 a second, which took 56 s and cost sound: one try every 2 s instead.
edit one_board_full.ino 's/^  WiFi.setHostname(.*/&\n  WiFi.setAutoReconnect(false);\n  static volatile bool refused;/; s/^    Serial.printf("\\nWi-Fi disconnected, reason %d\\n"/    wifiRefused = true;\n&/; s/^void keepWifiUp() {/static volatile bool wifiRefused;\n&/; s/^  static volatile bool refused;//; s/^\(  for (int attempt = 0; attempt < \)2 /\115 /; s/^    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);$/    wifiRefused = false;\n&/; s/^    for (int i = 0; i < 60 \&\& /    for (int i = 0; i < 60 \&\& !(wifiRefused \&\& i > 7) \&\& /; s/^    WiFi.setSleep(.*Wi-Fi power saving.*/&\n    WiFi.setAutoReconnect(true);/' '!(wifiRefused && i > 7)'
if [ ! -f secrets.h ]; then
  printf '#pragma once\n#define WIFI_SSID ""\n#define WIFI_PASSWORD ""\n' > $S/secrets.h
  edit one_board_full.ino 's/attempt < 15 \&\&/attempt < 0 \&\&/; s/if (millis() - lastTry > every)/if (WIFI_SSID[0] \&\& millis() - lastTry > every)/' 'WIFI_SSID[0] &&'
fi
# SPEAKER=1: an amp that plays one side only (NS4168 at 3.3 V: the left) on the DAC's pins gets both sides mixed.
if [ -n "$SPEAKER" ]; then
  edit audio.cpp 's/^    i2s_channel_write(txLine, line,/    for (int i = 0; i < FRAMES; i++) line[2 * i] = line[2 * i + 1] = (int16_t)(((int)line[2 * i] + line[2 * i + 1]) >> 1);\n&/' 'line[2 * i] = line[2 * i + 1]'
fi
# BLEPAD=1: the numpad over Bluetooth (blepad.cpp), its stack's own memory in PSRAM.
# Wi-Fi may then not be kept awake all the time: the two share the radio.
X=
if [ -n "$BLEPAD" ]; then
  cp $H/blepad.cpp $H/blepad.h $H/padplay.cpp $H/padplay.h $S/
  cp $H/k0_ble.cpp $S/k0.cpp   # its settings: this board's, not the USB numpad's
  K=keychron/keyboards/keychron/k0_max/keymaps/midi   # the numpad's own chords, by its firmware's engine
  [ -f $K/engine.c ] || git submodule update --init keychron
  cp $K/engine.c $K/engine.h $S/
  echo 'void midiInject(uint8_t a, uint8_t b, uint8_t c) { queueMidi(a, b, c); }' >> $S/midi.cpp
  edit one_board_full.ino 's/WiFi.setSleep(false)/WiFi.setSleep(true)/; s/#include "web.h"/&\n#include "blepad.h"/; s/^  webStart();/&\n  blepadStart();/' 'blepadStart();'
  # The numpad does what the panel's dial and buttons do, which the case hides.
  echo 'bool terminalHome() { return openId == home; }' >> $S/terminal.cpp
  # The screens made for it (tabs.inc): a home screen and four tabs, in place of the panel's one menu.
  cp $H/tabs.inc $H/entry.inc $H/mixer.inc $S/
  edit terminal.cpp '/^void sendBar() {/,/^}/c\void sendBar();' 'void sendBar();'
  edit terminal.cpp '/^void sendStatus() {/,/^}/c\void sendStatus();' 'void sendStatus();'
  edit terminal.cpp '/^void sendTree() {/,/^}/c\#include "tabs.inc"' '#include "tabs.inc"'
  # The Mix tab (mixer.inc): its keys, what it adds, and settings that are the picked strip's (AT_STRIP) while it is open.
  edit terminal.cpp 's/^const int8_t CUR = -1;.*/&\nconst int8_t AT_STRIP = -2;\nint mixStrip();\nint mixRow();\nvoid mixKey(const char *json);\nvoid mixAdd(int i);\nvoid mixOpened(int id);\nString mixHelp();\nvoid mixLoop();\nint mixTurning();/; s/r\.ch == CUR ? cur : r\.ch;/r.ch == CUR ? cur : r.ch == AT_STRIP ? mixStrip() : r.ch;/' 'r.ch == AT_STRIP ? mixStrip()'
  edit terminal.cpp 's/^  if (jsonIs(json, "t", "at")) {/  if (jsonIs(json, "t", "d")) {\n    mixKey(json);\n  } else if (jsonIs(json, "t", "at")) {/; s/^    if (id == nCard || id == nIntoSlot || id == nSaveCard) return/    if (id == nAddFx) return mixAdd(i);\n&/' 'return mixAdd(i);'
  edit terminal.cpp 's/^    openId = id;$/    mixOpened(id);\n&/' 'mixOpened(id);'
  edit terminal.cpp 's/p\.scope == PS_GLOBAL ? 0 : cur\([;,]\)/p.scope == PS_GLOBAL ? 0 : mixRow()\1/; s/^bool terminalEditing() { return /&mixTurning() >= 0 || /; s/^int terminalCursorParam() {/&\n  if (mixTurning() >= 0) return mixTurning();/' 'return mixTurning();'
  # Saved sounds with the number that a double tap of ○ takes (entry.inc): they come after the presets.
  edit terminal.cpp 's/^void sendLists() {/String numbered(const String \&lines);\n&/; s/sendList(nPatches, patches, "")/sendList(nPatches, numbered(patches), "")/' 'numbered(patches)'
  # The sound's name on the home screen (soundSeen, tabs.inc).
  edit terminal.cpp 's/^String browseName;.*/&\nString soundNames[CHANNELS], soundAwaited[CHANNELS];\nvoid soundSeen(int ch);/; s/^  favClear(cur);   \/\/ a preset brings.*/  soundNames[cur] = preset.name;\n&/' 'soundNames[cur] = preset.name;'
  edit terminal.cpp 's/^    if (id == nPatches) toSynth(/    if (id == nPatches) soundAwaited[cur] = name;\n&/; s/^    toSynth({MSG_PATCH_LOAD, (uint8_t)cur}, browseName);/    soundAwaited[cur] = browseName;\n&/' 'soundAwaited[cur] = browseName;'
  edit terminal.cpp '/case MSG_STATE: {/,/Batch b;/s/^      Batch b;/      soundSeen(m[1]);\n&/; s/^      bool status = false;/      bool status = len > 200;   \/\/ a preset picked on a page\n      if (status) soundSeen(m[1]);/' 'if (status) soundSeen(m[1]);'
  edit terminal.cpp 's/^#include "terminal.h"/&\n#include "blepad.h"/; s/^  cardLoop();/  blepadLoop();\n  tabsLoop();\n&/' '  blepadLoop();'
  edit terminal.cpp 's/^int nFlip, /int nDown, nSmooth, nFlip, /; s/^    } else if (id == nPlays) {/    } else if (id == nSmooth) {\n      smoothSet(v);\n      Batch b;\n      b.line(id, v ? "On" : "Off");\n    } else if (id == nDown) {\n      downSet(v);\n      Batch b;\n      b.line(id, downText(downGet()));\n&/' 'downSet(v);'
  echo 'void terminalTab(int i) { say("{\"t\":\"tab\",\"i\":" + String(i) + "}"); }' >> $S/terminal.cpp
  # ○ and the knob: browse on from the preset that was picked in the menu; there is no Esc here to go back with.
  edit terminal.cpp 's/ + "   (Esc: back)"//; s/ && at++ == i) loadPreset(PRESETS\[k\]);/ \&\& at++ == i) { loadPreset(PRESETS[k]); browse.at = k; }/' 'browse.at = k;'
  echo 'String terminalText(int param) { return text(param, engine.getParam(0, param)); }' >> $S/terminal.cpp
  echo '#include "entry.inc"' >> $S/terminal.cpp
  echo 'bool terminalHas(int param) { for (int i = 1; i < nextId && i < MAX_NODES; i++) if (refs[i].param == param) return true; return false; }' >> $S/terminal.cpp   # for screens.cpp
  echo 'void terminalPick(int i) { say("{\"t\":\"pick\",\"i\":" + String(i) + "}"); }' >> $S/terminal.cpp
  # Bluetooth takes about 65 KB of internal RAM, so what need not be there goes to PSRAM: mallocs over 256
  # bytes and the panel link's buffers. The USB host (nothing is on its pins here) is not started.
  edit one_board_full.ino 's/^  Serial.begin(115200);/&\n  heap_caps_malloc_extmem_enable(256);/' 'heap_caps_malloc_extmem_enable(256);'
  edit midi.cpp 's/^  usbMidiHostStart(queueMidi);.*//' 'void midiStart'
  edit terminal.cpp 's/^Line cable, dev;.*/Line \&cable = *new (heap_caps_calloc(1, sizeof(Line), MALLOC_CAP_SPIRAM)) Line(), \&dev = *new (heap_caps_calloc(1, sizeof(Line), MALLOC_CAP_SPIRAM)) Line();/; s/static uint8_t out\[SEND_MAX + 7\];/static uint8_t *const out = (uint8_t *)heap_caps_malloc(SEND_MAX + 7, MALLOC_CAP_SPIRAM);/' 'Line &cable'
  edit card.cpp 's/^uint8_t req\[4096\];/uint8_t *const req = (uint8_t *)heap_caps_calloc(1, 4096, MALLOC_CAP_SPIRAM);/' '*const req'
  edit panel_here.cpp 's/^static eink::Link link_;/static eink::Link \&link_ = *new (heap_caps_calloc(1, sizeof(eink::Link), MALLOC_CAP_SPIRAM)) eink::Link();/' '&link_ = *new'
  [ -z "$PATCH_ONLY" ] || exit 0   # only the copies, for screens.sh
  # The core's sdkconfig.h wins over -D flags, so NimBLE is built from a copy with its limits set after it:
  # one connection, central only, the host's memory in PSRAM.
  N=tools/out/NimBLE-Arduino
  [ -f $N/src/numpad_only.h ] || {   # made once (it takes 2 minutes to compile): delete $N after changing this part
  rm -rf $N && cp -r ~/Arduino/libraries/NimBLE-Arduino $N
  sed -i '0,/#include "sdkconfig.h"/s||&\n#include "numpad_only.h"|' $N/src/nimconfig.h
  grep -q numpad_only $N/src/nimconfig.h || { echo "nimconfig.h changed"; exit 1; }
  cat > $N/src/numpad_only.h <<'EOF'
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
  }
  X="--library $N"
fi
arduino-cli compile -j 0 --fqbn $F --library eink $X --build-path $B $S
[ -z "$1" ] || arduino-cli upload --fqbn $F --input-dir $B -p "$1" $S
