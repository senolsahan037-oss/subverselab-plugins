# SENSEI engine, C++17 port (P1a)

Plain C++17, no JUCE, no third-party code, no file system. Bit-exact port of `engine/*.js`: generate (locks, mutateFrom, avoidFills,
hostBpm tempo fit, candidates), evolve, blend / sliderToDna / genreSliderToDna, the 66 shipped styles (embedded in
`generated/sensei_data.cpp`, written by `tools/gen_data.mjs` from the JS data), the fill vocabulary, MIDI writer, tempoFit.
Public API: `include/sensei/sensei.h`. The JS engine is the reference; a mismatch is fixed in C++, never in the JS.

Bit-exactness notes: `-ffp-contract=off` (no fused multiply-add), no fast-math, JS `Math.round` = `floor(x + 0.5)`, JS `%` = `fmod`,
32-bit integer PRNG (splitmix32) as in `rng.js`. Do not change these flags.

## Build and run
    cd engine/cpp && mkdir -p build && cd build && cmake -DCMAKE_BUILD_TYPE=Release .. && make -j8
    ./sensei_golden ../golden/golden.txt        # replays every golden case, exit 0 = 100 % identical
    ./sensei_golden ../golden/golden.txt --case rset-08039 --verbose
    ./sensei_golden ../golden/golden.txt --dump <case-id> <name>   # prints the C++ canonical text of one pattern
    ./sensei_selftest                           # invariants over all styles + generation timing

## Regenerate the golden file (needs node; the JS engine is the source of truth)
    node engine/cpp/tools/write_golden.mjs            # writes golden/golden.txt (about 2.3 MB, 12 s)
    GOLDEN_FULL='^rset-0803' GOLDEN_OUT=/tmp/g.txt node engine/cpp/tools/write_golden.mjs   # debug: full text instead of hashes

## What golden covers (8,240 cases, 14,868 expectations)
Canonical text of a pattern = every meta field, fills and every event, doubles as their IEEE hex bits; the file stores its SHA-256
(36 cases keep the full text so a diff is readable). MIDI = SHA-256 of the file bytes. Cases:
- matrix: all 66 styles x seeds {1, 2, 0x4f7a21} x bars {1, 2, 4, 8} at default knobs, pattern + MIDI bytes
- 200 random option sets (`rset`): random style / blend of any two styles / slider / genre fader, random knobs (incl. 0 and 1),
  locks, mutateFrom, hostBpm mostly outside the style's range, bpm, candidates, avoidFills, then an evolve chain of 4 (random amount,
  bar, locks, with or without DNA), MIDI with a random note map and bpm
- every style x 20 random control sets, each control at 0 / 0.1 / 0.9 / 1, every loop length, odd seeds, out-of-range knobs
- locks + mutate per style, genre-fader neighbour blends (6 positions each), direct blends of different meters, global slider
- evolve chains (6 steps, locks, DNA) per style, host tempo (HALF, DOUBLE, plain) per style and loop length, with locks / mutate / evolve
- MIDI: 3 note maps + custom map, bpm, names, odd meters; tempoFit table (140 rows); normalised DNA tables (544 hashes)
Not covered: invalid arguments (e.g. bars = 3: the JS throws, C++ returns `valid = false`).

## Sound system (P1c-1, `sound/`)
Library `sensei_sound`: kit / source / sound selection, judge, level table, ported from `proto2/sounds/{judge,sourcefit,session}.js`; V8's fdlibm `exp` / `log2` are ported inside (`v8fd`) so results are bit-identical to node. `tools/write_sound_golden.mjs` writes `bank/sensei_bank.txt`, `bank/files.txt` and `golden/sound_golden.txt` from the real JS modules; `sensei_sound_golden <bank> <golden>` replays them (10,246 cases). Details and numbers: STATUS.md "2026-12-18 P1c-1".
