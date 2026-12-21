#include "usb_midi_host.h"
#include <Arduino.h>
#include "usb/usb_host.h"

// One device at a time, plugged straight into the port (no hub). A device with several interfaces
// (the K0 Max is also a keyboard) is fine: only its MIDI interface is claimed.

static void (*deliver)(uint8_t, uint8_t, uint8_t);
static usb_host_client_handle_t client;
static usb_device_handle_t device;
static usb_transfer_t *inTransfer, *outTransfer;
static volatile bool ready;               // a MIDI device is open
static volatile uint32_t connections;
static bool outBusy;                      // the client task's: a write is on its way
// System exclusive messages, whole (F0 ... F7): those that arrived, for loop(), and those to send,
// for the client task.
static const int SYSEX_IN = 96, SYSEX_OUT = 48;
struct SysexIn { uint8_t len; uint8_t b[SYSEX_IN]; };
struct SysexOut { uint8_t len; uint8_t b[SYSEX_OUT]; };
static QueueHandle_t arrived, toSend;
static int claimedInterface = -1;
static volatile uint8_t arrivedAddress;   // set by the host library's callback, used by the client task
static volatile bool deviceGone;
static char state[48] = "Nothing plugged in";   // for the Pins tab
const char *usbMidiHostState() { return state; }

// A USB MIDI packet is 4 bytes: a code index (low 4 bits of byte 0), then the MIDI message.
// Codes 0x8 to 0xE are the channel messages (note off ... pitch bend). Codes 0x4 to 0x7 carry
// system exclusive: 0x4 three bytes with more to come, 0x5, 0x6 and 0x7 its last one, two or three.
static void sysexBytes(const uint8_t *p, int count) {
  static SysexIn m;
  static bool open, tooLong;
  for (int i = 0; i < count; i++) {
    if (p[i] == 0xF0) { open = true; tooLong = false; m.len = 0; }
    if (!open) continue;
    if (m.len < SYSEX_IN) m.b[m.len++] = p[i]; else tooLong = true;
    if (p[i] == 0xF7) {
      open = false;
      if (!tooLong) xQueueSend(arrived, &m, 0);
    }
  }
}

static void transferDone(usb_transfer_t *t) {
  if (t->status != USB_TRANSFER_STATUS_COMPLETED) return;   // unplugged or cancelled: no more reads
  for (int i = 0; i + 4 <= t->actual_num_bytes; i += 4) {
    const uint8_t *p = t->data_buffer + i;
    const uint8_t code = p[0] & 0x0F;
    if (code >= 0x8 && code <= 0xE) deliver(p[1], p[2], p[3]);
    else if (code == 0xF && p[1] >= 0xF8) deliver(p[1], 0, 0);   // a single byte: clock, start, continue, stop
    else if (code >= 0x4 && code <= 0x7) sysexBytes(p + 1, code == 0x5 ? 1 : code == 0x6 ? 2 : 3);
  }
  usb_host_transfer_submit(t);
}

// The next message waiting to go out, as USB MIDI packets in one write.
static void sendNext() {
  SysexOut m;
  if (!ready || !outTransfer || outBusy || xQueueReceive(toSend, &m, 0) != pdTRUE) return;
  uint8_t *o = outTransfer->data_buffer;
  int n = 0;
  if (m.len == 1) { o[n++] = 0xF; o[n++] = m.b[0]; o[n++] = 0; o[n++] = 0; }   // a real-time byte (code 0xF)
  else for (int i = 0; i < m.len; i += 3) {
    const int left = m.len - i;
    o[n++] = left > 3 ? 0x4 : 0x4 + left;
    for (int j = 0; j < 3; j++) o[n++] = j < left ? m.b[i + j] : 0;
  }
  outTransfer->num_bytes = n;
  outBusy = usb_host_transfer_submit(outTransfer) == ESP_OK;
}
static void writeDone(usb_transfer_t *) {
  outBusy = false;
  sendNext();
}

