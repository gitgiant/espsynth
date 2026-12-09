// The one list of every synth parameter. No include guard: it is included several times
// with different definitions of P(), M() and G(). tools/build.py also reads it to build the
// web page, so keep one parameter per line in exactly this form:
//
//   P(id, "Label", "Group", default, CURVE, lo, hi, "unit", SMOOTH|STEP, midiCC)
//
// P: part of a channel's patch (each of the 8 channels has its own; saved in patch files).
// M: a channel's mixer strip (each channel has its own; not part of a patch).
// G: global, one value for the whole synth (shared effects and master).
//
// LIN / EXP: the stored value is a 0..1 knob position; lo..hi is the real range it maps to.
// ENUM:      the stored value is a whole number 0..hi; "unit" lists the choices, split by |.
// SMOOTH parameters glide over about 10 ms when changed; STEP parameters jump.
// midiCC is the MIDI controller number that moves it, or -1.
// The order here is the wire order: add new parameters anywhere, because saved patches
// use the id names, not the numbers.

P(wave,         "Wave",      "Tone",     2,     ENUM, 0,     3,     "Sine|Triangle|Saw|Square", STEP,   -1)
P(detune,       "Detune",    "Tone",     0.25f, LIN,  0,     30,    "ct",                       SMOOTH, -1)
P(attack,       "Attack",    "Envelope", 0.15f, EXP,  0.002f, 2,    "s",                        STEP,   73)
P(decay,        "Decay",     "Envelope", 0.4f,  EXP,  0.01f, 2,     "s",                        STEP,   -1)
P(sustain,      "Sustain",   "Envelope", 0.7f,  LIN,  0,     100,   "%",                        STEP,   -1)
P(release,      "Release",   "Envelope", 0.45f, EXP,  0.01f, 3,     "s",                        STEP,   72)
P(filterType,   "Type",      "Filter",   0,     ENUM, 0,     3,     "LP 12|LP 24|Band|High",    STEP,   -1)
P(cutoff,       "Cutoff",    "Filter",   0.65f, EXP,  60,    16000, "Hz",                       SMOOTH, 74)
P(resonance,    "Resonance", "Filter",   0.3f,  LIN,  0,     100,   "%",                        SMOOTH, 71)
P(keyTrack,     "Key track", "Filter",   0,     LIN,  0,     100,   "%",                        STEP,   -1)
P(filterEnv,    "Amount",    "Filter envelope", 0.5f, LIN, -100, 100, "%",                      SMOOTH, -1)
P(fAttack,      "Attack",    "Filter envelope", 0,    EXP, 0.002f, 2, "s",                      STEP,   -1)
P(fDecay,       "Decay",     "Filter envelope", 0.4f, EXP, 0.01f, 2,  "s",                      STEP,   -1)
P(fSustain,     "Sustain",   "Filter envelope", 0.5f, LIN, 0,   100,  "%",                      STEP,   -1)
P(fRelease,     "Release",   "Filter envelope", 0.45f, EXP, 0.01f, 3, "s",                      STEP,   -1)
M(level,        "Level",     "Mixer",    0.8f,  LIN,  0,     125,   "%",                        SMOOTH,  7)
M(pan,          "Pan",       "Mixer",    0.5f,  LIN,  -100,  100,   "pan",                      SMOOTH, 10)
M(mute,         "Mute",      "Mixer",    0,     ENUM, 0,     1,     "Off|On",                   STEP,   -1)
M(solo,         "Solo",      "Mixer",    0,     ENUM, 0,     1,     "Off|On",                   STEP,   -1)
M(echoSend,     "Echo",      "Mixer",    0.2f,  LIN,  0,     100,   "%",                        SMOOTH, 94)
M(reverbSend,   "Reverb",    "Mixer",    0.25f, LIN,  0,     100,   "%",                        SMOOTH, 91)
G(echoTime,     "Time",      "Echo",     0.45f, EXP,  0.06f, 0.74f, "s",                        STEP,   -1)
G(echoFeedback, "Feedback",  "Echo",     0.35f, LIN,  0,     100,   "%",                        SMOOTH, -1)
G(reverbSize,   "Size",      "Reverb",   0.6f,  LIN,  0,     100,   "%",                        SMOOTH, -1)
G(reverbDamp,   "Damping",   "Reverb",   0.5f,  LIN,  0,     100,   "%",                        SMOOTH, -1)
G(volume,       "Volume",    "Master",   0.6f,  LIN,  0,     100,   "%",                        SMOOTH, -1)
