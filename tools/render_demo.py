"""Offline render of the Markov generator in Transition_Table.ino.

This is NOT a recording of the MEAP board. It is a desktop reimplementation
written so that you can hear roughly what the sketch does without owning the
hardware, and so the generative logic is readable outside of Arduino C++.

What is reproduced exactly, from the same tables as the sketch:
  - the 9-pitch note set and the first-order note transition tallies
  - the tally -> PDF -> cumulative-PDF construction in setup()
  - the note-choice rule in updateControl(): draw R, walk the cumulative row,
    take the first index whose cumulative probability >= R
  - the osc2 / osc3 stacking at (curr_note + 2) % 9 and (curr_note + 4) % 9
  - the sequence_amps amplitude pattern and sixteenth_length note timing

What is only approximated:
  - the voice. The board runs Mozzi triangle wavetables, a 3-operator FM voice,
    a plate reverb, a resonant filter, and four sample players, all under live
    pot and touch-pad control. This script renders a plain triangle-wave voice
    with an ADSR and a gentle lowpass, and no samples.

Run:  python3 tools/render_demo.py
Out:  audio/markov_demo.wav
"""
import math
import struct
import random
import os

# ---------------------------------------------------------------- parameters
SR = 32768          # Mozzi's default AUDIO_RATE
SEED = 7            # fixed so the committed demo is reproducible
BARS = 16
SIXTEENTH_MS = 400  # matches touch pad 1 in the sketch
SEQUENCE_LENGTH = 8 # matches touch pad 1 in the sketch

OUT = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                   "audio", "markov_demo.wav")

# ---------------------------------------------- tables copied from the sketch
NOTE_PITCHES = [60, 62, 64, 65, 66, 67, 69, 71, 72]
NUM_NOTES = len(NOTE_PITCHES)

# tally of observed note transitions in raag Hamir
NOTE_TRANSITION = [
    [0, 0, 2, 0, 0, 0, 0, 0, 0],  # from C
    [2, 0, 0, 0, 0, 0, 0, 0, 0],  # from D
    [0, 0, 0, 0, 5, 0, 1, 0, 0],  # from E
    [0, 0, 0, 0, 0, 1, 0, 0, 0],  # from F
    [0, 2, 0, 0, 0, 0, 2, 1, 0],  # from F#
    [0, 0, 2, 1, 0, 0, 1, 0, 0],  # from G
    [0, 0, 0, 0, 0, 4, 0, 1, 1],  # from A
    [0, 0, 0, 0, 0, 0, 4, 0, 1],  # from B
    [0, 0, 0, 0, 0, 0, 0, 2, 0],  # from C^
]

SEQUENCE_AMPS = [1, 0.3, 0.2, 0.0, 1, 0.7, 0.4, 0.5,
                 1, 0.5, 0.8, 0.2, 1, 0.5, 0.5, 0.1, 1, 0.5, 0.6, 1]


def build_cumulative(tally):
    """Tally -> row-normalized PDF -> cumulative PDF, as setup() does."""
    n = len(tally)
    pdf = []
    for row in tally:
        total = sum(row)
        pdf.append([v / total for v in row] if total else [0.0] * n)
    cumulative = []
    for row in pdf:
        acc, out = 0.0, []
        for v in row:
            acc += v
            out.append(acc)
        cumulative.append(out)
    return cumulative


def next_note(cumulative, curr, rng):
    """updateControl()'s choice rule: first index with cumulative >= R."""
    r = rng.random()
    for i in range(NUM_NOTES):
        if cumulative[curr][i] >= r:
            return i
    return curr


def mtof(midi):
    return 440.0 * (2.0 ** ((midi - 69) / 12.0))


def triangle(phase):
    """Unit triangle, standing in for Mozzi's TRIANGLE_WARM8192 wavetable."""
    p = phase % 1.0
    return 4.0 * abs(p - 0.5) - 1.0


def adsr(n, sr, attack_ms=1, decay_ms=100, sustain_ms=0, release_ms=500,
         peak=1.0, sustain_level=200 / 255):
    """Mirrors env.setTimes(1, 100, 0, 500) / setADLevels(255, 200)."""
    env = []
    a = max(1, int(sr * attack_ms / 1000))
    d = max(1, int(sr * decay_ms / 1000))
    s = int(sr * sustain_ms / 1000)
    r = max(1, int(sr * release_ms / 1000))
    for i in range(n):
        if i < a:
            v = peak * (i / a)
        elif i < a + d:
            v = peak + (sustain_level - peak) * ((i - a) / d)
        elif i < a + d + s:
            v = sustain_level
        elif i < a + d + s + r:
            v = sustain_level * (1.0 - (i - a - d - s) / r)
        else:
            v = 0.0
        env.append(v)
    return env


def render():
    rng = random.Random(SEED)
    cumulative = build_cumulative(NOTE_TRANSITION)

    note_samples = int(SR * SIXTEENTH_MS / 1000)
    total = note_samples * SEQUENCE_LENGTH * BARS
    buf = [0.0] * total

    curr = 0
    seq_index = 0
    env = adsr(note_samples, SR)

    for step in range(SEQUENCE_LENGTH * BARS):
        curr = next_note(cumulative, curr, rng)

        # the sketch stacks two more oscillators from the same scale
        f1 = mtof(NOTE_PITCHES[curr])
        f2 = mtof(NOTE_PITCHES[(curr + 2) % NUM_NOTES])
        f3 = mtof(NOTE_PITCHES[(curr + 4) % NUM_NOTES])
        amp = SEQUENCE_AMPS[seq_index]

        start = step * note_samples
        for i in range(note_samples):
            t = i / SR
            e = env[i]
            v = (triangle(f1 * t) * e * amp
                 + 0.35 * triangle(f2 * t) * e
                 + 0.35 * triangle(f3 * t) * e)
            buf[start + i] += v * 0.3

        seq_index = (seq_index + 1) % SEQUENCE_LENGTH

    # gentle one-pole lowpass, standing in for the resonant filter
    y, alpha = 0.0, 0.35
    for i, x in enumerate(buf):
        y += alpha * (x - y)
        buf[i] = y

    peak = max(abs(v) for v in buf) or 1.0
    buf = [v / peak * 0.89 for v in buf]

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    frames = b"".join(struct.pack("<h", int(max(-1.0, min(1.0, v)) * 32767))
                      for v in buf)
    with open(OUT, "wb") as f:
        f.write(b"RIFF" + struct.pack("<I", 36 + len(frames)) + b"WAVE")
        f.write(b"fmt " + struct.pack("<IHHIIHH", 16, 1, 1, SR, SR * 2, 2, 16))
        f.write(b"data" + struct.pack("<I", len(frames)) + frames)

    print(f"wrote {OUT}  ({len(buf)/SR:.1f}s, {SR} Hz, seed {SEED})")


if __name__ == "__main__":
    render()
