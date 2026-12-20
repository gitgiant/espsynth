"""The device test's song and patch file checks (phase 3c). Part of tools/device_test.py (run that).

Loading a song replaces everything, so the checks first download the song that is open (kept in
tools/out/song_backup.sng too) and put it back at the end, also when a check fails half way; the
board's current song name is then empty ("a new song")."""
from dt_common import *

OUT = Path(__file__).resolve().parent / "out"


def http_get(path):
    try:
        r = urllib.request.urlopen(f"http://{HOST}{path}", timeout=10)
        return r.status, r.read()
    except urllib.error.HTTPError as e:
        return e.code, e.read()


def http_upload(path, name, data, filename="x.sng"):
    body = (b"--xyzzy\r\nContent-Disposition: form-data; name=\"file\"; filename=\"" + filename.encode() + b"\"\r\n"
            b"Content-Type: application/octet-stream\r\n\r\n" + data + b"\r\n--xyzzy--\r\n")
    req = urllib.request.Request(f"http://{HOST}{path}?name={urllib.request.quote(name)}", data=body,
                                 headers={"Content-Type": "multipart/form-data; boundary=xyzzy"})
    try:
        r = urllib.request.urlopen(req, timeout=20)
        return r.status, r.read().decode()
    except urllib.error.HTTPError as e:
        return e.code, e.read().decode()


def song_msg(typ, name=""):
    return bytes([typ, 0]) + name.encode()


async def song_list(ws):
    """The next MSG_SONG_LIST: (current name, saved names)."""
    lines = (await recv_until(ws, 0x86, 5))[1:].decode().split("\n")
    return lines[0], [n for n in lines[1:] if n]


async def notice(ws, has=""):
    """The next notice whose text has `has` in it: (1 if a problem, text)."""
    while True:
        m = await recv_until(ws, 0x83, 5)
        if has in m[2:].decode():
            return m[1], m[2:].decode()


async def put_back(a, backup):
    code, _ = http_upload("/song.sng", "dt backup", backup)
    await drain(a)
    await a.send(song_msg(0x14, "dt backup"))
    await recv_until(a, 0x80, 10)
    await a.send(song_msg(0x15, "dt backup"))
    await song_list(a)
    return code == 200 and http_get("/song.sng")[1] == backup


async def song_file_checks(a, b):
    print("Songs and files (the open song is downloaded first and put back at the end)")
    code, backup = http_get("/song.sng")
    check("the open song downloads as a SYNSONG4 file", code == 200 and backup[:8] == b"SYNSONG4", f"{len(backup)} bytes")
    if code != 200:
        return
    OUT.mkdir(exist_ok=True)
    (OUT / "song_backup.sng").write_bytes(backup)
    try:
        await song_checks(a, b)
    finally:
        check("the open song is put back as it was", await put_back(a, backup))
    await patch_checks(a)


