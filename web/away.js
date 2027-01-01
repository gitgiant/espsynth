// away.js: the Setup card "Away from home" (newbuild.h): a second Wi-Fi network, such as a phone's hotspot, and on the
// e-ink synth its newest firmware, which it fetches itself. The board never tells the password.
{
  const box = $("setup").appendChild(card("Away from home")), now = el("div", "note"), eink = el("div", "einkOnly");
  const input = (type, hint) => { const i = el("input"); i.type = type; i.placeholder = hint; i.autocomplete = "off"; i.autocapitalize = "none"; i.spellcheck = false; return i; };
  const button = (text, press) => { const b = el("button"); b.textContent = text; b.onclick = press; return b; };
  const net = input("text", "iPhone's name"), pass = input("password", "8 letters or more");
  const look = async () => {
    try {
      const a = await (await fetch("/away", {cache: "no-store"})).json();
      if (document.activeElement !== net && !net.dataset.typed) net.value = a.net;
      now.textContent = (a.on ? "On " + a.on + ". " : "") + (a.net ? "Also joins " + a.net + "." : "No second network yet.");
      if (a.build) version.textContent = `Runs ${a.build}. ${a.said}`;
    } catch (e) {}
  };
  const put = async what => {
    try {
      const r = await fetch("/away", {method: "POST", body: new URLSearchParams(what)});
      if (!r.ok) { now.textContent = await r.text(); return false; }
    } catch (e) { now.textContent = "The synth did not answer"; return false; }
    look();
    return true;
  };
  net.oninput = () => { net.dataset.typed = 1; };
  const version = el("div", "note");
  box.append(now, field("Hotspot", net), field("Password", pass),
    button("Save hotspot", async () => { if (await put({net: net.value.trim(), pass: pass.value})) { pass.value = ""; delete net.dataset.typed; } }),
    el("div", "note", "On an iPhone: Settings, Personal Hotspot, Maximize Compatibility on, and stay on that screen while the synth starts."), eink);
  eink.append(button("Update now", () => put({get: 1})), version);
  // Files from this phone or computer: samples onto the card (a .tar keeps its folders), songs into the song list.
  const sent = el("div", "note"), encode = encodeURIComponent, wait = ms => new Promise(done => setTimeout(done, ms));
  const untar = async file => {
    const d = new Uint8Array(await file.arrayBuffer()), text = (at, n) => new TextDecoder().decode(d.subarray(at, at + n)).split("\0")[0], out = [];
    for (let at = 0; at + 512 <= d.length && d[at];) {
      const size = parseInt(text(at + 124, 12), 8) || 0, name = (text(at + 345, 155) + "/" + text(at, 100)).replace(/^[./]+/, "");
      if (text(at + 156, 1) === "0" && !/(^|\/)\._/.test(name)) out.push(new File([d.subarray(at + 512, at + 512 + size)], name));
      at += 512 + Math.ceil(size / 512) * 512;
    }
    return out;
  };
  const sample = async f => {                    // "" when it is on the card, or why not
    const url = "/card.put?path=" + encode("/samples/" + (f.name.includes("/") ? "" : "From phone/") + f.name);
    for (let n = 0, taken = false; n < 600; n++, await wait(taken ? 100 : 1000)) {
      const form = new FormData();
      form.append("file", f, "a.wav");
      const r = await fetch(url, taken ? {cache: "no-store"} : {method: "POST", body: form});
      if (r.status === 200) return "";
      if (r.status === 202) taken = true;
      else if (r.status !== 503) return await r.text();
    }
    return "The card did not answer";
  };
  const songFile = async f => {
    const name = nameFrom(f.name.split("/").pop());
    if ([...$("songList").options].some(o => o.value === name)) return "there is a song of that name";
    await upload("/song.sng?name=" + encode(name), f);
    return "";
  };
  eink.append(button("Add samples or songs", () => {
    const pick = el("input");
    pick.type = "file"; pick.multiple = true;
    pick.onchange = async () => {
      const files = [], bad = [];
      for (const f of pick.files) files.push(...(/\.tar$/i.test(f.name) ? await untar(f) : [f]));
      for (const [i, f] of files.entries()) {
        sent.textContent = `Sending ${i + 1} of ${files.length}: ${f.name}. Keep this page open.`;
        let why;
        try { why = /\.wav$/i.test(f.name) ? await sample(f) : /\.sng$/i.test(f.name) ? await songFile(f) : "not a .wav, .sng or .tar"; }
        catch (e) { why = e.message; }
        if (why) bad.push(`${f.name}: ${why}`);
      }
      sent.textContent = `${files.length - bad.length} of ${files.length} are on the synth. ` + bad.join(". ");
    };
    pick.click();
  }), sent);
  setInterval(() => { if (!document.hidden && box.offsetParent) look(); }, 3000);
}
