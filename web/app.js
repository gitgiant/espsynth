// The synth's page. PARAMS (the parameter table) is put in front of this file by
// tools/build.py, straight from src/engine/param_list.h. Messages mirror protocol.h.
// The page's script is this file, then the others in web/ in the order that tools/build.py lists: windows.js (the windows
// and the side list), the piano roll (roll*.js), the playlist (playlist*.js, auto.js), files, sampler, drum kit, MIDI mappings,
// browser output, pins, k0.js and extras.js (the numpad, scales, chords, the e-ink board), rack.js (the channels and the
// sound browser), claude.js, then start.js. Function declarations are shared by all of them from the start; consts are not.
const PROTOCOL = 31;
const MSG = {NOTE_ON:1, NOTE_OFF:2, PARAMS:3, BEND:4, PANIC:5, SCOPE:6, LISTEN:8, AUDIO:0x97, PATCH_SAVE:0x10, PATCH_LOAD:0x11, PATCH_DELETE:0x12, SONG_SAVE:0x13, SONG_LOAD:0x14, SONG_DELETE:0x15, SONG_NEW:0x16, AUTO:0x25, EXTRAS:0x2D, UNDONE:0x2E, HISTORY:0x2F, LIVEFX:0x30, PLAYLISTS:0x31, VOTE:0x33, LIVEFX_NAMES:0x8A, EXTRA_NAMES:0x89,
             SEQ_EDIT:0x20, SEQ_LENGTH:0x21, TRANSPORT:0x22, PL_EDIT:0x23, PL_MUTE:0x24, RECORD:0x26, PING:0x27, PONG:0x93, REC_NOTES:0x94, MIDI_MAP:0x28, MIDI_LEARN:0x29, MIDI_HEARD:0x95, MIDI_ACTION:0x96, K0:0x2A,
             HELLO:0x80, STATE:0x81, PATCH_LIST:0x82, NOTICE:0x83, PATTERN:0x84, PLAYLIST:0x85, SONG_LIST:0x86, SAMPLE_LIST:0x87, KIT:0x2B, WORDS:0x32, TABLE_LIST:0x88, METER:0x90, SCOPE_DATA:0x91, PLAYHEAD:0x92};
const CHANNELS = 9;                            // a song's 8, and the player's own
const JAM = CHANNELS - 1;                      // that one, which is not in the song until it has notes there
const STRIPS = 12;                             // the mixer's: the channels, FX 1 and FX 2, which they send to, and the master
const MASTER = STRIPS - 1;
let CH = 0;                                    // the channel being played and edited
let STRIP = 0;                                 // the mixer strip whose effects show: the channel, or an FX strip
const MIXED = -1;                              // a control's `ch` when it shows STRIP
const channelName = ch => ch === JAM ? "Jam" : `Channel ${ch + 1}`;
const stripName = ch => ch < CHANNELS ? ch === JAM ? "Jam" : String(ch + 1) : ch === MASTER ? "Master" : "FX " + (ch - CHANNELS + 1);
const ID = {};                                 // parameter name -> number
PARAMS.forEach((p, i) => ID[p.name] = i);
// A copy of the board's settings (the board is in charge): state[channel][parameter].
// Scope "P" = the channel's patch, "M" = its mixer strip, "G" = global (kept in channel 0's row).
const state = Array.from({length: STRIPS}, () => PARAMS.map(p => p.def));
const rowOf = (ch, id) => PARAMS[id].scope === "G" ? 0 : ch;

