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
- `knockcomb` runs each knock through a comb filter tuned to its key (and `tune`), so knock and note belong together: up to 0.25 s of ring, and less than that up high, where a stronger comb would swallow the blow. `knocklowcut` takes the low end out, 12 dB per octave. Both come before the room, so the room is pitched and cut too.
- `bloom` holds the strings back behind the knock; with `knock` it sets how distinct the two are. 0 dB and 0% are the measured piano; a new machine starts a little past it (3 dB, 30%).

## Where the sound comes from
- **Strings:** each partial of each string is one decaying oscillator. The strings of a key are coupled through the bridge's measured give, which makes the two-stage decay and the beating.
- **Soundboard:** a ribbed spruce plate simulated once, 2295 resonances, heard at two microphones.
- **Tuning:** hammers, losses, colour and knock were tuned to recordings of a real grand (Salamander Grand Piano by Alexander Holm, CC-BY 3.0). Wax ships numbers made from them, no recording.
- Nine keys were tuned and the rest lie between them; all are evened out in level to within a couple of dB.

## Cost
On a cloud machine at 48 kHz: a ten-note chord 11% of a core, a run of 60 notes with the pedal down 22%. Many low notes struck in the very same instant cost a short peak while the hammers
touch the strings; `quality` eco halves it. The first piano in a session takes about a third of a second to make, later ones almost nothing.

## Still to come
- Other undamped strings ringing along with the pedal down (now only the general `air`).
- `tune`, `decay`, `detune`, `bright` and `hard` are heard from the next note on, not in a sounding one.
- Tuning more keys, the panel, and the soundboard and knock as separate nodes.
