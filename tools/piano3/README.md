# How Piano 3's numbers were made
The workshop, not part of the build: the scripts as they were used, in the order they grew. They need Python with numpy, scipy and matplotlib, ffmpeg, a C++ compiler, and the
Salamander Grand Piano recordings by Alexander Holm (CC-BY 3.0, github.com/sfzinstruments/salamandergrandpiano) as `recordings/` in this folder. Run them from here.

1. `board.py`, `board_modes.py`: simulate the soundboard (some minutes). `voicing.py`, `damped.py 25`: its overall tone and damping.
2. `strings.cpp` (build it as `strings`): the strings and hammer. `nfit.py KEY`: tunes one key to the recordings (`nfitKEY.json`).
3. `shape.py`: colour, bloom and stereo between the strike and the tail (`shape.json`). `sixth.py`: the knock (`knock.json`).
4. `export.py`: writes `src/nodes/piano3_tables.inc`. `node.cpp` plays the node outside Wax; `level.py` evens out the keys (`keylevel.json`), then export again. `nodechk.py` compares the node with
   the prototype and the recordings.
5. `partialfit.py`: tunes every key's overtones one by one, strength and fading (`partials.json`; some ten minutes), then `level.py` and `export.py` again.
6. `map.py`: how far the node is from the recordings, by key, band and time. `touchfit.py` (`touch.json`) sets each key's touch and `knockfit.py` (`knock6.json`) the bright part of the knock. `mk.sh` builds
   the player they all use.
7. `loudtail.py`: the tails at soft to full velocity against the recordings. `heldfit.py` fits how much the highs hold back on hard blows (`held.json`), `trimglare.py` takes down what still stands out
   (`chord.py` holds what they share).
8. `fadefit.py`: solves how every overtone fades, quick then slow, straight from the oscillators (`fade/fade.cpp`), listening to the node between passes (`sides.json`, and the losses in `partials.json`; some
   fifteen minutes for four passes). Then `level.py` and `export.py`.