// Starting points for a channel: its patch, and its insert effects and sends (PATCH_IDS). Anything
// not listed goes to the parameter's default. Knob positions are 0..1 (.5 is the middle of a
// two-way knob); choices count from 0. Each preset names its group in the picker and a hint (what
// it shows off, and what the mod wheel does when it is not the usual vibrato of matrix slot 1).
// Drums are tuned for the page's keys (C4 and up) and use a matrix slot for velocity to volume to
// be as loud as the rest. FM Ratio counts choices (0 is a half, then 1, 2, 3 ...); wavetable Table
// counts choices too. tools/preset_check.py renders and measures them all.
const PRESET_GROUPS = ["Showcase", "Keys", "Pads", "Strings & Brass", "Bass", "Leads", "Plucks", "Bells & Mallets", "Drums & Perc", "Drum Kits", "FX"];
const PRESETS = {
  // ---- Showcase ----
  // One tour of the synth: every kind of synthesis at its best, each with an effect or a movement of
  // its own. All sound right at one fixed key force and without the wheel (a number pad has neither).
  "Trance Gate": {group:"Showcase", hint:"Analog: big detuned saws, chopped in 16ths by LFO 1 in time with the song. Hold a chord.",
            o1Level:.45, o2Fine:.56, o2Oct:3, o2Level:.35, o3Level:.35, o3Oct:1, unison:1, uniDetune:.45, attack:.1, decay:.5, sustain:1, release:.45, cutoff:.72, resonance:.2,
            l1Wave:3, l1Sync:13, l1Key:1, m1Src:0, m2Src:1, m2Dst:7, m2Amt:.98, echoSend:.35, echoSync:9, echoOn:1, reverbSend:.35, reverbOn:1, fx1:5, fx2:6},
  "Phase Strings": {group:"Showcase", hint:"Analog: a string machine through a slow phaser and echo. Hold a chord.",
            o2Oct:3, o2Fine:.55, o2Level:.6, unison:1, uniDetune:.35, attack:.55, decay:.6, sustain:.9, release:.7, cutoff:.68, resonance:.1, keyTrack:.4,
            phsOn:1, phsRate:.2, phsDepth:.85, phsFeed:.6, phsMix:.9, echoOn:1, echoSend:.3, echoTime:.75, echoFeedback:.45, reverbOn:1, reverbSend:.45, fx1:8, fx2:5, fx3:6},
  "Fold Bass": {group:"Showcase", hint:"Fold: a sine folded hard at the start of each note, over a clean sub. Mono, with a short glide.",
            o1Wave:0, o2Level:0, o1Oct:1, sub:.6, fold:.2, foldSide:.35, play:2, glide:.3, attack:0, decay:.5, sustain:.8, release:.25,
            filterType:1, cutoff:.72, resonance:.15, keyTrack:.3, e1Decay:.6, e1Sustain:.3, m2Src:3, m2Dst:14, m2Amt:.82, cpOn:1, cpGain:.2, fx1:3},
  "Fold Bloom": {group:"Showcase", hint:"Fold: two sines open into metal and close again as LFO 2 moves the folder. Hold a low chord.",
            o1Wave:0, o2Wave:0, o2Fine:.55, o2Level:.8, fold:.35, foldSide:.3, attack:.7, decay:.6, sustain:1, release:.8, cutoff:.7, resonance:.1,
            l2Wave:1, l2Rate:.18, m2Src:2, m2Dst:14, m2Amt:.68, choOn:1, choMix:.4, reverbOn:1, reverbSend:.5, fx1:4, fx2:6},
  "Tape Keys": {group:"Showcase", hint:"FM: an electric piano on a worn tape. LFO 2 slowly bends the pitch, each note is a little out of tune, the bitcrusher takes the shine off.",
            mode:1, fmAlgo:4, f2Level:.4, f2Decay:.8, f2Sustain:.15, f3Level:.6, f3Decay:.7, f3Sustain:0, f4Ratio:14, f4Level:.25, f4Decay:.4, f4Sustain:0,
            attack:0, decay:1, sustain:0, release:.45, cutoff:.7, resonance:0, l2Rate:.4, m2Src:2, m2Dst:1, m2Amt:.525, m3Src:9, m3Dst:1, m3Amt:.52, limOn:1, limGain:.3,
            crsOn:1, crsBits:.6, crsRate:.72, crsMix:.6, choOn:1, choMix:.35, reverbOn:1, reverbSend:.3, fx1:11, fx2:10, fx3:4, fx4:6},
  "FM Growl": {group:"Showcase", hint:"FM: LFO 2 opens and shuts the FM amount in time with the song. Hold a low note.",
            mode:1, fmAlgo:0, f1Ratio:1, f2Ratio:1, f2Level:.45, f2Sustain:1, f3Ratio:2, f3Level:.35, f3Sustain:1, f4Ratio:1, f4Level:.3, f4Sustain:1, fmFeedback:.5,
            play:2, glide:.3, attack:0, decay:.5, sustain:1, release:.25, filterType:1, cutoff:.7, resonance:.25,
            l2Sync:10, l2Key:1, m2Src:2, m2Dst:12, m2Amt:.9, m3Src:2, m3Dst:5, m3Amt:.62, drvOn:1, drvAmt:.4, fx1:1},
  "Wave Steps": {group:"Showcase", hint:"Wavetable: a random LFO picks a new wave every 16th, in time with the song. Hold a chord.",
            mode:3, wtTable:1, wtPos:.5, o2Level:.6, o2Fine:.55, attack:.05, decay:.5, sustain:.9, release:.45, filterType:1, cutoff:.72, resonance:.3,
            l2Wave:4, l2Sync:13, m2Src:2, m2Dst:13, m2Amt:1, m3Src:2, m3Dst:5, m3Amt:.62, echoOn:1, echoSync:9, echoSend:.4, reverbOn:1, reverbSend:.3, fx1:5, fx2:6},
  "Fuzz Guitar": {group:"Showcase", hint:"Pluck: a string into distortion and a slow flanger. Two notes a fifth apart make a power chord.",
            mode:2, o1Oct:1, plDecay:.9, plDamp:.2, plTone:.6, attack:0, sustain:1, release:.3, cutoff:.9, resonance:0, keyTrack:.3,
            drvOn:1, drvAmt:.8, drvTone:.55, flgOn:1, flgRate:.15, flgDepth:.7, flgFeed:.45, flgMix:.5, echoOn:1, echoSend:.2, reverbOn:1, reverbSend:.2, fx1:1, fx2:9, fx3:5, fx4:6},
  "Vocal Lead": {group:"Showcase", hint:"Formant: a singer. Each note slides from oo to ah, glides, and gets its vibrato late. Play a slow tune.",
            mode:6, voVowel:.55, o1Wave:2, o2Level:0, noise:.04, play:2, glide:.42, attack:.3, decay:.5, sustain:.95, release:.45, cutoff:.9, resonance:0,
            l1Rate:.74, m1Src:1, m1Dst:1, m1Amt:.535, e1Attack:.4, e1Decay:1, e1Sustain:.7, m2Src:3, m2Dst:13, m2Amt:.2, l1Fade:.3, limOn:1, limGain:.42, echoOn:1, echoSend:.25, reverbOn:1, reverbSend:.4, fx1:11, fx2:5, fx3:6},
  "Robot Talk": {group:"Showcase", hint:"Formant: a random LFO speaks a new vowel every 8th, in time with the song. Hold a chord.",
            mode:6, voVowel:.5, voShift:.42, o1Wave:3, o1Width:.3, o1Level:.6, o2Fine:.52, o2Level:.6, attack:.05, decay:.5, sustain:1, release:.3, cutoff:1, resonance:0,
            l2Wave:4, l2Sync:10, m2Src:2, m2Dst:13, m2Amt:1, echoOn:1, echoSync:9, echoSend:.3, fx1:5},
  Vibraphone: {group:"Showcase", hint:"Modal: struck steel bars, with the tremolo effect as the motor.",
            mode:7, moMat:1, moDecay:.85, moDamp:.45, moHard:.45, o1Oct:3, attack:0, sustain:1, release:.75, cutoff:1, resonance:0,
            trmOn:1, trmRate:.74, trmDepth:.65, reverbOn:1, reverbSend:.4, fx1:12, fx2:6},
  Crystal: {group:"Showcase", hint:"Modal: glass that rings for seconds, with a long echo. Let notes overlap.",
            mode:7, moMat:3, moDecay:.85, moDamp:.2, moHard:.7, o1Oct:3, attack:0, sustain:1, release:.95, cutoff:1, resonance:0,
            echoOn:1, echoSync:6, echoFeedback:.5, echoSend:.4, reverbOn:1, reverbSend:.55, fx1:5, fx2:6},
  "Frozen Cloud": {group:"Showcase", hint:"Granular: one moment of sample 1, frozen into a pad that LFO 2 slowly moves through. Hold a chord.",
            mode:8, grPos:.3, grSpeed:.5, grSize:.78, grDensity:.6, grSpray:.12, attack:.7, decay:.6, sustain:1, release:.8, cutoff:.75, resonance:.1,
            l2Wave:1, l2Rate:.05, m2Src:2, m2Dst:13, m2Amt:.6, limOn:1, limGain:.42, reverbOn:1, reverbSend:.6, fx1:11, fx2:6},
  "Slow Motion": {group:"Showcase", hint:"Granular: sample 1 at a quarter of its speed and at any pitch. Hold a key.",
            mode:8, grPos:0, grSpeed:.5625, grSize:.65, grDensity:.45, grSpray:.02, attack:.1, sustain:1, release:.5, cutoff:1, resonance:0, limOn:1, limGain:.5, reverbOn:1, reverbSend:.3, fx1:11, fx2:6},
  "Grain Rain": {group:"Showcase", hint:"Granular: short grains scattered over all of sample 1, through a long echo. Hold a key.",
            mode:8, grPos:.5, grSpeed:.5, grSize:.35, grDensity:.05, grSpray:1, o1Oct:3, attack:.1, sustain:1, release:.6, filterType:3, cutoff:.3, resonance:.2,
            echoOn:1, echoTime:.8, echoFeedback:.6, echoSend:.5, reverbOn:1, reverbSend:.55, limOn:1, limGain:.42, fx1:11, fx2:5, fx3:6},
  "Crushed Loop": {group:"Showcase", hint:"Sampler: sample 1 going round through the bitcrusher and a band-pass, an old radio. Hold C4 for its own speed.",
            mode:4, smpLoop:1, attack:0, sustain:1, release:.2, cutoff:1, resonance:0, crsOn:1, crsBits:.42, crsRate:.65,
            fltOn:1, fltType:2, fltCut:.58, fltRes:.25, fltMix:.8, limOn:1, limGain:.6, fx1:10, fx2:7, fx3:11},
  "Singer": {group:"Showcase", hint:"Voice: sings the words you type under Words, a syllable a note. Play a slow tune.",
            mode:9, filterType:4, attack:0, sustain:1, release:.2, l1Rate:.732, l1Key:1, l1Fade:.12, m2Src:1, m2Dst:1, m2Amt:.545, limOn:1, limGain:.42,
            choOn:1, choMix:.2, reverbOn:1, reverbSend:.35, fx1:11, fx2:4, fx3:6},
  // ---- Keys ----
  EPiano:  {group:"Keys", hint:"FM tines (algorithm 4>3, 2>1): play harder for more bark. Chorus. Wheel adds tremolo.",
            mode:1, fmAlgo:4, f2Level:.32, f2Decay:.8, f2Sustain:.15, f3Level:.7, f3Decay:.7, f3Sustain:0, f4Ratio:14, f4Level:.35, f4Decay:.45, f4Sustain:0,
            attack:0, decay:1, sustain:0, release:.4, cutoff:1, resonance:0, m2Src:5, m2Dst:12, m2Amt:.85,
            l1Rate:.66, m1Dst:7, m1Amt:.8, choOn:1, choRate:.35, choDepth:.35, choMix:.35, reverbSend:.2, reverbOn:1, fx1:4, fx2:6},
  Clav:    {group:"Keys", hint:"FM algorithm 3+4>2>1 through the high-pass filter. Velocity adds bite.",
            mode:1, fmAlgo:1, f2Ratio:3, f2Level:.5, f2Decay:.45, f2Sustain:.2, f3Level:.4, f3Decay:.4, f3Sustain:.1,
            f4Ratio:7, f4Level:.25, f4Decay:.25, f4Sustain:0, attack:0, decay:.6, sustain:.25, release:.15,
            filterType:3, cutoff:.2, resonance:.1, m2Src:5, m2Dst:12, m2Amt:.85, reverbSend:.15, reverbOn:1, fx1:6},
  "Perc Organ": {group:"Keys", hint:"FM algorithm 4>3, 1, 2 as drawbars, with a percussive third harmonic. Drive and a fast chorus.",
            mode:1, fmAlgo:6, f2Ratio:2, f2Level:.6, f2Sustain:1, f3Ratio:3, f3Level:.5, f3Decay:.35, f3Sustain:0, f4Ratio:6, f4Level:.1,
            attack:.1, decay:.2, sustain:1, release:.15, filterType:4, drvOn:1, drvAmt:.25, choOn:1, choRate:.8, choDepth:.3, choMix:.5, fx1:1, fx2:4},
  Organ:   {group:"Keys", hint:"Three sine drawbars (8', 4', 2'), driven. Wheel pulls out the top drawbar.",
            o1Wave:0, o2Wave:0, o2Fine:.5, o2Oct:3, o2Level:.6, o3Wave:0, o3Oct:4, o3Level:.3,
            attack:.05, decay:.2, sustain:1, release:.15, cutoff:.9, resonance:0, m1Src:6, m1Dst:10, m1Amt:.8, drvOn:1, drvAmt:.35, fx1:1},
  Harpsi:  {group:"Keys", hint:"A narrow pulse and an octave saw through the high-pass filter. Velocity brings in the octave.",
            o1Wave:3, o1Width:.15, o2Oct:3, o2Fine:.5, o2Level:.5, attack:0, decay:.95, sustain:0, release:.45,
            filterType:3, cutoff:.12, resonance:.1, m2Src:5, m2Dst:9, m2Amt:.75, reverbSend:.3, reverbOn:1, fx1:6},
  // ---- Pads ----
  Pad:     {group:"Pads", hint:"Three detuned saws, 2-voice unison, slow filter envelope, LFO 2 on the cutoff. Chorus. Wheel opens the filter.",
            o2Fine:.62, o3Oct:3, o3Level:.4, unison:1, uniDetune:.35, attack:.7, decay:.6, sustain:.8, release:.75,
            cutoff:.45, resonance:.2, filterEnv:.6, fAttack:.8, fDecay:.7, fSustain:.6, fRelease:.7,
            l2Rate:.25, m2Src:2, m2Dst:5, m2Amt:.53, m1Src:6, m1Dst:5, m1Amt:.7, choOn:1, choMix:.4, reverbSend:.45, reverbOn:1, fx1:4, fx2:6},
  "PWM Pad": {group:"Pads", hint:"Two pulse waves whose width a triangle LFO 2 sweeps, square sub, LP 24. Chorus.",
            o1Wave:3, o2Wave:3, o2Fine:.56, o2Level:.8, sub:.4, subWave:1, attack:.72, decay:.6, sustain:.85, release:.8,
            filterType:1, cutoff:.5, resonance:.15, filterEnv:.6, fAttack:.75, fDecay:.7, fSustain:.6, fRelease:.7,
            l2Wave:1, l2Rate:.3, m2Src:2, m2Dst:4, m2Amt:.85, choOn:1, choMix:.5, reverbSend:.45, reverbOn:1, fx1:4, fx2:6},
  Choir:   {group:"Pads", hint:"Wavetable Vowels, 2-voice unison; LFO 2 drifts through the vowels. Wheel shifts the vowel.",
            mode:3, wtTable:4, wtPos:.5, o2Level:.7, unison:1, uniDetune:.3, l2Rate:.3, m2Src:2, m2Dst:13, m2Amt:.75,
            attack:.6, decay:.6, sustain:.85, release:.65, cutoff:.85, resonance:0, m1Src:6, m1Dst:13, m1Amt:.75, choOn:1, reverbSend:.5, reverbOn:1, fx1:4, fx2:6},
  Voices:  {group:"Pads", hint:"Formant: a choir that LFO 2 leads from vowel to vowel, with a little breath.",
            mode:6, voVowel:.3, noise:.05, o2Fine:.58, unison:1, uniDetune:.25, l2Rate:.3, m2Src:2, m2Dst:13, m2Amt:.65,
            attack:.6, decay:.5, sustain:.9, release:.65, cutoff:1, resonance:0, reverbSend:.5, reverbOn:1, fx1:6},
  Drift:   {group:"Pads", hint:"Wavetable Hollow, slowly scanned by LFO 2; a negative filter envelope makes each note bloom.",
            mode:3, wtTable:7, wtPos:.3, o2Level:.7, o2Fine:.56, o3Level:.5, o3Oct:1, o3Fine:.45, attack:.75, decay:.7, sustain:.9, release:.78,
            cutoff:.6, resonance:.2, filterEnv:.3, fDecay:.9, fSustain:0, fRelease:.8, l2Wave:1, l2Rate:.15, m2Src:2, m2Dst:13, m2Amt:.7,
            reverbSend:.55, echoSend:.3, echoOn:1, reverbOn:1, fx1:5, fx2:6},
  Shimmer: {group:"Pads", hint:"Wavetable Octaves, 4-voice unison, high-pass filtered, with lots of reverb and echo.",
            mode:3, wtTable:8, wtPos:.4, o2Level:0, unison:3, uniDetune:.35, attack:.7, decay:.7, sustain:.8, release:.8,
            filterType:3, cutoff:.35, resonance:.2, l2Rate:.25, m2Src:2, m2Dst:13, m2Amt:.7, reverbSend:.7, echoSend:.35, echoOn:1, reverbOn:1, fx1:5, fx2:6},
  Harmonics: {group:"Pads", hint:"Wavetable Overtone: the wheel climbs the harmonic series, and velocity starts higher.",
            mode:3, wtTable:15, wtPos:0, o2Level:.6, o2Fine:.55, attack:.5, decay:.6, sustain:.8, release:.7, cutoff:1, resonance:0,
            m1Src:6, m1Dst:13, m1Amt:1, m2Src:5, m2Dst:13, m2Amt:.65, choOn:1, reverbSend:.4, reverbOn:1, fx1:4, fx2:6},
  Sweep:   {group:"Pads", hint:"Wavetable Resonant: mod envelope 1 sweeps the position at each note. Echo.",
            mode:3, wtTable:3, wtPos:.1, o1Level:.7, o2Level:.6, o2Fine:.56, e1Decay:.7, e1Sustain:.2, m2Src:3, m2Dst:13, m2Amt:.9,
            attack:0, decay:.6, sustain:.7, release:.4, cutoff:.9, resonance:0, echoSend:.35, echoOn:1, fx1:5},
  // ---- Strings & Brass ----
  Strings: {group:"Strings & Brass", hint:"Two pulse waves with LFO 2 on their width and a slow attack. Chorus.",
            o1Wave:3, o2Wave:3, o2Fine:.58, attack:.6, decay:.6, sustain:.85, release:.65, cutoff:.6, resonance:.1,
            l2Rate:.4, m2Src:2, m2Dst:4, m2Amt:.8, choOn:1, reverbSend:.45, reverbOn:1, fx1:4, fx2:6},
  Ensemble: {group:"Strings & Brass", hint:"Saws in octaves, 3-voice unison, a filter that follows the keys: a string machine. Lots of chorus.",
            o2Oct:3, o2Level:.5, unison:2, uniDetune:.4, attack:.7, decay:.6, sustain:.85, release:.7,
            cutoff:.55, resonance:.15, keyTrack:.5, choOn:1, choDepth:.6, choMix:.5, reverbSend:.5, reverbOn:1, fx1:4, fx2:6},
  Brass:   {group:"Strings & Brass", hint:"Saws through LP 24 with a slow filter attack: a brass swell. Velocity and the wheel open it.",
            o2Fine:.55, attack:.4, decay:.6, sustain:.8, release:.45, filterType:1, cutoff:.35, resonance:.1, keyTrack:.4,
            filterEnv:.78, fAttack:.62, fDecay:.65, fSustain:.5, fRelease:.45, m1Src:6, m1Dst:5, m1Amt:.7, m2Src:5, m2Dst:5, m2Amt:.62,
            reverbSend:.35, reverbOn:1, fx1:6},
  "FM Brass": {group:"Strings & Brass", hint:"FM algorithm 4+(3>2)>1 with feedback; mod envelope 1 pushes the FM amount for a brassy rasp.",
            mode:1, fmAlgo:2, f2Level:.45, f2Sustain:.7, f3Level:.3, f3Sustain:.5, f4Level:.35, f4Sustain:.7, fmFeedback:.45,
            e1Attack:.55, e1Decay:.6, e1Sustain:.3, m2Src:3, m2Dst:12, m2Amt:.9,
            attack:.35, decay:.5, sustain:.85, release:.4, cutoff:.75, resonance:0, reverbSend:.35, reverbOn:1, fx1:6},
  // ---- Bass ----
  Bass:    {group:"Bass", hint:"Pulse waves and a sine sub through LP 24 with a snappy filter envelope.",
            o1Wave:3, o2Wave:3, o2Fine:.53, sub:.6, attack:0, decay:.35, sustain:.5, release:.2,
            filterType:1, cutoff:.25, resonance:.45, filterEnv:.75, fDecay:.35, fSustain:.15, fRelease:.2, reverbSend:.1, reverbOn:1, fx1:6},
  // Mono, legato with a short glide: notes played over each other slide (a 303-style line).
  Acid:    {group:"Bass", hint:"Mono legato with glide: overlap notes to slide. Driven. Wheel raises the resonance.",
            o2Level:0, play:2, glide:.39, attack:0, decay:.35, sustain:.5, release:.15, filterType:1, cutoff:.3, resonance:.65,
            filterEnv:.8, fDecay:.35, fSustain:0, fRelease:.2, m1Src:6, m1Dst:6, m1Amt:.8, drvOn:1, drvAmt:.5, drvTone:.7, echoSend:.15, reverbSend:.1, echoOn:1, reverbOn:1, fx1:1, fx2:5, fx3:6},
  Reese:   {group:"Bass", hint:"Two detuned saws, 2-voice unison, mono, a slow LFO 2 on the LP 24. Driven. Wheel detunes oscillator 2 further.",
            o1Fine:.42, o2Fine:.58, unison:1, uniDetune:.25, play:1, attack:.05, decay:.5, sustain:.9, release:.3,
            filterType:1, cutoff:.38, resonance:.2, l2Wave:1, l2Rate:.2, m2Src:2, m2Dst:5, m2Amt:.6,
            m1Src:6, m1Dst:2, m1Amt:.56, drvOn:1, drvAmt:.4, reverbSend:.1, reverbOn:1, fx1:1, fx2:6},
  "Sub Bass": {group:"Bass", hint:"A sine with a square sub an octave down, rounded by the filter, legato glide. Compressed, low end lifted by the EQ.",
            o1Wave:0, o2Level:0, sub:.45, subWave:1, play:2, glide:.3, attack:.1, decay:.5, sustain:1, release:.3,
            cutoff:.32, resonance:0, cpOn:1, cpThresh:.5, cpRatio:.5, cpGain:.15, eqOn:1, eqLow:.7, fx1:2, fx2:3},
  Wobble:  {group:"Bass", hint:"LFO 1 restarts with each note and wobbles the LP 24; the wheel deepens the wobble. Mono, driven.",
            o2Wave:3, o2Fine:.52, sub:.5, play:1, attack:.05, decay:.5, sustain:.9, release:.25, filterType:1, cutoff:.25, resonance:.45,
            l1Rate:.6, l1Key:1, m1Src:7, m1Dst:5, m1Amt:.8, m2Src:1, m2Dst:5, m2Amt:.62, drvOn:1, drvAmt:.45, reverbSend:.1, reverbOn:1, fx1:1, fx2:6},
  Slap:    {group:"Bass", hint:"FM algorithm 4>3>2>1 (one stack) with feedback and a half-ratio carrier. Velocity adds snap. Compressed.",
            mode:1, fmAlgo:0, f1Ratio:0, f2Ratio:0, f2Level:.5, f2Decay:.5, f2Sustain:.3, f3Level:.4, f3Decay:.35, f3Sustain:0,
            fmFeedback:.3, f4Level:.3, f4Decay:.3, f4Sustain:0,
            attack:0, decay:.6, sustain:.6, release:.2, cutoff:1, resonance:0, m2Src:5, m2Dst:12, m2Amt:.8, cpOn:1, reverbSend:.1, reverbOn:1, fx1:3, fx2:6},
  Talker:  {group:"Bass", hint:"Formant: mod envelope 1 says a vowel at each note. Wheel moves the vowel. Mono.",
            mode:6, voVowel:.9, o2Oct:1, o2Fine:.5, o1Oct:1, play:1, attack:0, decay:.5, sustain:.8, release:.25, cutoff:1, resonance:0,
            e1Decay:.55, m1Src:6, m1Dst:13, m1Amt:.2, m2Src:3, m2Dst:13, m2Amt:.1},
  Growl:   {group:"Bass", hint:"Wavetable Sync: mod envelope 1 snaps through the table at each note. Wheel moves the table. Mono, driven.",
            mode:3, wtTable:9, wtPos:.1, o2Level:.5, o2Oct:1, o2Fine:.5, play:1, attack:0, decay:.5, sustain:.8, release:.2,
            filterType:1, cutoff:.6, resonance:.2, e1Decay:.55, e1Sustain:.3, m2Src:3, m2Dst:13, m2Amt:.85, m1Src:6, m1Dst:13, m1Amt:.75,
            drvOn:1, drvAmt:.5, reverbSend:.1, reverbOn:1, fx1:1, fx2:6},
  "String Bass": {group:"Bass", hint:"The plucked-string model an octave down, with a dark pick and heavy damping.",
            mode:2, o1Oct:1, plDecay:.45, plDamp:.55, plTone:.3, attack:0, sustain:1, release:.2, cutoff:.6, resonance:0, reverbSend:.15, reverbOn:1, fx1:6},
  // ---- Leads ----
  Lead:    {group:"Leads", hint:"Two saws through a resonant LP with key tracking. Echo.",
            o2Fine:.56, attack:.05, decay:.4, sustain:.75, release:.35, cutoff:.6, resonance:.35, keyTrack:.5, filterEnv:.6, fDecay:.5, echoSend:.3, echoOn:1, fx1:5},
  "Glide Lead": {group:"Leads", hint:"Three oscillators (one an octave down), legato glide, LP 24, driven. Echo.",
            o2Wave:3, o2Fine:.55, o3Oct:1, o3Level:.6, play:2, glide:.35, attack:.05, decay:.5, sustain:.85, release:.35,
            filterType:1, cutoff:.5, resonance:.35, filterEnv:.65, fDecay:.55, fSustain:.4, keyTrack:.5, drvOn:1, drvAmt:.25, echoSend:.35, echoOn:1, fx1:1, fx2:5},
  Supersaw: {group:"Leads", hint:"Saws in octaves with 4-voice unison: big trance chords.",
            o2Fine:.5, o2Oct:3, o2Level:.6, unison:3, uniDetune:.5, attack:.1, decay:.5, sustain:.8, release:.5, cutoff:.7, resonance:.15, reverbSend:.4, reverbOn:1, fx1:6},
  Sync:    {group:"Leads", hint:"Oscillator 2 hard-synced to 1; mod envelope 1 sweeps its pitch.",
            o1Level:0, o2Sync:1, o2Fine:.5, o2Semi:19/24, o3Level:.7, attack:.02, decay:.5, sustain:.8, release:.3, cutoff:.85, resonance:.1,
            e1Decay:.6, e1Sustain:.25, m2Src:3, m2Dst:2, m2Amt:.82, echoSend:.25, echoOn:1, fx1:5},
  Chip:    {group:"Leads", hint:"A 12.5% pulse with no filter, mono: a game-console voice. Mod envelope 1 adds a pitch blip.",
            o1Wave:3, o1Width:.083, o2Level:0, play:1, filterType:4, attack:0, decay:.5, sustain:.8, release:.2,
            e1Decay:.3, m2Src:3, m2Dst:1, m2Amt:.65, echoSend:.3, reverbSend:.1, echoOn:1, reverbOn:1, fx1:5, fx2:6},
  Digital: {group:"Leads", hint:"Wavetable Digital: the wheel scans the table. Echo.",
            mode:3, wtTable:13, wtPos:.2, o2Level:.6, o2Fine:.56, attack:.02, decay:.5, sustain:.8, release:.35, cutoff:.85, resonance:.1,
            m1Src:6, m1Dst:13, m1Amt:.9, echoSend:.3, echoOn:1, fx1:5},
  Flute:   {group:"Leads", hint:"FM algorithm 1, 2, 3, 4 (four sines added) as a flute; operator 4's feedback is the breath. Compressed.",
            mode:1, fmAlgo:7, f2Ratio:2, f2Level:.15, f2Sustain:1, f3Ratio:3, f3Level:.05, f3Sustain:1, f4Level:.2, f4Decay:.4, f4Sustain:.3, fmFeedback:1,
            attack:.45, decay:.6, sustain:.9, release:.4, cutoff:.75, resonance:0, cpOn:1, cpRatio:.3, cpGain:.4, reverbSend:.4, reverbOn:1, fx1:3, fx2:6},
  // ---- Plucks ----
  Pluck:   {group:"Plucks", hint:"Saws with a fast filter envelope and key tracking. Echo.",
            o2Fine:.53, attack:0, decay:.3, sustain:0, release:.35, cutoff:.35, resonance:.4, keyTrack:.5,
            filterEnv:.8, fDecay:.3, fSustain:0, fRelease:.35, echoSend:.35, echoOn:1, fx1:5},
  // Pluck mode: the string fades by itself, so the amp envelope only stops it when the key is let go.
  Guitar:  {group:"Plucks", hint:"The plucked-string model (Pluck mode), an octave down.",
            mode:2, plDecay:.75, plDamp:.35, plTone:.6, o1Oct:1, attack:0, sustain:1, release:.3, cutoff:.85, resonance:0, keyTrack:.5},
  Harp:    {group:"Plucks", hint:"The plucked-string model with a long, bright ring.",
            mode:2, plDecay:.85, plDamp:.12, plTone:.35, attack:0, sustain:1, release:.65, cutoff:.9, resonance:0, reverbSend:.5, reverbOn:1, fx1:6},
  Stab:    {group:"Plucks", hint:"Root, fifth and octave from the three oscillators: one key plays a chord. Velocity brings in the octave.",
            o2Fine:.5, o2Semi:19/24, o3Oct:3, o3Level:.6, attack:0, decay:.45, sustain:0, release:.3, cutoff:.4, resonance:.3,
            filterEnv:.75, fDecay:.4, fSustain:0, m2Src:5, m2Dst:10, m2Amt:.7, choOn:1, reverbSend:.45, echoSend:.3, echoOn:1, reverbOn:1, fx1:4, fx2:5, fx3:6},
  "Fold Pluck": {group:"Plucks", hint:"Wavetable Fold: mod envelope 1 and velocity fold the wave harder at the start of each note.",
            mode:3, wtTable:10, wtPos:.05, o2Level:.5, o2Fine:.55, attack:0, decay:.6, sustain:0, release:.5, cutoff:.9, resonance:0,
            e1Decay:.5, m2Src:3, m2Dst:13, m2Amt:.9, m3Src:5, m3Dst:13, m3Amt:.65, echoSend:.3, echoOn:1, fx1:5},
  "West Coast": {group:"Plucks", hint:"A sine through the wavefolder (Fold). Mod envelope 1 and velocity fold it at the start of each note. Echo.",
            o1Wave:0, o2Level:0, fold:.12, foldSide:.25, attack:0, decay:.6, sustain:0, release:.5, cutoff:.6, resonance:.1, filterEnv:.65, fDecay:.5, fSustain:0,
            e1Decay:.5, m2Src:3, m2Dst:14, m2Amt:.72, m3Src:5, m3Dst:14, m3Amt:.6, echoSend:.3, echoOn:1, fx1:5},
  // ---- Bells & Mallets ----
  Kalimba: {group:"Bells & Mallets", hint:"Modal Wood with a soft mallet. Play harder for a brighter blow.",
            mode:7, moMat:0, moDecay:.52, moDamp:.35, moHard:.45, o1Oct:3, attack:0, sustain:1, release:.55, cutoff:1, resonance:0, reverbSend:.3, reverbOn:1, fx1:6},
  "Music Box": {group:"Bells & Mallets", hint:"Modal Steel, two octaves up.",
            mode:7, moMat:1, moDecay:.62, moDamp:.5, moHard:.6, o1Oct:4, attack:0, sustain:1, release:.7, cutoff:1, resonance:0, reverbSend:.4, reverbOn:1, fx1:6},
  "Church Bell": {group:"Bells & Mallets", hint:"Modal Bell: its hum lies an octave under the key.",
            mode:7, moMat:2, moDecay:.85, moDamp:.45, moHard:.6, attack:0, sustain:1, release:.95, cutoff:1, resonance:0, reverbSend:.5, reverbOn:1, fx1:6},
  Gong:    {group:"Bells & Mallets", hint:"Modal Plate, two octaves down; LFO 2 makes it waver.",
            mode:7, moMat:5, moDecay:.85, moDamp:.35, moHard:.45, o1Oct:0, attack:.1, sustain:1, release:1, cutoff:.9, resonance:0,
            l2Rate:.55, m2Src:2, m2Dst:7, m2Amt:.6, reverbSend:.5, reverbOn:1, fx1:6},
  Bell:    {group:"Bells & Mallets", hint:"Ring modulation of two sines a 19th apart.",
            o1Wave:0, o2Wave:0, o1Level:.4, o2Level:0, o2Fine:.5, o2Oct:3, o2Semi:19/24, ring:1,
            attack:0, decay:.75, sustain:0, release:.75, cutoff:.9, resonance:0, reverbSend:.45, reverbOn:1, fx1:6},
  Chime:   {group:"Bells & Mallets", hint:"FM algorithm 4>3, 2>1 with off-ratio modulators.",
            mode:1, fmAlgo:4, f1Decay:.95, f1Sustain:0, f2Ratio:3, f2Fine:.1667, f2Level:.45, f2Decay:.9, f2Sustain:0,
            f3Ratio:4, f3Level:.55, f3Decay:.8, f3Sustain:0, f4Ratio:11, f4Level:.35, f4Decay:.7, f4Sustain:0,
            attack:0, decay:1, sustain:0, release:.85, cutoff:1, resonance:0, reverbSend:.45, reverbOn:1, fx1:6},
  Glass:   {group:"Bells & Mallets", hint:"Wavetable Bell; velocity moves the position. Echo.",
            mode:3, wtTable:6, wtPos:.2, o2Oct:3, o2Fine:.5, o2Level:.4, m2Src:5, m2Dst:13, m2Amt:.8,
            attack:0, decay:.8, sustain:0, release:.75, cutoff:1, resonance:0, reverbSend:.45, echoSend:.3, echoOn:1, reverbOn:1, fx1:5, fx2:6},
  Marimba: {group:"Bells & Mallets", hint:"FM algorithm (4>3)+2>1 with short modulator envelopes: a wooden mallet. Velocity brightens.",
            mode:1, fmAlgo:3, f1Decay:.7, f1Sustain:0, f2Ratio:4, f2Level:.35, f2Decay:.3, f2Sustain:0, f3Ratio:10, f3Level:.3, f3Decay:.2, f3Sustain:0,
            f4Level:.2, f4Decay:.2, f4Sustain:0, attack:0, decay:.75, sustain:0, release:.55, cutoff:1, resonance:0,
            m2Src:5, m2Dst:12, m2Amt:.85, reverbSend:.35, reverbOn:1, fx1:6},
  Vibes:   {group:"Bells & Mallets", hint:"Sines with a high partial; LFO 2 on the volume is the motor tremolo.",
            o1Wave:0, o2Wave:0, o2Oct:4, o2Level:.15, o2Fine:.5, attack:0, decay:.95, sustain:0, release:.8, cutoff:1, resonance:0,
            l2Rate:.66, m2Src:2, m2Dst:7, m2Amt:.3, reverbSend:.45, reverbOn:1, fx1:6},
  Tubular: {group:"Bells & Mallets", hint:"FM algorithm 4>1+2+3: one modulator on three carriers tuned to a tube's uneven partials.",
            mode:1, fmAlgo:5, f1Decay:.95, f1Sustain:0, f2Ratio:2, f2Fine:.38, f2Level:.5, f2Decay:.85, f2Sustain:0,
            f3Ratio:5, f3Fine:.08, f3Level:.35, f3Decay:.7, f3Sustain:0, f4Level:.25, f4Decay:.8, f4Sustain:0,
            attack:0, decay:1, sustain:0, release:.85, cutoff:1, resonance:0, reverbSend:.5, reverbOn:1, fx1:6},
  // ---- Drums & Perc ----
  "Hand Drum": {group:"Drums & Perc", hint:"Modal Skin with a small pitch drop. Velocity brightens.",
            mode:7, moMat:4, moDecay:.38, moDamp:.4, moHard:.55, o1Oct:1, attack:0, sustain:1, release:.5, cutoff:1, resonance:0,
            e1Decay:.25, m2Src:3, m2Dst:1, m2Amt:.62, m3Src:5, m3Dst:7, m3Amt:1, reverbSend:.25, reverbOn:1, fx1:6},
  Kick:    {group:"Drums & Perc", hint:"A sine with a fast pitch drop from mod envelope 1. Compressed.",
            o1Wave:0, o1Oct:0, o2Wave:0, o2Oct:0, o2Fine:.5, attack:0, decay:.52, sustain:0, release:.45, cutoff:1, resonance:0,
            e1Decay:.27, e1Release:.27, m2Src:3, m2Dst:1, m2Amt:.87, m3Src:5, m3Dst:7, m3Amt:1, cpOn:1, fx1:3},
  Snare:   {group:"Drums & Perc", hint:"A pitch-dropping triangle and noise through the high-pass filter.",
            o1Wave:1, o1Oct:1, o1Semi:.75, o2Level:0, noise:1, attack:0, decay:.42, sustain:0, release:.38,
            filterType:3, cutoff:.33, resonance:.1, e1Decay:.2, e1Release:.2, m2Src:3, m2Dst:1, m2Amt:.75, m3Src:5, m3Dst:7, m3Amt:1, reverbSend:.3, reverbOn:1, fx1:6},
  Clap:    {group:"Drums & Perc", hint:"Band-passed noise; a saw LFO 1, restarted with each note, chops it into claps. Compressed.",
            o1Level:0, o2Level:0, noise:1, attack:0, decay:.45, sustain:0, release:.4, filterType:2, cutoff:.55, resonance:.3,
            l1Wave:2, l1Rate:1, l1Key:1, m2Src:1, m2Dst:7, m2Amt:.25, m3Src:5, m3Dst:7, m3Amt:1, cpOn:1, cpRatio:.3, cpGain:.5, reverbSend:.35, reverbOn:1, fx1:3, fx2:6},
  Hat:     {group:"Drums & Perc", hint:"Noise through a high-pass filter.",
            o1Level:0, o2Level:0, noise:1, attack:0, decay:.25, sustain:0, release:.25, filterType:3, cutoff:.9, resonance:.3,
            m3Src:5, m3Dst:7, m3Amt:1, reverbSend:.1, reverbOn:1, fx1:6},
  "Open Hat": {group:"Drums & Perc", hint:"The hat with a long decay and a little resonance.",
            o1Level:0, o2Level:0, noise:1, attack:0, decay:.6, sustain:0, release:.55, filterType:3, cutoff:.85, resonance:.45,
            m3Src:5, m3Dst:7, m3Amt:1, reverbSend:.15, reverbOn:1, fx1:6},
  Tom:     {group:"Drums & Perc", hint:"A sine with a pitch-drop envelope that follows the keys: play low to high for floor to rack toms.",
            o1Wave:0, o2Wave:1, o2Level:.3, o2Fine:.5, noise:.1, attack:0, decay:.6, sustain:0, release:.5, cutoff:.8, resonance:0,
            e1Decay:.45, e1Release:.45, m2Src:3, m2Dst:1, m2Amt:.7, m3Src:5, m3Dst:7, m3Amt:1, reverbSend:.3, reverbOn:1, fx1:6},
  Cowbell: {group:"Drums & Perc", hint:"Two square waves a fifth apart through a band-pass: the drum-machine cowbell.",
            o1Wave:3, o2Wave:3, o1Oct:3, o2Oct:3, o2Semi:19/24, o2Fine:.5, attack:0, decay:.5, sustain:0, release:.45,
            filterType:2, cutoff:.52, resonance:.3, m3Src:5, m3Dst:7, m3Amt:1, reverbSend:.15, reverbOn:1, fx1:6},
  // ---- FX ----
  Random:  {group:"FX", hint:"LFO 2 set to Random: sample-and-hold steps on a resonant LP 24. Echo.",
            o2Fine:.56, attack:.05, decay:.5, sustain:.9, release:.4, filterType:1, cutoff:.4, resonance:.6,
            l2Wave:4, l2Rate:.78, m2Src:2, m2Dst:5, m2Amt:.72, echoSend:.4, echoOn:1, fx1:5},
  Riser:   {group:"FX", hint:"Hold a key: mod envelope 2 (2 s attack) lifts the pitch, the filter and the noise together.",
            o2Fine:.6, noise:.4, unison:1, attack:.9, decay:.5, sustain:1, release:.7, filterType:1, cutoff:.3, resonance:.4,
            e2Attack:1, e2Decay:1, e2Sustain:1, e2Release:.7, m2Src:4, m2Dst:1, m2Amt:.79, m3Src:4, m3Dst:5, m3Amt:.85, m4Src:4, m4Dst:11, m4Amt:.75,
            reverbSend:.5, echoSend:.3, echoOn:1, reverbOn:1, fx1:5, fx2:6},
  Zap:     {group:"FX", hint:"Mod envelope 1 drops the pitch four octaves in a blink. Echo.",
            o1Wave:3, o2Wave:3, o2Fine:.5, o2Level:.7, play:1, attack:0, decay:.45, sustain:0, release:.35, cutoff:.9, resonance:0,
            e1Decay:.45, e1Release:.45, m2Src:3, m2Dst:1, m2Amt:1, echoSend:.4, echoOn:1, fx1:5},
  Wind:    {group:"FX", hint:"Noise through a resonant band-pass that follows the keys (play a tune); LFO 2 gusts the cutoff.",
            o1Level:0, o2Level:0, noise:1, attack:.8, decay:.6, sustain:1, release:.85, filterType:2, cutoff:.5, resonance:.75, keyTrack:1,
            l2Rate:.25, m2Src:2, m2Dst:5, m2Amt:.7, reverbSend:.5, reverbOn:1, fx1:6},
  Robot:   {group:"FX", hint:"Ring modulator (oscillator 1 x 2); a square LFO 2 flips oscillator 2's pitch for a mechanical warble.",
            o1Level:.2, o2Wave:0, o2Level:0, o2Oct:3, o2Semi:17/24, o2Fine:.5, ring:1, attack:.05, decay:.5, sustain:.8, release:.3,
            cutoff:.7, resonance:.2, l2Wave:3, l2Rate:.6, m2Src:2, m2Dst:2, m2Amt:.62, echoSend:.3, echoOn:1, fx1:5},
  "Comb Drone": {group:"FX", hint:"Wavetable Comb with a fifth and a sub; LFO 2 scans the table, a random LFO 1 nudges oscillator 3.",
            mode:3, wtTable:12, wtPos:.2, o2Level:.7, o2Oct:1, o2Fine:.5, o3Level:.5, o3Semi:19/24, attack:.85, decay:.7, sustain:1, release:.7,
            cutoff:.7, resonance:.1, l2Wave:1, l2Rate:.1, m2Src:2, m2Dst:13, m2Amt:.8, l1Wave:4, l1Rate:.3, m3Src:1, m3Dst:3, m3Amt:.53,
            reverbSend:.6, reverbOn:1, fx1:6},
  // ---- Drum Kits ----
  // Mode Drum kit with drums of its own (drums.h), no samples needed. kit: its pads, as kitRead in kit.js takes them. All of
  // them have the keys of General MIDI: 36 kick, 37 rim, 38 snare, 39 clap, 40 second snare, 41 43 45 toms, 42 44 46 hats
  // (closed, shorter, open), then 47 clave, 48 shaker, 49 crash, 50 cowbell, 51 ride (Brush and Latin have a few others).
  "Boom Kit": {group:"Drum Kits", hint:"Drum kit: the deep one: a long round kick, a thin snare, ringing cowbell.",
            mode:5, kitKey:36/112, filterType:4,
            kit:"1 Kick 0 100 1.4 0 12 25 12, 2 Rim 0 75, 3 Snare 0 88 .2 0 45 40, 4 Clap 0 90 .32 0 45 45, 5 Snare -3 85 .3 0 65 30, 6 Tom -5 90 .5 0 25 5, 7 Hat 0 78 .07 1 45 0, 8 Tom 0 90 .45 0 25 5, 9 Hat 2 66 .04 1 55 0, 10 Tom 6 90 .4 0 25 5, 11 Hat 0 74 .5 1 45 0, 12 Clave 3 78 .08 0 70 20, 13 Shaker 0 80 .08 0 60 40, 14 Cymbal 0 72 1.6 0 45 10, 15 Cowbell 0 76 .4 0 45 40, 16 Cymbal 5 60 .9 0 65 5"},
  "House Kit": {group:"Drum Kits", hint:"Drum kit: a punchy kick with a click, a big clap, sizzling hats.",
            mode:5, kitKey:36/112, filterType:4,
            kit:"1 Kick 1 100 .45 0 62 55 18, 2 Rim 2 80 .05 0 60 80, 3 Snare 1 92 .22 0 55 65 10, 4 Clap 0 96 .3 0 55 55 10, 5 Snare 4 84 .16 0 70 70, 6 Tom -4 90 .35 0 55 25, 7 Hat 0 82 .08 1 60 40, 8 Tom 1 90 .3 0 55 25, 9 Hat 1 70 .05 1 70 45, 10 Tom 6 88 .28 0 55 25, 11 Hat -1 80 .42 1 58 45, 12 Clave 0 72, 13 Shaker 0 84 .09 0 65 45, 14 Cymbal 0 78 1.8 0 55 45, 15 Cowbell 2 70 .22 0 55 60, 16 Cymbal 4 66 1.1 0 70 25"},
  "Techno Kit": {group:"Drum Kits", hint:"Drum kit: driven hard: a rumbling kick, noisy clap, metal on top.",
            mode:5, kitKey:36/112, filterType:4,
            kit:"1 Kick 0 100 .55 0 75 50 62, 2 Rim -4 86 .05 0 40 90 45, 3 Snare -2 86 .2 0 75 60 45, 4 Clap -3 92 .26 0 40 35 45, 5 Snare 5 80 .1 0 90 80 50, 6 Tom -9 88 .4 0 70 30 50, 7 Hat -2 80 .06 1 55 25 25, 8 Tom -4 88 .35 0 70 30 50, 9 Hat 3 70 .035 1 75 60 25, 10 Tom 1 86 .3 0 70 30 50, 11 Hat -3 80 .34 1 50 30 25, 12 Clave -5 76 .07 0 30 60 40, 13 Shaker -2 82 .07 0 50 20 30, 14 Cymbal -4 76 1.8 0 50 35 25, 15 Cowbell -7 72 .16 0 30 70 45, 16 Cymbal 0 70 .8 0 60 10 25"},
  "Trap Kit": {group:"Drum Kits", hint:"Drum kit: a sliding-low kick, a cracking snare, tiny fast hats.",
            mode:5, kitKey:36/112, filterType:4,
            kit:"1 Kick -3 100 .9 0 45 65 35, 2 Rim 5 82 .04 0 75 90, 3 Snare 3 94 .17 0 60 95 25, 4 Clap 2 94 .22 0 65 70 15, 5 Snare 8 86 .12 0 70 90 20, 6 Tom -8 90 .7 0 40 10 25, 7 Hat 4 76 .035 1 72 35, 8 Tom -3 90 .6 0 40 10 25, 9 Hat 7 68 .025 1 85 50, 10 Tom 3 90 .5 0 40 10 25, 11 Hat 3 74 .28 1 70 40, 12 Clave 4 76 .06 0 80 50, 13 Shaker 5 80 .05 0 80 20, 14 Cymbal 2 78 2.2 0 70 60, 15 Cowbell 4 72 .3 0 65 50, 16 Cymbal 7 62 1 0 80 25"},
  "Dusty Kit": {group:"Drum Kits", hint:"Drum kit: from an old record: short, dull and crushed a little.",
            mode:5, kitKey:36/112, filterType:4, crsOn:1, crsBits:.62, crsRate:.74, crsMix:.55, fx1:10, fltOn:1, fltType:0, fltCut:.86, fltRes:.1, fx2:7,
            kit:"1 Kick 2 100 .22 0 42 35 38, 2 Rim -3 84 .05 0 35 60 30, 3 Snare -3 96 .19 0 48 35 42, 4 Clap -4 90 .18 0 30 30 30, 5 Snare 0 74 .09 0 60 25 30, 6 Tom -3 90 .28 0 35 40 30, 7 Hat -5 84 .06 1 35 65 20, 8 Tom 2 90 .25 0 35 40 30, 9 Hat -4 72 .035 1 40 70 20, 10 Tom 7 88 .22 0 35 40 30, 11 Hat -6 80 .26 1 32 65 20, 12 Clave -4 78 .06 0 25 50, 13 Shaker -5 86 .08 0 35 60 20, 14 Cymbal -5 68 1.1 0 35 65 20, 15 Cowbell -4 72 .15 0 30 40 25, 16 Cymbal -2 68 .7 0 45 45 20"},
  "Brush Kit": {group:"Drum Kits", hint:"Drum kit: soft and small, for jazz and ballads: a felt kick, brushes, a long ride.",
            mode:5, kitKey:36/112, filterType:4, reverbOn:1, reverbSend:.16, fx1:6,
            kit:"1 Kick 5 88 .25 0 14 12, 2 Rim 0 72 .06 0 30 40, 3 Snare 2 78 .24 0 82 12, 4 Shaker -7 84 .28 0 30 85, 5 Snare 5 72 .13 0 60 25, 6 Tom -2 84 .42 0 14 30, 7 Hat -3 70 .045 1 40 75, 8 Tom 3 84 .38 0 14 30, 9 Hat -2 62 .06 1 35 85, 10 Tom 8 82 .34 0 14 30, 11 Hat -3 66 .5 1 38 70, 12 Clave -7 66 .07 0 30 30, 13 Shaker 0 78 .1 0 45 70, 14 Cymbal -2 68 2.4 0 40 70, 15 Cowbell 7 58 .1 0 40 50, 16 Cymbal 3 66 1.5 0 62 30"},
  "Break Kit": {group:"Drum Kits", hint:"Drum kit: a live-sounding set with room: open kick, ringing snare, loose hats.",
            mode:5, kitKey:36/112, filterType:4, cpOn:1, cpThresh:.6, cpGain:.12, fx1:3, reverbOn:1, reverbSend:.1, fx2:6,
            kit:"1 Kick 4 100 .3 0 50 70 24, 2 Rim -1 84 .07 0 45 70 15, 3 Snare 2 98 .26 0 42 72 26, 4 Clap -2 84 .24 0 50 80 10, 5 Snare 2 72 .12 0 55 45 15, 6 Tom -4 92 .48 0 35 60 15, 7 Hat -2 82 .07 1 48 72 10, 8 Tom 2 92 .42 0 35 60 15, 9 Hat -1 72 .05 1 42 80 10, 10 Tom 7 90 .36 0 35 60 15, 11 Hat -2 80 .6 1 46 72 10, 12 Clave 2 70, 13 Shaker 0 84 .1 0 50 55, 14 Cymbal -1 72 2.2 0 45 70 10, 15 Cowbell 6 72 .2 0 60 70 10, 16 Cymbal 2 74 1.4 0 58 45 5"},
  "Electro Kit": {group:"Drum Kits", hint:"Drum kit: dry machine drums: a knocking kick, gated snare, zappy toms.",
            mode:5, kitKey:36/112, filterType:4,
            kit:"1 Kick 3 100 .3 0 90 30 20, 2 Rim 7 82 .04 0 90 50 10, 3 Snare -4 96 .28 0 35 85 20, 4 Clap 3 92 .2 0 75 20 15, 5 Snare 7 84 .2 0 30 60 20, 6 Tom -6 92 .4 0 100 0 15, 7 Hat 5 80 .05 1 62 0, 8 Tom 0 92 .36 0 100 0 15, 9 Hat 9 70 .03 1 75 0, 10 Tom 7 90 .32 0 100 0 15, 11 Hat 5 76 .3 1 60 0, 12 Clave 7 78 .05 0 90 10, 13 Shaker 3 82 .06 0 85 0, 14 Cymbal 3 76 1.2 0 65 0 10, 15 Cowbell 1 82 .28 0 50 75 10, 16 Cymbal 9 64 .5 0 80 0"},
  "Garage Kit": {group:"Drum Kits", hint:"Drum kit: tight and swinging: a short bouncing kick, a woody snare, bright shuffling hats.",
            mode:5, kitKey:36/112, filterType:4,
            kit:"1 Kick 5 100 .2 0 68 48 15, 2 Rim 4 86 .045 0 70 75 10, 3 Snare 7 92 .11 0 38 78 15, 4 Clap 4 90 .15 0 70 35 5, 5 Snare 10 78 .07 0 50 80 10, 6 Tom -2 88 .22 0 50 20, 7 Hat 3 80 .04 1 70 50, 8 Tom 4 88 .2 0 50 20, 9 Hat 5 72 .025 1 78 60, 10 Tom 10 86 .18 0 50 20, 11 Hat 2 78 .2 1 66 55, 12 Clave 5 80 .05 0 75 60, 13 Shaker 3 84 .06 0 75 35, 14 Cymbal 3 74 1.4 0 65 55, 15 Cowbell 5 70 .12 0 65 60, 16 Cymbal 6 66 .8 0 75 35"},
  "Latin Kit": {group:"Drum Kits", hint:"Drum kit: hand drums and wood: congas on the toms, clave, shakers, cowbell.",
            mode:5, kitKey:36/112, filterType:4, reverbOn:1, reverbSend:.12, fx1:6,
            kit:"1 Kick 3 96 .32 0 25 35 10, 2 Rim -5 86 .06 0 30 60, 3 Snare 5 84 .14 0 40 60, 4 Clap 2 84 .2 0 60 65, 5 Tom 14 88 .1 0 20 90 15, 6 Tom 4 92 .4 0 12 45, 7 Hat 2 74 .05 1 60 70, 8 Tom 8 92 .3 0 12 50, 9 Shaker 6 78 .04 1 85 10, 10 Tom 12 92 .22 0 12 65 10, 11 Shaker 2 82 .26 1 55 20, 12 Clave 2 92 .09 0 60 35, 13 Shaker 0 90 .1 0 60 50, 14 Cymbal 1 72 1.4 0 55 40, 15 Cowbell 3 86 .22 0 50 80 10, 16 Cowbell 8 78 .12 0 60 70"},
  "Arcade Kit": {group:"Drum Kits", hint:"Drum kit: from a game console: zaps and noise, crushed hard.",
            mode:5, kitKey:36/112, filterType:4, crsOn:1, crsBits:.32, crsRate:.68, crsMix:.8, fx1:10,
            kit:"1 Kick 7 100 .16 0 100 0 30, 2 Rim 9 80 .04 0 100 0 20, 3 Snare 5 92 .14 0 95 40 30, 4 Clap 7 84 .1 0 90 0 20, 5 Snare 12 82 .06 0 100 90 20, 6 Tom -3 90 .24 0 100 0 40, 7 Hat 8 80 .03 1 55 100, 8 Tom 5 90 .2 0 100 0 40, 9 Hat 12 72 .02 1 70 100, 10 Tom 12 88 .16 0 100 0 40, 11 Hat 6 78 .18 1 50 100, 12 Clave 12 78 .05 0 100 0 30, 13 Shaker 8 82 .04 0 80 0, 14 Cymbal 5 66 .9 0 40 100 20, 15 Cowbell 12 76 .12 0 80 0 20, 16 Cymbal 12 70 .3 0 60 100"},
};
let octave = 4;
const $ = id => document.getElementById(id);
const el = (tag, cls, html) => { const e = document.createElement(tag); if (cls) e.className = cls; if (html) e.innerHTML = html; return e; };

