// The board's synthesizer built on the laptop, to check it before flashing: writes WAV files (float32, mono, 44.1 kHz).
// Build: g++ -O2 -I../birdlu_epaper -o sing_wav sing_wav.cpp ../birdlu_epaper/synth.cpp
// Run:   ./sing_wav <out dir> <punctuation 0|1> <frames 0|1> "sentence" ...   (also writes letter-<c>.wav for each sound)
#include "synth.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>

static void wav(const char* path, const Sound& s) {
  FILE* f = fopen(path, "wb");
  uint32_t data = s.n * 4, riff = 36 + data, sr = SR, br = SR * 4, fmt = 16;
  uint16_t code = 3, ch = 1, align = 4, bits = 32;
  fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&fmt, 4, 1, f);
  fwrite(&code, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&sr, 4, 1, f); fwrite(&br, 4, 1, f);
  fwrite(&align, 2, 1, f); fwrite(&bits, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&data, 4, 1, f);
  fwrite(s.x, 4, s.n, f);
  fclose(f);
}

int main(int argc, char** argv) {
  if (argc < 4) { fprintf(stderr, "usage: sing_wav <out dir> <punct 0|1> <frames 0|1> sentence...\n"); return 1; }
  static Voice v;
  clock_t c0 = clock();
  buildVoice(v);
  fprintf(stderr, "voice built in %.2f s\n", (double)(clock() - c0) / CLOCKS_PER_SEC);
  char path[512], sung[4096];
  for (int c = 0; c < 128; c++) if (v.letter[c].n) {
    const char* name = c == '.' ? "period" : c == '?' ? "question" : c == '!' ? "exclamation" : c == ',' ? "comma" :
      c == '\'' ? "apostrophe" : c == '-' ? "hyphen" : c == ':' ? "colon" : c == '@' ? "at" : c == '#' ? "number" : c == '*' ? "accent" : nullptr;
    if (name) snprintf(path, sizeof path, "%s/letter-%s.wav", argv[1], name);
    else snprintf(path, sizeof path, "%s/letter-%c.wav", argv[1], c);
    wav(path, v.letter[c]);
  }
  snprintf(path, sizeof path, "%s/frame-open.wav", argv[1]); wav(path, v.open);
  snprintf(path, sizeof path, "%s/frame-close.wav", argv[1]); wav(path, v.close);
  for (int i = 4; i < argc; i++) {
    Sound s = singText(v, argv[i], atoi(argv[2]), atoi(argv[3]), sung, sizeof sung);
    snprintf(path, sizeof path, "%s/sentence-%02d.wav", argv[1], i - 3);
    wav(path, s);
    printf("%s\t%.2f s\t%s\n", path, (double)s.n / SR, sung);
    bird_free(s.x);
  }
}
