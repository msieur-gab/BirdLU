// See history.h. The byte offset of each line is kept in PSRAM (4 bytes a message), so a random message is one seek.
#include <LittleFS.h>
#include "history.h"
#include "synth.h"   // bird_alloc

static const char* PATH = "/messages.txt";
static uint32_t* offsets = nullptr;
static int count = 0, cap = 0;

static void remember(uint32_t off) {
  if (count == cap) {
    int ncap = cap ? cap * 2 : 1024;
    uint32_t* n = (uint32_t*)bird_alloc(sizeof(uint32_t) * ncap);
    if (offsets) { memcpy(n, offsets, sizeof(uint32_t) * count); bird_free(offsets); }
    offsets = n;
    cap = ncap;
  }
  offsets[count++] = off;
}

bool historyBegin() {
  if (!LittleFS.begin(true)) return false;          // formats the partition the first time
  File f = LittleFS.open(PATH, "r");
  if (!f) return true;
  uint32_t off = 0;
  bool lineStart = true;
  uint8_t buf[512];
  int n;
  while ((n = f.read(buf, sizeof buf)) > 0) {
    for (int i = 0; i < n; i++) {
      if (lineStart) { remember(off + i); lineStart = false; }
      if (buf[i] == '\n') lineStart = true;
    }
    off += n;
  }
  f.close();
  return true;
}

bool historyAdd(const String& text, uint32_t when) {
  String t = text;
  t.replace("\r", " "); t.replace("\n", " "); t.replace("\t", " ");
  if (historyFreeBytes() < t.length() + 64) return false;
  File f = LittleFS.open(PATH, "a");
  if (!f) return false;
  uint32_t off = f.size();
  f.printf("%lu\t%s\n", (unsigned long)when, t.c_str());
  f.close();
  remember(off);
  return true;
}

int historyCount() { return count; }

String historyAt(int i) {
  if (i < 0 || i >= count) return "";
  File f = LittleFS.open(PATH, "r");
  if (!f) return "";
  f.seek(offsets[i]);
  String line = f.readStringUntil('\n');
  f.close();
  int tab = line.indexOf('\t');
  return tab < 0 ? line : line.substring(tab + 1);
}

size_t historyFreeBytes() { return LittleFS.totalBytes() - LittleFS.usedBytes(); }
