// away.js: the Setup card "Away from home" (newbuild.h): a second Wi-Fi network, such as a phone's hotspot, and on the
// e-ink synth the GitHub key by which it fetches its newest firmware itself. The board never tells the password or the key.
{
  const KEY_FORM = "https://github.com/settings/personal-access-tokens/new?name=e-ink+synth&description=Reads+the+synth%27s+builds&expires_in=366&contents=read";
  const box = $("setup").appendChild(card("Away from home")), now = el("div", "note"), eink = el("div", "einkOnly");
  const input = (type, hint) => { const i = el("input"); i.type = type; i.placeholder = hint; i.autocomplete = "off"; i.autocapitalize = "none"; i.spellcheck = false; return i; };
  const button = (text, press) => { const b = el("button"); b.textContent = text; b.onclick = press; return b; };
  const net = input("text", "iPhone's name"), pass = input("password", "8 letters or more"), key = input("password", "github_pat_...");
  const look = async () => {
    try {
      const a = await (await fetch("/away", {cache: "no-store"})).json();
      if (document.activeElement !== net && !net.dataset.typed) net.value = a.net;
      now.textContent = (a.on ? "On " + a.on + ". " : "") + (a.net ? "Also joins " + a.net + "." : "No second network yet.");
      if (a.build) version.textContent = `Runs ${a.build}. ${a.key ? "" : "No GitHub key yet. "}${a.said}`;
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
  const version = el("div", "note"), help = el("div", "note");
  help.innerHTML = `The synth fetches new firmware from the private espsynth-builds repo with a key that can only read it. <a href="${KEY_FORM}" target="_blank" rel="noopener">Make the key</a>: choose "Only select repositories", espsynth-builds, then Generate, and paste it here.`;
  box.append(now, field("Hotspot", net), field("Password", pass),
    button("Save hotspot", async () => { if (await put({net: net.value.trim(), pass: pass.value})) { pass.value = ""; delete net.dataset.typed; } }),
    el("div", "note", "On an iPhone: Settings, Personal Hotspot, Maximize Compatibility on, and stay on that screen while the synth starts."), eink);
  eink.append(help, field("GitHub key", key), button("Save key", async () => { if (key.value.trim() && await put({key: key.value})) key.value = ""; }),
    button("Update now", () => put({get: 1})), version);
  setInterval(() => { if (!document.hidden && box.offsetParent) look(); }, 3000);
}
