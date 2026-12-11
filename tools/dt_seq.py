"""The device test's sequencer and playlist checks and the --seq-soak / --song-soak runs. Part of tools/device_test.py (run that)."""
from dt_common import *


async def sequencer_checks(a, b, before):
    print("Sequencer (pattern 16, channel 8, silent patch)")
    c = await websockets.connect(f"ws://{HOST}:81/", max_queue=None)
    pats = await read_patterns(c)
    await c.close()
    check("a new page gets all 16 patterns", len(pats) == 16 and all(length % BAR == 0 for length, _ in pats.values()),
          f"{sum(len(n) for _, n in pats.values())} notes in all")
    was_len, was_notes = pats[PAT]
    tempo_was = before[0]["tempo"]
    pattern_was = (await head_now(a))["pattern"]
    ch = 7
    await a.send(setp(ch, **{**DRY, "release": 0, "decay": 0.5, "sustain": 1, "mute": 0, "solo": 0}))
    # Start from an empty pattern 16, one bar long.
    await a.send(seq_edit(PAT, deletes=[(n[0], n[2], n[3]) for n in was_notes]))
    await a.send(bytes([0x21, PAT, 1]))
    await asyncio.sleep(0.3)   # their echoes to b can take over 100 ms on Wi-Fi; drain only waits 20 ms for each
    await drain(b)
    # Four quarter notes, A4 C5 E5 A5.
    four = [(i * TPQ, TPQ - 8, ch, k) for i, k in enumerate((69, 72, 76, 81))]
    msg = seq_edit(PAT, adds=four)
    await a.send(msg)
    got = await recv_until(b, 0x20)
    check("an edit reaches the other page as it was sent", got == msg)
    await a.send(bytes([0x21, PAT, 2]))
    got = await recv_until(b, 0x21)
    check("a length change reaches the other page", got[1:3] == bytes([PAT, 2]))
    c = await websockets.connect(f"ws://{HOST}:81/", max_queue=None)
    pats = await read_patterns(c)
    await c.close()
    check("a new page gets the edited pattern", pats[PAT][0] == 2 * BAR and sorted(n[:4] for n in pats[PAT][1]) == sorted(four), str(pats[PAT]))

    # Play it at 150 bpm (a beat is 0.4 s).
    bpm = 150
    await a.send(setp(0, tempo=tempo_knob(bpm)))
    await asyncio.sleep(0.1)
    await a.send(bytes([0x22, 1, PAT]))
    t0 = asyncio.get_event_loop().time()
    await asyncio.sleep(0.2)
    h = await head_now(a)
    check("play: the board says it plays pattern 16", h["on"] == 1 and h["pattern"] == PAT, str(h))
    # A snapshot inside the second beat hears C5.
    while (await head_now(a))["tick"] % (2 * BAR) > TPQ + 20:
        await asyncio.sleep(0.05)
    while not TPQ + 5 < (h := await head_now(a))["tick"] < TPQ + 35:   # the meter comes every 24 ticks
        await asyncio.sleep(0.01)
    await a.send(bytes([6]))
    m = await recv_until(a, 0x91, 5)
    x = np.frombuffer(m[3:], dtype="<i2").astype(float) / 30000
    f = peaks(x, RATE)
    check("the second beat sounds C5", len(f) >= 1 and abs(f[0][0] - 523.25) < 3, f"{[round(p[0], 1) for p in f[:3]]} Hz")
    await asyncio.sleep(3)
    h = await head_now(a)
    wall = asyncio.get_event_loop().time() - t0
    want = h["samples"] * bpm * TPQ / 60 / RATE
    check("its clock: ticks played match samples played", abs(h["ticks"] - want) < 1.01, f"{h['ticks']} ticks against {want:.2f}")
    check("the position in the pattern agrees with the ticks played", abs((h["ticks"] % (2 * BAR)) - h["tick"]) < 1.01, f"{h['tick']:.2f}")
    check("its samples keep time with this PC", abs(h["samples"] / RATE - wall) < 0.35, f"{h['samples'] / RATE:.2f} s against {wall:.2f} s")
    loops = h["ticks"] // (2 * BAR)
    played = 4 * loops + sum(1 for n in four if n[0] <= h["ticks"] % (2 * BAR))
    check("every note was played, once", abs(h["notes"] - played) <= 1, f"{h['notes']} notes, want {played}")

    # Edits while it plays: move every note half a beat later, then make them all longer than the
    # pattern (each is cut at the end); then stop. Nothing must be left sounding.
    moved = [(st + 48, ln, c_, k) for st, ln, c_, k in four]
    await a.send(seq_edit(PAT, adds=moved, deletes=[(st, c_, k) for st, _, c_, k in four]))
    await asyncio.sleep(1.5)
    await a.send(seq_edit(PAT, adds=[(st, 3000, c_, k) for st, _, c_, k in moved]))
    await asyncio.sleep(1.5)
    while not BAR + 50 < (await head_now(a))["tick"] < 2 * BAR - 150:   # in the second bar all four sound
        await asyncio.sleep(0.05)
    v = await voices_now(a)
    check("long notes overlap while playing", v == 4, f"{v} voices")
    await a.send(bytes([0x22, 0, PAT]))
    await asyncio.sleep(0.3)
    h = await head_now(a)
    check("stop: the board says it stopped", h["on"] == 0)
    check("stop: nothing is left sounding", await voices_now(a) == 0)

    # A user's own note is not cut by Stop.
    await a.send(bytes([0x22, 1, PAT]))
    await asyncio.sleep(0.5)
    await a.send(bytes([1, 6, 60, 100]))
    await asyncio.sleep(0.2)
    await a.send(bytes([0x22, 0, PAT]))
    await asyncio.sleep(0.3)
    check("stop leaves a note played by hand alone", await voices_now(a) == 1)
    await a.send(bytes([2, 6, 60]))

    # Phase 2b. A note's slide flag, pan and fine pitch reach a new page; then on the board a slide
    # note bends A4 to A5 in bar 1, and C5 with a fine pitch of +50 cents plays in bar 2.
    await a.send(seq_edit(PAT, deletes=[(st, c_, k) for st, _, c_, k in moved]))
    lane = [(0, BAR - 8, ch, 69), (TPQ, TPQ, ch, 81, 100, 1, -40, 0), (BAR, BAR - 8, ch, 72, 90, 0, 30, 50)]
    await a.send(seq_edit(PAT, adds=lane))
    c = await websockets.connect(f"ws://{HOST}:81/", max_queue=None)
    pats = await read_patterns(c)
    await c.close()
    got = sorted(pats[PAT][1])
    check("a new page gets each note's slide flag, pan and fine pitch", got == sorted((*n, 100, 0, 0, 0)[:8] for n in lane), str(got))

    async def snap_at(lo, hi):
        while lo - 60 < (await head_now(a))["tick"] < hi:
            await asyncio.sleep(0.05)
        while not lo < (await head_now(a))["tick"] < hi:
            await asyncio.sleep(0.01)
        await a.send(bytes([6]))
        m = await recv_until(a, 0x91, 5)
        return peaks(np.frombuffer(m[3:], dtype="<i2").astype(float) / 30000, RATE)

    await a.send(bytes([0x22, 1, PAT]))
    f = await snap_at(220, 260)
    check("a slide note bends A4 up to A5", len(f) >= 1 and abs(f[0][0] - 880) < 4, f"{[round(p[0], 1) for p in f[:3]]} Hz")
    f = await snap_at(BAR + 100, BAR + 140)
    want = 523.25 * 2 ** (50 / 1200)
    check("a note's fine pitch is played (C5 + 50 cents)", len(f) >= 1 and abs(f[0][0] - want) < 2.5, f"{[round(p[0], 1) for p in f[:3]]} Hz, want {want:.1f}")
    h = await head_now(a)
    await a.send(bytes([0x22, 0, PAT]))
    check("a slide note starts no voice", h["notes"] <= 2 * (h["ticks"] // (2 * BAR) + 1), f"{h['notes']} notes in {h['ticks'] / (2 * BAR):.1f} loops")
    await asyncio.sleep(0.3)
    await a.send(seq_edit(PAT, deletes=[(n_[0], n_[2], n_[3]) for n_ in lane]))
    # Mono: two keys held on the channel share one voice.
    await a.send(setp(ch, play=1))
    await asyncio.sleep(0.1)
    await a.send(bytes([1, ch, 60, 100]))
    await a.send(bytes([1, ch, 64, 100]))
    await asyncio.sleep(0.2)
    v = await voices_now(a)
    await a.send(bytes([2, ch, 64]))
    await a.send(bytes([2, ch, 60]))
    await a.send(setp(ch, play=0))
    check("Mono: two keys held, one voice", v == 1, f"{v} voices")
    await asyncio.sleep(0.3)

    # A full pattern: the board refuses the edit that goes past 2048 notes and sends the pattern back.
    await drain(a)
    many = [(i % 1024 * 12, 6, ch, 20 + i // 1024) for i in range(2100)]
    await a.send(seq_edit(PAT, adds=many[:1050]))
    await a.send(seq_edit(PAT, adds=many[1050:]))
    n = await recv_until(a, 0x83, 5)
    check("an edit past 2048 notes is refused", n[1] == 1 and b"full" in n[2:], n[2:].decode())
    m = await recv_until(a, 0x84, 5)
    check("... and the pattern comes back as it is", m[1] == PAT and m[4] & 1)

    # Put pattern 16 and the tempo back.
    c = await websockets.connect(f"ws://{HOST}:81/", max_queue=None)
    now = (await read_patterns(c))[PAT][1]
    await c.close()
    for i in range(0, len(now), 1000):
        await a.send(seq_edit(PAT, deletes=[(n_[0], n_[2], n_[3]) for n_ in now[i:i + 1000]]))
    await a.send(seq_edit(PAT, adds=[n_[:5] for n_ in was_notes]))
    await a.send(bytes([0x21, PAT, was_len // BAR]))
    await a.send(bytes([0x22, 2, pattern_was]))
    await a.send(setp(0, tempo=tempo_was))
    await a.send(setp(ch, **before[ch]))


async def playlist_checks(a, b, before):
    print("Playlist (track 16, pattern 16, channel 8, silent patch; the other tracks muted while it plays)")
    mute_was, clips_was = await new_page_playlist()
    check("a new page gets the playlist", True, f"{len(clips_was)} clips, muted tracks {mute_was:#06x}")
    ch = 7
    c = await websockets.connect(f"ws://{HOST}:81/", max_queue=None)
    was_len, was_notes = (await read_patterns(c))[PAT]
    await c.close()
    pattern_was = (await head_now(a))["pattern"]
    await a.send(setp(ch, **{**DRY, "release": 0, "decay": 0.5, "sustain": 1, "mute": 0, "solo": 0}))
    await a.send(seq_edit(PAT, deletes=[(n[0], n[2], n[3]) for n in was_notes]))
    await a.send(bytes([0x21, PAT, 1]))
    four = [(i * TPQ, TPQ - 8, ch, k) for i, k in enumerate((69, 72, 76, 81))]
    await a.send(seq_edit(PAT, adds=four))
    # Our clip goes after everything already in the song: 4 bars of the 1-bar pattern.
    S = -(-max([cl[0] + cl[1] for cl in clips_was] + [0]) // BAR) * BAR
    await drain(b)
    msg = pl_edit(adds=[(S, 4 * BAR, PAT)])
    await a.send(msg)
    got = await recv_until(b, 0x23)
    check("a clip edit reaches the other page as it was sent", got == msg)
    await a.send(mute_msg(0xFFFF & ~(1 << TRACK)))
    got = await recv_until(b, 0x24)
    check("track mutes reach the other page", got == mute_msg(0xFFFF & ~(1 << TRACK)))
    mute, clips = await new_page_playlist()
    check("a new page gets the new clip and the mutes", (S, 4 * BAR, 0, TRACK, 0, PAT, 0) in clips and mute == 0xFFFF & ~(1 << TRACK))

    bpm = 150
    await a.send(setp(0, tempo=tempo_knob(bpm)))
    await asyncio.sleep(0.1)
    await a.send(song_play(S))
    t0 = asyncio.get_event_loop().time()
    await asyncio.sleep(0.3)
    h = await head_now(a)
    check("Song play: the board says it plays the song, from the clip", h["on"] == 1 and h["song"] == 1 and S <= h["tick"] < S + BAR, str(h))
    # Inside the second beat of the clip's second bar (the pattern repeated) C5 sounds.
    lo, hi = S + BAR + TPQ + 5, S + BAR + TPQ + 35
    while not lo < (h := await head_now(a))["tick"] < hi:
        await asyncio.sleep(0.01)
    await a.send(bytes([6]))
    m = await recv_until(a, 0x91, 5)
    f = peaks(np.frombuffer(m[3:], dtype="<i2").astype(float) / 30000, RATE)
    check("the pattern repeats in its clip: bar 2, beat 2 sounds C5", len(f) >= 1 and abs(f[0][0] - 523.25) < 3, f"{[round(p[0], 1) for p in f[:3]]} Hz")
    await asyncio.sleep(1.5)
    h = await head_now(a)
    want = h["samples"] * bpm * TPQ / 60 / RATE
    check("Song mode clock: ticks played match samples played", abs(h["ticks"] - want) < 1.01, f"{h['ticks']} ticks against {want:.2f}")
    check("the position in the song agrees with the ticks played", abs(S + h["ticks"] - h["tick"]) < 1.01, f"{h['tick']:.2f}")
    played = h["ticks"] // TPQ + 1
    check("every note of the clip was played, once", abs(h["notes"] - played) <= 1, f"{h['notes']} notes, want {played}")
    # Muting the clip's track while it plays: nothing more starts.
    await a.send(mute_msg(0xFFFF))
    await asyncio.sleep(0.2)
    n0 = (await head_now(a))["notes"]
    await asyncio.sleep(1.0)
    n1 = (await head_now(a))["notes"]
    check("muting the track stops its notes", n1 == n0, f"{n1 - n0} notes started while muted")
    await a.send(bytes([0x22, 0, PAT]))
    await asyncio.sleep(0.3)
    check("stop: nothing is left sounding", await voices_now(a) == 0)

    # A full playlist is refused, and the board sends it back.
    await drain(a)
    await a.send(pl_edit(adds=[(S + BAR * (i // 16), BAR, PAT, i % 16) for i in range(4, 520)]))
    n = await recv_until(a, 0x83, 5)
    check("an edit past 512 clips is refused", n[1] == 1 and b"full" in n[2:], n[2:].decode())
    m = await recv_until(a, 0x85, 5)
    check("... and the playlist comes back as it is", m[1] & 1)

    # Put it all back.
    _, now = await new_page_playlist()
    gone = [(cl[3], cl[0]) for cl in now if (cl[3], cl[0]) not in {(o[3], o[0]) for o in clips_was}]
    await a.send(pl_edit(deletes=gone))
    await a.send(mute_msg(mute_was))
    mute, clips = await new_page_playlist()
    check("the playlist is put back as it was", sorted(clips) == sorted(clips_was) and mute == mute_was, f"{len(clips)} clips")
    await a.send(seq_edit(PAT, deletes=[(n[0], n[2], n[3]) for n in four]))
    await a.send(seq_edit(PAT, adds=[n_[:5] for n_ in was_notes]))
    await a.send(bytes([0x21, PAT, was_len // BAR]))
    await a.send(bytes([0x22, 2, pattern_was]))
    await a.send(setp(0, tempo=before[0]["tempo"]))
    await a.send(setp(ch, **before[ch]))


async def seq_soak(a, seconds, before, song=False):
    """Loops a two-bar pattern on four channels for `seconds`, moving a note every 5 s, and checks that
    the sequencer's clock and the samples it played agree to the tick, with no dropouts. With song, the
    pattern plays from four clips on track 16 (after the song's own clips, the other tracks muted), and
    every 5 s a clip moves instead."""
    if song:
        print(f"Song soak: four clips of a 2-bar pattern (4 channels) at 133 bpm for {seconds} s, a clip moved every 5 s")
    else:
        print(f"Sequencer soak: a 2-bar pattern on 4 channels at 133 bpm for {seconds} s, a note moved every 5 s")
    bpm = 133
    await a.send(setp(0, tempo=tempo_knob(bpm)))
    for ch in range(4):
        await a.send(setp(ch, **{**DRY, "release": 0.1, "decay": 0.3, "sustain": 0.3, "o1Wave": 2, "o2Level": 1, "o2Wave": 2, "o2Fine": 0.57, "mute": 0, "solo": 0}))
    notes = [(i * 48, 40, i % 4, 48 + (7 * i) % 24, 100) for i in range(16)]
    c = await websockets.connect(f"ws://{HOST}:81/", max_queue=None)
    old = (await read_patterns(c))[PAT]
    await c.close()
    await a.send(seq_edit(PAT, deletes=[(n[0], n[2], n[3]) for n in old[1]]))
    await a.send(bytes([0x21, PAT, 2]))
    await a.send(seq_edit(PAT, adds=notes))
    pattern_was = (await head_now(a))["pattern"]
    if song:
        mute_was, clips_was = await new_page_playlist()
        S = -(-max([cl[0] + cl[1] for cl in clips_was] + [0]) // BAR) * BAR
        slots = [S, S + 2 * BAR, S + 4 * BAR, S + 6 * BAR]
        await a.send(pl_edit(adds=[(st, 2 * BAR, PAT) for st in slots]))
        await a.send(mute_msg(0xFFFF & ~(1 << TRACK)))
    await drain(a)
    drops0 = meter(await recv_until(a, 0x90))["drop"]
    await a.send(song_play(S) if song else bytes([0x22, 1, PAT]))
    t0 = asyncio.get_event_loop().time()
    end = t0 + seconds
    edits, worst, cpus = 0, 0.0, []
    while asyncio.get_event_loop().time() < end:
        if song:                               # the second clip moves between bars 3 and 4 (the song stays 8 bars)
            old_st = slots[1]
            slots[1] = S + (3 if old_st == S + 2 * BAR else 2) * BAR
            await a.send(pl_edit(adds=[(slots[1], 2 * BAR, PAT)], deletes=[(TRACK, old_st)]))
        else:
            i = edits % len(notes)
            st, ln, ch, k, v = notes[i]
            new = ((st + 24) % (2 * BAR), ln, ch, k, v)
            await a.send(seq_edit(PAT, adds=[new], deletes=[(st, ch, k)]))
            notes[i] = new
        edits += 1
        for _ in range(50):
            m = await recv_until(a, 0x90, 3)
            cpus.append(meter(m)["cpu"])
            h = playhead(await recv_until(a, 0x92, 3))
            worst = max(worst, abs(h["ticks"] - h["samples"] * bpm * TPQ / 60 / RATE))
    h = await head_now(a)
    wall = asyncio.get_event_loop().time() - t0
    drops = meter(await recv_until(a, 0x90))["drop"] - drops0
    await a.send(bytes([0x22, 0, PAT]))
    expect = h["ticks"] * 16 / (2 * BAR)
    print(f"        {h['ticks']} ticks in {h['samples']} samples ({h['samples'] / RATE:.1f} s; this PC counted {wall:.1f} s), "
          f"{h['notes']} notes, {edits} edits, CPU average {sum(cpus) / len(cpus):.1f}%, dropouts {drops}")
    check("seq soak: ticks and samples agree all along", worst < 1.01, f"largest difference {worst:.2f} ticks")
    if song:   # four clips of 16 notes in a song of S + 8 bars (a moved clip can be cut short or played twice)
        expect = h["ticks"] * 64 / (S + 8 * BAR)
        check("seq soak: Song mode all along", h["song"] == 1)
        check("seq soak: about the notes the clips hold", abs(h["notes"] - expect) <= 8 * edits + 64, f"{h['notes']} against {expect:.0f}")
    else:
        check("seq soak: the notes played are the notes in the pattern", abs(h["notes"] - expect) <= edits + 1, f"{h['notes']} against {expect:.0f}")
    check("seq soak: the board's clock keeps time with this PC", abs(h["samples"] / RATE - wall) / wall < 0.002, f"{(h['samples'] / RATE / wall - 1) * 1e6:+.0f} ppm")
    check("seq soak: no dropouts", drops == 0, str(drops))
    await asyncio.sleep(0.5)
    if song:
        await a.send(pl_edit(deletes=[(TRACK, st) for st in slots]))
        await a.send(mute_msg(mute_was))
    await a.send(seq_edit(PAT, deletes=[(n[0], n[2], n[3]) for n in notes]))
    await a.send(seq_edit(PAT, adds=[n[:5] for n in old[1]]))
    await a.send(bytes([0x21, PAT, old[0] // BAR]))
    await a.send(bytes([0x22, 2, pattern_was]))
    await a.send(setp(0, tempo=before[0]["tempo"]))
    for ch in range(4):
        await a.send(setp(ch, **before[ch]))
