# Piano 3 (native first)
A whole grand piano in one node: every key's strings and hammer, one shared soundboard, and the knock of the action on a path of its own. Machine: Synths > Physical > Piano 3.
It plays all of the instrument's notes itself, so it needs no voices node.

| File | What it holds |
|---|---|
| `src/nodes/piano3.cpp` | the node: keys, dampers, pedal, the bass clip, parameters |
| `src/nodes/piano3_strings.h` | strings and hammer of one key |
| `src/nodes/piano3_board.h/.cpp` | soundboard, bloom and air (convolutions shared by all keys) |
| `src/nodes/piano3_knock.h/.cpp` | the knock and its room |
| `src/nodes/piano3_tables.inc` | the numbers, made by `tools/piano3` |
| `tests/piano3_tests.cpp` | `wax-tests piano3` |

## Two events
A note is a knock, and strings opening up behind it. They only meet at the output:

    hammer -> strings -> bass clip, sparkle -> bloom -> soundboard -> air -> out
    action -> knock (level, length, mid damping) -> comb at the key's pitch -> low cut -> its own room (amount, time, tone, delay) -> out

- The dampers, the pedal, `decay` and `release` do nothing to the knock. The strings never enter the knock's room.
- `knockdamp` damps the knock between 250 Hz and 4.5 kHz: those bands die sooner and less of them reaches the room, while the low thud stays. At 50% (a new machine) it dies away about as fast as the real one; 0% is undamped.
- `knockcomb` runs each knock through a comb filter tuned to its key (and `tune`), so knock and note belong together: up to 0.25 s of ring, and less than that up high, where a stronger comb would swallow the blow. `knocklowcut` takes the low end out, 12 dB per octave. It opens at every blow and closes in over `knockcutin` milliseconds, along `knockcutcurve` (0 even, above 0 it stays open and shuts late, below 0 it shuts at once and settles slowly), so the thump keeps its weight and its tail is thin; 40 ms and 0.5 came closest to the recordings. Both come before the room, so the room is pitched and cut too.
- `bloom` holds the strings back behind the knock; with `knock` it sets how distinct the two are. 0 dB and 0% are the measured piano; a new machine starts a little past it (3 dB, 30%).

## Strings ringing along, and keys coming up
- `sympathy`: every key has up to 24 extra partials (8 in eco) that the other keys move through the bridge. They only sound while no damper holds them: a held key, the top keys, every key with the pedal down. It goes one way, so nothing can feed itself. 1 puts a single note's open strings some 15 dB under it; the recordings have no pedalled notes, so that level is an estimate.
- `keyup`: a light sound as the key lifts and the thud of it coming to rest 55 to 90 ms later, from the recorded piano's key releases. It has a path of its own into the knock's room, without the comb and the low cut.
- A damper takes about 30 ms to settle, holds high partials firmer than low ones, and hardly stops the partials whose still point it lies on.

## Where the sound comes from
- **Strings:** each partial of each string is one decaying oscillator. The strings of a key are coupled through the bridge's measured give, which makes the two-stage decay and the beating.
- **Soundboard:** a ribbed spruce plate simulated once, 2295 resonances, heard at two microphones.
- **Tuning:** hammers, losses, colour and knock were tuned to recordings of a real grand (Salamander Grand Piano by Alexander Holm, CC-BY 3.0). Wax ships numbers made from them, no recording.
- `map.py` in the workshop scores the node against the recordings, by band and by time, from the first 12 ms to 2.8 s. From A0 to E flat 6 it is off by 3.7 dB on average (rms), on touches that were not used to tune it.
- Each key also has its own touch: how much a hard blow packs the felt, and so opens the note up. Over 3.2 kHz a hard blow is held back, by an amount of its own for each key (`kHeldBack`): left alone, chords at full velocity glared from 4 kHz up. The knock's six bands are set at four places on the keyboard; the top band, over 8 kHz, is the breath of air in the first few milliseconds.
- A string swings two ways. Up and down it drives the board and fades fast; sideways it hardly does, and lingers. Every overtone has its own loss for each and its own share of the sideways swing (`kPartialLoss`, `kSideLoss`, `kSideGain`), solved from how that overtone fades in the recordings (`fadefit.py`). In eco the strings of a key share one sideways swing per overtone, up to 4 kHz.
- Nine keys were tuned by hand and the rest lie between them. On top of that every key has its own numbers for every overtone, how strong it is and how fast it fades, fitted to the recordings (`partialfit.py`); keys that were not recorded take theirs from the two beside them. All are evened out in level to within a couple of dB.

## Cost
On a cloud machine at 48 kHz: a ten-note chord about 13% of a core, a run of 60 notes with the pedal down about 40% (30% in eco). Many low notes struck in the very same instant cost a short peak while the hammers
touch the strings; `quality` eco halves it. The first piano in a session takes about a third of a second to make, later ones almost nothing.

## Still to come
- `tune`, `decay`, `detune`, `bright` and `hard` are heard from the next note on, not in a sounding one.
- The panel, and the soundboard and knock as separate nodes.