// The MIDI streaming interface (audio class 1, subclass 3) and its IN endpoint, from the
// configuration descriptor, and its OUT endpoint if it has one (0 if not). False if the device
// has no such interface.
static bool findMidi(const usb_config_desc_t *config, uint8_t &interface, uint8_t &alternate, uint8_t &endpoint, uint16_t &packetSize, uint8_t &outEndpoint) {
  const uint8_t *p = (const uint8_t *)config;
  bool inMidi = false;
  for (int i = 0; i + 2 <= config->wTotalLength && p[i] >= 2; i += p[i]) {
    const uint8_t len = p[i], type = p[i + 1];
    if (type == USB_B_DESCRIPTOR_TYPE_INTERFACE && len >= 9) {
      inMidi = p[i + 5] == 0x01 && p[i + 6] == 0x03;
      if (inMidi) { interface = p[i + 2]; alternate = p[i + 3]; }
    } else if (type == USB_B_DESCRIPTOR_TYPE_ENDPOINT && inMidi && len >= 7) {
      if (!(p[i + 2] & 0x80)) { if (!outEndpoint) outEndpoint = p[i + 2]; }
      else if (!endpoint) {
        endpoint = p[i + 2];
        packetSize = (p[i + 4] | (p[i + 5] << 8)) & 0x7FF;
      }
    }
  }
  return endpoint != 0;
}

static void closeDevice() {
  strcpy(state, "Nothing plugged in");
  ready = false;
  if (!device) return;
  if (claimedInterface >= 0) usb_host_interface_release(client, device, claimedInterface);
  if (inTransfer) usb_host_transfer_free(inTransfer);
  if (outTransfer) usb_host_transfer_free(outTransfer);
  usb_host_device_close(client, device);
  device = nullptr; inTransfer = outTransfer = nullptr; claimedInterface = -1;
  outBusy = false;
  xQueueReset(toSend);
}

static void openDevice(uint8_t address) {
  closeDevice();
  { const esp_err_t e = usb_host_device_open(client, address, &device);
    if (e != ESP_OK) { Serial.printf("USB: could not open device %d (error %x)\n", address, e); device = nullptr; return; } }
  const usb_device_desc_t *dd;
  const usb_config_desc_t *config;
  if (usb_host_get_device_descriptor(device, &dd) != ESP_OK || usb_host_get_active_config_descriptor(device, &config) != ESP_OK) {
    Serial.println("USB: a device connected but did not describe itself");
    closeDevice();
    return;
  }
  uint8_t interface = 0, alternate = 0, endpoint = 0, outEndpoint = 0;
  uint16_t packetSize = 0;
  if (!findMidi(config, interface, alternate, endpoint, packetSize, outEndpoint) || !packetSize) {
    Serial.printf("USB: device %04x:%04x connected. It has no MIDI interface, so it does nothing here.\n", dd->idVendor, dd->idProduct);
    const uint16_t v = dd->idVendor, p = dd->idProduct;
    closeDevice();
    snprintf(state, sizeof state, "Device %04x:%04x, no MIDI interface", v, p);
    return;
  }
  if (usb_host_interface_claim(client, device, interface, alternate) != ESP_OK) {
    Serial.printf("USB: device %04x:%04x would not give up its MIDI interface\n", dd->idVendor, dd->idProduct);
    closeDevice();
    return;
  }
  claimedInterface = interface;
  if (usb_host_transfer_alloc(packetSize, 0, &inTransfer) != ESP_OK) { Serial.println("USB: no memory for the read"); inTransfer = nullptr; closeDevice(); return; }
  inTransfer->device_handle = device;
  inTransfer->bEndpointAddress = endpoint;
  inTransfer->callback = transferDone;
  inTransfer->num_bytes = packetSize;
  { const esp_err_t e = usb_host_transfer_submit(inTransfer);
    if (e != ESP_OK) { Serial.printf("USB: the first read was refused (error %x, endpoint %02x, size %d)\n", e, endpoint, packetSize); closeDevice(); return; } }
  // Writing is an extra: a device that takes none still plays.
  if (outEndpoint && usb_host_transfer_alloc(SYSEX_OUT / 3 * 4 + 4, 0, &outTransfer) == ESP_OK) {
    outTransfer->device_handle = device;
    outTransfer->bEndpointAddress = outEndpoint;
    outTransfer->callback = writeDone;
  } else outTransfer = nullptr;
  xQueueReset(arrived);
  connections = connections + 1;
  ready = true;
  Serial.printf("USB: MIDI device %04x:%04x connected\n", dd->idVendor, dd->idProduct);
  snprintf(state, sizeof state, "MIDI device %04x:%04x", dd->idVendor, dd->idProduct);
}

