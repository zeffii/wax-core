# Brass (machine spec; nothing built yet)

One model for the whole brass family: buzzing lips on a tube. Trumpet, bugle, trombone and tuba are the same player on different plumbing, so
they are places on a few controls and not presets. Native first, the web follows. "Brass" is a working name.

## The idea
A brass tube does not play any note you like. It offers a ladder of them (its rungs: 2, 3, 4, 5, 6... times one low note), and the lips decide
which rung sounds. So nothing in here plays "a pitch": the lips are aimed, the tube answers, and the note is what they agree on.

| Wanted | Where it comes from |
|---|---|
| slurs that flip from note to note | the lip tension glides, the tube holds each rung until it cannot |
| cracks, missed notes, half-valve smears | the lips are aimed between two rungs, or change before the tube has settled |
| louder is brassier, not just louder | a loud wave travels faster at its crests, so its front steepens on the way down the tube |
| falls, doits, shakes | the lip tension drawing |
| one instrument that differs by register | higher rungs lie closer together, need more tension and speak differently, without being told to |

**The envelope is the performance.** Three drawings in the shared Bezier editor run after each note starts: breath, lips, tongue.

## Signal path
breath, tongue -> lips <-> tube (a loop, there and back) -> travel (the steepening) -> mute -> bell -> out

The lips and the tube push on each other every sample. That is why this is one node and not a chain.

## Tried first
A throwaway test in C++ (lip as a sprung door, tube as a loop with a full set of harmonics), 48 kHz, before writing this. Not in the repo.

| Question | Answer |
|---|---|
| Do the lips lock onto rungs? | Yes. Sweeping the lip tension gives steps, rung 2 up to 11, on trumpet, trombone and tuba lengths alike. A slow sweep gives a real slur. |
| Is it in tune? | No, 70 to 130 cents sharp at rung 4, and it moves with the breath: a soft note lies flatter, a loud one sharper. **Tuning is the main work**, see below. |
| Does it speak in time? | Not by itself: 100 to 230 ms to full strength. A kick to the lips at the start brings that to 20 to 90 ms. So the tongue is needed from step 1, not decoration. |
| How soft can it go? | Below a breath of about 0.1 to 0.2 (of a normal 0.6) the note is lost or squeals on some high rung. The breath control must start above that. |
| Is louder brassier? | Without the steepening hardly: the part above 2 kHz gains about 6 dB from normal to very loud. With it, 11 to 14 dB. It takes a lot: the loudest crests arrive 1 to 2 ms early. |
| What does it cost? | About 2 ms per second of sound for one voice without mute, bell or oversampling. The full node will cost several times that, still cheap. |

## Parameters
| Section | Parameter | Range | Note |
|---|---|---|---|
| tube | length | 1 to 6 m | sets the ladder. About 1.5 m is a trumpet, 3 m a trombone, 4 to 6 m a tuba |
| tube | taper | 0 to 1 | cylinder to cone. A cylinder builds the edge, a cone stays round however hard it is blown |
| tube | bell | 0 to 1 | small to wide: how much gets out, and from how low |
| tube | cup | 0 to 1 | the mouthpiece, shallow and bright to deep and dark |
| notes | change | valves, slide, natural | see below |
| notes | glide | 0 to 2 s | slide: the travel. Valves: how slowly they go down (the half-valve smear). Natural: the lips |
| notes | off the ladder | nearest, strain | natural only: snap to a rung, or aim for the asked note and let it bend or crack |
| lips | tension | -12 to 12 st | the aim, against where the note wants it. A little is lipping up or down, more flips to the next rung |
| lips | firmness | 0 to 1 | loose and breathy to tight and centred |
| lips | sureness | 0 to 1 | how well each note is aimed. Below 1 a seeded miss per note, so a render always repeats exactly |
| breath | breath | 0 to 1 | 0 is the softest that still speaks, 1 splits the paint |
| breath | edge | 0 to 1 | how strongly the wave steepens |
| breath | air | 0 to 1 | the hiss beside the note |
| tongue | tongue | 0 to 1 | the kick at the start: a breathy "hoo" to a hard "ta" |
| tongue | flutter | 0 to 1, 10 to 40 Hz | the growl |
| mute | mute, wah | off, straight, cup, plunger | the wah is the hand on the plunger |
| output | velocity, level, quality | | quality: standard, eco (no oversampling) |

A fresh one plays a clean note at once: about a trumpet's length, half breath, sure lips, a medium tongue.

## Changing notes
- **Valves:** the note is a rung with the tube lengthened by 0 to 6 semitones, as real valves do. The shortest tube that reaches the note wins, and
  rung 7 is passed over because it is naturally flat. So neighbouring notes can sit on different rungs, which gives a scale its slight unevenness.
- **Slide:** the same lengths but continuous. A glide that fits in one rung is a true gliss. One that does not runs out of slide and breaks to the
  next rung on the way, as it must.
- **Natural (a bugle):** no lengths at all, only the ladder.
- A note while another is held is a slur: the air never stops and the tongue stays out. After a rest, or with a retrigger, it is tongued.
- One voice is one player. A section is several voices, each with its own small misses in aim and time.

## Tuning
The model finds its own pitch, so being in tune has to be made, in two parts:
1. A table, measured once per tube shape: how far each rung lies off at normal breath. The tube is shortened or lengthened by that much. In the
   test this brought rungs 2 to 8 to within a cent at the breath they were measured at.
2. What is left moves with the breath: at half breath mostly 20 to 60 cents flat, at double 10 to 35 sharp. A player corrects that by ear, so a `true` control (0 to 1)
   does it: 1 stays on pitch, lower lets loud notes ride up. A few high or low cases slid to another rung instead. The lips' aim has to follow the correction, and that is unsolved.

If part 1 cannot be made to hold over the whole range of length and taper, the fallback is a slow pitch follower that trims the tube while the
note sounds.

## Building blocks
- `lips`: breath and tension in, a buzz out, with its own simple tube so it can be used alone (a mouthpiece, or lips on any comb or string).
- `bore`: the travel and the steepening as an effect. Any sound can be sent down a brass tube, harder when louder.
- `mute`: the mutes and the wah.

## Panel
One row: the tube, lips, breath, tongue, mute. The tube section is the picture: the outline of the horn as a thin line, drawn from length, taper,
bell and slide, with the ladder beside it, a dot where the lips are aimed and a lit rung for the one that sounds. When those two disagree, that is the crack.

## Order of work
1. Lips, tube, tongue and tuning, valves only. It must play a scale in tune at three breaths and three lengths before anything else is added.
2. The steepening, taper, bell and cup. Judged by ear, soft to loud.
3. Slide and natural, slurs, glide.
4. The three drawings, sureness, air, flutter.
5. Mutes, then the panel, then the building blocks and the web version.

Tests worth having from step 1: every note within 5 cents, a note speaks within 60 ms (120 for the low rungs of a long tube), no squeal at breath 0, the
same render twice, nothing left ringing after a note off.

## Questions for a trumpet player
1. What gives a fake away first: the attack, how a note settles into pitch, or the way between two notes?
2. Should loud notes ride up a little by default, or stay true?
3. How long before a held note gets its vibrato, and is it lip, hand or breath?
4. Does a cracked note begin on the wrong rung and fall in, or catch and break? How often would a decent player do it?
5. What changes in the feel of the top register that a listener would hear?
