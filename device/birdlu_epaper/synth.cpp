// See synth.h. Same steps as js/synth.js and js/birdsong.js, and the same random numbers (mulberry32 with the same
// seeds), so the board sings what the Draw page sings. The per-sample sums run in float (the board's FPU has no
// double): a difference far below what an ear or the decoder can notice.
#include "synth.h"
#include "voice_data.h"
#include <math.h>
#include <string.h>
#include <stdlib.h>

#ifdef ARDUINO
#include <esp_heap_caps.h>
void* bird_alloc(size_t bytes) {
  void* p = heap_caps_calloc(1, bytes ? bytes : 1, MALLOC_CAP_SPIRAM);
  return p ? p : calloc(1, bytes ? bytes : 1);
}
void bird_free(void* p) { heap_caps_free(p); }
#else
void* bird_alloc(size_t bytes) { return calloc(1, bytes ? bytes : 1); }
void bird_free(void* p) { free(p); }
#endif

static const double PI_D = 3.14159265358979323846;

// mulberry32, as js/synth.js rng and js/birdsong.js rng
struct Rng {
  uint32_t a;
  explicit Rng(uint32_t seed) : a(seed) {}
  double u() {
    a += 0x6D2B79F5u;
    uint32_t t = (a ^ (a >> 15)) * (1u | a);
    t = (t + ((t ^ (t >> 7)) * (61u | t))) ^ t;
    return (double)(t ^ (t >> 14)) / 4294967296.0;
  }
  double N(double mean = 0, double sd = 1) {      // Box-Muller; the log's draw comes first, as in JS
    double u1 = u();
    double u2 = u();
    return mean + sd * sqrt(-2 * log(1 - u1)) * cos(2 * PI_D * u2);
  }
  // the same draw for the wobble's noise (thousands per note), shaped in float: the board's FPU does float only,
  // double runs in software and made the voice take 19 s to build. Same random numbers; differs by ~1e-7.
  float Nf() {
    double u1 = u();
    double u2 = u();
    return sqrtf(-2.f * logf((float)(1 - u1))) * cosf((float)(2 * PI_D) * (float)u2);
  }
};

// value of the 48 points (evenly spaced over 0..1) at x
static inline float at48(const float* v, float x) {
  float p = fminf(1.f, fmaxf(0.f, x)) * 47.f;
  int i = (int)p;
  if (i > 46) i = 46;
  return v[i] + (v[i + 1] - v[i]) * (p - i);
}

Sound singModel(const Model& m, uint32_t seed, float wobble) {
  Rng N(seed + 1);
  const double sr = SR;
  int n = (int)floor((m.period * (m.notes - 1) + m.note_dur + 0.05) * sr);
  float* y = (float*)bird_alloc(sizeof(float) * n);
  double tStart = 0;
  for (int i = 0; i < m.notes; i++) {
    double centre = m.pitch * pow(2, m.pitch_drift * i + N.N(0, 0.006));
    double lvl = pow(10, (m.level_drift * i + N.N(0, 0.8)) / 20);
    int k = (int)floor(m.note_dur * (1 + N.N(0, 0.03)) * sr);
    if (k < 2) continue;
    // a slow random wobble (noise averaged over 200 samples), as in JS
    float* noise = (float*)bird_alloc(sizeof(float) * (k + 200));
    float* w = (float*)bird_alloc(sizeof(float) * k);
    for (int j = 0; j < k + 200; j++) noise[j] = N.Nf();
    double acc = 0, sq = 0, mean = 0;
    for (int j = 0; j < 200; j++) acc += noise[j];
    for (int j = 0; j < k; j++) { w[j] = (float)(acc / 200); acc += (double)noise[j + 200] - noise[j]; mean += w[j]; }
    mean /= k;
    for (int j = 0; j < k; j++) sq += (w[j] - mean) * (w[j] - mean);
    float sd = (float)(sqrt(sq / k) + 1e-9);
    int r = (int)floor(0.003 * sr);
    if (r > (k >> 2)) r = k >> 2;
    int o = (int)floor(tStart * sr);
    float ot[2];
    for (int h = 0; h < 2; h++) ot[h] = centre * (h + 2) < sr / 2 - 500 ? m.overtones[h] : 0.f;
    const float c = (float)centre, l = (float)lvl, step = (float)(2 * PI_D / sr), TWO_PI = (float)(2 * PI_D);
    const float rd = (float)((r - 1) ? (r - 1) : 1), kk = (float)(k - 1);
    float phase = 0;
    for (int j = 0; j < k && o + j < n; j++) {
      float tt = j / kk;
      float f = c * exp2f(at48(m.shape, tt)) * (1 + wobble * w[j] / sd);
      phase += step * f;
      if (phase >= TWO_PI) phase -= TWO_PI;
      float env = fmaxf(0.f, at48(m.env, tt)) * l;
      if (r > 0 && j < r) { float q = sinf(j / rd * (float)PI_D / 2); env *= q * q; }
      if (r > 0 && j >= k - r) { float q = cosf((j - (k - r)) / rd * (float)PI_D / 2); env *= q * q; }
      float s = sinf(phase);
      for (int h = 0; h < 2; h++) if (ot[h] != 0.f) s += ot[h] * sinf((h + 2) * phase);
      y[o + j] += env * s;
    }
    bird_free(noise);
    bird_free(w);
    tStart += m.period + m.accel * i;
  }
  return {y, n};
}

