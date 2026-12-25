"""Packs eSpeak NG's English voice data (sounds, rules, dictionary) into voice.bin, which the Voice mode reads (es_words.c).

    python3 tools/voice/pack.py ESPEAK_DATA_DIR OUT/voice.bin

ESPEAK_DATA_DIR: eSpeak NG 1.52's espeak-ng-data, best compiled from phsource/phonemes cut down to the tables
base1, en and en-us (phondata: 196 KB instead of 550). voice.bin goes on the synth, see docs/STATUS.md."""
import pathlib
import struct
import sys

src, out = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
data = b"VOX1"
for name, path in [("phontab",) * 2, ("phonindex",) * 2, ("phondata",) * 2, ("intonations",) * 2, ("en_dict",) * 2, ("en-us", "lang/gmw/en-US")]:
    body = (src / path).read_bytes()
    data += name.encode().ljust(24, b"\0") + struct.pack("<i", len(body)) + body + b"\0" * (((len(body) + 4) & ~3) - len(body))
out.write_bytes(data)
print(out, len(data), "bytes")
