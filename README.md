# MEAP-Markov

A generative sequencer for the **MEAP** board (Mason's ESP32 Audio Prototyping System,
by Mason Mann) that improvises in **raag Hamir** using a first-order Markov chain, and
synthesizes the result on-device with Mozzi.

Everything runs on the ESP32 — the chain, the synthesis voice, the effects, and the
live controls. There is no host computer in the audio path.

**Live hardware demo:**
[video on LinkedIn](https://www.linkedin.com/posts/abhijit-shetty-656464147_computermusic-creativecoding-maxmsp-ugcPost-7448135389405573122-sBX8/)

## The generative model

The chain is first-order over a nine-pitch set drawn from raag Hamir — MIDI 60, 62,
64, 65, 66, 67, 69, 71, 72, which is C D E F **F♯** G A B C. Both the natural and the
sharp fourth are present, which is what gives Hamir its characteristic move.

`note_transition` holds raw tallies of observed transitions, not probabilities:

```c
float note_transition[NUM_NOTES][NUM_NOTES] =
  {
    { 0, 0, 2, 0, 0, 0, 0, 0, 0 },  // from C
    { 2, 0, 0, 0, 0, 0, 0, 0, 0 },  // from D
    { 0, 0, 0, 0, 5, 0, 1, 0, 0 },  // from E
    ...
  };
```

`setup()` converts the tallies into a usable sampler in three passes: sum each row,
divide through to get a per-row PDF, then accumulate left-to-right into
`note_transition_cumulative`, a row-wise CDF.

Sampling happens once per note in `updateControl()`, and is deliberately cheap enough
to sit in a 128 Hz control callback — draw one uniform, walk the row, take the first
bucket that covers it:

```c
float R = meap.frand();
for (int i = 0; i < 9; i++) {
  if (note_transition_cumulative[curr_note][i] >= R) {
    curr_note = i;
    break;
  }
}
```

Because the tallies are sparse, some states are deterministic — C always goes to E,
D always to C — while E, F♯, G, and A carry most of the branching. The walk settles
around G and A, which is roughly where Hamir's weight sits.

There is also a 3×3 `rhythm_transition` table for three rhythmic cells (`q q q`,
`h e. s`, `q q e. s`), normalized into `rhythm_cumulative` by the same three passes.
**It is currently built but not read** — playback timing comes from the
`sequence_rhythms` array and `sixteenth_length` instead. Wiring the rhythm chain into
`updateControl()` the way the note chain already is would be the natural next change.

## The voice

Each generated note drives a small stack, all Mozzi:

- **Three triangle oscillators.** `osc` takes the chosen pitch; `osc2` and `osc3` take
  `(curr_note + 2) % 9` and `(curr_note + 4) % 9`, so the harmony is built by stepping
  through the raag's own note set rather than by transposing a fixed interval. The
  chord is always in the mode.
- **A 3-operator FM voice.** `opA` is the carrier, modulated by `opB + opC` at
  frequency ratios 1, 3, and 11.
- **Two ADSR envelopes**, a **resonant lowpass**, and an **`mPlateReverb`** on one of
  the sample players.
- **Five sample players** — a kick and four glitch textures, stored as `.h` arrays so
  they live in flash and stream without a filesystem.

Audio is mixed in `updateAudio()` at `AUDIO_RATE` and sent out as
`StereoOutput::fromNBit(19, ...)`, scaled by the board's volume knob. The downbeat
(`sequence_index == 0`) takes a different mix branch from the rest of the bar, so bar
starts get the extra oscillators and the off-beats get the reverberated glitch.

## Controls

| Control | Effect |
|---|---|
| Pot 0 | Plate reverb mix, and `opB` FM depth |
| Pot 1 | Filter resonance, and `opC` FM depth |
| Touch 0-3 | Switch pattern length / tempo (6 steps @ 600 ms, 8 @ 400, 3 @ 600, 10 @ 200) |
| Touch 4-6 | Trigger glitch samples 1-3 |
| DIP 0 | Kick on / off |
| Volume knob | Output level |

## Running it

Hardware: a MEAP board (ESP32-S3). You will need the
[MEAP library](https://github.com/masonandrewmann/MEAP), which vendors Mozzi and its
dependencies.

1. Install the MEAP library into your Arduino libraries folder.
2. Open `Transition_Table.ino` in the Arduino IDE.
3. Select the ESP32-S3 board, set the port, and upload.
4. Sound starts immediately. Touch pads 0-3 change the pattern; DIP 0 adds the kick.

The `.wav` files are the sources for the `.h` sample arrays and are kept for
reference — the sketch only reads the headers.

## Offline demo render

`tools/render_demo.py` reimplements the generator on the desktop so you can hear the
chain without the hardware, and so the logic is readable outside Arduino C++:

```bash
python3 tools/render_demo.py   # writes audio/markov_demo.wav
```

It reproduces the note set, the transition tallies, the PDF/CDF construction, the
sampling rule, the `+2 / +4` stacking, and the amplitude and timing patterns exactly
as the sketch does, with a fixed seed so the committed render is reproducible.

**It is not a recording of the board.** The voice is a plain triangle-wave
approximation — no FM, no samples, no reverb, and none of the live pot and pad
control. For what the hardware actually sounds like, watch the LinkedIn video above.

## Files

| Path | What it is |
|---|---|
| `Transition_Table.ino` | The sketch: tables, synthesis, and control handlers |
| `Kick_sample.h`, `Glitch0*.h` | Sample data compiled into flash |
| `Kick_sample.wav`, `Glitch0*.wav` | Source audio for those headers |
| `tools/render_demo.py` | Desktop reimplementation of the generator |
| `audio/markov_demo.wav` | Committed output of that script |

## Credits

Built on the [MEAP](https://github.com/masonandrewmann/MEAP) platform by Mason Mann, for
Advanced Computer Music at NYU. Mozzi by Tim Barrass.