Sound trim(Sound y, float belowDb, float keepMs) {
  float* env = (float*)bird_alloc(sizeof(float) * y.n);
  double acc = 0;
  float mx = 0;
  for (int i = 0; i < y.n + 32; i++) {          // moving average of |y| over 64 samples, centred
    if (i < y.n) acc += fabsf(y.x[i]);
    if (i >= 64) acc -= fabsf(y.x[i - 64]);
    int c = i - 32;
    if (c >= 0 && c < y.n) { env[c] = (float)(acc / 64); if (env[c] > mx) mx = env[c]; }
  }
  float th = mx * powf(10, -belowDb / 20);
  int a = 0, b = y.n - 1;
  while (a < y.n && env[a] <= th) a++;
  while (b > a && env[b] <= th) b--;
  bird_free(env);
  if (a >= y.n) return y;
  int k = (int)floor(keepMs / 1000 * SR);
  int s = a - k < 0 ? 0 : a - k, e = b + k > y.n ? y.n : b + k;
  Sound out = {(float*)bird_alloc(sizeof(float) * (e - s)), e - s};
  memcpy(out.x, y.x + s, sizeof(float) * out.n);
  bird_free(y.x);
  return out;
}

static int cmpf(const void* a, const void* b) {
  float x = *(const float*)a, y = *(const float*)b;
  return x < y ? -1 : x > y;
}

void level(Sound y) {                            // the loudest fifth of the samples at 0.25 RMS
  float* s = (float*)bird_alloc(sizeof(float) * y.n);
  for (int i = 0; i < y.n; i++) s[i] = fabsf(y.x[i]);
  qsort(s, y.n, sizeof(float), cmpf);
  int n = y.n / 5 > 1 ? y.n / 5 : 1;
  double sq = 0;
  for (int i = y.n - n; i < y.n; i++) sq += (double)s[i] * s[i];
  bird_free(s);
  float g = (float)(0.25 / (sqrt(sq / n) + 1e-9));
  for (int i = 0; i < y.n; i++) y.x[i] *= g;
}

Sound frameSound(const Frame& f) {
  double end = 0;
  for (int i = 0; i < f.n; i++) if (f.notes[i].at > end) end = f.notes[i].at;
  Sound y = {(float*)bird_alloc(sizeof(float) * (int)floor((end + 1) * SR)), (int)floor((end + 1) * SR)};
  for (int i = 0; i < f.n; i++) {
    const FrameNote& fn = f.notes[i];
    Model m = fn.model;
    float top = fn.model.shape[0];
    for (int q = 1; q < 48; q++) if (fn.model.shape[q] > top) top = fn.model.shape[q];
    double topHz = fn.model.pitch * pow(2, top);
    for (int h = 0; h < 2; h++) m.overtones[h] = topHz * (h + 2) <= f.top_hz ? fn.model.overtones[h] : 0.f;
    Sound z = singModel(m, fn.model.seed);
    int o = (int)floor(fn.at * SR);
    for (int q = 0; q < z.n && o + q < y.n; q++) y.x[o + q] += (float)fn.level * z.x[q];
    bird_free(z.x);
  }
  y = trim(y);
  level(y);
  return y;
}

