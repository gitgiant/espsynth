// What the displays show of this synth's engine, apart from its sound: the notes that started and the sequencer's
// steps. Used by the displays here (display.cpp) and by the link to a display elsewhere (matrixlink.cpp).
#pragma once
#include "audio.h"
#include "src/display/viz.h"

// The notes since *seen, of one channel or of every channel (-1), into d; *seen moves on.
void vizNotes(VizData &d, int source, uint32_t &seen);
// Whether it plays, and the beat; `clock` is filled for vizGrid.
void vizClock(VizData &d, Engine::SeqClock &clock);
void vizGrid(VizData &d, int source, const Engine::SeqClock &k);