// ---- connection ----
let ws, outdated = false;
function send(bytes) { if (ws && ws.readyState === 1 && !outdated) ws.send(bytes); }
// Notes carry when they were played, in the board's clock, so that a recording can take the Wi-Fi
// lag off. The page learns the board's clock by pinging it once a second: of the last 10 answers,
// the quickest round trip gives the offset (the board answered half way through it).
const clock = {pings: new Map(), seen: [], offset: null, n: 0};
function ping() {
  if (!ws || ws.readyState !== 1) return clock.pings.clear();
  const id = ++clock.n >>> 0, d = new DataView(new ArrayBuffer(6));
  d.setUint8(0, MSG.PING); d.setUint32(2, id, true);
  clock.pings.set(id, performance.now());
  send(d.buffer);
}
function onPong(d) {
  const id = d.getUint32(1, true), t0 = clock.pings.get(id);
  if (t0 === undefined) return;
  clock.pings.delete(id);
  const rtt = performance.now() - t0;
  clock.seen.push({rtt, offset: d.getUint32(5, true) - (t0 + rtt / 2) * 1000});
  if (clock.seen.length > 10) clock.seen.shift();
  clock.offset = clock.seen.reduce((a, b) => b.rtt < a.rtt ? b : a).offset;
}
const boardTime = (ms = performance.now()) => clock.offset === null ? null : (((Math.round(ms * 1000 + clock.offset) % 2 ** 32) + 2 ** 32) % 2 ** 32);
function sendNote(bytes) {
  const t = boardTime(), d = new DataView(new ArrayBuffer(bytes.length + (t === null ? 0 : 4)));
  bytes.forEach((b, i) => d.setUint8(i, b));
  if (t !== null) d.setUint32(bytes.length, t, true);
  send(d.buffer);
}
const sendNoteOn = (ch, note, vel) => sendNote([MSG.NOTE_ON, ch, note, vel]);
const sendNoteOff = (ch, note) => sendNote([MSG.NOTE_OFF, ch, note]);
const sendPanic = () => send(Uint8Array.of(MSG.PANIC));
function sendBend(x) {                         // -1..1 = -2..+2 semitones
  const d = new DataView(new ArrayBuffer(4));
  d.setUint8(0, MSG.BEND); d.setUint8(1, CH);
  d.setInt16(2, Math.max(-8192, Math.min(8191, Math.round(x * 8192))), true);
  send(d.buffer);
}
function sendParams(ch, ids) {
  const d = new DataView(new ArrayBuffer(2 + 5 * ids.length));
  d.setUint8(0, MSG.PARAMS); d.setUint8(1, ch);
  ids.forEach((id, i) => { d.setUint8(2 + 5 * i, id); d.setFloat32(3 + 5 * i, state[rowOf(ch, id)][id], true); });
  send(d.buffer);
}
function sendPatch(type, name) { send(Uint8Array.of(type, CH, ...new TextEncoder().encode(name))); }
const textFrom = (d, at) => new TextDecoder().decode(new Uint8Array(d.buffer, at));

