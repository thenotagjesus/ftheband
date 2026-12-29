# Groove library (GMD-derived)

`Source/Engine/GrooveLibrary.h` holds 23 curated groove patterns derived from the
**Groove MIDI Dataset (GMD) v1.0.0, MIDI-only release** by Google / Magenta,
licensed **CC BY 4.0** (https://creativecommons.org/licenses/by/4.0/).
Dataset: https://magenta.tensorflow.org/datasets/groove
Citation: Gillick et al., "Learning to Groove with Inverse Sequence Transformations" (2019).
Download used: https://storage.googleapis.com/magentadata/datasets/groove/groove-v1.0.0-midionly.zip
SHA-256 `651cbc524ffb891be1a3e46d89dc82a1cecb09a57c748c7b45b844c4841dcc1e` (verified).

## What is stored (derivative, not the original MIDI)

Each entry summarises one train-split, 4/4 "beat" performance (its GMD `midi_filename`
is stored in the entry's `source` field). Over the performance's 2-bar cycles, per
16th step (32 steps) and lane (kick, snare, closed/pedal hat, open hat, ride/bell,
side-stick/clap/percussion), we store hit probability, mean velocity (normalised so
the snare backbeat sits near 110) and mean timing offset in ms (capped ±30, applied
at half strength, capped ±12 ms, in the band).

Selection: 5 patterns per FtheBand style where available (Ballad has 3), preferring
different GMD drummers and tempos near the style's home tempo. GMD has no blues or
metal, so soul/motown/gospel map to Blues, reggae/country/slow jazz to Ballad, and
punk/rock-halftime/fast rock to Metal. That mapping is FtheBand's; the performances
are GMD's, credited here, in `CREDITS.md`, and in the header.

## How the band uses it

Band tab → **Groove** (Authored only / Auto by style+drummer / a named pattern) and
**Library blend** 0..1 (default 0.35, Auto). Blend crossfades per lane: hit
probability `authored ? (1-blend)+blend·libP : blend·libP`, velocity and timing
offset lerp toward the library values. Blend 0 is exactly the authored groove.
Metal's kick lane blend is capped at 0.25 so the authored double-kick stays in charge.

## Regenerating

Download the zip above, verify the SHA-256, then for each selected file: parse note
ons, quantise to the nearest 16th (drop hits >0.45 step off-grid), aggregate per
2-bar cycle as described, normalise velocity, and emit the header table. Keep the
CC BY credit in the header, this file, and CREDITS.md.