Sound letterSound(const Model& m) {
  Sound y = trim(singModel(m, m.seed));
  level(y);
  return y;
}

void buildVoice(Voice& v) {
  memset(&v, 0, sizeof(v));
  for (int i = 0; i < N_LETTERS; i++) v.letter[(uint8_t)LETTER_CHARS[i]] = letterSound(LETTER_MODELS[i]);
  v.open = frameSound(OPENING);
  v.close = frameSound(CLOSING);
  v.T = TIMING;
}

// ---------- text ----------

static const char DIGITS[] = "jabcdefghi";

// accent letter after the accent call "*" (draw.html ACCENT; v9 accent_call codes); 0 = mark not sung
struct Latin { uint16_t cp; char base; char mark; };
// precomposed letters as NFD would split them: base letter and the accent's code letter (0: no code, mark dropped)
static const Latin LATIN[] = {
  {0xE0, 'a', 'g'}, {0xE1, 'a', 'a'}, {0xE2, 'a', 'c'}, {0xE3, 'a', 't'}, {0xE4, 'a', 'd'}, {0xE5, 'a', 0},
  {0xE7, 'c', 'z'}, {0xE8, 'e', 'g'}, {0xE9, 'e', 'a'}, {0xEA, 'e', 'c'}, {0xEB, 'e', 'd'},
  {0xEC, 'i', 'g'}, {0xED, 'i', 'a'}, {0xEE, 'i', 'c'}, {0xEF, 'i', 'd'}, {0xF1, 'n', 't'},
  {0xF2, 'o', 'g'}, {0xF3, 'o', 'a'}, {0xF4, 'o', 'c'}, {0xF5, 'o', 't'}, {0xF6, 'o', 'd'},
  {0xF9, 'u', 'g'}, {0xFA, 'u', 'a'}, {0xFB, 'u', 'c'}, {0xFC, 'u', 'd'}, {0xFD, 'y', 'a'}, {0xFF, 'y', 'd'},
};

static uint32_t nextCp(const char*& p) {
  const uint8_t* s = (const uint8_t*)p;
  uint32_t c = s[0];
  int len = 1;
  if (c >= 0xF0 && s[1] && s[2] && s[3]) { c = ((c & 7) << 18) | ((s[1] & 63) << 12) | ((s[2] & 63) << 6) | (s[3] & 63); len = 4; }
  else if (c >= 0xE0 && s[1] && s[2]) { c = ((c & 15) << 12) | ((s[1] & 63) << 6) | (s[2] & 63); len = 3; }
  else if (c >= 0xC0 && s[1]) { c = ((c & 31) << 6) | (s[1] & 63); len = 2; }
  p += len;
  return c;
}