function connect() {
  ws = new WebSocket(`ws://${location.hostname || "192.168.4.1"}:81/`);
  ws.binaryType = "arraybuffer";
  ws.onopen = () => {
    $("dot").classList.add("on");
    clock.seen = []; clock.offset = null;
    for (let i = 0; i < 5; i++) setTimeout(ping, 100 * i);
  };
  ws.onmessage = e => {
    if (typeof e.data === "string") return;
    const d = new DataView(e.data);
    const type = d.getUint8(0);
    if (type === MSG.HELLO) {                  // the board's firmware must match this page
      outdated = d.getUint8(1) !== PROTOCOL || d.getUint8(2) !== PARAMS.length || d.getUint8(3) !== CHANNELS;
      if (outdated) showMeter("This page is older than the synth's firmware. Reload it.", true, "Reload this page");
      else { filesOnHello(); listenOnHello(); }
      return;
    }
    if (outdated) return;
    switch (type) {
      case MSG.STATE: {                        // one channel's settings: on connect, or after a patch load
        const ch = d.getUint8(1);
        if (ch >= STRIPS) break;
        const before = ch < CHANNELS && snapshot(ch);
        for (let i = 0; i < PARAMS.length; i++) show(ch, i, d.getFloat32(2 + 4 * i, true));
        if (before && !(ch in loading) && (!source[ch] || snapshot(ch).some((v, i) => Math.abs(v - before[i]) > 1e-6))) source[ch] = presetOf(ch);
        if (ch in loading) { if (source[ch]?.saved) source[ch].snap = snapshot(ch); delete loading[ch]; }
        showNames();
        if (ch === CH) showPicker();
        break;
      }
      case MSG.PARAMS: {                       // changed on another page or a MIDI controller
        const ch = d.getUint8(1);
        if (ch >= STRIPS) break;
        // A change made here and not sent yet wins (it is sent with the value then shown, so an
        // automation move that crossed it would otherwise be sent back to the board).
        for (let o = 2; o + 5 <= d.byteLength; o += 5)
          if (d.getUint8(o) < PARAMS.length && !pending.has(ch * 256 + d.getUint8(o))) show(ch, d.getUint8(o), d.getFloat32(o + 1, true));
        if (ch === CH) showPicker();
        break;
      }
      case MSG.PATCH_LIST: showPatchList(d.byteLength > 1 ? textFrom(d, 1).split("\n") : []); break;
      case MSG.SONG_LIST: filesOnSongList(d); break;
      case MSG.PLAYLISTS: listsOnMessage(d); break;
      case MSG.VOTE: voteShow(d.getUint8(1) - 1); break;
      case MSG.SAMPLE_LIST: samplerOnList(d); break;
      case MSG.KIT: kitOnMessage(d); break;
      case MSG.WORDS: wordsOnMessage(d); break;
      case MSG.TABLE_LIST: tablesOnList(d); break;
      case MSG.NOTICE: notice(textFrom(d, 2), d.getUint8(1) === 1); if (d.getUint8(1) === 1) loadFailed(); break;
      case MSG.METER: onMeter(d); break;
      case MSG.AUDIO: listenOnAudio(d); break;
      case MSG.PATTERN: rollOnPattern(d); break;
      case MSG.SEQ_EDIT: rollOnEdit(d); break;
      case MSG.SEQ_LENGTH: rollOnLength(d); break;
      case MSG.PLAYHEAD: rollOnPlayhead(d); break;
      case MSG.PLAYLIST: plOnList(d); break;
      case MSG.PL_EDIT: plOnEdit(d); break;
      case MSG.PL_MUTE: plOnMute(d); break;
      case MSG.AUTO: autoOnMsg(d); break;
      case MSG.PONG: onPong(d); break;
      case MSG.REC_NOTES: rollOnRecNotes(d); break;
      case MSG.MIDI_MAP: mmOnMap(d); break;
      case MSG.MIDI_HEARD: mmOnHeard(d); break;
      case MSG.MIDI_ACTION: mmOnAction(d); break;
      case MSG.K0: k0OnMsg(d); break;
      case MSG.EXTRA_NAMES: extrasOnNames(textFrom(d, 1)); break;
      case MSG.EXTRAS: extrasOnMsg(d); break;
      case MSG.LIVEFX_NAMES: liveOnNames(textFrom(d, 1)); break;
      case MSG.LIVEFX: liveOnMsg(d); break;
    }
  };
  ws.onclose = () => { $("dot").classList.remove("on"); showMeter("Not connected", true); setTimeout(connect, 1000); };
}

