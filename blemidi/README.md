# BLE MIDI in

A small Arduino library: the board is a BLE MIDI peripheral, and a keyboard acting as Bluetooth host (the SMK-37 in HOST mode) connects to it. Not in the synth yet; the synth's build does not see this folder.

- `src/ble_midi_parser.h`: packets to messages, timestamps to our clock, held notes. Plain C++; `test/run.sh` tests it on a PC (g++).
- `src/ble_midi.*`: the service, pairing and advertising, on NimBLE-Arduino.
- `examples/BleMidiTest`: test sketch for a bare ESP32-S3. Prints events at 115200 baud, blinks the LED, reports memory and CPU every 5 s. Hold BOOT 2 s to forget the paired keyboard.

## Build and flash the test

Needs the `esp32:esp32` core (built with 4.0.0) and NimBLE-Arduino (2.6.1), from this folder:

    arduino-cli compile --fqbn esp32:esp32:esp32s3:PSRAM=opi,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB --library . examples/BleMidiTest
    arduino-cli upload  --fqbn (the same) -p PORT examples/BleMidiTest

## Pairing

Just Works with bonding: neither side has a way to show us a code and type it. The first device to pair is kept; after that any other is dropped before its MIDI counts. So pair the keyboard first, before leaving the board on. Not covered: someone who fakes the keyboard's address and pairs again (see `ble_midi.h`).

## Into the synth

`bleMidiStart("ESP Synth", f)` in `midiStart()`, with `f` putting `{at, {status, d1, d2}}` on `midiQueue` as `queueMidi` does (but with the `at` it is given), and `bleMidiLoop()` in `midiLoop()`. From there `handleMidi` and the mappings treat it like USB. Check first: internal RAM (Bluetooth took about 72 KB here, and Wi-Fi shares it and the radio), and that the link stays good with Wi-Fi sleep off, which ESP-IDF does not allow together with Bluetooth.

## Measured (2026-12-22, ESP32-S3 N16R8, no link)

| | internal RAM free | CPU core 0 / 1 |
|---|---|---|
| Bluetooth off | 297 KB | 0 / 0 % |
| advertising | 225 KB | 0.1 / 1.8 % (core 1 is mostly the sketch's own loop) |
| connected, idle or busy | not measured yet | |
