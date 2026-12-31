# Stonehenge, the convolver's room 5

You stand at the centre of the finished monument (about 2200 BC), facing the tallest trilithon, with the sound two metres in front of you.
`mk.sh` runs the lot and writes `src/nodes/stonehenge_data.inc`.

- `plan.py`: the stones as outlines: 30 sarsens, five trilithons, 60 bluestones in a circle and 19 inside. Sizes from English Heritage's
  averages, places approximate.
- `waves.c`: a flat wave simulation of that plan, used up to 4.2 kHz. `rays.c`: ray tracing, used above it.
- `response.py`: joins the two. `pack.py`: writes the data.

All of it runs three times: with the sound ahead, and about 30 degrees to the left and to the right, which are the two sources of the
convolver's true stereo.

What is fitted, not predicted: a flat simulation lets no sound out over the stones, so it rings for nearly 2 s. The decay is set per octave so
that the middle (500 Hz to 2 kHz) lands on the 0.64 s measured in a 1:12 scale model (Cox, Fazenda and Greaney, "Using scale modelling to
assess the prehistoric acoustics of Stonehenge", Journal of Archaeological Science 122, 2020). The decay in the other octaves is a guess
around that. The first bluestone reflections are halved by judgement, since those stones are only about head high.