// ---- meter and notices ----
const levelBars = [];                          // channel -> elements whose height or opacity shows its level
function showMeter(text, warn = false, short = text) {   // all of it is in Setup, the short one at the top
  $("meter").textContent = text; $("cpu").textContent = short;
  for (const id of ["meter", "cpu"]) $(id).classList.toggle("warn", warn);
}
function onMeter(d) {
  const pct = o => d.getUint16(o, true) / 100;
  const cpu = pct(1), peak = pct(3), perVoice = pct(5), fx = pct(7);
  const voices = d.getUint8(9), maxVoices = d.getUint8(10), dropouts = d.getUint32(11, true);
  // After the channel levels: what the insert effects cost, and the second core's share of the work.
  const more = 15 + CHANNELS, inserts = pct(more), second = pct(more + 2);
  showMeter(`CPU ${cpu.toFixed(0)}% (peak ${peak.toFixed(0)}%)` + (second >= 0.5 ? ` + ${second.toFixed(0)}% on the second core` : "") +
    ` · ${voices}/${maxVoices} voices` + (voices ? ` · ${perVoice.toFixed(2)}% per voice` : "") +
    ` · mixer and effects ${fx.toFixed(1)}%` + (inserts >= 0.05 ? ` (inserts ${inserts.toFixed(1)}%)` : "") + ` · dropouts ${dropouts}`, peak >= 90, `CPU ${cpu.toFixed(0)}%`);
  for (let ch = 0; ch < CHANNELS; ch++) {
    const level = Math.min(1, d.getUint8(15 + ch) / 255);
    for (const b of levelBars[ch] || []) {
      if (b.parentNode.className === "bar") b.style.height = level * 100 + "%"; else b.style.opacity = level ? .35 + .65 * level : 0;
    }
  }
}
let noticeTimer;
function notice(text, warn = false) {
  const n = $("notice");
  n.textContent = text; n.className = "on" + (warn ? " warn" : "");
  clearTimeout(noticeTimer); noticeTimer = setTimeout(() => n.className = "", warn ? 5000 : 2500);
}

// ---- controls, built from the parameter table ----
const NAMES = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"];
const keyName = k => NAMES[k % 12] + (Math.floor(k / 12) - 1);   // MIDI key 60 is C4
function realValue(p, v) { return p.curve === "EXP" ? p.lo * Math.pow(p.hi / p.lo, v) : p.lo + (p.hi - p.lo) * v; }
function valueText(p, v) {
  const x = realValue(p, v);
  if (p.name === "glide" && v === 0) return "Off";      // the one knob whose bottom is Off (param_list.h)
  if (p.unit === "s") return x < 1 ? Math.round(x * 1000) + " ms" : x.toFixed(2) + " s";
  if (p.unit === "Hz") return x < 10 ? x.toFixed(2) + " Hz" : x < 1000 ? Math.round(x) + " Hz" : (x / 1000).toFixed(1) + " kHz";
  if (p.unit === "st") return (x > 0 ? "+" : "") + Math.round(x) + " st";
  if (p.unit === "n") return String(Math.round(x));   // a whole number
  if (p.unit === "key") return keyName(Math.round(x));
  if (p.unit === "%") return Math.round(x) + "%";
  if (p.unit === "x") return "x " + x.toFixed(3);
  if (p.unit === "dB") return (x > 0.05 ? "+" : "") + x.toFixed(1) + " dB";
  if (p.unit === ":1") return x.toFixed(x < 10 ? 1 : 0) + ":1";
  if (p.unit === "pan") return Math.abs(x) < 1 ? "C" : (x < 0 ? "L" : "R") + Math.round(Math.abs(x));
  return x.toFixed(1) + " " + p.unit;
}

