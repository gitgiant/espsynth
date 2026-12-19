#include "usb_midi_host.h"
#include <Arduino.h>
#include "usb/usb_host.h"

// One device at a time, plugged straight into the port (no hub). A device with several interfaces
// (the K0 Max is also a keyboard) is fine: only its MIDI interface is claimed.

static void (*deliver)(uint8_t, uint8_t, uint8_t);
static usb_host_client_handle_t client;
static usb_device_handle_t device;
static usb_transfer_t *inTransfer;
static int claimedInterface = -1;
static volatile uint8_t arrivedAddress;   // set by the host library's callback, used by the client task
static volatile bool deviceGone;
static char state[48] = "Nothing plugged in";   // for the Pins tab
const char *usbMidiHostState() { return state; }

// A USB MIDI packet is 4 bytes: a code index (low 4 bits of byte 0), then the MIDI message.
// Codes 0x8 to 0xE are the channel messages (note off ... pitch bend); the rest is sysex and
// system messages, which the synth does not use.
static void transferDone(usb_transfer_t *t) {
  if (t->status != USB_TRANSFER_STATUS_COMPLETED) return;   // unplugged or cancelled: no more reads
  for (int i = 0; i + 4 <= t->actual_num_bytes; i += 4) {
    const uint8_t *p = t->data_buffer + i;
    const uint8_t code = p[0] & 0x0F;
    if (code >= 0x8 && code <= 0xE) deliver(p[1], p[2], p[3]);
  }
  usb_host_transfer_submit(t);
}

// The MIDI streaming interface (audio class 1, subclass 3) and its IN endpoint, from the
// configuration descriptor. False if the device has none.
static bool findMidiIn(const usb_config_desc_t *config, uint8_t &interface, uint8_t &alternate, uint8_t &endpoint, uint16_t &packetSize) {
  const uint8_t *p = (const uint8_t *)config;
  bool inMidi = false;
  for (int i = 0; i + 2 <= config->wTotalLength && p[i] >= 2; i += p[i]) {
    const uint8_t len = p[i], type = p[i + 1];
    if (type == USB_B_DESCRIPTOR_TYPE_INTERFACE && len >= 9) {
      inMidi = p[i + 5] == 0x01 && p[i + 6] == 0x03;
      if (inMidi) { interface = p[i + 2]; alternate = p[i + 3]; }
    } else if (type == USB_B_DESCRIPTOR_TYPE_ENDPOINT && inMidi && len >= 7 && (p[i + 2] & 0x80)) {
      endpoint = p[i + 2];
      packetSize = (p[i + 4] | (p[i + 5] << 8)) & 0x7FF;
      return true;
    }
  }
  return false;
}

static void closeDevice() {
  strcpy(state, "Nothing plugged in");
  if (!device) return;
  if (claimedInterface >= 0) usb_host_interface_release(client, device, claimedInterface);
  if (inTransfer) usb_host_transfer_free(inTransfer);
  usb_host_device_close(client, device);
  device = nullptr; inTransfer = nullptr; claimedInterface = -1;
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
  uint8_t interface = 0, alternate = 0, endpoint = 0;
  uint16_t packetSize = 0;
  if (!findMidiIn(config, interface, alternate, endpoint, packetSize) || !packetSize) {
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
    usb_host_client_handle_events(client, portMAX_DELAY);   // runs clientEvent and transferDone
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

void usbMidiHostStart(void (*onMessage)(uint8_t, uint8_t, uint8_t)) {
  deliver = onMessage;
  usb_host_config_t config = {};
  config.intr_flags = ESP_INTR_FLAG_LEVEL1;
  config.enum_filter_cb = chooseConfiguration;
  if (usb_host_install(&config) != ESP_OK) { Serial.println("USB: host failed to start"); return; }
  xTaskCreatePinnedToCore(libraryTask, "usb_lib", 4096, nullptr, 5, nullptr, 0);
  xTaskCreatePinnedToCore(clientTask, "usb_midi", 4096, nullptr, 5, nullptr, 0);
}
