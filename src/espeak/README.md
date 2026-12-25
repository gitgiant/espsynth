# eSpeak NG, cut down

From [eSpeak NG](https://github.com/espeak-ng/espeak-ng) 1.52.0, GPL version 3 or later (`LICENSE` in the root; it covers this whole repository because of this folder). Copyright (C) 2005 to 2015 Jonathan Duddington, 2015 to 2017 Reece H. Dunn and contributors. Changed here in December 2026, only to turn English words into syllables; `src/engine/sing.cpp` sings them.

What was changed:
- Files are flat, called `es_*`, with their includes rewritten. `speech.c` and `wavegen.c` are replaced by `es_words.c`: it runs the text through and collects what would have gone to the wave generator, with the start, vowel and end of each syllable marked (`Generate()` in `es_synthesize.c`).
- Voice data comes from one file in memory. Left out: other voices, SSML, sound icons, Klatt, MBROLA, the data compilers, tracing, characters beyond ASCII.
- Big arrays are made for each job (`es_alloc`, PSRAM on the board), and out of memory ends the job. Nothing over about 7 KB may stand on the stack: the board's task has 32 KB, uses 11, and an overflow there is not caught, it writes over other data (check with `gcc -fstack-usage`).

`tools/voice/voice.bin` is eSpeak NG's data with only the phoneme tables base1, en and en-us (their sources compiled by `espeak-ng --compile-phonemes`) and the English dictionary, packed by `tools/voice/pack.py`.