// Every control on the page registers here. `ch` is the channel it shows, or null for the
// controls of the Synth tab, which show whichever channel is selected (MIXED: whichever strip).
const widgets = PARAMS.map(() => []);
function refresh(ch, id) {
  const row = rowOf(ch, id);
  for (const w of widgets[id]) if (row === chOf(w)) w.show(state[row][id]);
}
function show(ch, id, v) { state[rowOf(ch, id)][id] = v; refresh(ch, id); }

// Every control MIDI can move registers here too: right click, or a long press on a touch screen,
// opens its MIDI learn popup (midimap.js). kind 0 = a parameter, 1 = an action (midimap.js
// ACTION_NAMES); targets: what it does (learning maps the first); ch: the channel it shows (null: the
// selected one); host: where its mapped dot shows; band: a slider that shows the mapped range.
const NOT_LEARNABLE = ["cpuLimit", "outSpeaker", "outPhones", "outBrowser"];   // the board's, not for playing
const learnEls = [];
const chOf = r => r.ch === null ? CH : r.ch === MIXED ? STRIP : r.ch;
let learnHold = {};                             // a long press under way
function learnable(el, kind, targets, ch = null, host = el, band = null) {
  const r = {el, kind, targets, ch, host, band};
  if (kind === 0 && NOT_LEARNABLE.includes(PARAMS[targets[0]].name)) return r;
  learnEls.push(r);
  el.addEventListener("contextmenu", e => {
    if (e.mmDone) return;
    e.mmDone = true; e.preventDefault();
    learnOpen(r, e.clientX, e.clientY);
  });
  el.addEventListener("pointerdown", e => {
    if (e.pointerType === "mouse" || e.mmDone) return;
    e.mmDone = true;
    const id = targets[0], row = kind === 0 ? rowOf(chOf(r), id) : 0, before = kind === 0 ? state[row][id] : 0;
    clearTimeout(learnHold.t);
    learnHold = {x: e.clientX, y: e.clientY, t: setTimeout(() => {
      if (kind === 0 && state[row][id] !== before) setParam(row, id, before);   // a touch on a slider moved it
      learnHold.fired = performance.now();
      navigator.vibrate?.(15);
      learnOpen(r, learnHold.x, learnHold.y);
    }, 500)};
  });
  return r;
}
addEventListener("pointerdown", () => { learnHold.fired = 0; }, true);
addEventListener("pointermove", e => { if (Math.hypot(e.clientX - learnHold.x, e.clientY - learnHold.y) > 6) clearTimeout(learnHold.t); }, true);
for (const t of ["pointerup", "pointercancel"]) addEventListener(t, () => clearTimeout(learnHold.t), true);
// The click that ends a long press does not also press the button.
addEventListener("click", e => { if (learnHold.fired && performance.now() - learnHold.fired < 1500) { learnHold.fired = 0; e.preventDefault(); e.stopPropagation(); } }, true);

const pending = new Map();                     // changes waiting for the next animation frame
function flush() {
  const byChannel = {};
  for (const [ch, id] of pending.values()) (byChannel[ch] = byChannel[ch] || []).push(id);
  pending.clear();
  for (const ch in byChannel) sendParams(+ch, byChannel[ch]);
}
function setParam(ch, id, v) {                 // a change made here: show it, then tell the board
  show(ch, id, v);
  if (ch === CH && inPatch.has(id)) showPicker();
  if (!pending.size) requestAnimationFrame(flush);
  pending.set(ch * 256 + id, [ch, id]);
}

// The step of a slider for a parameter: whole semitones, keys and counts.
const stepOf = p => p.unit === "st" || p.unit === "key" || p.unit === "n" ? 1 / (p.hi - p.lo) : 0.001;
// Wires a slider to a parameter. Double-click puts it back to its default.
function bindSlider(input, out, id, ch) {
  const p = PARAMS[id], at = () => chOf({ch});
  input.min = 0; input.max = 1; input.step = stepOf(p);
  input.oninput = () => setParam(at(), id, +input.value);
  input.ondblclick = () => setParam(at(), id, p.def);
  widgets[id].push({ch, show: v => { if (+input.value !== v) input.value = v; if (out) out.textContent = valueText(p, v); input.title = p.label + " " + valueText(p, v); }});
  return learnable(input, 0, [id], ch, input.parentElement, input);
}
// Wires an on/off button to a two-choice parameter.
function bindToggle(button, id, ch) {
  button.onclick = () => setParam(ch, id, state[ch][id] >= .5 ? 0 : 1);
  widgets[id].push({ch, show: v => button.classList.toggle("sel", v >= .5)});
  learnable(button, 0, [id], ch);
}

// Wires a drop-down list to a parameter with choices.
function bindSelect(select, id, ch) {
  PARAMS[id].choices.forEach((name, i) => select.add(new Option(name, i)));
  select.onchange = () => setParam(chOf({ch}), id, +select.value);
  widgets[id].push({ch, show: v => { select.value = Math.round(v); }});
  learnable(select, 0, [id], ch, select.parentElement);
}

// ---- controls ----
// One control for a parameter, without its name: a slider with its value, a few choices as a row of buttons, more
// as a drop-down list (`list`: always a list, for the narrow columns of a table).
function makeControl(id, ch, list = false) {
  const p = PARAMS[id], cell = el("div", "cell");
  cell.dataset.param = p.name;
  if (p.curve !== "ENUM") {
    cell.innerHTML = `<input type="range"><output></output>`;
    cell.classList.add("s");
    bindSlider(cell.firstChild, cell.lastChild, id, ch);
  } else if (list || p.choices.join("").length > 16) {
    cell.append(el("select"));
    bindSelect(cell.firstChild, id, ch);
  } else {
    cell.classList.add("seg");
    const buttons = p.choices.map((name, i) => {
      const b = el("button", "", name);
      b.onclick = () => setParam(chOf({ch}), id, i);
      cell.append(b);
      return b;
    });
    widgets[id].push({ch, show: v => buttons.forEach((b, i) => b.classList.toggle("sel", i === Math.round(v)))});
    learnable(cell, 0, [id], ch);
  }
  return cell;
}
function card(title, cls = "") { return el("div", "card " + cls, `<h3>${title}</h3>`); }
function field(name, control) {                // a name and what it names, side by side
  const row = el("div", "field", `<span>${name}</span>`);
  row.append(control);
  if (control.dataset.param) row.dataset.param = control.dataset.param;
  return row;
}
function addField(box, id, ch, name = PARAMS[id].label) {
  const row = field(name, makeControl(id, ch));
  learnable(row, 0, [id], ch, row.lastChild);   // its name too, not only the slider or buttons
  box.append(row);
  return row;
}
// A round knob: drag it up or down (with Shift finely), turn the mouse wheel on it, double-click for the default.
function knob(id, ch) {
  const p = PARAMS[id], k = el("div", "knob"), both = p.lo < 0, at = () => rowOf(chOf({ch}), id);
  k.tabIndex = 0;
  k.setAttribute("role", "slider"); k.setAttribute("aria-label", p.label);
  const put = v => setParam(at(), id, Math.max(0, Math.min(1, v)));
  let from = null;
  k.onpointerdown = e => { if (e.button) return; from = {y: e.clientY, v: state[at()][id]}; k.setPointerCapture(e.pointerId); };
  k.onpointermove = e => {
    if (!from) return;
    const v = from.v + (from.y - e.clientY) / (e.shiftKey ? 800 : 140);
    if (e.clientY !== from.y) put(both && Math.abs(v - .5) < .02 ? .5 : v);
  };
  k.onpointerup = k.onpointercancel = () => { from = null; };
  k.ondblclick = () => put(p.def);
  k.addEventListener("wheel", e => { e.preventDefault(); put(state[at()][id] - Math.sign(e.deltaY) * .02); }, {passive: false});
  k.onkeydown = e => { const by = {ArrowUp: .02, ArrowRight: .02, ArrowDown: -.02, ArrowLeft: -.02}[e.key]; if (by) { e.preventDefault(); e.stopPropagation(); put(state[at()][id] + by); } };
  widgets[id].push({ch, show: v => {
    const a = both ? Math.min(v, .5) : 0, b = both ? Math.max(v, .5) : v;
    k.style.setProperty("--a", a * 270 + (both ? -4 : 0) + "deg"); k.style.setProperty("--b", b * 270 + (both ? 4 : 0) + "deg");
    k.dataset.t0 = `${p.label} ${valueText(p, v)}`;
    k.title = k.dataset.t0;
    k.setAttribute("aria-valuetext", valueText(p, v));
  }});
  learnable(k, 0, [id], ch);
  return k;
}

// ---- the Sound window: the whole patch on one page ----
// What several parts have in common is a table, with a column for each part (the oscillators, the envelopes ...) and
// the settings' names said once; the rest are boxes. patchBoxes: a parameter group's box. A group that is not named
// here gets a box of its own, so nothing in param_list.h can go missing.
const patchBoxes = {}, globalBoxes = {}, insertBoxes = {};
const sound = $("sound"), placed = new Set(["Mod matrix"]), soundTables = [];
const patchIds = group => PARAMS.map((_, id) => id).filter(id => PARAMS[id].scope === "P" && PARAMS[id].group === group);
function patchBox(group, title = group) {
  const box = patchBoxes[group] = card(title);
  placed.add(group);
  for (const id of patchIds(group)) addField(box, id, null);
  return box;
}
function patchTable(title, groups, heads, skip = []) {
  const box = card(title), table = el("div", "table"), rows = {};
  table.style.setProperty("--n", groups.length);
  table.append(el("div", "tr th", "<span></span>" + heads.map(h => `<span>${h}</span>`).join("")));
  groups.forEach((group, col) => {
    placed.add(group);
    for (const id of patchIds(group)) {
      const p = PARAMS[id];
      if (skip.includes(p.name)) continue;
      const row = rows[p.label] ??= table.appendChild(el("div", "tr", `<span>${p.label}</span>` + "<div></div>".repeat(groups.length)));
      row.children[col + 1].replaceWith(makeControl(id, null, true));
    }
  });
  box.append(table);
  return box;
}
const OSC_BOXES = ["Oscillator 1", "Oscillator 2", "Oscillator 3"];
const voiceBar = card("Voice", "bar wide");
for (const id of [...patchIds("Voice"), ...patchIds("FM")]) addField(voiceBar, id, null);
placed.add("Voice"); placed.add("FM");
// The three modes that play a sample stand together at the end of the list. (Their numbers stay: songs keep them.)
const modeList = voiceBar.querySelector('[data-param="mode"] select') || voiceBar.querySelector("select"), sampleModes = document.createElement("optgroup");
sampleModes.label = "Samples & drums";
sampleModes.append(...[...modeList.options].filter(o => ["Sampler", "Drum kit", "Granular"].includes(o.text)));
modeList.append(sampleModes);
const oscTable = patchTable("Oscillators", OSC_BOXES, ["1", "2", "3"]);
const opTable = patchTable("Operators", [1, 2, 3, 4].map(n => "Operator " + n), ["1", "2", "3", "4"]);
opTable.classList.add("wide");
const left = el("div", "main"), right = el("div", "aside");
left.append(patchBox("Words"));
for (const g of ["Granular", "Sampler", "Drum kit", "Pluck", "Modal"]) left.append(patchBox(g));
left.append(oscTable);
for (const g of ["Wavetable", "Formant", "Mix", "Unison"]) right.append(patchBox(g));
const filterBox = patchBox("Filter");
addField(filterBox, ID.filterEnv, null, "Envelope");
const envTable = patchTable("Envelopes", ["Amp envelope", "Filter envelope", "Mod envelope 1", "Mod envelope 2"], ["Volume", "Filter", "Mod 1", "Mod 2"], ["filterEnv"]);
envTable.lastChild.classList.add("stacked");    // four columns: the values under the sliders
const lfoTable = patchTable("LFOs", ["LFO 1", "LFO 2"], ["1", "2"]);
const matrixBox = card("Movement");
matrixBox.title = "What moves what: a source, where it goes, and how much";
left.append(envTable, matrixBox);
right.append(filterBox, lfoTable);
[filterBox, envTable, lfoTable, matrixBox].forEach((b, i) => b.style.order = i + 1);   // in one narrow column; in two, as here
sound.append(voiceBar, opTable, left, right);
for (const p of PARAMS) if (p.scope === "P" && !placed.has(p.group)) right.append(patchBox(p.group));

// The matrix: a line for each slot in use (source, destination, amount), and Add for one more.
const matrixRows = [], matrixOpen = new Set();   // opened by Add, not set yet
for (let n = 1; ID["m" + n + "Src"] !== undefined; n++) {
  const [src, dst, amt] = ["Src", "Dst", "Amt"].map(x => ID["m" + n + x]);
  const row = el("div", "slot", `<select title="Source"></select><select title="Destination"></select><div class="cell s"><input type="range"><output></output></div><button class="x" title="Remove">&#10005;</button>`);
  bindSelect(row.children[0], src, null);
  bindSelect(row.children[1], dst, null);
  bindSlider(row.children[2].firstChild, row.children[2].lastChild, amt, null);
  row.lastChild.onclick = () => { matrixOpen.delete(n); setParam(CH, src, 0); setParam(CH, dst, 0); setParam(CH, amt, .5); showMatrix(); };
  for (const id of [src, dst]) widgets[id].push({ch: null, show: () => showMatrix()});
  matrixBox.append(row);
  matrixRows.push({row, n, used: () => state[CH][src] > 0 || state[CH][dst] > 0});
}
const matrixAdd = matrixBox.appendChild(el("button", "", "+ Add"));
function showMatrix() {
  let free = 0;
  for (const r of matrixRows) {
    r.row.hidden = !r.used() && !matrixOpen.has(r.n);
    if (r.row.hidden) free++;
  }
  matrixAdd.hidden = !free;
}
matrixAdd.onclick = () => { matrixOpen.add(matrixRows.find(r => r.row.hidden).n); showMatrix(); };

