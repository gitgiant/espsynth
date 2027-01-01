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
  setInterval(() => { if (!document.hidden && box.offsetParent) look(); }, 3000);
}
