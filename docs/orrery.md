# Orrery (machine spec; steps 1 and 2 built)

A synth whose waveform is a physical object: a closed ring that sways slowly, as if in water. The note reads round the ring at audio rate, so
the shape of the ring is the tone and the movement of the ring is the life in it. The LFOs are bodies that travel round the ring and press on it.
Native first, the web follows.

**Built (steps 1 and 2):** ring, strike, four orbiters with all their resets, the two filters, space, and a volume drawing in the shared envelope editor. Code: `src/nodes/orrery.cpp` (the node) and
`src/nodes/orrery_ring.h` (its parts: orbiter, ring, partials), `src/nodes/orrery_filter.h` (the filters). Tests: `wax-tests orrery`. Machine: Synths > Physical > Orrery. The drawn filter, matrix, pickups, the picture and the
separate building blocks are still to come.

## The idea
A ring's natural movements are its harmonics: a wave with one hump, two humps, three. So the ring is stored as harmonics, not as points, and that
one choice gives most of what the synth is for:

| Wanted | Where it comes from |
|---|---|
| clear | the sound is a sum of partials; any that would pass the top of the range are left out, so nothing aliases |
| rich | every partial has its own slow physics: its own swell, sway and decay |
| spatial | each partial is panned by where it stands on the ring, and moves as the ring moves. Left + right is always the plain partial, so the panning never cancels in mono |
| filters | a filter is a gain per partial: any slope, any shape, no instability, and it can differ per ear |
| phase resets | an LFO's phase is a place on the ring; resetting it moves the body, and the ring's inertia takes up the jump, so there is no click |

Two behaviours to expect. An orbiter going round at 0.3 Hz sounds like a second oscillator slightly detuned, because the dent it carries is read
a little faster or slower than the ring. And when an orbiter's speed nears the speed of the ring's own waves, those harmonics swell: a resonance
swept by *LFO rate* instead of cutoff.

## Signal path
strike + 4 orbiters -> ring (up to 128 modes) -> filter 1 -> filter 2 -> place each partial -> amp envelope -> stereo out.

## Parameters
| Section | Parameter | Range | Note |
|---|---|---|---|
| pitch | tune, glide | -24 to 24 st, 0 to 2 s | |
| ring | tilt | 0 to 24 dB/oct | the tone of the ring at rest |
| ring | odd | 0 to 1 | removes the even harmonics |
| ring | stretch | 0 to 1 | spreads the partials apart: string, then bell |
| ring | speed | 0.05 to 40 Hz | how fast waves run round it |
| ring | stiff | 0 to 1 | high harmonics run faster, so movement fans out |
| ring | ring | 0.05 to 20 s | how long it keeps swaying |
| strike | level, position, softness | | every note hits the ring here |
| orbiter 1 to 4 | rate | -30 to 30 Hz, or ticks | negative goes round the other way |
| orbiter 1 to 4 | amount, softness | | how hard and how broadly it presses; amount 0 leaves a plain LFO for the matrix |
| orbiter 1 to 4 | start, phase, reset | | see below |
| filter 1, 2 | type | off, low, high, band, notch, comb, vowel | a drawn curve (Bezier editor) is still to come |
| filter 1, 2 | cut, slope, res, track | 20 Hz to 20 kHz, 3 to 96 dB/oct | slope is continuous and can be modulated; comb and vowel do not use it. The two resonances together lift a partial by 18 dB at most |
| filter 1, 2 | split | -3 to 3 oct | left and right cutoffs pulled apart; above 0 the right ear is brighter. Mono is then no longer exactly the plain partials |
| space | width, focus | 0 to 1, 20 to 1000 Hz | below focus the sound stays centred |
| output | amp and mod envelopes | Bezier | the shared editor; two drawings |
| output | velocity, level, quality | | quality: standard, eco (fewer partials, slower control) |

## Phase
Each orbiter has its own `reset`:

| reset | What happens |
|---|---|
| free | runs on through the notes, also while the voice is silent |
| note | jumps to `start` on every note |
| song | its place follows from the song position, so the same bar sounds the same from wherever Play starts; writes to `phase` are ignored (use `start`) |

- Writing the `phase` column puts the orbiter there at that tick, also when the value is the same as before. This is what the phaser's `phase` does now.
  With reset *note*, a write on the note's own row wins over `start`; an older one does not.
- `phaseall` does the four together from one column: each goes to its own `start` plus the value.
- `restart` also puts the ring and the partials back to rest when a note takes over a sounding voice, with a 4 ms crossfade. With reset *note* as well, every note begins the same.
- For this `Clock` (`core/node.h`) now carries the frame being rendered and the frame of each parameter's last pattern write, since silent voices are not run.

## Modulation
A wire into a parameter is read once per block, too coarse for this, so the matrix lives inside the node and runs every 16 samples (3000 times a second at 48 kHz).

- 16 slots: source, destination, amount, and an optional second source that scales the first.
- Sources: 4 orbiters, 2 envelopes, velocity, key, random per note, constant, 2 pickups, and 4 control inputs for anything wired in from the graph.
- Destinations: every parameter above, orbiter rates and the slots' own amounts included.
- The **pickups** are the odd ones. They report how the ring is bending, so the sound can steer itself: a hard note bends the ring, which opens the filter, which settles
  as the ring does. Send a pickup to an orbiter's rate and it turns unpredictable, though it repeats exactly in every render.
- The slots are stored in the node's `data`; the 16 amounts are ordinary parameters, so a pattern can automate them.

## Building blocks
The same parts as separate nodes: `orbit` (the LFO: phase, start, reset, sine and cosine out) and `ringosc` (ring, strike, space; takes orbits
in, gives pickups out). The per-partial filters stay inside `ringosc`, because a wire carries sound and not partials. Existing filters go after either.

## Panel
Sections side by side in one row, as every panel: ring, orbiters, filters, matrix, space, envelopes. The ring section is the picture: the ring drawn live as a thin
line, a coloured dot per orbiter that can be dragged (its phase), a tick for the strike position. Anything switched off is greyed.

## Cost
Per voice, on a cloud machine at 48 kHz, as a share of one core:

| note | no filters | two filters, both split, cutoff moving all the time |
|---|---|---|
| A1 | 3.1% | 4.0% |
| A3 | 1.2% | 2.0% |
| A5 | 0.8% | 0.9% |

The gains are worked out every 64 samples at most, only when something moved, and glide in between.

## Order of work
1. Done: the ring, strike, orbiters with resets, space, volume drawing.
2. Done: the two filters, with the cheaper arithmetic, and the vowel.
3. The matrix and pickups.
4. The second (modulation) envelope and the drawn filter.
5. The panel, sketched first.
6. The building blocks, then the web version.