// Only the boxes that the patch's Mode uses show, and in them only what does something. A plucked string has no
// oscillators, but oscillator 1's Octave, Semitone and Fine tune it, so those three stay, as "Tuning". By Mode:
// its boxes, how many columns of the oscillator table, and the settings that do nothing.
const WAVES = ["o1Wave", "o1Width", "o1Bend", "o2Wave", "o2Width", "o2Sync", "o3Wave", "o3Width"], ONE = ["o1Wave", "o1Width", "o1Level", "o1Bend"];
const MODES = [
  {boxes: ["Mix", "Unison"], osc: 3}, {boxes: ["FM"], osc: 0}, {boxes: ["Pluck"], osc: 1, unused: ONE},
  {boxes: ["Wavetable", "Mix", "Unison"], osc: 3, unused: WAVES}, {boxes: ["Sampler"], osc: 1, unused: ONE}, {boxes: ["Drum kit"], osc: 0},
  {boxes: ["Formant", "Mix", "Unison"], osc: 3}, {boxes: ["Modal"], osc: 1, unused: ONE},
  {boxes: ["Granular", "Sampler"], osc: 1, unused: [...ONE, "smpStart", "smpEnd", "smpLoop", "smpLoopAt", "smpPlay", "smpFit", "smpBeats", "smpFade", "smpSlice", "smpDetail"]},
  {boxes: ["Words", "Formant"], osc: 1, unused: [...ONE, "voVowel"]}];
const MODE_BOXES = [...new Set(MODES.flatMap(m => m.boxes))].filter(g => g !== "FM");
function showMode(mode) {
  const m = MODES[Math.round(mode)] || MODES[0], unused = m.unused || [], fm = m.boxes.includes("FM");
  for (const g of MODE_BOXES) patchBoxes[g].hidden = !m.boxes.includes(g);
  opTable.hidden = !fm;
  for (const f of voiceBar.querySelectorAll(".field")) if (PARAMS[ID[f.dataset.param]].group === "FM") f.hidden = !fm;
  for (const g of ["Sampler", "Formant"]) for (const f of patchBoxes[g].children) if (f.dataset.param) f.hidden = unused.includes(f.dataset.param);
  oscTable.hidden = !m.osc;
  oscTable.firstChild.textContent = m.osc === 1 ? "Tuning" : "Oscillators";
  (m.osc === 1 ? right : left).prepend(oscTable);
  oscTable.classList.toggle("one", m.osc === 1);
  for (const row of oscTable.lastChild.children) {
    let any = row.classList.contains("th");
    [...row.children].slice(1).forEach((c, i) => {
      const on = i < m.osc && (!c.dataset.param || !unused.includes(c.dataset.param));
      c.classList.toggle("off", !on);
      if (on && c.dataset.param) any = true;
    });
    row.hidden = !any;
  }
}
widgets[ID.mode].push({ch: null, show: showMode});
bindSlider($("wheel"), $("wheelOut"), ID.modWheel, null).host = $("wheelBox");

// ---- the other windows' settings ----
// The link by which the matrix synth shows what the e-ink synth plays (matrixlink.h; /link says how it stands).
// Ensemble (ensemblelink.h): the same card, with the channels that the second synth plays (the e-ink synth has the song).
function linkBox(id) {
  const box = $("setup").appendChild(card("Synth link")), now = el("div", "note"), ens = el("div", "note"), look = async () => {
    if (document.hidden || !box.offsetParent) return;
    let lines = [];
    try { lines = (await (await fetch("/link", {cache: "no-store"})).text()).split("\n"); } catch (e) {}
    now.textContent = lines[0] || "";
    ens.textContent = lines.find(l => l.startsWith("Ensemble: ")) || "";
  };
  addField(box, id, 0);
  box.append(now, el("div", "note", "The matrix synth shows what the e-ink synth plays. Both on the same Wi-Fi with the link on: they find each other."));
  addField(box, ID.ensOn, 0);
  box.append(ens, el("div", "note", "Two synths play one song. On for both; the e-ink synth has the song, and its Setup says which channels the second one plays. Drum kits, samples, words and imported wavetables stay on the e-ink synth."));
  const chans = box.appendChild(el("div", "einkOnly"));
  for (let ch = 0; ch < 8; ch++) addField(chans, ID.ensCh, ch, "Channel " + (ch + 1));
  setInterval(look, 3000);
}
// The effects are the mixer parameters outside the strip itself: a box each, for the selected strip. What is global
// goes to Setup, but for the tempo (at the top), the volume (the master's fader), the reverb's room (in the Reverb
// box) and the swing and time signature (under the channels). Displays: the older board's (extras.js hides them).
const IN_RACK = {swing: "Swing", sigUnit: "of"};
PARAMS.forEach((p, id) => {
  if (p.scope === "M" && p.group !== "Mixer" && p.group !== "Chain") {
    const box = insertBoxes[p.group] ??= $("inserts").appendChild(card(p.group, "fx"));
    if (p.label !== "Effect") addField(box, id, MIXED);
  }
  if (p.scope !== "G" || p.name === "tempo" || p.name === "volume" || p.group === "Reverb") return;
  if (p.name === "sigBeats") {                // a number to pick, where a slider has no room
    const s = el("select"), cell = el("div", "cell");
    for (let n = p.lo; n <= p.hi; n++) s.add(new Option(n, n));
    s.onchange = () => setParam(0, id, (s.value - p.lo) / (p.hi - p.lo));
    widgets[id].push({ch: 0, show: v => { s.value = Math.round(realValue(p, v)); }});
    cell.dataset.param = p.name;
    cell.append(s);
    $("rackFoot").append(field("Beats", cell));
    return;
  }
  if (p.name in IN_RACK) { $("rackFoot").append(field(IN_RACK[p.name], makeControl(id, 0, true))); return; }
  if (p.name === "cpuLimit") { $("meter").before(addField($("cpuCard"), id, 0, "Limit")); return; }
  if (p.group === "MIDI clock") { $("midiStatus").before(addField($("midiCard"), id, 0, p.label + " clock")); return; }
  if (p.name === "ensOn") return;             // in linkBox
  if (p.name === "linkOn") { linkBox(id); return; }
  if (p.name === "songNext") { $("plsNow").after(addField($("plsCard"), id, 0)); return; }
  if (p.group === "Spare") return;            // places in the list with nothing behind them (param_list.h)
  const box = globalBoxes[p.group] ??= $("setup").appendChild(card(p.group === "Output" ? "Sound out" : p.group, p.name.startsWith("dsp") ? "older" : ""));
  addField(box, id, 0);
});
insertBoxes["Reverb"].append(el("div", "note", "The room, shared by every reverb"));
for (const id of [ID.reverbType, ID.reverbSize, ID.reverbDamp]) addField(insertBoxes["Reverb"], id, 0);
$("cpu").onclick = () => openWin("Setup");
$("openPins").onclick = () => openWin("Pins");

// ---- a strip's chain of effects ----
// Slots 1-6 hold the numbers of the effects in the order the sound goes through them; each effect
// can be in a chain once. Its on/off switch is the first parameter of its group.
const SLOTS = [1, 2, 3, 4, 5, 6].map(n => ID["fx" + n]);
const FX_NAMES = PARAMS[SLOTS[0]].choices;
const fxGroup = n => FX_NAMES[n] === "Filter" ? "Filter effect" : FX_NAMES[n];   // the voice has a Filter box too
const fxOn = n => PARAMS.findIndex(p => p.scope === "M" && p.group === fxGroup(n) && p.label === "Effect");
const chainOf = strip => SLOTS.map(id => Math.round(state[strip][id])).filter(n => n > 0);
function setChain(strip, chain) { SLOTS.forEach((id, i) => { if (state[strip][id] !== (chain[i] || 0)) setParam(strip, id, chain[i] || 0); }); }
const fxHeads = FX_NAMES.map((name, n) => {     // each box's title line: on or off, its name, its place in the chain
  if (!n) return null;
  const h = insertBoxes[fxGroup(n)].firstChild, id = fxOn(n);
  h.innerHTML = `<button class="switch" role="switch"></button><span>${name}</span><button title="Earlier in the chain">&#9650;</button><button title="Later in the chain">&#9660;</button><button title="Remove ${name}">&#10005;</button>`;
  const [sw, , up, down, x] = h.children;
  sw.onclick = () => setParam(STRIP, id, state[STRIP][id] >= .5 ? 0 : 1);
  learnable(sw, 0, [id], MIXED);
  const move = by => { const c = chainOf(STRIP), i = c.indexOf(n); c.splice(i, 1); c.splice(i + by, 0, n); setChain(STRIP, c); };
  up.onclick = () => move(-1);
  down.onclick = () => move(1);
  x.onclick = () => { setParam(STRIP, id, 0); setChain(STRIP, chainOf(STRIP).filter(y => y !== n)); };
  return {sw, up, down};
});
$("fxAdd").onchange = () => {
  const n = +$("fxAdd").value;
  if (n) { setParam(STRIP, fxOn(n), 1); setChain(STRIP, [...chainOf(STRIP), n]); }
};
function showChain() {
  const chain = chainOf(STRIP), add = $("fxAdd");
  for (let n = 1; n < FX_NAMES.length; n++) {
    const box = insertBoxes[fxGroup(n)], at = chain.indexOf(n), on = state[STRIP][fxOn(n)] >= .5, h = fxHeads[n];
    box.hidden = at < 0;
    box.style.order = at;
    box.classList.toggle("off", !on);
    h.sw.classList.toggle("sel", on);
    h.sw.title = on ? "Turn it off (it stays in the chain)" : "Turn it on";
    h.sw.setAttribute("aria-checked", on);
    h.up.disabled = at <= 0;
    h.down.disabled = at === chain.length - 1;
  }
  add.replaceChildren(new Option("+ Add effect", 0));
  FX_NAMES.forEach((name, n) => { if (n && !chain.includes(n)) add.add(new Option(name, n)); });
  add.hidden = chain.length >= SLOTS.length;
}
let chainDue = false;
function chainSoon() {                         // a preset moves many slots at once: draw once
  if (chainDue) return;
  chainDue = true;
  requestAnimationFrame(() => { chainDue = false; showChain(); });
}
for (const id of [...SLOTS, ...FX_NAMES.map((_, n) => n).slice(1).map(fxOn)]) widgets[id].push({ch: MIXED, show: chainSoon});

// ---- channels and the mixer ----
const chanButtons = [], strips = [];
const chHue = ch => [210, 25, 130, 285, 50, 335, 170, 95, 0][ch];   // each channel's colour (its button, its ghost notes)
const chColor = (ch, a = 1) => `hsl(${chHue(ch)} 65% 62% / ${a})`;
const oneInk = color => `var(--one, ${color})`;   // for elements: a black and white skin sets --one
$("strips").append(el("div", "stripNames", "<span>Pan</span><span>FX 1</span><span>FX 2</span>"));
for (let ch = 0; ch < STRIPS; ch++) {          // the channels, FX 1 and FX 2 (what is sent to them, through their own chain), the master
  const channel = ch < CHANNELS, master = ch === MASTER;
  const s = el("div", "strip" + (channel ? "" : " fxStrip"),
    `<button class="name">${stripName(ch)}<i></i></button><div class="knobs"></div>` +
    `<div class="ms"><button class="m" title="Mute">M</button><button class="s" title="Solo">S</button></div>` +
    `<div class="fader">${channel ? `<div class="bar"><i></i></div>` : ""}<input type="range" class="level"></div><output class="levelOut"></output>`);
  const q = c => s.querySelector(c);
  q(".name").onclick = () => channel ? selectChannel(ch) : selectStrip(ch);
  bindSlider(q(".level"), q(".levelOut"), master ? ID.volume : ID.level, master ? 0 : ch);   // the master's is the synth's Volume
  if (!master) q(".knobs").append(knob(ID.pan, ch));
  if (channel) q(".knobs").append(knob(ID.send1, ch), knob(ID.send2, ch));
  if (master) q(".m").remove(); else bindToggle(q(".m"), ID.mute, ch);
  if (channel) bindToggle(q(".s"), ID.solo, ch); else q(".s").remove();
  s.style.borderTopColor = channel ? oneInk(chColor(ch)) : "";
  $("strips").append(s); strips.push(s);
  if (!channel) continue;
  const b = el("button", "", `${stripName(ch)}<i></i>`);   // on a phone: the channels in the header
  b.onclick = () => selectChannel(ch);
  learnable(b, 1, [6, 4, 5]);                  // Channel: a knob picks it, a pad steps on
  b.style.boxShadow = `inset 0 3px 0 ${oneInk(chColor(ch))}`;
  $("chans").append(b); chanButtons.push(b);
  levelBars[ch] = [q(".bar i"), b.querySelector("i"), q(".name i")];
}
function selectStrip(strip) {                  // whose effects show
  STRIP = strip;
  strips.forEach((s, i) => s.classList.toggle("cur", i === strip));
  showNames();
  PARAMS.forEach((p, id) => { if (p.scope === "M") refresh(strip, id); });
  showChain();
  mmBadges();
}
function selectChannel(ch) {
  allOff();
  CH = ch;
  matrixOpen.clear();
  chanButtons.forEach((b, i) => b.classList.toggle("sel", i === ch));
  PARAMS.forEach((p, id) => { if (p.scope === "P") refresh(ch, id); });
  selectStrip(ch);
  showPicker();
  rollDraw();
}
for (let ch = 0; ch < STRIPS; ch++) PARAMS.forEach((p, id) => refresh(ch, id));


