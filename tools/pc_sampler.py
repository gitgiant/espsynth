"""The page check's Sampler box (phase 3d). Part of tools/page_check.py (run that).

On channel 8 and sample slot 16: the Mode shows the Sampler's boxes, a WAV file made in the page goes
up through the box's own Upload button (the file dialog and the question are answered by the check),
the slot list, the outline and the facts line follow, and Clear empties the slot again."""
import asyncio

# Half a second of a 440 Hz sine as a 16-bit mono WAV file, made in the page.
MAKE_WAV = """(() => { const n = 22050, b = new ArrayBuffer(44 + 2 * n), d = new DataView(b);
  const s = (o, t) => [...t].forEach((c, i) => d.setUint8(o + i, c.charCodeAt(0)));
  s(0, 'RIFF'); d.setUint32(4, 36 + 2 * n, true); s(8, 'WAVEfmt '); d.setUint32(16, 16, true); d.setUint16(20, 1, true);
  d.setUint16(22, 1, true); d.setUint32(24, 44100, true); d.setUint32(28, 88200, true); d.setUint16(32, 2, true);
  d.setUint16(34, 16, true); s(36, 'data'); d.setUint32(40, 2 * n, true);
  for (let i = 0; i < n; i++) d.setInt16(44 + 2 * i, Math.round(16000 * Math.sin(2 * Math.PI * 440 * i / 44100)), true);
  return new File([b], 'pc sine.wav', {type: 'audio/wav'}); })()"""


# One 2048-sample cycle of a saw as a 16-bit mono WAV file, made in the page.
MAKE_TABLE = MAKE_WAV.replace("n = 22050", "n = 2048").replace(
    "Math.round(16000 * Math.sin(2 * Math.PI * 440 * i / 44100))", "Math.round(16000 * (2 * i / n - 1))").replace(
    "'pc sine.wav'", "'pc saw.wav'")


async def wavetable_import(tab, check):
    """The Wavetable box: with a built-in table picked, Import goes to the first empty User table and
    selects it; the list names it; Clear empties it. Skipped if User 1-4 are all taken (the user's)."""
    print("Wavetable box: Import WAV and Clear (channel 8)")
    await tab.js("setParam(7, ID.mode, 3); setParam(7, ID.wtTable, 0)")
    await asyncio.sleep(0.3)
    u = await tab.js("[0, 1, 2, 3].findIndex(i => !tableNames[i])")
    if u < 0:
        print("  (skipped: every User table holds a file)")
        return
    label = await tab.js("wtImport.textContent")
    check(f"Import offers the first empty table (User {u + 1})", label == f"Import WAV into User {u + 1}…", label)
    check("Clear is off for a built-in table", await tab.js("wtClear.disabled"))
    await tab.js(f"window._file = {MAKE_TABLE}")
    await tab.js("wtImport.click()")
    ok = await tab.wait(f"tableNames[{u}] === 'pc saw' && Math.round(state[7][ID.wtTable]) === USER0 + {u}", 15)
    check("Import puts the file in the table and selects it", ok)
    opt = await tab.js(f"wtSelect.options[USER0 + {u}].textContent")
    check("the Table list names it", opt == f"User {u + 1}: pc saw", opt)
    check("Clear is offered", await tab.js("!wtClear.disabled"))
    await tab.shot("wide_wavetable")
    await tab.js("wtClear.click()")
    ok = await tab.wait(f"!tableNames[{u}] && wtSelect.options[USER0 + {u}].textContent === 'User {u + 1}: (empty)'", 10)
    check("Clear empties the table", ok)


async def sampler_box(tab, check):
    print("Sampler box (channel 8, slot 16)")
    await tab.js("selectChannel(7)")
    await tab.js("openWin('Synth')")
    await tab.js("setParam(7, ID.mode, 4); setParam(7, ID.smpSlot, 15)")
    await asyncio.sleep(0.3)
    got = await tab.js("[...document.querySelectorAll('#sound .card')].filter(f => f.offsetParent).map(f => f.firstChild.textContent).join()")
    check("Mode Sampler: its boxes show", got == "Voice,Sampler,Envelopes,Movement,Tuning,Filter,LFOs", got)
    keys = await tab.js("[...patchBoxes['Sampler'].querySelectorAll('output')].map(o => o.textContent).join()")
    check("Root key shows as a note name (C4)", "C4" in keys, keys)
    await tab.js(f"window._file = {MAKE_WAV}; window._pick = pickFile; pickFile = (a, then) => then(window._file); window.confirm = () => true")
    await tab.js("smpUp.click()")
    ok = await tab.wait("samples[15]?.name === 'pc sine'", 15)
    check("Upload WAV puts the file in the slot, and the page hears of it", ok)
    opt = await tab.js("smpSelect.options[15].textContent")
    check("the slot list names it", opt == "16: pc sine", opt)
    info = await tab.js("smpInfo.textContent")
    check("the facts line gives its length and rate", info.startswith("0.50 s at 44.1 kHz"), info)
    drawn = await tab.wait("(c => { const d = c.getContext('2d').getImageData(0, 0, c.width, c.height).data; let n = 0; for (let i = 3; i < d.length; i += 4) n += d[i] > 0; return n > c.width * 4; })(smpView)", 5)
    check("its outline is drawn", drawn)
    await tab.js("setParam(7, ID.smpStart, 0.25); setParam(7, ID.smpLoop, 1); setParam(7, ID.smpLoopAt, 0.5)")
    await asyncio.sleep(0.3)
    await tab.shot("wide_sampler")
    check("Download and Clear are offered", await tab.js("!smpDown.disabled && !smpClear.disabled"))
    await tab.js("smpClear.click()")
    ok = await tab.wait("!samples[15] && smpSelect.options[15].textContent === '16: (empty)'", 10)
    check("Clear empties the slot", ok, await tab.js("smpInfo.textContent"))
    await wavetable_import(tab, check)
    await tab.js("pickFile = window._pick")
    await tab.js("PARAMS.forEach((p, id) => { if (p.scope === 'P') setParam(7, id, p.def); })")
    await asyncio.sleep(0.5)
    await tab.js("selectChannel(0)")
