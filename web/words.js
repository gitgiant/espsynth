// ---- the Words box (Mode: Voice) ----
// What the channel sings, a phrase a line; each note takes the next syllable (words.h on the board, MSG_WORDS in protocol.h).
const words = Array.from({length: CHANNELS}, () => ({text: "", state: 0, syllables: 0}));
const wordsBox = patchBoxes["Words"], wordsArea = el("textarea"), wordsNote = el("div", "note");
wordsArea.id = "words";
wordsArea.rows = 5;
wordsArea.maxLength = 1200;
wordsArea.placeholder = "Type what it sings, in English";
wordsBox.append(wordsArea, wordsNote);
let wordsTimer = 0, wordsCh = 0;
function wordsShow() {
  const w = words[CH];
  if (document.activeElement !== wordsArea || wordsCh !== CH) wordsArea.value = w.text;
  wordsCh = CH;
  wordsNote.classList.toggle("warn", w.state > 1);
  wordsNote.textContent = w.state === 1 ? "Learning the words" : w.state === 2 ? "This synth does not have the voice yet: python3 tools/voice/put.py puts it on" : w.state === 3 ? "That did not work. Change the words to try again."
    : `${w.text ? `${w.syllables} syllables, one a note.` : "Without words it sings la."} Notes played together share one.`;
}
function wordsPut(ch, text) {
  // Letters with accents lose them; the board leaves out what else is not plain.
  words[ch].text = text = text.normalize("NFD").replace(/[\u0300-\u036f]/g, "").slice(0, 1200);
  send(Uint8Array.of(MSG.WORDS, ch, ...new TextEncoder().encode(text)));
}
const wordsSend = () => { clearTimeout(wordsTimer); if (wordsTimer) wordsPut(wordsCh, wordsArea.value); wordsTimer = 0; };
wordsArea.oninput = () => { clearTimeout(wordsTimer); wordsTimer = setTimeout(wordsSend, 900); };
wordsArea.onblur = wordsSend;
wordsArea.addEventListener("keydown", e => e.stopPropagation());   // letters are not notes here
function wordsOnMessage(d) {
  const ch = d.getUint8(1);
  if (ch >= CHANNELS) return;
  words[ch] = {text: textFrom(d, 5), state: d.getUint8(2), syllables: d.getUint16(3, true)};
  if (ch === CH) wordsShow();
}
widgets[ID.mode].push({ch: null, show: () => { if (wordsTimer && wordsCh !== CH) wordsSend(); wordsShow(); }});   // also when another channel is picked
wordsShow();