static void clientEvent(const usb_host_client_event_msg_t *msg, void *) {
  if (msg->event == USB_HOST_CLIENT_EVENT_NEW_DEV) arrivedAddress = msg->new_dev.address;
  else if (msg->event == USB_HOST_CLIENT_EVENT_DEV_GONE) deviceGone = true;
}

// The host library's own events (devices arriving and leaving the bus).
static void libraryTask(void *) {
  for (;;) usb_host_lib_handle_events(portMAX_DELAY, nullptr);
}

static void clientTask(void *) {
  usb_host_client_config_t config = {};
  config.max_num_event_msg = 5;
  config.async.client_event_callback = clientEvent;
  if (usb_host_client_register(&config, &client) != ESP_OK) { Serial.println("USB: host client failed to start"); vTaskDelete(nullptr); }
  for (;;) {
    usb_host_client_handle_events(client, portMAX_DELAY);   // runs clientEvent, transferDone and writeDone
    sendNext();
    if (deviceGone) {
      deviceGone = false;
      if (device) Serial.println("USB: device unplugged");
      closeDevice();
    }
    if (arrivedAddress) {
      const uint8_t address = arrivedAddress;
      arrivedAddress = 0;
      openDevice(address);
    }
  }
}

// Called part way through the handshake, to pick the device's configuration. It must stay: on
// 2026-12-19, with no callback given, the K0 Max was dropped during the handshake on every start
// (the library reported no error); with it, it attached every time. The reason is not known.
static bool chooseConfiguration(const usb_device_desc_t *, uint8_t *configValue) {
  *configValue = 1;
  return true;
}

bool usbMidiHostConnected() { return ready; }
uint32_t usbMidiHostConnections() { return connections; }

bool usbMidiHostSend(const uint8_t *message, size_t len) {
  SysexOut m;
  if (!ready || !client || len < 2 || len > SYSEX_OUT) return false;
  m.len = len;
  memcpy(m.b, message, len);
  if (xQueueSend(toSend, &m, 0) != pdTRUE) return false;
  usb_host_client_unblock(client);   // the client task sends it
  return true;
}

size_t usbMidiHostSendRoom() { return toSend ? uxQueueSpacesAvailable(toSend) : 0; }

bool usbMidiHostRealtime(uint8_t byte) {
  SysexOut m;
  if (!ready || !client || byte < 0xF8) return false;
  m.len = 1;
  m.b[0] = byte;
  if (xQueueSend(toSend, &m, 0) != pdTRUE) return false;
  usb_host_client_unblock(client);
  return true;
}

size_t usbMidiHostReceive(uint8_t *message, size_t room) {
  SysexIn m;
  if (!arrived || xQueueReceive(arrived, &m, 0) != pdTRUE || m.len > room) return 0;
  memcpy(message, m.b, m.len);
  return m.len;
}

void usbMidiHostStart(void (*onMessage)(uint8_t, uint8_t, uint8_t)) {
  deliver = onMessage;
  arrived = xQueueCreate(8, sizeof(SysexIn));
  toSend = xQueueCreate(16, sizeof(SysexOut));
  usb_host_config_t config = {};
  config.intr_flags = ESP_INTR_FLAG_LEVEL1;
  config.enum_filter_cb = chooseConfiguration;
  if (usb_host_install(&config) != ESP_OK) { Serial.println("USB: host failed to start"); return; }
  xTaskCreatePinnedToCore(libraryTask, "usb_lib", 4096, nullptr, 5, nullptr, 0);
  xTaskCreatePinnedToCore(clientTask, "usb_midi", 4096, nullptr, 5, nullptr, 0);
}
