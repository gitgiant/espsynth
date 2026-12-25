"""Puts the singing voice's data (voice.bin, here) on a synth: in its flash, or on its SD card where the flash is full.

    python3 tools/voice/put.py 192.168.0.61"""
import pathlib
import sys
import urllib.request

data = (pathlib.Path(__file__).parent / "voice.bin").read_bytes()
edge = "----voice"
body = f'--{edge}\r\nContent-Disposition: form-data; name="file"; filename="voice.bin"\r\nContent-Type: application/octet-stream\r\n\r\n'.encode() + data + f"\r\n--{edge}--\r\n".encode()
request = urllib.request.Request(f"http://{sys.argv[1]}/voice", body, {"Content-Type": f"multipart/form-data; boundary={edge}"})
print(urllib.request.urlopen(request, timeout=60).read().decode())
