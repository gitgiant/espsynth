// The one list of every synth parameter. No include guard: it is included several times
// with different definitions of P(). tools/build.py also reads it to build the web page,
// so keep one parameter per line in exactly this form:
//
//   P(id, "Label", "Group", default, CURVE, lo, hi, "unit", SMOOTH|STEP, midiCC)
//
// LIN / EXP: the stored value is a 0..1 knob position; lo..hi is the real range it maps to.
// ENUM:      the stored value is a whole number 0..hi; "unit" lists the choices, split by |.
// SMOOTH parameters glide over about 10 ms when changed; STEP parameters jump.
// midiCC is the MIDI controller number that moves it, or -1.
// The order here is the wire order: add new parameters at the end of their group freely,
// because saved patches use the id names, not the numbers.

P(wave,         "Wave",      "Tone",     2,     ENUM, 0,     3,     "Sine|Triangle|Saw|Square", STEP,   -1)
P(detune,       "Detune",    "Tone",     0.25f, LIN,  0,     30,    "ct",                       SMOOTH, -1)
P(volume,       "Volume",    "Tone",     0.6f,  LIN,  0,     100,   "%",                        SMOOTH,  7)
P(attack,       "Attack",    "Envelope", 0.15f, EXP,  0.002f, 2,    "s",                        STEP,   73)
P(decay,        "Decay",     "Envelope", 0.4f,  EXP,  0.01f, 2,     "s",                        STEP,   -1)
P(sustain,      "Sustain",   "Envelope", 0.7f,  LIN,  0,     100,   "%",                        STEP,   -1)
P(release,      "Release",   "Envelope", 0.45f, EXP,  0.01f, 3,     "s",                        STEP,   72)
P(cutoff,       "Cutoff",    "Filter",   0.65f, EXP,  60,    16000, "Hz",                       SMOOTH, 74)
P(resonance,    "Resonance", "Filter",   0.3f,  LIN,  0,     100,   "%",                        SMOOTH, 71)
P(echoMix,      "Mix",       "Echo",     0.2f,  LIN,  0,     100,   "%",                        SMOOTH, 94)
P(echoTime,     "Time",      "Echo",     0.45f, EXP,  0.06f, 0.74f, "s",                        STEP,   -1)
P(echoFeedback, "Feedback",  "Echo",     0.35f, LIN,  0,     100,   "%",                        SMOOTH, -1)
P(reverbMix,    "Mix",       "Reverb",   0.25f, LIN,  0,     100,   "%",                        SMOOTH, 91)
P(reverbSize,   "Size",      "Reverb",   0.6f,  LIN,  0,     100,   "%",                        SMOOTH, -1)
P(reverbDamp,   "Damping",   "Reverb",   0.5f,  LIN,  0,     100,   "%",                        SMOOTH, -1)
