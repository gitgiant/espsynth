"""Puts the simulator (web/simulator.html.gz) on a synth, for the window in its page: on its SD card, or in its flash if it
has no card. Again after build.sh web.

    python3 tools/simulator/put.py 192.168.0.61"""
import hashlib
import pathlib
import sys
import urllib.error
import urllib.request

data = (pathlib.Path(__file__).resolve().parents[2] / "web/simulator.html.gz").read_bytes()
name = hashlib.sha1(data).hexdigest()[:8]        # as tools/build.py tells the page
at = f"http://{sys.argv[1]}/simulator"
try:
    if urllib.request.urlopen(at + ".id", timeout=30).read().decode() == name:
        print("It is there already")
        sys.exit()
except urllib.error.HTTPError as e:
    if e.code != 404:
        raise
edge = "----simulator"
body = f'--{edge}\r\nContent-Disposition: form-data; name="file"; filename="simulator.gz"\r\nContent-Type: application/octet-stream\r\n\r\n'.encode() + name.encode() + data + f"\r\n--{edge}--\r\n".encode()
try:
    urllib.request.urlopen(urllib.request.Request(at, body, {"Content-Type": f"multipart/form-data; boundary={edge}"}), timeout=180)
except urllib.error.HTTPError as e:
    sys.exit(e.read().decode())
with urllib.request.urlopen(at + "?v=" + name, timeout=180) as r:
    if r.read() != data:
        sys.exit("WRONG: what the synth sends is not the simulator")
print("It is there, and the same")
