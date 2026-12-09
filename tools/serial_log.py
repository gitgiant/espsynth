"""Writes what the board prints on its serial port to a file, without resetting it (a reset
plays the start-up chime). Start it just before a Wi-Fi flash to catch the whole boot.

    python tools/serial_log.py 400 tools/out/boot.log     (seconds to listen, file to write)

Needs: pip install pyserial. The port is COM11.
"""
import serial, sys, time
s = serial.Serial(); s.port = "COM11"; s.baudrate = 115200; s.dtr = False; s.rts = False; s.timeout = 0.5
s.open()
end = time.time() + float(sys.argv[1])
with open(sys.argv[2], "wb") as f:
    while time.time() < end:
        d = s.read(4096)
        if d: f.write(d); f.flush()