// accentCode + normalize: what sing() receives, then what it keeps (letters of the voice, words split by spaces)
static size_t prepare(const Voice& v, const char* text, bool punctuation, char* out, size_t cap) {
  size_t n = 0;
  auto put = [&](char c) { if (n + 1 < cap) out[n++] = c; };
  auto putLetter = [&](char c) {
    if (!punctuation && strchr(".?!,'-:", c)) { put(' '); return; }   // unsung punctuation leaves a word pause
    if (c == ' ' || c == '\t' || c == '\n' || c == '\r') { put(' '); return; }
    if (v.letter[(uint8_t)c].n) put(c);                               // only the voice's sounds
  };
  for (const char* p = text; *p;) {
    uint32_t cp = nextCp(p);
    if (cp >= 'A' && cp <= 'Z') cp += 32;
    if (cp >= 0xC0 && cp <= 0xDE && cp != 0xD7) cp += 32;             // Latin-1 capitals
    if (cp == 0x152) cp = 0x153;
    if (cp == '`' || cp == '^' || cp == '~' || cp == 0xB4 || cp == 0xA8 || cp == 0xB8 || cp == 0x2DA || cp == 0x2C7 ||
        cp == 0xAF || cp == 0x2DB || cp == 0x2D9 || cp == 0x2DD || cp == 0x2D8) continue;   // a mark typed on its own
    if (cp == 0xDF) { putLetter('s'); putLetter('s'); continue; }
    if (cp == 0xE6) { putLetter('a'); putLetter('e'); continue; }
    if (cp == 0x153) { putLetter('o'); putLetter('e'); continue; }
    if (cp >= '0' && cp <= '9') { putLetter('#'); putLetter(DIGITS[cp - '0']); continue; }
    if (cp >= 0x300 && cp <= 0x36F) {                                   // a combining mark typed after its letter
      char code = cp == 0x301 ? 'a' : cp == 0x300 ? 'g' : cp == 0x302 ? 'c' : cp == 0x308 ? 'd' : cp == 0x303 ? 't' : cp == 0x327 ? 'z' : 0;
      if (code) { putLetter('*'); putLetter(code); }
      continue;
    }
    bool done = false;
    for (const Latin& l : LATIN) if (l.cp == cp) {
      putLetter(l.base);
      if (l.mark) { putLetter('*'); putLetter(l.mark); }
      done = true;
      break;
    }
    if (!done && cp < 128) putLetter((char)cp);
  }
  // words: drop empty ones and extra spaces
  size_t m = 0;
  for (size_t i = 0; i < n; i++) {
    if (out[i] == ' ' && (m == 0 || out[m - 1] == ' ')) continue;
    out[m++] = out[i];
  }
  if (m && out[m - 1] == ' ') m--;
  out[m] = 0;
  return m;
}

Sound singText(const Voice& v, const char* text, bool punctuation, bool frames, char* sung, size_t cap) {
  size_t L = prepare(v, text, punctuation, sung, cap);
  Rng R(1);
  const Timing& T = v.T;
  auto between = [&](double a, double b) { return a + (b - a) * R.u(); };
  struct Part { double t; const Sound* x; float g; };
  Part* parts = (Part*)bird_alloc(sizeof(Part) * (L + 2));
  int np = 0;
  double t = frames ? T.lead : 0.1;
  if (frames) { parts[np++] = {t, &v.open, 1.f}; t += (double)v.open.n / SR + T.after_open; }
  for (size_t i = 0; i < L; i++) {
    char c = sung[i];
    if (c == ' ') { t += between(T.word_lo, T.word_hi); continue; }
    float g = (float)pow(10, (R.u() * 2 - 1) * T.level_jitter_db / 20);
    const Sound* s = &v.letter[(uint8_t)c];
    parts[np++] = {t, s, g};
    t += (double)s->n / SR;
    if (i + 1 < L && sung[i + 1] != ' ') t += T.gap_in_word * between(T.gap_lo, T.gap_hi);
  }
  if (frames) { t += T.before_close; parts[np++] = {t, &v.close, 1.f}; t += (double)v.close.n / SR + 0.5; }
  else t += 0.3;
  int n = (int)ceil(t * SR);
  Sound y = {(float*)bird_alloc(sizeof(float) * n), n};
  for (int k = 0; k < np; k++) {
    int o = (int)lround(parts[k].t * SR);
    for (int i = 0; i < parts[k].x->n && o + i < n; i++) y.x[o + i] += parts[k].x->x[i] * parts[k].g;
  }
  bird_free(parts);
  float peak = 0;
  for (int i = 0; i < n; i++) if (fabsf(y.x[i]) > peak) peak = fabsf(y.x[i]);
  if (peak > 0) for (int i = 0; i < n; i++) y.x[i] *= 0.9f / peak;
  return y;
}