async def song_checks(a, b):
    await a.send(song_msg(0x16))                                  # start from an empty song
    await recv_until(a, 0x80, 5)
    # Something in every part of a song: notes, a clip, an automation, the tempo, a patch and a mixer setting.
    await a.send(seq_edit(PAT, adds=[(0, 96, 2, 60), (96, 48, 2, 64, 90, 0, -40, 12), (192, 96, 5, 48, 70, 1)]))
    await a.send(pl_edit(adds=[(4 * BAR, 2 * BAR, PAT, TRACK, 96)]))
    await a.send(bytes([0x25, 31, 2, ID["cutoff"]]) + struct.pack("<HHHHH", BAR, 0, 1000, BAR, 60000))
    await a.send(setp(0, tempo=tempo_knob(133)))
    await a.send(setp(2, cutoff=0.4321, resonance=0.3, level=0.6))
    await a.send(song_msg(0x15, "dt nothing"))                    # a round trip: everything above is applied
    await notice(a, "dt nothing")
    _, made = http_get("/song.sng")

    await drain(b)
    await a.send(song_msg(0x13, "dt song"))
    level, text = await notice(a, "dt song")
    now, names = await song_list(b)
    check("Save: the song is saved under its name and every page hears", level == 0 and now == "dt song" and "dt song" in names, f"{text!r}, {now!r}, {names}")
    code, saved = http_get("/song.sng?name=dt%20song")
    check("the saved file is the song as it was (byte for byte)", code == 200 and saved == made, f"{len(saved)} / {len(made)} bytes")

    await drain(b)
    await a.send(song_msg(0x16))
    await recv_until(b, 0x80, 5)
    pats = await read_patterns(b)
    now, _ = await song_list(b)
    _, empty = http_get("/song.sng")
    check("New: the other page is sent an empty song, the name is cleared", all(not n for _, n in pats.values()) and now == "", now)
    check("New keeps the sounds (the settings part is unchanged)", empty[-200:] == made[-200:])

    await drain(a)
    await drain(b)
    await a.send(song_msg(0x14, "dt song"))
    await recv_until(b, 0x80, 5)
    states = [state_of(await recv_until(b, 0x81)) for _ in range(CHANNELS)]
    pats = await read_patterns(b)
    level, text = await notice(a, "dt song")
    check("Load: the other page gets the song's notes and settings", len(pats[PAT][1]) == 3 and abs(states[2]["cutoff"] - 0.4321) < 2e-3 and
          abs(states[5]["tempo"] - tempo_knob(133)) < 2e-3, f"{len(pats[PAT][1])} notes, cutoff {states[2]['cutoff']}")
    check("Load says what it loaded", level == 0 and "Loaded" in text and "1 automations" in text, text)
    _, again = http_get("/song.sng")
    check("saved, loaded back: the same song, byte for byte (so it plays the same notes)", again == made)

    code, text = http_upload("/song.sng", "dt song2", made)
    _, names = await song_list(a)
    check("Upload: a song file is taken and listed", code == 200 and "dt song2" in names, f"HTTP {code} {text}")
    check("an uploaded song downloads the same", http_get("/song.sng?name=dt%20song2")[1] == made)
    code, text = http_upload("/song.sng", "dt song3", made[:-30])
    check("a song file cut short is refused", code == 400, f"HTTP {code} {text}")
    code, text = http_upload("/song.sng", "dt song3", b"MThd" + bytes(100))
    check("a file that is not a song is refused", code == 400, f"HTTP {code} {text}")
    code, text = http_upload("/song.sng", "bad/name", made)
    check("a bad name is refused", code == 400, f"HTTP {code} {text}")
    check("a song that is not there is 404", http_get("/song.sng?name=dt%20nothing")[0] == 404)

    for n in ("dt song", "dt song2"):
        await a.send(song_msg(0x15, n))
        await song_list(a)
    await asyncio.sleep(0.5)   # the "Deleted" notices can be this late on Wi-Fi
    await drain(a)
    await a.send(song_msg(0x14, "dt song"))
    level, text = await notice(a, "dt song")
    check("Delete: deleted songs are gone (loading one is refused)", level == 1, text)


async def patch_checks(a):
    print("Patch files")
    await drain(a)
    await a.send(bytes([0x10, 3]) + b"dt patch")                    # save channel 4's patch
    await recv_until(a, 0x82, 5)
    code, text = http_get("/patch.txt?name=dt%20patch")
    check("a saved patch downloads as text", code == 200 and text.startswith(b"synth patch"), f"HTTP {code}, {len(text)} bytes")
    code, msg = http_upload("/patch.txt", "dt patch2", text, "dt.txt")
    names = (await recv_until(a, 0x82, 5))[1:].decode().split("\n")
    check("an uploaded patch is listed and downloads the same", code == 200 and "dt patch2" in names and http_get("/patch.txt?name=dt%20patch2")[1] == text, f"HTTP {code} {msg}")
    code, msg = http_upload("/patch.txt", "dt patch3", b"hello", "x.txt")
    check("a file that is not a patch is refused", code == 400, f"HTTP {code} {msg}")
    for n in (b"dt patch", b"dt patch2"):
        await a.send(bytes([0x12, 0]) + n)
        await recv_until(a, 0x82, 5)
