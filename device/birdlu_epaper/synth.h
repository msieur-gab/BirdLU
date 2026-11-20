// The bird synthesizer on the board: a port of js/synth.js (singModel, trim, level, frameSound, letterSound) and of
// js/birdsong.js sing. Keep the three in step. Builds on the board (Arduino) and on the laptop (device/host/).
#pragma once
#include <stdint.h>
#include <stddef.h>

static const int SR = 44100;

// a letter's numbers, as in birds/draw/models.json
struct Model {
  double pitch, period, note_dur, accel, pitch_drift, level_drift;
  int notes;
  uint32_t seed;
  float overtones[2];
  float shape[48];
  float env[48];
};
struct FrameNote { double at, level; Model model; };            // .seed is the note's seed
struct Frame { const FrameNote* notes; int n; double top_hz; };
struct Timing { double lead, gap_in_word, gap_lo, gap_hi, word_lo, word_hi, after_open, before_close, level_jitter_db; };

struct Sound { float* x; int n; };

void* bird_alloc(size_t bytes);        // zeroed; in PSRAM on the board
void bird_free(void* p);

Sound singModel(const Model& m, uint32_t seed, float wobble = 0.004f);
Sound trim(Sound y, float belowDb = 40, float keepMs = 3);   // frees y, returns a new sound
void level(Sound y);                                           // in place
Sound frameSound(const Frame& f);
Sound letterSound(const Model& m);

// the voice ready to sing: 36 sounds (letters, signs, "#" the number call, "*" the accent call) and the two calls
struct Voice { Sound letter[128]; Sound open, close; Timing T; };
void buildVoice(Voice& v);

// text (UTF-8) as the board sings it: what js/birdsong.js sing does after draw.html's accentCode
// returns the sounds actually sung (letters, words split by spaces) in `sung` (at least 2*len+1 bytes)
Sound singText(const Voice& v, const char* text, bool punctuation, bool frames, char* sung, size_t sungCap);
