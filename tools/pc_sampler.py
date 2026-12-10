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


async def sampler_box(tab, check):
    print("Sampler box (channel 8, slot 16)")
    await tab.js("selectChannel(7)")
    await tab.js("pageButtons['Oscillators'].click()")
    await tab.js("setParam(7, ID.mode, 4); setParam(7, ID.smpSlot, 15)")
    await asyncio.sleep(0.3)
    got = await tab.js("[...pageEls['Oscillators'].children].filter(f => !f.hidden).map(f => f.firstChild.textContent).join()")
    check("Mode Sampler: Voice, Sampler and Tuning show", got == "Voice,Sampler,Tuning", got)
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
    await tab.js("pickFile = window._pick")
    await tab.js("PARAMS.forEach((p, id) => { if (p.scope === 'P') setParam(7, id, p.def); })")
    await asyncio.sleep(0.5)
    await tab.js("selectChannel(0)")
