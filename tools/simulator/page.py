"""Puts the simulator's page together (build.sh runs it): page.html, simulator.js, the synth (packed WebAssembly, as text) and
the songs of songs/, in tools/out/simulator/simulator.html; with "web", packed as web/simulator.html.gz too, which the firmware serves."""
import base64
import gzip
import json
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
OUT = ROOT / "tools/out/simulator"
packed = lambda data: base64.b64encode(gzip.compress(data, 9, mtime=0)).decode()

html = (HERE / "page.html").read_text(encoding="utf-8")
songs = {p.stem: packed(p.read_bytes()) for p in sorted((HERE / "songs").glob("*.sng"))}
script = "\n".join([(OUT / "synth.js").read_text(encoding="utf-8"),
                    f"const SYNTH_WASM = {json.dumps(packed((OUT / 'synth.wasm').read_bytes()))}, SONGS = {json.dumps(songs)};",
                    (HERE / "simulator.js").read_text(encoding="utf-8")])
assert "</script" not in script
html = html.replace("/*SCRIPT*/", script)
(OUT / "simulator.html").write_text(html, encoding="utf-8")
small = gzip.compress(html.encode(), 9, mtime=0)
if sys.argv[1:] == ["web"]:
    (ROOT / "web/simulator.html.gz").write_bytes(small)
print(f"simulator: {len(html) / 1024:.0f} KB, {len(small) / 1024:.0f} KB gzipped")