// ---- the preset picker: built-in presets and the patches saved on the synth ----
// Picking a preset or a saved patch sets the channel's patch and its chain of effects
// (PATCH_IDS, the same as a patch file holds: inPatchFile in store.cpp). The strip's level, pan,
// mute, solo and sends and the wheel stay as they are.
const NOT_IN_PATCH = ["level", "pan", "mute", "solo", "send1", "send2", "modWheel", "ensCh"];
const PATCH_IDS = PARAMS.map((p, id) => id).filter(id => PARAMS[id].scope === "P" || (PARAMS[id].scope === "M" && !NOT_IN_PATCH.includes(PARAMS[id].name)));
const inPatch = new Set(PATCH_IDS);
// What each channel was last set from, on this page only: {name, saved, made, snap} (made: by the Claude tab), snap being the
// values it set (null while a saved patch is on its way). The picker shows "name *" once they differ.
const source = Array(CHANNELS).fill(null);
const loading = {};                            // channel -> a saved patch asked for, until its settings arrive
let savedNames = [];
const picker = $("presetList"), placeholder = new Option("", "");
placeholder.hidden = true;
const snapshot = ch => PATCH_IDS.map(id => state[ch][id]);
const entryOf = s => (s.saved ? "s:" : s.made ? "m:" : "p:") + s.name;
function edited(ch) {
  const s = source[ch];
  return !!(s && s.snap) && PATCH_IDS.some((id, i) => Math.abs(state[ch][id] - s.snap[i]) > 1e-6);
}
// The built-in preset that a channel's settings are, for a sound that was not picked on this page; null if none.
function presetOf(ch) {
  const same = ([, preset]) => (!preset.kit || kitSame(kitRead(preset.kit, kitDefaults()), kits[ch])) && PATCH_IDS.every(id => Math.abs(state[ch][id] - (PARAMS[id].name in preset ? preset[PARAMS[id].name] : PARAMS[id].def)) < 1e-4);
  const found = Object.entries(PRESETS).find(same);
  return found ? {name: found[0], saved: false, snap: snapshot(ch)} : null;
}
const soundName = ch => source[ch] ? source[ch].name + (edited(ch) ? " *" : "") : PARAMS[ID.mode].choices[Math.round(state[ch][ID.mode])];
function showNames() {                         // wherever a channel's sound is named
  $("insertsTitle").textContent = `Effects of ${STRIP < CHANNELS ? `${stripName(STRIP)} ${soundName(STRIP)}` : stripName(STRIP)}`;
  strips.forEach((s, i) => { if (i < CHANNELS) s.firstChild.firstChild.data = `${stripName(i)} ${soundName(i)}`; });
  winNames();
  browserMark();
  rackDraw();
  if (winsReady) plDraw();                     // its rows have the sounds' names
}
function buildPicker() {
  picker.innerHTML = "";
  picker.add(placeholder);
  const group = (label, entries) => {
    const g = document.createElement("optgroup");
    g.label = label;
    for (const [text, value] of entries) g.appendChild(new Option(text, value));
    picker.appendChild(g);
  };
  for (const label of PRESET_GROUPS) group(label, Object.keys(PRESETS).filter(n => PRESETS[n].group === label).map(n => [n, "p:" + n]));
  if (savedNames.length) group("Saved", savedNames.map(n => [n, "s:" + n]));
  showPicker();
  browserDraw();
}
// Shows the selected channel's source: its entry, or a "name *" line when it was edited since.
function showPicker() {
  const s = source[CH], changed = edited(CH);
  picker.value = s && !changed ? entryOf(s) : "";
  if (picker.value === "") { placeholder.text = s ? s.name + (changed ? " *" : "") : "(choose a preset)"; picker.value = ""; }
  $("patchDelete").disabled = !(s && s.saved);
  $("presetHint").textContent = s ? (s.saved ? "Saved on the synth" : s.made ? "Made by Claude" : PRESETS[s.name].hint) + (changed ? " (edited)" : "") : "";
  showNames();
}
function pick(value) {
  const name = value.slice(2);
  if (value.startsWith("s:")) {
    loading[CH] = name;
    source[CH] = {name, saved: true, snap: null};
    sendPatch(MSG.PATCH_LOAD, name);
  } else if (value.startsWith("p:")) {
    const preset = PRESETS[name];
    if (preset.kit) kitPut(CH, kitRead(preset.kit, kitDefaults()));   // before the settings, so that all know the preset by them
    for (const id of PATCH_IDS) show(CH, id, PARAMS[id].name in preset ? preset[PARAMS[id].name] : PARAMS[id].def);
    sendParams(CH, PATCH_IDS);
    source[CH] = {name, saved: false, snap: snapshot(CH)};
  }
  showPicker();
}
function loadFailed() {                        // a refused load: the channel kept what it had
  for (const ch in loading) { source[ch] = null; delete loading[ch]; }
  showPicker();
}
function stepPicker(by) {
  const values = [...picker.options].map(o => o.value).filter(v => v);
  const at = source[CH] ? values.indexOf(entryOf(source[CH])) : -1;
  pick(values[at < 0 ? (by > 0 ? 0 : values.length - 1) : (at + by + values.length) % values.length]);
}
picker.onchange = () => pick(picker.value);
// Letters still play notes while the picker has the focus, instead of jumping to a preset.
picker.addEventListener("keydown", e => { if (e.key.length === 1 && !e.ctrlKey && !e.metaKey && !e.altKey) e.preventDefault(); });
$("presetPrev").onclick = () => stepPicker(-1);
$("presetNext").onclick = () => stepPicker(1);
learnable($("presetPrev"), 1, [2]);
learnable($("presetNext"), 1, [3]);
function showPatchList(names) {
  savedNames = names;
  for (let ch = 0; ch < CHANNELS; ch++) if (source[ch]?.saved && !names.includes(source[ch].name)) { source[ch] = null; delete loading[ch]; }
  buildPicker();
  if (typeof filesShowPatches === "function") filesShowPatches(names);
}
showPatchList([]);
$("patchSave").onclick = () => {
  const s = source[CH];
  let name = s?.saved || s?.made ? s.name : "";
  for (let n = 1; !name || (savedNames.includes(name) && !s?.saved); n++) name = `${s ? s.name : "Patch"} ${n + (s ? 1 : 0)}`;
  name = prompt(`Save ${channelName(CH)}'s sound on the synth as:`, name)?.trim();
  if (!name) return;
  if (!/^[A-Za-z0-9 _-]{1,24}$/.test(name)) return notice("Patch names are 1 to 24 letters, digits, spaces, - or _", true);
  if (savedNames.includes(name) && !confirm(`Replace the saved patch "${name}"?`)) return;
  sendPatch(MSG.PATCH_SAVE, name);
  source[CH] = {name, saved: true, snap: snapshot(CH)};
  showPicker();
};
$("patchDelete").onclick = () => {
  const s = source[CH];
  if (s?.saved && confirm(`Delete the saved patch "${s.name}"?`)) sendPatch(MSG.PATCH_DELETE, s.name);
};

$("panic").onclick = () => { sendPanic(); held.clear(); for (const k in noteCount) delete noteCount[k]; sustained.clear(); for (const k of Object.values(keyEls)) k.classList.remove("down"); };
function setOctave(o) { allOff(); octave = Math.max(1, Math.min(7, o)); $("oct").textContent = "Oct " + octave; buildKeys(); }
$("octDown").onclick = () => setOctave(octave - 1);
$("octUp").onclick = () => setOctave(octave + 1);

// ---- keyboard ----
const keysEl = $("keys");
let keyEls = {};
const held = new Map();       // source (pointer id or computer key) -> midi note (always on channel CH)
const noteCount = {};         // note -> how many sources hold it
function press(src, note, vel = 100) {
  if (held.get(src) === note) return;
  release(src);
  held.set(src, note);
  noteCount[note] = (noteCount[note] || 0) + 1;
  if (noteCount[note] === 1) { sendNoteOn(CH, note, vel); keyEls[note]?.classList.add("down"); }
}
function release(src) {
  if (!held.has(src)) return;
  const note = held.get(src); held.delete(src);
  if (--noteCount[note] === 0) { sendNoteOff(CH, note); keyEls[note]?.classList.remove("down"); }
}
function allOff() { for (const src of [...held.keys()]) release(src); }
function buildKeys() {
  keysEl.innerHTML = ""; keyEls = {};
  const whites = Math.max(8, Math.min(22, Math.round(keysEl.clientWidth / 52)));
  const W = 100 / whites;
  const pattern = [0, 2, 4, 5, 7, 9, 11];
  const base = 12 * (octave + 1);  // C of the current octave
  for (let i = 0; i < whites; i++) {
    const note = base + 12 * Math.floor(i / 7) + pattern[i % 7];
    const k = document.createElement("div");
    k.className = "key white"; k.style.left = i * W + "%"; k.style.width = W + "%"; k.dataset.note = note;
    if (i % 7 === 0) k.innerHTML = `<span>C${octave + Math.floor(i / 7)}</span>`;
    keysEl.appendChild(k); keyEls[note] = k;
    if ([0, 1, 3, 4, 5].includes(i % 7) && i < whites - 1) {
      const b = document.createElement("div");
      b.className = "key black"; b.style.left = (i + 0.68) * W + "%"; b.style.width = W * 0.64 + "%";
      b.dataset.note = note + 1; keysEl.appendChild(b); keyEls[note + 1] = b;
    }
  }
}
function noteAt(x, y) { const el = document.elementFromPoint(x, y); return el && el.dataset.note ? +el.dataset.note : null; }
keysEl.addEventListener("pointerdown", e => { keysEl.setPointerCapture(e.pointerId); const n = noteAt(e.clientX, e.clientY); if (n !== null) press(e.pointerId, n); });
keysEl.addEventListener("pointermove", e => {
  if (!held.has(e.pointerId)) return;
  const n = noteAt(e.clientX, e.clientY);       // slide across keys
  if (n === null) release(e.pointerId); else press(e.pointerId, n);
});
for (const ev of ["pointerup", "pointercancel"]) keysEl.addEventListener(ev, e => release(e.pointerId));
keysEl.addEventListener("contextmenu", e => e.preventDefault());

// Computer keyboard: A W S E D F T G Y H U J K O L P ; ' play notes, Z / X change octave,
// 1-8 pick the channel, R turns Record on and off.
const KEYMAP = "awsedftgyhujkolp;'";
addEventListener("keydown", e => {
  if (e.repeat || e.metaKey || e.ctrlKey || e.altKey || e.target.tagName === "INPUT") return;
  const key = e.key.toLowerCase(), i = KEYMAP.indexOf(key);
  if (i >= 0) press("k" + key, 12 * (octave + 1) + i);
  else if (key === "z") setOctave(octave - 1);
  else if (key === "x") setOctave(octave + 1);
  else if (key >= "1" && key <= "9") selectChannel(+key - 1);
  else if (key === "r") recordHold(true);
});
setInterval(ping, 1000);
addEventListener("keyup", e => { const key = e.key.toLowerCase(); release("k" + key); if (key === "r") recordHold(false); });
// Space starts and stops the sequencer (not while a button has the focus: Space would press it too).
addEventListener("keydown", e => {
  if (e.key !== " " || e.repeat || e.target.tagName === "INPUT" || e.target.tagName === "SELECT") return;
  e.preventDefault();
  transportToggle();
});
addEventListener("blur", allOff);
document.addEventListener("visibilitychange", () => { if (document.hidden) allOff(); });
new ResizeObserver(() => { allOff(); buildKeys(); }).observe(keysEl);

// ---- MIDI in (Web MIDI: Chrome / Edge / Firefox; not Safari) ----
// A controller plugged into this device plays the selected channel. The MIDI mappings come first
// (midimap.js: by default CC1 mod wheel, CC74 cutoff, CC71 resonance, CC7 level, CC10 pan, CC73 attack,
// CC72 release, CC91 reverb send, CC94 echo send, CC5 glide). CC64 sustain pedal, pitch bend +/-2 semitones.
const midiChan = $("midiChan");
for (let c = 1; c <= 16; c++) midiChan.add(new Option("Channel " + c, c - 1));
const midiStatus = $("midiStatus"), midiLed = $("midiLed");
const midiHelp = $("midiHelp");
let sustain = false;
const sustained = new Set();   // MIDI notes released while the pedal was down
let ledTimer;
function blink() { midiLed.classList.add("hit"); clearTimeout(ledTimer); ledTimer = setTimeout(() => midiLed.classList.remove("hit"), 80); }

function onMidi(e) {
  const [st, d1 = 0, d2 = 0] = e.data;
  const type = st & 0xf0, ch = st & 0x0f;
  if (type < 0x80 || type > 0xe0) return;                 // ignore clock / system messages
  if (+midiChan.value >= 0 && ch !== +midiChan.value) return;
  blink();
  if (mmMidi(type, ch, d1, d2)) return;
  if (type === 0x90 && d2 > 0) { sustained.delete(d1); press("m" + d1, d1, d2); }
  else if (type === 0x80 || type === 0x90) { if (sustain) sustained.add(d1); else release("m" + d1); }
  else if (type === 0xb0) {
    if (d1 === 64) {                                        // sustain pedal
      sustain = d2 >= 64;
      if (!sustain) { for (const n of sustained) release("m" + n); sustained.clear(); }
    } else if (d1 === 123 || d1 === 120) { $("panic").click(); }
  } else if (type === 0xe0) {                               // pitch bend
    sendBend((((d2 << 7) | d1) - 8192) / 8192);
  }
}

function listInputs(access) {
  const names = [];
  for (const input of access.inputs.values()) { input.onmidimessage = onMidi; names.push(input.name); }
  midiStatus.textContent = names.length ? names.join(", ") : "No MIDI device found. Plug one in.";
}

function midiBlockedHelp(reason) {
  const origin = location.origin;
  midiHelp.style.display = "block";
  midiHelp.innerHTML = reason + "<br><br>Browsers only allow MIDI on secure (https) pages. To allow it for this page in " +
    "<b>Chrome or Edge</b> (computer or Android): open <code>chrome://flags/#unsafely-treat-insecure-origin-as-secure</code>, " +
    "add <code>" + origin + "</code>, set it to Enabled, relaunch, then reload this page. " +
    "Safari on iPhone and iPad doesn't support web MIDI.";
}

$("midiBtn").onclick = async () => {
  midiHelp.style.display = "none";
  if (!navigator.requestMIDIAccess) {
    return midiBlockedHelp(window.isSecureContext ? "This browser doesn't support web MIDI." : "MIDI is blocked on this page.");
  }
  try {
    const access = await navigator.requestMIDIAccess();
    listInputs(access);
    access.onstatechange = () => listInputs(access);
    $("midiBtn").textContent = "MIDI on";
  } catch (err) {
    midiBlockedHelp("MIDI access was refused (" + err.name + ").");
  }
};
// Reconnect automatically if MIDI was allowed before.
navigator.permissions?.query({name: "midi"}).then(p => { if (p.state === "granted") $("midiBtn").click(); }).catch(() => {});

