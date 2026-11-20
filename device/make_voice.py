"""Write the voice the board sings, as numbers, into device/birdlu_epaper/voice_data.h.

The same sounds as the Draw page (draw.html): the D letters (birds/draw/models.json) with Gab's drawn letters on top
(birds/draw/mine/bird-drawn-letters-9.json, version 9), the opening and closing calls from birds/draw/frames.json,
and the timing of the v9 voice (birds/voices/v9/voice.json). Nothing is chosen here: only copied.
Run:  python3 device/make_voice.py [letters file]
"""
import json, os, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MINE = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "birds", "draw", "mine", "bird-drawn-letters-9.json")
OUT = os.path.join(ROOT, "device", "birdlu_epaper", "voice_data.h")

D = json.load(open(os.path.join(ROOT, "birds", "draw", "models.json")))["letters"]
mine = json.load(open(MINE))["letters"]
FR = json.load(open(os.path.join(ROOT, "birds", "draw", "frames.json")))
V = json.load(open(os.path.join(ROOT, "birds", "voices", "v9", "voice.json")))
T = V["timing"]


def num(x):
    return repr(float(x))


def model(m, seed):
    arr = lambda v: "{" + ", ".join(num(x) for x in v) + "}"
    ot = list(m["overtones"]) + [0.0] * (2 - len(m["overtones"]))
    return ("{" + ", ".join([num(m["pitch"]), num(m["period"]), num(m["note_dur"]), num(m["accel"]), num(m["pitch_drift"]),
                             num(m["level_drift"]), str(int(m["notes"])), str(int(seed)), arr(ot[:2]), arr(m["shape"]),
                             arr(m["env"])]) + "}")


letters = {c: mine.get(c, D[c]) for c in D}
assert len(letters) == 36 and all(len(c) == 1 and ord(c) < 128 for c in letters)
lines = [f"// Made by device/make_voice.py from birds/draw/models.json, {os.path.relpath(MINE, ROOT)},",
         "// birds/draw/frames.json and birds/voices/v9/voice.json. Do not edit: run the script again.",
         "#pragma once", '#include "synth.h"', "",
         f"static const char VOICE_LETTERS_FILE[] = {json.dumps(os.path.basename(MINE))};",
         f"static const int N_LETTERS = {len(letters)};",
         "static const char LETTER_CHARS[] = " + json.dumps("".join(letters)) + ";",
         "static const Model LETTER_MODELS[] = {"]
for c, m in letters.items():
    lines.append(f"  {model(m, m.get('seed', 0))},  // {c}{' (drawn by Gab)' if c in mine else ''}")
lines.append("};")
for name in ("opening", "closing"):
    f = FR[name]
    lines.append(f"static const FrameNote {name.upper()}_NOTES[] = {{")
    for n in f["notes"]:
        lines.append(f"  {{{num(n['at'])}, {num(n['level'])}, {model(n['model'], n['seed'])}}},")
    lines.append("};")
    lines.append(f"static const Frame {name.upper()} = {{{name.upper()}_NOTES, {len(f['notes'])}, {num(f['top_hz'])}}};")
lines += ["static const Timing TIMING = {" + ", ".join([
    num(T["lead"]), num(T["gap_in_word"]), num(T["gap_jitter"][0]), num(T["gap_jitter"][1]), num(T["word_gap"][0]),
    num(T["word_gap"][1]), num(T["after_open"]), num(T["before_close"]), num(T["level_jitter_db"])]) + "};", ""]
assert T["open_pattern"] == ["ngopen"] and T["close_pattern"] == [{"note": "ngclose", "gap": 0, "level": 1.0}]
assert V["digits"] == "jabcdefghi" and V["accent_call"] == {"call": "*", "codes": {"́": "a", "̀": "g",
                                                                                    "̂": "c", "̈": "d", "̃": "t", "̧": "z"}}
open(OUT, "w").write("\n".join(lines))
print(f"{OUT}: {len(letters)} sounds ({len([c for c in letters if c in mine])} drawn by Gab), "
      f"opening {len(FR['opening']['notes'])} notes, closing {len(FR['closing']['notes'])} notes")
