"""Forward MIDI from this PC to the ESP32 synth over its COM (CH343) port.

Sources: a USB MIDI keyboard plugged into the PC, or a music app/DAW sending to a
virtual port (install loopMIDI, create a port, point the app's MIDI output at it).

    python midi_bridge.py             # first MIDI input -> COM11
    python midi_bridge.py --list      # show MIDI inputs
    python midi_bridge.py --input loop --port COM11

Needs: pip install python-rtmidi pyserial
"""
import argparse
import time

import rtmidi
import serial


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", default="COM11", help="the synth's COM port (default COM11)")
    ap.add_argument("--input", default="", help="part of the MIDI input's name (default: the first one)")
    ap.add_argument("--list", action="store_true", help="list MIDI inputs and exit")
    args = ap.parse_args()

    midi_in = rtmidi.MidiIn()
    if args.list:
        for i, name in enumerate(midi_in.get_ports()):
            print(f"{i}: {name}")
        return

    print("Waiting for a MIDI input" + (f" matching '{args.input}'" if args.input else "") + "...")
    while True:
        matches = [i for i, n in enumerate(midi_in.get_ports()) if args.input.lower() in n.lower()]
        if matches:
            break
        time.sleep(1)
        midi_in = rtmidi.MidiIn()  # re-scan for newly plugged-in devices
    midi_in.open_port(matches[0])
    midi_in.ignore_types(sysex=True, timing=True, active_sense=True)

    # dtr/rts off: otherwise opening the port resets the ESP32.
    ser = serial.Serial()
    ser.port, ser.baudrate, ser.dtr, ser.rts = args.port, 115200, False, False
    ser.open()
    print(f"Forwarding '{midi_in.get_port_name(matches[0])}' -> {args.port}. Ctrl+C to stop.")

    def forward(event, _):
        ser.write(bytes(event[0]))

    midi_in.set_callback(forward)
    try:
        while True:
            time.sleep(0.5)
    except KeyboardInterrupt:
        pass
    finally:
        ser.write(bytes([0xB0, 123, 0]))  # all notes off
        midi_in.close_port()
        ser.close()


if __name__ == "__main__":
    main()
